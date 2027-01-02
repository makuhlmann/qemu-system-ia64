/*
 * IA-64 virtual platform machine tests
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include <glib/gstdio.h>
#include "qemu/bitops.h"
#include "qemu/bswap.h"
#include "qemu/cutils.h"
#include "qemu/sockets.h"
#include "qemu/timer.h"
#include "qemu/units.h"
#include "qobject/qdict.h"
#include "qobject/qlist.h"
#include "libqtest.h"
#include "libqos/generic-pcihost.h"
#include "libqos/pci.h"
#include "hw/display/bochs-vbe.h"
#include "hw/display/vga_regs.h"
#include "hw/pci/pci_ids.h"
#include "hw/pci/pci_regs.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "ia64-sdv-cfg.h"
#include "ia64-zx1-cfg.h"
#include "hw/southbridge/intel_82468gx.h"
#include "hw/net/e1000_regs.h"

/* Platform addresses come from hw/ia64/ia64_vpc_abi.h; test-only register
 * offsets stay local. */
#define IA64_LEGACY_IO_BASE          IA64_PCI_IO_BASE
#define IA64_ACPI_PM1_EVT_EN_OFFSET  0x02ULL
#define IA64_ACPI_PM1_EVT_TMR_EN      0x0001U
#define IA64_IOSAPIC_IOREGSEL        0x00ULL
#define IA64_IOSAPIC_IOWIN           0x10ULL
#define IA64_IOSAPIC_EOI             0x40ULL
#define IA64_IOSAPIC_RESAMPLE_NS     1000
#define IA64_IOSAPIC_RTE_BASE        0x10U
#define IA64_IOSAPIC_RTE_LOWEST      BIT(8)
#define IA64_IOSAPIC_RTE_DELIVERY    BIT(12)
#define IA64_IOSAPIC_RTE_REMOTE_IRR  BIT(14)
#define IA64_IOSAPIC_RTE_LEVEL       BIT(15)
#define IA64_IOSAPIC_RTE_MASK        BIT(16)
#define IA64_TEST_RAM_SIZE           (256 * MiB)
#define IA64_INT10_ROM_BASE          0x000c0000ULL
/*
 * 2 KB: the XP inbox Rage 128 miniport rejects option ROMs whose size byte
 * declares less than 2048 bytes.  Keep in sync with hw/ia64/ia64_base.c.
 */
#define IA64_INT10_ROM_SIZE          0x00000800U
#define IA64_INT10_VECTOR_ADDR       0x00000040ULL
#define IA64_INT10_ROM_PCIR_OFFSET   0x0060U
#define IA64_INT10_ROM_ATI_SIG_OFFSET 0x0030U
#define IA64_INT10_ROM_ATI_HEADER_OFFSET 0x0080U
#define IA64_INT10_ROM_ATI_PLL_OFFSET 0x00c0U
#define IA64_INT10_ROM_HANDLER_OFFSET 0x0100U
#define IA64_INT10_HANDLER_SIZE      128U
#define IA64_INT10_ROM_OEM_OFFSET    0x0180U
#define IA64_INT10_ROM_MODES_OFFSET  0x01d0U
#define IA64_INT10_IO_BASE           0x01e0U
#define IA64_INT10_TRIGGER           0x4941U
#define IA64_VBE2_SIGNATURE          0x32454256U
#define IA64_VBE_IO_INDEX            0x01ceU
#define IA64_VBE_IO_DATA             0x01d0U
#define IA64_VGA_FB_BASE             0x00000000f0000000ULL
#define IA64_VGA_MMIO_BASE           0x00000000f5000000ULL
#define IA64_VGA_LEGACY_BASE         0x00000000000a0000ULL
#define IA64_ATI_BIOS_0_SCRATCH      0x0010U
#define IA64_BDA_VIDEO_MODE          0x00000449ULL
#define IA64_BDA_VIDEO_COLUMNS       0x0000044aULL
#define IA64_BDA_VIDEO_PAGE_SIZE     0x0000044cULL
#define IA64_BDA_VIDEO_ROWS          0x00000484ULL
#define IA64_BDA_CHARACTER_HEIGHT    0x00000485ULL
#define IA64_BDA_VIDEO_CONTROL       0x00000487ULL

enum TestInt10Register {
    TEST_INT10_AX,
    TEST_INT10_BX,
    TEST_INT10_CX,
    TEST_INT10_DX,
    TEST_INT10_DI,
    TEST_INT10_ES,
    TEST_INT10_EXEC,
    TEST_INT10_DATA,
};

typedef struct TestInt10Registers {
    uint16_t ax;
    uint16_t bx;
    uint16_t cx;
    uint16_t dx;
    uint16_t di;
    uint16_t es;
    uint32_t input_signature;
} TestInt10Registers;

/* The SCSI HBA's register BAR, inside the WXB0 root's 32 MB aperture. */
#define IA64_LSI_MMIO_BASE           0x00000000fa000000ULL
#define IA64_LSI_SCRIPT_ADDR         0x00100000U
#define IA64_LSI_MSGOUT_ADDR         0x00110000U
#define IA64_LSI_CDB_ADDR            0x00110010U
#define IA64_LSI_STATUS_ADDR         0x00110020U
#define IA64_LSI_COMPLETE_ADDR       0x00110030U
#define IA64_LSI_REG_DSTAT           0x0c
#define IA64_LSI_REG_ISTAT0          0x14
#define IA64_LSI_REG_DSP             0x2c
#define IA64_LSI_REG_SIST0           0x42
#define IA64_LSI_REG_SIST1           0x43
#define IA64_LSI_ISTAT0_DIP          0x01
#define IA64_LSI_ISTAT0_INTF         0x04
#define IA64_LSI_DSTAT_SIR           0x04
#define IA64_LSI_PHASE_CMD           2
#define IA64_LSI_PHASE_ST            3
#define IA64_LSI_PHASE_MO            6
#define IA64_LSI_PHASE_MI            7
#define IA64_LSI_SCRIPT_SELECT       0x41000000U
#define IA64_LSI_SCRIPT_DISCONNECT   0x48000000U
#define IA64_LSI_SCRIPT_INTERRUPT    0x98080000U
#define IA64_LSI_SCRIPT_MOVE(phase, count) \
    (((phase) << 24) | (count))

#define IA64_E1000_MMIO_BASE         0x00000000ee040000ULL
#define IA64_E1000_IO_BASE           0x0000c400U
/*
 * The i2000 carries its Ethernet at 00:05.0, the slot the graphics adapter
 * vacated when it moved to the GXB root.  INTA on slot 5 swizzles to
 * IA64_PCI_INTX_GSI_BASE + (5 + 0) % 4 = 17.
 */
#define IA64_E1000_SLOT              5U
#define IA64_E1000_GSI               44U   /* i2000: bus-0 slot 5 INTA */
#define IA64_E1000_TX_DESC_ADDR      0x00120000U
#define IA64_E1000_TX_BUFFER_ADDR    0x00121000U
#define IA64_E1000_RX_DESC_ADDR      0x00122000U
#define IA64_E1000_RX_BUFFER_ADDR    0x00123000U
#define IA64_E1000_RING_SIZE         128U
#define IA64_E1000_TEST_TIMEOUT_MS   5000

typedef struct ExpectedPCIDevice {
    unsigned slot;
    uint16_t vendor;
    uint16_t device;
    uint16_t command;
    uint8_t irq_pin;
    uint32_t bars[6];
} ExpectedPCIDevice;

static const ExpectedPCIDevice expected_e1000 = {
    .slot = IA64_E1000_SLOT,
    .vendor = PCI_VENDOR_ID_INTEL,
    .device = E1000_DEV_ID_82540EM,
    .command = PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER,
    .irq_pin = 1,
    .bars = {
        [0] = IA64_E1000_MMIO_BASE,
        [2] = IA64_E1000_IO_BASE | PCI_BASE_ADDRESS_SPACE_IO,
    },
};

/*
 * The i2000's LAN is an Intel 82559 (Owner's Guide 2.5): the PRO/100 family
 * (DEV_1229) that Windows IA-64 has an inbox driver for (NET557.IN_).  It
 * exposes three BARs: a 4 KiB CSR memory BAR, a 64-byte I/O BAR and a
 * 128 KiB Flash aperture, which ia64_sdv_assign_bars() puts at the next
 * 128 KiB boundary above the CSR BAR.
 */
static const ExpectedPCIDevice expected_i82559 = {
    .slot = IA64_E1000_SLOT,
    .vendor = PCI_VENDOR_ID_INTEL,
    .device = 0x1229,
    .command = PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER,
    .irq_pin = 1,
    .bars = {
        [0] = IA64_E1000_MMIO_BASE,
        [1] = IA64_E1000_IO_BASE | PCI_BASE_ADDRESS_SPACE_IO,
        [2] = (IA64_E1000_MMIO_BASE + 0x20000) & ~0x1ffffULL,
    },
};

static uint32_t iosapic_read(QTestState *qts, uint32_t reg);
static void iosapic_write(QTestState *qts, uint32_t reg, uint32_t value);
static unsigned count_unattached_children(QTestState *qts,
                                          const char *qom_type);

/* 460gx with its PCI functions set up as after the POST. */
static QTestState *ia64_vpc_start(const char *extra_args)
{
    return ia64_sdv_start("-machine 460gx -m 256M -S %s", extra_args ?: "");
}

/*
 * The SDV is a two-socket board and its machine caps -smp accordingly;
 * tests of the board-independent processor topology run on zx1.
 */
static QTestState *ia64_vpc_start_zx1(const char *extra_args)
{
    return qtest_initf("-machine zx1 -m 256M -S %s",
                       extra_args ?: "");
}

/*
 * The QLogic holds the platform's SCSI seat; scsi=lsi53c895a puts the LSI
 * there instead, so these tests see the bus name and the register addresses
 * the adapter has always had there.
 */
static QTestState *ia64_vpc_start_lsi(const char *extra_args)
{
    return ia64_sdv_start("-machine 460gx,scsi=lsi53c895a -m 256M -S %s",
                          extra_args ?: "");
}

static uint64_t ia64_sparse_io_offset(uint32_t port)
{
    return ((uint64_t)(port >> 2) << 12) | (port & 0xfff);
}

static void vga_index_wr(QTestState *qts, uint16_t port, uint8_t index,
                         uint8_t val)
{
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port), index);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port + 1),
                 val);
}

static uint8_t vga_index_rd(QTestState *qts, uint16_t port, uint8_t index)
{
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port), index);
    return qtest_readb(qts,
                       IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port + 1));
}

/*
 * Configuration space by the machine's own mechanism: CF8/CFC on 460gx (the
 * chipset has nothing else, SSDM 2.3.1), the segment-0 ECAM window on zx1.
 */
static bool ia64_cfg_by_ports(QTestState *qts);
static uint32_t ia64_cfg_readl(QTestState *qts, uint8_t bus, uint8_t dev,
                               uint8_t fn, uint8_t reg);
static uint16_t ia64_cfg_readw(QTestState *qts, uint8_t bus, uint8_t dev,
                               uint8_t fn, uint8_t reg);
static uint8_t ia64_cfg_readb(QTestState *qts, uint8_t bus, uint8_t dev,
                              uint8_t fn, uint8_t reg);
static void ia64_cfg_writel(QTestState *qts, uint8_t bus, uint8_t dev,
                            uint8_t fn, uint8_t reg, uint32_t value);
static void ia64_cfg_writew(QTestState *qts, uint8_t bus, uint8_t dev,
                            uint8_t fn, uint8_t reg, uint16_t value);
static void ia64_cfg_writeb(QTestState *qts, uint8_t bus, uint8_t dev,
                            uint8_t fn, uint8_t reg, uint8_t value);

static void int10_outw(QTestState *qts, uint16_t port, uint16_t value)
{
    qtest_writew(qts, IA64_LEGACY_IO_BASE +
                 ia64_sparse_io_offset(port), value);
}

static uint16_t int10_inw(QTestState *qts, uint16_t port)
{
    return qtest_readw(qts, IA64_LEGACY_IO_BASE +
                       ia64_sparse_io_offset(port));
}

static size_t int10_call(QTestState *qts, TestInt10Registers *regs,
                         uint8_t *response, size_t response_size)
{
    static const size_t register_offsets[] = {
        [TEST_INT10_AX] = offsetof(TestInt10Registers, ax),
        [TEST_INT10_BX] = offsetof(TestInt10Registers, bx),
        [TEST_INT10_CX] = offsetof(TestInt10Registers, cx),
        [TEST_INT10_DX] = offsetof(TestInt10Registers, dx),
        [TEST_INT10_DI] = offsetof(TestInt10Registers, di),
        [TEST_INT10_ES] = offsetof(TestInt10Registers, es),
    };
    size_t word_count;
    size_t i;

    for (i = TEST_INT10_AX; i <= TEST_INT10_ES; i++) {
        uint16_t value;

        memcpy(&value, (uint8_t *)regs + register_offsets[i],
               sizeof(value));
        int10_outw(qts, IA64_INT10_IO_BASE + i * 2, value);
    }
    if (regs->input_signature != 0) {
        int10_outw(qts, IA64_INT10_IO_BASE + TEST_INT10_DATA * 2,
                   (uint16_t)regs->input_signature);
        int10_outw(qts, IA64_INT10_IO_BASE + TEST_INT10_DATA * 2,
                   (uint16_t)(regs->input_signature >> 16));
    }
    int10_outw(qts, IA64_INT10_IO_BASE + TEST_INT10_EXEC * 2,
               IA64_INT10_TRIGGER);
    word_count = int10_inw(qts,
                           IA64_INT10_IO_BASE + TEST_INT10_EXEC * 2);
    g_assert_cmpuint(word_count * 2, <=, response_size);
    for (i = 0; i < word_count; i++) {
        stw_le_p(response + i * 2, int10_inw(
            qts, IA64_INT10_IO_BASE + TEST_INT10_DATA * 2));
    }
    for (i = TEST_INT10_AX; i <= TEST_INT10_ES; i++) {
        uint16_t value = int10_inw(qts,
                                   IA64_INT10_IO_BASE + i * 2);

        memcpy((uint8_t *)regs + register_offsets[i], &value,
               sizeof(value));
    }
    return word_count * 2;
}

static uint32_t int10_far_to_linear(uint32_t pointer)
{
    return (pointer >> 16) * 16 + (pointer & 0xffff);
}

static uint16_t test_vbe_read(QTestState *qts, uint16_t index)
{
    qtest_writew(qts, IA64_LEGACY_IO_BASE + IA64_VBE_IO_INDEX, index);
    return qtest_readw(qts, IA64_LEGACY_IO_BASE + IA64_VBE_IO_DATA);
}

static uint8_t test_vga_indexed_read(QTestState *qts, uint16_t index_port,
                                     uint16_t data_port, uint8_t index)
{
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + index_port, index);
    return qtest_readb(qts, IA64_LEGACY_IO_BASE + data_port);
}

static void test_assert_ppm_pixel(const char *filename, unsigned width,
                                  unsigned height, unsigned x, unsigned y,
                                  uint8_t red, uint8_t green, uint8_t blue)
{
    g_autofree char *contents = NULL;
    g_autoptr(GError) error = NULL;
    const uint8_t *pixel;
    char *end;
    unsigned actual_width;
    unsigned actual_height;
    unsigned maximum;
    gsize length;

    g_assert_true(g_file_get_contents(filename, &contents, &length, &error));
    g_assert_no_error(error);
    g_assert_true(g_str_has_prefix(contents, "P6\n"));
    actual_width = g_ascii_strtoull(contents + 3, &end, 10);
    actual_height = g_ascii_strtoull(end, &end, 10);
    maximum = g_ascii_strtoull(end, &end, 10);
    g_assert_cmpuint(actual_width, ==, width);
    g_assert_cmpuint(actual_height, ==, height);
    g_assert_cmpuint(maximum, ==, 255);
    g_assert_cmpuint(x, <, width);
    g_assert_cmpuint(y, <, height);
    g_assert_cmpuint(length - (end - contents), >,
                     (gsize)width * height * 3);
    g_assert_true(g_ascii_isspace(*end));
    if (*end++ == '\r' && *end == '\n') {
        end++;
    }
    pixel = (const uint8_t *)end + ((gsize)y * width + x) * 3;
    g_assert_cmphex(pixel[0], ==, red);
    g_assert_cmphex(pixel[1], ==, green);
    g_assert_cmphex(pixel[2], ==, blue);
}

static void check_int10_rom(const char *extra, uint16_t device,
                            uint32_t pll_max)
{
    uint8_t rom[IA64_INT10_ROM_SIZE];
    uint8_t zero[IA64_INT10_ROM_SIZE] = { 0 };
    uint8_t vector[4];
    uint32_t vector_linear;
    uint16_t ati_header;
    uint16_t ati_pll;
    unsigned checksum = 0;
    QTestState *qts = ia64_vpc_start(extra);
    size_t i;

    qtest_memread(qts, IA64_INT10_ROM_BASE, rom, sizeof(rom));
    g_assert_cmphex(rom[0], ==, 0x55);
    g_assert_cmphex(rom[1], ==, 0xaa);
    g_assert_cmphex(rom[2], ==, IA64_INT10_ROM_SIZE / 512);
    g_assert_cmphex(lduw_le_p(rom + 0x0d), ==,
                    IA64_INT10_ROM_HANDLER_OFFSET);
    g_assert_cmphex(lduw_le_p(rom + 0x13), ==,
                    IA64_INT10_ROM_BASE >> 4);
    g_assert_cmphex(lduw_le_p(rom + 0x18), ==,
                    IA64_INT10_ROM_PCIR_OFFSET);
    g_assert_cmpmem(rom + IA64_INT10_ROM_PCIR_OFFSET, 4, "PCIR", 4);
    g_assert_cmphex(lduw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 4),
                    ==, 0x1002);
    g_assert_cmphex(lduw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 6),
                    ==, device);
    /* the marker string follows the 0xffff terminator of the mode list */
    for (i = IA64_INT10_ROM_MODES_OFFSET; i + 2 <= sizeof(rom); i += 2) {
        if (lduw_le_p(rom + i) == 0xffff) {
            break;
        }
    }
    g_assert_cmpmem(rom + i + 2, 19, "QEMU IA64 VBE INT10", 19);
    /*
     * ATI's drivers validate the ROM by its signature at 30h before following
     * the pointer chain at 48h; PCIR must therefore stay clear of both.
     */
    g_assert_cmpmem(rom + IA64_INT10_ROM_ATI_SIG_OFFSET, 10,
                    " 761295520", 10);
    g_assert_cmpint(IA64_INT10_ROM_ATI_SIG_OFFSET + 10, <=, 0x48);
    g_assert_cmpint(IA64_INT10_ROM_PCIR_OFFSET, >=, 0x4a);
    ati_header = lduw_le_p(rom + 0x48);
    g_assert_cmphex(ati_header, ==, IA64_INT10_ROM_ATI_HEADER_OFFSET);
    ati_pll = lduw_le_p(rom + ati_header + 0x30);
    g_assert_cmphex(ati_pll, ==, IA64_INT10_ROM_ATI_PLL_OFFSET);
    /*
     * PLL values as published by real Rage 128 Pro BIOSes (identical in the
     * XPERT128 retail, Connect3D AGP and generic PCI dumps): XCLK 120.00 MHz,
     * 29.50 MHz reference with divider 65, 125-400 MHz VCO range.  The GL's
     * PLLs stop at 250 MHz (GCS-C04100 section 4.7).
     */
    g_assert_cmpuint(lduw_le_p(rom + ati_pll + 0x08), ==, 12000);
    g_assert_cmpuint(lduw_le_p(rom + ati_pll + 0x0e), ==, 2950);
    g_assert_cmpuint(lduw_le_p(rom + ati_pll + 0x10), ==, 65);
    g_assert_cmpuint(ldl_le_p(rom + ati_pll + 0x12), ==, 12500);
    g_assert_cmpuint(ldl_le_p(rom + ati_pll + 0x16), ==, pll_max);
    /*
     * The Rage 128 miniport (ati2mpaa) reads 50 bytes of the PLL block and a
     * 12-byte table through header+14h; the fields past +20h decide its
     * memory clock, so they must be published, not left to whatever follows.
     */
    g_assert_cmphex(lduw_le_p(rom + ati_header + 0x14), ==, ati_header);
    g_assert_cmpuint(lduw_le_p(rom + ati_pll + 0x0a), ==, 12000);
    g_assert_cmpuint(ldl_le_p(rom + ati_pll + 0x22), ==, pll_max);
    g_assert_cmpuint(lduw_le_p(rom + ati_pll + 0x2e), ==, pll_max & 0xffff);
    g_assert_cmpuint(lduw_le_p(rom + ati_pll + 0x30), ==, pll_max >> 16);
    g_assert_cmpint(ati_pll + 0x32, <=, IA64_INT10_ROM_HANDLER_OFFSET);
    g_assert_cmpmem(rom + IA64_INT10_ROM_OEM_OFFSET, 13,
                    "QEMU IA64 VBE", 13);
    g_assert_cmphex(lduw_le_p(rom + IA64_INT10_ROM_MODES_OFFSET),
                    ==, 0x100);
    g_assert_cmphex(rom[IA64_INT10_ROM_HANDLER_OFFSET], ==, 0x55);
    g_assert_cmphex(rom[IA64_INT10_ROM_HANDLER_OFFSET + 1], ==, 0x89);
    /* The handler ends in iret (0xcf) and abuts the OEM string at its size. */
    g_assert_cmphex(rom[IA64_INT10_ROM_HANDLER_OFFSET +
                       IA64_INT10_HANDLER_SIZE - 1], ==, 0xcf);
    for (i = 0; i < sizeof(rom); i++) {
        checksum += rom[i];
    }
    g_assert_cmphex(checksum & 0xff, ==, 0);

    qtest_memread(qts, IA64_INT10_VECTOR_ADDR, vector, sizeof(vector));
    g_assert_cmphex(lduw_le_p(vector), ==, IA64_INT10_ROM_HANDLER_OFFSET);
    g_assert_cmphex(lduw_le_p(vector + 2), ==,
                    IA64_INT10_ROM_BASE >> 4);
    vector_linear = lduw_le_p(vector + 2) * 16 + lduw_le_p(vector);
    g_assert_cmphex(vector_linear, ==,
                    IA64_INT10_ROM_BASE + IA64_INT10_ROM_HANDLER_OFFSET);

    qtest_memwrite(qts, IA64_INT10_ROM_BASE, zero, sizeof(zero));
    qtest_memwrite(qts, IA64_INT10_VECTOR_ADDR, zero, sizeof(vector));
    qtest_system_reset(qts);
    qtest_memread(qts, IA64_INT10_ROM_BASE, rom, sizeof(rom));
    qtest_memread(qts, IA64_INT10_VECTOR_ADDR, vector, sizeof(vector));
    g_assert_cmphex(rom[0], ==, 0x55);
    g_assert_cmphex(rom[1], ==, 0xaa);
    g_assert_cmphex(lduw_le_p(vector), ==, IA64_INT10_ROM_HANDLER_OFFSET);
    g_assert_cmphex(lduw_le_p(vector + 2), ==,
                    IA64_INT10_ROM_BASE >> 4);
    qtest_quit(qts);
}

static void test_int10_rom(void)
{
    check_int10_rom("-machine vga=rage128", 0x5046, 40000);
}

/* The 460gx board's own card is the Rage 128 GL AGP. */
static void test_int10_rom_gl(void)
{
    check_int10_rom(NULL, 0x5246, 25000);
}

static void test_int10_vbe_for_device(const char *extra_args)
{
    /* Memory model, then size and position of red, green, blue, reserved. */
    static const struct {
        uint16_t mode;
        uint8_t bpp, model, fields[8];
    } depths[] = {
        { 0x105,  8, 4, { 0 } },
        { 0x116, 15, 6, { 5, 10, 5, 5, 5, 0, 1, 15 } },
        { 0x117, 16, 6, { 5, 11, 6, 5, 5, 0, 0, 0 } },
        { 0x118, 24, 6, { 8, 16, 8, 8, 8, 0, 0, 0 } },
        { 0x144, 32, 6, { 8, 16, 8, 8, 8, 0, 8, 24 } },
    };
    uint8_t response[512];
    TestInt10Registers regs = {
        .ax = 0x4f00,
        .di = 0x0100,
        .es = 0x2000,
    };
    uint32_t modes_linear;
    unsigned checksum = 0;
    size_t length;
    size_t i;
    QTestState *qts = ia64_vpc_start(extra_args);

    length = int10_call(qts, &regs,
                        response, sizeof(response));
    g_assert_cmpuint(length, ==, 256);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmpmem(response, 4, "VESA", 4);

    regs = (TestInt10Registers) {
        .ax = 0x4f00,
        .di = 0x0100,
        .es = 0x2000,
        .input_signature = IA64_VBE2_SIGNATURE,
    };
    length = int10_call(qts, &regs,
                        response, sizeof(response));
    g_assert_cmpuint(length, ==, 512);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmpmem(response, 4, "VESA", 4);
    g_assert_cmphex(lduw_le_p(response + 4), ==, 0x0300);
    g_assert_cmphex(lduw_le_p(response + 18), ==, 256);
    modes_linear = int10_far_to_linear(ldl_le_p(response + 14));
    g_assert_cmphex(modes_linear,
                    ==, IA64_INT10_ROM_BASE + IA64_INT10_ROM_MODES_OFFSET);
    g_assert_cmphex(qtest_readw(qts, modes_linear), ==, 0x100);
    g_assert_cmphex(int10_far_to_linear(ldl_le_p(response + 6)),
                    ==, IA64_INT10_ROM_BASE + IA64_INT10_ROM_OEM_OFFSET);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f01;
    regs.cx = 0x144;
    length = int10_call(qts, &regs,
                        response, sizeof(response));
    g_assert_cmpuint(length, ==, 256);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmphex(lduw_le_p(response) & 0x80, !=, 0);
    g_assert_cmphex(lduw_le_p(response + 16), ==, 4096);
    g_assert_cmphex(lduw_le_p(response + 18), ==, 1024);
    g_assert_cmphex(lduw_le_p(response + 20), ==, 768);
    g_assert_cmphex(response[25], ==, 32);
    g_assert_cmphex((uint32_t)ldl_le_p(response + 40), ==, 0xf0000000U);

    for (i = 0; i < ARRAY_SIZE(depths); i++) {
        memset(&regs, 0, sizeof(regs));
        regs.ax = 0x4f01;
        regs.cx = depths[i].mode;
        length = int10_call(qts, &regs, response, sizeof(response));
        g_assert_cmpuint(length, ==, 256);
        g_assert_cmphex(regs.ax, ==, 0x004f);
        g_assert_cmphex(lduw_le_p(response + 16), ==,
                        1024 * ((depths[i].bpp + 7) / 8));
        g_assert_cmphex(response[25], ==, depths[i].bpp);
        g_assert_cmphex(response[27], ==, depths[i].model);
        g_assert_cmpmem(response + 31, 8, depths[i].fields, 8);

        memset(&regs, 0, sizeof(regs));
        regs.ax = 0x4f02;
        regs.bx = 0x4000 | depths[i].mode;
        int10_call(qts, &regs, response, sizeof(response));
        g_assert_cmphex(regs.ax, ==, 0x004f);
        g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_BPP),
                        ==, depths[i].bpp);

        memset(&regs, 0, sizeof(regs));
        regs.ax = 0x4f03;
        int10_call(qts, &regs, response, sizeof(response));
        g_assert_cmphex(regs.bx, ==, 0x4000 | depths[i].mode);
    }

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f02;
    regs.bx = 0x4143;
    length = int10_call(qts, &regs,
                        response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_XRES), ==, 800);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_YRES), ==, 600);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_BPP), ==, 32);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_ENABLE) & 0x41,
                    ==, 0x41);

    /*
     * A VBE mode-set must also re-enable video output at the VGA attribute
     * controller (Palette-Address-Source, bit 0x20).  Without it QEMU's VGA
     * core forces GMODE_BLANK and the guest desktop, though rendered into
     * VRAM, never reaches the screen.  Reset the attribute flip-flop to the
     * index state (read Input Status 1) and read the index register back.
     */
    qtest_readb(qts, IA64_LEGACY_IO_BASE + VGA_IS1_RC);
    g_assert_cmphex(qtest_readb(qts, IA64_LEGACY_IO_BASE + VGA_ATT_W) &
                    VGA_AR_ENABLE_DISPLAY, ==, VGA_AR_ENABLE_DISPLAY);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f03;
    length = int10_call(qts, &regs,
                        response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmphex(regs.bx, ==, 0x4143);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f06;
    regs.bx = 1;
    length = int10_call(qts, &regs,
                        response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmphex(regs.bx, ==, 3200);
    g_assert_cmphex(regs.cx, ==, 800);
    g_assert_cmphex(regs.dx, >, 600);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f15;
    regs.bx = 1;
    length = int10_call(qts, &regs,
                        response, sizeof(response));
    g_assert_cmpuint(length, ==, 128);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmphex(response[0], ==, 0x00);
    g_assert_cmphex(response[1], ==, 0xff);
    for (i = 0; i < length; i++) {
        checksum += response[i];
    }
    g_assert_cmphex(checksum & 0xff, ==, 0);
    qtest_quit(qts);
}

static void test_int10_vbe(void)
{
    test_int10_vbe_for_device(NULL);
}

static void test_int10_vbe_std(void)
{
    test_int10_vbe_for_device("-vga std");
}

static void test_int10_legacy_for_device(const char *extra_args)
{
    uint8_t response[2];
    uint8_t info[256];
    uint8_t marker[16];
    uint8_t actual[sizeof(marker)];
    uint8_t zero[sizeof(marker)] = { 0 };
    TestInt10Registers regs;
    QTestState *qts = ia64_vpc_start(extra_args);
    g_autofree char *tmpdir = NULL;
    g_autofree char *ppm = NULL;
    g_autoptr(GError) error = NULL;
    size_t length;

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f02;
    regs.bx = 0x4143;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x004f);

    memset(marker, 0xa5, sizeof(marker));
    qtest_memwrite(qts, IA64_VGA_FB_BASE, marker, sizeof(marker));
    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x0012;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_ENABLE), ==, 0);
    g_assert_cmphex(test_vga_indexed_read(qts, VGA_SEQ_I, VGA_SEQ_D,
                                          VGA_SEQ_MEMORY_MODE), ==, 0x06);
    g_assert_cmphex(test_vga_indexed_read(qts, VGA_CRT_IC, VGA_CRT_DC,
                                          VGA_CRTC_H_DISP), ==, 0x4f);
    g_assert_cmphex(test_vga_indexed_read(qts, VGA_CRT_IC, VGA_CRT_DC,
                                          VGA_CRTC_V_DISP_END), ==, 0xdf);
    g_assert_cmphex(test_vga_indexed_read(qts, VGA_GFX_I, VGA_GFX_D,
                                          VGA_GFX_MISC), ==, 0x05);
    qtest_memread(qts, IA64_VGA_FB_BASE, actual, sizeof(actual));
    g_assert_cmpmem(actual, sizeof(actual), zero, sizeof(zero));
    g_assert_cmphex(qtest_readb(qts, IA64_BDA_VIDEO_MODE), ==, 0x12);
    g_assert_cmphex(qtest_readw(qts, IA64_BDA_VIDEO_COLUMNS), ==, 80);
    g_assert_cmphex(qtest_readw(qts, IA64_BDA_VIDEO_PAGE_SIZE), ==,
                    0xa000);
    g_assert_cmphex(qtest_readb(qts, IA64_BDA_VIDEO_ROWS), ==, 29);
    g_assert_cmphex(qtest_readw(qts, IA64_BDA_CHARACTER_HEIGHT), ==, 16);
    g_assert_cmphex(qtest_readb(qts, IA64_BDA_VIDEO_CONTROL), ==, 0x60);

    /* Match bootvid.dll's planar write path and verify actual scanout. */
    qtest_writeb(qts, IA64_VGA_LEGACY_BASE, 0xff);
    tmpdir = g_dir_make_tmp("ia64-int10-legacy-XXXXXX", &error);
    g_assert_no_error(error);
    g_assert_nonnull(tmpdir);
    ppm = g_build_filename(tmpdir, "mode12.ppm", NULL);
    qtest_qmp_assert_success(qts,
                             "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    test_assert_ppm_pixel(ppm, 640, 480, 0, 0, 0xff, 0xff, 0xff);
    test_assert_ppm_pixel(ppm, 640, 480, 8, 0, 0, 0, 0);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x0f00;
    regs.bx = 0xabcd;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x5012);
    g_assert_cmphex(regs.bx, ==, 0x00cd);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f02;
    regs.bx = 0x4143;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    memset(marker, 0x5a, sizeof(marker));
    qtest_memwrite(qts, IA64_VGA_FB_BASE, marker, sizeof(marker));

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x0092;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    qtest_memread(qts, IA64_VGA_FB_BASE, actual, sizeof(actual));
    g_assert_cmpmem(actual, sizeof(actual), marker, sizeof(marker));
    g_assert_cmphex(qtest_readb(qts, IA64_BDA_VIDEO_CONTROL), ==, 0xe0);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x0f00;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x5012);

    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x4f02;
    regs.bx = 0x4143;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_XRES), ==, 800);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_YRES), ==, 600);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_BPP), ==, 32);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_ENABLE) & 0x41,
                    ==, 0x41);
    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x0f00;
    length = int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmpuint(length, ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x5003);

    /* VBE mode 102h: 800x600 in the four VGA planes. */
    regs = (TestInt10Registers) { .ax = 0x4f01, .cx = 0x102 };
    length = int10_call(qts, &regs, info, sizeof(info));
    g_assert_cmpuint(length, ==, sizeof(info));
    g_assert_cmphex(regs.ax, ==, 0x004f);
    g_assert_cmphex(lduw_le_p(info), ==, 0x001b);
    g_assert_cmpuint(lduw_le_p(info + 16), ==, 100);
    g_assert_cmpuint(info[24], ==, 4);
    g_assert_cmpuint(info[25], ==, 4);
    g_assert_cmpuint(info[27], ==, 3);
    regs = (TestInt10Registers) { .ax = 0x4f02, .bx = 0x4102 };
    int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmphex(regs.ax, ==, 0x014f);
    regs = (TestInt10Registers) { .ax = 0x4f02, .bx = 0x0102 };
    int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmphex(regs.ax, ==, 0x004f);
    regs = (TestInt10Registers) { .ax = 0x4f03 };
    int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmphex(regs.bx, ==, 0x0102);
    qtest_writeb(qts, IA64_VGA_LEGACY_BASE + 599 * 100 + 99, 0x01);
    qtest_qmp_assert_success(qts,
                             "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    test_assert_ppm_pixel(ppm, 800, 600, 798, 599, 0, 0, 0);
    test_assert_ppm_pixel(ppm, 800, 600, 799, 599, 0xff, 0xff, 0xff);
    qtest_quit(qts);

    g_assert_cmpint(g_unlink(ppm), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

static void test_int10_legacy(void)
{
    test_int10_legacy_for_device(NULL);
}

static void test_int10_legacy_std(void)
{
    test_int10_legacy_for_device("-vga std");
}

/*
 * The zx1 board's PM block sits in the PDH, as the vendor FADT names it in
 * its extended (SystemMemory) fields, in a different order from the shared
 * core's layout.  ACPI.sys writes SCI_EN there and then spins on the
 * readback (WSRV03/base/busdrv/acpi/driver/shared/acpienbl.c:99), so each
 * alias must outrank the PDH block that decodes the same addresses.  The
 * stand-in I/O block at 2000h is gone: nothing answers its ports.
 */
static void test_acpi_pm_mmio(void)
{
    const uint64_t cnt = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_CNT;
    const uint64_t evt = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_EVT;
    const uint64_t tmr = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM_TMR;
    const uint64_t old_cnt = IA64_LEGACY_IO_BASE +
                             ia64_sparse_io_offset(0x2000 +
                                                   IA64_ACPI_PM1_CNT_OFFSET);
    QTestState *qts = ia64_vpc_start_zx1(NULL);
    uint32_t ticks;

    /*
     * No SMI command port, so SCI_EN is "wired to read as 1 and ignore
     * writes" (ACPI 2.0 4.7.2.5); a byte write leaves the other byte.
     */
    g_assert_cmphex(qtest_readw(qts, cnt), ==, 1);
    qtest_writew(qts, cnt, 0x1400);
    g_assert_cmphex(qtest_readw(qts, cnt), ==, 0x1401);
    qtest_writeb(qts, cnt, 0);
    g_assert_cmphex(qtest_readw(qts, cnt), ==, 0x1401);
    qtest_writeb(qts, cnt + 1, 0);
    g_assert_cmphex(qtest_readw(qts, cnt), ==, 1);
    g_assert_cmphex(qtest_readw(qts, old_cnt), ==, 0xffff);

    /* The event alias spans the status/enable pair; write the enable half. */
    qtest_writew(qts, evt + IA64_ACPI_PM1_EVT_EN_OFFSET,
                 IA64_ACPI_PM1_EVT_TMR_EN);
    g_assert_cmphex(qtest_readw(qts, evt + IA64_ACPI_PM1_EVT_EN_OFFSET), ==,
                    IA64_ACPI_PM1_EVT_TMR_EN);

    /*
     * The timer alias must reach the PM timer itself, which runs at
     * 3.579545 MHz: one millisecond of virtual time is about 3580 ticks.
     */
    ticks = qtest_readl(qts, tmr);
    qtest_clock_step(qts, 1000 * 1000);
    ticks = qtest_readl(qts, tmr) - ticks;
    g_assert_cmpuint(ticks, >, 3400);
    g_assert_cmpuint(ticks, <, 3800);
    ticks = qtest_readl(qts, tmr);
    g_assert_cmphex(qtest_readb(qts, tmr + 1), ==, (ticks >> 8) & 0xff);
    qtest_quit(qts);
}

/*
 * GPE0 and GPE1 follow PM1a_CNT, each two status bytes and two enable
 * bytes (the vendor FADT's GPE0_BLK_LEN and GPE1_BLK_LEN 4).  No board
 * event raises a status bit; the enables keep what is written.
 */
static void test_acpi_pdh_gpe(void)
{
    const uint64_t gpe0 = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_GPE0;
    const uint64_t gpe1 = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_GPE1;
    QTestState *qts = ia64_vpc_start_zx1(NULL);

    g_assert_cmphex(qtest_readl(qts, gpe0), ==, 0);
    g_assert_cmphex(qtest_readl(qts, gpe1), ==, 0);
    qtest_writew(qts, gpe0 + 2, 0x8001);
    qtest_writew(qts, gpe1 + 2, 0x0110);
    qtest_writew(qts, gpe0, 0xffff);
    g_assert_cmphex(qtest_readl(qts, gpe0), ==, 0x80010000);
    g_assert_cmphex(qtest_readl(qts, gpe1), ==, 0x01100000);
    g_assert_cmphex(qtest_readb(qts, gpe1 + 3), ==, 0x01);
    qtest_quit(qts);
}

/*
 * The rx2600's PM timer counts 32 bits, and the PM1_EN bits it lacks read
 * back 0 (rx2600 capture 2026-10-03).  Its bit 31 sets no TMR_STS
 * (longspeak.c).
 */
static void test_acpi_pm_timer_ext(void)
{
    const uint64_t evt = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_EVT;
    const uint64_t tmr = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM_TMR;
    QTestState *qts = ia64_vpc_start_zx1(NULL);

    g_assert_cmphex(qtest_readw(qts, evt) & 1, ==, 0);
    qtest_writew(qts, evt + IA64_ACPI_PM1_EVT_EN_OFFSET, 0xffff);
    g_assert_cmphex(qtest_readw(qts, evt + IA64_ACPI_PM1_EVT_EN_OFFSET), ==,
                    0x0721);
    qtest_writew(qts, evt + IA64_ACPI_PM1_EVT_EN_OFFSET, 0);

    /* Five seconds are 17.9 million ticks, past a 24-bit counter. */
    qtest_clock_step(qts, 5 * 1000LL * 1000 * 1000);
    g_assert_cmphex(qtest_readl(qts, tmr), >, 0x00ffffff);
    g_assert_cmphex(qtest_readw(qts, evt) & 1, ==, 0);

    qtest_clock_step(qts, 600 * 1000LL * 1000 * 1000);
    g_assert_cmphex(qtest_readl(qts, tmr), >=, 0x80000000);
    g_assert_cmphex(qtest_readw(qts, evt) & 1, ==, 0);
    qtest_quit(qts);
}

/*
 * The firmware defaults record the machine seeds into the NVRAM store from
 * its options (console policy, IDE DMA, boot timeout, memory-map quirks);
 * read back from the flash's NVRAM sector.
 */
static void assert_nvram_defaults(QTestState *qts, uint64_t console,
                                  uint64_t ide_dma, uint64_t timeout,
                                  uint64_t quirks)
{
    IA64NvramDefaults defaults;

    g_assert_cmpuint(sizeof(defaults), ==, 48);
    qtest_memread(qts, IA64_NVRAM_BASE + IA64_NVRAM_DEFAULTS_OFFSET,
                  &defaults, sizeof(defaults));
    g_assert_cmphex(le64_to_cpu(defaults.Magic), ==,
                    IA64_NVRAM_DEFAULTS_MAGIC);
    g_assert_cmphex(le64_to_cpu(defaults.Version), ==,
                    IA64_NVRAM_DEFAULTS_VERSION);
    g_assert_cmphex(le64_to_cpu(defaults.ConsolePolicy), ==, console);
    g_assert_cmphex(le64_to_cpu(defaults.IdeDmaEnabled), ==, ide_dma);
    g_assert_cmphex(le64_to_cpu(defaults.BootTimeout), ==, timeout);
    g_assert_cmphex(le64_to_cpu(defaults.MapQuirkDisable), ==, quirks);
}

#define IA64_TEST_QUIRKS_DEFAULT \
    (IA64_FW_QUIRK_ACPI_LOW_ISLAND | IA64_FW_QUIRK_SCRATCH_2G | \
     IA64_FW_QUIRK_LOW_BOUNDARIES | IA64_FW_QUIRK_LOW_ANCHOR | \
     IA64_FW_QUIRK_ANCHOR_VERSION_SNIFF)

/* The RTC battery area the sdv board keeps after its flash image. */
#define IA64_RTC_BATTERY_SIZE   512

/*
 * A synthetic flash image large enough to carry the NVRAM sector at
 * 0xFFF90000: 512 KiB ending at 4 GiB, with a reset pointer block and a
 * FIT header, all erased otherwise but for the defaults record's magic.
 */
static char *ia64_make_nvram_flash_image(const char *tmpdir)
{
    const uint64_t image_size = 0x80000;
    const uint64_t base = 0x100000000ULL - image_size;
    const uint64_t fit_addr = 0x100000000ULL - 0x10000;   /* clear of the sector */
    const uint64_t sale_addr = base + 0x8000;
    g_autofree uint8_t *image = g_malloc(image_size);
    g_autoptr(GError) error = NULL;
    char *path = g_build_filename(tmpdir, "flash.bin", NULL);
    uint8_t *fit;

    memset(image, 0xff, image_size);
    fit = image + (fit_addr - base);
    /* Header, a 64 KiB code component at the base, the NVRAM block, unused. */
    memcpy(fit, "_FIT_   ", 8);
    stq_le_p(fit + 8, 0x0100000000000004ULL);
    stq_le_p(fit + 16, base);
    stq_le_p(fit + 24, 0x0190010000001000ULL);
    stq_le_p(fit + 32, IA64_NVRAM_BASE);
    stq_le_p(fit + 40, 0x019e010000001000ULL);
    stq_le_p(fit + 48, 0);
    stq_le_p(fit + 56, 0x00ff000000000000ULL);
    stq_le_p(image, 0x0123456789abcdefULL);            /* component content */
    stq_le_p(image + image_size - 32, (1ULL << 63) | fit_addr);
    stq_le_p(image + image_size - 24, (1ULL << 63) | sale_addr);
    /* The defaults record's magic: the machine refreshes the record. */
    stq_le_p(image + (IA64_NVRAM_BASE - base) + IA64_NVRAM_DEFAULTS_OFFSET,
             IA64_NVRAM_DEFAULTS_MAGIC);
    stq_le_p(image + (IA64_NVRAM_BASE - base) + IA64_NVRAM_DEFAULTS_OFFSET +
             8, IA64_NVRAM_DEFAULTS_VERSION);
    g_assert_true(g_file_set_contents(path, (char *)image, image_size,
                                      &error));
    return path;
}

/*
 * BIOS_WEN of the 460GX's south bridge (4Eh bit 2, SSDM 11.1.11): out of
 * reset it is clear, and no write reaches the flash.
 */
static void ia64_460gx_bios_wen(QTestState *qts, uint16_t value)
{
    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, 0, 0x4e, value);
}

/* Place the bridge's ACPI block as firmware does: base, then enable. */
static void ia64_460gx_acpi_init(QTestState *qts)
{
    ia64_cfg_writel(qts, 0, IA64_460GX_IFB_SLOT, 0, 0x40,
                    IA64_460GX_ACPI_PM_IO_BASE);
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, 0x44, 0x01);
}

/*
 * The 82802AC's block lock register: command 91h at the block base, then
 * the lock value at base+2 (00h unlocked).  Blocks are locked out of reset.
 */
static void ia64_flash_unlock_block(QTestState *qts, uint64_t block)
{
    qtest_writeb(qts, block, 0x91);
    qtest_writeb(qts, block + 2, 0x00);
}

/* Program one byte through the flash's command interface (40h, data). */
static void ia64_flash_program_byte(QTestState *qts, uint64_t addr,
                                    uint8_t value)
{
    qtest_writeb(qts, addr, 0x40);
    qtest_writeb(qts, addr, value);
}

/* Start 460gx on a synthetic flash image that carries the record's magic. */
static QTestState *ia64_vpc_start_with_nvram_flash(const char *machine_opts,
                                                   char **tmpdir_out,
                                                   char **flash_out)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *quoted = NULL;
    char *tmpdir = g_dir_make_tmp("ia64-vpc-flash-XXXXXX", &error);
    char *flash;

    g_assert_no_error(error);
    flash = ia64_make_nvram_flash_image(tmpdir);
    quoted = g_shell_quote(flash);
    *tmpdir_out = tmpdir;
    *flash_out = flash;
    return qtest_initf("-machine 460gx,nvram=none%s -bios %s -m 256M -S",
                       machine_opts, quoted);
}

static void ia64_vpc_drop_nvram_flash(char *tmpdir, char *flash)
{
    g_assert_cmpint(g_unlink(flash), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
    g_free(flash);
    g_free(tmpdir);
}

static void test_nvram_defaults(void)
{
    char *tmpdir, *flash;
    QTestState *qts = ia64_vpc_start_with_nvram_flash("", &tmpdir, &flash);

    assert_nvram_defaults(qts, IA64_FW_CONSOLE_VGA, 1,
                          IA64_FW_BOOT_TIMEOUT_WAIT_FOREVER,
                          IA64_TEST_QUIRKS_DEFAULT);
    qtest_quit(qts);
    ia64_vpc_drop_nvram_flash(tmpdir, flash);
}

/* A minimal flash image: a FIT and the two reset pointers, nothing else. */
static char *ia64_vpc_write_flash_image(const char *dir, uint64_t size)
{
    const uint64_t base = 0x100000000ULL - size;
    const uint64_t fit = base + 0x10000;
    g_autofree uint8_t *image = g_malloc(size);
    g_autoptr(GError) error = NULL;
    char *path = g_build_filename(dir, "flash.bin", NULL);

    memset(image, 0xff, size);
    memcpy(image + (fit - base), "_FIT_   ", 8);
    stq_le_p(image + (fit - base) + 8, 0x0100000000000010ULL);
    stq_le_p(image + size - 32, (1ULL << 63) | fit);
    stq_le_p(image + size - 24, (1ULL << 63) | base);
    g_assert_true(g_file_set_contents(path, (char *)image, size, &error));
    g_assert_no_error(error);
    return path;
}

/*
 * The boot flash parts of the SDV, as a probe reads them: Intel 82802AC
 * Firmware Hubs (device 0xAC, 64 KiB blocks, every block write-locked out of
 * reset), as many 1 MiB parts as the image needs.  Read-identifier and query
 * answers repeat every 256 bytes, so the window below 4 GiB serves whatever
 * the image size puts at the bottom of the parts.
 */
static void test_flash_part_sdv(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-flash-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    const uint64_t win = 0x100000000ULL - 0x100;
    QTestState *qts;

    g_assert_no_error(error);
    path = ia64_vpc_write_flash_image(tmpdir, 0x400000);
    quoted = g_shell_quote(path);
    qts = qtest_initf("-machine 460gx -bios %s -m 256M -S", quoted);

    qtest_writeb(qts, win, 0x90);
    g_assert_cmphex(qtest_readb(qts, win), ==, 0xff);
    ia64_460gx_bios_wen(qts, 0x0004);
    qtest_writeb(qts, win, 0x90);
    g_assert_cmphex(qtest_readb(qts, win), ==, 0x89);          /* Intel */
    g_assert_cmphex(qtest_readb(qts, win + 1), ==, 0xac);
    qtest_writeb(qts, win, 0x98);
    g_assert_cmphex(qtest_readb(qts, win + 0x10), ==, 'Q');
    g_assert_cmphex(qtest_readb(qts, win + 0x11), ==, 'R');
    g_assert_cmphex(qtest_readb(qts, win + 0x12), ==, 'Y');
    g_assert_cmphex(qtest_readb(qts, win + 0x27), ==, 22);
    g_assert_cmphex(qtest_readb(qts, win + 0x2c), ==, 1);   /* one region */
    g_assert_cmphex(qtest_readb(qts, win + 0x2d), ==, 64 - 1);
    g_assert_cmphex(qtest_readb(qts, win + 0x2f), ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, win + 0x30), ==, 0x01);
    qtest_writeb(qts, win, 0xff);

    /* A part that locks out of reset takes no program until it is unlocked. */
    qtest_writeb(qts, win + 0x80, 0x40);
    qtest_writeb(qts, win + 0x80, 0x5a);
    qtest_writeb(qts, win, 0xff);
    g_assert_cmphex(qtest_readb(qts, win + 0x80), ==, 0xff);
    /* Nor through the write buffer, which reports SR.4 and SR.1. */
    qtest_writeb(qts, win, 0x50);
    qtest_writeb(qts, win + 0x80, 0xe8);
    qtest_writeb(qts, win + 0x80, 0x01);
    qtest_writeb(qts, win + 0x80, 0x5a);
    qtest_writeb(qts, win + 0x81, 0x5a);
    qtest_writeb(qts, win + 0x80, 0xd0);
    qtest_writeb(qts, win, 0x70);
    g_assert_cmphex(qtest_readb(qts, win), ==, 0x92);
    qtest_writeb(qts, win, 0xff);
    g_assert_cmphex(qtest_readb(qts, win + 0x80), ==, 0xff);
    ia64_flash_unlock_block(qts, 0x100000000ULL - 0x10000);
    ia64_flash_program_byte(qts, win + 0x80, 0x5a);

    /*
     * Block erase needs its second cycle: 20h without D0h erases nothing
     * and reports SR.5 with SR.4 (82802AC data sheet, Tables 2 and 3).
     */
    qtest_writeb(qts, win, 0x50);
    qtest_writeb(qts, win, 0x20);
    qtest_writeb(qts, win, 0x00);
    g_assert_cmphex(qtest_readb(qts, win), ==, 0xb0);
    qtest_writeb(qts, win, 0x50);
    qtest_writeb(qts, win, 0xff);
    g_assert_cmphex(qtest_readb(qts, win + 0x80), ==, 0x5a);
    qtest_writeb(qts, win, 0x20);
    qtest_writeb(qts, win, 0xd0);
    g_assert_cmphex(qtest_readb(qts, win), ==, 0x80);
    qtest_writeb(qts, win, 0xff);
    g_assert_cmphex(qtest_readb(qts, win + 0x80), ==, 0xff);
    qtest_quit(qts);

    g_unlink(path);
    g_rmdir(tmpdir);
}

/*
 * The vendor firmware's DSDT declares _S5 as SLP_TYP 5 and the box has no
 * other sleep state, so that store with SLP_EN must end the machine: a store
 * the chipset ignores leaves Windows' HAL to reboot through EFI ResetSystem
 * instead.  The PM block answers in the PDH as well as in I/O space.
 */
static void test_longspeak_s5_power_off(void)
{
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    const uint64_t cnt = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_CNT;

    /* A sleep type the board does not have leaves the machine running. */
    qtest_writew(qts, cnt, (3 << 10) | (1 << 13));
    g_assert_cmphex(qtest_readw(qts, cnt) & (1 << 13), ==, 0);
    qtest_writew(qts, cnt, (5 << 10) | (1 << 13));
    qtest_qmp_eventwait(qts, "SHUTDOWN");
    qtest_quit(qts);
}

/*
 * The Firmware Hub's register space, 4 MiB below its array (82802AB/AC data
 * sheet, Table 5 and 4.9): writes to it need no BIOS_WEN.  A 0-to-1 step of
 * BIOS_WEN under BIOS Lock Enable sets BIOSWEN_STS and asserts SMI#, which
 * clears EOS (SSDM 11.1.11, 11.2.8).
 */
static void test_flash_registers_sdv(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-flash-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    const uint64_t block = 0xfffd0000, lock = 0xffbd0002, rng = 0xffbc015f;
    const uint64_t glbctl = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x0a1a);
    const uint64_t glbsts = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x0a1c);
    QTestState *qts;
    unsigned int i;
    uint8_t any = 0;

    g_assert_no_error(error);
    path = ia64_vpc_write_flash_image(tmpdir, 0x400000);
    quoted = g_shell_quote(path);
    qts = qtest_initf("-machine 460gx -bios %s -m 256M -S", quoted);

    g_assert_cmphex(qtest_readb(qts, lock), ==, 0x01);
    qtest_writeb(qts, lock, 0x00);
    ia64_flash_program_byte(qts, block, 0x5a);
    g_assert_cmphex(qtest_readb(qts, block), ==, 0xff);
    ia64_460gx_bios_wen(qts, 0x0004);
    ia64_flash_program_byte(qts, block, 0x5a);
    qtest_writeb(qts, block, 0xff);
    g_assert_cmphex(qtest_readb(qts, block), ==, 0x5a);

    /* A read-locked block reads 00h, and lock-down holds until the reset. */
    qtest_writeb(qts, lock, 0x04);
    g_assert_cmphex(qtest_readl(qts, block), ==, 0);
    g_assert_cmphex(qtest_readb(qts, block + 0x10000), ==, 0xff);
    qtest_writeb(qts, lock, 0x00);
    g_assert_cmphex(qtest_readb(qts, block), ==, 0x5a);
    qtest_writeb(qts, lock, 0x06);
    qtest_writeb(qts, lock, 0x00);
    g_assert_cmphex(qtest_readb(qts, lock), ==, 0x06);
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readb(qts, lock), ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, block), ==, 0x5a);

    g_assert_cmphex(qtest_readb(qts, rng), ==, 0x40);
    g_assert_cmphex(qtest_readb(qts, rng + 1), ==, 0x00);
    qtest_writeb(qts, rng, 0x01);
    g_assert_cmphex(qtest_readb(qts, rng), ==, 0x41);
    g_assert_cmphex(qtest_readb(qts, rng + 1), ==, 0x01);
    for (i = 0; i < 64; i++) {
        any |= qtest_readb(qts, rng + 2);
    }
    g_assert_cmphex(any, !=, 0);

    ia64_460gx_acpi_init(qts);
    ia64_460gx_bios_wen(qts, 0x0004);
    g_assert_cmphex(qtest_readw(qts, glbctl), ==, 0x0008);
    g_assert_cmphex(qtest_readw(qts, glbsts), ==, 0x0000);
    ia64_460gx_bios_wen(qts, 0x8000);
    ia64_460gx_bios_wen(qts, 0x8004);
    g_assert_cmphex(qtest_readw(qts, glbctl), ==, 0x0000);
    g_assert_cmphex(qtest_readw(qts, glbsts), ==, 0x0200);
    qtest_quit(qts);
    g_unlink(path);
    g_rmdir(tmpdir);
}

/*
 * The BMC's tokens and its logs follow the battery-backed part in a zx1
 * `nvram=` file.
 */
#define IA64_PDH_STORE_BMC      0x1000U
#define IA64_PDH_STORE_LOGS     0x6000U
#define IA64_PDH_STORE_SIZE     (IA64_PDH_BBSRAM_SIZE + IA64_PDH_STORE_BMC + \
                                 IA64_PDH_STORE_LOGS)

/*
 * The zx1 board keeps both firmwares' settings in the PDH battery-backed
 * SRAM, so `nvram=` images that part: a new file is created blank, what the
 * guest leaves in the part is in the file at the next start, and a file of
 * any other size belongs to another part and is refused.
 */
static void test_pdh_store_persists(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-store-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    g_autofree char *contents = NULL;
    const uint64_t last = IA64_PDH_BBSRAM_BASE + IA64_PDH_BBSRAM_SIZE - 8;
    gsize length = 0;
    QTestState *qts;

    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "zx1.nvram", NULL);
    quoted = g_shell_quote(path);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_BBSRAM_BASE), ==, 0);
    qtest_writeq(qts, IA64_PDH_BBSRAM_BASE, 0x4e564d2054494e49ULL);
    qtest_writeq(qts, last, 0x1122334455667788ULL);
    qtest_quit(qts);

    g_assert_true(g_file_get_contents(path, &contents, &length, &error));
    g_assert_cmpuint(length, ==, IA64_PDH_STORE_SIZE);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_BBSRAM_BASE), ==,
                    0x4e564d2054494e49ULL);
    g_assert_cmphex(qtest_readq(qts, last), ==, 0x1122334455667788ULL);
    qtest_quit(qts);

    /* The volatile SRAM above the part is not in the file. */
    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    qtest_writeq(qts, IA64_PDH_SRAM_BASE, 0x5555555555555555ULL);
    qtest_quit(qts);
    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_SRAM_BASE), ==, 0);
    qtest_quit(qts);

    /* A file of just the part, from before the BMC kept its tokens. */
    g_assert_true(g_file_set_contents(path, contents, IA64_PDH_BBSRAM_SIZE,
                                      &error));
    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    g_assert_cmphex(qtest_readq(qts, last), ==, 0x1122334455667788ULL);
    qtest_quit(qts);
    g_free(contents);
    g_assert_true(g_file_get_contents(path, &contents, &length, &error));
    g_assert_cmpuint(length, ==, IA64_PDH_STORE_SIZE);

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/* The zx1 machine writes the zx1 firmware personality. */

/*
 * The zx1 LBA advertises an AGP capability exactly where Linux hp-agp
 * (drivers/char/agp/hp-agp.c) reads it: PCI_STATUS(0x06) with the capability
 * list bit set, the cap-list pointer at 0x34 -> 0x60, the AGP capability
 * (id 0x02) at 0x60, AGP status at 0x64, and a writable AGP command at 0x68.
 * These are the config reads hp_zx1_lba_init()/hp_zx1_lba_find_capability()
 * perform against the ioremapped LBA CSR block.
 */

static void test_lba_agp_capability(void)
{
    const uint64_t lba = IA64_LBA_CSR_BASE;
    QTestState *qts = qtest_init("-machine zx1,backplane=agp,vga=rage128gl "
                                 "-m 256M -S");

    ia64_zx1_open_rope_window(qts);

    /* PCI_STATUS: capability-list bit (0x10) present (reset value 0x02b0). */
    g_assert_cmphex(qtest_readw(qts, lba + PCI_STATUS), ==,
                    IA64_LBA_PCI_STATUS_RESET);
    g_assert_cmphex(qtest_readw(qts, lba + PCI_STATUS) & PCI_STATUS_CAP_LIST,
                    ==, PCI_STATUS_CAP_LIST);
    /* Capability-list pointer points at the AGP capability. */
    g_assert_cmphex(qtest_readb(qts, lba + PCI_CAPABILITY_LIST), ==,
                    IA64_LBA_AGP_CAP_OFFSET);
    /* AGP capability id (0x02) at the advertised offset. */
    g_assert_cmphex(qtest_readb(qts, lba + IA64_LBA_AGP_CAP_OFFSET), ==,
                    PCI_CAP_ID_AGP);
    g_assert_cmphex(qtest_readl(qts, lba + IA64_LBA_AGP_CAP_OFFSET) & 0xff, ==,
                    PCI_CAP_ID_AGP);
    /* AGP status (mode) at cap + 4, from the upstream IOA model. */
    g_assert_cmphex(qtest_readl(qts, lba + IA64_LBA_AGP_CAP_OFFSET + 4), ==,
                    (uint32_t)(IA64_LBA_AGP_CAPABILITY >> 32));
    /* AGP command (cap + 8) is writable, masked to IA64_LBA_AGP_COMMAND_WRITABLE. */
    qtest_writel(qts, lba + IA64_LBA_AGP_CAP_OFFSET + 8, 0xffffffffu);
    g_assert_cmphex(qtest_readl(qts, lba + IA64_LBA_AGP_CAP_OFFSET + 8), ==,
                    (uint32_t)IA64_LBA_AGP_COMMAND_WRITABLE);
    /* Mercury identity registers a driver reads to recognise the bridge. */
    /* FUNCTION_ID (0x00): HP vendor 0x103c, device 0x122e. */
    g_assert_cmphex(qtest_readw(qts, lba + 0x00), ==, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readw(qts, lba + 0x02), ==, IA64_LBA_DEVICE_ID);
    /* FUNCTION_CLASS (0x08): host-bridge class 0x060000, revision 0x32. */
    g_assert_cmphex(qtest_readl(qts, lba + 0x08), ==,
                    (uint32_t)(IA64_LBA_REVISION | (IA64_LBA_CLASS_CODE << 8)));
    /*
     * BUS_NUMBER (0x58): secondary and subordinate, R/W, reset 0 (ioa ERS
     * 8.10).  The vendor firmware writes 0x3f20 here.
     */
    g_assert_cmphex(qtest_readw(qts, lba + 0x58), ==, 0);
    qtest_writew(qts, lba + 0x58, 0x3f20);
    g_assert_cmphex(qtest_readw(qts, lba + 0x58), ==, 0x3f20);

    /* Control/decode registers: real Mercury reset values (AGP mode). */
    /* ARBITRATION_MASK (0x80): reset 0x01; writable 0x7f, but the F bit (0x40)
     * is writable only in six-masters mode (our BUS_MODE is AGP) -> 0x3f. */
    g_assert_cmphex(qtest_readl(qts, lba + 0x80), ==, 0x01);
    qtest_writel(qts, lba + 0x80, 0xffffffffu);
    g_assert_cmphex(qtest_readl(qts, lba + 0x80), ==, 0x3f);
    /* STATUS_CONTROL/SIC (0x108): the bus is not held in reset, so RC is 0. */
    g_assert_cmphex(qtest_readl(qts, lba + 0x10c) & 1u, ==, 0u);
    /*
     * The error log clears as ERS 8.2.1 describes: CL takes only where CE was
     * already set, a read of CL says whether the clear worked, and the clear
     * consumes the enable.  The vendor firmware sets CE, writes CL back on
     * top of the CE it reads, and waits for CL set with CE clear.
     */
    qtest_writeq(qts, lba + 0x108, (1 << 6) | (1 << 4));
    g_assert_cmphex(qtest_readq(qts, lba + 0x108), ==,
                    (1 << 6));
    qtest_writeq(qts, lba + 0x108, (1 << 6) | (1 << 5));
    g_assert_cmphex(qtest_readq(qts, lba + 0x108), ==,
                    (1 << 6) | (1 << 5));
    qtest_writeq(qts, lba + 0x108, (1 << 6) | (1 << 5) | (1 << 4));
    g_assert_cmphex(qtest_readq(qts, lba + 0x108), ==,
                    (1 << 6) | (1 << 4));
    /* A second clear finds no enable left and says so. */
    qtest_writeq(qts, lba + 0x108, (1 << 6) | (1 << 4));
    g_assert_cmphex(qtest_readq(qts, lba + 0x108), ==,
                    (1 << 6));
    /* LMMIO_BASE (0x200) reset 0x80000000; SLAVE_CONTROL (0x278) reset 0x6. */
    g_assert_cmphex(qtest_readl(qts, lba + 0x200), ==, 0x80000000u);
    g_assert_cmphex(qtest_readl(qts, lba + 0x278), ==, 0x6);
    /* SAL_B's bit 31 stays, as on the rx2600: 0x80002006. */
    qtest_writel(qts, lba + 0x278, 0x80002006u);
    g_assert_cmphex(qtest_readl(qts, lba + 0x278), ==, 0x80002006u);
    /*
     * The PCI face (ERS 8.2, 8.3, 10.2, 10.3): four command bits, the line
     * size and latency timer, the arbiter mode and its latency timer, all
     * from 0; the rx2600's rope 0 reads 0x0146, 0x20, 0x80, 0x20000, 0x40.
     */
    g_assert_cmphex(qtest_readw(qts, lba + PCI_COMMAND), ==, 0);
    qtest_writew(qts, lba + PCI_COMMAND, 0xffff);
    g_assert_cmphex(qtest_readw(qts, lba + PCI_COMMAND), ==, 0x0146);
    g_assert_cmphex(qtest_readw(qts, lba + PCI_STATUS), ==,
                    IA64_LBA_PCI_STATUS_RESET);
    qtest_writeb(qts, lba + PCI_CACHE_LINE_SIZE, 0x20);
    qtest_writeb(qts, lba + PCI_LATENCY_TIMER, 0x80);
    g_assert_cmphex(qtest_readq(qts, lba + 0x08), ==,
                    0x0000802000000000ULL | IA64_LBA_REVISION |
                    (IA64_LBA_CLASS_CODE << 8));
    /* SAL_B writes both registers whole (FFEB2596); neither takes the other. */
    qtest_writeq(qts, lba + 0x08, 0x0000402006000032ULL);
    g_assert_cmphex(qtest_readw(qts, lba + PCI_COMMAND), ==, 0x0146);
    qtest_writeq(qts, lba + 0x00, 0x0000014600000000ULL);
    g_assert_cmphex(qtest_readb(qts, lba + PCI_LATENCY_TIMER), ==, 0x40);
    g_assert_cmphex(qtest_readq(qts, lba + 0x90), ==, 0);
    g_assert_cmphex(qtest_readq(qts, lba + 0x98), ==, 0);
    qtest_writeq(qts, lba + 0x90, UINT64_MAX);
    qtest_writeq(qts, lba + 0x98, UINT64_MAX);
    g_assert_cmphex(qtest_readq(qts, lba + 0x90), ==, 0x00ff0000);
    g_assert_cmphex(qtest_readq(qts, lba + 0x98), ==, 0xff);
    /* BUS_MODE (0x620): AGP bit set. */
    g_assert_cmphex(qtest_readl(qts, lba + 0x620) & 1u, ==, 1u);
    /* CONFIG_ADDRESS (0x40) is a writable selector, masked to 0x00fffffc. */
    qtest_writel(qts, lba + 0x40, 0xffffffffu);
    g_assert_cmphex(qtest_readl(qts, lba + 0x40), ==, 0x00fffffcu);
    /*
     * CONFIG_ADDRESS/DATA reach the Mercury bus.  The bus field is rope-local,
     * so the graphics adapter answers at bus 0, device 0 -- the form the
     * vendor firmware uses even after it has written its own bus numbers into
     * BUS_NUMBER above, since that register steers nothing (ERS 8.10).  Any
     * other number, the machine's own for this bus too, is a type 1 cycle
     * (ERS 8.8).
     */
    qtest_writel(qts, lba + 0x40, 0);
    g_assert_cmphex(qtest_readw(qts, lba + 0x48), ==, 0x1002);
    qtest_writel(qts, lba + 0x40, (uint32_t)IA64_MERCURY_BUS << 16);
    g_assert_cmphex(qtest_readw(qts, lba + 0x48), ==, 0xffff);

    /* A bus this ioa does not lead to stays unclaimed. */
    qtest_writel(qts, lba + 0x40, (uint32_t)(IA64_MERCURY_BUS + 1) << 16);
    g_assert_cmphex(qtest_readw(qts, lba + 0x48), ==, 0xffff);
    qtest_quit(qts);
}

/*
 * The SBA/IOC identity registers Linux sba_iommu's ioc_init() reads at the IOC
 * function block (CSR base + 0x1000 FUNC_ID, + 0x1008 FCLASS).  FUNC_ID must
 * read as the zx1 IOC (device 0x122a, vendor 0x103c) so func_id == ZX1_IOC_ID
 * matches and the driver runs ioc_zx1_init(); FCLASS's low byte is the IOC
 * revision (0x23 = 2.3), which must be >= 2.0.  Values from the HP zx1 mio ERS.
 */
static void test_sba_ioc_identity(void)
{
    const uint64_t ioc = IA64_SBA_CSR_BASE + 0x1000;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");

    /* 64-bit reads, as the driver performs them. */
    g_assert_cmphex(qtest_readq(qts, ioc + 0x000), ==, IA64_SBA_IOC_FUNC_ID);
    g_assert_cmphex(qtest_readq(qts, ioc + 0x008), ==, IA64_SBA_IOC_FCLASS);
    /* Vendor (HP) and device (zx1 IOC) sub-fields, and the >= 2.0 revision. */
    g_assert_cmphex(qtest_readw(qts, ioc + 0x000), ==, 0x103c);
    g_assert_cmphex(qtest_readw(qts, ioc + 0x002), ==, 0x122a);
    g_assert_cmphex(qtest_readb(qts, ioc + 0x008), ==, 0x23);

    /*
     * The "bus config register" has to survive the reboot it triggers, and so
     * does the register next to it, where SAL_B keeps its own "the box has a
     * VGA device" flag in bit 25 (set at FFEED170, read back at FFEDC7B0 into
     * the memory layout table as the compatibility hole it leaves out of
     * conventional memory).
     */
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x9410, 0x02000000002a0400ULL);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x9418, 0x02000000ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x9410), ==,
                    0x02000000002a0400ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x9418), ==,
                    0x02000000ULL);
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x9410), ==,
                    0x02000000002a0400ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x9418), ==,
                    0x02000000ULL);
    qtest_quit(qts);
}

/* The halted processors, one bit each, as "info registers -a" shows them. */
static unsigned int zx1_halted_processors(QTestState *qts)
{
    g_autofree char *text = qtest_hmp(qts, "info registers -a");
    unsigned int halted = 0, index = 0;
    const char *at;

    for (at = strstr(text, "HALTED: "); at; at = strstr(at + 1, "HALTED: ")) {
        halted |= (at[strlen("HALTED: ")] == '1') << index++;
    }
    g_assert_cmpuint(index, ==, 2);
    return halted;
}

/*
 * Bits 31:28 of the "bus config register" are the levels of A[31:28]# at
 * RESET#, one per bus agent: they tristate an agent's outputs, and that
 * processor does not begin execution (251109-001 Table 5-1 and A.1.51).
 * SAL_B takes a processor out of the box with them (FFE7A8A0): the rx2600's
 * second processor is agent 3.
 */
static void test_sba_tristated_processors(void)
{
    static const struct {
        uint32_t bits;
        unsigned int halted;
    } step[] = {
        { 0, 0 }, { 0x80000000, 2 }, { 0x60000000, 0 }, { 0x10000000, 1 },
        { 0, 0 },
    };
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-bus-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    QTestState *qts;
    unsigned int i;

    /* A firmware image: both processors leave reset at its entry. */
    g_assert_no_error(error);
    path = ia64_vpc_write_flash_image(tmpdir, 0x400000);
    quoted = g_shell_quote(path);
    qts = qtest_initf("-machine zx1 -bios %s -smp 2 -m 256M -S", quoted);
    for (i = 0; i < ARRAY_SIZE(step); i++) {
        unsigned int before = zx1_halted_processors(qts);

        qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x9410,
                     0x0200000000240400ULL | step[i].bits);
        /* The processors sample the signals at RESET#, not at the write. */
        g_assert_cmpuint(zx1_halted_processors(qts), ==, before);
        qtest_system_reset(qts);
        g_assert_cmpuint(zx1_halted_processors(qts), ==, step[i].halted);
    }
    qtest_quit(qts);

    g_unlink(path);
    g_rmdir(tmpdir);
}

/*
 * The mio's function 0 registers (mio ERS sec 3.2): its class and module info
 * are read-only, and the firmware reads the address range registers back --
 * ROPE_CONFIG_BASE tells it where it put the rope guests, so a register that
 * reads zero sends it to address zero for every host bridge.
 * LBA_Port(N)_CNTRL clears the error log when CL is written with CE already
 * set (ERS table 11); a clear that does not take is "I/O SBA clear error
 * failed" and the firmware deconfigures the bridge.
 */
static void test_sba_mio_registers(void)
{
    const uint64_t rope_config_base = IA64_SBA_CSR_BASE + 0x03a8;
    const uint64_t port0 = IA64_SBA_CSR_BASE + 0x1200;
    static const struct {
        uint16_t offset;
        uint64_t reset, ones, zeros;
    } range[] = {
        { 0x300, 0x80000000, 0xfff00001, 0x80000000 },
        { 0x308, 0x80000000, 0xfff00000, 0x80000000 },
        { 0x310, 0, 7, 0 },
        { 0x318, 0x80000000, 0xfff00001, 0x80000000 },
        { 0x320, 0x80000000, 0xfff00000, 0x80000000 },
        { 0x328, 0, 7, 0 },
        { 0x360, 0x80000000, 0xfff00001, 0x80000000 },
        { 0x368, 0x80000000, 0xfff00000, 0x80000000 },
        { 0x370, 0, 0xfc00000000000000ULL, 0 },
        { 0x378, 0, 0x00000fff00000007ULL, 0 },
        { 0x380, 0, 0x00000fff00000000ULL, 0 },
        { 0x388, 0, 0xfc00000000000000ULL, 0 },
        { 0x390, 0, 1, 0 },
        { 0x398, 0xffff0000, 0xffff0000, 0xfff00000 },
        { 0x3a0, 0x3000000000000000ULL, 0xfc00000000000000ULL, 0 },
        { 0x3b0, 0, 0xc00000000000000fULL, 0 },
        { 0x3a8, 0x80000000, 0xfffe0001, 0x80000000 },
        { 0x3c0, 0, 0xff01, 0 },
        { 0x3c8, 0xffff0000, 0xffffff00, 0xffff0000 },
        { 0x3d0, 0, 7, 0 },
    };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    unsigned int i, pass;

    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x000), ==,
                    IA64_SBA_FUNC0_ID);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x008), ==,
                    IA64_SBA_IOC_FCLASS);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x100), ==,
                    IA64_SBA_MODULE_INFO);
    /* The memory controller's id, as the firmware reads it: bits 31:16. */
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x8000) >> 16, ==,
                    0x122b);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x8000, 0);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x8000), ==,
                    IA64_SBA_MC_FUNC_ID);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x100, 0);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x100), ==,
                    IA64_SBA_MODULE_INFO);

    /* The range registers' power-on values and fields (ERS 3.2.3). */
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < G_N_ELEMENTS(range); i++) {
            const uint64_t reg = IA64_SBA_CSR_BASE + range[i].offset;

            g_assert_cmphex(qtest_readq(qts, reg), ==, range[i].reset);
            qtest_writeq(qts, reg, UINT64_MAX);
            g_assert_cmphex(qtest_readq(qts, reg), ==, range[i].ones);
            qtest_writeq(qts, reg, 0);
            g_assert_cmphex(qtest_readq(qts, reg), ==, range[i].zeros);
            qtest_writeq(qts, reg, UINT64_MAX & ~UINT64_C(1));
        }
        qtest_system_reset(qts);
    }
    qtest_writeq(qts, rope_config_base, 0xfed20001);
    g_assert_cmphex(qtest_readq(qts, rope_config_base), ==, 0xfed20001);

    /*
     * An enabled LMMIO range opens the machine's PCI MMIO window there, so a
     * BAR the firmware sets from that range answers (the OHCI's HcRevision,
     * 10h); with no range enabled nothing does.
     */
    ia64_cfg_writel(qts, 0, IA64_ZX1_USB_SLOT, 0, PCI_BASE_ADDRESS_0,
                    0x90000000);
    ia64_cfg_writel(qts, 0, IA64_ZX1_USB_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY);
    g_assert_cmphex(qtest_readl(qts, 0x90000000), !=, 0x10);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x360, 0x80000001);
    g_assert_cmphex(qtest_readl(qts, 0x90000000), ==, 0x10);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x360, 0x80000000);
    g_assert_cmphex(qtest_readl(qts, 0x90000000), !=, 0x10);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x360, 0x80000001);

    /* RF resets at once, so RC never reads back set. */
    qtest_writeq(qts, port0, 0x1);
    g_assert_cmphex(qtest_readq(qts, port0), ==, 0);

    /* CL alone does not clear; CL after CE does, and reads back. */
    qtest_writeq(qts, port0, 1 << 4);
    g_assert_cmphex(qtest_readq(qts, port0), ==, 0);
    qtest_writeq(qts, port0, 1 << 5);
    g_assert_cmphex(qtest_readq(qts, port0), ==, 1 << 5);
    qtest_writeq(qts, port0, 1 << 4);
    g_assert_cmphex(qtest_readq(qts, port0), ==, 1 << 4);

    /* The eight ports are separate. */
    qtest_writeq(qts, port0 + 8 * 7, (1 << 6));
    g_assert_cmphex(qtest_readq(qts, port0 + 8 * 7), ==, 1 << 6);
    g_assert_cmphex(qtest_readq(qts, port0 + 8), ==, 0);

    /* Function 1 takes any byte enables (ERS 3.3). */
    qtest_writel(qts, port0 + 8, 1 << 5);
    g_assert_cmphex(qtest_readq(qts, port0 + 8), ==, 1 << 5);
    qtest_writel(qts, port0 + 8 + 4, 0);
    qtest_writeb(qts, port0 + 8, 1 << 4);
    g_assert_cmphex(qtest_readl(qts, port0 + 8), ==, 1 << 4);
    qtest_writeb(qts, IA64_SBA_CSR_BASE + 0x1041, 0x04);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x1040), ==, 0x4ff);

    /* The IOC's own error log clears the same way, at 0x0108. */
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x108, 1 << 4);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x108), ==, 0);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x108, 1 << 5);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x108, 1 << 4);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x108), ==, 1 << 4);
    qtest_quit(qts);
}

#define IA64_PDH_SEMAPHORE_ADDR(id) \
    (IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_SEMAPHORE + 8 * (id))
#define IA64_PDH_STATUS_ADDR(slot) \
    (IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_STATUS + 8 * (slot))
#define IA64_PDH_MONARCH_ADDR \
    (IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_MONARCH)

/*
 * Longs Peak PDH devices below the flash (hw/ia64/longspeak_pdh.c): the
 * battery-backed part and the SRAM above it are memory, the
 * presence byte is active low per socket, the POST byte and the two scratch
 * latches read back, and the semaphore is claimed by a read and freed by
 * writing 0 at the holder's slot.
 */
static void test_pdh_longspeak_map(void)
{
    QTestState *qts = qtest_init("-machine zx1 -smp 2 -m 256M -S");
    const uint64_t bb_last = IA64_PDH_BBSRAM_BASE + IA64_PDH_BBSRAM_SIZE - 8;
    unsigned int i;

    qtest_writeq(qts, IA64_PDH_BBSRAM_BASE, 0x4e564d2054494e49ULL);
    qtest_writeq(qts, bb_last, 0x1122334455667788ULL);
    qtest_writeq(qts, IA64_PDH_SRAM_BASE, 0x5555555555555555ULL);
    qtest_writeq(qts, IA64_PDH_SRAM_BASE + IA64_PDH_SRAM_SIZE - 8,
                 0xaaaaaaaaaaaaaaaaULL);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_UART_BASE + 7), ==, 0xff);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_BBSRAM_BASE), ==,
                    0x4e564d2054494e49ULL);
    g_assert_cmphex(qtest_readq(qts, bb_last), ==, 0x1122334455667788ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_SRAM_BASE), ==,
                    0x5555555555555555ULL);
    g_assert_cmphex(qtest_readq(qts,
                                IA64_PDH_SRAM_BASE + IA64_PDH_SRAM_SIZE - 8),
                    ==, 0xaaaaaaaaaaaaaaaaULL);
    /* Above the SRAM nothing decodes: a write does not stick. */
    qtest_writeq(qts, IA64_PDH_SRAM_BASE + IA64_PDH_SRAM_SIZE,
                 0x5555555555555555ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_SRAM_BASE + IA64_PDH_SRAM_SIZE),
                    ==, ~0ULL);

    /* Two sockets populated: bits 1:0 low. */
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE +
                                IA64_PDH_PRESENCE), ==, 0xfc);
    qtest_writeb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST, 0x13);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST),
                    ==, 0x13);

    qtest_writeb(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_SCRATCH0, 0x40);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_SCRATCH0), ==, 0x40);
    qtest_writel(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_CHECKIN,
                 0x00010000);
    g_assert_cmphex(qtest_readl(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_CHECKIN), ==, 0x00010000);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_CHECKIN + 2), ==, 0x01);
    qtest_writeb(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_CHECKIN + 2,
                 0x03);
    g_assert_cmphex(qtest_readl(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_CHECKIN), ==, 0x00030000);
    /* The rx2600 reads 0xFF here, and UART1 from reset MCR 0, SCR 0xFF. */
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_MODULE_LAYOUT), ==, 0xff);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_UART_BASE +
                                IA64_PDH_UART_STRIDE + 4), ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_UART_BASE +
                                IA64_PDH_UART_STRIDE + 7), ==, 0xff);
    /* The rx2600's Meson and Dillon revisions, read 16 bits wide. */
    g_assert_cmphex(qtest_readw(qts, IA64_PDH_PRESENCE_BASE +
                                IA64_PDH_MESON_REV), ==, 7);
    g_assert_cmphex(qtest_readw(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_REV), ==, 2);

    /* Id 1 claims the free semaphore; id 0 and id 1 then see it held by 1. */
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_SEMAPHORE_ADDR(1)), ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_SEMAPHORE_ADDR(0)), ==, 0x03);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_SEMAPHORE_ADDR(1)), ==, 0x03);
    /* Writing 0 at a slot that does not hold it changes nothing. */
    qtest_writeb(qts, IA64_PDH_SEMAPHORE_ADDR(0), 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_SEMAPHORE_ADDR(0)), ==, 0x03);
    /* The holder frees it; the next reader (id 0) claims it. */
    qtest_writeb(qts, IA64_PDH_SEMAPHORE_ADDR(1), 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_SEMAPHORE_ADDR(0)), ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_SEMAPHORE_ADDR(1)), ==, 0x01);

    /* A 16550's scratch register tells a UART from the block background. */
    qtest_writeb(qts, IA64_PDH_UART_BASE + 7, 0x5a);
    qtest_writeb(qts, IA64_PDH_UART_BASE + IA64_PDH_UART_STRIDE + 7, 0xa5);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_UART_BASE + 7), ==, 0x5a);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_UART_BASE +
                                IA64_PDH_UART_STRIDE + 7), ==, 0xa5);
    /* The rest of the block is still the log-only background. */
    qtest_writeb(qts, IA64_PDH_UART_BASE + 0x1000, 0x5a);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_UART_BASE + 0x1000), ==, 0);

    /* The rendezvous elects the highest status byte; both are storage. */
    qtest_writeb(qts, IA64_PDH_STATUS_ADDR(0), 3);
    qtest_writeb(qts, IA64_PDH_STATUS_ADDR(1), 2);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_STATUS_ADDR(0)), ==, 3);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_STATUS_ADDR(1)), ==, 2);
    qtest_writeb(qts, IA64_PDH_STATUS_ADDR(3), 1);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_STATUS_ADDR(3)), ==, 1);
    /* A status byte is the low byte of an 8-byte register of the file. */
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_STATUS_ADDR(0)), ==, 3);

    /*
     * SAL_B walks the register file with a 0x55 pattern and halts the cell
     * when a register does not read back ("found bad miscellaneous
     * register").  Every 8-byte register from FF5F_0000 to FF5F_0090 stores,
     * and so does FF5F_31C0, the last one it tests.
     */
    for (i = 0; i < IA64_PDH_DILLON_REGS; i++) {
        qtest_writeq(qts, IA64_PDH_DILLON_BASE + 8 * i, 0x5555555555555555ULL);
    }
    for (i = 0; i < IA64_PDH_DILLON_REGS; i++) {
        g_assert_cmphex(qtest_readq(qts, IA64_PDH_DILLON_BASE + 8 * i), ==,
                        0x5555555555555555ULL);
    }
    qtest_writeq(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_MISC,
                 0x5555555555555555ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_MISC), ==,
                    0x5555555555555555ULL);
    qtest_writel(qts, IA64_PDH_MONARCH_ADDR, 0x0000ffff);
    g_assert_cmphex(qtest_readl(qts, IA64_PDH_MONARCH_ADDR), ==, 0x0000ffff);

    /* The control register reboots the box; the scratch byte outlives it. */
    qtest_writeb(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_SCRATCH0, 0x40);
    qtest_writeb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST, 0x13);
    qtest_writeb(qts, IA64_PDH_STATUS_ADDR(0), 3);
    qtest_writeq(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_CONTROL,
                 IA64_PDH_DILLON_RESET);
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_SCRATCH0), ==, 0x40);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST),
                    ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_STATUS_ADDR(0)), ==, 0);
    /* A value without both bits set is stored and reboots nothing. */
    qtest_writeq(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_CONTROL, 0x10);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_CONTROL), ==, 0x10);
    /*
     * SAL_B tests this register with the rest of the file (POST 0x10B) and
     * writes 0x0e: both reset bits, but command 7, so it stores and reboots
     * nothing.  Taking it for a reset restarted the cell configuration for
     * ever.
     */
    qtest_writeb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST, 0x13);
    qtest_writeq(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_CONTROL, 0x0e);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_CONTROL), ==, 0x0e);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST),
                    ==, 0x13);

    /* (old & 0x16) | 6 is 0x16 when bit 4 was set: that resets as well. */
    qtest_writeb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST, 0x13);
    qtest_writeq(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_CONTROL, 0x16);
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST),
                    ==, 0);

    qtest_writeq(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_SCRATCH1, 2);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_SCRATCH1), ==, 2);

    /*
     * A reset from outside: no processor checked in, semaphore free, POST 0,
     * the part kept.  The scratch byte is back at 0: bit 1 would send SAL to
     * a PAL copy in RAM that nothing prepared (FFE63270).
     */
    qtest_writeb(qts, IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_SCRATCH0, 0x4f);
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_CHECKIN), ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_DILLON_BASE +
                                IA64_PDH_DILLON_SCRATCH0), ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST),
                    ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_SEMAPHORE_ADDR(1)), ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_STATUS_ADDR(0)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_PDH_MONARCH_ADDR), ==, 0);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_BBSRAM_BASE), ==,
                    0x4e564d2054494e49ULL);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1 -smp 1 -m 256M -S");
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE +
                                IA64_PDH_PRESENCE), ==, 0xfe);
    qtest_quit(qts);

    /* The SDV board has none of these devices. */
    qts = qtest_init("-machine 460gx -m 256M -S");
    qtest_writeq(qts, IA64_PDH_BBSRAM_BASE, 0x4e564d2054494e49ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_BBSRAM_BASE), ==, ~0ULL);
    qtest_writeb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST, 0x13);
    g_assert_cmphex(qtest_readb(qts, IA64_PDH_PRESENCE_BASE + IA64_PDH_POST),
                    ==, 0xff);
    qtest_quit(qts);
}

/*
 * Unmodelled PDH and SBA offsets are reported once per offset and direction,
 * so a firmware loop that polls one cannot fill the log.
 */
static void test_pdh_unimp_logged_once(void)
{
    g_autofree char *tmpdir = NULL;
    g_autofree char *log = NULL;
    g_autofree char *quoted_log = NULL;
    g_autofree char *contents = NULL;
    g_autoptr(GError) error = NULL;
    g_auto(GStrv) lines = NULL;
    /* An offset in the block that no device claims. */
    const uint64_t pdh = IA64_PDH_DEV5B_BASE + 0x4000;
    const uint64_t sba = IA64_SBA_CSR_BASE + 0x0200;
    unsigned pdh_reads = 0, pdh_writes = 0, sba_reads = 0, sba_writes = 0;
    QTestState *qts;
    int i;

    tmpdir = g_dir_make_tmp("ia64-vpc-unimp-XXXXXX", &error);
    g_assert_no_error(error);
    log = g_build_filename(tmpdir, "unimp.log", NULL);
    quoted_log = g_shell_quote(log);

    qts = qtest_initf("-machine zx1 -m 256M -S -d unimp -D %s", quoted_log);
    for (i = 0; i < 1000; i++) {
        g_assert_cmphex(qtest_readb(qts, pdh), ==, 0);
        qtest_writeb(qts, pdh, i);
        g_assert_cmphex(qtest_readq(qts, sba), ==, 0);
        qtest_writeq(qts, sba, i);
    }
    qtest_quit(qts);

    g_assert_true(g_file_get_contents(log, &contents, NULL, &error));
    lines = g_strsplit(contents, "\n", -1);
    for (i = 0; lines[i] != NULL; i++) {
        if (strstr(lines[i],
                   "longspeak-pdh: unimplemented read at 0xff5b4000")) {
            pdh_reads++;
        } else if (strstr(lines[i],
                          "longspeak-pdh: unimplemented write at 0xff5b4000")) {
            pdh_writes++;
        } else if (strstr(lines[i],
                          "ia64-sba: unimplemented read at 0xfed00200")) {
            sba_reads++;
        } else if (strstr(lines[i],
                          "ia64-sba: unimplemented write at 0xfed00200")) {
            sba_writes++;
        }
    }
    g_assert_cmpuint(pdh_reads, ==, 1);
    g_assert_cmpuint(pdh_writes, ==, 1);
    g_assert_cmpuint(sba_reads, ==, 1);
    g_assert_cmpuint(sba_writes, ==, 1);

    g_unlink(log);
    g_rmdir(tmpdir);
}

/*
 * QLogic ISP12160.  Both XP and Server 2003 match their in-box ql12160.sys
 * on PCI\VEN_1077&DEV_1216&SUBSYS_00071077, so the identity has to be
 * exact.  The mailbox handshake is the first thing that driver does.
 */
/*
 * The QLogic holds the board's SCSI seat at 01:00.0 on the first WXB root
 * (sdv_seat() in hw/ia64/sdv.c), so its BARs come out of that
 * root's aperture, and it is there by default.
 */
#define IA64_ISP_MMIO_BASE      (IA64_PCI_MMIO_BASE + 0x0c000000ULL)
#define IA64_ISP_SLOT           IA64_460GX_WXB0_SCSI_SLOT
#define IA64_ISP_BUS            IA64_460GX_WXB0_BUS
/* IPMI KCS and BT, as the vendor firmware drives them. */
#define IPMI_KCS_WRITE_START    0x61U
#define IPMI_KCS_WRITE_END      0x62U
#define IPMI_KCS_READ           0x68U
#define IPMI_KCS_STATE_WRITE    0x80U
#define IPMI_KCS_STATE_READ     0x40U
#define IPMI_KCS_OBF            0x01U
#define IPMI_KCS_SMS_ATN        0x04U
#define IPMI_KCS_CD             0x08U
#define IPMI_BT_CLR_WR_PTR      0x01U
#define IPMI_BT_CLR_RD_PTR      0x02U
#define IPMI_BT_H2B_ATN         0x04U
#define IPMI_BT_B2H_ATN         0x08U
#define IPMI_BT_H_BUSY          0x40U
#define IPMI_NETFN_APP_LUN0     0x18U
#define IPMI_NETFN_STORAGE_LUN0 0x28U
#define IPMI_NETFN_HP_TOKEN_LUN0 0xc8U
#define IPMI_CMD_GET_DEVICE_ID  0x01U
#define IPMI_CMD_SELF_TEST      0x04U
#define IPMI_CMD_GET_FRU_AREA_INFO 0x10U
#define IPMI_CMD_READ_FRU_DATA     0x11U

/*
 * One KCS request, then the whole response.  The firmware writes WRITE_END
 * before the last request byte and clears OBF after every step.
 */
static size_t bmc_kcs_command(QTestState *qts, uint64_t kcs,
                              const uint8_t *req, size_t req_len,
                              uint8_t *rsp, size_t rsp_max)
{
    size_t i, n = 0;

    qtest_writeb(qts, kcs + 1, IPMI_KCS_WRITE_START);
    for (i = 0; i < req_len; i++) {
        g_assert_cmphex(qtest_readb(qts, kcs + 1) & ~IPMI_KCS_SMS_ATN, ==,
                        IPMI_KCS_STATE_WRITE | IPMI_KCS_OBF |
                        (i == 0 ? IPMI_KCS_CD : 0));
        qtest_readb(qts, kcs);
        if (i == req_len - 1) {
            qtest_writeb(qts, kcs + 1, IPMI_KCS_WRITE_END);
            g_assert_cmphex(qtest_readb(qts, kcs + 1) & ~IPMI_KCS_SMS_ATN, ==,
                            IPMI_KCS_STATE_WRITE | IPMI_KCS_OBF | IPMI_KCS_CD);
            qtest_readb(qts, kcs);
        }
        qtest_writeb(qts, kcs, req[i]);
    }
    while (n < rsp_max &&
           (qtest_readb(qts, kcs + 1) & 0xc0) == IPMI_KCS_STATE_READ) {
        rsp[n++] = qtest_readb(qts, kcs);
        qtest_writeb(qts, kcs, IPMI_KCS_READ);
    }
    return n;
}

/* One BT request: the network function, a sequence byte, the command, data. */
static size_t bmc_bt_command(QTestState *qts, uint64_t bt, uint8_t netfn,
                             uint8_t cmd, uint8_t seq, const uint8_t *data,
                             size_t data_len, uint8_t *rsp, size_t rsp_max)
{
    size_t i, len;

    qtest_writeb(qts, bt, IPMI_BT_CLR_WR_PTR);
    qtest_writeb(qts, bt + 1, 3 + data_len);
    qtest_writeb(qts, bt + 1, netfn);
    qtest_writeb(qts, bt + 1, seq);
    qtest_writeb(qts, bt + 1, cmd);
    for (i = 0; i < data_len; i++) {
        qtest_writeb(qts, bt + 1, data[i]);
    }
    qtest_writeb(qts, bt, IPMI_BT_H2B_ATN);
    g_assert_cmphex(qtest_readb(qts, bt), ==, IPMI_BT_B2H_ATN);
    qtest_writeb(qts, bt, IPMI_BT_H_BUSY);
    qtest_writeb(qts, bt, IPMI_BT_B2H_ATN);
    qtest_writeb(qts, bt, IPMI_BT_CLR_RD_PTR);
    len = qtest_readb(qts, bt + 1);
    g_assert_cmpuint(len, <=, rsp_max);
    for (i = 0; i < len; i++) {
        rsp[i] = qtest_readb(qts, bt + 1);
    }
    qtest_writeb(qts, bt, IPMI_BT_H_BUSY);
    g_assert_cmphex(qtest_readb(qts, bt), ==, 0);
    return len;
}

static unsigned bcd(uint8_t v)
{
    return (v >> 4) * 10 + (v & 0x0f);
}

/*
 * What the vendor firmware needs of a rope guest before it will configure the
 * I/O host bridge below it: its identity in the rope configuration window
 * where ROPE_CONFIG_BASE puts it, the I/O bus clock's DLL locked (0x618 bit 3,
 * or POST 0x82 "PCI clock DLL error"), the rope width its board table
 * expects (0x610 bit 8 single, clear on the AGP rope 4, or POST 0x7D "I/O
 * rope width does not match expected value") and a rope request
 * queue depth of at least two in FED0_1400, which it writes itself.
 */
static void test_lba_rope_window(void)
{
    const uint64_t rope = 0xfed20000;
    QTestState *qts = qtest_init("-machine zx1,backplane=agp,vga=rage128gl "
                                 "-m 256M -S");

    /*
     * The IOC queue register holds what SAL_B writes (FFEC80C6), and its bit
     * 10 clears itself (FFEC6620 waits for it).
     */
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x1400, 0x0008ffff05434a03ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x1400) >> 48, ==, 8);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x1400, 0x0008ffff05434e03ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x1400), ==,
                    0x0008ffff05434a03ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x1410), ==, 0x73f);
    /* 0400 and 0408 power up with the bits that SAL_B's RMWs keep. */
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x0400), ==, 0x300);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x0408), ==,
                    0x0000001f00000000ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x9578), ==,
                    0x00000000ffffffffULL);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x8620, 0xc000000700000159ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x8620), ==,
                    0xc000000700000159ULL);
    /* FFE67500 writes A338 once; the rx2600 reads it back (MIO-10). */
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0xa338), ==, 0);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0xa338, 0x017ff847e807fffdULL);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0xa338), ==,
                    0x017ff847e807fffdULL);

    /*
     * The window answers only once ROPE_CONFIG_BASE enables it, the AGP
     * ioa's slot too: no ioa has a base of its own.
     */
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope);
    g_assert_cmphex(qtest_readw(qts, rope), !=, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readw(qts, IA64_LBA_CSR_BASE), !=,
                    IA64_LBA_VENDOR_ID);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    g_assert_cmphex(qtest_readw(qts, rope), ==, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readw(qts, rope + 2), ==, IA64_LBA_DEVICE_ID);

    g_assert_cmphex(qtest_readq(qts, rope + 0x618) & 0x8, ==, 0x8);
    g_assert_cmphex(qtest_readq(qts, rope + 0x610) & 0x100, ==, 0x100);

    /*
     * Ropes 0 and 1 are PCI ropes, rope 4 the AGP one, double-wide, as on the
     * rx2600: BUS_MODE's straps, the capability pointer (ERS 8.4) and the
     * rope width follow, and the PCI-X capability resets as ERS 8.7 gives it.
     */
    g_assert_cmphex(qtest_readq(qts, rope + 0x620) & 0xffff, ==, 0x0460);
    g_assert_cmphex(qtest_readb(qts, rope + 0x34), ==, 0xa0);
    g_assert_cmphex(qtest_readq(qts, rope + 0xa0), ==, 0x0013ff0000000007ULL);
    qtest_writeq(qts, rope + 0xa0, UINT64_MAX);
    g_assert_cmphex(qtest_readq(qts, rope + 0xa0), ==, 0x0013ff0000010007ULL);
    g_assert_cmphex(qtest_readw(qts, rope + 0x2000), ==, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readw(qts, rope + 0x2002), ==, IA64_LBA_DEVICE_ID);
    g_assert_cmphex(qtest_readq(qts, rope + 0x2620) & 0xffff, ==, 0x04e0);
    g_assert_cmphex(qtest_readq(qts, rope + 0x4620) & 0xffff, ==, 0x0460);
    g_assert_cmphex(qtest_readq(qts, rope + 0x6620) & 0xffff, ==, 0x7ce0);
    g_assert_cmphex(qtest_readq(qts, rope + 0xc620) & 0xffff, ==, 0x0460);
    g_assert_cmphex(qtest_readw(qts, rope + 0xa000), !=, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readw(qts, rope + 0xe000), !=, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readw(qts, rope + 0x8000), ==, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8620) & 0xffff, ==, 0x0081);
    g_assert_cmphex(qtest_readb(qts, rope + 0x8034), ==, 0x60);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8610) & 0x100, ==, 0);
    /* ROPE_CONFIG (mio ERS register 23) powers up with bits 7:0 set. */
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x1040), ==, 0xff);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x1040, 0x400);
    g_assert_cmphex(qtest_readq(qts, IA64_SBA_CSR_BASE + 0x1040), ==, 0x400);

    /*
     * Every ioa carries an I/O SAPIC (zx1 ioa ERS sec 11.2): select at 0x800,
     * window at 0x810, a version of 0x20 with 0x0A as the highest
     * redirection-table entry, and every entry masked out of reset.  The
     * vendor firmware sizes the MADT's global-interrupt bases from it.
     */
    qtest_writel(qts, rope + 0x800, 0x01);
    g_assert_cmphex(qtest_readl(qts, rope + 0x810), ==, 0x000a0020);
    qtest_writel(qts, rope + 0x800, 0x10);
    g_assert_cmphex(qtest_readl(qts, rope + 0x810), ==, 0x00010000);
    qtest_writel(qts, rope + 0x2000 + 0x800, 0x01);
    g_assert_cmphex(qtest_readl(qts, rope + 0x2000 + 0x810), ==, 0x000a0020);
    qtest_writel(qts, rope + 0x8000 + 0x800, 0x01);
    g_assert_cmphex(qtest_readl(qts, rope + 0x8000 + 0x810), ==, 0x000a0020);

    /*
     * Rope 0's block does configuration cycles on the primary root bus: the
     * OHCI answers at 00:01.0 there, and nothing at 1Fh.  Rope 1's bus is
     * empty, and rope 4's block reaches the graphics adapter at device 0 of
     * the Mercury bus.
     */
    qtest_writel(qts, rope + 0x40, 0x80000000 | (IA64_ZX1_USB_SLOT << 11));
    g_assert_cmphex(qtest_readw(qts, rope + 0x48), ==, PCI_VENDOR_ID_NEC);
    qtest_writel(qts, rope + 0x40, 0x80000000 | (31 << 11));
    g_assert_cmphex(qtest_readw(qts, rope + 0x48), ==, 0xffff);
    qtest_writel(qts, rope + 0x2000 + 0x40, 0x80000000 | (31 << 11));
    g_assert_cmphex(qtest_readw(qts, rope + 0x2000 + 0x48), ==, 0xffff);
    qtest_writel(qts, rope + 0x2000 + 0x40, 0x80000000);
    g_assert_cmphex(qtest_readw(qts, rope + 0x2000 + 0x48), ==, 0xffff);
    qtest_writel(qts, rope + 0x8000 + 0x40, 0x80000000);
    g_assert_cmphex(qtest_readw(qts, rope + 0x8000 + 0x48), !=, 0xffff);

    /*
     * A machine reset is a rope hard_reset, which resets the ioa's registers
     * (ERS 5.5), and it closes the mio's window.
     */
    qtest_writel(qts, rope + 0x8060 + 8, 0x100);
    g_assert_cmphex(qtest_readl(qts, rope + 0x8060 + 8), ==, 0x100);
    qtest_writeq(qts, rope + 0x2000 + 0x610, 0x5);
    g_assert_cmphex(qtest_readq(qts, rope + 0x2000 + 0x610) & 0xff, ==, 0x5);
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readw(qts, rope), !=, IA64_LBA_VENDOR_ID);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    g_assert_cmphex(qtest_readl(qts, rope + 0x8060 + 8), ==, 0);
    g_assert_cmphex(qtest_readl(qts, rope + 0x8040), ==, 0);
    g_assert_cmphex(qtest_readq(qts, rope + 0x2000 + 0x610) & 0xff, ==, 0);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8620) & 0xffff, ==, 0x0081);

    /* Clearing the enable takes the window away again. */
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, 0);
    g_assert_cmphex(qtest_readw(qts, rope), !=, IA64_LBA_VENDOR_ID);
    qtest_quit(qts);
}

/*
 * The DIMM slots are FRU devices behind the BMC: the firmware picks its slot
 * table from the product id in the board's own FRU and then reads a JEDEC SPD
 * from the device of each slot.
 */
static uint8_t fru_sum(const uint8_t *p, unsigned int size)
{
    uint8_t sum = 0;

    while (size--) {
        sum += *p++;
    }
    return sum;
}

/*
 * FRU device 5 answers and device 6 cannot be read: SAL_B then takes the
 * table of the board with the I/O backplane, the rx2600's ropes 0 to 4 and
 * 6.  The riser's 256 bytes have a board area at 72, as on the rx2600.
 */
static void test_pdh_io_backplane_fru(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    uint8_t info[] = { IPMI_NETFN_STORAGE_LUN0, IPMI_CMD_GET_FRU_AREA_INFO,
                       0x05 };
    uint8_t read[] = { IPMI_NETFN_STORAGE_LUN0, IPMI_CMD_READ_FRU_DATA,
                       0x05, 0x00, 0x00, 32 };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t fru[256];
    uint8_t rsp[48];
    unsigned int i;

    g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, sizeof(info),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmpuint(rsp[3] | rsp[4] << 8, ==, sizeof(fru));
    for (i = 0; i < sizeof(fru); i += 32) {
        read[3] = i;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, sizeof(read),
                                         rsp, sizeof(rsp)), ==, 4 + 32);
        g_assert_cmphex(rsp[2], ==, 0x00);
        memcpy(fru + i, rsp + 4, 32);
    }
    g_assert_cmphex(fru[0], ==, 0x01);
    g_assert_cmphex(fru[1], ==, 1);
    g_assert_cmphex(fru[3], ==, 72 / 8);
    g_assert_cmphex(fru_sum(fru, 8), ==, 0);
    g_assert_cmphex(fru[72], ==, 0x01);
    g_assert_cmphex(fru[72 + 1], ==, 128 / 8);
    g_assert_cmphex(fru[72 + 6], ==, 0xca);
    g_assert_cmphex(fru_sum(fru + 72, 120), ==, 0);
    g_assert_cmphex(fru_sum(fru + 72, 128), ==, 0);

    info[2] = read[2] = 0x06;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, sizeof(info),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmpuint(rsp[3] | rsp[4] << 8, ==, 256);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, sizeof(read),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0xce);
    qtest_quit(qts);
}

/*
 * A system reset and Cold Reset stop the BMC's watchdog (IPMI 2.0 27.6), and
 * Reset Watchdog Timer then answers 80h until the next Set (27.5).
 */
#define IPMI_CMD_COLD_RESET         0x02U
#define IPMI_CMD_RESET_WATCHDOG     0x22U
#define IPMI_CMD_SET_WATCHDOG       0x24U
#define IPMI_CMD_GET_WATCHDOG       0x25U

static void test_pdh_bmc_watchdog_reset(void)
{
    /* Use SMS/OS, action hard reset, 5 s, SMS/OS expiration flag cleared. */
    static const uint8_t set[] = { IPMI_NETFN_APP_LUN0, IPMI_CMD_SET_WATCHDOG,
                                   0x04, 0x01, 0x00, 0x10, 50, 0 };
    static const uint8_t start[] = { IPMI_NETFN_APP_LUN0,
                                     IPMI_CMD_RESET_WATCHDOG };
    static const uint8_t get[] = { IPMI_NETFN_APP_LUN0,
                                   IPMI_CMD_GET_WATCHDOG };
    static const uint8_t cold[] = { IPMI_NETFN_APP_LUN0,
                                    IPMI_CMD_COLD_RESET };
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    QTestState *qts = qtest_init("-machine zx1 -m 256M");
    uint8_t rsp[16];
    int pass;

    for (pass = 0; pass < 2; pass++) {
        bmc_kcs_command(qts, kcs, set, sizeof(set), rsp, sizeof(rsp));
        g_assert_cmphex(rsp[2], ==, 0x00);
        bmc_kcs_command(qts, kcs, start, sizeof(start), rsp, sizeof(rsp));
        g_assert_cmphex(rsp[2], ==, 0x00);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        if (pass == 0) {
            qtest_system_reset(qts);
        } else {
            bmc_kcs_command(qts, kcs, cold, sizeof(cold), rsp, sizeof(rsp));
        }
        qtest_clock_step(qts, 6LL * NANOSECONDS_PER_SECOND);
        bmc_kcs_command(qts, kcs, get, sizeof(get), rsp, sizeof(rsp));
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmphex(rsp[6], ==, 0x00);
        bmc_kcs_command(qts, kcs, start, sizeof(start), rsp, sizeof(rsp));
        g_assert_cmphex(rsp[2], ==, 0x80);
    }
    qtest_quit(qts);
}

/* One command on @kcs, answered with cc @cc; the response data in @data. */
static size_t bmc_command(QTestState *qts, uint64_t kcs, uint8_t netfn,
                          uint8_t cmd, const uint8_t *req, size_t len,
                          uint8_t cc, uint8_t *data)
{
    uint8_t buf[40] = { netfn << 2, cmd }, rsp[64];
    size_t n;

    memcpy(buf + 2, req, len);
    n = bmc_kcs_command(qts, kcs, buf, 2 + len, rsp, sizeof(rsp));
    g_assert_cmpuint(n, >=, 3);
    g_assert_cmphex(rsp[1], ==, cmd);
    g_assert_cmphex(rsp[2], ==, cc);
    memcpy(data, rsp + 3, n - 3);
    return n - 3;
}

#define BMC(kcs, netfn, cmd, cc, data, ...) \
    bmc_command(qts, kcs, netfn, cmd, (const uint8_t[]){ __VA_ARGS__ }, \
                sizeof((const uint8_t[]){ __VA_ARGS__ }), cc, data)

static const uint64_t bmc_kcs[] = {
    IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS,
    IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS2,
    IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS3,
};

#define J3_BASE  0xff800000ULL
#define J3_BLOCK 0x20000ULL

/* The status after one two-cycle command of the 28F640J3; clears it. */
static uint16_t j3_command(QTestState *qts, uint64_t addr, uint16_t first,
                           uint16_t second)
{
    uint16_t status;

    qtest_writew(qts, addr, first);
    qtest_writew(qts, addr, second);
    status = qtest_readw(qts, addr);
    qtest_writew(qts, addr, 0x50);
    qtest_writew(qts, addr, 0xff);
    return status;
}

/* The same for @bytes of @fill through the write buffer, as 64-bit stores. */
static uint16_t j3_buffer(QTestState *qts, uint64_t addr, unsigned int bytes,
                          uint8_t fill, uint16_t confirm)
{
    uint16_t status;
    unsigned int i;

    qtest_writew(qts, addr, 0xe8);
    g_assert_cmphex(qtest_readw(qts, addr), ==, 0x80);
    qtest_writew(qts, addr, bytes / 2 - 1);
    for (i = 0; i < bytes; i += 8) {
        qtest_writeq(qts, addr + i, fill * 0x0101010101010101ULL);
    }
    qtest_writew(qts, addr, confirm);
    status = qtest_readw(qts, addr);
    qtest_writew(qts, addr, 0x50);
    qtest_writew(qts, addr, 0xff);
    return status;
}

static bool j3_locked(QTestState *qts, uint64_t block)
{
    uint8_t id, query;

    qtest_writew(qts, block, 0x90);
    id = qtest_readb(qts, block + 4);
    qtest_writew(qts, block, 0x98);
    query = qtest_readb(qts, block + 4);
    qtest_writew(qts, block, 0xff);
    g_assert_cmphex(id, ==, query);
    return id;
}

/*
 * Longs Peak's one 28F640J3, 8 MiB in 128 KiB blocks on a 16-bit bus (data
 * sheet 290667-020), used as HP's SAL uses it: the identifier codes and the
 * query table at every second byte, and a buffer of 32 bytes.  The BMC's ROM
 * lock holds VPEN low, which SR.3 reports.  A lock bit protects its block
 * and is kept over a reset; one command clears them all.
 */
static void test_flash_part_longspeak(void)
{
    static const uint8_t query[][2] = {
        { 0x10, 'Q' }, { 0x11, 'R' }, { 0x12, 'Y' }, { 0x13, 0x01 },
        { 0x15, 0x31 }, { 0x1b, 0x27 }, { 0x1c, 0x36 }, { 0x1f, 0x08 },
        { 0x20, 0x08 }, { 0x21, 0x0a }, { 0x23, 0x04 }, { 0x24, 0x04 },
        { 0x25, 0x04 }, { 0x27, 0x17 }, { 0x28, 0x02 }, { 0x29, 0x00 },
        { 0x2a, 0x05 }, { 0x2b, 0x00 }, { 0x2c, 0x01 }, { 0x2d, 0x3f },
        { 0x2e, 0x00 }, { 0x2f, 0x00 }, { 0x30, 0x02 }, { 0x31, 'P' },
        { 0x32, 'R' }, { 0x33, 'I' }, { 0x34, '1' }, { 0x35, '1' },
        { 0x36, 0xce }, { 0x37, 0x00 }, { 0x3a, 0x01 }, { 0x3b, 0x01 },
        { 0x3d, 0x33 }, { 0x3f, 0x01 }, { 0x40, 0x80 }, { 0x42, 0x03 },
        { 0x43, 0x03 }, { 0x44, 0x03 }, { 0x45, 0x00 },
    };
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint64_t a = J3_BASE + 4 * J3_BLOCK, b = a + J3_BLOCK;
    uint8_t data[8];
    unsigned int i;
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-flash-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    QTestState *qts;

    /* One soldered 8 MiB part: a shorter image sits at the top of it. */
    g_assert_no_error(error);
    path = ia64_vpc_write_flash_image(tmpdir, 0x400000);
    quoted = g_shell_quote(path);
    qts = qtest_initf("-machine zx1 -bios %s -m 256M -S", quoted);
    g_assert_cmphex(qtest_readb(qts, 0xff800000), ==, 0xff);
    g_assert_cmphex(qtest_readq(qts, 0x100000000ULL - 24), ==,
                    (1ULL << 63) | 0xffc00000);

    qtest_writeb(qts, a, 0x90);
    g_assert_cmphex(qtest_readb(qts, a), ==, 0x89);
    g_assert_cmphex(qtest_readb(qts, a + 1), ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, a + 2), ==, 0x17);
    g_assert_cmphex(qtest_readl(qts, a), ==, 0x00170089);
    qtest_writeb(qts, a, 0x98);
    for (i = 0; i < G_N_ELEMENTS(query); i++) {
        g_assert_cmphex(qtest_readw(qts, J3_BASE + 2 * query[i][0]), ==,
                        query[i][1]);
    }
    qtest_writeb(qts, a, 0xff);

    /* The ROM is locked until the BMC unlocks it. */
    g_assert_cmphex(j3_command(qts, a, 0x40, 0x1234), ==, 0x98);
    g_assert_cmphex(j3_command(qts, a, 0x20, 0xd0), ==, 0xa8);
    g_assert_cmphex(j3_command(qts, a, 0x60, 0x01), ==, 0x98);
    g_assert_cmphex(j3_command(qts, a, 0x60, 0xd0), ==, 0xa8);
    g_assert_cmphex(j3_buffer(qts, a, 32, 0x5a, 0xd0), ==, 0x98);
    g_assert_cmphex(qtest_readq(qts, a), ==, UINT64_MAX);
    g_assert_false(j3_locked(qts, a));
    BMC(kcs, 0x32, 0x19, 0xc7, data, 'L', 'O', 'C', 'K');
    BMC(kcs, 0x32, 0x19, 0xcc, data, 'L', 'O', 'C', 'K', 0x08);
    BMC(kcs, 0x32, 0x19, 0x00, data, 'L', 'O', 'C', 'K', 0x18);

    g_assert_cmphex(j3_command(qts, a, 0x40, 0x1234), ==, 0x80);
    g_assert_cmphex(qtest_readq(qts, a), ==, 0xffffffffffff1234ULL);
    g_assert_cmphex(j3_command(qts, a, 0x20, 0xd0), ==, 0x80);
    g_assert_cmphex(qtest_readq(qts, a), ==, UINT64_MAX);
    /* The buffer: any start address, but not over the end of the block. */
    g_assert_cmphex(j3_buffer(qts, a + 0x10, 32, 0x5a, 0xd0), ==, 0x80);
    g_assert_cmphex(qtest_readq(qts, a + 0x08), ==, UINT64_MAX);
    g_assert_cmphex(qtest_readq(qts, a + 0x10), ==, 0x5a5a5a5a5a5a5a5aULL);
    g_assert_cmphex(qtest_readq(qts, a + 0x28), ==, 0x5a5a5a5a5a5a5a5aULL);
    g_assert_cmphex(qtest_readq(qts, a + 0x30), ==, UINT64_MAX);
    g_assert_cmphex(j3_buffer(qts, b - 0x10, 32, 0x5a, 0xd0), ==, 0xb0);
    g_assert_cmphex(qtest_readq(qts, b - 0x10), ==, UINT64_MAX);
    g_assert_cmphex(qtest_readq(qts, b), ==, UINT64_MAX);
    g_assert_cmphex(j3_buffer(qts, b, 32, 0x5a, 0xff), ==, 0xb0);
    g_assert_cmphex(qtest_readq(qts, b), ==, UINT64_MAX);
    /* Second cycles that no command has. */
    g_assert_cmphex(j3_command(qts, b, 0x20, 0x00), ==, 0xb0);
    g_assert_cmphex(j3_command(qts, b, 0x60, 0x03), ==, 0xb0);
    g_assert_cmphex(j3_command(qts, b, 0xe8, 0x10), ==, 0xb0);

    g_assert_cmphex(j3_command(qts, a + 0x1000, 0x60, 0x01), ==, 0x80);
    g_assert_true(j3_locked(qts, a));
    g_assert_false(j3_locked(qts, b));
    g_assert_cmphex(j3_command(qts, a, 0x40, 0x1234), ==, 0x92);
    g_assert_cmphex(j3_command(qts, a, 0x20, 0xd0), ==, 0xa2);
    g_assert_cmphex(j3_buffer(qts, a, 32, 0x11, 0xd0), ==, 0x92);
    g_assert_cmphex(qtest_readq(qts, a), ==, UINT64_MAX);
    g_assert_cmphex(j3_command(qts, b, 0x40, 0x1234), ==, 0x80);
    qtest_system_reset(qts);
    g_assert_true(j3_locked(qts, a));
    g_assert_cmphex(j3_command(qts, b, 0x60, 0x01), ==, 0x80);
    g_assert_true(j3_locked(qts, b));
    g_assert_cmphex(j3_command(qts, J3_BASE, 0x60, 0xd0), ==, 0x80);
    g_assert_false(j3_locked(qts, a));
    g_assert_false(j3_locked(qts, b));
    g_assert_cmphex(j3_command(qts, a, 0x20, 0xd0), ==, 0x80);
    g_assert_cmphex(qtest_readq(qts, a + 0x10), ==, UINT64_MAX);
    BMC(kcs, 0x32, 0x19, 0x00, data, 'L', 'O', 'C', 'K', 0x28);
    g_assert_cmphex(j3_command(qts, a, 0x20, 0xd0), ==, 0xa8);
    qtest_quit(qts);

    g_unlink(path);
    g_rmdir(tmpdir);
}

/*
 * One BMC answers on the four interfaces: what one port sets, another reads.
 * The interfaces have no interrupt, so the BMC refuses to enable one
 * (IPMI 2.0 22.1), and a system reset gives the enables their defaults.
 */
static void test_pdh_bmc_shared(void)
{
    const uint64_t bt = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_BT;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[64];

    BMC(bmc_kcs[0], 0x06, 0x2f, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x08);
    BMC(bmc_kcs[0], 0x06, 0x2e, 0xcc, rsp, 0x0d);
    BMC(bmc_kcs[0], 0x06, 0x2e, 0xcc, rsp, 0x0e);
    BMC(bmc_kcs[0], 0x06, 0x2e, 0x00, rsp, 0x0c);
    BMC(bmc_kcs[1], 0x06, 0x2f, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x0c);
    bmc_bt_command(qts, bt, IPMI_NETFN_APP_LUN0, 0x2f, 1, NULL, 0, rsp,
                   sizeof(rsp));
    g_assert_cmphex(rsp[4], ==, 0x0c);
    qtest_system_reset(qts);
    BMC(bmc_kcs[2], 0x06, 0x2f, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x08);

    /* ACPI power state: bit 7 sets, 7Fh is "no change" (20.6, 20.7). */
    BMC(bmc_kcs[0], 0x06, 0x06, 0x00, rsp, 0x85, 0x83);
    BMC(bmc_kcs[1], 0x06, 0x06, 0x00, rsp, 0x80, 0x01);
    BMC(bmc_kcs[2], 0x06, 0x07, 0x00, rsp);
    g_assert_cmphex(lduw_le_p(rsp), ==, 0x0300);
    BMC(bmc_kcs[1], 0x06, 0x06, 0x00, rsp, 0xff, 0xff);
    BMC(bmc_kcs[2], 0x06, 0x07, 0x00, rsp);
    g_assert_cmphex(lduw_le_p(rsp), ==, 0x0300);

    /* Chassis Control: diagnostic interrupt, then power cycle (28.3). */
    BMC(bmc_kcs[1], 0x00, 0x02, 0x00, rsp, 0x04);
    BMC(bmc_kcs[1], 0x00, 0x02, 0x00, rsp, 0x02);
    qtest_qmp_eventwait(qts, "RESET");
    qtest_quit(qts);
}

/*
 * WRITE_START starts a transfer in every state (IPMI 2.0 9.11, 9.19), and
 * status bit 3 tells a control code from a data byte (Table 9-1).
 */
static void test_pdh_bmc_kcs_restart(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[64];

    /* In WRITE_STATE: the byte before it does not count. */
    qtest_writeb(qts, kcs + 1, IPMI_KCS_WRITE_START);
    qtest_writeb(qts, kcs, 0x55);
    g_assert_cmphex(qtest_readb(qts, kcs + 1), ==,
                    IPMI_KCS_STATE_WRITE | IPMI_KCS_OBF);
    g_assert_cmpuint(BMC(kcs, 0x06, 0x04, 0x00, rsp), ==, 2);

    /* In READ_STATE, with the answer half read. */
    qtest_writeb(qts, kcs + 1, IPMI_KCS_WRITE_START);
    qtest_writeb(qts, kcs, IPMI_NETFN_APP_LUN0);
    qtest_writeb(qts, kcs + 1, IPMI_KCS_WRITE_END);
    qtest_writeb(qts, kcs, IPMI_CMD_GET_DEVICE_ID);
    g_assert_cmphex(qtest_readb(qts, kcs + 1) & 0xc0, ==, IPMI_KCS_STATE_READ);
    qtest_readb(qts, kcs);
    g_assert_cmpuint(BMC(kcs, 0x06, 0x04, 0x00, rsp), ==, 2);

    /* In ERROR_STATE, after a bad control code. */
    qtest_writeb(qts, kcs + 1, 0x7f);
    g_assert_cmphex(qtest_readb(qts, kcs + 1) & 0xc0, ==, 0xc0);
    g_assert_cmpuint(BMC(kcs, 0x06, 0x04, 0x00, rsp), ==, 2);
    qtest_quit(qts);
}

static unsigned int bmc_sel_count(QTestState *qts)
{
    uint8_t rsp[64];

    BMC(bmc_kcs[0], 0x0a, 0x40, 0x00, rsp);
    return lduw_le_p(rsp + 1);
}

/* The watchdog timer's rules (IPMI 2.0 27.2 to 27.7). */
static void test_pdh_bmc_watchdog(void)
{
    QTestState *qts = qtest_init("-machine zx1 -m 256M");
    uint8_t rsp[64];
    unsigned int i;

    /* SMS/OS, NMI 2 s before the end, no action, 5 s: not running. */
    BMC(bmc_kcs[0], 0x06, 0x24, 0x00, rsp, 0x04, 0x20, 2, 0x10, 50, 0);
    BMC(bmc_kcs[1], 0x06, 0x25, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x04);
    g_assert_cmpuint(lduw_le_p(rsp + 4), ==, 50);
    g_assert_cmpuint(lduw_le_p(rsp + 6), ==, 50);
    /* It runs without an action, and the countdown has the pre-timeout. */
    BMC(bmc_kcs[0], 0x06, 0x22, 0x00, rsp);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    BMC(bmc_kcs[1], 0x06, 0x25, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x44);
    g_assert_cmpuint(lduw_le_p(rsp + 6), ==, 40);

    /* The pre-timeout sets the attention flag of each port. */
    qtest_clock_step(qts, 2LL * NANOSECONDS_PER_SECOND);
    for (i = 0; i < G_N_ELEMENTS(bmc_kcs); i++) {
        g_assert_cmphex(qtest_readb(qts, bmc_kcs[i] + 1) & IPMI_KCS_SMS_ATN,
                        ==, IPMI_KCS_SMS_ATN);
    }
    BMC(bmc_kcs[2], 0x06, 0x31, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x08);
    /* From there Reset Watchdog Timer does not restart it (27.5). */
    BMC(bmc_kcs[0], 0x06, 0x22, 0x00, rsp);
    BMC(bmc_kcs[1], 0x06, 0x25, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 6), ==, 20);
    qtest_clock_step(qts, 2LL * NANOSECONDS_PER_SECOND);
    BMC(bmc_kcs[1], 0x06, 0x25, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x04);
    g_assert_cmphex(rsp[3], ==, 0x10);
    g_assert_cmpuint(lduw_le_p(rsp + 6), ==, 0);

    /* Both are in the event log, with the event message buffer disabled. */
    g_assert_cmpuint(bmc_sel_count(qts), ==, 2);
    BMC(bmc_kcs[1], 0x0a, 0x43, 0x00, rsp, 0, 0, 0xff, 0xff, 0, 0xff);
    g_assert_cmphex(rsp[2 + 2], ==, 0x02);
    g_assert_cmphex(rsp[2 + 7], ==, 0x20);
    g_assert_cmphex(rsp[2 + 10], ==, 0x23);
    g_assert_cmphex(rsp[2 + 12], ==, 0x6f);
    g_assert_cmphex(rsp[2 + 13] & 0x0f, ==, 0x00);
    /* Its sensor's event status, which a re-arm clears (35.12, 35.13). */
    g_assert_cmpuint(BMC(bmc_kcs[1], 0x04, 0x2b, 0x00, rsp, 0x00), <=, 5);
    g_assert_cmphex(rsp[0] & 0xc0, ==, 0xc0);
    g_assert_cmphex(lduw_le_p(rsp + 1), ==, 0x0101);
    BMC(bmc_kcs[1], 0x04, 0x2a, 0x00, rsp, 0x00, 0x00);
    BMC(bmc_kcs[1], 0x04, 0x2b, 0x00, rsp, 0x00);
    g_assert_cmphex(lduw_le_p(rsp + 1), ==, 0x0000);

    /* Set clears the pre-timeout flag; "don't log" lasts one expiration. */
    BMC(bmc_kcs[0], 0x06, 0x24, 0x00, rsp, 0x84, 0x00, 0, 0x10, 10, 0);
    g_assert_cmphex(qtest_readb(qts, bmc_kcs[1] + 1) & IPMI_KCS_SMS_ATN, ==, 0);
    BMC(bmc_kcs[1], 0x06, 0x31, 0x00, rsp);
    g_assert_cmphex(rsp[0], ==, 0x00);
    for (i = 0; i < 3; i++) {
        BMC(bmc_kcs[0], 0x06, 0x25, 0x00, rsp);
        g_assert_cmphex(rsp[0], ==, i == 0 ? 0x84 : 0x04);
        BMC(bmc_kcs[0], 0x06, 0x22, 0x00, rsp);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        g_assert_cmpuint(bmc_sel_count(qts), ==, 2 + i);
    }

    /* Power cycle. */
    BMC(bmc_kcs[0], 0x06, 0x24, 0x00, rsp, 0x04, 0x03, 0, 0x10, 10, 0);
    BMC(bmc_kcs[0], 0x06, 0x22, 0x00, rsp);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmpuint(bmc_sel_count(qts), ==, 5);
    qtest_quit(qts);
}

/* The rules of the SEL's reservation and information (31.2, 31.4). */
static void test_pdh_bmc_sel_reservation(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[64], lo, hi;
    unsigned int i;

    BMC(kcs, 0x0a, 0x40, 0x00, rsp);
    g_assert_cmphex((uint32_t)ldl_le_p(rsp + 5), ==, UINT32_MAX);

#define ADD_SEL(cc) \
    BMC(kcs, 0x0a, 0x44, cc, rsp, 0, 0, 0xe0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, \
        11, 12, 13)
    ADD_SEL(0x00);
    /* From offset 0 no read needs a reservation, from another each does. */
    g_assert_cmpuint(BMC(kcs, 0x0a, 0x43, 0x00, rsp, 0, 0, 0x10, 0, 0, 8),
                     ==, 2 + 8);
    BMC(kcs, 0x0a, 0x43, 0xc5, rsp, 0, 0, 0x10, 0, 8, 8);
    BMC(kcs, 0x0a, 0x42, 0x00, rsp);
    lo = rsp[0];
    hi = rsp[1];
    BMC(kcs, 0x0a, 0x43, 0x00, rsp, lo, hi, 0x10, 0, 8, 8);
    /* A Cold Reset and a new record cancel it. */
    BMC(kcs, 0x06, 0x02, 0x00, rsp);
    BMC(kcs, 0x0a, 0x43, 0xc5, rsp, lo, hi, 0x10, 0, 8, 8);
    BMC(kcs, 0x0a, 0x42, 0x00, rsp);
    lo = rsp[0];
    hi = rsp[1];
    ADD_SEL(0x00);
    BMC(kcs, 0x0a, 0x43, 0xc5, rsp, lo, hi, 0x10, 0, 8, 8);
    BMC(kcs, 0x0a, 0x47, 0xc5, rsp, lo, hi, 'C', 'L', 'R', 0xaa);

    /* A record that does not fit sets the overflow flag until a clear. */
    for (i = 2; i < 1023; i++) {
        ADD_SEL(0x00);
    }
    BMC(kcs, 0x0a, 0x40, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 1), ==, 1023);
    g_assert_cmphex(rsp[13], ==, 0x03);
    ADD_SEL(0xc4);
#undef ADD_SEL
    BMC(kcs, 0x0a, 0x40, 0x00, rsp);
    g_assert_cmphex(rsp[13], ==, 0x83);
    BMC(kcs, 0x0a, 0x42, 0x00, rsp);
    lo = rsp[0];
    hi = rsp[1];
    BMC(kcs, 0x0a, 0x47, 0x00, rsp, lo, hi, 'C', 'L', 'R', 0xaa);
    BMC(kcs, 0x0a, 0x47, 0xc5, rsp, lo, hi, 'C', 'L', 'R', 0xaa);
    BMC(kcs, 0x0a, 0x40, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 1), ==, 0);
    g_assert_cmphex(rsp[13], ==, 0x03);

    /* No area takes a write (34.3). */
    BMC(kcs, 0x0a, 0x12, 0x80, rsp, 0x00, 0, 0, 0x55);
    qtest_quit(qts);
}

/* The sensor records (IPMI 2.0 33.9 to 33.13). */
static void test_pdh_bmc_sdr(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[64], lo, hi;

    BMC(kcs, 0x0a, 0x20, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 1), ==, 1);
    /* An OEM record of 8 bytes after its header. */
    BMC(kcs, 0x0a, 0x24, 0x00, rsp, 0, 0, 0x51, 0xc0, 8,
        1, 2, 3, 4, 5, 6, 7, 8);
    BMC(kcs, 0x0a, 0x20, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 1), ==, 2);
    /* FFFFh is the last record. */
    g_assert_cmpuint(BMC(kcs, 0x0a, 0x23, 0x00, rsp, 0, 0, 0xff, 0xff, 0,
                         0xff), ==, 2 + 13);
    g_assert_cmphex(lduw_le_p(rsp), ==, 0xffff);
    g_assert_cmphex(rsp[2 + 3], ==, 0xc0);

    BMC(kcs, 0x0a, 0x22, 0x00, rsp);
    lo = rsp[0];
    hi = rsp[1];
    BMC(kcs, 0x0a, 0x22, 0x00, rsp);
    g_assert_cmphex(lduw_le_p(rsp), !=, lo | hi << 8);
    BMC(kcs, 0x0a, 0x27, 0xc5, rsp, lo, hi, 'C', 'L', 'R', 0xaa);
    BMC(kcs, 0x0a, 0x22, 0x00, rsp);
    lo = rsp[0];
    hi = rsp[1];
    BMC(kcs, 0x0a, 0x27, 0x00, rsp, lo, hi, 'C', 'L', 'R', 0xaa);
    BMC(kcs, 0x0a, 0x20, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 1), ==, 0);
    qtest_quit(qts);
}

/* Read the 256 bytes of FRU device 5, the I/O riser. */
static void read_riser_fru(QTestState *qts, uint8_t *fru)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    uint8_t read[] = { IPMI_NETFN_STORAGE_LUN0, IPMI_CMD_READ_FRU_DATA,
                       0x05, 0x00, 0x00, 32 };
    uint8_t rsp[48];
    unsigned int i;

    for (i = 0; i < 256; i += 32) {
        read[3] = i;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, sizeof(read),
                                         rsp, sizeof(rsp)), ==, 4 + 32);
        g_assert_cmphex(rsp[2], ==, 0x00);
        memcpy(fru + i, rsp + 4, 32);
    }
}

/*
 * backplane=pcix: rope 4 is a dual PCI-X rope with the display adapter at
 * device 1 of its root (bus 10h for our firmware), no AGP capability, and
 * the riser area names the PCI-X riser.  An empty slot keeps the PCI-X
 * straps; a 33 MHz card latches the PCI pattern.
 */
static void test_zx1_backplane_pcix(void)
{
    const uint64_t rope = 0xfed20000;
    QTestState *qts = qtest_init("-machine zx1,backplane=pcix -m 256M -S");
    uint8_t fru[256];

    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    g_assert_cmphex(qtest_readw(qts, rope + 0x8000), ==, IA64_LBA_VENDOR_ID);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8620) & 0xffff, ==, 0x0440);
    g_assert_cmphex(qtest_readb(qts, rope + 0x8034), ==, 0xa0);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8610) & 0x100, ==, 0);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   1, 0, PCI_VENDOR_ID), ==,
                    0x1002);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   0, 0, PCI_VENDOR_ID), ==,
                    0xffff);
    read_riser_fru(qts, fru);
    g_assert_cmphex(fru[72 + 6 + 11], ==, 0xe0);
    g_assert_true(memcmp(fru + 72 + 6 + 12, "Longs Peak PCI-X riser", 22) == 0);
    g_assert_cmphex(fru_sum(fru + 72, 128), ==, 0);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1,backplane=pcix,vga=none -m 256M -S");
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8620) & 0xffff, ==, 0x7cc0);
    qtest_quit(qts);

    /* -vga places its adapter in the slot too, the bus's only device. */
    qts = qtest_init("-machine zx1,backplane=pcix -vga std -m 256M -S");
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   1, 0, PCI_VENDOR_ID), ==,
                    0x1234);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1,backplane=agp -m 256M -S");
    read_riser_fru(qts, fru);
    g_assert_true(memcmp(fru + 72 + 6 + 12, "Longs Peak I/O riser", 20) == 0);
    qtest_quit(qts);
}

/*
 * backplane=agp: an AGP display adapter takes the AGP slot (device 0 on the
 * Mercury bus), a PCI one slot 2 on rope 3 (device 1 on bus 30h), whose ioa
 * then latches the PCI pattern, with its I/O BAR in rope 3's share.  The
 * default machine carries the PCI-X riser.
 */
static void test_zx1_backplane_agp_seats(void)
{
    const uint64_t rope = 0xfed20000;
    QTestState *qts = qtest_init("-machine zx1,backplane=agp -m 256M -S");

    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8620) & 0xffff, ==, 0x0081);
    g_assert_cmphex(qtest_readq(qts, rope + 0x6620) & 0xffff, ==, 0x0460);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_ZX1_ROPE3_BUS,
                                   1, 0, PCI_VENDOR_ID), ==,
                    0x1002);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   0, 0, PCI_VENDOR_ID), ==,
                    0xffff);
    ia64_zx1_assign_bars(qts);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_ROPE3_BUS,
                                   1, 0, PCI_BASE_ADDRESS_1) & ~3u,
                    ==, 0x6000);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1,backplane=agp,vga=rage128gl -m 256M -S");
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    g_assert_cmphex(qtest_readq(qts, rope + 0x6620) & 0xffff, ==, 0x7ce0);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   0, 0, PCI_VENDOR_ID), ==,
                    0x1002);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_ZX1_ROPE3_BUS,
                                   1, 0, PCI_VENDOR_ID), ==,
                    0xffff);
    qtest_quit(qts);

    /* The GL on a PCI card goes to slot 2 like the RV100. */
    qts = qtest_init("-machine zx1,backplane=agp,vga=rage128glpci -m 256M -S");
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_ZX1_ROPE3_BUS,
                                   1, 0, PCI_DEVICE_ID), ==,
                    0x5245);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   0, 0, PCI_VENDOR_ID), ==,
                    0xffff);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1 -m 256M -S");
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    g_assert_cmphex(qtest_readq(qts, rope + 0x8620) & 0xffff, ==, 0x0440);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   1, 0, PCI_VENDOR_ID), ==,
                    0x1002);
    qtest_quit(qts);
}

/* The PCI-X riser has no AGP port: agp=on and an AGP card are refused. */
static void test_zx1_backplane_refusals(void)
{
    static const struct {
        const char *machine;
        const char *needle;
    } cases[] = {
        { "zx1,backplane=bogus", "backplane must be 'agp' or 'pcix'" },
        { "zx1,backplane=pcix,agp=on", "backplane=pcix has no AGP port" },
        { "zx1,backplane=pcix,vga=rage128gl", "vga=rage128gl is an AGP card" },
        { "zx1,backplane=pcix,vga=nv15gl", "vga=nv15gl is an AGP card" },
    };
    unsigned int i;

    for (i = 0; i < G_N_ELEMENTS(cases); i++) {
        const char *argv[] = {
            qtest_qemu_binary(NULL),
            "-machine", cases[i].machine,
            "-m", "256M",
            "-display", "none",
            "-S",
            NULL,
        };
        g_autofree char *stderr_text = NULL;
        g_autoptr(GError) error = NULL;
        int wait_status;

        g_assert_true(g_spawn_sync(NULL, (char **)argv, NULL,
                                   G_SPAWN_STDOUT_TO_DEV_NULL,
                                   NULL, NULL, NULL, &stderr_text,
                                   &wait_status, &error));
        g_assert_no_error(error);
        g_assert_true(WIFEXITED(wait_status));
        g_assert_cmpint(WEXITSTATUS(wait_status), ==, 1);
        g_assert_nonnull(strstr(stderr_text, cases[i].needle));
    }
}

/*
 * HP's firmware reads the product area at fixed offsets (longspeak_bmc.c):
 * every field has its own width, so each type/length byte sits where an IPMI
 * FRU parser also finds it.
 */
static void test_pdh_product_area(void)
{
    static const struct {
        uint8_t off;
        uint8_t type_length;
    } fields[] = {
        { 3, 0xc2 }, { 6, 0xe0 }, { 39, 0xcb }, { 51, 0xc6 }, { 58, 0xd4 },
        { 79, 0xe0 }, { 112, 0x41 }, { 113, 0x11 }, { 114, 0x04 },
        { 119, 0xc1 },
    };
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    uint8_t read[] = { IPMI_NETFN_STORAGE_LUN0, IPMI_CMD_READ_FRU_DATA,
                       0x00, 0x00, 0x00, 8 };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[48], area[128];
    unsigned int base, off, i;
    uint8_t sum = 0;

    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, sizeof(read),
                                     rsp, sizeof(rsp)), ==, 4 + 8);
    base = rsp[4 + 4] * 8;
    for (off = 0; off < sizeof(area); off += 32) {
        read[3] = (base + off) & 0xff;
        read[4] = (base + off) >> 8;
        read[5] = 32;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, sizeof(read),
                                         rsp, sizeof(rsp)), ==, 4 + 32);
        g_assert_cmphex(rsp[2], ==, 0x00);
        memcpy(area + off, rsp + 4, 32);
    }
    g_assert_cmpuint(area[1], ==, sizeof(area) / 8);
    for (i = 0; i < G_N_ELEMENTS(fields); i++) {
        g_assert_cmphex(area[fields[i].off], ==, fields[i].type_length);
    }
    g_assert_cmpmem(area + 4, 2, "QE", 2);
    g_assert_cmpmem(area + 7, 11, "Longs Peak", 11);
    g_assert_cmpmem(area + 40, 7, "QE-LP1", 7);
    g_assert_cmpmem(area + 59, 11, "QE00000001", 11);
    g_assert_cmphex(ldl_le_p(area + IA64_PDH_BMC_PRODUCT_ID_OFFSET), ==,
                    IA64_PDH_BMC_PRODUCT_ID);
    for (i = 0; i < sizeof(area); i++) {
        sum += area[i];
    }
    g_assert_cmphex(sum, ==, 0);
    qtest_quit(qts);
}

static void bmc_read_fru0(QTestState *qts, uint8_t *fru, unsigned int size)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    uint8_t read[] = { IPMI_NETFN_STORAGE_LUN0, IPMI_CMD_READ_FRU_DATA,
                       0x00, 0x00, 0x00, 32 };
    uint8_t rsp[48];
    unsigned int off;

    for (off = 0; off < size; off += 32) {
        read[3] = off & 0xff;
        read[4] = off >> 8;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, sizeof(read),
                                         rsp, sizeof(rsp)), ==, 4 + 32);
        g_assert_cmphex(rsp[2], ==, 0x00);
        memcpy(fru + off, rsp + 4, 32);
    }
}

/*
 * FRU 0 has the rx2600's 512-byte layout: an internal-use area and the
 * chassis, board and product areas where the rx2600 has them, each field of
 * the board area at the offset SAL_B reads it from, and 0xFF after the areas.
 */
static void test_pdh_board_fru_layout(void)
{
    static const struct {
        uint8_t off;
        uint8_t type_length;
    } board[] = {
        { 6, 0xca }, { 17, 0xe0 }, { 50, 0xd0 }, { 67, 0xcb }, { 79, 0x41 },
        { 80, 0x11 }, { 81, 0xc8 }, { 90, 0xc4 }, { 95, 0xc2 }, { 98, 0x10 },
        { 115, 0xc1 },
    };
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint8_t info[] = { IPMI_NETFN_STORAGE_LUN0,
                             IPMI_CMD_GET_FRU_AREA_INFO, 0x00 };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t fru[512], rsp[16];
    unsigned int i;

    g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, G_N_ELEMENTS(info),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmpuint(rsp[3] | rsp[4] << 8, ==, sizeof(fru));
    bmc_read_fru0(qts, fru, sizeof(fru));

    g_assert_cmpmem(fru, 5, "\x01\x01\x09\x0d\x1c", 5);
    g_assert_cmphex(fru_sum(fru, 8), ==, 0);
    g_assert_cmphex(fru[8], ==, 0x01);
    /* Chassis at 72: a rack chassis, part number 11, serial number 12. */
    g_assert_cmphex(fru[72 + 1], ==, 32 / 8);
    g_assert_cmphex(fru[72 + 2], ==, 0x17);
    g_assert_cmphex(fru[72 + 3], ==, 0xcb);
    g_assert_cmphex(fru[72 + 15], ==, 0xcc);
    g_assert_cmphex(fru[72 + 28], ==, 0xc1);
    g_assert_cmphex(fru_sum(fru + 72, 32), ==, 0);
    /* Board at 104, 120 bytes. */
    g_assert_cmphex(fru[104 + 1], ==, 120 / 8);
    for (i = 0; i < G_N_ELEMENTS(board); i++) {
        g_assert_cmphex(fru[104 + board[i].off], ==, board[i].type_length);
    }
    g_assert_cmpmem(fru + 104 + 7, 3, "QE", 3);
    g_assert_cmphex(fru_sum(fru + 104, 120), ==, 0);
    /* Product at 224; nothing follows the areas. */
    g_assert_cmphex(fru[224 + 1], ==, 128 / 8);
    g_assert_cmphex(fru_sum(fru + 224, 128), ==, 0);
    for (i = 224 + 128; i < sizeof(fru); i++) {
        g_assert_cmphex(fru[i], ==, 0xff);
    }
    qtest_quit(qts);
}

/* CRC-32 (IEEE 802.3), as the rx2600's BMC makes it of a module's SPD. */
static uint32_t spd_crc32(const uint8_t *p, unsigned int size)
{
    uint32_t crc = 0xffffffff;
    unsigned int i;

    while (size--) {
        crc ^= *p++;
        for (i = 0; i < 8; i++) {
            crc = crc & 1 ? crc >> 1 ^ 0xedb88320 : crc >> 1;
        }
    }
    return ~crc;
}

static void test_pdh_dimm_spd(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint8_t product[] = { IPMI_NETFN_STORAGE_LUN0,
                                IPMI_CMD_READ_FRU_DATA, 0x00, 0x00, 0x00, 4 };
    const uint8_t info[] = { IPMI_NETFN_STORAGE_LUN0,
                             IPMI_CMD_GET_FRU_AREA_INFO, 0x80 };
    const uint8_t spd[] = { IPMI_NETFN_STORAGE_LUN0,
                            IPMI_CMD_READ_FRU_DATA, 0x80, 0x00, 0x00, 32 };
    const uint8_t status[] = { IPMI_NETFN_STORAGE_LUN0, 0xd0, 0x81 };
    const uint8_t empty[] = { IPMI_NETFN_STORAGE_LUN0,
                              IPMI_CMD_GET_FRU_AREA_INFO, 0x88 };
    /* 1 GB fills the first pair with 512 MB modules and leaves the rest. */
    QTestState *qts = qtest_init("-machine zx1 -m 1G -S");
    uint8_t request[6];
    uint8_t rsp[80];
    uint8_t module[256];
    uint32_t crc_512m;
    unsigned int area;
    uint8_t sum;
    unsigned i;

    /*
     * The product area carries the id the firmware selects the table with;
     * the common header says where the area is.
     */
    memcpy(request, product, sizeof(request));
    request[5] = 8;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, request, sizeof(request),
                                     rsp, sizeof(rsp)), ==, 12);
    g_assert_cmphex(rsp[2], ==, 0x00);
    area = rsp[4 + 4] * 8 + IA64_PDH_BMC_PRODUCT_ID_OFFSET;
    g_assert_cmpuint(area, >, IA64_PDH_BMC_PRODUCT_ID_OFFSET);
    memcpy(request, product, sizeof(request));
    request[3] = area & 0xff;
    request[4] = area >> 8;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, request, sizeof(request),
                                     rsp, sizeof(rsp)), ==, 8);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmphex(ldl_le_p(rsp + 4), ==, IA64_PDH_BMC_PRODUCT_ID);

    g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, G_N_ELEMENTS(info),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmpuint(rsp[3] | rsp[4] << 8, ==, 256);

    /* DDR SDRAM, 13 row and 11 column addresses, one rank, four banks. */
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, spd, G_N_ELEMENTS(spd),
                                     rsp, sizeof(rsp)), ==, 4 + 32);
    g_assert_cmphex(rsp[4 + 2], ==, 0x07);
    g_assert_cmphex(rsp[4 + 3], ==, 13);
    g_assert_cmphex(rsp[4 + 4], ==, 11);
    g_assert_cmphex(rsp[4 + 5], ==, 1);
    g_assert_cmphex(rsp[4 + 17], ==, 4);

    /* The firmware checks the image against its own checksum byte. */
    memcpy(request, spd, sizeof(request));
    request[5] = 64;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, request, sizeof(request),
                                     rsp, sizeof(rsp)), ==, 4 + 64);
    for (i = 0, sum = 0; i < 63; i++) {
        sum += rsp[4 + i];
    }
    g_assert_cmphex(rsp[4 + 63], ==, sum);

    /*
     * HP's own command 0xd0 answers the CRC of a populated slot's module;
     * the firmware compares it with its saved memory configuration to see a
     * changed module.
     */
    memcpy(request, spd, sizeof(request));
    request[2] = 0x81;
    request[5] = 64;
    for (i = 0; i < sizeof(module); i += 64) {
        request[3] = i;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, request, sizeof(request),
                                         rsp, sizeof(rsp)), ==, 4 + 64);
        memcpy(module + i, rsp + 4, 64);
    }
    crc_512m = spd_crc32(module, sizeof(module));
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, status, G_N_ELEMENTS(status),
                                     rsp, sizeof(rsp)), ==, 3 + 4);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmphex((uint32_t)ldl_le_p(rsp + 3), ==, crc_512m);

    /* The second pair is empty at this size, so its device is not there. */
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, empty, G_N_ELEMENTS(empty),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], !=, 0x00);
    qtest_quit(qts);

    /* 2 GB puts 1 GB modules in the same slots: another CRC. */
    qts = qtest_init("-machine zx1 -m 2G -S");
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, status, G_N_ELEMENTS(status),
                                     rsp, sizeof(rsp)), ==, 3 + 4);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmphex((uint32_t)ldl_le_p(rsp + 3), !=, crc_512m);
    qtest_quit(qts);

    /*
     * 0xd0 to 86h and 87h answers as to 88h and 89h, the second pair; a
     * device without a module in the DIMM range answers cc CBh, any other
     * device cc CCh (rx2600 capture 2026-10-04, BMC-5, 6).
     */
    qts = qtest_init("-machine zx1 -m 4G -S");
    {
        uint8_t d0[] = { IPMI_NETFN_STORAGE_LUN0, 0xd0, 0x88 };
        uint32_t crc_88;

        g_assert_cmpuint(bmc_kcs_command(qts, kcs, d0, sizeof(d0),
                                         rsp, sizeof(rsp)), ==, 3 + 4);
        crc_88 = ldl_le_p(rsp + 3);
        d0[2] = 0x86;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, d0, sizeof(d0),
                                         rsp, sizeof(rsp)), ==, 3 + 4);
        g_assert_cmphex((uint32_t)ldl_le_p(rsp + 3), ==, crc_88);
        d0[2] = 0x8e;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, d0, sizeof(d0),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xcb);
        d0[2] = 0x05;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, d0, sizeof(d0),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xcc);
    }
    qtest_quit(qts);
}

static void test_pdh_clock(void)
{
    const uint64_t rtc = IA64_PDH_DEV5B_BASE + IA64_PDH_RTC;
    /* 1998-01-01 00:00:00, a Thursday, with the month register E32K bit. */
    const uint8_t reset_time[] = { 0x00, 0x00, 0x00, 0x04,
                                   0x01, 0x41, 0x98, 0x19 };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t before, after;
    unsigned i;

    /* Register 0 is the seconds; the part has no hundredths register. */
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc)), <=, 59);
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc + 1)), <=, 59);
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc + 2)), <=, 23);
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc + 5) & 0x1f), >=, 1);
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc + 5) & 0x1f), <=, 12);
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc + 7)), >=, 20);
    before = qtest_readb(qts, rtc);
    qtest_clock_step(qts, 3 * 1000LL * 1000 * 1000);
    after = qtest_readb(qts, rtc);
    g_assert_cmpuint(bcd(after), ==, (bcd(before) + 3) % 60);

    /* Control B bit 7 clear freezes the registers. */
    qtest_writeb(qts, rtc + 0x0f, 0x00);
    before = qtest_readb(qts, rtc);
    qtest_clock_step(qts, 3 * 1000LL * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc), ==, before);
    qtest_writeb(qts, rtc + 0x0f, 0x80);
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc)), ==, (bcd(before) + 3) % 60);

    /* The time the vendor firmware writes when it rejects the clock. */
    qtest_writeb(qts, rtc + 0x0f, 0x00);
    for (i = 0; i < ARRAY_SIZE(reset_time); i++) {
        qtest_writeb(qts, rtc + i, reset_time[i]);
    }
    qtest_writeb(qts, rtc + 0x0f, 0x80);
    for (i = 0; i < ARRAY_SIZE(reset_time); i++) {
        g_assert_cmphex(qtest_readb(qts, rtc + i), ==, reset_time[i]);
    }

    /*
     * A frozen write loads as one: day 31 and October, written in that
     * order on 30 September, give 31 October and not 1 October.
     */
    qtest_writeb(qts, rtc + 0x0f, 0x00);
    qtest_writeb(qts, rtc + 4, 0x30);
    qtest_writeb(qts, rtc + 5, 0x49);
    qtest_writeb(qts, rtc + 0x0f, 0x80);
    g_assert_cmphex(qtest_readb(qts, rtc + 4), ==, 0x30);
    qtest_writeb(qts, rtc + 0x0f, 0x00);
    qtest_writeb(qts, rtc + 4, 0x31);
    qtest_writeb(qts, rtc + 5, 0x50);
    g_assert_cmphex(qtest_readb(qts, rtc + 4), ==, 0x31);
    qtest_writeb(qts, rtc + 0x0f, 0x80);
    g_assert_cmphex(qtest_readb(qts, rtc + 4), ==, 0x31);
    g_assert_cmphex(qtest_readb(qts, rtc + 5), ==, 0x50);
    g_assert_cmphex(qtest_readb(qts, rtc + 6), ==, 0x98);
    g_assert_cmphex(qtest_readb(qts, rtc + 7), ==, 0x19);

    /* The window is 256 bytes behind an address and a data register. */
    for (i = 0; i < 4; i++) {
        qtest_writeb(qts, rtc + 0x10, i * 64);
        qtest_writeb(qts, rtc + 0x13, 0xa0 + i);
    }
    for (i = 0; i < 4; i++) {
        qtest_writeb(qts, rtc + 0x10, i * 64);
        g_assert_cmphex(qtest_readb(qts, rtc + 0x13), ==, 0xa0 + i);
    }

    qtest_quit(qts);
}

/* 2026-10-05 23:59:58, with day register 7. */
static const uint8_t pdh_clock_late[] = { 0x58, 0x59, 0x23, 0x07,
                                          0x05, 0x10, 0x26, 0x20 };

static void pdh_clock_set(QTestState *qts, uint64_t rtc, const uint8_t *time)
{
    unsigned i;

    qtest_writeb(qts, rtc + 0x0f, 0x00);
    for (i = 0; i < 8; i++) {
        qtest_writeb(qts, rtc + i, time[i]);
    }
    qtest_writeb(qts, rtc + 0x0f, 0x80);
}

static void pdh_clock_alarm(QTestState *qts, uint64_t rtc, uint8_t s,
                            uint8_t m, uint8_t h, uint8_t d)
{
    qtest_writeb(qts, rtc + 0x08, s);
    qtest_writeb(qts, rtc + 0x09, m);
    qtest_writeb(qts, rtc + 0x0a, h);
    qtest_writeb(qts, rtc + 0x0b, d);
    qtest_readb(qts, rtc + 0x0e);
}

/* Steps in 100 ms until TDF; returns the time it took, or 0 for none. */
static unsigned pdh_clock_wait_alarm(QTestState *qts, uint64_t rtc,
                                     unsigned limit_ms)
{
    unsigned ms;

    for (ms = 100; ms <= limit_ms; ms += 100) {
        qtest_clock_step(qts, 100 * 1000 * 1000);
        if (qtest_readb(qts, rtc + 0x0e) & 0x08) {
            return ms;
        }
    }
    return 0;
}

/* The DS1501/DS1511 data sheet (19-6820, rev 10/13), registers 08h-13h. */
static void test_pdh_clock_control(void)
{
    const uint64_t rtc = IA64_PDH_DEV5B_BASE + IA64_PDH_RTC;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t month, sec;
    unsigned ms;

    /* The power-on sets KSF (rx2600); a read of control A clears it. */
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x04);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0f), ==, 0x80);

    /* PRS and PAB are storage; KSF clears PAB, and with KIE sets IRQF. */
    qtest_writeb(qts, rtc + 0x0e, 0x30);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x30);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x30);
    qtest_writeb(qts, rtc + 0x0e, 0x34);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x24);
    qtest_writeb(qts, rtc + 0x0f, 0x84);
    qtest_writeb(qts, rtc + 0x0e, 0xc4);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x05);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    qtest_writeb(qts, rtc + 0x0f, 0x80);

    /* 08h-0Dh hold what is written; bit 6 of the alarm hours is 0. */
    pdh_clock_alarm(qts, rtc, 0x7f, 0x7f, 0x7f, 0x3f);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x08), ==, 0x7f);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x09), ==, 0x7f);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0a), ==, 0x3f);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0b), ==, 0x3f);
    /* The rx2600's alarm values can never match. */
    g_assert_cmpuint(pdh_clock_wait_alarm(qts, rtc, 3000), ==, 0);

    /*
     * The rx2600's watchdog, 04 00: 40 ms.  A timeout sets WDF with WDE 0,
     * and the watchdog reloads.
     */
    qtest_writeb(qts, rtc + 0x0c, 0x04);
    qtest_writeb(qts, rtc + 0x0d, 0x00);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0c), ==, 0x04);
    qtest_clock_step(qts, 30 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    qtest_clock_step(qts, 20 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x02);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    qtest_clock_step(qts, 40 * 1000 * 1000);
    qtest_writeb(qts, rtc + 0x0e, 0x00);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    /* WDE alone: WDF with IRQF, again and again. */
    qtest_writeb(qts, rtc + 0x0f, 0x82);
    qtest_clock_step(qts, 40 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x03);
    qtest_clock_step(qts, 40 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x03);
    /* WDE with WDS: one shot, which clears WDE. */
    qtest_writeb(qts, rtc + 0x0f, 0x83);
    qtest_writeb(qts, rtc + 0x0d, 0x00);
    qtest_clock_step(qts, 50 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0f), ==, 0x81);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x02);
    /* 00 00 stops it. */
    qtest_writeb(qts, rtc + 0x0c, 0x00);
    qtest_clock_step(qts, 100 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    qtest_writeb(qts, rtc + 0x0f, 0x80);

    /*
     * The day register keeps what is written, steps from 7 to 1 at midnight,
     * and stays when the date is written.  A day alarm matches it.
     */
    pdh_clock_set(qts, rtc, pdh_clock_late);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x03), ==, 0x07);
    pdh_clock_alarm(qts, rtc, 0x00, 0x00, 0x00, 0x41);
    qtest_writeb(qts, rtc + 0x0f, 0x88);
    ms = pdh_clock_wait_alarm(qts, rtc, 3000);
    g_assert_cmpuint(ms, >, 1000);
    g_assert_cmpuint(ms, <=, 2000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x00), ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x03), ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x04), ==, 0x06);
    qtest_writeb(qts, rtc + 0x04, 0x20);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x03), ==, 0x01);

    /* A date alarm, with TIE: TDF and IRQF. */
    pdh_clock_set(qts, rtc, pdh_clock_late);
    pdh_clock_alarm(qts, rtc, 0x00, 0x00, 0x00, 0x06);
    qtest_writeb(qts, rtc + 0x0f, 0x88);
    qtest_clock_step(qts, 1000 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    ms = pdh_clock_wait_alarm(qts, rtc, 2000);
    g_assert_cmpuint(ms, >, 0);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x04), ==, 0x06);
    /* A match while nothing reads the part sets TDF all the same... */
    pdh_clock_set(qts, rtc, pdh_clock_late);
    qtest_clock_step(qts, 3000LL * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x08);
    /* ...but not while TE is 0, nor later for that second. */
    pdh_clock_set(qts, rtc, pdh_clock_late);
    qtest_writeb(qts, rtc + 0x0f, 0x08);
    qtest_clock_step(qts, 3000LL * 1000 * 1000);
    qtest_writeb(qts, rtc + 0x0f, 0x88);
    g_assert_cmpuint(pdh_clock_wait_alarm(qts, rtc, 100), ==, 0);

    /* Seconds match: once a minute. */
    pdh_clock_set(qts, rtc, pdh_clock_late);
    pdh_clock_alarm(qts, rtc, 0x05, 0x80, 0x80, 0x80);
    ms = pdh_clock_wait_alarm(qts, rtc, 10000);
    g_assert_cmpuint(ms, >, 6000);
    g_assert_cmpuint(ms, <=, 7000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x00), ==, 0x05);
    g_assert_cmpuint(pdh_clock_wait_alarm(qts, rtc, 2000), ==, 0);

    /*
     * A mask set that Table 3 does not list gives once a second, but only
     * while TE is 1, and not for the seconds that passed while it was 0.
     */
    pdh_clock_alarm(qts, rtc, 0x80, 0x00, 0x80, 0x00);
    g_assert_cmpuint(pdh_clock_wait_alarm(qts, rtc, 1100), >, 0);
    qtest_writeb(qts, rtc + 0x0f, 0x08);
    g_assert_cmpuint(pdh_clock_wait_alarm(qts, rtc, 3000), ==, 0);
    qtest_writeb(qts, rtc + 0x0f, 0x88);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x0e), ==, 0x00);
    g_assert_cmpuint(pdh_clock_wait_alarm(qts, rtc, 1100), >, 0);
    qtest_writeb(qts, rtc + 0x0f, 0x80);
    pdh_clock_alarm(qts, rtc, 0x00, 0x00, 0x00, 0x00);

    /* BME: the RAM address steps after each data access and wraps. */
    qtest_writeb(qts, rtc + 0x0f, 0xa0);
    qtest_writeb(qts, rtc + 0x10, 0xfe);
    qtest_writeb(qts, rtc + 0x13, 0x11);
    qtest_writeb(qts, rtc + 0x13, 0x22);
    qtest_writeb(qts, rtc + 0x13, 0x33);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x10), ==, 0x01);
    qtest_writeb(qts, rtc + 0x10, 0xfe);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x13), ==, 0x11);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x13), ==, 0x22);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x13), ==, 0x33);
    qtest_writeb(qts, rtc + 0x0f, 0x80);
    qtest_writeb(qts, rtc + 0x10, 0xfe);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x13), ==, 0x11);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x13), ==, 0x11);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x10), ==, 0xfe);

    /* EOSC stops the count; clearing it lets the count go on. */
    month = qtest_readb(qts, rtc + 0x05) & 0x1f;
    qtest_writeb(qts, rtc + 0x05, 0x80 | month);
    sec = qtest_readb(qts, rtc + 0x00);
    qtest_clock_step(qts, 3000LL * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x00), ==, sec);
    g_assert_cmphex(qtest_readb(qts, rtc + 0x05), ==, 0x80 | month);
    qtest_writeb(qts, rtc + 0x05, month);
    qtest_clock_step(qts, 3000LL * 1000 * 1000);
    g_assert_cmpuint(bcd(qtest_readb(qts, rtc + 0x00)), ==,
                     (bcd(sec) + 3) % 60);

    qtest_quit(qts);
}

static void test_pdh_bmc(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint64_t bt = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_BT;
    const uint8_t self_test[] = { IPMI_NETFN_APP_LUN0, IPMI_CMD_SELF_TEST };
    /* Get Self Test Results: no error, and no device-specific error. */
    const uint8_t expect[] = { 0x1c, IPMI_CMD_SELF_TEST, 0x00, 0x55, 0x00 };
    const uint8_t fru_info[] = { IPMI_NETFN_STORAGE_LUN0,
                                 IPMI_CMD_GET_FRU_AREA_INFO, 0x00 };
    const uint8_t fru_read[] = { IPMI_NETFN_STORAGE_LUN0,
                                 IPMI_CMD_READ_FRU_DATA, 0x00, 0x00, 0x00, 8 };
    uint8_t fru_area[] = { IPMI_NETFN_STORAGE_LUN0,
                           IPMI_CMD_READ_FRU_DATA, 0x00, 0x00, 0x00, 0x00 };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[160];
    uint8_t sum = 0;
    unsigned i;

    g_assert_cmpuint(bmc_kcs_command(qts, kcs, self_test,
                                     G_N_ELEMENTS(self_test),
                                     rsp, sizeof(rsp)),
                     ==, G_N_ELEMENTS(expect));
    g_assert_cmpmem(rsp, G_N_ELEMENTS(expect), expect, G_N_ELEMENTS(expect));

    /* The FRU has a common header: format version 1 and a zero checksum. */
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, fru_info,
                                     G_N_ELEMENTS(fru_info),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmpuint(rsp[3] | rsp[4] << 8, >=, 8);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, fru_read,
                                     G_N_ELEMENTS(fru_read),
                                     rsp, sizeof(rsp)), ==, 12);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmphex(rsp[3], ==, 8);
    g_assert_cmphex(rsp[4], ==, 0x01);
    for (i = 0; i < 8; i++) {
        sum += rsp[4 + i];
    }
    g_assert_cmphex(sum, ==, 0);

    /* The board area it points at is a whole area, checksum and all. */
    fru_area[3] = rsp[4 + 3] * 8;
    g_assert_cmpuint(fru_area[3], >, 0);
    fru_area[5] = 2;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, fru_area, G_N_ELEMENTS(fru_area),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmphex(rsp[4], ==, 0x01);
    fru_area[5] = rsp[5] * 8;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, fru_area, G_N_ELEMENTS(fru_area),
                                     rsp, sizeof(rsp)), ==, 4 + fru_area[5]);
    for (i = 0, sum = 0; i < fru_area[5]; i++) {
        sum += rsp[4 + i];
    }
    g_assert_cmphex(sum, ==, 0);

    /*
     * Each processor has its information ROM in FRU device 0x20 + n and its
     * scratch EEPROM at 0x24 + n, for the processors there are.  The ROM has
     * the layout of 250945-002 Table 6-4, every section summing to zero; the
     * blank scratch EEPROM reads zero where the firmware tests the ROM first.
     */
    {
        static const uint8_t sections[] = { 0x0e, 0x17, 0x28, 0x37, 0x3e,
                                            0x63, 0x67, 0x7a };
        uint8_t rom[128];
        unsigned int at, s;

        for (at = 0; at < sizeof(rom); at += 16) {
            const uint8_t read[] = { IPMI_NETFN_STORAGE_LUN0,
                                     IPMI_CMD_READ_FRU_DATA, 0x20, at, 0,
                                     16 };

            g_assert_cmpuint(bmc_kcs_command(qts, kcs, read,
                                             G_N_ELEMENTS(read),
                                             rsp, sizeof(rsp)), ==, 4 + 16);
            g_assert_cmphex(rsp[2], ==, 0x00);
            memcpy(rom + at, rsp + 4, 16);
        }
        g_assert_cmpuint(lduw_le_p(rom + 0x01), ==, 128);
        g_assert_cmpmem(rom + 0x03, 8, sections, sizeof(sections));
        for (s = 0; s < G_N_ELEMENTS(sections); s++) {
            unsigned int from = s ? sections[s - 1] : 0;

            for (i = from, sum = 0; i < sections[s]; i++) {
                sum += rom[i];
            }
            g_assert_cmphex(sum, ==, 0);
        }
        g_assert_cmphex(rom[0x16], !=, 0);
        /* CPUID[3] of -cpu madison, 1300 MHz on a 200 MHz bus, 3 MB L3. */
        g_assert_cmphex(ldl_be_p(rom + 0x17), ==, 0x001f0105);
        g_assert_cmphex(lduw_le_p(rom + 0x1e), ==, 0x1300);
        g_assert_cmphex(lduw_le_p(rom + 0x20), ==, 0x0200);
        g_assert_cmphex(lduw_le_p(rom + 0x2c), ==, 0x3072);
        g_assert_cmpmem(rom + 0x3e, 7, "80543KC", 7);
    }
    {
        const uint8_t info[] = { IPMI_NETFN_STORAGE_LUN0,
                                 IPMI_CMD_GET_FRU_AREA_INFO, 0x20 };
        const uint8_t present[] = { IPMI_NETFN_STORAGE_LUN0,
                                    IPMI_CMD_READ_FRU_DATA, 0x24, 0x16, 0, 1 };
        const uint8_t beyond[] = { IPMI_NETFN_STORAGE_LUN0,
                                   IPMI_CMD_READ_FRU_DATA, 0x20, 0x80, 0, 1 };
        const uint8_t absent[] = { IPMI_NETFN_STORAGE_LUN0,
                                   IPMI_CMD_READ_FRU_DATA, 0x21, 0x16, 0, 1 };

        g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, G_N_ELEMENTS(info),
                                         rsp, sizeof(rsp)), ==, 6);
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmpuint(rsp[3] | rsp[4] << 8, ==, 128);

        g_assert_cmpuint(bmc_kcs_command(qts, kcs, present,
                                         G_N_ELEMENTS(present),
                                         rsp, sizeof(rsp)), ==, 5);
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmphex(rsp[3], ==, 1);
        g_assert_cmphex(rsp[4], ==, 0x00);

        /* Past the area, and a device the board does not have. */
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, beyond, G_N_ELEMENTS(beyond),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xc9);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, absent, G_N_ELEMENTS(absent),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xcb);
    }

    /* The same self test over the BT, which carries a length and a sequence. */
    g_assert_cmpuint(bmc_bt_command(qts, bt, IPMI_NETFN_APP_LUN0,
                                    IPMI_CMD_SELF_TEST, 0x77, NULL, 0,
                                    rsp, sizeof(rsp)),
                     ==, G_N_ELEMENTS(expect) + 1);
    g_assert_cmphex(rsp[0], ==, expect[0]);
    g_assert_cmphex(rsp[1], ==, 0x77);
    g_assert_cmpmem(rsp + 2, G_N_ELEMENTS(expect) - 1,
                    expect + 1, G_N_ELEMENTS(expect) - 1);

    /*
     * The BT reports what this board's BMC can take: the firmware sizes a
     * request from the buffer size, and will not use a BT that recommends no
     * retries at all.
     */
    g_assert_cmpuint(bmc_bt_command(qts, bt, IPMI_NETFN_APP_LUN0, 0x36, 0x78,
                                    NULL, 0, rsp, sizeof(rsp)), ==, 9);
    g_assert_cmphex(rsp[3], ==, 0x00);
    g_assert_cmphex(rsp[4], ==, 1);
    g_assert_cmphex(rsp[5], ==, IA64_PDH_BMC_BT_BUFFER);
    g_assert_cmphex(rsp[6], ==, IA64_PDH_BMC_BT_BUFFER);
    g_assert_cmphex(rsp[7], ==, 16);
    g_assert_cmphex(rsp[8], ==, 3);

    qtest_quit(qts);
}

/*
 * The firmware tries the BMC on all four ports (BT, KCS1 to KCS3) and takes
 * any one that does not answer as a failed BMC port; each reports the
 * rx2600's BMC identity.
 */
static void test_pdh_bmc_ports(void)
{
    static const uint64_t kcs[] = {
        IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS,
        IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS2,
        IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS3,
    };
    const uint64_t bt = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_BT;
    const uint8_t get_id[] = { IPMI_NETFN_APP_LUN0, IPMI_CMD_GET_DEVICE_ID };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[64];
    unsigned i;

    for (i = 0; i < G_N_ELEMENTS(kcs); i++) {
        g_assert_cmpuint(bmc_kcs_command(qts, kcs[i], get_id,
                                         G_N_ELEMENTS(get_id),
                                         rsp, sizeof(rsp)), ==, 3 + 11);
        g_assert_cmphex(rsp[0], ==, IPMI_NETFN_APP_LUN0 | 0x04);
        g_assert_cmphex(rsp[1], ==, IPMI_CMD_GET_DEVICE_ID);
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmphex(rsp[5], ==, IA64_PDH_BMC_FW_MAJOR);
        g_assert_cmphex(rsp[6], ==, IA64_PDH_BMC_FW_MINOR);
        g_assert_cmphex(rsp[7], ==, IA64_PDH_BMC_IPMI_VERSION);
    }
    g_assert_cmpuint(bmc_bt_command(qts, bt, IPMI_NETFN_APP_LUN0,
                                    IPMI_CMD_GET_DEVICE_ID, 0x79, NULL, 0,
                                    rsp, sizeof(rsp)), ==, 4 + 11);
    g_assert_cmphex(rsp[3], ==, 0x00);
    g_assert_cmphex(rsp[6], ==, IA64_PDH_BMC_FW_MAJOR);
    g_assert_cmphex(rsp[7], ==, IA64_PDH_BMC_FW_MINOR);
    g_assert_cmphex(rsp[8], ==, IA64_PDH_BMC_IPMI_VERSION);
    qtest_quit(qts);
}

/*
 * The rx2600's BMC answers (rx2600 capture 2026-10-04, BMC-1): its Get
 * Device ID, a zero device GUID, the chassis, a power-on counter in 5-minute
 * units, an SDR repository clock that counts from the BMC's start, and
 * cc C1h or C2h for what it does not keep.
 */
static void test_pdh_bmc_identity(void)
{
    static const struct {
        uint8_t netfn, cmd;
        uint8_t len;
        uint8_t data[16];
    } answers[] = {
        { 0x06, 0x01, 11, { IA64_PDH_BMC_DEVICE_ID, IA64_PDH_BMC_DEVICE_REV,
                            0x01, 0x53, 0x01, 0x3f, 0x0b, 0x00, 0x00,
                            0x01, 0x82 } },
        { 0x06, 0x08, 16, { 0 } },
        /* The BT's capabilities, asked over a KCS (2026-10-10, BMC-2). */
        { 0x06, 0x36, 5, { 1, 64, 64, 16, 3 } },
        { 0x00, 0x00, 5, { 0x07, 0x20, 0x20, 0x20, 0x20 } },
        { 0x00, 0x01, 3, { 0x01, 0x01, 0x00 } },
    };
    static const struct {
        uint8_t netfn, cmd, cc;
    } refused[] = {
        { 0x06, 0x37, 0xc1 }, { 0x06, 0x42, 0xc1 }, { 0x00, 0x07, 0xc2 },
        { 0x00, 0x09, 0xc2 }, { 0x04, 0x01, 0xc2 }, { 0x04, 0x10, 0xc2 },
    };
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS2;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t req[5] = { 0 };
    uint8_t rsp[64];
    unsigned int i;

    for (i = 0; i < G_N_ELEMENTS(answers); i++) {
        req[0] = answers[i].netfn << 2;
        req[1] = answers[i].cmd;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, req, 2, rsp, sizeof(rsp)),
                         ==, 3 + answers[i].len);
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmpmem(rsp + 3, answers[i].len, answers[i].data,
                        answers[i].len);
    }
    for (i = 0; i < G_N_ELEMENTS(refused); i++) {
        req[0] = refused[i].netfn << 2;
        req[1] = refused[i].cmd;
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, req, 5, rsp, sizeof(rsp)),
                         ==, 3);
        g_assert_cmphex(rsp[2], ==, refused[i].cc);
    }

    qtest_clock_step(qts, 601 * NANOSECONDS_PER_SECOND);
    req[0] = 0x00 << 2;
    req[1] = 0x0f;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, req, 2, rsp, sizeof(rsp)),
                     ==, 3 + 5);
    g_assert_cmphex(rsp[3], ==, 5);
    g_assert_cmpuint(ldl_le_p(rsp + 4), ==, 2);
    req[0] = 0x0a << 2;
    req[1] = 0x28;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, req, 2, rsp, sizeof(rsp)),
                     ==, 3 + 4);
    g_assert_cmpuint(ldl_le_p(rsp + 3), ==, 601);
    qtest_quit(qts);
}

/*
 * One event log behind the BMC's interfaces: a record added through KCS1
 * reads back through KCS2, in the rx2600's shape (capture 2026-10-04,
 * BMC-9), and a platform event message becomes a system event record with
 * the log's time.
 */
static void test_pdh_bmc_sel(void)
{
    const uint64_t kcs1 = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint64_t kcs2 = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS2;
    const uint8_t info[] = { 0x0a << 2, 0x40 };
    const uint8_t alloc[] = { 0x0a << 2, 0x41 };
    const uint8_t reserve[] = { 0x0a << 2, 0x42 };
    const uint8_t set_time[] = { 0x0a << 2, 0x49, 0x00, 0x10, 0x00, 0x00 };
    uint8_t add[18] = { 0x0a << 2, 0x44, 0x00, 0x00, 0xe0, 0x00, 0x0b, 0x02,
                        0x80, 0x54, 0x06 };
    const uint8_t event[] = { 0x04 << 2, 0x02, 0x41, 0x03, 0x12, 0x00, 0x6f,
                              0x41, 0x8f, 0xff };
    uint8_t get[] = { 0x0a << 2, 0x43, 0, 0, 0x00, 0x00, 0, 0xff };
    uint8_t clear[] = { 0x0a << 2, 0x47, 0, 0, 'C', 'L', 'R', 0xaa };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[64];

    g_assert_cmpuint(bmc_kcs_command(qts, kcs2, info, sizeof(info),
                                     rsp, sizeof(rsp)), ==, 3 + 14);
    g_assert_cmphex(rsp[3], ==, 0x01);
    g_assert_cmpuint(lduw_le_p(rsp + 4), ==, 0);
    g_assert_cmpuint(lduw_le_p(rsp + 6), ==, 1023 * 16);
    g_assert_cmphex(rsp[16], ==, 0x03);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs2, alloc, sizeof(alloc),
                                     rsp, sizeof(rsp)), ==, 3 + 9);
    g_assert_cmpuint(lduw_le_p(rsp + 3), ==, 1023);
    g_assert_cmpuint(lduw_le_p(rsp + 5), ==, 16);

    g_assert_cmpuint(bmc_kcs_command(qts, kcs1, set_time, sizeof(set_time),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs1, add, sizeof(add),
                                     rsp, sizeof(rsp)), ==, 3 + 2);
    g_assert_cmpuint(lduw_le_p(rsp + 3), ==, 0x10);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs1, event, sizeof(event),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0x00);

    g_assert_cmpuint(bmc_kcs_command(qts, kcs2, get, sizeof(get),
                                     rsp, sizeof(rsp)), ==, 3 + 2 + 16);
    g_assert_cmpuint(lduw_le_p(rsp + 3), ==, 0x20);
    g_assert_cmpmem(rsp + 5 + 2, 9, add + 4, 9);
    get[4] = 0x20;
    g_assert_cmpuint(bmc_kcs_command(qts, kcs2, get, sizeof(get),
                                     rsp, sizeof(rsp)), ==, 3 + 2 + 16);
    g_assert_cmpuint(lduw_le_p(rsp + 3), ==, 0xffff);
    g_assert_cmphex(rsp[5 + 2], ==, 0x02);
    g_assert_cmpuint(ldl_le_p(rsp + 5 + 3), ==, 0x1000);
    g_assert_cmphex(rsp[5 + 7], ==, 0x41);
    g_assert_cmpmem(rsp + 5 + 9, 7, event + 3, 7);

    /* Clearing takes the reservation. */
    g_assert_cmpuint(bmc_kcs_command(qts, kcs2, clear, sizeof(clear),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0xc5);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs1, reserve, sizeof(reserve),
                                     rsp, sizeof(rsp)), ==, 3 + 2);
    clear[2] = rsp[3];
    clear[3] = rsp[4];
    g_assert_cmpuint(bmc_kcs_command(qts, kcs2, clear, sizeof(clear),
                                     rsp, sizeof(rsp)), ==, 3 + 1);
    g_assert_cmphex(rsp[3], ==, 0x01);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs1, info, sizeof(info),
                                     rsp, sizeof(rsp)), ==, 3 + 14);
    g_assert_cmpuint(lduw_le_p(rsp + 4), ==, 0);
    g_assert_cmpuint(ldl_le_p(rsp + 12), ==, 0x1000);
    qtest_quit(qts);
}

/* One storage command (network function 0Ah), answered with cc @cc. */
static size_t bmc_storage(QTestState *qts, uint8_t cmd, const uint8_t *data,
                          size_t len, uint8_t cc, uint8_t *rsp)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    uint8_t req[32] = { 0x0a << 2, cmd };
    size_t n;

    memcpy(req + 2, data, len);
    n = bmc_kcs_command(qts, kcs, req, 2 + len, rsp, 64);
    g_assert_cmpuint(n, >=, 3);
    g_assert_cmphex(rsp[2], ==, cc);
    return n - 3;
}

static uint32_t bmc_fpl_last(QTestState *qts)
{
    uint8_t rsp[64];

    /* The rx2600's answer but for the count and the time (B20). */
    g_assert_cmpuint(bmc_storage(qts, 0xc0, NULL, 0, 0x00, rsp), ==, 14);
    g_assert_cmphex(rsp[3], ==, 0x11);
    g_assert_cmpuint(ldl_le_p(rsp + 4), ==, 400);
    g_assert_cmphex(rsp[16], ==, 0x11);
    return ldl_le_p(rsp + 8);
}

/*
 * HP's forward progress log: a ring of 400 records, numbered from 1 since it
 * was cleared, which also takes what goes into the event log.
 */
static void test_pdh_bmc_fpl(void)
{
    uint8_t record[16] = { 0x00, 0x00, 0xe0 };
    uint8_t event[16] = { 0x00, 0x00, 0x02 };
    const uint8_t set_time[] = { 0x00, 0x10, 0x00, 0x00 };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[64];
    uint8_t id[2];
    unsigned int i;

    g_assert_cmpuint(bmc_fpl_last(qts), ==, 0);
    stw_le_p(id, 0);
    bmc_storage(qts, 0xc3, id, 2, 0xce, rsp);

    for (i = 1; i <= 3; i++) {
        stl_le_p(record + 4, i);
        bmc_storage(qts, 0xc4, record, 16, 0x00, rsp);
    }
    g_assert_cmpuint(bmc_fpl_last(qts), ==, 3);
    stw_le_p(id, 2);
    g_assert_cmpuint(bmc_storage(qts, 0xc3, id, 2, 0x00, rsp), ==, 20);
    g_assert_cmpuint(ldl_le_p(rsp + 3), ==, 3);
    g_assert_cmpuint(ldl_le_p(rsp + 7 + 4), ==, 2);
    stw_le_p(id, 3);
    g_assert_cmpuint(bmc_storage(qts, 0xc3, id, 2, 0x00, rsp), ==, 20);
    g_assert_cmpuint(ldl_le_p(rsp + 3), ==, 0xffff);
    stw_le_p(id, 4);
    bmc_storage(qts, 0xc3, id, 2, 0xce, rsp);
    stw_le_p(id, 0xffff);
    bmc_storage(qts, 0xc3, id, 2, 0xce, rsp);
    bmc_storage(qts, 0xc4, record, 15, 0xc7, rsp);

    /* An event log record goes into both, with its time. */
    bmc_storage(qts, 0x49, set_time, sizeof(set_time), 0x00, rsp);
    bmc_storage(qts, 0x44, event, 16, 0x00, rsp);
    g_assert_cmpuint(bmc_fpl_last(qts), ==, 4);
    stw_le_p(id, 4);
    g_assert_cmpuint(bmc_storage(qts, 0xc3, id, 2, 0x00, rsp), ==, 20);
    g_assert_cmphex(rsp[7 + 2], ==, 0x02);
    g_assert_cmphex(ldl_le_p(rsp + 7 + 3), ==, 0x1000);

    /* Record 405 is the 401st from record 5, so record 5 is gone. */
    for (i = 5; i <= 405; i++) {
        stl_le_p(record + 4, i);
        bmc_storage(qts, 0xc4, record, 16, 0x00, rsp);
    }
    g_assert_cmpuint(bmc_fpl_last(qts), ==, 405);
    stw_le_p(id, 5);
    bmc_storage(qts, 0xc3, id, 2, 0xce, rsp);
    stw_le_p(id, 6);
    bmc_storage(qts, 0xc3, id, 2, 0x00, rsp);
    g_assert_cmpuint(ldl_le_p(rsp + 7 + 4), ==, 6);
    stw_le_p(id, 405);
    bmc_storage(qts, 0xc3, id, 2, 0x00, rsp);
    g_assert_cmpuint(ldl_le_p(rsp + 7 + 4), ==, 405);

    bmc_storage(qts, 0xc7, (const uint8_t *)"CLX", 3, 0xcc, rsp);
    bmc_storage(qts, 0xc7, (const uint8_t *)"CLR", 3, 0x00, rsp);
    g_assert_cmpuint(bmc_fpl_last(qts), ==, 0);
    bmc_storage(qts, 0xc0, NULL, 0, 0x00, rsp);
    g_assert_cmphex(ldl_le_p(rsp + 12), ==, 0x1000);
    qtest_quit(qts);
}

/*
 * What HP's POST and EFI ask besides the tokens: the system ID check (the
 * rx2600 answers 42h and D3h 01h with 0; capture 2026-10-10, W55) and a
 * session with a blank password, which has the administrator's level 30h;
 * 24h reads that level back.
 */
static void test_pdh_bmc_system(void)
{
    static const struct {
        uint8_t cmd;
        uint8_t len;
        uint8_t data[17];
        uint8_t cc;
        int answer;             /* one byte, or -1 for none */
    } ask[] = {
        { 0x42, 0, { 0 }, 0x00, 0x00 },
        { 0xd1, 0, { 0 }, 0x00, 0x00 },
        { 0xd3, 1, { 1 }, 0x00, 0x00 },
        { 0xd3, 1, { 2 }, 0x00, 0x00 },
        { 0xd3, 1, { 3 }, 0xc1, -1 },
        { 0x22, 17, { 0 }, 0x00, 0x30 },
        { 0x22, 17, { 'x' }, 0x00, 0x00 },
        { 0x24, 0, { 0 }, 0x00, 0x00 },
        { 0x21, 0, { 0 }, 0x00, -1 },
        { 0x20, 17, { 0 }, 0x00, 0x30 },
        { 0x24, 0, { 0 }, 0x00, 0x30 },
        { 0x21, 0, { 0 }, 0x00, -1 },
        { 0x24, 0, { 0 }, 0x00, 0x00 },
        { 0x23, 17, { 0 }, 0xc1, -1 },
    };
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    unsigned int i;

    for (i = 0; i < G_N_ELEMENTS(ask); i++) {
        uint8_t req[2 + 17] = { 0x32 << 2, ask[i].cmd };
        uint8_t rsp[16];

        memcpy(req + 2, ask[i].data, ask[i].len);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, req, 2 + ask[i].len,
                                         rsp, sizeof(rsp)),
                         ==, ask[i].answer < 0 ? 3 : 4);
        g_assert_cmphex(rsp[2], ==, ask[i].cc);
        if (ask[i].answer >= 0) {
            g_assert_cmphex(rsp[3], ==, ask[i].answer);
        }
    }
    qtest_quit(qts);
}

#define IPMI_HP_TOKEN_INFO       0x01U
#define IPMI_HP_TOKEN_READ       0x02U
#define IPMI_HP_TOKEN_WRITE      0x03U
#define IPMI_HP_TOKEN_READ_PART  0x08U
#define IPMI_HP_TOKEN_WRITE_PART 0x09U
#define IPMI_HP_TOKEN_VERIFY     0x0aU
#define IPMI_HP_TOKEN_UPDATE     0x0bU
#define IPMI_HP_TOKEN_PLAIN      0x27U
#define IPMI_HP_TOKEN_SUMMED     0x67U

/*
 * HP's token commands: the BMC keeps what the firmware writes through either
 * interface, and moves a value too long for one BT message in parts.
 */
/*
 * The check value of an HP system UUID, bytes 2 and 3: a CRC-16 (CCITT) of
 * the UUID with these two bytes zero.  @token has the EFI GUID byte order.
 */
static bool system_uuid_valid(const uint8_t *token)
{
    static const uint8_t order[16] = {
        3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15,
    };
    uint16_t crc = 0xffff;
    unsigned int i, bit;

    for (i = 0; i < 16; i++) {
        crc ^= (i == 2 || i == 3 ? 0 : token[order[i]]) << 8;
        for (bit = 0; bit < 8; bit++) {
            crc = crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1;
        }
    }
    return crc == (token[1] << 8 | token[0]);
}

/*
 * The system UUID is the BMC's token 0xD02, in EFI GUID byte order: the
 * model's own UUID unless -uuid gives one, and kept in the nvram file.  An
 * older file's UUID of the model, without the check value, gives way.
 */
static void test_pdh_system_uuid(void)
{
    static const uint8_t old[16] = {
        0x67, 0x6e, 0x6f, 0x4c, 0x50, 0x73, 0x61, 0x45,
        0x8b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    };
    static const uint8_t given[16] = {
        0x74, 0x2c, 0xf5, 0x67, 0xe5, 0xe8, 0xd7, 0x11,
        0xa9, 0x27, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55,
    };
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint8_t read[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                             0x02, 0x0d };
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-uuid-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    g_autofree uint8_t *file = g_malloc0(IA64_PDH_STORE_SIZE);
    uint8_t *store = file + IA64_PDH_BBSRAM_SIZE;
    QTestState *qts;
    uint8_t rsp[32];
    uint8_t own[16];

    g_assert_no_error(error);
    g_assert_false(system_uuid_valid(old));

    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 3 + 16);
    memcpy(own, rsp + 3, 16);
    g_assert_true(system_uuid_valid(own));
    qtest_quit(qts);

    path = g_build_filename(tmpdir, "zx1.nvram", NULL);
    quoted = g_shell_quote(path);
    memcpy(store, "BMCTOKEN", 8);
    stw_le_p(store + 8, 0x0d02);
    store[10] = 16;
    memcpy(store + 11, old, 16);
    g_assert_true(g_file_set_contents(path, (const char *)file,
                                      IA64_PDH_STORE_SIZE, &error));
    qts = qtest_initf("-machine zx1,nvram=%s -m 256M -S", quoted);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 3 + 16);
    g_assert_cmpmem(rsp + 3, 16, own, 16);
    qtest_quit(qts);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);

    qts = qtest_init("-machine zx1 -m 256M -S "
                     "-uuid 67f52c74-e8e5-11d7-a927-001122334455");
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 3 + 16);
    g_assert_cmpmem(rsp + 3, 16, given, 16);
    qtest_quit(qts);
}

static void test_pdh_bmc_tokens(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint64_t bt = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_BT;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[128];
    unsigned i, part;

    /* The first-boot token: one byte, zero on a new BMC, 18 once loaded. */
    {
        const uint8_t info[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_INFO,
                                 0x00, 0x05 };
        const uint8_t read[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                                 0x00, 0x05 };
        const uint8_t loaded[] = { 0x00, 0x05, 18 };
        const uint8_t longer[] = { 0x00, 0x05, 18, 0 };

        g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, G_N_ELEMENTS(info),
                                         rsp, sizeof(rsp)), ==, 5);
        g_assert_cmphex(rsp[0], ==, IPMI_NETFN_HP_TOKEN_LUN0 | 0x04);
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmphex(rsp[3], ==, IPMI_HP_TOKEN_PLAIN);
        g_assert_cmpuint(rsp[4], ==, 1);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                         rsp, sizeof(rsp)), ==, 4);
        g_assert_cmphex(rsp[3], ==, 0);

        g_assert_cmpuint(bmc_bt_command(qts, bt, IPMI_NETFN_HP_TOKEN_LUN0,
                                        IPMI_HP_TOKEN_WRITE, 0x11, loaded,
                                        G_N_ELEMENTS(loaded), rsp,
                                        sizeof(rsp)), ==, 4);
        g_assert_cmphex(rsp[3], ==, 0x00);
        g_assert_cmpuint(bmc_bt_command(qts, bt, IPMI_NETFN_HP_TOKEN_LUN0,
                                        IPMI_HP_TOKEN_WRITE, 0x12, longer,
                                        G_N_ELEMENTS(longer), rsp,
                                        sizeof(rsp)), ==, 4);
        g_assert_cmphex(rsp[3], ==, 0xc7);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                         rsp, sizeof(rsp)), ==, 4);
        g_assert_cmpuint(rsp[3], ==, 18);
    }

    /* FW_REV_S, 64 bytes: written and read in parts, then read whole. */
    {
        const uint8_t info[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_INFO,
                                 0x20, 0x0a };
        const uint8_t read[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                                 0x20, 0x0a };
        const uint8_t read_part[] = { IPMI_NETFN_HP_TOKEN_LUN0,
                                      IPMI_HP_TOKEN_READ_PART,
                                      0x20, 0x0a, 40, 0, 24 };
        const uint8_t beyond[] = { IPMI_NETFN_HP_TOKEN_LUN0,
                                   IPMI_HP_TOKEN_READ_PART,
                                   0x20, 0x0a, 60, 0, 8 };
        uint8_t write_part[5 + 32] = { 0x20, 0x0a, 0, 0, 32 };

        g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, G_N_ELEMENTS(info),
                                         rsp, sizeof(rsp)), ==, 5);
        g_assert_cmpuint(rsp[4], ==, 64);

        for (part = 0; part < 2; part++) {
            write_part[2] = part * 32;
            for (i = 0; i < 32; i++) {
                write_part[5 + i] = (part * 32 + i) ^ 0x5a;
            }
            g_assert_cmpuint(bmc_bt_command(qts, bt, IPMI_NETFN_HP_TOKEN_LUN0,
                                            IPMI_HP_TOKEN_WRITE_PART, part,
                                            write_part,
                                            G_N_ELEMENTS(write_part), rsp,
                                            sizeof(rsp)), ==, 4);
            g_assert_cmphex(rsp[3], ==, 0x00);
        }

        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read_part,
                                         G_N_ELEMENTS(read_part),
                                         rsp, sizeof(rsp)), ==, 3 + 24);
        for (i = 0; i < 24; i++) {
            g_assert_cmphex(rsp[3 + i], ==, (40 + i) ^ 0x5a);
        }
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                         rsp, sizeof(rsp)), ==, 3 + 64);
        for (i = 0; i < 64; i++) {
            g_assert_cmphex(rsp[3 + i], ==, i ^ 0x5a);
        }
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, beyond,
                                         G_N_ELEMENTS(beyond),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xc9);
    }

    /* Token 0 has size 0; a token the BMC does not keep answers cc CBh. */
    {
        const uint8_t zero[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_INFO,
                                 0x00, 0x00 };
        const uint8_t info[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_INFO,
                                 0x07, 0x05 };
        const uint8_t write[] = { IPMI_NETFN_HP_TOKEN_LUN0,
                                  IPMI_HP_TOKEN_WRITE, 0x07, 0x05, 1 };
        const uint8_t unknown[] = { IPMI_NETFN_HP_TOKEN_LUN0, 0x41 };

        g_assert_cmpuint(bmc_kcs_command(qts, kcs, zero, G_N_ELEMENTS(zero),
                                         rsp, sizeof(rsp)), ==, 5);
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmpuint(rsp[4], ==, 0);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, G_N_ELEMENTS(info),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xcb);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, write, G_N_ELEMENTS(write),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xcb);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, unknown,
                                         G_N_ELEMENTS(unknown),
                                         rsp, sizeof(rsp)), ==, 3);
        g_assert_cmphex(rsp[2], ==, 0xc1);
    }

    qtest_quit(qts);
}

/*
 * A token with flag bit 6 starts with a checksum byte that makes the sum of
 * its value zero.  The BMC refuses a WRITE that breaks the sum and answers a
 * READ of a broken value with cc 70h, as the rx2600's BMC does for 0x929;
 * VERIFY (0Ah) checks the sum, UPDATE (0Bh) sets the byte.
 */
static void test_pdh_bmc_token_checksum(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint8_t info[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_INFO,
                             0x41, 0x09 };
    const uint8_t read[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                             0x41, 0x09 };
    const uint8_t bad[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_WRITE,
                            0x41, 0x09, 0x00, 0x12, 0x34 };
    const uint8_t good[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_WRITE,
                             0x41, 0x09, 0xba, 0x12, 0x34 };
    const uint8_t poke[] = { IPMI_NETFN_HP_TOKEN_LUN0,
                             IPMI_HP_TOKEN_WRITE_PART, 0x41, 0x09,
                             2, 0, 1, 0x35 };
    const uint8_t verify[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_VERIFY,
                               0x41, 0x09 };
    const uint8_t update[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_UPDATE,
                               0x41, 0x09 };
    const uint8_t plain[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_UPDATE,
                              0x00, 0x05 };
    const uint8_t unset[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                              0x29, 0x09 };
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t rsp[16];

    /* EFI_TIME: three bytes with the checksum, zero on a new BMC. */
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, info, G_N_ELEMENTS(info),
                                     rsp, sizeof(rsp)), ==, 5);
    g_assert_cmphex(rsp[3], ==, IPMI_HP_TOKEN_SUMMED);
    g_assert_cmpuint(rsp[4], ==, 3);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmphex(rsp[2], ==, 0x00);

    g_assert_cmpuint(bmc_kcs_command(qts, kcs, bad, G_N_ELEMENTS(bad),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0x70);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmphex(rsp[4], ==, 0x00);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, good, G_N_ELEMENTS(good),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, verify, G_N_ELEMENTS(verify),
                                     rsp, sizeof(rsp)), ==, 5);
    g_assert_cmphex(rsp[2], ==, 0x00);

    /* A write in parts carries no check until UPDATE sets the byte. */
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, poke, G_N_ELEMENTS(poke),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmphex(rsp[2], ==, 0x70);
    g_assert_cmphex(rsp[5], ==, 0x35);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, verify, G_N_ELEMENTS(verify),
                                     rsp, sizeof(rsp)), ==, 5);
    g_assert_cmphex(rsp[2], ==, 0x70);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, update, G_N_ELEMENTS(update),
                                     rsp, sizeof(rsp)), ==, 4);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmphex(rsp[3], ==, 0xb9);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 6);
    g_assert_cmphex(rsp[2], ==, 0x00);
    g_assert_cmphex(rsp[3], ==, 0xb9);

    g_assert_cmpuint(bmc_kcs_command(qts, kcs, plain, G_N_ELEMENTS(plain),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0xcc);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, unset, G_N_ELEMENTS(unset),
                                     rsp, sizeof(rsp)), ==, 5);
    g_assert_cmphex(rsp[2], ==, 0x70);
    g_assert_cmphex(rsp[3], ==, 0xff);
    g_assert_cmphex(rsp[4], ==, 0xff);
    qtest_quit(qts);
}

/*
 * The tokens are the BMC's own memory, which outlives the machine: in the
 * `nvram=` file, a token the firmware wrote reads back at the next start.
 */
static void test_pdh_bmc_tokens_persist(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint8_t write[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_WRITE,
                              0x00, 0x05, 18 };
    const uint8_t read[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                             0x00, 0x05 };
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-bmc-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    QTestState *qts;
    uint8_t rsp[16];

    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "zx1.nvram", NULL);
    quoted = g_shell_quote(path);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 4);
    g_assert_cmpuint(rsp[3], ==, 0);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, write, G_N_ELEMENTS(write),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0x00);
    qtest_quit(qts);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 4);
    g_assert_cmpuint(rsp[3], ==, 18);
    qtest_quit(qts);

    /* A file from before the checksum bytes keeps EFI_TIME's value. */
    {
        g_autofree uint8_t *file = g_malloc0(IA64_PDH_STORE_SIZE);
        uint8_t *record = file + IA64_PDH_BBSRAM_SIZE;
        const uint8_t time[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                                 0x41, 0x09 };

        memcpy(record, "BMCTOKEN", 8);
        stw_le_p(record + 8, 0x0941);
        record[10] = 2;
        record[11] = 0x12;
        record[12] = 0x34;
        g_assert_true(g_file_set_contents(path, (const char *)file,
                                          IA64_PDH_STORE_SIZE, &error));
        qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
        g_assert_cmpuint(bmc_kcs_command(qts, kcs, time, G_N_ELEMENTS(time),
                                         rsp, sizeof(rsp)), ==, 6);
        g_assert_cmphex(rsp[2], ==, 0x00);
        g_assert_cmphex(rsp[3], ==, 0xba);
        g_assert_cmphex(rsp[4], ==, 0x12);
        g_assert_cmphex(rsp[5], ==, 0x34);
        qtest_quit(qts);
    }

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/* So do its two logs; a file from before them gains a new BMC's. */
static void test_pdh_bmc_logs_persist(void)
{
    const uint8_t set_time[] = { 0x00, 0x10, 0x00, 0x00 };
    const uint8_t get[] = { 0x00, 0x00, 0x20, 0x00, 0x00, 0xff };
    const uint8_t progress_id[] = { 0x03, 0x00 };
    uint8_t event[16] = { 0x00, 0x00, 0x02 };
    uint8_t progress[16] = { 0x00, 0x00, 0xe0 };
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-bmc-XXXXXX", &error);
    g_autofree char *path = NULL;
    g_autofree char *quoted = NULL;
    g_autofree char *contents = NULL;
    gsize length = 0;
    QTestState *qts;
    uint8_t rsp[64];

    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "zx1.nvram", NULL);
    quoted = g_shell_quote(path);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    bmc_storage(qts, 0x49, set_time, sizeof(set_time), 0x00, rsp);
    event[15] = 0x11;
    bmc_storage(qts, 0x44, event, 16, 0x00, rsp);
    event[15] = 0x22;
    bmc_storage(qts, 0x44, event, 16, 0x00, rsp);
    progress[15] = 0x33;
    bmc_storage(qts, 0xc4, progress, 16, 0x00, rsp);
    qtest_quit(qts);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    bmc_storage(qts, 0x40, NULL, 0, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 4), ==, 2);
    g_assert_cmphex(ldl_le_p(rsp + 8), ==, 0x1000);
    g_assert_cmpuint(bmc_storage(qts, 0x43, get, sizeof(get), 0x00, rsp),
                     ==, 18);
    g_assert_cmphex(rsp[5 + 15], ==, 0x22);
    g_assert_cmpuint(bmc_fpl_last(qts), ==, 3);
    g_assert_cmpuint(bmc_storage(qts, 0xc3, progress_id, 2, 0x00, rsp),
                     ==, 20);
    g_assert_cmphex(rsp[7 + 15], ==, 0x33);
    qtest_quit(qts);

    g_assert_true(g_file_get_contents(path, &contents, &length, &error));
    g_assert_true(g_file_set_contents(path, contents, IA64_PDH_STORE_SIZE -
                                      IA64_PDH_STORE_LOGS, &error));
    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted);
    bmc_storage(qts, 0x40, NULL, 0, 0x00, rsp);
    g_assert_cmpuint(lduw_le_p(rsp + 4), ==, 0);
    g_assert_cmpuint(bmc_fpl_last(qts), ==, 0);
    qtest_quit(qts);
    g_free(contents);
    g_assert_true(g_file_get_contents(path, &contents, &length, &error));
    g_assert_cmpuint(length, ==, IA64_PDH_STORE_SIZE);

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/* Wait for the outgoing or incoming migration of @qts to complete. */
static void ia64_wait_migration(QTestState *qts)
{
    const gint64 deadline = g_get_monotonic_time() + 60 * G_USEC_PER_SEC;

    for (;;) {
        QDict *rsp = qtest_qmp(qts, "{ 'execute': 'query-migrate' }");
        QDict *ret = qdict_get_qdict(rsp, "return");
        g_autofree char *status = g_strdup(qdict_haskey(ret, "status") ?
                                           qdict_get_str(ret, "status") :
                                           "none");
        g_autofree char *reason = g_strdup(qdict_haskey(ret, "error-desc") ?
                                           qdict_get_str(ret, "error-desc") :
                                           "");

        qobject_unref(rsp);
        if (strcmp(status, "failed") == 0) {
            g_error("migration failed: %s", reason);
        }
        if (strcmp(status, "completed") == 0) {
            return;
        }
        g_assert_cmpint(g_get_monotonic_time(), <, deadline);
        g_usleep(1000);
    }
}

static void ia64_migrate_to_file(QTestState *src, const char *file)
{
    g_autofree char *uri = g_strdup_printf("file:%s", file);

    qtest_qmp_assert_success(src, "{ 'execute': 'migrate',"
                             " 'arguments': { 'uri': %s } }", uri);
    ia64_wait_migration(src);
}

/*
 * A zx1 machine with `nvram=` migrates.  The part and the BMC's tokens
 * travel in the machine's state, not in the file: the destination starts on
 * a new file, has them, and leaves them in that file when it stops.
 */
static void test_pdh_store_migrates(void)
{
    const uint64_t kcs = IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS;
    const uint8_t write[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_WRITE,
                              0x00, 0x05, 18 };
    const uint8_t read[] = { IPMI_NETFN_HP_TOKEN_LUN0, IPMI_HP_TOKEN_READ,
                             0x00, 0x05 };
    const uint64_t last = IA64_PDH_BBSRAM_SIZE - 8;
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-store-mig-XXXXXX",
                                             &error);
    g_autofree char *src_path = NULL;
    g_autofree char *dst_path = NULL;
    g_autofree char *state = NULL;
    g_autofree char *incoming = NULL;
    g_autofree char *quoted_src = NULL;
    g_autofree char *quoted_dst = NULL;
    g_autofree char *contents = NULL;
    gsize length = 0;
    QTestState *qts;
    uint8_t rsp[16];

    g_assert_no_error(error);
    src_path = g_build_filename(tmpdir, "src.nvram", NULL);
    dst_path = g_build_filename(tmpdir, "dst.nvram", NULL);
    state = g_build_filename(tmpdir, "state", NULL);
    quoted_src = g_shell_quote(src_path);
    quoted_dst = g_shell_quote(dst_path);
    incoming = g_strdup_printf("file:%s", state);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M", quoted_src);
    qtest_writeq(qts, IA64_PDH_BBSRAM_BASE, 0x4e564d2054494e49ULL);
    qtest_writeq(qts, IA64_PDH_BBSRAM_BASE + last, 0x1122334455667788ULL);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, write, G_N_ELEMENTS(write),
                                     rsp, sizeof(rsp)), ==, 3);
    g_assert_cmphex(rsp[2], ==, 0x00);
    ia64_migrate_to_file(qts, state);
    qtest_quit(qts);

    qts = qtest_initf("-machine zx1,nvram=%s -m 256M -incoming %s",
                      quoted_dst, incoming);
    ia64_wait_migration(qts);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_BBSRAM_BASE), ==,
                    0x4e564d2054494e49ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_PDH_BBSRAM_BASE + last), ==,
                    0x1122334455667788ULL);
    g_assert_cmpuint(bmc_kcs_command(qts, kcs, read, G_N_ELEMENTS(read),
                                     rsp, sizeof(rsp)), ==, 4);
    g_assert_cmpuint(rsp[3], ==, 18);
    qtest_quit(qts);

    g_assert_true(g_file_get_contents(dst_path, &contents, &length, &error));
    g_assert_cmpuint(length, ==, IA64_PDH_STORE_SIZE);
    g_assert_cmphex(ldq_le_p(contents), ==, 0x4e564d2054494e49ULL);
    g_assert_cmphex(ldq_le_p(contents + last), ==, 0x1122334455667788ULL);

    g_assert_cmpint(g_unlink(state), ==, 0);
    g_assert_cmpint(g_unlink(dst_path), ==, 0);
    g_assert_cmpint(g_unlink(src_path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

#define IA64_ISP_REG_ISTATUS    0x0aU
#define IA64_ISP_REG_SEMAPHORE  0x0cU
#define IA64_ISP_REG_MAILBOX0   0x70U
#define IA64_ISP_REG_HOST_CMD   0xc0U
#define IA64_ISP_HC_SET_HOST_INT   0x5000U
#define IA64_ISP_HC_CLEAR_RISC_INT 0x7000U
#define IA64_ISP_ISTATUS_RISC_INT  0x0004U
#define IA64_ISP_SEMAPHORE_LOCK    0x0001U
#define IA64_ISP_MBC_NO_OP         0x0000U
#define IA64_ISP_MBS_COMMAND_COMPLETE 0x4000U

static void test_isp12160_mailbox(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    unsigned int i;

    g_assert_cmphex(ia64_cfg_readl(qts, IA64_ISP_BUS, IA64_ISP_SLOT, 0, 0),
                    ==, 0x12161077);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_ISP_BUS, IA64_ISP_SLOT, 0,
                                   PCI_SUBSYSTEM_VENDOR_ID), ==, 0x00071077);

    /* A NOP through the mailbox completes and raises the RISC interrupt. */
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0,
                 IA64_ISP_MBC_NO_OP);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_SET_HOST_INT);
    for (i = 0; i < 1000; i++) {
        if (qtest_readw(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE) &
            IA64_ISP_SEMAPHORE_LOCK) {
            break;
        }
    }
    g_assert_cmphex(qtest_readw(qts, IA64_ISP_MMIO_BASE +
                                IA64_ISP_REG_SEMAPHORE) &
                    IA64_ISP_SEMAPHORE_LOCK, ==, IA64_ISP_SEMAPHORE_LOCK);
    g_assert_cmphex(qtest_readw(qts, IA64_ISP_MMIO_BASE +
                                IA64_ISP_REG_MAILBOX0), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmphex(qtest_readw(qts, IA64_ISP_MMIO_BASE +
                                IA64_ISP_REG_ISTATUS) &
                    IA64_ISP_ISTATUS_RISC_INT, ==,
                    IA64_ISP_ISTATUS_RISC_INT);

    /* Releasing the semaphore and acknowledging clears the interrupt. */
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE, 0);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_CLEAR_RISC_INT);
    g_assert_cmphex(qtest_readw(qts, IA64_ISP_MMIO_BASE +
                                IA64_ISP_REG_ISTATUS) &
                    IA64_ISP_ISTATUS_RISC_INT, ==, 0);
    qtest_quit(qts);
}

/*
 * A QLogic RISC image records its own length, in words, at image word 3, and
 * the words up to that length sum to zero.  ql12160.sys rounds its download
 * up to whole transfer chunks, so the adapter also receives whatever the
 * driver's bounce buffer held past the image end; MBC_VERIFY_CHECKSUM must
 * ignore that tail.  Summing it instead made the checksum fail, and the
 * driver's failure path then bugchecked Server 2003 with a STOP 0xD1.
 */
#define IA64_ISP_FW_DMA_ADDR    0x00130000U
#define IA64_ISP_FW_RISC_ADDR   0x1000U
#define IA64_ISP_FW_WORDS       12U     /* declared image length */
#define IA64_ISP_FW_CHUNK       8U      /* words per LOAD RAM, as a driver */
#define IA64_ISP_FW_SENT        (2U * IA64_ISP_FW_CHUNK)
#define IA64_ISP_MBC_VERIFY_CHECKSUM  0x0007U
#define IA64_ISP_MBC_LOAD_RAM_A64     0x0009U

static uint16_t isp_mailbox(QTestState *qts, const uint16_t *in,
                            unsigned int count)
{
    uint16_t status = 0;
    unsigned int i;

    /*
     * Mailbox 0 goes first: until the command word is staged, writes to
     * mailboxes 4 and 5 are queue doorbells rather than command words.
     */
    for (i = 0; i < count; i++) {
        qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + i * 2,
                     in[i]);
    }
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_SET_HOST_INT);
    for (i = 0; i < 1000; i++) {
        if (qtest_readw(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE) &
            IA64_ISP_SEMAPHORE_LOCK) {
            break;
        }
    }
    status = qtest_readw(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE, 0);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_CLEAR_RISC_INT);
    return status;
}

/* Download the image in chunks, exactly as a driver does, and verify it. */
static uint16_t isp_load_and_verify(QTestState *qts, const uint16_t *image)
{
    uint16_t mb[8];
    unsigned int chunk;

    for (chunk = 0; chunk * IA64_ISP_FW_CHUNK < IA64_ISP_FW_SENT; chunk++) {
        uint32_t offset = chunk * IA64_ISP_FW_CHUNK;
        uint32_t dma = IA64_ISP_FW_DMA_ADDR + offset * 2;

        qtest_memwrite(qts, dma, image + offset, IA64_ISP_FW_CHUNK * 2);
        memset(mb, 0, sizeof(mb));
        mb[0] = IA64_ISP_MBC_LOAD_RAM_A64;
        mb[1] = IA64_ISP_FW_RISC_ADDR + offset;
        mb[2] = dma >> 16;
        mb[3] = dma & 0xffffu;
        mb[4] = IA64_ISP_FW_CHUNK;
        g_assert_cmphex(isp_mailbox(qts, mb, 8), ==,
                        IA64_ISP_MBS_COMMAND_COMPLETE);
    }

    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_VERIFY_CHECKSUM;
    mb[1] = IA64_ISP_FW_RISC_ADDR;
    return isp_mailbox(qts, mb, 2);
}

static void isp_build_firmware(uint16_t *image)
{
    uint16_t sum = 0;
    unsigned int i;

    memset(image, 0, IA64_ISP_FW_SENT * sizeof(*image));
    image[0] = 0x0804;                      /* entry branch, as a real image */
    image[3] = IA64_ISP_FW_WORDS;           /* the declared length */
    for (i = 4; i < IA64_ISP_FW_WORDS - 1; i++) {
        image[i] = 0x1000 + i;
    }
    for (i = 0; i < IA64_ISP_FW_WORDS - 1; i++) {
        sum += image[i];
    }
    image[IA64_ISP_FW_WORDS - 1] = -sum;    /* image words sum to zero */
    /* The tail past the declared length is bounce-buffer residue. */
    for (i = IA64_ISP_FW_WORDS; i < IA64_ISP_FW_SENT; i++) {
        image[i] = 0xdead;
    }
}

static void test_isp12160_firmware_checksum(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    uint16_t image[IA64_ISP_FW_SENT];

    ia64_cfg_writew(qts, IA64_ISP_BUS, IA64_ISP_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);

    isp_build_firmware(image);
    g_assert_cmphex(isp_load_and_verify(qts, image), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    qtest_quit(qts);

    /* Corrupting a word inside the declared image must still be caught. */
    qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    ia64_cfg_writew(qts, IA64_ISP_BUS, IA64_ISP_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    isp_build_firmware(image);
    image[5] ^= 0x0001;
    g_assert_cmphex(isp_load_and_verify(qts, image), !=,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    qtest_quit(qts);
}

/*
 * What AIX 5L's ql1xxxdd needs: START QUEUE before every INQUIRY, the queue
 * pointers in mailboxes 4 and 5 while a mailbox completion is latched (its
 * interrupt handler reads the response in-pointer first and resets the
 * adapter when it goes back), and continuation entries whose count is the
 * number of entries left in the chain.
 */
#define IA64_ISP_MBC_EXECUTE_FIRMWARE  0x0002U
#define IA64_ISP_MBC_START_QUEUE       0x001aU
#define IA64_ISP_MBC_INIT_REQ_A64      0x0052U
#define IA64_ISP_MBC_INIT_RSP_A64      0x0053U
#define IA64_ISP_REQ_QUEUE_ADDR        0x00140000U
#define IA64_ISP_RSP_QUEUE_ADDR        0x00150000U
#define IA64_ISP_DATA_ADDR             0x00160000U
#define IA64_ISP_QUEUE_ENTRIES         16U
#define IA64_ISP_ENTRY_BYTES           64U
#define IA64_ISP_CS_INCOMPLETE         0x0001U
#define IA64_ISP_CS_DATA_OVERRUN       0x0007U
#define IA64_ISP_CS_DATA_UNDERRUN      0x0015U
#define IA64_ISP_CS_INVALID_ENTRY      0x001bU

static QTestState *isp_bring_up_args(const char *args)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M %s",
                                     args);
    uint16_t image[IA64_ISP_FW_SENT];
    uint16_t mb[8];

    ia64_cfg_writew(qts, IA64_ISP_BUS, IA64_ISP_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    isp_build_firmware(image);
    g_assert_cmphex(isp_load_and_verify(qts, image), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);

    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_EXECUTE_FIRMWARE;
    mb[1] = IA64_ISP_FW_RISC_ADDR;
    g_assert_cmphex(isp_mailbox(qts, mb, 2), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);

    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_INIT_REQ_A64;
    mb[1] = IA64_ISP_QUEUE_ENTRIES;
    mb[2] = IA64_ISP_REQ_QUEUE_ADDR >> 16;
    mb[3] = IA64_ISP_REQ_QUEUE_ADDR & 0xffffu;
    g_assert_cmphex(isp_mailbox(qts, mb, 8), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    mb[0] = IA64_ISP_MBC_INIT_RSP_A64;
    mb[2] = IA64_ISP_RSP_QUEUE_ADDR >> 16;
    mb[3] = IA64_ISP_RSP_QUEUE_ADDR & 0xffffu;
    g_assert_cmphex(isp_mailbox(qts, mb, 8), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    return qts;
}

static QTestState *isp_bring_up(void)
{
    return isp_bring_up_args("");
}

/*
 * Post one A64 command chain at request slot *slot to the empty target 3
 * and return the completion status of its entry at response slot *rsp.
 */
static uint16_t isp_post_chain(QTestState *qts, unsigned int *slot,
                               unsigned int *rsp,
                               const uint8_t *continuation_counts)
{
    static const unsigned int chain_entries = 3;
    static const unsigned int segments = 8;
    uint8_t entry[IA64_ISP_ENTRY_BYTES];
    unsigned int e, seg = 0, i;
    uint16_t producer = *rsp, status;

    for (e = 0; e < chain_entries; e++) {
        unsigned int first = e ? 4 : 40, room = e ? 5 : 2;

        memset(entry, 0, sizeof(entry));
        if (!e) {
            entry[0] = 0x09;                    /* command A64 */
            entry[1] = chain_entries;
            stl_le_p(entry + 4, 0x11 + *slot);  /* handle */
            entry[9] = 3;                       /* target */
            stw_le_p(entry + 10, 10);           /* CDB length */
            stw_le_p(entry + 12, 0x0020);       /* data from device */
            stw_le_p(entry + 16, 10);           /* timeout */
            stw_le_p(entry + 18, segments);
            entry[20] = 0x28;                   /* READ(10) */
            entry[28] = segments;               /* transfer length */
        } else {
            entry[0] = 0x0a;                    /* continuation A64 */
            entry[1] = continuation_counts[e - 1];
            entry[3] = *slot;                   /* stale entry status */
        }
        for (i = 0; i < room && seg < segments; i++, seg++) {
            stq_le_p(entry + first + i * 12, IA64_ISP_DATA_ADDR + seg * 512);
            stl_le_p(entry + first + i * 12 + 8, 512);
        }
        qtest_memwrite(qts, IA64_ISP_REQ_QUEUE_ADDR +
                       ((*slot + e) % IA64_ISP_QUEUE_ENTRIES) *
                       IA64_ISP_ENTRY_BYTES, entry, sizeof(entry));
    }
    *slot = (*slot + chain_entries) % IA64_ISP_QUEUE_ENTRIES;
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 4 * 2,
                 *slot);

    for (i = 0; i < 1000; i++) {
        producer = qtest_readw(qts, IA64_ISP_MMIO_BASE +
                               IA64_ISP_REG_MAILBOX0 + 5 * 2);
        if (producer != *rsp) {
            break;
        }
    }
    g_assert_cmpuint(producer, ==, *rsp + 1);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 5 * 2,
                 producer);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_CLEAR_RISC_INT);
    status = qtest_readw(qts, IA64_ISP_RSP_QUEUE_ADDR +
                         *rsp * IA64_ISP_ENTRY_BYTES + 10);
    *rsp = producer;
    return status;
}

static void test_isp12160_aix_contract(void)
{
    static const uint8_t entries_left[2] = { 2, 1 };
    static const uint8_t ones[2] = { 1, 1 };
    static const uint8_t wrong[2] = { 3, 1 };
    QTestState *qts = isp_bring_up();
    uint64_t base = IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0;
    unsigned int slot = 0, rsp = 0, i;

    /* Both continuation counts parse; the empty target then times out. */
    g_assert_cmphex(isp_post_chain(qts, &slot, &rsp, ones), ==,
                    IA64_ISP_CS_INCOMPLETE);
    g_assert_cmphex(isp_post_chain(qts, &slot, &rsp, entries_left), ==,
                    IA64_ISP_CS_INCOMPLETE);
    g_assert_cmphex(isp_post_chain(qts, &slot, &rsp, wrong), ==,
                    IA64_ISP_CS_INVALID_ENTRY);

    /* START QUEUE for channel 0, target 3, LUN 0, latched until released. */
    qtest_writew(qts, base, IA64_ISP_MBC_START_QUEUE);
    qtest_writew(qts, base + 2, 0x0300);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_SET_HOST_INT);
    for (i = 0; i < 1000; i++) {
        if (qtest_readw(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE) &
            IA64_ISP_SEMAPHORE_LOCK) {
            break;
        }
    }
    g_assert_cmphex(qtest_readw(qts, base), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmpuint(qtest_readw(qts, base + 4 * 2), ==, slot);
    g_assert_cmpuint(qtest_readw(qts, base + 5 * 2), ==, rsp);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE, 0);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_CLEAR_RISC_INT);
    qtest_quit(qts);
}

/*
 * What HP-UX 11i v1.5's qlisp needs: HCCR bits 15:12 clear once reset and
 * release RISC have run, GET TARGET PARAMETERS answering with what SET TARGET
 * PARAMETERS stored, and 32-bit command entries whose flags ask for sync and
 * wide renegotiation with an unknown data direction (0C60h, its INQUIRY).
 */
#define IA64_ISP_HC_RESET_RISC         0x1000U
#define IA64_ISP_HC_RELEASE_RISC       0x3000U
#define IA64_ISP_MBC_GET_TARGET_PARAMS 0x0028U
#define IA64_ISP_MBC_SET_TARGET_PARAMS 0x0038U

static uint16_t isp_target_params(QTestState *qts, uint16_t mb1,
                                  uint16_t *flags, uint16_t *sync,
                                  uint16_t *ppr)
{
    uint64_t base = IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0;
    uint16_t status;
    unsigned int i;

    qtest_writew(qts, base, IA64_ISP_MBC_GET_TARGET_PARAMS);
    qtest_writew(qts, base + 2, mb1);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_SET_HOST_INT);
    for (i = 0; i < 1000; i++) {
        if (qtest_readw(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE) &
            IA64_ISP_SEMAPHORE_LOCK) {
            break;
        }
    }
    status = qtest_readw(qts, base);
    *flags = qtest_readw(qts, base + 2 * 2);
    *sync = qtest_readw(qts, base + 3 * 2);
    *ppr = qtest_readw(qts, base + 6 * 2);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE, 0);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_CLEAR_RISC_INT);
    return status;
}

static void test_isp12160_hpux_contract(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    uint64_t hccr = IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD;
    uint8_t entry[IA64_ISP_ENTRY_BYTES];
    uint16_t mb[8], flags, sync, ppr, producer = 0;
    unsigned int i;

    qtest_writew(qts, hccr, IA64_ISP_HC_RESET_RISC);
    g_assert_cmphex(qtest_readw(qts, hccr) & 0xf000, ==, 0);
    qtest_writew(qts, hccr, IA64_ISP_HC_RELEASE_RISC);
    g_assert_cmphex(qtest_readw(qts, hccr) & 0xf000, ==, 0);
    qtest_quit(qts);

    qts = isp_bring_up();
    g_assert_cmphex(isp_target_params(qts, 0x0000, &flags, &sync, &ppr), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_SET_TARGET_PARAMS;
    mb[1] = 0x8500;                         /* channel B, target 5 */
    mb[2] = 0xdc20;
    mb[3] = 0x0c0a;
    mb[6] = 0x1f10;
    g_assert_cmphex(isp_mailbox(qts, mb, 8), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmphex(isp_target_params(qts, 0x8500, &flags, &sync, &ppr), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmphex(flags, ==, 0xdc20);
    g_assert_cmphex(sync, ==, 0x0c0a);
    g_assert_cmphex(ppr, ==, 0x1f10);
    /* Channel A's target 5 is a different target. */
    g_assert_cmphex(isp_target_params(qts, 0x0500, &flags, &sync, &ppr), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmphex(flags, ==, 0);

    /* INQUIRY to the empty target 3 as HP-UX words it: selection timeout. */
    memset(entry, 0, sizeof(entry));
    entry[0] = 0x01;                        /* command, 32-bit segments */
    entry[1] = 1;
    stl_le_p(entry + 4, 0xfe000000);        /* handle */
    entry[9] = 3;                           /* target */
    stw_le_p(entry + 10, 6);                /* CDB length */
    stw_le_p(entry + 12, 0x0c60);           /* sync, wide, direction ? */
    stw_le_p(entry + 16, 30);               /* timeout */
    stw_le_p(entry + 18, 1);                /* segments */
    entry[20] = 0x12;                       /* INQUIRY */
    entry[24] = 0x80;
    stl_le_p(entry + 32, IA64_ISP_DATA_ADDR);
    stl_le_p(entry + 36, 0x80);
    qtest_memwrite(qts, IA64_ISP_REQ_QUEUE_ADDR, entry, sizeof(entry));
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 4 * 2, 1);
    for (i = 0; i < 1000; i++) {
        producer = qtest_readw(qts, IA64_ISP_MMIO_BASE +
                               IA64_ISP_REG_MAILBOX0 + 5 * 2);
        if (producer) {
            break;
        }
    }
    g_assert_cmpuint(producer, ==, 1);
    g_assert_cmphex(qtest_readw(qts, IA64_ISP_RSP_QUEUE_ADDR + 10), ==,
                    IA64_ISP_CS_INCOMPLETE);
    qtest_quit(qts);
}

/*
 * The target decides how much data it moves.  A disk has 96 bytes of INQUIRY
 * data, whatever the CDB and the segment allow, and a TEST UNIT READY none:
 * the status entry reports a data underrun with the residual, or an overrun.
 * A write of more data than the segment holds does not start.  A command's
 * own entry status byte has no meaning (Linux 2.4.9's qla1280 does not set
 * it, and gives an INQUIRY of 255 bytes a buffer of 256).
 */
static void test_isp12160_residual(void)
{
    QTestState *qts = isp_bring_up_args(
        "-drive if=none,id=d0,driver=null-co,read-zeroes=on,size=1M "
        "-device scsi-hd,drive=d0,bus=isp12160-scsi.0,scsi-id=2");
    static const struct {
        uint8_t cdb[10], cdb_length;
        uint16_t flags;
        uint32_t segment;
        uint16_t completion;
        uint32_t residual, moved;
        uint8_t status;
    } tests[] = {
        { { 0x12, 0, 0, 0, 96 }, 6, 0x0020, 96, 0, 0, 96 },
        { { 0x12, 0, 0, 0, 255 }, 6, 0x0020, 255,
          IA64_ISP_CS_DATA_UNDERRUN, 159, 96 },
        { { 0x12, 0, 0, 0, 255 }, 6, 0x0060, 256,
          IA64_ISP_CS_DATA_UNDERRUN, 160, 96 },
        { { 0x12, 0, 0, 0, 36 }, 6, 0x0060, 256,
          IA64_ISP_CS_DATA_UNDERRUN, 220, 36 },
        { { 0x12, 0, 0, 0, 96 }, 6, 0x0020, 64,
          IA64_ISP_CS_DATA_OVERRUN, 0, 64 },
        /* The unit attention of the power-on, then a good status. */
        { { 0x00 }, 6, 0x0060, 64, IA64_ISP_CS_DATA_UNDERRUN, 64, 0, 2 },
        { { 0x00 }, 6, 0x0060, 64, IA64_ISP_CS_DATA_UNDERRUN, 64, 0 },
        { { 0x2a, 0, 0, 0, 0, 0, 0, 0, 1 }, 10, 0x0040, 512, 0, 0, 0 },
        { { 0x2a, 0, 0, 0, 0, 0, 0, 0, 1 }, 10, 0x0040, 1024,
          IA64_ISP_CS_DATA_UNDERRUN, 512, 0 },
        { { 0x2a, 0, 0, 0, 0, 0, 0, 0, 2 }, 10, 0x0040, 512,
          IA64_ISP_CS_DATA_OVERRUN, 512, 0 },
    };
    uint8_t entry[IA64_ISP_ENTRY_BYTES], data[257];
    uint16_t producer;
    unsigned int n, i;

    for (n = 0; n < ARRAY_SIZE(tests); n++) {
        memset(entry, 0, sizeof(entry));
        entry[0] = 0x01;                        /* command, 32-bit segments */
        entry[1] = 1;
        entry[3] = 0xa5 * n;                    /* stale entry status */
        stl_le_p(entry + 4, 0x100 + n);         /* handle */
        entry[9] = 2;                           /* target */
        stw_le_p(entry + 10, tests[n].cdb_length);
        stw_le_p(entry + 12, tests[n].flags);
        stw_le_p(entry + 16, 30);               /* timeout */
        stw_le_p(entry + 18, 1);                /* segments */
        memcpy(entry + 20, tests[n].cdb, tests[n].cdb_length);
        stl_le_p(entry + 32, IA64_ISP_DATA_ADDR);
        stl_le_p(entry + 36, tests[n].segment);
        qtest_memset(qts, IA64_ISP_DATA_ADDR, 0xee, sizeof(data));
        qtest_memwrite(qts, IA64_ISP_REQ_QUEUE_ADDR +
                       n * IA64_ISP_ENTRY_BYTES, entry, sizeof(entry));
        qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 4 * 2,
                     n + 1);
        for (i = 0, producer = n; i < 1000 && producer == n; i++) {
            producer = qtest_readw(qts, IA64_ISP_MMIO_BASE +
                                   IA64_ISP_REG_MAILBOX0 + 5 * 2);
        }
        g_assert_cmpuint(producer, ==, n + 1);
        qtest_memread(qts, IA64_ISP_RSP_QUEUE_ADDR + n * IA64_ISP_ENTRY_BYTES,
                      entry, sizeof(entry));
        g_assert_cmphex(entry[0], ==, 0x03);                /* status entry */
        g_assert_cmphex(ldl_le_p(entry + 4), ==, 0x100 + n);
        g_assert_cmphex(lduw_le_p(entry + 8), ==, tests[n].status);
        g_assert_cmphex(lduw_le_p(entry + 10), ==, tests[n].completion);
        g_assert_cmpuint(ldl_le_p(entry + 20), ==, tests[n].residual);
        qtest_memread(qts, IA64_ISP_DATA_ADDR, data, sizeof(data));
        if (tests[n].moved) {
            g_assert_cmpuint(data[4], ==, 91);
            g_assert_cmphex(data[tests[n].moved - 1], !=, 0xee);
        }
        g_assert_cmphex(data[tests[n].moved], ==, 0xee);
        qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 5 * 2,
                     producer);
        qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                     IA64_ISP_HC_CLEAR_RISC_INT);
    }
    qtest_quit(qts);
}

/*
 * What the BSD drivers (NetBSD isp.c, OpenBSD qlw.c) need: the firmware goes
 * to the RISC RAM a word at a time, and GET FIRMWARE STATUS limits the open
 * commands.  HCCR shows a paused RISC, which leaves a mailbox command waiting
 * until its release, and is not at C0h while another register bank is.
 */
#define IA64_ISP_REG_CFG1              0x06U
#define IA64_ISP_HC_PAUSE_RISC         0x2000U
#define IA64_ISP_HC_STATUS_HOST_INT    0x0080U
#define IA64_ISP_HC_STATUS_PAUSED      0x0020U
#define IA64_ISP_MBC_DUMP_RAM          0x0003U
#define IA64_ISP_MBC_WRITE_RAM_WORD    0x0004U
#define IA64_ISP_MBC_READ_RAM_WORD     0x0005U
#define IA64_ISP_MBC_ABORT_COMMAND     0x0015U
#define IA64_ISP_MBC_ABORT_DEVICE      0x0016U
#define IA64_ISP_MBC_ABORT_TARGET      0x0017U
#define IA64_ISP_MBC_BUS_RESET         0x0018U
#define IA64_ISP_MBC_FIRMWARE_STATUS   0x001fU
#define IA64_ISP_CS_COMPLETE           0x0000U
#define IA64_ISP_CS_RESET              0x0004U
#define IA64_ISP_CS_ABORTED            0x0005U

/* Runs one mailbox command and returns its mailboxes in @mb. */
static uint16_t isp_mailbox_words(QTestState *qts, uint16_t *mb)
{
    uint64_t base = IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0;
    unsigned int i;

    for (i = 0; i < 8; i++) {
        qtest_writew(qts, base + i * 2, mb[i]);
    }
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_SET_HOST_INT);
    for (i = 0; i < 1000; i++) {
        if (qtest_readw(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE) &
            IA64_ISP_SEMAPHORE_LOCK) {
            break;
        }
    }
    for (i = 0; i < 8; i++) {
        mb[i] = qtest_readw(qts, base + i * 2);
    }
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE, 0);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_CLEAR_RISC_INT);
    return mb[0];
}

static uint16_t isp_ram_word(QTestState *qts, uint16_t command,
                             uint16_t address, uint16_t *word)
{
    uint16_t mb[8] = { command, address, *word };
    uint16_t status = isp_mailbox_words(qts, mb);

    *word = mb[2];
    return status;
}

static void test_isp12160_bsd_contract(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    uint64_t hccr = IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD;
    uint64_t cfg1 = IA64_ISP_MMIO_BASE + IA64_ISP_REG_CFG1;
    uint64_t semaphore = IA64_ISP_MMIO_BASE + IA64_ISP_REG_SEMAPHORE;
    uint16_t image[IA64_ISP_FW_SENT], dump[4], mb[8], word;
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-isp-mig-XXXXXX",
                                             &error);
    g_autofree char *state = NULL;
    unsigned int i;

    g_assert_no_error(error);
    state = g_build_filename(tmpdir, "state", NULL);
    ia64_cfg_writew(qts, IA64_ISP_BUS, IA64_ISP_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);

    /* Nothing is loaded, so there is nothing to start. */
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_EXECUTE_FIRMWARE;
    mb[1] = IA64_ISP_FW_RISC_ADDR;
    g_assert_cmphex(isp_mailbox_words(qts, mb), !=,
                    IA64_ISP_MBS_COMMAND_COMPLETE);

    isp_build_firmware(image);
    for (i = 0; i < IA64_ISP_FW_WORDS; i++) {
        word = image[i];
        g_assert_cmphex(isp_ram_word(qts, IA64_ISP_MBC_WRITE_RAM_WORD,
                                     IA64_ISP_FW_RISC_ADDR + i, &word), ==,
                        IA64_ISP_MBS_COMMAND_COMPLETE);
    }
    word = 0;
    g_assert_cmphex(isp_ram_word(qts, IA64_ISP_MBC_READ_RAM_WORD,
                                 IA64_ISP_FW_RISC_ADDR + 5, &word), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmphex(word, ==, image[5]);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_VERIFY_CHECKSUM;
    mb[1] = IA64_ISP_FW_RISC_ADDR;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);

    /* A wrong word shows in the sum, which mailbox 1 returns. */
    word = image[5] + 3;
    isp_ram_word(qts, IA64_ISP_MBC_WRITE_RAM_WORD, IA64_ISP_FW_RISC_ADDR + 5,
                 &word);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_VERIFY_CHECKSUM;
    mb[1] = IA64_ISP_FW_RISC_ADDR;
    g_assert_cmphex(isp_mailbox_words(qts, mb), !=,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmphex(mb[1], ==, 3);
    word = image[5];
    isp_ram_word(qts, IA64_ISP_MBC_WRITE_RAM_WORD, IA64_ISP_FW_RISC_ADDR + 5,
                 &word);

    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_DUMP_RAM;
    mb[1] = IA64_ISP_FW_RISC_ADDR + 4;
    mb[2] = IA64_ISP_DATA_ADDR >> 16;
    mb[3] = IA64_ISP_DATA_ADDR & 0xffffu;
    mb[4] = ARRAY_SIZE(dump);
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    qtest_memread(qts, IA64_ISP_DATA_ADDR, dump, sizeof(dump));
    for (i = 0; i < ARRAY_SIZE(dump); i++) {
        g_assert_cmphex(le16_to_cpu(dump[i]), ==, image[4 + i]);
    }

    /* The RAM keeps the image over a RISC reset. */
    qtest_writew(qts, hccr, IA64_ISP_HC_RESET_RISC);
    qtest_writew(qts, hccr, IA64_ISP_HC_RELEASE_RISC);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_FIRMWARE_STATUS;
    g_assert_cmphex(isp_mailbox_words(qts, mb), !=,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_EXECUTE_FIRMWARE;
    mb[1] = IA64_ISP_FW_RISC_ADDR;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_FIRMWARE_STATUS;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmpuint(mb[2], ==, 256);

    /* The RAM and the running firmware migrate. */
    ia64_migrate_to_file(qts, state);
    qtest_quit(qts);
    qts = qtest_initf("-machine 460gx -cpu merced -m 256M -S "
                      "-incoming file:%s", state);
    ia64_wait_migration(qts);
    g_assert_cmpint(g_unlink(state), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
    word = 0;
    g_assert_cmphex(isp_ram_word(qts, IA64_ISP_MBC_READ_RAM_WORD,
                                 IA64_ISP_FW_RISC_ADDR + 5, &word), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    g_assert_cmphex(word, ==, image[5]);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_FIRMWARE_STATUS;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);

    qtest_writew(qts, hccr, IA64_ISP_HC_PAUSE_RISC);
    g_assert_cmphex(qtest_readw(qts, hccr), ==, IA64_ISP_HC_STATUS_PAUSED);
    qtest_writew(qts, cfg1, 0x0300);
    g_assert_cmphex(qtest_readw(qts, hccr), ==, 0);
    qtest_writew(qts, hccr, IA64_ISP_HC_RELEASE_RISC);
    qtest_writew(qts, cfg1, 0);
    g_assert_cmphex(qtest_readw(qts, hccr), ==, IA64_ISP_HC_STATUS_PAUSED);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0,
                 IA64_ISP_MBC_NO_OP);
    qtest_writew(qts, hccr, IA64_ISP_HC_SET_HOST_INT);
    for (i = 0; i < 50; i++) {
        g_assert_cmphex(qtest_readw(qts, semaphore), ==, 0);
    }
    g_assert_cmphex(qtest_readw(qts, hccr), ==,
                    IA64_ISP_HC_STATUS_HOST_INT | IA64_ISP_HC_STATUS_PAUSED);
    qtest_writew(qts, hccr, IA64_ISP_HC_RELEASE_RISC);
    for (i = 0; i < 1000 && !qtest_readw(qts, semaphore); i++) {
    }
    g_assert_cmphex(qtest_readw(qts, semaphore), ==,
                    IA64_ISP_SEMAPHORE_LOCK);
    g_assert_cmphex(qtest_readw(qts, hccr), ==, 0);
    qtest_quit(qts);
}

/* Post a command of @cdb without its completion; @target has the channel. */
static void isp_post_cdb(QTestState *qts, unsigned int *slot, uint8_t target,
                         uint8_t opcode, uint32_t handle)
{
    uint8_t entry[IA64_ISP_ENTRY_BYTES] = { 0x01, 1 };
    uint32_t segment = opcode == 0x28 ? 512 : 0;

    stl_le_p(entry + 4, handle);
    entry[9] = target;
    stw_le_p(entry + 10, segment ? 10 : 6);
    stw_le_p(entry + 12, segment ? 0x0020 : 0);
    stw_le_p(entry + 16, 30);
    stw_le_p(entry + 18, segment ? 1 : 0);
    entry[20] = opcode;
    entry[28] = segment ? 1 : 0;
    stl_le_p(entry + 32, IA64_ISP_DATA_ADDR);
    stl_le_p(entry + 36, segment);
    qtest_memwrite(qts, IA64_ISP_REQ_QUEUE_ADDR + *slot * IA64_ISP_ENTRY_BYTES,
                   entry, sizeof(entry));
    *slot = (*slot + 1) % IA64_ISP_QUEUE_ENTRIES;
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 4 * 2,
                 *slot);
}

/* Take the next status entry: its handle, completion and SCSI status. */
static void isp_expect_status(QTestState *qts, unsigned int *slot,
                              uint32_t handle, uint16_t completion,
                              uint16_t scsi_status)
{
    uint64_t in = IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 5 * 2;
    uint8_t entry[IA64_ISP_ENTRY_BYTES];
    unsigned int i;

    for (i = 0; i < 1000 && qtest_readw(qts, in) == *slot; i++) {
        qtest_clock_step(qts, 10 * 1000 * 1000);
    }
    g_assert_cmpuint(qtest_readw(qts, in), !=, *slot);
    qtest_memread(qts, IA64_ISP_RSP_QUEUE_ADDR + *slot * IA64_ISP_ENTRY_BYTES,
                  entry, sizeof(entry));
    g_assert_cmphex((uint32_t)ldl_le_p(entry + 4), ==, handle);
    g_assert_cmphex(lduw_le_p(entry + 10), ==, completion);
    g_assert_cmphex(lduw_le_p(entry + 8), ==, scsi_status);
    *slot = (*slot + 1) % IA64_ISP_QUEUE_ENTRIES;
    qtest_writew(qts, in, *slot);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_CLEAR_RISC_INT);
}

/*
 * BUS RESET ends the commands of its channel with CS_RESET and gives the
 * drives there a unit attention; the abort commands end theirs with
 * CS_ABORTED.  The drives let one read a second through and count on the
 * virtual clock, so that a second read stays open.
 */
static void test_isp12160_abort_reset(void)
{
    QTestState *qts = isp_bring_up_args(
        "-drive if=none,id=d0,driver=null-co,read-zeroes=on,size=1M "
        "-drive if=none,id=d1,driver=null-co,read-zeroes=on,size=1M "
        "-device scsi-hd,drive=d0,bus=isp12160-scsi.0,scsi-id=2 "
        "-device scsi-hd,drive=d1,bus=isp12160-scsi.0,channel=1,scsi-id=2");
    static const uint8_t targets[] = { 0x02, 0x82 };
    uint64_t in = IA64_ISP_MMIO_BASE + IA64_ISP_REG_MAILBOX0 + 5 * 2;
    unsigned int req = 0, rsp = 0, i;
    uint16_t mb[8];

    for (i = 0; i < 2; i++) {
        /* A limit from the command line would count on the host's clock. */
        qtest_qmp_assert_success(qts, "{ 'execute': 'block_set_io_throttle',"
                                 " 'arguments': { 'device': %s, 'bps': 0,"
                                 " 'bps_rd': 0, 'bps_wr': 0, 'iops': 1,"
                                 " 'iops_rd': 0, 'iops_wr': 0 } }",
                                 i ? "d1" : "d0");
        isp_post_cdb(qts, &req, targets[i], 0x00, 0x10 + i);
        isp_expect_status(qts, &rsp, 0x10 + i, IA64_ISP_CS_COMPLETE, 2);
        isp_post_cdb(qts, &req, targets[i], 0x28, 0x20 + i);
        isp_expect_status(qts, &rsp, 0x20 + i, IA64_ISP_CS_COMPLETE, 0);
        isp_post_cdb(qts, &req, targets[i], 0x28, 0xabcd0030 + i);
    }

    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_BUS_RESET;
    mb[1] = 2;                                  /* delay in seconds */
    mb[2] = 1;                                  /* channel B */
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    /* The status entry follows the mailbox completion after a time. */
    qtest_clock_step(qts, 1000 * 1000);
    g_assert_cmpuint(qtest_readw(qts, in), ==, rsp);
    isp_expect_status(qts, &rsp, 0xabcd0031, IA64_ISP_CS_RESET, 0);
    g_assert_cmpuint(qtest_readw(qts, in), ==, rsp);
    isp_post_cdb(qts, &req, 0x82, 0x00, 0x41);
    isp_expect_status(qts, &rsp, 0x41, IA64_ISP_CS_COMPLETE, 2);

    /* Channel A's read is still open and has its own handle. */
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_ABORT_COMMAND;
    mb[1] = 0x0200;
    mb[2] = 0xabcd;
    mb[3] = 0x0031;
    g_assert_cmphex(isp_mailbox_words(qts, mb), !=,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_ABORT_COMMAND;
    mb[1] = 0x0200;
    mb[2] = 0xabcd;
    mb[3] = 0x0030;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    isp_expect_status(qts, &rsp, 0xabcd0030, IA64_ISP_CS_ABORTED, 0);
    isp_post_cdb(qts, &req, 0x02, 0x00, 0x40);
    isp_expect_status(qts, &rsp, 0x40, IA64_ISP_CS_COMPLETE, 0);

    /* ABORT TARGET resets the drive, ABORT DEVICE only ends its commands. */
    isp_post_cdb(qts, &req, 0x02, 0x28, 0x50);
    isp_post_cdb(qts, &req, 0x02, 0x28, 0x51);
    for (i = 0; i < 1000 && qtest_readw(qts, in) == rsp; i++) {
        qtest_clock_step(qts, 10 * 1000 * 1000);
    }
    isp_expect_status(qts, &rsp, 0x50, IA64_ISP_CS_COMPLETE, 0);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_ABORT_TARGET;
    mb[1] = 0x0200;
    mb[2] = 1;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    isp_expect_status(qts, &rsp, 0x51, IA64_ISP_CS_ABORTED, 0);
    isp_post_cdb(qts, &req, 0x02, 0x00, 0x52);
    isp_expect_status(qts, &rsp, 0x52, IA64_ISP_CS_COMPLETE, 2);

    isp_post_cdb(qts, &req, 0x02, 0x28, 0x60);
    isp_expect_status(qts, &rsp, 0x60, IA64_ISP_CS_COMPLETE, 0);
    isp_post_cdb(qts, &req, 0x02, 0x28, 0x61);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_ABORT_DEVICE;
    mb[1] = 0x0200;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    isp_expect_status(qts, &rsp, 0x61, IA64_ISP_CS_ABORTED, 0);
    isp_post_cdb(qts, &req, 0x02, 0x00, 0x62);
    isp_expect_status(qts, &rsp, 0x62, IA64_ISP_CS_COMPLETE, 0);

    /* A RISC reset while an aborted command still waits for its drive. */
    isp_post_cdb(qts, &req, 0x02, 0x28, 0x70);
    memset(mb, 0, sizeof(mb));
    mb[0] = IA64_ISP_MBC_ABORT_DEVICE;
    mb[1] = 0x0200;
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_RESET_RISC);
    qtest_writew(qts, IA64_ISP_MMIO_BASE + IA64_ISP_REG_HOST_CMD,
                 IA64_ISP_HC_RELEASE_RISC);
    memset(mb, 0, sizeof(mb));
    g_assert_cmphex(isp_mailbox_words(qts, mb), ==,
                    IA64_ISP_MBS_COMMAND_COMPLETE);
    qtest_quit(qts);
}

/*
 * CS4281 audio.  The real i2000 I/O board carries this codec, so the
 * machine can add it with audio=on.  Walk the bring-up a driver performs:
 * release the sound-power reset, start the clock, wait for the AC '97 link
 * to report the codec ready, then read a codec register through the
 * command port.
 */
#define IA64_CS4281_BA0_BASE    (IA64_PCI_MMIO_BASE + 0x01800000ULL)
#define IA64_CS4281_BA0_HISR    0x0000U
#define IA64_CS4281_BA0_HIMR    0x000cU
#define IA64_CS4281_BA0_SSVID   0x03fcU
#define IA64_CS4281_BA0_CLKCR1  0x0400U
#define IA64_CS4281_BA0_SERMC   0x0420U
#define IA64_CS4281_BA0_ACCTL   0x0460U
#define IA64_CS4281_BA0_ACSTS   0x0464U
#define IA64_CS4281_BA0_ACCAD   0x046cU
#define IA64_CS4281_BA0_ACSDA   0x047cU
#define IA64_CS4281_BA0_SPMC    0x03ecU
#define IA64_CS4281_BA0_SSPM    0x0740U
#define IA64_CS4281_SPMC_RSTN   (1U << 0)
#define IA64_CS4281_SSPM_ACLEN  (1U << 2)
#define IA64_CS4281_CLKCR1_CLKON  (1U << 25)
#define IA64_CS4281_CLKCR1_DLLRDY (1U << 24)
#define IA64_CS4281_CLKCR1_SWCE   (1U << 5)
#define IA64_CS4281_CLKCR1_DLLP   (1U << 4)
#define IA64_CS4281_ACCTL_CRW   (1U << 4)
#define IA64_CS4281_ACCTL_DCV   (1U << 3)
#define IA64_CS4281_ACCTL_VFRM  (1U << 2)
#define IA64_CS4281_ACCTL_ESYN  (1U << 1)
#define IA64_CS4281_ACSTS_CRDY  (1U << 0)
#define IA64_CS4281_AC97_VENDOR_ID1 0x7cU

static void test_cs4281_codec_access(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx,audio=on -cpu merced "
                                     "-m 256M -S");
    uint32_t value;

    /* Reset defaults published by BA0. */
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_HIMR), ==, 0x00f4ff3f);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_SERMC), ==, 0x00010003);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_SSVID), ==, 0x42538086);

    /*
     * The PLL only locks once the sound power reset is released; CLKON and
     * DLLRDY are status bits the model derives, not writable ones.
     */
    qtest_writel(qts, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_CLKCR1,
                 IA64_CS4281_CLKCR1_SWCE | IA64_CS4281_CLKCR1_DLLP);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_CLKCR1) &
                    (IA64_CS4281_CLKCR1_DLLRDY |
                     IA64_CS4281_CLKCR1_CLKON), ==, 0);

    /* CWPR locks SPMC only in the configuration space. */
    qtest_writel(qts, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_SPMC,
                 IA64_CS4281_SPMC_RSTN);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_CLKCR1) &
                    (IA64_CS4281_CLKCR1_DLLRDY |
                     IA64_CS4281_CLKCR1_CLKON), ==,
                    IA64_CS4281_CLKCR1_DLLRDY |
                    IA64_CS4281_CLKCR1_CLKON);

    /* Enabling the AC-link and driving a frame makes the codec report ready. */
    qtest_writel(qts, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_SSPM,
                 IA64_CS4281_SSPM_ACLEN);
    qtest_writel(qts, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_ACCTL,
                 IA64_CS4281_ACCTL_ESYN | IA64_CS4281_ACCTL_VFRM);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_ACSTS) &
                    IA64_CS4281_ACSTS_CRDY, ==, IA64_CS4281_ACSTS_CRDY);

    /* A codec read returns the CS4297A vendor id and clears DCV. */
    qtest_writel(qts, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_ACCAD,
                 IA64_CS4281_AC97_VENDOR_ID1);
    qtest_writel(qts, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_ACCTL,
                 IA64_CS4281_ACCTL_ESYN | IA64_CS4281_ACCTL_VFRM |
                 IA64_CS4281_ACCTL_CRW | IA64_CS4281_ACCTL_DCV);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_ACSDA), ==, 0x4352);
    value = qtest_readl(qts, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_ACCTL);
    g_assert_cmphex(value & IA64_CS4281_ACCTL_DCV, ==, 0);

    /* No interrupt is pending after a bare codec access. */
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA0_BASE +
                                IA64_CS4281_BA0_HISR) & 0xff00, ==, 0);
    qtest_quit(qts);
}

#define IA64_CS4281_BA1_BASE    (IA64_PCI_MMIO_BASE + 0x01810000ULL)
#define IA64_CS4281_SLOT        4
#define IA64_CS4281_BA0_HICR    0x0008U
#define IA64_CS4281_BA0_HDSR(c) (0x00f0U + (c) * 4)
#define IA64_CS4281_BA0_DCA(c)  (0x0110U + (c) * 0x10)
#define IA64_CS4281_BA0_DCC(c)  (0x0114U + (c) * 0x10)
#define IA64_CS4281_BA0_DBA(c)  (0x0118U + (c) * 0x10)
#define IA64_CS4281_BA0_DBC(c)  (0x011cU + (c) * 0x10)
#define IA64_CS4281_BA0_DMR(c)  (0x0150U + (c) * 8)
#define IA64_CS4281_BA0_DCR(c)  (0x0154U + (c) * 8)
#define IA64_CS4281_BA0_FCR(c)  (0x0180U + (c) * 4)
#define IA64_CS4281_BA0_FPDR(c) (0x0190U + (c) * 4)
#define IA64_CS4281_BA0_FCHS    0x020cU
#define IA64_CS4281_BA0_FSIC(c) (0x0210U + (c) * 4)
#define IA64_CS4281_BA0_PMCS    0x0344U
#define IA64_CS4281_BA0_CWPR    0x03e0U
#define IA64_CS4281_BA0_EPPMC   0x03e4U
#define IA64_CS4281_BA0_GPIOR   0x03e8U
#define IA64_CS4281_BA0_IISR    0x03f4U
#define IA64_CS4281_BA0_ACOSV   0x0468U
#define IA64_CS4281_BA0_ACCDA   0x0470U
#define IA64_CS4281_BA0_ACISV   0x0474U
#define IA64_CS4281_BA0_JSPT    0x0480U
#define IA64_CS4281_BA0_MIDCR   0x0490U
#define IA64_CS4281_BA0_MIDSR   0x0494U
#define IA64_CS4281_BA0_MIDWP   0x0498U
#define IA64_CS4281_BA0_MIDRP   0x049cU
#define IA64_CS4281_BA0_DACSR   0x0744U
#define IA64_CS4281_BA0_SRCSA   0x075cU
#define IA64_CS4281_HISR_INTENA (1U << 31)
#define IA64_CS4281_HISR_FIFOI  (1U << 20)
#define IA64_CS4281_HISR_DMAI   (1U << 18)
#define IA64_CS4281_HISR_FIFO0  (1U << 12)
#define IA64_CS4281_HISR_DMA0   (1U << 8)
#define IA64_CS4281_HDSR_DHTC   (1U << 17)
#define IA64_CS4281_HDSR_DTC    (1U << 16)
#define IA64_CS4281_DMR_DMA     (1U << 29)
#define IA64_CS4281_DMR_POLL    (1U << 28)
#define IA64_CS4281_DMR_TBC     (1U << 25)
#define IA64_CS4281_DMR_SWAPC   (1U << 22)
#define IA64_CS4281_DMR_SIZE20  (1U << 20)
#define IA64_CS4281_DMR_USIGN   (1U << 19)
#define IA64_CS4281_DMR_BEND    (1U << 18)
#define IA64_CS4281_DMR_MONO    (1U << 17)
#define IA64_CS4281_DMR_SIZE8   (1U << 16)
#define IA64_CS4281_DMR_DEC     (1U << 5)
#define IA64_CS4281_DMR_AUTO    (1U << 4)
#define IA64_CS4281_DMR_TR_WRITE (1U << 2)
#define IA64_CS4281_DMR_TR_READ (2U << 2)
#define IA64_CS4281_DCR_MSK     (1U << 0)
#define IA64_CS4281_FCR_FEN     (1U << 31)
/* A FIFO of 16 frames for the slots @ls and @rs */
#define IA64_CS4281_FCR(ls, rs) (IA64_CS4281_FCR_FEN | (rs) << 24 | \
                                 (ls) << 16 | 16U << 8)
#define IA64_CS4281_FSIC_FOR    (1U << 7)
#define IA64_CS4281_FSIC_FUR    (1U << 6)
#define IA64_CS4281_FSIC_FSCR   (1U << 0)
#define IA64_CS4281_BUFFER      0x01000000U
#define IA64_CS4281_FRAMES      2048U

static void cs4281_writel(QTestState *qts, uint32_t reg, uint32_t value)
{
    qtest_writel(qts, IA64_CS4281_BA0_BASE + reg, value);
}

static uint32_t cs4281_readl(QTestState *qts, uint32_t reg)
{
    return qtest_readl(qts, IA64_CS4281_BA0_BASE + reg);
}

static void cs4281_codec_write(QTestState *qts, uint8_t reg, uint16_t value)
{
    cs4281_writel(qts, IA64_CS4281_BA0_ACCAD, reg);
    cs4281_writel(qts, IA64_CS4281_BA0_ACCDA, value);
    cs4281_writel(qts, IA64_CS4281_BA0_ACCTL, IA64_CS4281_ACCTL_ESYN |
                  IA64_CS4281_ACCTL_VFRM | IA64_CS4281_ACCTL_DCV);
}

static uint16_t cs4281_codec_read(QTestState *qts, uint8_t reg)
{
    cs4281_writel(qts, IA64_CS4281_BA0_ACCAD, reg);
    cs4281_writel(qts, IA64_CS4281_BA0_ACCTL, IA64_CS4281_ACCTL_ESYN |
                  IA64_CS4281_ACCTL_VFRM | IA64_CS4281_ACCTL_DCV |
                  IA64_CS4281_ACCTL_CRW);
    return cs4281_readl(qts, IA64_CS4281_BA0_ACSDA);
}

/* The level of the controller's INTA# */
static bool cs4281_intx(QTestState *qts)
{
    return ia64_sapic_input(qts, IA64_IOSAPIC_BASE, 45);
}

/* The machine with the AC-link up and the codec's playback path at 0 dB */
static QTestState *cs4281_start(const char *audiodev)
{
    g_autofree char *args = g_strdup_printf(
        "-machine 460gx,audio=on -cpu merced -m 256M "
        "-audiodev %s,id=a0 -global cs4281.audiodev=a0", audiodev);
    QTestState *qts = ia64_sdv_start("%s", args);

    cs4281_writel(qts, IA64_CS4281_BA0_SPMC, IA64_CS4281_SPMC_RSTN);
    cs4281_writel(qts, IA64_CS4281_BA0_CLKCR1,
                  IA64_CS4281_CLKCR1_SWCE | IA64_CS4281_CLKCR1_DLLP);
    cs4281_writel(qts, IA64_CS4281_BA0_SSPM, IA64_CS4281_SSPM_ACLEN);
    cs4281_codec_write(qts, 0x02, 0);       /* master volume */
    cs4281_codec_write(qts, 0x18, 0x0808);  /* PCM out volume */
    cs4281_writel(qts, IA64_CS4281_BA0_ACOSV, 3);
    return qts;
}

static void cs4281_start_dma(QTestState *qts, unsigned c, uint32_t address,
                             uint32_t frames, uint32_t fcr, uint32_t mode)
{
    cs4281_writel(qts, IA64_CS4281_BA0_DBA(c), address);
    cs4281_writel(qts, IA64_CS4281_BA0_DBC(c), frames - 1);
    cs4281_writel(qts, IA64_CS4281_BA0_FCR(c), fcr);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(c), IA64_CS4281_DMR_DMA |
                  IA64_CS4281_DMR_AUTO | mode);
    cs4281_writel(qts, IA64_CS4281_BA0_DCR(c), 0);
}

static void cs4281_step(QTestState *qts, unsigned ms)
{
    for (; ms; ms -= MIN(ms, 5)) {
        qtest_clock_step(qts, MIN(ms, 5) * SCALE_MS);
    }
}

/* A machine that records its sound in the file @path */
static QTestState *cs4281_start_wav(char **path)
{
    g_autofree char *audiodev = NULL;
    int fd = g_file_open_tmp("ia64-cs4281-XXXXXX.wav", path, NULL);

    g_assert_cmpint(fd, >=, 0);
    close(fd);
    audiodev = g_strdup_printf("wav,out.frequency=48000,path=%s", *path);
    return cs4281_start(audiodev);
}

/*
 * End the machine and find @loop in the file, from its first frame on and more
 * than three times.  @gain is for the left and the right channel, and a gain
 * that is not 1 can round.
 */
static void cs4281_check_wav(QTestState *qts, const char *path,
                             const int16_t *loop, const double gain[2])
{
    g_autofree char *wav = NULL;
    const int16_t *out;
    size_t frames, first, i;
    gsize length;
    unsigned ch;

    qtest_quit(qts);
    g_assert_true(g_file_get_contents(path, &wav, &length, NULL));
    unlink(path);
    g_assert_cmpuint(length, >, 44);
    out = (const int16_t *)(wav + 44);
    frames = (length - 44) / 4;
    for (first = 0; first < frames && out[first * 2] == 0; first++) {
    }
    for (i = first; i < frames && out[i * 2]; i++) {
        size_t n = (i - first) % IA64_CS4281_FRAMES;

        for (ch = 0; ch < 2; ch++) {
            double want = loop[n * 2 + ch] * gain[ch];

            g_assert_cmpfloat(ABS((int16_t)le16_to_cpu(out[i * 2 + ch]) -
                                  want), <=, gain[ch] == 1 ? 0 : 1.01);
        }
    }
    g_assert_cmpuint(i - first, >, 3 * IA64_CS4281_FRAMES);
}

/*
 * A loop of 16-bit stereo at 48 kHz on @c.  The channel runs on while its
 * half and terminal count flags stay set, and no sample is lost.
 */
static void cs4281_check_playback(unsigned c, uint32_t srcsa, uint32_t dacsr)
{
    static const double gain[2] = { 1, 1 };
    g_autofree char *path = NULL;
    g_autofree int16_t *loop = g_new(int16_t, IA64_CS4281_FRAMES * 2);
    g_autofree int16_t *data = g_new(int16_t, IA64_CS4281_FRAMES * 2);
    QTestState *qts = cs4281_start_wav(&path);
    size_t i;

    for (i = 0; i < IA64_CS4281_FRAMES; i++) {
        loop[i * 2] = 1 + i * 3;
        loop[i * 2 + 1] = -(int)(7 + i * 5);
        data[i * 2] = cpu_to_le16(loop[i * 2]);
        data[i * 2 + 1] = cpu_to_le16(loop[i * 2 + 1]);
    }
    qtest_memwrite(qts, IA64_CS4281_BUFFER, data, IA64_CS4281_FRAMES * 4);

    cs4281_writel(qts, IA64_CS4281_BA0_SRCSA, srcsa);
    cs4281_writel(qts, IA64_CS4281_BA0_DACSR, dacsr);
    cs4281_start_dma(qts, c, IA64_CS4281_BUFFER, IA64_CS4281_FRAMES,
                     IA64_CS4281_FCR(0U, 1U), IA64_CS4281_DMR_TR_READ);
    cs4281_step(qts, 200);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HDSR(c)), ==,
                    IA64_CS4281_HDSR_DHTC | IA64_CS4281_HDSR_DTC);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(c), 0);
    cs4281_check_wav(qts, path, loop, gain);
}

static void test_cs4281_playback(void)
{
    cs4281_check_playback(0, 11U << 24 | 10U << 16 | 1U << 8 | 0, 0);
    /* Any channel can be on the PCM slots; no converter is on them here. */
    cs4281_check_playback(2, 0x1f1f1f1f, 5);
}

/* Each format of the samples in memory gives the same sound. */
static void cs4281_check_format(uint32_t mode)
{
    static const double gain[2] = { 1, 1 };
    unsigned bytes = mode & IA64_CS4281_DMR_SIZE8 ? 1 :
                     mode & IA64_CS4281_DMR_SIZE20 ? 4 : 2;
    unsigned channels = mode & IA64_CS4281_DMR_MONO ? 1 : 2;
    size_t size = IA64_CS4281_FRAMES * bytes * channels;
    g_autofree char *path = NULL;
    g_autofree int16_t *loop = g_new(int16_t, IA64_CS4281_FRAMES * 2);
    g_autofree uint8_t *data = g_new0(uint8_t, size);
    QTestState *qts = cs4281_start_wav(&path);
    uint32_t address = IA64_CS4281_BUFFER;
    size_t i;
    unsigned ch;

    for (i = 0; i < IA64_CS4281_FRAMES; i++) {
        for (ch = 0; ch < channels; ch++) {
            uint16_t sample = 0x0100 + (i * (ch ? 0xf3 : 0x11)) % 0x7e00;
            size_t n = i * channels +
                       (mode & IA64_CS4281_DMR_SWAPC ? !ch : ch);
            uint8_t *p;

            if (bytes == 1) {
                sample &= 0xff00;
            }
            loop[i * 2 + ch] = sample;
            if (channels == 1) {
                loop[i * 2 + 1] = sample;
            }
            if (mode & IA64_CS4281_DMR_USIGN) {
                sample ^= 0x8000;
            }
            if (mode & IA64_CS4281_DMR_DEC) {
                n = IA64_CS4281_FRAMES * channels - 1 - n;
            }
            p = data + n * bytes;
            if (bytes == 1) {
                *p = sample >> 8;
            } else if (mode & IA64_CS4281_DMR_BEND) {
                stw_be_p(p, sample);
            } else {
                stw_le_p(p + bytes - 2, sample);
            }
        }
    }
    if (mode & IA64_CS4281_DMR_DEC) {
        address += size - bytes;
    }
    qtest_memwrite(qts, IA64_CS4281_BUFFER, data, size);
    cs4281_start_dma(qts, 0, address, IA64_CS4281_FRAMES,
                     IA64_CS4281_FCR(0U, 1U), mode | IA64_CS4281_DMR_TR_READ);
    cs4281_step(qts, 200);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(0), 0);
    cs4281_check_wav(qts, path, loop, gain);
}

static void test_cs4281_formats(void)
{
    cs4281_check_format(IA64_CS4281_DMR_SIZE8 | IA64_CS4281_DMR_USIGN);
    cs4281_check_format(IA64_CS4281_DMR_MONO | IA64_CS4281_DMR_BEND);
    cs4281_check_format(IA64_CS4281_DMR_SIZE20 | IA64_CS4281_DMR_SWAPC);
    cs4281_check_format(IA64_CS4281_DMR_TBC | IA64_CS4281_DMR_DEC);
}

/* A step of the codec's volumes is 1.5 dB, and code 8 of PCM out is 0 dB. */
static void test_cs4281_volume(void)
{
    /* Master 7.5 and 15 dB down, PCM out 12 dB up and 3 dB down */
    static const double gain[2] = { 1.678804018, 0.125892541 };
    g_autofree char *path = NULL;
    g_autofree int16_t *loop = g_new(int16_t, IA64_CS4281_FRAMES * 2);
    g_autofree int16_t *data = g_new(int16_t, IA64_CS4281_FRAMES * 2);
    QTestState *qts = cs4281_start_wav(&path);
    size_t i;

    for (i = 0; i < IA64_CS4281_FRAMES; i++) {
        loop[i * 2] = 100 + i * 7;
        loop[i * 2 + 1] = 30000 - i * 11;
        data[i * 2] = cpu_to_le16(loop[i * 2]);
        data[i * 2 + 1] = cpu_to_le16(loop[i * 2 + 1]);
    }
    qtest_memwrite(qts, IA64_CS4281_BUFFER, data, IA64_CS4281_FRAMES * 4);
    cs4281_codec_write(qts, 0x02, 5 << 8 | 10);
    cs4281_codec_write(qts, 0x18, 0 << 8 | 10);
    cs4281_start_dma(qts, 0, IA64_CS4281_BUFFER, IA64_CS4281_FRAMES,
                     IA64_CS4281_FCR(0U, 1U), IA64_CS4281_DMR_TR_READ);
    cs4281_step(qts, 200);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(0), 0);
    cs4281_check_wav(qts, path, loop, gain);
}

/* The silence of the host in the formats of a capture */
static void test_cs4281_capture(void)
{
    static const struct {
        uint32_t mode;
        uint32_t fcr;
        unsigned frame;
        uint32_t silence;
    } format[] = {
        { 0, IA64_CS4281_FCR(10U, 11U), 4, 0 },
        { IA64_CS4281_DMR_USIGN, IA64_CS4281_FCR(10U, 11U), 4, 0x80008000 },
        { IA64_CS4281_DMR_USIGN | IA64_CS4281_DMR_MONO,
          IA64_CS4281_FCR(10U, 31U), 2, 0x80008000 },
        { IA64_CS4281_DMR_USIGN | IA64_CS4281_DMR_SIZE8,
          IA64_CS4281_FCR(10U, 11U), 2, 0x80808080 },
        { IA64_CS4281_DMR_USIGN | IA64_CS4281_DMR_SIZE20,
          IA64_CS4281_FCR(10U, 11U), 8, 0x80000000 },
    };
    unsigned i, n;

    for (i = 0; i < ARRAY_SIZE(format); i++) {
        QTestState *qts = cs4281_start("none");
        unsigned bytes = 16 * format[i].frame;

        qtest_memset(qts, IA64_CS4281_BUFFER, 0xee, bytes + 8);
        cs4281_start_dma(qts, 1, IA64_CS4281_BUFFER + 4, 16, format[i].fcr,
                         format[i].mode | IA64_CS4281_DMR_TR_WRITE);
        cs4281_step(qts, 5);
        for (n = 0; n < bytes; n += 4) {
            g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BUFFER + 4 + n), ==,
                            format[i].silence);
        }
        g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BUFFER), ==, 0xeeeeeeee);
        g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BUFFER + 4 + bytes), ==,
                        0xeeeeeeee);
        qtest_quit(qts);
    }
}

/* A read of HISR with an interrupt clears INTENA, and HICR sets it again. */
static void test_cs4281_interrupts(void)
{
    QTestState *qts = cs4281_start("none");
    const uint32_t pending = IA64_CS4281_HISR_DMAI | IA64_CS4281_HISR_DMA0;

    cs4281_writel(qts, IA64_CS4281_BA0_HICR, 1);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HICR), ==, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_HICR, 3);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HICR), ==, 1);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    IA64_CS4281_HISR_INTENA);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    IA64_CS4281_HISR_INTENA);
    cs4281_writel(qts, IA64_CS4281_BA0_HIMR, 0);
    cs4281_start_dma(qts, 0, IA64_CS4281_BUFFER, IA64_CS4281_FRAMES,
                     IA64_CS4281_FCR(0U, 1U), IA64_CS4281_DMR_TR_READ);
    cs4281_writel(qts, IA64_CS4281_BA0_DCR(0),
                  IA64_CS4281_HDSR_DHTC | IA64_CS4281_HDSR_DTC);

    /* The half count, less the FIFO, is 21 ms from the start. */
    cs4281_step(qts, 20);
    g_assert_false(cs4281_intx(qts));
    cs4281_step(qts, 5);
    g_assert_true(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    pending | IA64_CS4281_HISR_INTENA);
    g_assert_false(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==, pending);
    cs4281_writel(qts, IA64_CS4281_BA0_HICR, 3);
    g_assert_true(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HDSR(0)), ==,
                    IA64_CS4281_HDSR_DHTC);
    g_assert_false(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HDSR(0)), ==, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    IA64_CS4281_HISR_INTENA);

    /* HIMR's bit of a channel keeps DMAI clear, but not the channel's bit. */
    cs4281_writel(qts, IA64_CS4281_BA0_HIMR, IA64_CS4281_HISR_DMA0);
    cs4281_step(qts, 20);
    g_assert_false(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    IA64_CS4281_HISR_DMA0 | IA64_CS4281_HISR_INTENA);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HDSR(0)), ==,
                    IA64_CS4281_HDSR_DTC);
    qtest_quit(qts);
}

/* The current registers follow the base ones, and a count can end. */
static void test_cs4281_counts(void)
{
    QTestState *qts = cs4281_start("none");
    const uint32_t end = IA64_CS4281_BUFFER + 64 * 4;

    cs4281_writel(qts, IA64_CS4281_BA0_DBA(0), IA64_CS4281_BUFFER);
    cs4281_writel(qts, IA64_CS4281_BA0_DBC(0), 63);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCA(0)), ==,
                    IA64_CS4281_BUFFER);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCC(0)), ==, 63);
    cs4281_writel(qts, IA64_CS4281_BA0_DCA(0), IA64_CS4281_BUFFER + 128);
    cs4281_writel(qts, IA64_CS4281_BA0_DCC(0), 31);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DBA(0)), ==,
                    IA64_CS4281_BUFFER);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DBC(0)), ==, 63);

    /* The engine fills the FIFO at once. */
    cs4281_writel(qts, IA64_CS4281_BA0_FCR(0), IA64_CS4281_FCR(0U, 1U));
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(0), IA64_CS4281_DMR_DMA |
                  IA64_CS4281_DMR_TR_READ);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCC(0)), ==, 15);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0)) >> 8 & 0x7f,
                    ==, 16);
    cs4281_step(qts, 5);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCC(0)), ==,
                    0xffffffff);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCA(0)), ==, end);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCR(0)), ==,
                    IA64_CS4281_DCR_MSK);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HDSR(0)), ==,
                    IA64_CS4281_HDSR_DTC);
    qtest_quit(qts);
}

/* Transfers through FPDR, the FIFO's status and its memory */
static void test_cs4281_polled(void)
{
    QTestState *qts = cs4281_start("none");
    const uint32_t offset = 0x20;
    unsigned i;

    /* Without the bit clock's switch, the FIFO only takes data. */
    cs4281_writel(qts, IA64_CS4281_BA0_CLKCR1, IA64_CS4281_CLKCR1_DLLP);
    cs4281_writel(qts, IA64_CS4281_BA0_HIMR, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_HICR, 3);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FCHS), ==, 0x18181818);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(0), IA64_CS4281_DMR_POLL |
                  IA64_CS4281_DMR_TR_READ);
    cs4281_writel(qts, IA64_CS4281_BA0_FCR(0),
                  IA64_CS4281_FCR(0U, 1U) | offset);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FCHS), ==, 0x18181810);
    for (i = 0; i < 16; i++) {
        g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0)), ==,
                        i << 8);
        cs4281_writel(qts, IA64_CS4281_BA0_FPDR(0), 0x56781234 + i);
    }
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FCHS), ==, 0x18181808);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA1_BASE + offset * 8 + 8),
                    ==, 0x12350000);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BA1_BASE + offset * 8 + 12),
                    ==, 0x56780000);

    /* One frame too many, with its interrupt */
    cs4281_writel(qts, IA64_CS4281_BA0_FSIC(0), IA64_CS4281_FSIC_FOR << 16);
    g_assert_false(cs4281_intx(qts));
    cs4281_writel(qts, IA64_CS4281_BA0_FPDR(0), 0);
    g_assert_true(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    IA64_CS4281_HISR_INTENA | IA64_CS4281_HISR_FIFOI |
                    IA64_CS4281_HISR_FIFO0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0)), ==,
                    IA64_CS4281_FSIC_FOR << 16 | 16 << 8 |
                    IA64_CS4281_FSIC_FOR);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==, 0);

    /* The link empties the FIFO.  FSCR comes at 4 frames, then FUR. */
    cs4281_writel(qts, IA64_CS4281_BA0_FSIC(0),
                  4U << 24 | IA64_CS4281_FSIC_FSCR << 16);
    cs4281_writel(qts, IA64_CS4281_BA0_HICR, 3);
    cs4281_writel(qts, IA64_CS4281_BA0_CLKCR1,
                  IA64_CS4281_CLKCR1_SWCE | IA64_CS4281_CLKCR1_DLLP);
    qtest_clock_step(qts, 240 * SCALE_US);
    g_assert_false(cs4281_intx(qts));
    qtest_clock_step(qts, 20 * SCALE_US);
    g_assert_true(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0)) & 0x7fff, ==,
                    4 << 8 | IA64_CS4281_FSIC_FSCR);
    cs4281_step(qts, 1);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0)) & 0x7fff, ==,
                    IA64_CS4281_FSIC_FUR);

    /* A frame that comes by channel */
    cs4281_writel(qts, IA64_CS4281_BA0_CLKCR1, IA64_CS4281_CLKCR1_DLLP);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(0), IA64_CS4281_DMR_POLL |
                  IA64_CS4281_DMR_TBC | IA64_CS4281_DMR_TR_READ);
    cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0));
    cs4281_writel(qts, IA64_CS4281_BA0_FPDR(0), 0x1111);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FCHS), ==, 0x18181811);
    cs4281_writel(qts, IA64_CS4281_BA0_FPDR(0), 0x2222);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FCHS), ==, 0x18181800);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0)) & 0x7fff, ==,
                    1 << 8);

    /* A capture */
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(1), IA64_CS4281_DMR_POLL |
                  IA64_CS4281_DMR_USIGN | IA64_CS4281_DMR_TR_WRITE);
    cs4281_writel(qts, IA64_CS4281_BA0_FCR(1), IA64_CS4281_FCR(10U, 11U));
    cs4281_writel(qts, IA64_CS4281_BA0_CLKCR1,
                  IA64_CS4281_CLKCR1_SWCE | IA64_CS4281_CLKCR1_DLLP);
    qtest_clock_step(qts, 50 * SCALE_US);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(1)), ==, 2 << 8);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FPDR(1)), ==,
                    0x80008000);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(1)), ==, 1 << 8);
    qtest_quit(qts);
}

/* The registers on auxiliary power, the configuration space and resets */
static void test_cs4281_power(void)
{
    QTestState *qts = cs4281_start("none");
    const uint32_t pm = ia64_cfg_readl(qts, 0, IA64_CS4281_SLOT, 0, 0x40);

    g_assert_cmphex(pm, ==, 0x7e210001);
    g_assert_cmphex(cs4281_readl(qts, 0x0300), ==, 0x60051013);
    g_assert_cmphex(cs4281_readl(qts, 0x0340), ==, pm);

    /* CWPR locks the registers in the configuration space. */
    ia64_cfg_writel(qts, 0, IA64_CS4281_SLOT, 0, 0xfc, 0x12345678);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_SSVID), ==, 0x42538086);
    ia64_cfg_writel(qts, 0, IA64_CS4281_SLOT, 0, 0xe0, 0x4281);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_CWPR), ==, 0x4281);
    ia64_cfg_writel(qts, 0, IA64_CS4281_SLOT, 0, 0xfc, 0x12345678);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_SSVID), ==, 0x12345678);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_CS4281_SLOT, 0,
                                   PCI_SUBSYSTEM_VENDOR_ID), ==, 0x12345678);
    ia64_cfg_writeb(qts, 0, IA64_CS4281_SLOT, 0, 0xf7, 0x80);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_CS4281_SLOT, 0, 0x40), ==,
                    pm | 0x80000000);

    /* A driver's wake-up is PME's status, which it can also clear. */
    cs4281_writel(qts, IA64_CS4281_BA0_EPPMC, 1);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_PMCS), ==, 0x8000);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_EPPMC), ==, 1);
    ia64_cfg_writel(qts, 0, IA64_CS4281_SLOT, 0, 0x44, 0x8100);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_PMCS), ==, 0x0100);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_EPPMC), ==, 0);

    /* EPPMC.FPDN takes the power from the other registers. */
    cs4281_writel(qts, IA64_CS4281_BA0_HIMR, 0x1234);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HIMR), ==, 0x1234);
    cs4281_writel(qts, IA64_CS4281_BA0_EPPMC, 1U << 14);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HIMR), ==, 0x00f4ff3f);
    cs4281_writel(qts, IA64_CS4281_BA0_HIMR, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HIMR), ==, 0x00f4ff3f);

    qtest_system_reset(qts);
    ia64_sdv_assign_bars(qts);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_EPPMC), ==, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_SSVID), ==, 0x12345678);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_CS4281_SLOT, 0,
                                   PCI_SUBSYSTEM_VENDOR_ID), ==, 0x12345678);
    /* IISR has told that the auxiliary power stays. */
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_PMCS), ==, 0x0100);
    qtest_quit(qts);
}

/* The codec's power-down stops the link, and a warm reset starts it. */
static void test_cs4281_codec_power(void)
{
    QTestState *qts = cs4281_start("none");
    const uint32_t clock = IA64_CS4281_CLKCR1_CLKON |
                           IA64_CS4281_CLKCR1_DLLRDY;

    g_assert_cmphex(cs4281_codec_read(qts, 0x26), ==, 0x000f);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACSTS), ==,
                    IA64_CS4281_ACSTS_CRDY);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACISV), ==, 3);
    cs4281_codec_write(qts, 0x26, 0x0100);
    g_assert_cmphex(cs4281_codec_read(qts, 0x26), ==, 0x010e);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACISV), ==, 0);
    cs4281_codec_write(qts, 0x26, 0x0800);
    g_assert_cmphex(cs4281_codec_read(qts, 0x26), ==, 0x0800);

    /* The headphone volume's bit 5 sets the lower ones. */
    cs4281_codec_write(qts, 0x04, 0x2003);
    g_assert_cmphex(cs4281_codec_read(qts, 0x04), ==, 0x1f03);

    cs4281_codec_write(qts, 0x26, 0x1000);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_CLKCR1) & clock, ==, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACSTS), ==, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACCTL), ==, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_SPMC, IA64_CS4281_SPMC_RSTN | 2);
    cs4281_writel(qts, IA64_CS4281_BA0_SPMC, IA64_CS4281_SPMC_RSTN);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_CLKCR1) & clock, ==,
                    clock);
    g_assert_cmphex(cs4281_codec_read(qts, 0x04), ==, 0x1f03);

    /* A cold reset */
    cs4281_writel(qts, IA64_CS4281_BA0_SPMC, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_CLKCR1) & clock, ==, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_SPMC, IA64_CS4281_SPMC_RSTN);
    g_assert_cmphex(cs4281_codec_read(qts, 0x04), ==, 0x8000);

    /* The registers of the link need SSPM.ACLEN. */
    cs4281_writel(qts, IA64_CS4281_BA0_SSPM, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_ACOSV, 3);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACOSV), ==, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACCTL), ==, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACSTS), ==, 0);

    /* ESYN holds for the time when the link comes on. */
    cs4281_writel(qts, IA64_CS4281_BA0_ACCTL, IA64_CS4281_ACCTL_ESYN);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACSTS), ==, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_SSPM, IA64_CS4281_SSPM_ACLEN);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_ACSTS), ==,
                    IA64_CS4281_ACSTS_CRDY);
    qtest_quit(qts);
}

/* Two bytes through the MIDI port's loop back, 320 us each */
static void test_cs4281_midi(void)
{
    QTestState *qts = cs4281_start("none");

    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDSR), ==, 0x0080);
    cs4281_writel(qts, IA64_CS4281_BA0_HIMR, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_HICR, 3);
    cs4281_writel(qts, IA64_CS4281_BA0_MIDCR, 0x1f);
    cs4281_writel(qts, IA64_CS4281_BA0_MIDWP, 0x5a);
    g_assert_true(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    IA64_CS4281_HISR_INTENA | 1U << 22);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDSR), ==, 0x4080);
    cs4281_writel(qts, IA64_CS4281_BA0_MIDWP, 0xa5);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDSR), ==, 0x00c0);
    qtest_clock_step(qts, 319 * SCALE_US);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDSR), ==, 0x00c0);
    qtest_clock_step(qts, SCALE_US);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDSR), ==, 0xc000);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDRP), ==, 0x5a);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDSR), ==, 0x0080);
    qtest_clock_step(qts, 320 * SCALE_US);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDSR), ==, 0x8000);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_MIDRP), ==, 0xa5);
    qtest_quit(qts);
}

/* The joystick port and the pins that nothing is on */
static void test_cs4281_pins(void)
{
    QTestState *qts = cs4281_start("none");

    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_JSPT), ==, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_SSPM, IA64_CS4281_SSPM_ACLEN | 1 << 3);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_JSPT), ==, 0xf0);
    cs4281_writel(qts, IA64_CS4281_BA0_JSPT, 0);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_JSPT), ==, 0xff);

    /* The pins are high: an edge comes only from a change of polarity. */
    cs4281_writel(qts, IA64_CS4281_BA0_HIMR, 0);
    cs4281_writel(qts, IA64_CS4281_BA0_HICR, 3);
    cs4281_writel(qts, IA64_CS4281_BA0_GPIOR, 0x00550000);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_HISR), ==,
                    IA64_CS4281_HISR_INTENA);
    cs4281_writel(qts, IA64_CS4281_BA0_GPIOR, 0x00570000);
    g_assert_true(cs4281_intx(qts));
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_GPIOR), ==, 0x00570001);
    cs4281_writel(qts, IA64_CS4281_BA0_GPIOR, 0x00570001);
    g_assert_true(cs4281_intx(qts));
    cs4281_writel(qts, IA64_CS4281_BA0_GPIOR, 0x00570000);
    g_assert_false(cs4281_intx(qts));
    qtest_quit(qts);
}

/* A loop goes on behind a migration. */
static void test_cs4281_migration(void)
{
    g_autoptr(GError) err = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-cs4281-XXXXXX", &err);
    g_autofree char *file = NULL;
    QTestState *qts = cs4281_start("none");
    uint32_t count;

    g_assert_no_error(err);
    file = g_build_filename(tmpdir, "state", NULL);
    cs4281_codec_write(qts, 0x04, 0x0102);
    cs4281_writel(qts, IA64_CS4281_BA0_IISR, 1U << 31);
    cs4281_start_dma(qts, 0, IA64_CS4281_BUFFER, IA64_CS4281_FRAMES,
                     IA64_CS4281_FCR(0U, 1U), IA64_CS4281_DMR_TR_READ);
    cs4281_step(qts, 10);
    ia64_migrate_to_file(qts, file);
    count = cs4281_readl(qts, IA64_CS4281_BA0_DCC(0));
    qtest_quit(qts);

    qts = qtest_initf("-machine 460gx,audio=on -cpu merced -m 256M "
                      "-audiodev none,id=a0 -global cs4281.audiodev=a0 "
                      "-incoming file:%s", file);
    ia64_wait_migration(qts);
    g_assert_cmphex(cs4281_codec_read(qts, 0x04), ==, 0x0102);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, IA64_CS4281_SLOT, 0, 0x42), ==,
                    0xfe21);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCC(0)), <=, count);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_FSIC(0)) >> 8 & 0x7f,
                    ==, 16);
    count = cs4281_readl(qts, IA64_CS4281_BA0_DCC(0));
    cs4281_step(qts, 5);
    g_assert_cmpuint(count - cs4281_readl(qts, IA64_CS4281_BA0_DCC(0)), >=,
                     239);
    qtest_quit(qts);
    unlink(file);
    rmdir(tmpdir);
}

/* A capture into the controller's own registers fails and masks the channel. */
static void test_cs4281_own_registers(void)
{
    QTestState *qts = cs4281_start("none");
    uint32_t mode;

    cs4281_start_dma(qts, 1, IA64_CS4281_BA0_BASE + IA64_CS4281_BA0_DMR(0),
                     16, IA64_CS4281_FCR(10U, 11U), IA64_CS4281_DMR_TR_WRITE);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(0), IA64_CS4281_DMR_TR_READ);
    mode = cs4281_readl(qts, IA64_CS4281_BA0_DMR(1));
    qtest_clock_step(qts, 100 * SCALE_MS);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCR(1)), ==,
                    IA64_CS4281_DCR_MSK);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DMR(0)), ==,
                    IA64_CS4281_DMR_TR_READ);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DMR(1)), ==, mode);

    /* The same channel records into memory. */
    qtest_memset(qts, IA64_CS4281_BUFFER, 0xee, 68);
    cs4281_writel(qts, IA64_CS4281_BA0_DMR(1), 0);
    cs4281_start_dma(qts, 1, IA64_CS4281_BUFFER, 16,
                     IA64_CS4281_FCR(10U, 11U), IA64_CS4281_DMR_TR_WRITE);
    qtest_clock_step(qts, 100 * SCALE_MS);
    g_assert_cmphex(cs4281_readl(qts, IA64_CS4281_BA0_DCR(1)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BUFFER + 60), ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_CS4281_BUFFER + 64), ==, 0xeeeeeeee);
    qtest_quit(qts);
}

/*
 * OHCI root-hub port resume.  Resume signalling takes 20 ms plus a
 * low-speed EOP and a 3 ms recovery time before the port reports itself
 * resumed; a controller-wide USBRESUME or a port reset ends the suspend
 * without the port-resume status change.  A USB device is attached because
 * a port only suspends while something is connected to it.
 */
/* zx1's USB at 00:01.0, where the HP firmware's POST puts it. */
#define IA64_OHCI_MMIO_BASE     0x80021000ULL
#define IA64_OHCI_CONTROL       0x04U
#define IA64_OHCI_INTR_STATUS   0x0cU
#define IA64_OHCI_RH_PORT_1     0x54U
#define IA64_OHCI_USB_RESUME    0x40U
#define IA64_OHCI_USB_SUSPEND   0xc0U
#define IA64_OHCI_INTR_RHSC     (1U << 6)
#define IA64_OHCI_PORT_CCS      (1U << 0)
#define IA64_OHCI_PORT_PES      (1U << 1)
#define IA64_OHCI_PORT_PSS      (1U << 2)
#define IA64_OHCI_PORT_POCI     (1U << 3)
#define IA64_OHCI_PORT_PRS      (1U << 4)
#define IA64_OHCI_PORT_CSC      (1U << 16)
#define IA64_OHCI_PORT_PSSC     (1U << 18)
#define IA64_OHCI_PORT_PRSC     (1U << 20)
#define IA64_OHCI_RESUME_NS     ((20 * NANOSECONDS_PER_SECOND / 1000) + \
                                 (3 * NANOSECONDS_PER_SECOND / 1500000) + \
                                 (3 * NANOSECONDS_PER_SECOND / 1000))

/*
 * Open the mio's distributed LMMIO from 2 GiB and assign the BARs, as our
 * firmware does before any driver runs.
 */
static void zx1_open_lmmio(QTestState *qts)
{
    ia64_zx1_assign_bars(qts);
}

static uint32_t ohci_port_status(QTestState *qts)
{
    return qtest_readl(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_RH_PORT_1);
}

static void ohci_port_write(QTestState *qts, uint32_t value)
{
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_RH_PORT_1, value);
}

static void ohci_clear_rhsc(QTestState *qts)
{
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_INTR_STATUS,
                 IA64_OHCI_INTR_RHSC);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_INTR_STATUS) &
                    IA64_OHCI_INTR_RHSC, ==, 0);
}

#define IA64_OHCI_COMMAND_STATUS 0x08U
#define IA64_OHCI_INTR_ENABLE   0x10U
#define IA64_OHCI_INTR_MIE      (1U << 31)
#define IA64_OHCI_RH_DESC_A     0x48U
#define IA64_OHCI_RH_STATUS     0x50U
#define IA64_OHCI_STATUS_HCR    (1U << 0)
#define IA64_OHCI_USB_RESET     0x00U
#define IA64_OHCI_USB_OPERATIONAL 0x80U
#define IA64_OHCI_RHA_NPS       (1U << 9)
#define IA64_OHCI_RHA_PSM       (1U << 8)
#define IA64_OHCI_RH_DESC_B     0x4cU
#define IA64_OHCI_RHB_PPCM_PORT_1 (1U << 17)
#define IA64_OHCI_PORT_CLEAR_POWER (1U << 9)
#define IA64_OHCI_PORT_PPS      (1U << 8)
#define IA64_OHCI_RHS_LPS       (1U << 0)
#define IA64_OHCI_RHS_LPSC      (1U << 16)

static uint32_t ohci_intr_status(QTestState *qts)
{
    return qtest_readl(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_INTR_STATUS);
}

/* HostControllerReset ends UsbReset, the state after a hardware reset. */
static void ohci_leave_reset(QTestState *qts)
{
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_COMMAND_STATUS,
                 IA64_OHCI_STATUS_HCR);
}

#define IA64_OHCI_RESET_NS      (10 * NANOSECONDS_PER_SECOND / 1000)
#define IA64_OHCI_FRAME_NS      (NANOSECONDS_PER_SECOND / 1000)

/* "PRSC: This bit is set at the end of the 10-ms port reset signal." */
static void ohci_port_reset(QTestState *qts)
{
    const uint32_t mask = IA64_OHCI_PORT_CCS | IA64_OHCI_PORT_PES |
                          IA64_OHCI_PORT_PSS | IA64_OHCI_PORT_PRS |
                          IA64_OHCI_PORT_PSSC | IA64_OHCI_PORT_PRSC;

    ohci_port_write(qts, IA64_OHCI_PORT_PRS);
    qtest_clock_step(qts, IA64_OHCI_RESET_NS - 1);
    g_assert_cmphex(ohci_port_status(qts) &
                    (IA64_OHCI_PORT_PRS | IA64_OHCI_PORT_PRSC), ==,
                    IA64_OHCI_PORT_PRS);
    ohci_clear_rhsc(qts);
    qtest_clock_step(qts, 1);
    g_assert_cmphex(ohci_port_status(qts) & mask, ==,
                    IA64_OHCI_PORT_CCS | IA64_OHCI_PORT_PES |
                    IA64_OHCI_PORT_PRSC);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_RHSC, ==,
                    IA64_OHCI_INTR_RHSC);
}

static QTestState *ohci_start_suspended_port(void)
{
    /*
     * No "-S": the qtest accelerator never executes guest code, but a
     * stopped VM also freezes QEMU_CLOCK_VIRTUAL, which the resume timer
     * runs on.
     */
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M "
                                 "-device usb-kbd,bus=usb-bus.0");

    zx1_open_lmmio(qts);
    ohci_leave_reset(qts);
    g_assert_cmphex(ohci_port_status(qts) & IA64_OHCI_PORT_CCS, ==,
                    IA64_OHCI_PORT_CCS);
    ohci_port_write(qts, IA64_OHCI_PORT_CSC | IA64_OHCI_PORT_PES);
    g_assert_cmphex(ohci_port_status(qts) & IA64_OHCI_PORT_PES, ==,
                    IA64_OHCI_PORT_PES);

    ohci_port_write(qts, IA64_OHCI_PORT_PSS);
    g_assert_cmphex(ohci_port_status(qts) & IA64_OHCI_PORT_PSS, ==,
                    IA64_OHCI_PORT_PSS);
    ohci_clear_rhsc(qts);
    return qts;
}

static void test_ohci_port_resume(void)
{
    QTestState *qts = ohci_start_suspended_port();
    uint32_t status;

    ohci_port_write(qts, IA64_OHCI_PORT_POCI);
    status = ohci_port_status(qts);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSS, ==, IA64_OHCI_PORT_PSS);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSSC, ==, 0);

    qtest_clock_step(qts, IA64_OHCI_RESUME_NS - 1);
    status = ohci_port_status(qts);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSS, ==, IA64_OHCI_PORT_PSS);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSSC, ==, 0);

    qtest_clock_step(qts, 1);
    status = ohci_port_status(qts);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSS, ==, 0);
    g_assert_cmphex(status & IA64_OHCI_PORT_PES, ==, IA64_OHCI_PORT_PES);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSSC, ==, IA64_OHCI_PORT_PSSC);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_INTR_STATUS) &
                    IA64_OHCI_INTR_RHSC, ==, IA64_OHCI_INTR_RHSC);

    ohci_port_write(qts, IA64_OHCI_PORT_PSSC);
    g_assert_cmphex(ohci_port_status(qts) & IA64_OHCI_PORT_PSSC, ==, 0);
    qtest_quit(qts);
}

/*
 * The root hub reports NoPowerSwitching, so ClearGlobalPower and
 * ClearPortPower leave a connected device connected (OpenHCI 1.0a).
 */
static void test_ohci_no_power_switching(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M -S "
                                 "-device usb-kbd,bus=usb-bus.0");
    const uint32_t up = IA64_OHCI_PORT_CCS | (1U << 8);

    zx1_open_lmmio(qts);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE + 0x48) &
                    (1U << 9), ==, 1U << 9);
    ohci_leave_reset(qts);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + 0x50, 1U << 0);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    ohci_port_write(qts, 1U << 9);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    qtest_quit(qts);
}

/*
 * In UsbReset the controller drives reset signalling on the bus (OpenHCI
 * 1.0a 6.2.2), so an attached device is reported only when it ends: by
 * HostControllerReset after the hardware reset, and by leaving a later
 * UsbReset.  The connect sets ConnectStatusChange and RootHubStatusChange
 * then, after a driver's HCR has cleared the interrupt status.
 */
static void test_ohci_connect_after_reset(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M -S "
                                 "-device usb-kbd,bus=usb-bus.0");
    const uint32_t connected = IA64_OHCI_PORT_CCS | IA64_OHCI_PORT_CSC;

    zx1_open_lmmio(qts);
    g_assert_cmphex(ohci_port_status(qts) & IA64_OHCI_PORT_CCS, ==, 0);
    ohci_leave_reset(qts);
    g_assert_cmphex(ohci_port_status(qts) & connected, ==, connected);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_RHSC, ==,
                    IA64_OHCI_INTR_RHSC);

    ohci_port_write(qts, IA64_OHCI_PORT_CSC);
    ohci_clear_rhsc(qts);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_RESET);
    g_assert_cmphex(ohci_port_status(qts) & connected, ==, 0);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_RHSC, ==, 0);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_OPERATIONAL);
    g_assert_cmphex(ohci_port_status(qts) & connected, ==, connected);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_RHSC, ==,
                    IA64_OHCI_INTR_RHSC);
    qtest_quit(qts);
}

/*
 * HcRhDescriptorA keeps what the firmware or driver wrote across UsbReset
 * (power-on reset values, OpenHCI 1.0a 7.4.1).  With power switching,
 * PortPowerStatus reads the real power state, removing power disconnects
 * the device and applying it connects the device again (7.4.4, PPS).
 */
static void test_ohci_power_switching(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M -S "
                                 "-device usb-kbd,bus=usb-bus.0");
    const uint32_t up = IA64_OHCI_PORT_CCS | IA64_OHCI_PORT_PPS;
    uint32_t desc_a;

    zx1_open_lmmio(qts);
    ohci_leave_reset(qts);
    desc_a = qtest_readl(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_RH_DESC_A);
    ohci_port_write(qts, IA64_OHCI_PORT_CSC);
    ohci_clear_rhsc(qts);

    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_RH_DESC_A,
                 desc_a & ~IA64_OHCI_RHA_NPS);
    g_assert_cmphex(ohci_port_status(qts) & (up | IA64_OHCI_PORT_CSC), ==,
                    IA64_OHCI_PORT_CSC);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_RHSC, ==,
                    IA64_OHCI_INTR_RHSC);
    ohci_port_write(qts, IA64_OHCI_PORT_CSC);
    ohci_clear_rhsc(qts);

    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_RH_STATUS,
                 IA64_OHCI_RHS_LPSC);
    g_assert_cmphex(ohci_port_status(qts) & (up | IA64_OHCI_PORT_CSC), ==,
                    up | IA64_OHCI_PORT_CSC);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_RHSC, ==,
                    IA64_OHCI_INTR_RHSC);
    ohci_port_write(qts, IA64_OHCI_PORT_CSC);
    ohci_clear_rhsc(qts);

    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_RH_STATUS,
                 IA64_OHCI_RHS_LPS);
    g_assert_cmphex(ohci_port_status(qts) & (up | IA64_OHCI_PORT_CSC), ==,
                    IA64_OHCI_PORT_CSC);

    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_RESET);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_OPERATIONAL);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_RH_DESC_A) & IA64_OHCI_RHA_NPS,
                    ==, 0);

    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_RH_DESC_A, desc_a);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    qtest_quit(qts);
}

/*
 * In per-port mode a port whose PortPowerControlMask bit is set is switched
 * by Set/ClearPortPower only; in global mode only Set/ClearGlobalPower
 * switch it (OpenHCI 1.0a 7.4.2, 7.4.4 PPS).  rx2600_231.bin sets PSM and
 * the mask of ports 1-3; OpenVMS then writes the global commands only.
 */
static void test_ohci_power_control_mask(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M -S "
                                 "-device usb-kbd,bus=usb-bus.0");
    const uint32_t up = IA64_OHCI_PORT_CCS | IA64_OHCI_PORT_PPS;
    const uint64_t rh = IA64_OHCI_MMIO_BASE;
    uint32_t desc_a;

    zx1_open_lmmio(qts);
    ohci_leave_reset(qts);
    desc_a = qtest_readl(qts, rh + IA64_OHCI_RH_DESC_A);
    qtest_writel(qts, rh + IA64_OHCI_RH_DESC_B, IA64_OHCI_RHB_PPCM_PORT_1);
    qtest_writel(qts, rh + IA64_OHCI_RH_DESC_A,
                 (desc_a & ~IA64_OHCI_RHA_NPS) | IA64_OHCI_RHA_PSM);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, 0);

    qtest_writel(qts, rh + IA64_OHCI_RH_STATUS, IA64_OHCI_RHS_LPSC);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, 0);
    ohci_port_write(qts, IA64_OHCI_PORT_PPS);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    qtest_writel(qts, rh + IA64_OHCI_RH_STATUS, IA64_OHCI_RHS_LPS);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    ohci_port_write(qts, IA64_OHCI_PORT_CLEAR_POWER);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, 0);

    qtest_writel(qts, rh + IA64_OHCI_RH_DESC_A,
                 desc_a & ~(IA64_OHCI_RHA_NPS | IA64_OHCI_RHA_PSM));
    ohci_port_write(qts, IA64_OHCI_PORT_PPS);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, 0);
    qtest_writel(qts, rh + IA64_OHCI_RH_STATUS, IA64_OHCI_RHS_LPSC);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    ohci_port_write(qts, IA64_OHCI_PORT_CLEAR_POWER);
    g_assert_cmphex(ohci_port_status(qts) & up, ==, up);
    qtest_quit(qts);
}

/*
 * HostControllerReset returns HcInterruptStatus and HcInterruptEnable to
 * their reset values (OpenHCI 1.0a 7.1.3-7.1.5), so a request pending
 * before it must not stay on INTA.  The rx2600 firmware resets the HC with
 * an enabled interrupt pending and hands over to the OS.
 */
static void test_ohci_reset_drops_interrupt(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M -S "
                                 "-device usb-kbd,bus=usb-bus.0");
    const uint8_t s = IA64_ZX1_USB_SLOT;

    zx1_open_lmmio(qts);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, PCI_BASE_ADDRESS_0) &
                    PCI_BASE_ADDRESS_MEM_MASK, ==,
                    (uint32_t)IA64_OHCI_MMIO_BASE);
    ohci_leave_reset(qts);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_RHSC, ==,
                    IA64_OHCI_INTR_RHSC);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_INTR_ENABLE,
                 IA64_OHCI_INTR_MIE | IA64_OHCI_INTR_RHSC);
    g_assert_true(ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(0), 0));

    ohci_leave_reset(qts);
    g_assert_cmphex(ohci_intr_status(qts), ==, 0);
    g_assert_false(ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(0), 0));
    qtest_quit(qts);
}

/* OpenHCI 1.0a 7.1.5: HcInterruptEnable resets to 0, MIE included. */
static void test_ohci_interrupt_enable_reset(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M -S");

    zx1_open_lmmio(qts);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_INTR_ENABLE), ==, 0);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_INTR_ENABLE,
                 IA64_OHCI_INTR_MIE | IA64_OHCI_INTR_RHSC);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_INTR_ENABLE), ==,
                    IA64_OHCI_INTR_MIE | IA64_OHCI_INTR_RHSC);
    ohci_leave_reset(qts);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_INTR_ENABLE), ==, 0);
    qtest_quit(qts);
}

#define IA64_OHCI_HCCA          0x18U
#define IA64_OHCI_CONTROL_PLE   (1U << 2)
#define IA64_OHCI_TEST_HCCA     0x01000000ULL
#define IA64_OHCI_TEST_ED       0x01000100ULL
#define IA64_OHCI_TEST_TD(n)    (0x01000200ULL + (n) * 0x10)
#define IA64_OHCI_TEST_BUF(n)   (0x01000300ULL + (n) * 0x10)
#define IA64_OHCI_ED_H          (1U << 0)
#define IA64_OHCI_ED_C          (1U << 1)

/*
 * The HC makes one transaction attempt on an ED and goes to the next ED
 * (OpenHCI 1.0a 6.4.1.2), and it reads the periodic list once per frame: two
 * keyboard reports for two queued TDs arrive in two frames.
 */
static void test_ohci_periodic_one_td_per_frame(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M");
    int i;

    zx1_open_lmmio(qts);
    ia64_cfg_writew(qts, 0, IA64_ZX1_USB_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    ohci_leave_reset(qts);
    ohci_port_reset(qts);

    /* Address 0, endpoint 1, IN, 8 bytes; the queue ends at TD 2. */
    qtest_writel(qts, IA64_OHCI_TEST_ED, (1 << 7) | (2 << 11) | (8 << 16));
    qtest_writel(qts, IA64_OHCI_TEST_ED + 4, IA64_OHCI_TEST_TD(2));
    qtest_writel(qts, IA64_OHCI_TEST_ED + 8, IA64_OHCI_TEST_TD(0));
    qtest_writel(qts, IA64_OHCI_TEST_ED + 12, 0);
    for (i = 0; i < 2; i++) {
        /* CC not accessed, no delay of the done interrupt, short IN allowed */
        qtest_writel(qts, IA64_OHCI_TEST_TD(i), (0xfU << 28) | (1 << 18));
        qtest_writel(qts, IA64_OHCI_TEST_TD(i) + 4, IA64_OHCI_TEST_BUF(i));
        qtest_writel(qts, IA64_OHCI_TEST_TD(i) + 8, IA64_OHCI_TEST_TD(i + 1));
        qtest_writel(qts, IA64_OHCI_TEST_TD(i) + 12,
                     IA64_OHCI_TEST_BUF(i) + 7);
        qtest_writeq(qts, IA64_OHCI_TEST_BUF(i), UINT64_MAX);
    }
    for (i = 0; i < 32; i++) {
        qtest_writel(qts, IA64_OHCI_TEST_HCCA + i * 4, IA64_OHCI_TEST_ED);
    }

    qtest_qmp_assert_success(qts,
        "{ 'execute': 'input-send-event', 'arguments': { 'events': ["
        "{ 'type': 'key', 'data': { 'down': true,"
        "  'key': { 'type': 'qcode', 'data': 'a' } } },"
        "{ 'type': 'key', 'data': { 'down': false,"
        "  'key': { 'type': 'qcode', 'data': 'a' } } } ] } }");

    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_HCCA,
                 IA64_OHCI_TEST_HCCA);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_OPERATIONAL | IA64_OHCI_CONTROL_PLE);

    /* The TDs take the data toggle from the ED (4.3.1.3.4): DATA0, DATA1. */
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND / 1000);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_ED + 8), ==,
                    IA64_OHCI_TEST_TD(1) | IA64_OHCI_ED_C);
    g_assert_cmphex(qtest_readq(qts, IA64_OHCI_TEST_BUF(0)), ==, 0x040000);
    g_assert_cmphex(qtest_readq(qts, IA64_OHCI_TEST_BUF(1)), ==, UINT64_MAX);

    qtest_clock_step(qts, NANOSECONDS_PER_SECOND / 1000);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_ED + 8), ==,
                    IA64_OHCI_TEST_TD(2));
    g_assert_cmphex(qtest_readq(qts, IA64_OHCI_TEST_BUF(1)), ==, 0);
    qtest_quit(qts);
}

#define IA64_OHCI_CONTROL_HEAD  0x20U
#define IA64_OHCI_CONTROL_CLE   (1U << 4)
#define IA64_OHCI_STATUS_CLF    (1U << 1)
#define IA64_OHCI_INTR_WDH      (1U << 1)

/*
 * A short packet without bufferRounding (OpenHCI 1.0a 4.3.1.3.4, 4.3.1.3.5,
 * 6.4.4.6): DATAUNDERRUN and Halted, but CBP goes past the last byte, the
 * data toggle advances, and the error brings the Done Queue at once although
 * DelayInterrupt is 7.
 */
static void test_ohci_short_packet(void)
{
    /* GET_DESCRIPTOR(device), 13 of its 18 bytes. */
    static const uint8_t setup[8] = { 0x80, 0x06, 0x00, 0x01, 0, 0, 13, 0 };
    /* Setup with DATA0, then IN with DATA1 and R = 0. */
    const uint32_t td[2][4] = {
        { 0xf2e00000U, IA64_OHCI_TEST_BUF(0), IA64_OHCI_TEST_TD(1),
          IA64_OHCI_TEST_BUF(0) + sizeof(setup) - 1 },
        { 0xf3f00000U, IA64_OHCI_TEST_BUF(16), IA64_OHCI_TEST_TD(2),
          IA64_OHCI_TEST_BUF(16) + 511 },
    };
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M");
    const uint64_t hc = IA64_OHCI_MMIO_BASE;
    uint32_t head;
    int i;

    zx1_open_lmmio(qts);
    ia64_cfg_writew(qts, 0, IA64_ZX1_USB_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    ohci_leave_reset(qts);
    ohci_port_reset(qts);

    qtest_memset(qts, IA64_OHCI_TEST_HCCA, 0, 0x100);
    qtest_memwrite(qts, IA64_OHCI_TEST_BUF(0), setup, sizeof(setup));
    for (i = 0; i < 8; i++) {
        qtest_writel(qts, IA64_OHCI_TEST_TD(i / 4) + i % 4 * 4,
                     td[i / 4][i % 4]);
    }
    qtest_writel(qts, IA64_OHCI_TEST_ED, 64 << 16);
    qtest_writel(qts, IA64_OHCI_TEST_ED + 4, IA64_OHCI_TEST_TD(2));
    qtest_writel(qts, IA64_OHCI_TEST_ED + 8, IA64_OHCI_TEST_TD(0));
    qtest_writel(qts, IA64_OHCI_TEST_ED + 12, 0);

    qtest_writel(qts, hc + IA64_OHCI_HCCA, IA64_OHCI_TEST_HCCA);
    qtest_writel(qts, hc + IA64_OHCI_CONTROL_HEAD, IA64_OHCI_TEST_ED);
    qtest_writel(qts, hc + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_OPERATIONAL | IA64_OHCI_CONTROL_CLE);
    qtest_writel(qts, hc + IA64_OHCI_COMMAND_STATUS, IA64_OHCI_STATUS_CLF);

    for (i = 0; i < 20; i++) {
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND / 1000);
        head = qtest_readl(qts, IA64_OHCI_TEST_ED + 8);
        if (head & 1) {
            break;
        }
    }
    g_assert_cmphex(qtest_readb(qts, IA64_OHCI_TEST_BUF(16)), ==, 18);
    /* Halted, carry DATA0, at the TD after the short one. */
    g_assert_cmphex(head, ==, IA64_OHCI_TEST_TD(2) | 1);
    /* CC DATAUNDERRUN, EC 0, toggle 10b; DI and DP as written. */
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_TD(1)), ==, 0x92f00000U);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_TD(1) + 4), ==,
                    IA64_OHCI_TEST_BUF(16) + 13);

    qtest_clock_step(qts, 2 * NANOSECONDS_PER_SECOND / 1000);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_WDH, ==,
                    IA64_OHCI_INTR_WDH);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_HCCA + 0x84) & ~1U, ==,
                    IA64_OHCI_TEST_TD(1));
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_TD(1) + 8), ==,
                    IA64_OHCI_TEST_TD(0));
    qtest_quit(qts);
}

static void test_ohci_controller_resume(void)
{
    QTestState *qts = ohci_start_suspended_port();
    uint32_t status;

    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_SUSPEND);
    ohci_port_write(qts, IA64_OHCI_PORT_POCI);
    qtest_writel(qts, IA64_OHCI_MMIO_BASE + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_RESUME);

    /* USBRESUME ends the suspend without a port status change. */
    status = ohci_port_status(qts);
    g_assert_cmphex(status & IA64_OHCI_PORT_PES, ==, IA64_OHCI_PORT_PES);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSS, ==, 0);
    g_assert_cmphex(status & IA64_OHCI_PORT_PSSC, ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_CONTROL), ==,
                    IA64_OHCI_USB_RESUME);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE +
                                IA64_OHCI_INTR_STATUS) &
                    IA64_OHCI_INTR_RHSC, ==, 0);

    qtest_clock_step(qts, IA64_OHCI_RESUME_NS);
    g_assert_cmphex(ohci_port_status(qts) & IA64_OHCI_PORT_PSSC, ==, 0);
    qtest_quit(qts);
}

static void test_ohci_reset_suspended_port(void)
{
    QTestState *qts = ohci_start_suspended_port();

    ohci_port_write(qts, IA64_OHCI_PORT_POCI);
    /* A reset cancels the pending resume and reports only PRSC. */
    ohci_port_reset(qts);

    qtest_clock_step(qts, IA64_OHCI_RESUME_NS);
    g_assert_cmphex(ohci_port_status(qts) & IA64_OHCI_PORT_PSSC, ==, 0);
    qtest_quit(qts);
}

/* Port power off ends a reset without PRSC (OpenHCI 1.0a 7.4.4, PPS). */
static void test_ohci_port_reset_power_off(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M "
                                 "-device usb-kbd,bus=usb-bus.0");
    const uint64_t hc = IA64_OHCI_MMIO_BASE;
    const uint32_t mask = IA64_OHCI_PORT_CCS | IA64_OHCI_PORT_PES |
                          IA64_OHCI_PORT_PRS | IA64_OHCI_PORT_PRSC;

    zx1_open_lmmio(qts);
    ohci_leave_reset(qts);
    qtest_writel(qts, hc + IA64_OHCI_RH_DESC_A, 0);
    qtest_writel(qts, hc + IA64_OHCI_RH_STATUS, IA64_OHCI_RHS_LPSC);
    ohci_port_write(qts, IA64_OHCI_PORT_PRS);
    g_assert_cmphex(ohci_port_status(qts) & mask, ==,
                    IA64_OHCI_PORT_CCS | IA64_OHCI_PORT_PRS);
    qtest_writel(qts, hc + IA64_OHCI_RH_STATUS, IA64_OHCI_RHS_LPS);
    g_assert_cmphex(ohci_port_status(qts) & mask, ==, 0);
    qtest_clock_step(qts, 2 * IA64_OHCI_RESET_NS);
    g_assert_cmphex(ohci_port_status(qts) & mask, ==, 0);
    qtest_quit(qts);
}

#define IA64_OHCI_INTR_SF       (1U << 2)
#define IA64_OHCI_INTR_RD       (1U << 3)
#define IA64_OHCI_INTR_UE       (1U << 4)
#define IA64_OHCI_INTR_OC       (1U << 30)
#define IA64_OHCI_TEST_ED_N(n)  (0x01001000ULL + (n) * 0x10)

/*
 * No device answers: three errors in a row retire the TD with
 * DEVICENOTRESPONDING and halt the endpoint (OpenHCI 1.0a 4.3.1.3.6.1).
 * SETUP to an endpoint other than 0 is no controller error.  The list is as
 * long as the driver makes it, and bits 3:0 of TailP and HeadP do not count
 * (4.2.3).
 */
static void test_ohci_no_device(void)
{
    enum { EDS = 100 };
    static const struct {
        uint32_t ed;
        uint32_t td;
    } cases[] = {
        { (64 << 16) | 5, 0xf3f00000U },            /* IN, address 5 */
        { (64 << 16) | 5, 0xf2e00000U },            /* SETUP, address 5 */
        { (64 << 16) | (1 << 7), 0xf2e00000U },     /* SETUP, endpoint 1 */
    };
    const uint64_t hc = IA64_OHCI_MMIO_BASE;
    const uint64_t last = IA64_OHCI_TEST_ED_N(EDS - 1);
    int c, i;

    for (c = 0; c < ARRAY_SIZE(cases); c++) {
        QTestState *qts = qtest_init("-machine ia64-vpc -m 256M");

        zx1_open_lmmio(qts);
        ia64_cfg_writew(qts, 0, IA64_ZX1_USB_SLOT, 0, PCI_COMMAND,
                        PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
        ohci_leave_reset(qts);
        ohci_port_reset(qts);
        qtest_memset(qts, IA64_OHCI_TEST_HCCA, 0, 0x100);

        for (i = 0; i < EDS; i++) {
            const uint64_t ed = IA64_OHCI_TEST_ED_N(i);

            qtest_writel(qts, ed, cases[c].ed);
            qtest_writel(qts, ed + 4, IA64_OHCI_TEST_TD(1) | 0xf);
            qtest_writel(qts, ed + 8, IA64_OHCI_TEST_TD(1));
            qtest_writel(qts, ed + 12,
                         ed == last ? 0 : IA64_OHCI_TEST_ED_N(i + 1));
        }
        qtest_writel(qts, last + 8, IA64_OHCI_TEST_TD(0));
        for (i = 0; i < 2; i++) {
            qtest_writel(qts, IA64_OHCI_TEST_TD(i), cases[c].td);
            qtest_writel(qts, IA64_OHCI_TEST_TD(i) + 4, IA64_OHCI_TEST_BUF(0));
            qtest_writel(qts, IA64_OHCI_TEST_TD(i) + 8, IA64_OHCI_TEST_TD(1));
            qtest_writel(qts, IA64_OHCI_TEST_TD(i) + 12,
                         IA64_OHCI_TEST_BUF(0) + 7);
        }

        qtest_writel(qts, hc + IA64_OHCI_HCCA, IA64_OHCI_TEST_HCCA);
        qtest_writel(qts, hc + IA64_OHCI_CONTROL_HEAD, IA64_OHCI_TEST_ED_N(0));
        qtest_writel(qts, hc + IA64_OHCI_CONTROL,
                     IA64_OHCI_USB_OPERATIONAL | IA64_OHCI_CONTROL_CLE);
        qtest_writel(qts, hc + IA64_OHCI_COMMAND_STATUS,
                     IA64_OHCI_STATUS_CLF);

        for (i = 1; i <= 3; i++) {
            qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
            g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_TD(0)), ==,
                            (cases[c].td & ~(0xfU << 28)) | (5U << 28) |
                            (i << 26));
            g_assert_cmphex(qtest_readl(qts, last + 8), ==,
                            i < 3 ? IA64_OHCI_TEST_TD(0) :
                                    IA64_OHCI_TEST_TD(1) | IA64_OHCI_ED_H |
                                    (cases[c].td >> 23 & IA64_OHCI_ED_C));
        }
        qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
        g_assert_cmphex(ohci_intr_status(qts) &
                        (IA64_OHCI_INTR_WDH | IA64_OHCI_INTR_UE), ==,
                        IA64_OHCI_INTR_WDH);
        g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_HCCA + 0x84) & ~1U,
                        ==, IA64_OHCI_TEST_TD(0));
        g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_TD(1)), ==,
                        cases[c].td);
        qtest_quit(qts);
    }
}

#define IA64_OHCI_CONTROL_IE    (1U << 3)
#define IA64_OHCI_CONTROL_IR    (1U << 8)
#define IA64_OHCI_CONTROL_RWC   (1U << 9)
#define IA64_OHCI_STATUS_OCR    (1U << 3)
#define IA64_OHCI_RHS_DRWE      (1U << 15)
#define IA64_OHCI_TEST_ITD(n)   (0x01002000ULL + (n) * 0x20)
#define IA64_OHCI_TEST_PAGE     0x01003000ULL

/* An isochronous TD of @fc + 1 packets of @size bytes. */
static void ohci_put_itd(QTestState *qts, int n, uint16_t frame, int fc,
                         int size)
{
    const uint64_t itd = IA64_OHCI_TEST_ITD(n);
    int i;

    qtest_writel(qts, itd, (0xfU << 28) | (fc << 24) | (7 << 21) | frame);
    qtest_writel(qts, itd + 4, IA64_OHCI_TEST_PAGE);
    qtest_writel(qts, itd + 8, IA64_OHCI_TEST_ITD(n + 1));
    qtest_writel(qts, itd + 12, IA64_OHCI_TEST_PAGE + (fc + 1) * size - 1);
    for (i = 0; i < 8; i++) {
        qtest_writew(qts, itd + 16 + i * 2, 0xe000 | (i * size));
    }
}

/*
 * The rules of isochronous TDs: IsochronousEnable (OpenHCI 1.0a 7.1.2,
 * 6.4.2.1), an expired TD, whose DATAOVERRUN brings the Done Queue at once
 * (4.3.2.3.5.3, 6.4.4.6), no error for an OUT that nobody takes (4.3.2.3.5.1)
 * and zero-length packets (4.3.2.3.2).
 */
static void test_ohci_isochronous(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M");
    const uint64_t hc = IA64_OHCI_MMIO_BASE;
    const uint64_t ed = IA64_OHCI_TEST_ED;
    int i;

    zx1_open_lmmio(qts);
    ia64_cfg_writew(qts, 0, IA64_ZX1_USB_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    ohci_leave_reset(qts);
    ohci_port_reset(qts);
    qtest_memset(qts, IA64_OHCI_TEST_HCCA, 0, 0x100);
    for (i = 0; i < 32; i++) {
        qtest_writel(qts, IA64_OHCI_TEST_HCCA + i * 4, ed);
    }
    qtest_writel(qts, hc + IA64_OHCI_HCCA, IA64_OHCI_TEST_HCCA);

    /* OUT to address 5, where nothing is. */
    qtest_writel(qts, ed, (1 << 15) | (1 << 11) | (1 << 7) | 5);
    qtest_writel(qts, ed + 4, IA64_OHCI_TEST_ITD(3));
    qtest_writel(qts, ed + 8, IA64_OHCI_TEST_ITD(0));
    qtest_writel(qts, ed + 12, 0);
    ohci_put_itd(qts, 0, 0, 0, 16);
    ohci_put_itd(qts, 1, 2, 1, 0);
    ohci_put_itd(qts, 2, 4, 0, 16);

    /* Frames 0 and 1 with the list disabled. */
    qtest_writel(qts, hc + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_OPERATIONAL | IA64_OHCI_CONTROL_PLE);
    qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
    qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
    g_assert_cmphex(qtest_readl(qts, ed + 8), ==, IA64_OHCI_TEST_ITD(0));
    qtest_writel(qts, hc + IA64_OHCI_CONTROL, IA64_OHCI_USB_OPERATIONAL |
                 IA64_OHCI_CONTROL_PLE | IA64_OHCI_CONTROL_IE);

    /* Frame 2: TD 0 is late; the first zero-length packet of TD 1. */
    qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
    g_assert_cmphex(qtest_readl(qts, ed + 8), ==, IA64_OHCI_TEST_ITD(1));
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_ITD(0)) >> 28, ==, 8);
    g_assert_cmphex(qtest_readw(qts, IA64_OHCI_TEST_ITD(0) + 16), ==, 0xe000);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_ITD(1) + 16), ==,
                    0xe0000000U);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_WDH, ==,
                    IA64_OHCI_INTR_WDH);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_HCCA + 0x84) & ~1U, ==,
                    IA64_OHCI_TEST_ITD(0));

    /* Frame 3: the last one.  Frame 4: 16 bytes that nobody takes. */
    qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
    g_assert_cmphex(qtest_readl(qts, ed + 8), ==, IA64_OHCI_TEST_ITD(2));
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_ITD(1)) >> 28, ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_ITD(1) + 16), ==, 0);
    qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
    g_assert_cmphex(qtest_readl(qts, ed + 8), ==, IA64_OHCI_TEST_ITD(3));
    g_assert_cmphex(qtest_readw(qts, IA64_OHCI_TEST_ITD(2) + 16), ==, 0);

    /*
     * Frames 5 and 6 IN: no device; the keyboard, whose interrupt endpoint
     * does not take an isochronous transfer.
     */
    qtest_writel(qts, ed, (1 << 15) | (2 << 11) | (1 << 7) | 5);
    ohci_put_itd(qts, 0, 5, 1, 16);
    qtest_writel(qts, ed + 4, IA64_OHCI_TEST_ITD(1));
    qtest_writel(qts, ed + 8, IA64_OHCI_TEST_ITD(0));
    qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
    g_assert_cmphex(qtest_readw(qts, IA64_OHCI_TEST_ITD(0) + 16), ==, 0x5000);
    qtest_writel(qts, ed, (1 << 15) | (2 << 11) | (1 << 7));
    qtest_clock_step(qts, IA64_OHCI_FRAME_NS);
    g_assert_cmphex(qtest_readw(qts, IA64_OHCI_TEST_ITD(0) + 18), ==, 0x4000);
    g_assert_cmphex(qtest_readl(qts, ed + 8), ==, IA64_OHCI_TEST_ITD(1));
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_TEST_ITD(0)) >> 28, ==, 0);
    qtest_quit(qts);
}

/*
 * HCR leaves IR and RWC (OpenHCI 1.0a 7.1.2).  IR = 1 takes the interrupts
 * from INTA#, and the ownership change goes to the SMI# pin only (6.5,
 * 6.5.8).  OCR and HCR clear themselves (7.1.3).
 */
static void test_ohci_interrupt_routing(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M -S "
                                 "-device usb-kbd,bus=usb-bus.0");
    const uint64_t hc = IA64_OHCI_MMIO_BASE;
    const uint32_t kept = IA64_OHCI_CONTROL_IR | IA64_OHCI_CONTROL_RWC;

    zx1_open_lmmio(qts);
    qtest_writel(qts, hc + IA64_OHCI_CONTROL,
                 IA64_OHCI_USB_SUSPEND | kept | (1U << 10) | 0x3f);
    ohci_leave_reset(qts);
    g_assert_cmphex(qtest_readl(qts, hc + IA64_OHCI_CONTROL), ==,
                    IA64_OHCI_USB_SUSPEND | kept);
    ohci_port_write(qts, IA64_OHCI_PORT_PES);
    qtest_writel(qts, hc + IA64_OHCI_INTR_ENABLE, UINT32_MAX);
    g_assert_cmphex(qtest_readl(qts, hc + IA64_OHCI_INTR_ENABLE), ==,
                    0xc000007fU);
    g_assert_cmphex(ohci_intr_status(qts), ==, IA64_OHCI_INTR_RHSC);
    g_assert_false(ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(0), 0));
    qtest_writel(qts, hc + IA64_OHCI_CONTROL, IA64_OHCI_USB_SUSPEND);
    g_assert_true(ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(0), 0));

    ohci_clear_rhsc(qts);
    qtest_writel(qts, hc + IA64_OHCI_COMMAND_STATUS, IA64_OHCI_STATUS_OCR);
    g_assert_cmphex(qtest_readl(qts, hc + IA64_OHCI_COMMAND_STATUS), ==, 0);
    g_assert_cmphex(ohci_intr_status(qts), ==, IA64_OHCI_INTR_OC);
    g_assert_false(ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(0), 0));
    qtest_quit(qts);
}

/*
 * A connect or disconnect in UsbSuspend is a resume event only with
 * DeviceRemoteWakeupEnable (OpenHCI 1.0a 6.5.4, 7.4.3), and the HC does not
 * clear a bit of HcInterruptStatus (7.1.4).
 */
static void test_ohci_suspend_connect(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc -m 256M");
    const uint64_t hc = IA64_OHCI_MMIO_BASE;
    const uint32_t events = IA64_OHCI_INTR_RHSC | IA64_OHCI_INTR_RD;

    zx1_open_lmmio(qts);
    ia64_cfg_writew(qts, 0, IA64_ZX1_USB_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    ohci_leave_reset(qts);
    qtest_writel(qts, hc + IA64_OHCI_HCCA, IA64_OHCI_TEST_HCCA);
    qtest_writel(qts, hc + IA64_OHCI_CONTROL, IA64_OHCI_USB_OPERATIONAL);
    qtest_clock_step(qts, 2 * IA64_OHCI_FRAME_NS);
    qtest_writel(qts, hc + IA64_OHCI_CONTROL, IA64_OHCI_USB_SUSPEND);
    g_assert_cmphex(ohci_intr_status(qts) & IA64_OHCI_INTR_SF, ==,
                    IA64_OHCI_INTR_SF);
    ohci_clear_rhsc(qts);

    qtest_qmp_assert_success(qts, "{ 'execute': 'device_add', 'arguments': {"
                             " 'driver': 'usb-tablet', 'id': 'tab',"
                             " 'bus': 'usb-bus.0', 'port': '3' } }");
    g_assert_cmphex(ohci_intr_status(qts) & events, ==, IA64_OHCI_INTR_RHSC);
    g_assert_cmphex(qtest_readl(qts, hc + IA64_OHCI_CONTROL), ==,
                    IA64_OHCI_USB_SUSPEND);

    qtest_writel(qts, hc + IA64_OHCI_RH_STATUS, IA64_OHCI_RHS_DRWE);
    ohci_clear_rhsc(qts);
    qtest_qmp_device_del(qts, "tab");
    g_assert_cmphex(ohci_intr_status(qts) & events, ==, events);
    g_assert_cmphex(qtest_readl(qts, hc + IA64_OHCI_CONTROL), ==,
                    IA64_OHCI_USB_RESUME);
    qtest_quit(qts);
}

/*
 * eepro100 CSR windows.  The dword at the Flash CSR spans Flash control
 * (bits 15:0) and EEPROM control (bits 31:16), and the MDI CSR reaches PHY
 * registers 0 to 31, not just 0 to 6.  The NIC is added on a free slot of
 * the Mercury root and given a BAR by hand, because the machine only
 * assigns BARs to the devices it creates itself.
 */
#define IA64_E100_SLOT          8U
#define IA64_E100_CSR_BASE      0x00000000f6000000ULL
#define IA64_E100_SCB_FLASH     12U
#define IA64_E100_SCB_EEPROM    14U
#define IA64_E100_SCB_CTRL_MDI  16U
#define IA64_E100_EEPROM_CS     0x02U
#define IA64_E100_MDI_READY     (1U << 28)
#define IA64_E100_MDI_OP_WRITE  (1U << 26)
#define IA64_E100_MDI_OP_READ   (2U << 26)
#define IA64_E100_MDI_PHY_1     (1U << 21)

#define IA64_E100_FLASH_BASE    0x00000000f6100000ULL
#define IA64_E100_SCB_POINTER   4U
#define IA64_E100_EEPROM_SK     0x01U
#define IA64_E100_EEPROM_DI     0x04U
#define IA64_E100_EEPROM_DO     0x08U

static void e100_eeprom_clock(QTestState *qts, uint64_t csr, uint16_t control)
{
    qtest_writew(qts, csr + IA64_E100_SCB_EEPROM, control);
    qtest_writew(qts, csr + IA64_E100_SCB_EEPROM,
                 control | IA64_E100_EEPROM_SK);
}

/*
 * 93C46/93C66 read: start bit, opcode 10, six or eight address bits, sixteen
 * data bits.
 */
static uint16_t e100_eeprom_read(QTestState *qts, uint64_t csr,
                                 uint8_t address, int address_bits)
{
    static const uint8_t opcode[] = { 1, 1, 0 };
    uint16_t value = 0;
    unsigned int i;
    int bit;

    qtest_writew(qts, csr + IA64_E100_SCB_EEPROM, IA64_E100_EEPROM_CS);
    for (i = 0; i < ARRAY_SIZE(opcode); i++) {
        e100_eeprom_clock(qts, csr, IA64_E100_EEPROM_CS |
                          (opcode[i] ? IA64_E100_EEPROM_DI : 0));
    }
    for (bit = address_bits - 1; bit >= 0; bit--) {
        e100_eeprom_clock(qts, csr, IA64_E100_EEPROM_CS |
                          ((address >> bit) & 1 ? IA64_E100_EEPROM_DI : 0));
    }
    for (i = 0; i < 16; i++) {
        e100_eeprom_clock(qts, csr, IA64_E100_EEPROM_CS);
        value = (value << 1) |
                ((qtest_readw(qts, csr + IA64_E100_SCB_EEPROM) &
                  IA64_E100_EEPROM_DO) ? 1 : 0);
    }
    qtest_writew(qts, csr + IA64_E100_SCB_EEPROM, 0);
    return value;
}

static uint16_t e100_eeprom_read_word(QTestState *qts, uint8_t address)
{
    return e100_eeprom_read(qts, IA64_E100_CSR_BASE, address, 6);
}

static uint16_t e100_mdi_at(QTestState *qts, uint64_t csr, uint32_t op,
                            unsigned int reg, uint16_t data)
{
    uint32_t mdi;

    qtest_writel(qts, csr + IA64_E100_SCB_CTRL_MDI,
                 op | IA64_E100_MDI_PHY_1 | reg << 16 | data);
    mdi = qtest_readl(qts, csr + IA64_E100_SCB_CTRL_MDI);
    g_assert_cmphex(mdi & IA64_E100_MDI_READY, ==, IA64_E100_MDI_READY);
    return mdi & 0xffff;
}

static uint16_t e100_mdi(QTestState *qts, uint32_t op, unsigned int reg,
                         uint16_t data)
{
    return e100_mdi_at(qts, IA64_E100_CSR_BASE, op, reg, data);
}

static void test_eepro100_eeprom_map(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc,backplane=agp -m 256M -S "
                                 "-device i82559c,bus=mercury,addr=8,"
                                 "romfile=,mac=52:54:00:12:34:56");
    uint32_t checksum;
    unsigned int i;

    ia64_zx1_open_lmmio(qts);
    ia64_cfg_writel(qts, IA64_MERCURY_BUS, IA64_E100_SLOT, 0,
                    PCI_BASE_ADDRESS_0, IA64_E100_CSR_BASE);
    ia64_cfg_writew(qts, IA64_MERCURY_BUS, IA64_E100_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);

    /* The MAC occupies words 0 to 2 as little-endian pairs. */
    g_assert_cmphex(e100_eeprom_read_word(qts, 0), ==, 0x5452);
    g_assert_cmphex(e100_eeprom_read_word(qts, 1), ==, 0x1200);
    g_assert_cmphex(e100_eeprom_read_word(qts, 2), ==, 0x5634);

    /* The 82559-family map: compatibility, controller type and PHY id. */
    g_assert_cmphex(e100_eeprom_read_word(qts, 0x03), ==, 0x0203);
    g_assert_cmphex(e100_eeprom_read_word(qts, 0x05), ==, 0x0201);
    g_assert_cmphex(e100_eeprom_read_word(qts, 0x06), ==, 0x4701);

    /*
     * Word 0x0a carries the id flags; boot-disable is set because this
     * adapter was given no option ROM.
     */
    g_assert_cmphex(e100_eeprom_read_word(qts, 0x0a), ==, 0x4880);

    /* Words 0 to 62 plus the stored checksum come to 0xbaba. */
    checksum = 0;
    for (i = 0; i < 64; i++) {
        checksum += e100_eeprom_read_word(qts, i);
    }
    g_assert_cmphex(checksum & 0xffff, ==, 0xbaba);

    /*
     * The Flash aperture is a separate BAR that contains no Flash storage:
     * it reads zero and does not alias the CSR window.
     */
    ia64_cfg_writel(qts, IA64_MERCURY_BUS, IA64_E100_SLOT, 0,
                    PCI_BASE_ADDRESS_2, IA64_E100_FLASH_BASE);
    qtest_writel(qts, IA64_E100_CSR_BASE + IA64_E100_SCB_POINTER,
                 0x12345678);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_CSR_BASE +
                                IA64_E100_SCB_POINTER), ==, 0x12345678);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_FLASH_BASE +
                                IA64_E100_SCB_POINTER), ==, 0);
    qtest_writel(qts, IA64_E100_FLASH_BASE + IA64_E100_SCB_POINTER,
                 UINT32_MAX);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_CSR_BASE +
                                IA64_E100_SCB_POINTER), ==, 0x12345678);
    qtest_quit(qts);
}

/*
 * The zx1 board LAN's EEPROM is the rx2600's 256-word part (capture
 * 2026-10-04, DEV-1): eight address bits, the board's words, erased words
 * elsewhere and the 0xBABA sum.
 */
static void test_eepro100_board_eeprom(void)
{
    static const struct {
        uint8_t word;
        uint16_t value;
    } image[] = {
        { 0x03, 0x0d13 }, { 0x04, 0xffff }, { 0x05, 0x0201 }, { 0x06, 0x4701 },
        { 0x08, 0x0000 }, { 0x0a, 0x4820 }, { 0x0b, 0x1274 }, { 0x0c, 0x103c },
        { 0x0d, 0x007f }, { 0x23, 0x1229 }, { 0x30, 0x0028 }, { 0x40, 0xffff },
        { 0xfe, 0xffff },
    };
    const uint8_t zx1_slot = 3;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S "
                                 "-nic user,model=i82550,"
                                 "mac=52:54:00:12:34:56");
    uint64_t csr;
    uint32_t sum = 0;
    unsigned int i;

    zx1_open_lmmio(qts);
    csr = ia64_cfg_readl(qts, 0, zx1_slot, 0, PCI_BASE_ADDRESS_0) & ~0xfULL;
    g_assert_cmphex(csr, !=, 0);
    ia64_cfg_writew(qts, 0, zx1_slot, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);

    g_assert_cmphex(e100_eeprom_read(qts, csr, 0, 8), ==, 0x5452);
    g_assert_cmphex(e100_eeprom_read(qts, csr, 2, 8), ==, 0x5634);
    for (i = 0; i < ARRAY_SIZE(image); i++) {
        g_assert_cmphex(e100_eeprom_read(qts, csr, image[i].word, 8), ==,
                        image[i].value);
    }
    for (i = 0; i < 256; i++) {
        sum += e100_eeprom_read(qts, csr, i, 8);
    }
    g_assert_cmphex(sum & 0xffff, ==, 0xbaba);
    qtest_quit(qts);
}

/*
 * The zx1 board LAN reads as the rx2600's 82550 (capture 2026-10-03, DEV-1),
 * with the manual's cache line, latency and PMCSR rules; the 460gx 82559
 * keeps Intel's identity and reports the manual's power figures.
 */
static void test_eepro100_board_identity(void)
{
    const uint8_t zx1_slot = 3;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint8_t pm;

    g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0, PCI_VENDOR_ID), ==,
                    0x12298086);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0,
                                   PCI_SUBSYSTEM_VENDOR_ID), ==, 0x1274103c);
    ia64_cfg_writel(qts, 0, zx1_slot, 0, PCI_ROM_ADDRESS, UINT32_MAX);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0, PCI_ROM_ADDRESS), ==,
                    0);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, zx1_slot, 0, PCI_MIN_GNT), ==,
                    0x3808);

    /* The HP POST writes 20h (a 128-byte line), which does not stick. */
    ia64_cfg_writeb(qts, 0, zx1_slot, 0, PCI_CACHE_LINE_SIZE, 0x20);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, zx1_slot, 0, PCI_CACHE_LINE_SIZE),
                    ==, 0);
    ia64_cfg_writeb(qts, 0, zx1_slot, 0, PCI_CACHE_LINE_SIZE, 0x10);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, zx1_slot, 0, PCI_CACHE_LINE_SIZE),
                    ==, 0x10);
    ia64_cfg_writeb(qts, 0, zx1_slot, 0, PCI_LATENCY_TIMER, 0x80);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, zx1_slot, 0, PCI_LATENCY_TIMER),
                    ==, 0x80);

    pm = ia64_cfg_readb(qts, 0, zx1_slot, 0, PCI_CAPABILITY_LIST);
    g_assert_cmphex(pm, ==, 0xdc);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0, pm), ==, 0xfe220001);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL), ==,
                    0x4b004000);
    /* The rx2600's power figures for each Data Select (capture B5). */
    {
        static const uint32_t pm_data[16] = {
            0x4b004000, 0x28004200, 0x28004400, 0x28004600,
            0x4b004800, 0x28004a00, 0x28004c00, 0x28004e00,
            0x00005000, 0x00001200, 0x00001400, 0x00001600,
            0x00001800, 0x00001a00, 0x00001c00, 0x00001e00,
        };
        unsigned int sel;

        for (sel = 0; sel < ARRAY_SIZE(pm_data); sel++) {
            ia64_cfg_writew(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL, sel << 9);
            g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0,
                                           pm + PCI_PM_CTRL), ==,
                            pm_data[sel]);
        }
    }
    ia64_cfg_writew(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL, 3);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL), ==,
                    0x4003);
    ia64_cfg_writew(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL, 0);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL), ==,
                    0x4000);

    /* Past the header, only the PM registers exist. */
    ia64_cfg_writel(qts, 0, zx1_slot, 0, 0x40, UINT32_MAX);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0, 0x40), ==, 0);

    /* A system reset clears Data Select and the latency timer. */
    ia64_cfg_writew(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL, 1 << 9);
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_reset' }");
    g_assert_cmphex(ia64_cfg_readl(qts, 0, zx1_slot, 0, pm + PCI_PM_CTRL), ==,
                    0x4b004000);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, zx1_slot, 0, PCI_LATENCY_TIMER),
                    ==, 0);
    qtest_quit(qts);

    qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_E1000_SLOT, 0,
                                   PCI_SUBSYSTEM_VENDOR_ID), ==, 0x00408086);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, IA64_E1000_SLOT, 0, PCI_MAX_LAT),
                    ==, 0x18);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_E1000_SLOT, 0, 0xdc), ==,
                    0x7e210001);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_E1000_SLOT, 0, 0xe0), ==,
                    0x3a004000);
    qtest_quit(qts);
}

/*
 * The LAN and SCSI controllers predate PCI 2.3: the command register has Memory
 * Write and Invalidate and Parity Error Response, and bits 15:9 are reserved
 * (8255x manual 4.1.3, 53C1030 manual 4.1, 53C895A manual 4.1).
 */
static void check_pci22_command(QTestState *qts, uint8_t bus, uint8_t slot,
                                uint8_t func)
{
    ia64_cfg_writew(qts, bus, slot, func, PCI_COMMAND, 0xffff);
    g_assert_cmphex(ia64_cfg_readw(qts, bus, slot, func, PCI_COMMAND), ==,
                    PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER |
                    PCI_COMMAND_INVALIDATE | PCI_COMMAND_PARITY |
                    PCI_COMMAND_SERR);
    ia64_cfg_writew(qts, bus, slot, func, PCI_COMMAND, 0);
    g_assert_cmphex(ia64_cfg_readw(qts, bus, slot, func, PCI_COMMAND), ==, 0);
}

/*
 * zx1 core I/O as the rx2600 lays it out (capture 2026-10-03, DEV-3, DEV-4):
 * on bus 0 the OHCI at device 1, the CMD649 IDE at 2 and the LAN at 3, and
 * no UHCI, which the board does not have; the SCSI at device 1 of rope 1's
 * bus 0x20, whose INTA reaches the first of rope 1's two lines.
 */
static void test_zx1_bus0_population(void)
{
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    unsigned int slot;

    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_ZX1_USB_SLOT, 0,
                                   PCI_VENDOR_ID), ==, 0x00351033);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_ZX1_IDE_SLOT, 0,
                                   PCI_VENDOR_ID), ==, 0x06491095);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, 3, 0, PCI_VENDOR_ID), ==,
                    0x12298086);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, 3, 0, PCI_INTERRUPT_PIN), ==, 1);
    /* The rx2600's 53C1030 holds the SCSI seat (mpt-seat has the details). */
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT,
                                   0, PCI_VENDOR_ID), ==, 0x00301000);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT,
                                   1, PCI_VENDOR_ID), ==, 0x00301000);
    check_pci22_command(qts, 0, 3, 0);
    check_pci22_command(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 0);
    check_pci22_command(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 1);
    for (slot = 0; slot < PCI_SLOT_MAX; slot++) {
        /* A USB controller with programming interface 00h is a UHCI. */
        if (ia64_cfg_readw(qts, 0, slot, 0, PCI_CLASS_DEVICE) ==
            PCI_CLASS_SERIAL_USB) {
            g_assert_cmphex(ia64_cfg_readb(qts, 0, slot, 0, PCI_CLASS_PROG),
                            !=, 0);
        }
    }
    qtest_quit(qts);

    /* scsi=lsi53c895a keeps the stand-in where images installed on it look. */
    qts = qtest_init("-machine zx1,scsi=lsi53c895a -m 256M -S");
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT,
                                   0, PCI_VENDOR_ID), ==, 0x00121000);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT,
                                   1, PCI_VENDOR_ID), ==, 0xffffffff);
    check_pci22_command(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 0);
    qtest_quit(qts);
}

/*
 * The zx1 OHCI is function 0 of the rx2600's NEC uPD720100A (zx1probe and
 * lspci captures 2026-10-03/10): its identity, header, PM capability and
 * E0h, a 4 KiB BAR whose space past the registers reads 0, and nothing
 * writable past the header but PMCSR.  460gx keeps the Apple OHCI.
 */
static void test_zx1_nec_ohci_identity(void)
{
    const uint8_t s = IA64_ZX1_USB_SLOT;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    uint32_t bar;
    unsigned int slot;
    bool found = false;

    zx1_open_lmmio(qts);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, PCI_VENDOR_ID), ==,
                    0x00351033);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, PCI_REVISION_ID), ==,
                    0x0c031041);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    0x00351033);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, s, 0, PCI_STATUS), ==, 0x0210);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, s, 0, PCI_HEADER_TYPE), ==, 0);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, s, 0, PCI_INTERRUPT_PIN), ==, 1);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, s, 0, PCI_MIN_GNT), ==, 0x2a01);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, s, 0, PCI_CAPABILITY_LIST), ==,
                    0x40);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0x40), ==, 0x7e020001);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0x44), ==, 0);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0xe0), ==, 0xc4303305);

    ia64_cfg_writeb(qts, 0, s, 0, PCI_LATENCY_TIMER, 0x80);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, s, 0, PCI_LATENCY_TIMER), ==,
                    0x80);

    /* PMCSR: the power state and PME_En; PME_Status never sets. */
    ia64_cfg_writel(qts, 0, s, 0, 0x44, UINT32_MAX);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0x44), ==, 0x0103);
    ia64_cfg_writel(qts, 0, s, 0, 0x44, 0);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0x44), ==, 0);
    ia64_cfg_writel(qts, 0, s, 0, 0x50, UINT32_MAX);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0x50), ==, 0);
    ia64_cfg_writel(qts, 0, s, 0, 0xe0, 0);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0xe0), ==, 0xc4303305);

    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE) & 0xff, ==, 0x10);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE + 0x100), ==, 0);
    bar = ia64_cfg_readl(qts, 0, s, 0, PCI_BASE_ADDRESS_0);
    ia64_cfg_writel(qts, 0, s, 0, PCI_BASE_ADDRESS_0, UINT32_MAX);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, PCI_BASE_ADDRESS_0), ==,
                    0xfffff000);
    ia64_cfg_writel(qts, 0, s, 0, PCI_BASE_ADDRESS_0, bar);

    /* A reset leaves D3hot, PME_En and the latency timer behind. */
    ia64_cfg_writel(qts, 0, s, 0, 0x44, 0x0103);
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_reset' }");
    g_assert_cmphex(ia64_cfg_readl(qts, 0, s, 0, 0x44), ==, 0);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, s, 0, PCI_LATENCY_TIMER), ==, 0);
    zx1_open_lmmio(qts);
    g_assert_cmphex(qtest_readl(qts, IA64_OHCI_MMIO_BASE) & 0xff, ==, 0x10);
    qtest_quit(qts);

    qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    for (slot = 0; slot < PCI_SLOT_MAX; slot++) {
        if (ia64_cfg_readw(qts, 0, slot, 0, PCI_CLASS_DEVICE) ==
            PCI_CLASS_SERIAL_USB &&
            ia64_cfg_readb(qts, 0, slot, 0, PCI_CLASS_PROG) == 0x10) {
            g_assert_cmphex(ia64_cfg_readl(qts, 0, slot, 0, PCI_VENDOR_ID),
                            ==, 0x003f106b);
            found = true;
        }
    }
    g_assert_true(found);
    qtest_quit(qts);
}

/*
 * Unmask an input of the I/O SAPIC at @sapic as a level route with @vector,
 * so that "info pic" lists it with its level.
 */
static void ioa_sapic_route(QTestState *qts, uint64_t sapic, unsigned int pin,
                            uint8_t vector)
{
    qtest_writel(qts, sapic, IA64_IOSAPIC_RTE_BASE + pin * 2 + 1);
    qtest_writel(qts, sapic + IA64_IOSAPIC_IOWIN, 0);
    qtest_writel(qts, sapic, IA64_IOSAPIC_RTE_BASE + pin * 2);
    qtest_writel(qts, sapic + IA64_IOSAPIC_IOWIN,
                 vector | IA64_IOSAPIC_RTE_LEVEL);
}

/* Whether "info pic" shows the input routed to @vector asserted. */
static bool pic_vector_asserted(QTestState *qts, uint8_t vector)
{
    g_autofree char *pic = qtest_hmp(qts, "info pic");
    g_autofree char *needle = g_strdup_printf("vec=0x%02x ", vector);
    const char *line = strstr(pic, needle);
    const char *end;

    if (line == NULL) {
        return false;
    }
    end = strchr(line, '\n');
    return g_strstr_len(line, end != NULL ? end - line : -1,
                        "level=1") != NULL;
}

/* An 82550 at @bus:@slot raises INTA through its software interrupt. */
static void e100_raise_intx(QTestState *qts, uint8_t bus, uint8_t slot,
                            uint64_t bar)
{
    ia64_cfg_writel(qts, bus, slot, 0, PCI_BASE_ADDRESS_0, bar);
    ia64_cfg_writew(qts, bus, slot, 0, PCI_COMMAND, PCI_COMMAND_MEMORY);
    qtest_writeb(qts, bar + 3, 0x02);
}

/*
 * The mio routes the processor's I/O ports to the ropes (mio ERS 2.4.1,
 * 3.2.3.4 to 3.2.3.7): nothing until IOS_DIST_BASE enables the range, then
 * 8 KiB a rope by port bits 15:13, the directed range before that, and the
 * VGA ports to VGA_ROUTE's rope before both.  A port no rope takes reads all
 * ones.  The AGP ioa is a double-wide rope 4, so rope 5's share reaches it.
 */
static uint8_t zx1_port_readb(QTestState *qts, uint16_t port)
{
    return qtest_readb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port));
}

static void zx1_port_writeb(QTestState *qts, uint16_t port, uint8_t value)
{
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port),
                 value);
}

static void test_zx1_mio_io_routing(void)
{
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    const uint64_t dir_route = IA64_SBA_CSR_BASE + 0x3d0;
    const uint64_t vga_route = IA64_SBA_CSR_BASE + 0x3b0;
    const uint8_t ide = IA64_ZX1_IDE_SLOT;
    uint32_t vga_io;

    /* The IDE's bus-master command register: bits 0 and 3 are storage. */
    ia64_cfg_writel(qts, 0, ide, 0, PCI_BASE_ADDRESS_4,
                    0x1110 | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, ide, 0, PCI_COMMAND, PCI_COMMAND_IO);
    zx1_port_writeb(qts, 0x1110, 0x08);
    g_assert_cmphex(zx1_port_readb(qts, 0x1110), ==, 0xff);

    ia64_zx1_assign_bars(qts);
    ia64_cfg_writel(qts, 0, ide, 0, PCI_BASE_ADDRESS_4,
                    0x1110 | PCI_BASE_ADDRESS_SPACE_IO);
    zx1_port_writeb(qts, 0x1110, 0x08);
    g_assert_cmphex(zx1_port_readb(qts, 0x1110), ==, 0x08);

    /* Rope 1's share (its SCSI has 2000h-21FFh) does not reach rope 0... */
    ia64_cfg_writel(qts, 0, ide, 0, PCI_BASE_ADDRESS_4,
                    0x2e10 | PCI_BASE_ADDRESS_SPACE_IO);
    g_assert_cmphex(zx1_port_readb(qts, 0x2e10), ==, 0xff);
    /* ...and the directed range takes 3000h-3FFFh where its route says. */
    ia64_cfg_writel(qts, 0, ide, 0, PCI_BASE_ADDRESS_4,
                    0x3110 | PCI_BASE_ADDRESS_SPACE_IO);
    g_assert_cmphex(zx1_port_readb(qts, 0x3110), ==, 0xff);
    qtest_writeq(qts, dir_route, 0);
    g_assert_cmphex(zx1_port_readb(qts, 0x3110), ==, 0x08);

    /* The display's misc output register, then without VGA routing. */
    g_assert_cmphex(zx1_port_readb(qts, 0x3cc), !=, 0xff);
    qtest_writeq(qts, vga_route, 0);
    g_assert_cmphex(zx1_port_readb(qts, 0x3cc), ==, 0xff);

    /* The display's I/O BAR in rope 5's share answers on rope 4's bus. */
    vga_io = 0xa000;
    ia64_cfg_writel(qts, IA64_MERCURY_BUS, IA64_ZX1_PCIX_VGA_SLOT, 0,
                    PCI_BASE_ADDRESS_1, vga_io | PCI_BASE_ADDRESS_SPACE_IO);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_MERCURY_BUS,
                                   IA64_ZX1_PCIX_VGA_SLOT, 0,
                                   PCI_BASE_ADDRESS_1) & ~3U, ==, vga_io);
    zx1_port_writeb(qts, vga_io, 0x5c);
    g_assert_cmphex(zx1_port_readb(qts, vga_io), ==, 0x5c);
    qtest_quit(qts);
}

/*
 * Each root's INTx, and the SCI, reach the I/O SAPIC of the root's own ioa,
 * which our firmware publishes at CSR + 0x800 (ioa ERS 11.2): rope 0's
 * board LAN on input 4, a card at device 2 of rope 1 on input 2, the PCI-X
 * riser's slot on rope 4 on input 0, slot 2 of the PCI/AGP riser on rope 3's
 * input 0, the SCI on input 9 of rope 1's.
 */
static void test_zx1_ioa_intx_routing(void)
{
    const uint64_t window = IA64_ZX1_ROPE_WINDOW_BASE;
    uint32_t regs;
    QTestState *qts = qtest_init("-machine zx1,vga=none -m 256M -S "
                                 "-device i82550,bus=rope1,addr=2.0 "
                                 "-device i82550,bus=rope4,addr=1.0");

    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, window | 1);
    ia64_zx1_open_lmmio(qts);
    ioa_sapic_route(qts, window + 0x800, 4, 0x50);
    ioa_sapic_route(qts, window + 0x2000 + 0x800, 2, 0x51);
    ioa_sapic_route(qts, IA64_LBA_CSR_BASE + 0x800, 0, 0x52);
    ioa_sapic_route(qts, window + 0x2000 + 0x800, 9, 0x53);
    g_assert_false(pic_vector_asserted(qts, 0x50));
    g_assert_false(pic_vector_asserted(qts, 0x51));
    g_assert_false(pic_vector_asserted(qts, 0x52));

    e100_raise_intx(qts, 0, 3, 0xef900000);
    g_assert_true(pic_vector_asserted(qts, 0x50));
    e100_raise_intx(qts, IA64_ZX1_ROPE1_BUS, 2, 0xef500000);
    g_assert_true(pic_vector_asserted(qts, 0x51));
    e100_raise_intx(qts, IA64_MERCURY_BUS, 1, 0xfd000000);
    g_assert_true(pic_vector_asserted(qts, 0x52));

    /*
     * With TMR_EN set, the timer's bit 31 raises no SCI.  -S stops the
     * virtual clock's timers, so the enable write samples the status.
     */
    qtest_clock_step(qts, 601 * 1000LL * 1000 * 1000);
    g_assert_cmphex(qtest_readl(qts, IA64_PDH_ACPI_PM_BASE +
                                     IA64_PDH_ACPI_PM_TMR), >=, 0x80000000);
    qtest_writew(qts, IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_EVT + 2,
                 0x0001);
    g_assert_false(pic_vector_asserted(qts, 0x53));

    /* The power button's status raises the SCI once PWRBTN_EN is set. */
    qtest_writew(qts, IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_EVT + 2,
                 0x0100);
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_powerdown' }");
    g_assert_true(pic_vector_asserted(qts, 0x53));
    qtest_quit(qts);

    /* Slot 2 takes the display only: the RV100's software interrupt. */
    qts = qtest_init("-machine zx1,backplane=agp,vga=rv100 -m 256M -S");
    ia64_zx1_assign_bars(qts);
    regs = ia64_cfg_readl(qts, IA64_ZX1_ROPE3_BUS, IA64_ZX1_PCIX_VGA_SLOT, 0,
                          PCI_BASE_ADDRESS_2) & ~0xfU;
    g_assert_cmphex(regs, !=, 0);
    qtest_writel(qts, regs + 0x40, 1U << 25);   /* GEN_INT_CNTL */
    g_assert_false(ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(3), 0));
    qtest_writel(qts, regs + 0x44, 1U << 26);   /* GEN_INT_STATUS */
    g_assert_true(ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(3), 0));
    qtest_quit(qts);
}

/*
 * scsi=lsi53c1030 seats the rx2600's controller at 20:01: both functions,
 * INTA and INTB on rope 1's two lines, and BARs and ROM BARs (decode off)
 * where the HP firmware puts them in rope 1's window.  Function 1's port is
 * the model's (IA64_ZX1_SCSI_FN1_IO_BASE).
 */
static void test_zx1_mpt_seat(void)
{
    static const struct {
        uint32_t io;
        uint32_t mem0;
        uint32_t mem1;
        uint32_t rom;
    } bars[] = {
        { IA64_ZX1_SCSI_IO_BASE, IA64_ZX1_MPT_FN0_MEM0_BASE,
          IA64_ZX1_MPT_FN0_MEM1_BASE, IA64_ZX1_MPT_FN0_ROM_BASE },
        { IA64_ZX1_SCSI_FN1_IO_BASE, IA64_ZX1_MPT_FN1_MEM0_BASE,
          IA64_ZX1_MPT_FN1_MEM1_BASE, IA64_ZX1_MPT_FN1_ROM_BASE },
    };
    QTestState *qts = qtest_init("-machine zx1,scsi=lsi53c1030 -m 256M -S");
    uint8_t fn;

    ia64_zx1_assign_bars(qts);
    for (fn = 0; fn < 2; fn++) {
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_VENDOR_ID), ==, 0x00301000);
        g_assert_cmphex(ia64_cfg_readb(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_HEADER_TYPE), ==, 0x80);
        g_assert_cmphex(ia64_cfg_readb(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_INTERRUPT_PIN), ==, fn + 1);
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_BASE_ADDRESS_0), ==,
                        bars[fn].io | PCI_BASE_ADDRESS_SPACE_IO);
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_BASE_ADDRESS_1), ==,
                        bars[fn].mem0 | PCI_BASE_ADDRESS_MEM_TYPE_64);
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_BASE_ADDRESS_2), ==, 0);
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_BASE_ADDRESS_3), ==,
                        bars[fn].mem1 | PCI_BASE_ADDRESS_MEM_TYPE_64);
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_ROM_ADDRESS), ==, bars[fn].rom);
        g_assert_cmphex(bars[fn].rom - IA64_ZX1_ROPE1_MMIO_BASE, <,
                        IA64_ZX1_ROPE1_MMIO_SIZE);
        g_assert_cmphex(ia64_cfg_readw(qts, IA64_ZX1_SCSI_BUS,
                                       IA64_ZX1_SCSI_SLOT, fn,
                                       PCI_COMMAND) & 0x7, ==, 0x7);
    }
    qtest_quit(qts);
}

static void test_eepro100_csr_windows(void)
{
    QTestState *qts = qtest_init("-machine ia64-vpc,backplane=agp -m 256M -S "
                                 "-device i82559c,bus=mercury,addr=8,"
                                 "romfile=,id=nic0");
    uint32_t mdi;

    ia64_zx1_open_lmmio(qts);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_MERCURY_BUS, IA64_E100_SLOT, 0, 0),
                    ==, 0x12298086);
    ia64_cfg_writel(qts, IA64_MERCURY_BUS, IA64_E100_SLOT, 0,
                    PCI_BASE_ADDRESS_0, IA64_E100_CSR_BASE);
    ia64_cfg_writew(qts, IA64_MERCURY_BUS, IA64_E100_SLOT, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);

    qtest_writew(qts, IA64_E100_CSR_BASE + IA64_E100_SCB_EEPROM,
                 IA64_E100_EEPROM_CS);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_CSR_BASE +
                                IA64_E100_SCB_EEPROM) &
                    IA64_E100_EEPROM_CS, ==, IA64_E100_EEPROM_CS);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_CSR_BASE +
                                IA64_E100_SCB_FLASH) >> 16, ==,
                    qtest_readw(qts, IA64_E100_CSR_BASE +
                                IA64_E100_SCB_EEPROM));
    g_assert_cmphex(qtest_readl(qts, IA64_E100_CSR_BASE +
                                IA64_E100_SCB_FLASH) & 0xffff, ==, 0);

    /* A dword write takes EEPROM control from the same half. */
    qtest_writel(qts, IA64_E100_CSR_BASE + IA64_E100_SCB_FLASH, 0);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_CSR_BASE +
                                IA64_E100_SCB_EEPROM) &
                    IA64_E100_EEPROM_CS, ==, 0);

    /* PHY register 18 holds a non-zero reset default. */
    qtest_writel(qts, IA64_E100_CSR_BASE + IA64_E100_SCB_CTRL_MDI,
                 IA64_E100_MDI_OP_READ | IA64_E100_MDI_PHY_1 | (18U << 16));
    mdi = qtest_readl(qts, IA64_E100_CSR_BASE + IA64_E100_SCB_CTRL_MDI);
    g_assert_cmphex(mdi & IA64_E100_MDI_READY, ==, IA64_E100_MDI_READY);
    g_assert_cmphex(mdi & 0xffff, ==, 0x0001);

    /*
     * Register 16 bits 1:0 give the negotiated speed and duplex, and none
     * without a link; a write of auto-negotiation enable and restart reads
     * back without the self-clearing restart bit.
     */
    g_assert_cmphex(e100_mdi(qts, IA64_E100_MDI_OP_READ, 16, 0), ==, 0x0003);
    qtest_qmp_assert_success(qts, "{'execute': 'set_link', 'arguments':"
                             " {'name': 'nic0', 'up': false}}");
    g_assert_cmphex(e100_mdi(qts, IA64_E100_MDI_OP_READ, 16, 0), ==, 0);
    g_assert_cmphex(e100_mdi(qts, IA64_E100_MDI_OP_READ, 1, 0), ==, 0x7809);
    g_assert_cmphex(e100_mdi(qts, IA64_E100_MDI_OP_READ, 0, 0), ==, 0x3000);
    e100_mdi(qts, IA64_E100_MDI_OP_WRITE, 0, 0x1200);
    g_assert_cmphex(e100_mdi(qts, IA64_E100_MDI_OP_READ, 0, 0), ==, 0x1000);

    qtest_quit(qts);
}

static void test_mercury_config_dispatch(void)
{
    QTestState *qts = qtest_init("-machine zx1,backplane=agp,vga=rage128gl "
                                 "-m 256M -S");

    /* PCI0 still enumerates: the OHCI at slot 1, nothing at slot 31. */
    g_assert_cmphex(ia64_cfg_readw(qts, 0, IA64_ZX1_USB_SLOT, 0,
                                   PCI_VENDOR_ID), ==, PCI_VENDOR_ID_NEC);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, 31, 0, PCI_VENDOR_ID), ==, 0xffff);
    /*
     * The AGP graphics master (ATI, vendor 0x1002) lives at slot 0 of the
     * Mercury bus: the AGP ioa's pair reaches the root bus where the device
     * actually is (not PCI0).
     */
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_MERCURY_BUS,
                                   IA64_MERCURY_VGA_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x1002);
    /* PCI0 slot 5 (the old graphics slot) is now empty on zx1. */
    g_assert_cmphex(ia64_cfg_readl(qts, 0, 5, 0, 0), ==, 0xffffffffu);
    /* An empty slot on the Mercury bus reads as open bus. */
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_MERCURY_BUS, 1, 0, 0), ==,
                    0xffffffffu);
    qtest_quit(qts);
}

/*
 * Real 460GX layout: low DRAM is a single contiguous run from 0 up to the
 * variable gap (IA64_460GX_LOW_RAM_END, 3.25 GiB: the AGP aperture, then the
 * PCI windows); only RAM displaced by the gap spills above 4 GiB.  There is
 * no sub-4 GiB DRAM island and no hole at 2 GiB (the IOSAPIC no longer parks
 * there).  Probe where DRAM actually lands for both the below-gap and
 * above-4 GiB cases.  The -m values reserve a large address space but qtest
 * only touches a couple of pages, so RSS stays tiny.  Keep in lockstep with
 * ia64_vpc_map_ram() / fw_init_guest_high_ram_ranges().
 */
#define IA64_RAM_AT_2GIB             0x0000000080000000ULL /* was the hole */
#define IA64_HIGH_RAM_BELOW_PCI_BASE 0x0000000080200000ULL
#define IA64_HIGH_RAM_ABOVE_4G_BASE  0x0000000100000000ULL

static void test_ram_high_remap(void)
{
    const uint64_t magic = 0x0123456789abcdefULL;
    const uint64_t high_end = IA64_HIGH_RAM_ABOVE_4G_BASE + 768 * MiB;

    /*
     * 2304 MiB fits entirely below the aperture, so DRAM is contiguous across
     * the old 2 GiB seam (both 0x80000000 and 0x80200000 are ordinary backed
     * RAM now) and nothing lands above 4 GiB.
     */
    QTestState *qts = qtest_init("-machine 460gx -m 2304M -S");

    qtest_writeq(qts, IA64_RAM_AT_2GIB, magic);
    g_assert_cmphex(qtest_readq(qts, IA64_RAM_AT_2GIB), ==, magic);
    qtest_writeq(qts, IA64_HIGH_RAM_BELOW_PCI_BASE, magic);
    g_assert_cmphex(qtest_readq(qts, IA64_HIGH_RAM_BELOW_PCI_BASE), ==, magic);
    /* No DRAM above 4 GiB at this size. */
    qtest_writeq(qts, IA64_HIGH_RAM_ABOVE_4G_BASE, magic);
    g_assert_cmphex(qtest_readq(qts, IA64_HIGH_RAM_ABOVE_4G_BASE), !=, magic);
    qtest_quit(qts);

    /*
     * 4096 MiB exceeds the band: DRAM is contiguous up to the gap AND the
     * displaced 768 MiB are remapped above 4 GiB.  The gap holds no DRAM.
     */
    qts = qtest_init("-machine 460gx -m 4096M -S");
    qtest_writeq(qts, IA64_HIGH_RAM_BELOW_PCI_BASE, magic);
    g_assert_cmphex(qtest_readq(qts, IA64_HIGH_RAM_BELOW_PCI_BASE), ==, magic);
    qtest_writeq(qts, IA64_460GX_LOW_RAM_END - 8, magic);
    g_assert_cmphex(qtest_readq(qts, IA64_460GX_LOW_RAM_END - 8), ==, magic);
    qtest_writeq(qts, IA64_460GX_LOW_RAM_END, magic);
    g_assert_cmphex(qtest_readq(qts, IA64_460GX_LOW_RAM_END), !=, magic);
    qtest_writeq(qts, IA64_HIGH_RAM_ABOVE_4G_BASE, magic);
    g_assert_cmphex(qtest_readq(qts, IA64_HIGH_RAM_ABOVE_4G_BASE), ==, magic);
    qtest_writeq(qts, high_end - 8, magic);
    g_assert_cmphex(qtest_readq(qts, high_end - 8), ==, magic);
    qtest_writeq(qts, high_end, magic);
    g_assert_cmphex(qtest_readq(qts, high_end), !=, magic);
    qtest_quit(qts);
}

/*
 * The zx1 mio's fixed DRAM map (mio ERS 2.1): Memory0 from 0 to 1 GiB, no
 * DRAM in the I/O virtual region [1, 2) GiB or in LMMIO up to 4 GiB, then
 * Memory1 (3 GiB at 0x40_4000_0000) before Memory2 at 4 GiB.  The 460gx
 * machine at the same size keeps DRAM contiguous across 1 GiB, a
 * differential guard.  Keep in lockstep with longspeak_map_low_ram(),
 * probe_ram_zx1() and fw_init_guest_high_ram_ranges().
 */
#define IA64_ZX1_MEMORY0_LAST  (IA64_ZX1_MEMORY0_END - 8)
#define IA64_ZX1_MEMORY1_LAST  (IA64_ZX1_MEMORY1_BASE + IA64_ZX1_MEMORY1_SIZE - 8)

static void ram_expect(QTestState *qts, uint64_t addr, bool backed)
{
    const uint64_t magic = 0x0123456789abcdefULL;

    qtest_writeq(qts, addr, magic);
    if (backed) {
        g_assert_cmphex(qtest_readq(qts, addr), ==, magic);
    } else {
        g_assert_cmphex(qtest_readq(qts, addr), !=, magic);
    }
}

static void test_ram_map_zx1(void)
{
    QTestState *qts;

    /* 2 GiB: 1 GiB in Memory0 and 1 GiB at the start of Memory1. */
    qts = qtest_init("-machine zx1 -m 2048M -S");
    ram_expect(qts, IA64_ZX1_MEMORY0_LAST, true);
    ram_expect(qts, IA64_SBA_IOVA_BASE, false);
    ram_expect(qts, IA64_RAM_AT_2GIB, false);
    ram_expect(qts, IA64_ZX1_MEMORY1_BASE, true);
    ram_expect(qts, IA64_ZX1_MEMORY1_BASE + 0x40000000ULL - 8, true);
    ram_expect(qts, IA64_ZX1_MEMORY1_BASE + 0x40000000ULL, false);
    ram_expect(qts, IA64_HIGH_RAM_ABOVE_4G_BASE, false);
    qtest_quit(qts);

    /* 6 GiB: Memory1 full, then 2 GiB of Memory2 at 4 GiB. */
    qts = qtest_init("-machine zx1 -m 6144M -S");
    ram_expect(qts, IA64_ZX1_MEMORY0_LAST, true);
    ram_expect(qts, IA64_SBA_IOVA_BASE, false);
    ram_expect(qts, IA64_HIGH_RAM_BELOW_PCI_BASE, false);
    ram_expect(qts, IA64_ZX1_MEMORY1_LAST, true);
    ram_expect(qts, IA64_HIGH_RAM_ABOVE_4G_BASE, true);
    ram_expect(qts, IA64_HIGH_RAM_ABOVE_4G_BASE + 0x80000000ULL - 8, true);
    ram_expect(qts, IA64_HIGH_RAM_ABOVE_4G_BASE + 0x80000000ULL, false);
    qtest_quit(qts);

    /* 460gx at 2 GiB: contiguous DRAM across 1 GiB. */
    qts = qtest_init("-machine 460gx -m 2048M -S");
    ram_expect(qts, IA64_SBA_IOVA_BASE, true);
    ram_expect(qts, IA64_ZX1_MEMORY1_BASE, false);
    qtest_quit(qts);
}

static void assert_cpu_model_type(const char *cpu_arg, const char *expect_type)
{
    g_autofree char *args = g_strdup_printf("-cpu %s", cpu_arg);
    QTestState *qts = ia64_vpc_start(args);
    g_autoptr(QDict) cpus_resp = NULL;
    QList *cpus;
    QListEntry *entry;
    const char *qom_path = NULL;

    cpus_resp = qtest_qmp(qts, "{'execute':'query-cpus-fast'}");
    g_assert(qdict_haskey(cpus_resp, "return"));
    cpus = qdict_get_qlist(cpus_resp, "return");
    g_assert_cmpuint(qlist_size(cpus), ==, 1);
    QLIST_FOREACH_ENTRY(cpus, entry) {
        qom_path = qdict_get_str(qobject_to(QDict, qlist_entry_obj(entry)),
                                 "qom-path");
        break;
    }
    g_assert_nonnull(qom_path);

    {
        g_autoptr(QDict) type_resp = qtest_qmp(qts,
            "{'execute':'qom-get','arguments':"
            "{'path':%s,'property':'type'}}", qom_path);
        g_assert(qdict_haskey(type_resp, "return"));
        g_assert_cmpstr(qdict_get_str(type_resp, "return"), ==, expect_type);
    }
    qtest_quit(qts);
}

/*
 * The geographic id PAL hands SAL in GR33 at SALE_ENTRY, from which the
 * firmware derives the processor's LID: the board's own table, read back
 * through QOM.
 */
static uint32_t assert_geographic_id(QTestState *qts, int64_t cpu_index)
{
    g_autoptr(QDict) cpus_resp = qtest_qmp(qts,
                                           "{'execute':'query-cpus-fast'}");
    QList *cpus;
    QListEntry *entry;
    g_autofree char *qom_path = NULL;

    g_assert(qdict_haskey(cpus_resp, "return"));
    cpus = qdict_get_qlist(cpus_resp, "return");
    QLIST_FOREACH_ENTRY(cpus, entry) {
        QDict *cpu = qobject_to(QDict, qlist_entry_obj(entry));

        if (qdict_get_int(cpu, "cpu-index") == cpu_index) {
            qom_path = g_strdup(qdict_get_str(cpu, "qom-path"));
            break;
        }
    }
    g_assert_nonnull(qom_path);

    {
        g_autoptr(QDict) resp = qtest_qmp(qts,
            "{'execute':'qom-get','arguments':"
            "{'path':%s,'property':'geographic-id'}}", qom_path);

        g_assert(qdict_haskey(resp, "return"));
        return qdict_get_int(resp, "return");
    }
}

/*
 * PAL_PLATFORM_ADDR names the top 64 MB of the processor's architectural
 * physical address space as the I/O port block -- FFF_FC00_0000 on Merced's
 * 44 bits, 3_FFFF_FC00_0000 on Itanium 2's 50 -- and the vendor zx1 firmware
 * sets the Itanium 2 one and then uses it.  The machine answers there as well
 * as at IA64_PCI_IO_BASE, which is what the project firmware publishes.
 */
#define IA64_IO_BLOCK_ITANIUM2 0x0003fffffc000000ULL

static void test_io_block_window(void)
{
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");
    const uint64_t index = ia64_sparse_io_offset(0x3ce);
    const uint64_t data = ia64_sparse_io_offset(0x3cf);

    /* Our POST gives the display its decode and routes the ports to it. */
    ia64_zx1_assign_bars(qts);
    /*
     * The VGA graphics controller's bit mask (index 8) is a plain 8-bit
     * register: write it through one window.
     */
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + index, 0x08);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + data, 0x5a);

    /* The architected I/O block reaches the same ports. */
    qtest_writeb(qts, IA64_IO_BLOCK_ITANIUM2 + index, 0x08);
    g_assert_cmphex(qtest_readb(qts, IA64_IO_BLOCK_ITANIUM2 + data), ==, 0x5a);

    qtest_writeb(qts, IA64_IO_BLOCK_ITANIUM2 + index, 0x08);
    qtest_writeb(qts, IA64_IO_BLOCK_ITANIUM2 + data, 0xa5);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + index, 0x08);
    g_assert_cmphex(qtest_readb(qts, IA64_LEGACY_IO_BASE + data), ==, 0xa5);
    qtest_quit(qts);

    /*
     * A Merced board's I/O block is IA64_PCI_IO_BASE itself, so there is no
     * second window: the Itanium 2 address decodes nothing.
     */
    qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + index, 0x08);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + data, 0x5a);
    /* Nothing decodes there, so a write through it reaches no port. */
    qtest_writeb(qts, IA64_IO_BLOCK_ITANIUM2 + index, 0x08);
    qtest_writeb(qts, IA64_IO_BLOCK_ITANIUM2 + data, 0xa5);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + index, 0x08);
    g_assert_cmphex(qtest_readb(qts, IA64_LEGACY_IO_BASE + data), ==, 0x5a);
    qtest_quit(qts);
}

static void test_cpu_geographic_ids(void)
{
    QTestState *qts;
    unsigned i;
    /*
     * longspeak: (bus agent << 1) | core, the two sockets first, the
     * agents 0 and 3 as on the rx2600 (capture 2026-10-10, CPU-18), then
     * their second cores (mx2), then two more modules.
     */
    static const uint32_t zx1_ids[] = { 0, 6, 1, 7, 2, 4, 3, 5 };
    /* The i2000/SDV is a two-socket board: its processors are 0 and 3. */
    static const uint32_t sdv_ids[] = { 0, 3 };

    qts = qtest_init("-machine zx1 -smp 8 -m 256M -S");
    for (i = 0; i < ARRAY_SIZE(zx1_ids); i++) {
        g_assert_cmpuint(assert_geographic_id(qts, i), ==, zx1_ids[i]);
    }
    qtest_quit(qts);

    qts = qtest_init("-machine zx1 -smp 2 -m 256M -S");
    g_assert_cmpuint(assert_geographic_id(qts, 0), ==, 0);
    g_assert_cmpuint(assert_geographic_id(qts, 1), ==, 6);
    qtest_quit(qts);

    qts = qtest_init("-machine 460gx -cpu merced -smp 2 -m 256M -S");
    for (i = 0; i < ARRAY_SIZE(sdv_ids); i++) {
        g_assert_cmpuint(assert_geographic_id(qts, i), ==, sdv_ids[i]);
    }
    qtest_quit(qts);

    /* A hand-set id survives the board's table (a debugging knob). */
    qts = qtest_init("-machine zx1 -smp 2 -m 256M -S "
                     "-global ia64-cpu.geographic-id=5");
    g_assert_cmpuint(assert_geographic_id(qts, 0), ==, 5);
    g_assert_cmpuint(assert_geographic_id(qts, 1), ==, 5);
    qtest_quit(qts);
}

static void test_cpu_merced(void)
{
    /* -cpu merced instantiates the original-Itanium model and boots. */
    assert_cpu_model_type("merced", "merced-ia64-cpu");
}

static void test_cpu_itanium_alias(void)
{
    /* "itanium" is the documented alias for the merced model. */
    assert_cpu_model_type("itanium", "itanium-ia64-cpu");
}

static void test_nvram_defaults_options(void)
{
    /*
     * A finite firmware-boot-timeout, a serial console and IDE DMA off all
     * reach the firmware through the defaults record.
     */
    char *tmpdir, *flash;
    QTestState *qts = ia64_vpc_start_with_nvram_flash(
        ",firmware-boot-timeout=5,firmware-console=serial,"
        "firmware-ide-dma=off", &tmpdir, &flash);

    assert_nvram_defaults(qts, IA64_FW_CONSOLE_SERIAL, 0, 5,
                          IA64_TEST_QUIRKS_DEFAULT);
    qtest_quit(qts);
    ia64_vpc_drop_nvram_flash(tmpdir, flash);
}

static void test_smp_topology(gconstpointer opaque)
{
    uint64_t count = GPOINTER_TO_UINT(opaque);
    g_autofree char *args = g_strdup_printf("-smp %" PRIu64, count);
    QTestState *qts = ia64_vpc_start_zx1(args);
    g_autoptr(QDict) response = NULL;
    QList *cpus;

    response = qtest_qmp(qts, "{'execute':'query-cpus-fast'}");
    g_assert(qdict_haskey(response, "return"));
    cpus = qdict_get_qlist(response, "return");
    g_assert_cmpuint(qlist_size(cpus), ==, count);
    qtest_quit(qts);
}

static void test_smp_explicit_topology(void)
{
    QTestState *qts =
        ia64_vpc_start_zx1("-smp 4,sockets=1,cores=2,threads=2");

    qtest_quit(qts);
}

typedef struct TestSmpMulticoreTopology {
    const char *name;
    unsigned sockets;
    unsigned cores;
} TestSmpMulticoreTopology;

static const TestSmpMulticoreTopology smp_multicore_topologies[] = {
    { "4-sockets-2-cores", 4, 2 },
    { "1-socket-8-cores", 1, 8 },
    { "2-sockets-4-cores", 2, 4 },
};

static void test_smp_multicore_topology(gconstpointer opaque)
{
    const TestSmpMulticoreTopology *topology = opaque;
    unsigned count = topology->sockets * topology->cores;
    g_autofree char *args = g_strdup_printf(
        "-smp %u,sockets=%u,cores=%u,threads=1",
        count, topology->sockets, topology->cores);
    QTestState *qts = ia64_vpc_start_zx1(args);
    g_autoptr(QDict) response = NULL;
    QList *cpus;

    response = qtest_qmp(qts, "{'execute':'query-cpus-fast'}");
    g_assert(qdict_haskey(response, "return"));
    cpus = qdict_get_qlist(response, "return");
    g_assert_cmpuint(qlist_size(cpus), ==, count);
    qtest_quit(qts);
}

static void test_smp_rejects_full_alat(void)
{
    const char *argv[] = {
        qtest_qemu_binary(NULL),
        "-machine", "460gx,alat=full",
        "-smp", "2",
        "-display", "none",
        NULL,
    };
    g_autofree char *stderr_text = NULL;
    g_autoptr(GError) error = NULL;
    int wait_status;

    g_assert_true(g_spawn_sync(NULL, (char **)argv, NULL,
                               G_SPAWN_STDOUT_TO_DEV_NULL,
                               NULL, NULL, NULL, &stderr_text,
                               &wait_status, &error));
    g_assert_no_error(error);
    g_assert_true(WIFEXITED(wait_status));
    g_assert_cmpint(WEXITSTATUS(wait_status), ==, 1);
    g_assert_nonnull(strstr(stderr_text,
                            "full ALAT emulation is not SMP-safe"));
}

static bool rtc_value_is_current(uint64_t value)
{
    int64_t now = time(NULL);

    return value >= now - 5 && value <= now + 5;
}

/* MC146818 CMOS RTC at legacy ports 0x70/0x71 in the I/O port space. */
static uint8_t rtc_cmos_read(QTestState *qts, uint8_t reg)
{
    qtest_writeb(qts, IA64_PCI_IO_BASE + 0x70, reg);
    return qtest_readb(qts, IA64_PCI_IO_BASE + 0x71);
}

static uint64_t rtc_cmos_field(uint8_t value, bool binary)
{
    return binary ? value : (uint64_t)(value >> 4) * 10 + (value & 0x0f);
}

static void test_rtc_aligned_read(void)
{
    QTestState *qts = ia64_vpc_start(NULL);
    uint8_t reg_b;
    bool binary;
    struct tm tm = { 0 };
    time_t guest;
    unsigned attempt;

    for (attempt = 0; attempt < 4; attempt++) {
        unsigned spin;
        uint64_t sec;

        for (spin = 0; spin < 1000; spin++) {
            if (!(rtc_cmos_read(qts, 0x0a) & 0x80)) {
                break;
            }
        }
        reg_b = rtc_cmos_read(qts, 0x0b);
        binary = (reg_b & 0x04) != 0;
        g_assert_true((reg_b & 0x02) != 0);   /* 24-hour mode */

        sec = rtc_cmos_field(rtc_cmos_read(qts, 0x00), binary);
        tm.tm_sec = sec;
        tm.tm_min = rtc_cmos_field(rtc_cmos_read(qts, 0x02), binary);
        tm.tm_hour = rtc_cmos_field(rtc_cmos_read(qts, 0x04), binary);
        tm.tm_mday = rtc_cmos_field(rtc_cmos_read(qts, 0x07), binary);
        tm.tm_mon = rtc_cmos_field(rtc_cmos_read(qts, 0x08), binary) - 1;
        tm.tm_year = rtc_cmos_field(rtc_cmos_read(qts, 0x09), binary);
        if (rtc_cmos_field(rtc_cmos_read(qts, 0x00), binary) != sec) {
            continue;                          /* ticked mid-read */
        }
        break;
    }
    tm.tm_year += tm.tm_year < 80 ? 100 : 0;   /* two-digit year pivot */

    guest = mktimegm(&tm);
    g_assert_true(rtc_value_is_current(guest));
    qtest_quit(qts);
}

/*
 * The NVRAM sector is flash: bytes programmed through the command interface
 * reach the persistence file and come back on the next run.  So does a block
 * that the FIT does not declare, until another version of the image replaces
 * all but the NVRAM sector.  A file holding only the 64 KiB
 * variable store of the earlier NVRAM window is imported.
 */
static void test_nvram_commit_and_restart(void)
{
    const uint64_t test_value = 0x1122334455667788ULL;
    const uint64_t legacy_value = 0xa5a5a5a55a5a5a5aULL;
    const uint64_t image_size = 0x80000;
    const uint64_t sector = IA64_NVRAM_BASE - (0x100000000ULL - image_size);
    const uint64_t undeclared = IA64_NVRAM_BASE + 0x10000;
    g_autofree char *tmpdir = NULL;
    g_autofree char *flash = NULL;
    g_autofree char *quoted_flash = NULL;
    g_autofree char *path = NULL;
    g_autofree char *quoted_path = NULL;
    g_autofree char *contents = NULL;
    g_autoptr(GError) error = NULL;
    gsize length = 0;
    QTestState *qts;
    unsigned int i;

    tmpdir = g_dir_make_tmp("ia64-vpc-nvram-XXXXXX", &error);
    g_assert_no_error(error);
    g_assert_nonnull(tmpdir);
    flash = ia64_make_nvram_flash_image(tmpdir);
    quoted_flash = g_shell_quote(flash);
    path = g_build_filename(tmpdir, "nvram.bin", NULL);
    quoted_path = g_shell_quote(path);

    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                      quoted_path, quoted_flash);
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, ~0ULL);
    ia64_460gx_bios_wen(qts, 0x0004);
    /* A locked block refuses the program and leaves the array alone. */
    ia64_flash_program_byte(qts, IA64_NVRAM_BASE, 0x00);
    qtest_writeb(qts, IA64_NVRAM_BASE, 0xff);        /* read array */
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, ~0ULL);
    ia64_flash_unlock_block(qts, IA64_NVRAM_BASE);
    for (i = 0; i < 8; i++) {
        ia64_flash_program_byte(qts, IA64_NVRAM_BASE + i,
                                (test_value >> (i * 8)) & 0xff);
    }
    qtest_writeb(qts, IA64_NVRAM_BASE, 0xff);        /* read array */
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, test_value);
    ia64_flash_unlock_block(qts, undeclared);
    ia64_flash_program_byte(qts, undeclared, 0x5a);
    qtest_writeb(qts, undeclared, 0xff);             /* read array */
    g_assert_cmphex(qtest_readb(qts, undeclared), ==, 0x5a);
    qtest_quit(qts);

    g_assert_true(g_file_get_contents(path, &contents, &length, &error));
    g_assert_no_error(error);
    /* The flash, then the RTC battery area (test_nvram_rtc_battery). */
    g_assert_cmpuint(length, ==, image_size + IA64_RTC_BATTERY_SIZE);
    g_assert_cmphex(ldq_le_p(contents + sector), ==, test_value);

    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                      quoted_path, quoted_flash);
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, test_value);
    g_assert_cmphex(qtest_readb(qts, undeclared), ==, 0x5a);
    qtest_quit(qts);

    /*
     * Another version of the image: everything comes from -bios except the
     * NVRAM sector.
     */
    {
        g_autofree char *image = NULL;
        gsize image_len = 0;

        g_assert_true(g_file_get_contents(flash, &image, &image_len,
                                          &error));
        stq_le_p((uint8_t *)image, 0xfedcba9876543210ULL);
        g_assert_true(g_file_set_contents(flash, image, image_len, &error));
    }
    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                      quoted_path, quoted_flash);
    g_assert_cmphex(qtest_readq(qts, 0x100000000ULL - image_size), ==,
                    0xfedcba9876543210ULL);
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, test_value);
    g_assert_cmphex(qtest_readb(qts, undeclared), ==, 0xff);
    qtest_quit(qts);
    g_assert_cmpint(g_unlink(path), ==, 0);

    /* The earlier window's 64 KiB store lands in the sector. */
    {
        g_autofree uint8_t *legacy = g_malloc0(IA64_NVRAM_SIZE);

        stq_le_p(legacy, legacy_value);
        g_assert_true(g_file_set_contents(path, (char *)legacy,
                                          IA64_NVRAM_SIZE, &error));
    }
    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                      quoted_path, quoted_flash);
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, legacy_value);
    qtest_quit(qts);

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_unlink(flash), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * Start the machine on @flash with nvram=@nvram and expect it to refuse the
 * file: exit status 1, @needle in the error, and the file byte-identical.
 */
static void ia64_expect_nvram_refused(const char *nvram, const char *flash,
                                      const char *needle)
{
    g_autofree char *machine = g_strdup_printf("460gx,nvram=%s", nvram);
    const char *argv[] = {
        qtest_qemu_binary(NULL),
        "-machine", machine,
        "-bios", flash,
        "-m", "256M",
        "-display", "none",
        "-S",
        NULL,
    };
    g_autofree char *before = NULL;
    g_autofree char *after = NULL;
    g_autofree char *stderr_text = NULL;
    g_autoptr(GError) error = NULL;
    gsize before_len = 0;
    gsize after_len = 0;
    int wait_status;

    g_assert_true(g_file_get_contents(nvram, &before, &before_len, &error));
    g_assert_no_error(error);
    g_assert_true(g_spawn_sync(NULL, (char **)argv, NULL,
                               G_SPAWN_STDOUT_TO_DEV_NULL,
                               NULL, NULL, NULL, &stderr_text,
                               &wait_status, &error));
    g_assert_no_error(error);
    g_assert_true(WIFEXITED(wait_status));
    g_assert_cmpint(WEXITSTATUS(wait_status), ==, 1);
    g_assert_nonnull(strstr(stderr_text, needle));
    g_assert_true(g_file_get_contents(nvram, &after, &after_len, &error));
    g_assert_no_error(error);
    g_assert_cmpuint(after_len, ==, before_len);
    g_assert_true(memcmp(before, after, before_len) == 0);
}

/*
 * nvram= never overwrites a file it cannot keep: one of another size, a
 * flash image with other NVRAM blocks than -bios (another firmware's
 * flash), a non-blank file with no FIT, and a 64 KiB store for an image
 * with no NVRAM block to import it into.  A blank image-size file is
 * accepted and starts from the image.
 */
static void test_nvram_refuses_mismatched_file(void)
{
    const uint64_t image_size = 0x80000;
    const uint64_t base = 0x100000000ULL - image_size;
    const uint64_t fit_nvram_entry = 0x100000000ULL - 0x10000 + 40;
    g_autofree char *tmpdir = NULL;
    g_autofree char *flash = NULL;
    g_autofree char *other = NULL;
    g_autofree char *path = NULL;
    g_autofree char *image = NULL;
    g_autofree uint8_t *buf = NULL;
    g_autoptr(GError) error = NULL;
    gsize image_len = 0;
    QTestState *qts;

    tmpdir = g_dir_make_tmp("ia64-vpc-nvram-guard-XXXXXX", &error);
    g_assert_no_error(error);
    flash = ia64_make_nvram_flash_image(tmpdir);
    path = g_build_filename(tmpdir, "nvram.bin", NULL);
    g_assert_true(g_file_get_contents(flash, &image, &image_len, &error));
    g_assert_no_error(error);
    g_assert_cmpuint(image_len, ==, image_size);

    /* Another size. */
    buf = g_malloc(0x19000);
    memset(buf, 0x5a, 0x19000);
    g_assert_true(g_file_set_contents(path, (char *)buf, 0x19000, &error));
    g_assert_no_error(error);
    ia64_expect_nvram_refused(path, flash, "bytes, but firmware");

    /* The image with a 128 KiB NVRAM block: another firmware's flash. */
    g_free(buf);
    buf = g_memdup2(image, image_size);
    stq_le_p(buf + (fit_nvram_entry - base), 0x019e010000002000ULL);
    g_assert_true(g_file_set_contents(path, (char *)buf, image_size, &error));
    g_assert_no_error(error);
    ia64_expect_nvram_refused(path, flash, "other NVRAM blocks");

    /* Image-size, no FIT, not blank. */
    memset(buf, 0x5a, image_size);
    g_assert_true(g_file_set_contents(path, (char *)buf, image_size, &error));
    g_assert_no_error(error);
    ia64_expect_nvram_refused(path, flash, "not a flash image");

    /* A 64 KiB store, for an image whose FIT has no NVRAM block. */
    memcpy(buf, image, image_size);
    stq_le_p(buf + (fit_nvram_entry - base), 0x01ff010000001000ULL);
    other = g_build_filename(tmpdir, "no-nvram-block.bin", NULL);
    g_assert_true(g_file_set_contents(other, (char *)buf, image_size,
                                      &error));
    g_assert_no_error(error);
    memset(buf, 0, IA64_NVRAM_SIZE);
    g_assert_true(g_file_set_contents(path, (char *)buf, IA64_NVRAM_SIZE,
                                      &error));
    g_assert_no_error(error);
    ia64_expect_nvram_refused(path, other, "no 64 KiB NVRAM block");

    /* A blank image-size file starts from the image. */
    memset(buf, 0xff, image_size);
    g_assert_true(g_file_set_contents(path, (char *)buf, image_size, &error));
    g_assert_no_error(error);
    {
        g_autofree char *quoted_path = g_shell_quote(path);
        g_autofree char *quoted_flash = g_shell_quote(flash);

        qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                          quoted_path, quoted_flash);
    }
    g_assert_cmphex(qtest_readq(qts, base), ==, 0x0123456789abcdefULL);
    qtest_quit(qts);

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_unlink(other), ==, 0);
    g_assert_cmpint(g_unlink(flash), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * realfw mode (phase 5): a synthetic 128 KiB flash image with the
 * architected reset pointer block must be mapped ending at 4 GiB, and the
 * machine-planted PAL stub must appear at its fixed home.  The image places
 * a _FIT_ header and points SALE_ENTRY at an arbitrary bundle inside the
 * image; qtest never runs the CPU, so mapping and content are the contract
 * under test.
 */
/*
 * In realfw mode the 460GX chipset answers CF8/CFC configuration cycles for
 * its own functions on bus CBN -- FFh out of reset.  Each one must report its
 * real identity:
 * a zero vendor id is neither "present" nor the architected "absent"
 * 0xffff, so firmware probing the chipset cannot tell what it found.
 */
#define IA64_REALFW_CF8         0x0cf8U
#define IA64_REALFW_CFC         0x0cfcU

static uint32_t realfw_cfg_readl_bus(QTestState *qts, uint8_t bus,
                                     uint8_t dev, uint8_t fn, uint8_t reg)
{
    qtest_writel(qts, IA64_LEGACY_IO_BASE +
                 ia64_sparse_io_offset(IA64_REALFW_CF8),
                 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
                 ((uint32_t)fn << 8) | reg);
    return qtest_readl(qts, IA64_LEGACY_IO_BASE +
                       ia64_sparse_io_offset(IA64_REALFW_CFC));
}

/* The chipset's own functions, on bus CBN -- FFh out of reset. */
static uint32_t realfw_cfg_readl(QTestState *qts, uint8_t dev, uint8_t fn,
                                 uint8_t reg)
{
    return realfw_cfg_readl_bus(qts, 0xff, dev, fn, reg);
}

/*
 * The interrupt controller follows the platform.  On the i2000 it is the
 * 460GX Programmable Interrupt Device: 64 inputs reporting IOSAPIC version
 * 2.1, which is what gives each PCI root its own block of four INTx lines.
 * zx1 keeps the narrower controller it had.
 */
/*
 * The i2000 reaches its PCI buses through expander bridges: the PXB carries
 * the compatibility bus 0, the two WXBs carry buses 1 and 2, and the GXB
 * carries the AGP bus 3.  Each is a root in its own right, reachable by its
 * own bus number, and each owns its own block of four interrupt inputs
 * instead of sharing bus 0's.
 */
static void test_460gx_expander_roots(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S "
                                 "-device i82559c,bus=wxb0,addr=1,romfile= "
                                 "-device i82559c,bus=wxb1,addr=1,romfile= "
                                 "-device i82559c,bus=gxb,addr=1,romfile=");
    unsigned int bus;

    for (bus = 1; bus <= 3; bus++) {
        g_assert_cmphex(ia64_cfg_readl(qts, bus, 1, 0, 0), ==, 0x12298086);
        /* An empty slot on the same root still decodes as open bus. */
        g_assert_cmphex(ia64_cfg_readl(qts, bus, 2, 0, 0), ==, 0xffffffff);
    }

    /* zx1 has no expander roots; its second root is Mercury's bus 0x10. */
    qtest_quit(qts);
    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmphex(ia64_cfg_readl(qts, 1, 0, 0, 0), ==, 0xffffffff);
    qtest_quit(qts);
}

/*
 * Every BAR must fall inside a producer window of the root the device sits
 * behind.  A device moved onto an expander root whose _CRS does not cover its
 * BARs gets no resources from the guest's PnP arbiter: when that device is the
 * boot controller, Windows bugchecks with STOP 0x7B long before the disk is
 * touched, and nothing in the firmware or the machine notices.  The window
 * table below mirrors roms/ia64-firmware/dsdt-pci-root.asl; the two must be
 * changed together.
 */
typedef struct {
    uint64_t first;
    uint64_t last;
} PCIWindow;

typedef struct {
    unsigned int bus;
    const PCIWindow *mem;
    size_t mem_count;
    const PCIWindow *io;
    size_t io_count;
} PCIRootWindows;

static const PCIWindow pci0_mem[] = { { 0xEE000000, 0xEFFFFFFF } };
static const PCIWindow pci0_io[] = {
    { 0x0000, 0x03AF }, { 0x03E0, 0xAFFF }, { 0xC000, 0xCFFF },
    { 0xF000, 0xFFFF },
};
static const PCIWindow wxb0_mem[] = { { 0xFA000000, 0xFBFFFFFF } };
static const PCIWindow wxb0_io[] = { { 0xB000, 0xBFFF } };
static const PCIWindow wxb1_mem[] = { { 0xFC000000, 0xFDFFFFFF } };
static const PCIWindow wxb1_io[] = { { 0xE000, 0xEFFF } };
static const PCIWindow gxb_mem[] = {
    { 0x000A0000, 0x000BFFFF }, { 0x000C0000, 0x000DFFFF },
    { 0xF0000000, 0xF9FFFFFF },
};
static const PCIWindow gxb_io[] = { { 0x03B0, 0x03DF }, { 0xD000, 0xDFFF } };

/*
 * zx1's PCI0, rope-1 and AGP windows, mirroring PCI0, PCI1 and LBA0 in
 * roms/ia64-firmware/dsdt-pci-root-zx1.asl: the mio's 8 KB of ports a rope
 * (mio ERS 2.4.1), rope 1 less the 4 KB directed to rope 2, the AGP ioa
 * with ropes 4 and 5's; each display root's LMMIO and ELMMIO as one window.
 */
static const PCIWindow zx1_pci0_mem[] = { { 0x80000000, 0x8FFFFFFF } };
static const PCIWindow zx1_pci0_io[] = {
    { 0x0000, 0x03AF }, { 0x03E0, 0x1FFF },
};
static const PCIWindow zx1_pci1_mem[] = { { 0x90000000, 0x97FFFFFF } };
static const PCIWindow zx1_pci1_io[] = { { 0x2000, 0x2FFF } };
static const PCIWindow zx1_agp_mem[] = {
    { 0x000A0000, 0x000BFFFF }, { 0x000C0000, 0x000DFFFF },
    { 0xC8000000, 0xDFFFFFFF },
};
static const PCIWindow zx1_agp_io[] = {
    { 0x03B0, 0x03DF }, { 0x8000, 0xBFFF },
};

/* Rope 3's root on the PCI/AGP riser, with a PCI display adapter in slot 2. */
static const PCIWindow zx1_rope3_mem[] = {
    { 0x000A0000, 0x000BFFFF }, { 0x000C0000, 0x000DFFFF },
    { 0xB0000000, 0xC7FFFFFF },
};
static const PCIWindow zx1_rope3_io[] = {
    { 0x03B0, 0x03DF }, { 0x6000, 0x7FFF },
};

static const PCIRootWindows zx1_root_windows[] = {
    { 0, zx1_pci0_mem, G_N_ELEMENTS(zx1_pci0_mem),
      zx1_pci0_io, G_N_ELEMENTS(zx1_pci0_io) },
    { IA64_ZX1_ROPE1_BUS, zx1_pci1_mem, G_N_ELEMENTS(zx1_pci1_mem),
      zx1_pci1_io, G_N_ELEMENTS(zx1_pci1_io) },
    { IA64_MERCURY_BUS, zx1_agp_mem, G_N_ELEMENTS(zx1_agp_mem),
      zx1_agp_io, G_N_ELEMENTS(zx1_agp_io) },
    { IA64_ZX1_ROPE3_BUS, zx1_rope3_mem, G_N_ELEMENTS(zx1_rope3_mem),
      zx1_rope3_io, G_N_ELEMENTS(zx1_rope3_io) },
};

static const PCIRootWindows root_windows[] = {
    { 0, pci0_mem, G_N_ELEMENTS(pci0_mem), pci0_io, G_N_ELEMENTS(pci0_io) },
    { IA64_460GX_WXB0_BUS, wxb0_mem, G_N_ELEMENTS(wxb0_mem),
      wxb0_io, G_N_ELEMENTS(wxb0_io) },
    { IA64_460GX_WXB1_BUS, wxb1_mem, G_N_ELEMENTS(wxb1_mem),
      wxb1_io, G_N_ELEMENTS(wxb1_io) },
    { IA64_460GX_GXB_BUS, gxb_mem, G_N_ELEMENTS(gxb_mem),
      gxb_io, G_N_ELEMENTS(gxb_io) },
};

static bool pci_window_contains(const PCIWindow *windows, size_t count,
                                uint64_t address)
{
    size_t i;

    for (i = 0; i < count; i++) {
        if (address >= windows[i].first && address <= windows[i].last) {
            return true;
        }
    }
    return false;
}

static void check_windows_contain_bars(const char *args,
                                       const PCIRootWindows *roots,
                                       size_t nroots)
{
    QTestState *qts = qtest_init(args);
    size_t root;

    if (ia64_cfg_by_ports(qts)) {
        ia64_sdv_assign_bars(qts);
    } else {
        ia64_zx1_assign_bars(qts);
    }
    for (root = 0; root < nroots; root++) {
        const PCIRootWindows *rw = &roots[root];
        unsigned int slot;

        for (slot = 0; slot < 32; slot++) {
            unsigned int bar;

            if (ia64_cfg_readl(qts, rw->bus, slot, 0, 0) == 0xffffffff) {
                continue;
            }

            for (bar = 0; bar < 6; bar++) {
                uint32_t value = ia64_cfg_readl(qts, rw->bus, slot, 0,
                                                0x10 + bar * 4);
                uint64_t address;

                if (value == 0) {
                    continue;
                }
                if (value & PCI_BASE_ADDRESS_SPACE_IO) {
                    address = value & PCI_BASE_ADDRESS_IO_MASK;
                    if (!pci_window_contains(rw->io, rw->io_count, address)) {
                        g_test_message("%02x:%02x BAR%u I/O 0x%" PRIx64,
                                       rw->bus, slot, bar, address);
                    }
                    g_assert_true(pci_window_contains(rw->io, rw->io_count,
                                                      address));
                    continue;
                }
                address = value & PCI_BASE_ADDRESS_MEM_MASK;
                if (!pci_window_contains(rw->mem, rw->mem_count, address)) {
                    g_test_message("%02x:%02x BAR%u memory 0x%" PRIx64,
                                   rw->bus, slot, bar, address);
                }
                g_assert_true(pci_window_contains(rw->mem, rw->mem_count,
                                                  address));
                if ((value & PCI_BASE_ADDRESS_MEM_TYPE_MASK) ==
                    PCI_BASE_ADDRESS_MEM_TYPE_64) {
                    bar++;
                }
            }
        }
    }

    qtest_quit(qts);
}

/*
 * The south bridge carries an 8259 pair, as the real 82468GX does, and the
 * processor reaches it through the interrupt-acknowledge byte in the
 * Processor Interrupt Block.  An IA-64 guest runs the SAPIC and never uses
 * it, but the real SDV firmware does, and the MADT already claims a
 * PC/AT-compatible interrupt space.  With the pair initialized and no
 * interrupt pending, the INTA cycle returns the master's spurious vector.
 *
 * The pair belongs to the bridge, not to the machine: it must answer without
 * realfw mode, and zx1 -- which models no south bridge yet -- must not
 * answer at all.
 */
/*
 * The platform devices that exist only in configuration space: the
 * Programmable Interrupt Device, whose function is the IOSAPIC every
 * interrupt is delivered through, and one Integrated Hot-Plug Controller per
 * WXB bus.  A guest enumerating the buses must find them where the i2000 has
 * them, with no BARs and no interrupt to arbitrate.
 */
/*
 * The machine presents the four PCI buses the i2000's expander bridges carry
 * and no fifth: the chipset's own configuration space -- the SAC, the SDC,
 * the memory cards and the expander ports -- stays firmware-facing.
 *
 * The vendor DSDT hides that bus from the OS (CBN._STA is 08h); firmware
 * and Windows' agp460 reach it through CF8/CFC on the bus number firmware
 * programs (CBN, FFh out of reset, EEh once POST is done).  The GXB's
 * function 1 is there and nowhere else: no host bridge on bus 0 stands in
 * for it.  A base address register that a function does not have reads 0
 * whatever is written (PCI 2.2, 6.1).
 */
static void test_460gx_no_chipset_bus(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    static const struct {
        uint8_t bus;
        uint8_t slot;
        uint8_t func;
        uint8_t apbase;     /* the header bytes of the GXB's APBASE */
    } functions[] = {
        { 0, 0x10, 0, 0 }, { 0xff, 0x00, 0, 0 }, { 0xff, 0x04, 0, 0 },
        { 0xff, 0x05, 0, 0 }, { 0xff, 0x12, 1, 0 }, { 0xff, 0x14, 1, 8 },
    };
    static const struct {
        uint8_t bus;
        uint8_t slot;
        uint8_t first;
    } unused[] = {
        { 0, 0x10, 1 }, { 0xff, 0x00, 3 }, { 0xff, 0x04, 1 },
        { 0xff, 0x10, 2 }, { 0xff, 0x13, 2 }, { 0xff, 0x14, 3 },
    };
    unsigned int bus, reg;

    /* The four buses the expander bridges carry are all there... */
    static const struct {
        unsigned int bus;
        unsigned int slot;
    } occupied[] = {
        { 0, IA64_460GX_PID_SLOT },
        { IA64_460GX_WXB0_BUS, IA64_460GX_WXB0_SCSI_SLOT },
        { IA64_460GX_WXB1_BUS, IA64_460GX_IHPC_SLOT },
        { IA64_460GX_GXB_BUS, IA64_460GX_GXB_VGA_SLOT },
    };
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(occupied); i++) {
        g_assert_cmphex(ia64_cfg_readl(qts, occupied[i].bus,
                                       occupied[i].slot, 0, 0),
                        !=, 0xffffffff);
    }
    /* ...and every bus above them is empty up to the chipset's own. */
    for (bus = IA64_460GX_GXB_BUS + 1; bus < 0x40; bus++) {
        unsigned int slot;

        for (slot = 0; slot < 32; slot++) {
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0), ==,
                            0xffffffff);
        }
    }

    g_assert_cmphex(ia64_cfg_readl(qts, 0, 0x1f, 0, 0), ==, 0xffffffff);
    g_assert_cmphex(ia64_cfg_readl(qts, 0xff, 0x14, 1, 0), ==, 0x84ea8086);

    for (i = 0; i < G_N_ELEMENTS(functions); i++) {
        uint8_t b = functions[i].bus, d = functions[i].slot;
        uint8_t f = functions[i].func;

        for (reg = PCI_BASE_ADDRESS_0 + functions[i].apbase;
             reg <= PCI_ROM_ADDRESS; reg += 4) {
            uint32_t reset = ia64_cfg_readl(qts, b, d, f, reg);

            g_assert_true(reg == PCI_SUBSYSTEM_VENDOR_ID || reset == 0);
            ia64_cfg_writel(qts, b, d, f, reg, 0xffffffff);
            g_assert_cmphex(ia64_cfg_readl(qts, b, d, f, reg), ==, reset);
        }
        ia64_cfg_writew(qts, b, d, f, PCI_COMMAND, PCI_COMMAND_MASTER);
        g_assert_cmphex(ia64_cfg_readw(qts, b, d, f, PCI_COMMAND), ==,
                        PCI_COMMAND_MASTER);
    }

    /* An unused function reads as absent (SSDM 2.2.4; PCI 2.2, 3.2.2.3.4). */
    for (i = 0; i < G_N_ELEMENTS(unused); i++) {
        for (reg = unused[i].first; reg < 8; reg++) {
            uint8_t b = unused[i].bus, d = unused[i].slot;

            g_assert_cmphex(ia64_cfg_readl(qts, b, d, reg, 0), ==, 0xffffffff);
            ia64_cfg_writel(qts, b, d, reg, 0x40, 0);
            g_assert_cmphex(ia64_cfg_readl(qts, b, d, reg, 0x40), ==,
                            0xffffffff);
        }
    }
    qtest_quit(qts);
}

static void test_460gx_platform_identities(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    static const struct {
        unsigned int bus;
        unsigned int slot;
        uint16_t device;
        uint16_t class_id;
        uint8_t prog_if;
        uint8_t pin;
    } identities[] = {
        { 0, IA64_460GX_PID_SLOT, 0x123d, PCI_CLASS_SYSTEM_PIC, 0x20, 0 },
        { IA64_460GX_WXB0_BUS, IA64_460GX_IHPC_SLOT, 0x123f,
          PCI_CLASS_SYSTEM_PCI_HOTPLUG, 0, 1 },
        { IA64_460GX_WXB1_BUS, IA64_460GX_IHPC_SLOT, 0x123f,
          PCI_CLASS_SYSTEM_PCI_HOTPLUG, 0, 1 },
    };
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(identities); i++) {
        uint8_t b = identities[i].bus, d = identities[i].slot;
        unsigned int bar;

        g_assert_cmphex(ia64_cfg_readl(qts, b, d, 0, 0), ==,
                        ((uint32_t)identities[i].device << 16) |
                        PCI_VENDOR_ID_INTEL);
        g_assert_cmphex(ia64_cfg_readw(qts, b, d, 0, PCI_CLASS_DEVICE), ==,
                        identities[i].class_id);
        g_assert_cmphex(ia64_cfg_readb(qts, b, d, 0, PCI_CLASS_PROG), ==,
                        identities[i].prog_if);
        g_assert_cmphex(ia64_cfg_readl(qts, b, d, 0,
                                       PCI_SUBSYSTEM_VENDOR_ID), ==, 0);
        g_assert_cmphex(ia64_cfg_readb(qts, b, d, 0, PCI_INTERRUPT_PIN), ==,
                        identities[i].pin);
        for (bar = 0; bar < 6; bar++) {
            g_assert_cmphex(ia64_cfg_readl(qts, b, d, 0,
                                           PCI_BASE_ADDRESS_0 + bar * 4),
                            ==, 0);
        }
    }
    qtest_quit(qts);

    /* zx1 is a different platform and carries none of them. */
    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_460GX_PID_SLOT, 0, 0), ==,
                    0xffffffff);
    qtest_quit(qts);
}

/*
 * The hot-plug controller of a WXB bus without a slot (460GX SSDM chapter 8):
 * the header, the write-once subsystem IDs and miscellaneous bits, the
 * registers behind BAR 0 and the same ones through 50h/54h.
 */
static void test_460gx_hotplug_controller(void)
{
    const uint8_t bus = IA64_460GX_WXB0_BUS, dev = IA64_460GX_IHPC_SLOT;
    const uint64_t bar = 0xfbffff00ULL;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + 56 * 2;
    const uint8_t vector = 0x53;
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");

    g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, 0, PCI_COMMAND), ==,
                    PCI_STATUS_DEVSEL_MEDIUM << 16);
    g_assert_cmphex(ia64_cfg_readb(qts, bus, dev, 0, PCI_INTERRUPT_LINE), ==,
                    0xff);
    ia64_cfg_writel(qts, bus, dev, 0, PCI_BASE_ADDRESS_0, 0xffffffff);
    g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, 0, PCI_BASE_ADDRESS_0), ==,
                    0xffffff00);

    /* Each subsystem ID takes the first write only. */
    ia64_cfg_writew(qts, bus, dev, 0, PCI_SUBSYSTEM_ID, 0x123f);
    ia64_cfg_writel(qts, bus, dev, 0, PCI_SUBSYSTEM_VENDOR_ID, 0x55558086);
    ia64_cfg_writel(qts, bus, dev, 0, PCI_SUBSYSTEM_VENDOR_ID, 0xffffffff);
    g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, 0, PCI_SUBSYSTEM_VENDOR_ID),
                    ==, 0x123f8086);

    ia64_cfg_writel(qts, bus, dev, 0, PCI_BASE_ADDRESS_0, bar);
    g_assert_cmphex(qtest_readl(qts, bar + 0x0c), ==, 0xffffffff);
    g_assert_cmphex(qtest_readw(qts, bar + 0x02), ==, 0xffff);
    ia64_cfg_writew(qts, bus, dev, 0, PCI_COMMAND, PCI_COMMAND_MEMORY);
    g_assert_cmphex(qtest_readw(qts, bar + 0x02), ==, 0x0040);
    g_assert_cmphex(qtest_readb(qts, bar + 0x01), ==, 0);
    qtest_writeb(qts, bar + 0x01, 0x3f);        /* no slot is strapped */
    g_assert_cmphex(qtest_readb(qts, bar + 0x01), ==, 0);
    qtest_writel(qts, bar + 0x0c, 0);
    g_assert_cmphex(qtest_readl(qts, bar + 0x0c), ==, 0xc0c0c0c0);
    ia64_cfg_writeb(qts, bus, dev, 0, 0x40, 0x5a);
    g_assert_cmphex(qtest_readb(qts, bar + 0x28), ==, 0x5a);

    /* A serial output shift with its interrupt: INTA#, PID input 56. */
    iosapic_write(qts, rte_low, vector | IA64_IOSAPIC_RTE_LEVEL);
    qtest_writeb(qts, bar + 0x02, 0x03);
    g_assert_cmphex(qtest_readb(qts, bar + 0x02), ==, 0x46);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);
    qtest_writeb(qts, bar + 0x02, 0x04);
    g_assert_cmphex(qtest_readb(qts, bar + 0x02), ==, 0x40);
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_EOI, vector);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, ==, 0);

    /* 42h bit 7 opens the index and data registers. */
    ia64_cfg_writeb(qts, bus, dev, 0, 0x50, 0x0c);
    g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, 0, 0x54), ==, 0);
    ia64_cfg_writew(qts, bus, dev, 0, 0x42, 0x0080);
    g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, 0, 0x54), ==, 0xc0c0c0c0);
    ia64_cfg_writel(qts, bus, dev, 0, 0x54, 0x00000001);
    g_assert_cmphex(qtest_readl(qts, bar + 0x0c), ==, 0xc0c0c0c1);

    /* Bits 14 and 15 stay set: no registers, and device ID 123Eh. */
    ia64_cfg_writew(qts, bus, dev, 0, 0x42, 0xc000);
    ia64_cfg_writew(qts, bus, dev, 0, 0x42, 0x0000);
    g_assert_cmphex(ia64_cfg_readw(qts, bus, dev, 0, 0x42), ==, 0xc002);
    g_assert_cmphex(ia64_cfg_readw(qts, bus, dev, 0, PCI_DEVICE_ID), ==,
                    0x123e);
    g_assert_cmphex(qtest_readl(qts, bar + 0x0c), ==, 0xffffffff);

    qtest_system_reset(qts);
    g_assert_cmphex(ia64_cfg_readw(qts, bus, dev, 0, PCI_DEVICE_ID), ==,
                    0x123f);
    g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, 0, PCI_SUBSYSTEM_VENDOR_ID),
                    ==, 0);
    qtest_quit(qts);
}

typedef struct PCI22Header {
    uint8_t bus;
    uint8_t slot;
    uint32_t id;
    uint16_t command;       /* the writable bits */
    uint8_t cache_line;     /* what FFh leaves */
    uint8_t latency;
    uint16_t status;
    uint32_t pm;            /* PM capability less its next pointer, 0: none */
} PCI22Header;

/*
 * The parts of both boards are PCI 2.2 or older: command bit 10 and status
 * bit 3 came with PCI 2.3, a reserved bit reads 0 whatever is written, and
 * RST# clears the cache line size and the latency timer (PCI 2.2, 6.1, 6.2.2
 * to 6.2.4).  The values are each part's own, of its manual or a capture.
 */
static void test_pci22_config_headers(void)
{
    static const PCI22Header sdv_a[] = {
        { 0, 0x00, 0x123d8086, 0x0107, 0xff, 0xff, 0x0000, 0 },
        { 1, 0x00, 0x00121000, 0x0157, 0xff, 0xff, 0x0210, 0x06020001 },
        { 1, 0x02, 0x06491095, 0x0147, 0x00, 0xff, 0x0290, 0x06220001 },
        { 1, 0x03, 0x06461095, 0x0045, 0x00, 0x00, 0x0280, 0 },
        { 1, 0x04, 0x00011000, 0x0147, 0xff, 0xff, 0x0000, 0 },
        { 1, 0x05, 0x100e8086, 0x0157, 0x00, 0xfc, 0x0230, 0x00220001 },
        { 1, 0x06, 0x00351033, 0x0146, 0xff, 0xff, 0x0210, 0x7e020001 },
        { 1, 0x07, 0x00301000, 0x0157, 0xf8, 0xf0, 0x0230, 0x06020001 },
        { 1, 0x0f, 0x123f8086, 0x0142, 0xff, 0xff, 0x0200, 0 },
        { 2, 0x0f, 0x123f8086, 0x0142, 0xff, 0xff, 0x0200, 0 },
        { 3, 0x00, 0x015310de, 0x0127, 0xff, 0xf8, 0x02b0, 0x00020001 },
    };
    static const PCI22Header sdv_b[] = {
        { 0, 0x05, 0x12298086, 0x0157, 0x00, 0xff, 0x0290, 0x7e210001 },
        { 1, 0x00, 0x12161077, 0x0157, 0xff, 0xff, 0x02b0, 0x00010001 },
        { 3, 0x00, 0x47521002, 0x0027, 0xff, 0xff, 0x0290, 0x06020001 },
    };
    static const PCI22Header sdv_c[] = {
        { 3, 0x00, 0x52451002, 0x0227, 0xff, 0xff, 0x02b0, 0x02010001 },
    };
    static const PCI22Header zx1[] = {
        { 0x80, 0x01, 0x51591002, 0x0127, 0xff, 0xff, 0x0290, 0x06020001 },
    };
    static const struct {
        const char *args;
        const PCI22Header *headers;
        unsigned int count;
    } boards[] = {
        { "-machine 460gx,vga=nv15gl,scsi=lsi53c895a -cpu merced "
          "-audio driver=none -device cmd649-ide,addr=2 "
          "-device cmd646-ide,addr=3 -device lsi53c810,addr=4 "
          "-device e1000,addr=5 -device nec-usb-ohci,addr=6 "
          "-device lsi53c1030,addr=7",
          sdv_a, ARRAY_SIZE(sdv_a) },
        { "-machine 460gx,vga=mach64 -cpu merced", sdv_b, ARRAY_SIZE(sdv_b) },
        { "-machine 460gx,vga=rage128glpci -cpu merced",
          sdv_c, ARRAY_SIZE(sdv_c) },
        { "-machine zx1", zx1, ARRAY_SIZE(zx1) },
    };
    unsigned int b, i;

    for (b = 0; b < ARRAY_SIZE(boards); b++) {
        QTestState *qts = qtest_initf("%s -m 256M -S", boards[b].args);

        for (i = 0; i < boards[b].count; i++) {
            const PCI22Header *h = &boards[b].headers[i];
            uint16_t fixed;
            uint32_t pm;
            uint8_t cap;

            g_test_message("%02x:%02x.0 %08x", h->bus, h->slot, h->id);
            g_assert_cmphex(ia64_cfg_readl(qts, h->bus, h->slot, 0, 0), ==,
                            h->id);
            ia64_cfg_writew(qts, h->bus, h->slot, 0, PCI_COMMAND, 0);
            fixed = ia64_cfg_readw(qts, h->bus, h->slot, 0, PCI_COMMAND);
            ia64_cfg_writew(qts, h->bus, h->slot, 0, PCI_COMMAND, 0xffff);
            g_assert_cmphex(ia64_cfg_readw(qts, h->bus, h->slot, 0,
                                           PCI_COMMAND) & ~fixed, ==,
                            h->command);
            ia64_cfg_writew(qts, h->bus, h->slot, 0, PCI_COMMAND, 0);
            g_assert_cmphex(ia64_cfg_readw(qts, h->bus, h->slot, 0,
                                           PCI_STATUS), ==, h->status);

            ia64_cfg_writew(qts, h->bus, h->slot, 0, PCI_CACHE_LINE_SIZE,
                            0xffff);
            g_assert_cmphex(ia64_cfg_readw(qts, h->bus, h->slot, 0,
                                           PCI_CACHE_LINE_SIZE), ==,
                            h->latency << 8 | h->cache_line);

            for (cap = ia64_cfg_readb(qts, h->bus, h->slot, 0,
                                      PCI_CAPABILITY_LIST);
                 cap != 0 && ia64_cfg_readb(qts, h->bus, h->slot, 0, cap) !=
                 PCI_CAP_ID_PM;
                 cap = ia64_cfg_readb(qts, h->bus, h->slot, 0, cap + 1)) {
                g_assert_true(h->status & PCI_STATUS_CAP_LIST);
            }
            pm = cap ? ia64_cfg_readl(qts, h->bus, h->slot, 0, cap) : 0;
            g_assert_cmphex(pm & 0xffff00ff, ==, h->pm);
        }
        qtest_system_reset(qts);
        for (i = 0; i < boards[b].count; i++) {
            const PCI22Header *h = &boards[b].headers[i];

            g_assert_cmphex(ia64_cfg_readw(qts, h->bus, h->slot, 0,
                                           PCI_CACHE_LINE_SIZE), ==, 0);
        }
        qtest_quit(qts);
    }
}

/*
 * What a device answers follows its command register (PCI 2.2, 6.2.2): the
 * expansion ROM needs the memory enable next to its own bit (6.2.5.2), and
 * the legacy VGA ports need the I/O enable.  CONFIG_ADDRESS keeps its
 * reserved bits 0 (3.2.2.3.2).
 */
static void test_pci_decode_enables(void)
{
    static const char *const adapters[] = {
        "rage128", "rage128glpci", "mach64", "nv15gl",
    };
    const uint8_t bus = IA64_460GX_GXB_BUS, slot = IA64_460GX_GXB_VGA_SLOT;
    const uint64_t rom = 0xf9000000ULL;
    const uint64_t config_address =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0xcf8);
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(adapters); i++) {
        QTestState *qts = qtest_initf("-machine 460gx,vga=%s -cpu merced "
                                      "-m 256M -S", adapters[i]);

        qtest_writel(qts, config_address, 0xffffffff);
        g_assert_cmphex(qtest_readl(qts, config_address), ==, 0x80fffffc);

        ia64_cfg_writel(qts, bus, slot, 0, PCI_ROM_ADDRESS,
                        rom | PCI_ROM_ADDRESS_ENABLE);
        ia64_cfg_writew(qts, bus, slot, 0, PCI_COMMAND, PCI_COMMAND_IO);
        g_assert_cmphex(qtest_readw(qts, rom), ==, 0xffff);
        ia64_cfg_writew(qts, bus, slot, 0, PCI_COMMAND,
                        PCI_COMMAND_IO | PCI_COMMAND_MEMORY);
        g_assert_cmphex(qtest_readw(qts, rom), ==, 0xaa55);
        ia64_cfg_writel(qts, bus, slot, 0, PCI_ROM_ADDRESS, rom);
        g_assert_cmphex(qtest_readw(qts, rom), ==, 0xffff);

        zx1_port_writeb(qts, 0x3c2, 0x63);
        g_assert_cmphex(zx1_port_readb(qts, 0x3cc), ==, 0x63);
        ia64_cfg_writew(qts, bus, slot, 0, PCI_COMMAND, PCI_COMMAND_MEMORY);
        zx1_port_writeb(qts, 0x3c2, 0x67);
        g_assert_cmphex(zx1_port_readb(qts, 0x3cc), ==, 0xff);
        ia64_cfg_writew(qts, bus, slot, 0, PCI_COMMAND, PCI_COMMAND_IO);
        g_assert_cmphex(zx1_port_readb(qts, 0x3cc), ==, 0x63);
        qtest_quit(qts);
    }
}

static void test_460gx_south_bridge_pic(void)
{
    const uint64_t pic_cmd = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x20);
    const uint64_t pic_data = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x21);
    const uint64_t inta = 0xfefe0000ULL;
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");

    qtest_writeb(qts, pic_cmd, 0x11);   /* ICW1: cascade, ICW4 to follow */
    qtest_writeb(qts, pic_data, 0x08);  /* ICW2: interrupt vector base 8 */
    qtest_writeb(qts, pic_data, 0x04);  /* ICW3: slave cascaded on IR2 */
    qtest_writeb(qts, pic_data, 0x01);  /* ICW4: 8086 mode */
    g_assert_cmphex(qtest_readb(qts, inta), ==, 0x0f);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmphex(qtest_readb(qts, inta), ==, 0x00);
    qtest_quit(qts);
}

/*
 * The bridge's timer unit and its NMI Status and Control register.  The IFB
 * carries three 82C54-equivalent counters (SSDM 15.4) -- counter 0 on IRQ 0,
 * counter 1 driving the DRAM refresh, counter 2 the speaker tone -- and Nmisc
 * at I/O 0x61 (SSDM 11.2.4.1), whose bits 3:0 are read/write and whose bits
 * 7, 5 and 4 are status.  Both existed only in realfw mode before; they are
 * platform hardware and belong to the bridge, so the machine must have them
 * with no flag, and zx1 -- which models no south bridge -- must not.
 */
#define IA64_PIT_COUNTER0       0x40
#define IA64_PIT_CONTROL        0x43
#define IA64_NMISC_PORT         0x61
#define IA64_NMISC_REFRESH      0x10
#define IA64_NMISC_TIMER2_OUT   0x20

static void test_460gx_south_bridge_timer(void)
{
    const uint64_t counter0 =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIT_COUNTER0);
    const uint64_t control =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIT_CONTROL);
    const uint64_t nmisc =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_NMISC_PORT);
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    uint8_t first;
    unsigned int i;

    /*
     * Program counter 0 for a periodic square wave and read the count back
     * through a counter-latch command: an unbacked port would answer 0xff to
     * both halves, which is not a count this counter can hold (it was loaded
     * with 0x1000 and only counts down).
     */
    qtest_writeb(qts, control, 0x36);           /* counter 0, LSB+MSB, mode 3 */
    qtest_writeb(qts, counter0, 0x00);
    qtest_writeb(qts, counter0, 0x10);          /* initial count 0x1000 */
    qtest_writeb(qts, control, 0x00);           /* latch counter 0 */
    {
        uint8_t lsb = qtest_readb(qts, counter0);
        uint8_t msb = qtest_readb(qts, counter0);

        g_assert_cmpuint((msb << 8) | lsb, <=, 0x1000);
    }
    /* Modes X10 and X11 are 2 and 3 (SSDM 11.2.3.1). */
    qtest_writeb(qts, control, 0x3e);
    qtest_writeb(qts, control, 0xe2);           /* read back the status */
    g_assert_cmphex(qtest_readb(qts, counter0) & 0x0e, ==, 0x06);

    /* Nmisc: bits 3:0 are stored, and the status bits above them are not. */
    qtest_writeb(qts, nmisc, 0x0f);
    g_assert_cmphex(qtest_readb(qts, nmisc) & 0x0f, ==, 0x0f);
    qtest_writeb(qts, nmisc, 0x00);
    g_assert_cmphex(qtest_readb(qts, nmisc) & 0x0f, ==, 0x00);
    /* Bit 7 (latched SERR#) and bit 6 (reserved) read zero. */
    g_assert_cmphex(qtest_readb(qts, nmisc) & 0xc0, ==, 0x00);

    /*
     * The refresh toggle must actually toggle: the vendor firmware times a
     * delay by waiting for a full 0->1->0 period, and a port stuck at either
     * value hangs it.  Clock the guest forward rather than spinning.
     */
    first = qtest_readb(qts, nmisc) & IA64_NMISC_REFRESH;
    for (i = 0; i < 100; i++) {
        qtest_clock_step(qts, 20000);
        if ((qtest_readb(qts, nmisc) & IA64_NMISC_REFRESH) != first) {
            break;
        }
    }
    g_assert_cmpuint(i, <, 100);

    /*
     * Bit 5 follows counter 2's output, and port 0x61 bit 0 is that counter's
     * gate -- the speaker path.  Run it in mode 3 with a short count and step
     * the clock: the output must be seen both high and low, which open bus
     * (stuck at 1) cannot do.
     */
    {
        const uint64_t counter2 =
            IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x42);
        bool seen_high = false;
        bool seen_low = false;

        qtest_writeb(qts, control, 0xb6);       /* counter 2, LSB+MSB, mode 3 */
        qtest_writeb(qts, counter2, 0x20);
        qtest_writeb(qts, counter2, 0x00);      /* initial count 0x20 */
        qtest_writeb(qts, nmisc, 0x01);         /* gate the counter on */
        for (i = 0; i < 200; i++) {
            if (qtest_readb(qts, nmisc) & IA64_NMISC_TIMER2_OUT) {
                seen_high = true;
            } else {
                seen_low = true;
            }
            if (seen_high && seen_low) {
                break;
            }
            qtest_clock_step(qts, 10000);
        }
        g_assert_true(seen_high);
        g_assert_true(seen_low);
    }
    qtest_quit(qts);

    /* zx1 models no south bridge, so the port is unclaimed: open bus. */
    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmphex(qtest_readb(qts, nmisc), ==, 0xff);
    qtest_quit(qts);
}

/*
 * The path from the counters to the PIC.  Counter 0 drives IRQ 0, which is how
 * a test can put a controlled edge on a PIC input with no CPU to run: mode 0
 * holds the output low while the counter runs and raises it at terminal count,
 * mode 2 is the periodic tick, and mode 4 a one-shot strobe.  Their output
 * shapes matter beyond the tick rate, because a controller that presents a
 * request only while its input is still asserted -- which is what an 8259A
 * does -- can only deliver an interrupt whose source holds the line long
 * enough to acknowledge.
 */
#define IA64_PIC_INTA           0xfefe0000ULL
#define IA64_PIC_CMD            0x20
#define IA64_PIC_DATA           0x21
#define IA64_PIC_VECTOR_BASE    0x08
#define IA64_PIC_SPURIOUS       (IA64_PIC_VECTOR_BASE + 7)
/* 11932 counts of the 1.193182 MHz input, and the nanoseconds they take. */
#define IA64_PIT_100HZ_COUNT    0x2e9c
#define IA64_PIT_100HZ_NS       10002150

static void pic_master_init(QTestState *qts)
{
    const uint64_t cmd =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIC_CMD);
    const uint64_t data =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIC_DATA);

    qtest_writeb(qts, cmd, 0x11);                    /* ICW1: cascade, ICW4 */
    qtest_writeb(qts, data, IA64_PIC_VECTOR_BASE);   /* ICW2: vector base */
    qtest_writeb(qts, data, 0x04);                   /* ICW3: slave on IR2 */
    qtest_writeb(qts, data, 0x01);                   /* ICW4: 8086 mode */
    qtest_writeb(qts, data, 0x00);                   /* OCW1: unmask all */
}

static uint8_t pic_master_irr(QTestState *qts)
{
    const uint64_t cmd =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIC_CMD);

    qtest_writeb(qts, cmd, 0x0a);                    /* OCW3: read IRR */
    return qtest_readb(qts, cmd);
}

static void pic_master_eoi(QTestState *qts)
{
    /* OCW2: non-specific EOI. */
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIC_CMD),
                 0x20);
}

static void pit_counter0_program(QTestState *qts, uint8_t mode, uint16_t count)
{
    const uint64_t control =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIT_CONTROL);
    const uint64_t counter0 =
        IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIT_COUNTER0);

    qtest_writeb(qts, control, 0x30 | (mode << 1));  /* counter 0, LSB+MSB */
    qtest_writeb(qts, counter0, count & 0xff);
    qtest_writeb(qts, counter0, count >> 8);
}

static uint8_t ia64_qpci_bus_number(QPCIBus *bus)
{
    QGenericPCIBus *gbus = container_of(bus, QGenericPCIBus, bus);

    return gbus->ecam_alloc_ptr;
}

static uint8_t ia64_qpci_config_readb(QPCIBus *bus, int devfn,
                                            uint8_t offset)
{
    return ia64_cfg_readb(bus->qts, ia64_qpci_bus_number(bus), devfn >> 3,
                          devfn & 7, offset);
}

static uint16_t ia64_qpci_config_readw(QPCIBus *bus, int devfn,
                                             uint8_t offset)
{
    return ia64_cfg_readw(bus->qts, ia64_qpci_bus_number(bus), devfn >> 3,
                          devfn & 7, offset);
}

static uint32_t ia64_qpci_config_readl(QPCIBus *bus, int devfn,
                                             uint8_t offset)
{
    return ia64_cfg_readl(bus->qts, ia64_qpci_bus_number(bus), devfn >> 3,
                          devfn & 7, offset);
}

static void ia64_qpci_config_writeb(QPCIBus *bus, int devfn,
                                          uint8_t offset, uint8_t value)
{
    ia64_cfg_writeb(bus->qts, ia64_qpci_bus_number(bus), devfn >> 3,
                    devfn & 7, offset, value);
}

static void ia64_qpci_config_writew(QPCIBus *bus, int devfn,
                                          uint8_t offset, uint16_t value)
{
    ia64_cfg_writew(bus->qts, ia64_qpci_bus_number(bus), devfn >> 3,
                    devfn & 7, offset, value);
}

static void ia64_qpci_config_writel(QPCIBus *bus, int devfn,
                                          uint8_t offset, uint32_t value)
{
    ia64_cfg_writel(bus->qts, ia64_qpci_bus_number(bus), devfn >> 3,
                    devfn & 7, offset, value);
}

/*
 * Neither machine has an ECAM window, so the generic host helper's
 * ecam_alloc_ptr only carries the bus number here, and its config accessors
 * go through ia64_cfg_*: CF8/CFC on 460gx, the ioas' pairs on zx1, which is
 * how the tests reach devices behind every root.
 */
static void ia64_qpci_init_on_bus(QGenericPCIBus *gbus, QTestState *qts,
                                  unsigned int bus)
{
    qpci_init_generic(gbus, qts, NULL, false);
    gbus->ecam_alloc_ptr = bus;
    gbus->gpex_pio_base = IA64_LEGACY_IO_BASE;
    gbus->bus.config_readb = ia64_qpci_config_readb;
    gbus->bus.config_readw = ia64_qpci_config_readw;
    gbus->bus.config_readl = ia64_qpci_config_readl;
    gbus->bus.config_writeb = ia64_qpci_config_writeb;
    gbus->bus.config_writew = ia64_qpci_config_writew;
    gbus->bus.config_writel = ia64_qpci_config_writel;
}

static void ia64_qpci_init(QGenericPCIBus *gbus, QTestState *qts)
{
    ia64_qpci_init_on_bus(gbus, qts, 0);
}

/*
 * The counters have to be clocked, and QEMU_CLOCK_VIRTUAL only runs while the
 * machine is running, so these tests must not pass -S.
 */
static QTestState *ia64_vpc_start_running(void)
{
    return qtest_init("-machine 460gx -cpu merced -m 256M");
}

/*
 * Withdrawing unacknowledged requests only works if the sources hold their
 * line the way the hardware does.  Counter 0 in mode 2 is the periodic tick:
 * its output is high for the whole period bar one input clock, so every tick
 * is still there to acknowledge.  A strobe (mode 4) idles high and pulses low
 * for one clock, so its interrupt is the edge at the end of the pulse and the
 * line is asserted from then on -- modelled upside down, as a 838ns high
 * pulse, the strobe would be gone before anything could take it.
 */
static void test_460gx_pit_ticks_survive(void)
{
    QTestState *qts = ia64_vpc_start_running();
    unsigned int i;

    pic_master_init(qts);
    pic_master_eoi(qts);

    pit_counter0_program(qts, 2, IA64_PIT_100HZ_COUNT);
    for (i = 0; i < 10; i++) {
        qtest_clock_step(qts, IA64_PIT_100HZ_NS);
        g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==,
                        IA64_PIC_VECTOR_BASE);
        pic_master_eoi(qts);
    }

    /*
     * Leave the line low first, so the strobe's rising edge is the one the
     * counter makes rather than one left over from the mode 0 run.
     */
    pit_counter0_program(qts, 0, IA64_PIT_100HZ_COUNT);
    pit_counter0_program(qts, 4, IA64_PIT_100HZ_COUNT);
    g_assert_cmphex(pic_master_irr(qts) & 0x01, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==, IA64_PIC_VECTOR_BASE);
    pic_master_eoi(qts);

    qtest_clock_step(qts, IA64_PIT_100HZ_NS);
    g_assert_cmphex(pic_master_irr(qts) & 0x01, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==, IA64_PIC_VECTOR_BASE);
    pic_master_eoi(qts);

    qtest_quit(qts);
}

/*
 * The same counter read back through the status command, whose top bit is OUT.
 * A rate generator idles high and drops for a single input clock just before
 * the reload, so a sample taken at any ordinary moment reads high; the notch is
 * one 838ns clock, which the counter's own timer deadlines step straight onto.
 * Modelled the other way up -- low, with OUT high only at the instant of the
 * reload -- every sample reads low instead, which is what the status byte and
 * Nmisc bit 5 used to report.
 */
#define IA64_PIT_READBACK_STATUS_C0     0xe2
#define IA64_PIT_STATUS_OUT             0x80

static uint8_t pit_counter0_status(QTestState *qts)
{
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_PIT_CONTROL),
                 IA64_PIT_READBACK_STATUS_C0);
    return qtest_readb(qts, IA64_LEGACY_IO_BASE +
                       ia64_sparse_io_offset(IA64_PIT_COUNTER0));
}

static void test_460gx_pit_mode2_out_level(void)
{
    QTestState *qts = ia64_vpc_start_running();
    bool seen_low = false;
    unsigned int i;

    /*
     * High from the moment the counter is programmed, not from its first
     * terminal count.
     */
    pit_counter0_program(qts, 2, IA64_PIT_100HZ_COUNT);
    g_assert_cmphex(pit_counter0_status(qts) & IA64_PIT_STATUS_OUT, ==,
                    IA64_PIT_STATUS_OUT);

    /* Nine samples spread over the period, all of them clear of the notch. */
    for (i = 0; i < 9; i++) {
        qtest_clock_step(qts, IA64_PIT_100HZ_NS / 10);
        g_assert_cmphex(pit_counter0_status(qts) & IA64_PIT_STATUS_OUT, ==,
                        IA64_PIT_STATUS_OUT);
    }

    /* The notch is still there: the counter's own deadlines land on it. */
    for (i = 0; i < 8 && !seen_low; i++) {
        qtest_clock_step_next(qts);
        seen_low = (pit_counter0_status(qts) & IA64_PIT_STATUS_OUT) == 0;
    }
    g_assert_true(seen_low);

    qtest_quit(qts);
}

/*
 * An 8259A presents a request only while the edge latch is set *and* the input
 * is still asserted: a latched edge whose input goes away before the
 * acknowledge leaves nothing to report, which is why the part answers a
 * spurious IR7 instead (SSDM 15.2.5, "the IRQ inputs must remain active until
 * after the falling edge of the first INTA#").  Firmware depends on it -- the
 * vendor i2000 CSM masks the IDE interrupt and polls the IRR for it, so a
 * request that stayed latched for the rest of the boot made every wait after
 * the first return immediately, and every ATAPI read after the first fail.
 */
static void test_460gx_pic_edge_withdrawal(void)
{
    QTestState *qts = ia64_vpc_start_running();

    pic_master_init(qts);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==, IA64_PIC_SPURIOUS);
    pic_master_eoi(qts);

    /*
     * Mode 0 gives a clean edge: the output sits low while the counter runs
     * and goes high at terminal count, and reloading the count drops it again.
     */
    pit_counter0_program(qts, 0, IA64_PIT_100HZ_COUNT);
    g_assert_cmphex(pic_master_irr(qts) & 0x01, ==, 0x00);
    qtest_clock_step(qts, IA64_PIT_100HZ_NS);
    g_assert_cmphex(pic_master_irr(qts) & 0x01, ==, 0x01);

    /* The input goes away with the request still unacknowledged. */
    pit_counter0_program(qts, 0, IA64_PIT_100HZ_COUNT);
    g_assert_cmphex(pic_master_irr(qts) & 0x01, ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==, IA64_PIC_SPURIOUS);
    pic_master_eoi(qts);

    /* The edge latch re-arms with it, so the next assertion is a request. */
    qtest_clock_step(qts, IA64_PIT_100HZ_NS);
    g_assert_cmphex(pic_master_irr(qts) & 0x01, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==, IA64_PIC_VECTOR_BASE);
    pic_master_eoi(qts);

    qtest_quit(qts);
}

/*
 * In Special Mask Mode a non-specific EOI passes over an in-service level
 * that IMR masks (SSDM 15.2.2.1): with IR 0 masked it ends IR 4.
 */
static void sio_start_uart1(QTestState *qts);

static void test_460gx_pic_special_mask_eoi(void)
{
    const uint64_t cmd = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x20);
    const uint64_t imr = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x21);
    QTestState *qts = ia64_vpc_start_running();

    sio_start_uart1(qts);
    pic_master_init(qts);
    qtest_readb(qts, IA64_PIC_INTA);
    pic_master_eoi(qts);
    pit_counter0_program(qts, 0, IA64_PIT_100HZ_COUNT);
    qtest_clock_step(qts, IA64_PIT_100HZ_NS);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==, IA64_PIC_VECTOR_BASE);

    qtest_writeb(qts, imr, 0x01);
    qtest_writeb(qts, cmd, 0x68);       /* OCW3: set special mask mode */
    /* COM1's transmitter interrupt: IER bit 1 with MCR OUT2. */
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3fc), 8);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3f9), 2);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==,
                    IA64_PIC_VECTOR_BASE + 4);
    qtest_writeb(qts, cmd, 0x0b);       /* OCW3: read ISR */
    g_assert_cmphex(qtest_readb(qts, cmd), ==, 0x11);
    qtest_writeb(qts, cmd, 0x20);
    g_assert_cmphex(qtest_readb(qts, cmd), ==, 0x01);
    qtest_quit(qts);
}

/*
 * ICW1 bit 3 (LTIM) is disabled in the bridge, the ELCRs replace it (SSDM
 * 11.2.2.1): an input that stays high gives one request.
 */
static void test_460gx_pic_ltim_disabled(void)
{
    const uint64_t cmd = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x20);
    const uint64_t data = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x21);
    QTestState *qts = ia64_vpc_start_running();

    qtest_writeb(qts, cmd, 0x19);
    qtest_writeb(qts, data, IA64_PIC_VECTOR_BASE);
    qtest_writeb(qts, data, 0x04);
    qtest_writeb(qts, data, 0x01);
    qtest_writeb(qts, data, 0x00);
    pit_counter0_program(qts, 0, IA64_PIT_100HZ_COUNT);
    qtest_clock_step(qts, IA64_PIT_100HZ_NS);
    g_assert_cmphex(qtest_readb(qts, IA64_PIC_INTA), ==, IA64_PIC_VECTOR_BASE);
    g_assert_cmphex(pic_master_irr(qts) & 0x01, ==, 0x00);
    qtest_quit(qts);
}

/*
 * A drive asserts INTRQ when it clears BSY at the end of a command (ATA/ATAPI-5
 * 9.7).  The 82468GX channels show the BSY cycle the SDV firmware polls for
 * after each command, so a command that completes at once must hold its
 * interrupt until that cycle is over: a host that reads status only after
 * INTRQ -- Linux reads the alternate status first and drops an interrupt
 * whose drive still reads busy -- must never see BSY after it.  The cycle ends
 * at the first status read, which still sees BSY, or after a short time.
 * IRQ 14 reaches the slave 8259, whose IRR shows the asserted line.
 */
#define IA64_IDE_PRI_CMD        0x1f0
#define IA64_IDE_PRI_CTL        0x3f6
#define IA64_PIC2_CMD           0xa0
#define IA64_PIC2_DATA          0xa1
#define IA64_PIC2_IRQ14         0x40

static void ide_pri_outb(QTestState *qts, uint16_t port, uint8_t val)
{
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port), val);
}

static uint8_t ide_pri_inb(QTestState *qts, uint16_t port)
{
    return qtest_readb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port));
}

static uint8_t pic_slave_irr(QTestState *qts)
{
    ide_pri_outb(qts, IA64_PIC2_CMD, 0x0a);          /* OCW3: read IRR */
    return ide_pri_inb(qts, IA64_PIC2_CMD);
}

static void test_460gx_ide_irq_after_bsy(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M "
                                     "-drive if=ide,index=0,media=disk,"
                                     "driver=null-co");
    int pass;

    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    pic_master_init(qts);
    ide_pri_outb(qts, IA64_PIC2_CMD, 0x11);          /* ICW1 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x70);         /* ICW2 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x02);         /* ICW3: on master IR2 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x01);         /* ICW4 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x00);

    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x08);       /* nIEN clear */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 6, 0xa0);   /* device 0 */
    ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);
    g_assert_cmphex(pic_slave_irr(qts) & IA64_PIC2_IRQ14, ==, 0);

    for (pass = 0; pass < 2; pass++) {
        /* CHECK POWER MODE completes inside the command write. */
        ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0xe5);
        g_assert_cmphex(pic_slave_irr(qts) & IA64_PIC2_IRQ14, ==, 0);
        if (pass == 0) {
            /* A polling host: the first read sees BSY, then the interrupt. */
            g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x80, ==,
                            0x80);
        } else {
            /* An interrupt-driven host reads nothing until INTRQ. */
            qtest_clock_step(qts, 2 * 1000 * 1000);
        }
        g_assert_cmphex(pic_slave_irr(qts) & IA64_PIC2_IRQ14, ==,
                        IA64_PIC2_IRQ14);
        g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL), ==, 0x50);
        g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7), ==, 0x50);
        g_assert_cmphex(pic_slave_irr(qts) & IA64_PIC2_IRQ14, ==, 0);
    }

    qtest_quit(qts);
}

/*
 * A software reset ends a pending interrupt and does not raise one when it
 * is done (ATA-6 6.3, 9.2).  EXECUTE DEVICE DIAGNOSTIC does, for a disk and
 * for a packet device (9.10).
 */
static void ide_srst_no_interrupt(const char *media)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M "
                                     "-drive if=ide,index=0,media=%s,"
                                     "driver=null-co", media);
    unsigned int i;

    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    pic_master_init(qts);
    ide_pri_outb(qts, IA64_PIC2_CMD, 0x11);          /* ICW1 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x70);         /* ICW2 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x02);         /* ICW3: on master IR2 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x01);         /* ICW4 */
    ide_pri_outb(qts, IA64_PIC2_DATA, 0x00);

    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0a);       /* nIEN */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 6, 0xa0);   /* device 0 */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0xe5);
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x80, ==, 0);

    /* The interrupt is pending; SRST clears nIEN in the same write. */
    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0c);
    g_assert_cmphex(pic_slave_irr(qts) & IA64_PIC2_IRQ14, ==, 0);
    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x08);
    for (i = 0; i < 1000 &&
         (ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x80); i++) {
        /* The reset runs from a bottom half between two qtest commands. */
    }
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x80, ==, 0);
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(pic_slave_irr(qts) & IA64_PIC2_IRQ14, ==, 0);

    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0x90);
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(pic_slave_irr(qts) & IA64_PIC2_IRQ14, ==,
                    IA64_PIC2_IRQ14);
    qtest_quit(qts);
}

static void test_460gx_ide_srst_no_interrupt(void)
{
    ide_srst_no_interrupt("disk");
    ide_srst_no_interrupt("cdrom");
}

/*
 * The drive reports accelerated DRQ, so after PACKET (A0h) it shows BSY for at
 * most 50 us and then DRQ for the command packet (SFF-8020i rev 2.6 7.1.7.1,
 * 5.16).  Other commands keep the longer BSY cycle the SDV firmware polls for.
 */
static void test_460gx_atapi_packet_drq(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M "
                                     "-drive if=ide,index=0,media=cdrom,"
                                     "driver=null-co");
    int i;

    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0a);       /* nIEN */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 6, 0xa0);   /* device 0 */
    ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);

    /* Inside 50 us the first read sees BSY, the next one DRQ. */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0xa0);
    qtest_clock_step(qts, 40 * 1000);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x88, ==, 0x80);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x88, ==, 0x08);
    for (i = 0; i < 6; i++) {                        /* TEST UNIT READY */
        qtest_writew(qts, IA64_LEGACY_IO_BASE +
                     ia64_sparse_io_offset(IA64_IDE_PRI_CMD), 0);
    }
    ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);

    /* After 50 us the first read already sees DRQ and no BSY. */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0xa0);
    qtest_clock_step(qts, 60 * 1000);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x88, ==, 0x08);
    for (i = 0; i < 6; i++) {
        qtest_writew(qts, IA64_LEGACY_IO_BASE +
                     ia64_sparse_io_offset(IA64_IDE_PRI_CMD), 0);
    }
    ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);

    /* IDENTIFY PACKET DEVICE keeps its BSY cycle past 50 us. */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0xa1);
    qtest_clock_step(qts, 60 * 1000);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x80, ==, 0x80);

    qtest_quit(qts);
}

/*
 * ATAPI replies in PIO.  READ TOC takes the format from byte 2, and from byte
 * 9 only when byte 2 is 0 (SFF-8020i rev 2.6 10.8.19).  A reply can have an
 * odd length, and its last data register read then ends it (5.4), also with
 * 32-bit reads.
 */
static void ide_pri_packet_send(QTestState *qts, const uint8_t cdb[12])
{
    const uint64_t data = IA64_LEGACY_IO_BASE +
                          ia64_sparse_io_offset(IA64_IDE_PRI_CMD);
    unsigned int i;

    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 1, 0x00);
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 4, 0xfe);
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 5, 0xff);
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0xa0);
    ide_pri_inb(qts, IA64_IDE_PRI_CTL);
    for (i = 0; i < 12; i += 2) {
        qtest_writew(qts, data, lduw_le_p(cdb + i));
    }
    ide_pri_inb(qts, IA64_IDE_PRI_CTL);
}

static uint8_t ide_pri_packet(QTestState *qts, const uint8_t cdb[12],
                              uint8_t *reply, unsigned int len,
                              unsigned int width)
{
    const uint64_t data = IA64_LEGACY_IO_BASE +
                          ia64_sparse_io_offset(IA64_IDE_PRI_CMD);
    unsigned int i, j;

    ide_pri_packet_send(qts, cdb);
    if (!(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x08)) {
        return ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);
    }
    g_assert_cmpuint(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 4) |
                     ide_pri_inb(qts, IA64_IDE_PRI_CMD + 5) << 8, ==, len);
    for (i = 0; i < len; i += width) {
        uint32_t value = width == 4 ? qtest_readl(qts, data) :
                                      qtest_readw(qts, data);

        for (j = 0; j < width && i + j < len; j++) {
            reply[i + j] = value >> (8 * j);
        }
    }
    return ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);
}

static void test_460gx_atapi_replies(void)
{
    static const uint8_t sense[12] = { 0x03, 0, 0, 0, 18 };
    static const uint8_t inquiry[12] = { 0x12, 0, 0, 0, 5 };
    static const uint8_t toc_byte2[12] = { 0x43, 0, 1, 0, 0, 0, 0, 0, 12 };
    static const uint8_t toc_byte9[12] = { 0x43, 0, 0, 0, 0, 0, 0, 0, 12,
                                           0x40 };
    static const uint8_t toc_both[12] = { 0x43, 0, 1, 0, 0, 0, 0, 0, 12,
                                          0x80 };
    static const uint8_t *const session[] = { toc_byte2, toc_byte9, toc_both };
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M "
                                     "-drive if=ide,index=0,media=cdrom,"
                                     "driver=null-co,read-zeroes=on");
    uint8_t reply[18];
    unsigned int i;

    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0a);       /* nIEN */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 6, 0xa0);   /* device 0 */
    ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);

    g_assert_cmphex(ide_pri_packet(qts, inquiry, reply, 5, 2) & 0x89, ==, 0);
    g_assert_cmphex(reply[0], ==, 0x05);
    g_assert_cmphex(ide_pri_packet(qts, inquiry, reply, 5, 4) & 0x89, ==, 0);
    g_assert_cmphex(ide_pri_packet(qts, sense, reply, 18, 4) & 0x89, ==, 0);
    g_assert_cmphex(reply[0] & 0x7f, ==, 0x70);
    g_assert_cmphex(reply[7], ==, 10);

    for (i = 0; i < ARRAY_SIZE(session); i++) {
        g_assert_cmphex(ide_pri_packet(qts, session[i], reply, 12, 2) & 0x89,
                        ==, 0);
        g_assert_cmphex(reply[1], ==, 0x0a);
        g_assert_cmphex(reply[2], ==, 0x01);
        g_assert_cmphex(reply[3], ==, 0x01);
    }
    qtest_quit(qts);
}

/* A machine with a CD-ROM drive as primary master, selected and polled */
static QTestState *ide_pri_cdrom_start(const char *disc)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M "
                                     "-blockdev driver=null-co,read-zeroes=on,"
                                     "node-name=cdnode,read-only=on%s "
                                     "-device ide-cd,bus=ide.0,unit=0,id=cd0,"
                                     "drive=cdnode", disc);

    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0a);       /* nIEN */
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 6, 0xa0);   /* device 0 */
    ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7);
    return qts;
}

/* The command ends without data, and with this key, ASC and ASCQ. */
static void ide_pri_expect_sense(QTestState *qts, const uint8_t cdb[12],
                                 uint8_t key, uint8_t asc, uint8_t ascq)
{
    static const uint8_t request_sense[12] = { 0x03, 0, 0, 0, 18 };
    uint8_t sense[18];

    g_assert_cmphex(ide_pri_packet(qts, cdb, NULL, 0, 2) & 0xc9, ==,
                    key ? 0x41 : 0x40);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 1), ==, key << 4);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 2) & 0x07, ==, 0x03);
    if (key) {
        g_assert_cmphex(ide_pri_packet(qts, request_sense, sense, 18, 2) &
                        0x89, ==, 0);
        g_assert_cmphex(sense[2], ==, key);
        g_assert_cmphex(sense[12], ==, asc);
        g_assert_cmphex(sense[13], ==, ascq);
    }
}

static void ide_pri_clear_unit_attention(QTestState *qts)
{
    static const uint8_t ready[12] = { 0x00 };

    ide_pri_expect_sense(qts, ready, 0x06, 0x29, 0x00);
    ide_pri_expect_sense(qts, ready, 0, 0, 0);
}

/* The command replies with exactly these bytes. */
static void ide_pri_expect_reply(QTestState *qts, const uint8_t cdb[12],
                                 const uint8_t *expected, unsigned int len)
{
    g_autofree uint8_t *reply = g_malloc(len);

    g_assert_cmphex(ide_pri_packet(qts, cdb, reply, len, 2) & 0xc9, ==, 0x40);
    g_assert_cmpmem(reply, len, expected, len);
}

/* MODE SELECT(10) of a list */
static void ide_pri_mode_select(QTestState *qts, const uint8_t *list,
                                unsigned int len)
{
    const uint64_t data = IA64_LEGACY_IO_BASE +
                          ia64_sparse_io_offset(IA64_IDE_PRI_CMD);
    const uint8_t cdb[12] = { 0x55, 0x10, 0, 0, 0, 0, 0, 0, len };
    unsigned int i;

    /* The drive asks for the list as data from the host. */
    ide_pri_packet_send(qts, cdb);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x89, ==, 0x08);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 2) & 0x07, ==, 0x00);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 4), ==, len);
    for (i = 0; i < len; i += 2) {
        qtest_writew(qts, data, lduw_le_p(list + i));
    }
}

/*
 * The state of the CD-ROM drive over its resets (SFF-8020i rev 2.6 6.1, 6.3,
 * 10.6): a power-on leaves a unit attention, and SRST and DEVICE RESET keep a
 * media change, the door lock and the mode pages.  DEVICE RESET also keeps
 * the DRV bit (6.2).
 */
static void test_460gx_atapi_resets(void)
{
    static const uint8_t ready[12] = { 0x00 };
    static const uint8_t inquiry[12] = { 0x12, 0, 0, 0, 5 };
    static const uint8_t lock[12] = { 0x1e, 0, 0, 0, 1 };
    static const uint8_t unlock[12] = { 0x1e };
    static const uint8_t eject[12] = { 0x1b, 0, 0, 0, 2 };
    static const uint8_t sense_retries[12] = { 0x5a, 0, 1, 0, 0, 0, 0, 0, 16 };
    static const uint8_t retries[16] = { 0, 0, 0, 0, 0, 0, 0, 0,
                                         0x01, 0x06, 0x20, 0x09 };
    static const uint8_t kept[16] = { 0, 14, 1, 0, 0, 0, 0, 0,
                                      0x01, 0x06, 0x20, 0x09 };
    static const uint8_t defaults[16] = { 0, 14, 1, 0, 0, 0, 0, 0,
                                          0x01, 0x06, 0x00, 0x05 };
    QTestState *qts = ide_pri_cdrom_start(",size=104857600");
    uint8_t reply[5];
    int pass, i;

    /* INQUIRY runs and leaves the unit attention. */
    g_assert_cmphex(ide_pri_packet(qts, inquiry, reply, 5, 2) & 0xc9, ==,
                    0x40);
    ide_pri_clear_unit_attention(qts);

    ide_pri_mode_select(qts, retries, sizeof(retries));
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7) & 0xc9, ==, 0x40);

    for (pass = 0; pass < 2; pass++) {
        ide_pri_expect_sense(qts, lock, 0, 0, 0);
        qtest_qmp_assert_success(qts, "{ 'execute': 'blockdev-open-tray',"
                                 " 'arguments': { 'id': 'cd0',"
                                 " 'force': true } }");
        qtest_qmp_assert_success(qts, "{ 'execute': 'blockdev-close-tray',"
                                 " 'arguments': { 'id': 'cd0' } }");
        ide_pri_expect_sense(qts, lock, 0x02, 0x3a, 0x00);
        if (pass == 0) {
            ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0e);
            ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0a);
            for (i = 0; i < 1000 &&
                 (ide_pri_inb(qts, IA64_IDE_PRI_CTL) & 0x80); i++) {
                /* The reset runs from a bottom half. */
            }
        } else {
            ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0x08);
        }
        g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 1), ==, 0x01);
        g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 4), ==, 0x14);
        g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 5), ==, 0xeb);
        ide_pri_expect_sense(qts, ready, 0x06, 0x28, 0x00);
        ide_pri_expect_sense(qts, ready, 0, 0, 0);
        ide_pri_expect_reply(qts, sense_retries, kept, sizeof(kept));

        ide_pri_expect_sense(qts, lock, 0, 0, 0);
        ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0x08);
        ide_pri_inb(qts, IA64_IDE_PRI_CTL);
        ide_pri_expect_sense(qts, eject, 0x02, 0x53, 0x02);
        ide_pri_expect_sense(qts, unlock, 0, 0, 0);
    }

    qtest_system_reset(qts);
    ia64_sdv_assign_bars(qts);
    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0a);
    ide_pri_clear_unit_attention(qts);
    ide_pri_expect_reply(qts, sense_retries, defaults, sizeof(defaults));
    qtest_quit(qts);

    qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M "
                         "-drive if=ide,index=0,media=cdrom,driver=null-co "
                         "-drive if=ide,index=1,media=cdrom,driver=null-co");
    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    ide_pri_outb(qts, IA64_IDE_PRI_CTL, 0x0a);
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 6, 0xb0);
    ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, 0x08);
    ide_pri_inb(qts, IA64_IDE_PRI_CTL);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 6) & 0x10, ==, 0x10);
    qtest_quit(qts);
}

/*
 * The mandatory packet commands and the replies of the CD-ROM drive that hold
 * more than one form (SFF-8020i rev 2.6 10.8, MMC-3 5.5, 5.6), and the
 * mandatory power commands (Table 18).
 */
static void test_460gx_atapi_commands(void)
{
    static const uint8_t power[] = { 0xe0, 0xe1, 0xe5, 0xe6 };
    static const uint8_t session_msf[12] = { 0x43, 2, 1, 0, 0, 0, 0, 0, 12 };
    static const uint8_t session_reply[12] = { 0, 10, 1, 1, 0, 0x14, 1, 0,
                                               0, 0, 2, 0 };
    static const uint8_t header_msf[12] = { 0x44, 2, 0, 0, 0x03, 0xe8, 0, 0,
                                            8 };
    static const uint8_t header_reply[8] = { 1, 0, 0, 0, 0, 0, 15, 25 };
    static const uint8_t seek[12] = { 0x2b, 0, 0, 0, 0x03, 0xe8 };
    static const uint8_t position[12] = { 0x42, 0, 0x40, 1, 0, 0, 0, 0, 16 };
    static const uint8_t position_reply[16] = { 0, 0x15, 0, 12, 1, 0x14, 1, 1,
                                                0, 0, 0x03, 0xe8,
                                                0, 0, 0x03, 0xe8 };
    static const uint8_t status_only[12] = { 0x42, 0, 0, 1, 0, 0, 0, 0, 4 };
    static const uint8_t status_reply[4] = { 0, 0x15 };
    static const uint8_t stop[12] = { 0x4e };
    static const uint8_t pages[12] = { 0x5a, 0, 0x3f, 0, 0, 0, 0, 0, 62 };
    static const uint8_t mask[12] = { 0x5a, 0, 0x4e, 0, 0, 0, 0, 0, 24 };
    static const uint8_t mask_reply[24] = {
        0, 22, 1, 0, 0, 0, 0, 0, 0x0e, 0x0e, 0x02, 0, 0, 0, 0, 0,
        0x0f, 0xff, 0x0f, 0xff
    };
    static const uint8_t audio[24] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0x0e, 0x0e, 0x04, 0, 0, 0, 0, 75,
        0x01, 0x80, 0x02, 0x80
    };
    static const uint8_t bad_audio[24] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0x0e, 0x0e, 0x04, 0, 0, 0, 0, 60,
        0x01, 0x80, 0x02, 0x80
    };
    static const uint8_t vpd[12] = { 0x12, 1, 0x83, 0, 4 };
    static const uint8_t vpd_reply[4] = { 0x05, 0x83, 0, 96 };
    static const uint8_t core[12] = { 0x46, 2, 0, 1, 0, 0, 0, 0, 64 };
    static const uint8_t core_reply[16] = { 0, 0, 0, 12, 0, 0, 0, 8,
                                            0, 1, 3, 4, 0, 0, 0, 2 };
    static const uint8_t current[12] = { 0x46, 1, 0, 4, 0, 0, 0, 0, 64 };
    static const uint8_t current_reply[28] = {
        0, 0, 0, 24, 0, 0, 0, 8,
        0, 0x10, 1, 8, 0, 0, 8, 0, 0, 1, 1, 0,
        0, 0x1e, 5, 4, 0, 0, 0, 0
    };
    static const uint8_t event_header[12] = { 0x4a, 1, 0, 0, 0x10, 0, 0, 0, 4 };
    static const uint8_t event[12] = { 0x4a, 1, 0, 0, 0x10, 0, 0, 0, 8 };
    static const uint8_t dvd[12] = { 0xad, 0, 0, 0, 0, 0, 0, 0, 0, 20 };
    static const uint8_t dvd_layer1[12] = { 0xad, 0, 0, 0, 0, 0, 1, 0, 0, 20 };
    QTestState *qts = ide_pri_cdrom_start(",size=104857600");
    uint8_t reply[62];
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(power); i++) {
        ide_pri_outb(qts, IA64_IDE_PRI_CMD + 7, power[i]);
        ide_pri_inb(qts, IA64_IDE_PRI_CTL);
        g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7) & 0xc9, ==,
                        0x40);
        if (power[i] == 0xe5) {
            g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 2), ==, 0xff);
        }
    }
    ide_pri_clear_unit_attention(qts);

    ide_pri_expect_reply(qts, session_msf, session_reply, 12);
    ide_pri_expect_reply(qts, header_msf, header_reply, 8);
    ide_pri_expect_sense(qts, seek, 0, 0, 0);
    ide_pri_expect_reply(qts, position, position_reply, 16);
    ide_pri_expect_reply(qts, status_only, status_reply, 4);
    ide_pri_expect_sense(qts, stop, 0, 0, 0);

    /* Pages 01h, 0Dh, 0Eh and 2Ah of a data CD */
    g_assert_cmphex(ide_pri_packet(qts, pages, reply, 62, 2) & 0xc9, ==, 0x40);
    g_assert_cmphex(reply[1], ==, 60);
    g_assert_cmphex(reply[2], ==, 0x01);
    g_assert_cmphex(reply[8], ==, 0x01);
    g_assert_cmphex(reply[16], ==, 0x0d);
    g_assert_cmphex(reply[24], ==, 0x0e);
    g_assert_cmphex(reply[40], ==, 0x2a);

    /* The volume can change, the blocks for each second cannot. */
    ide_pri_expect_reply(qts, mask, mask_reply, 24);
    ide_pri_mode_select(qts, audio, 24);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7) & 0xc9, ==, 0x40);
    ide_pri_mode_select(qts, bad_audio, 24);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 7) & 0xc9, ==, 0x41);
    g_assert_cmphex(ide_pri_inb(qts, IA64_IDE_PRI_CMD + 1), ==, 0x50);
    g_assert_cmphex(ide_pri_packet(qts, pages, reply, 62, 2) & 0xc9, ==, 0x40);
    g_assert_cmpmem(reply + 24, 16, audio + 8, 16);

    /* A length field does not depend on the allocation length. */
    ide_pri_expect_reply(qts, vpd, vpd_reply, 4);

    /* One feature by its number, then the current ones from 0004h on */
    ide_pri_expect_reply(qts, core, core_reply, 16);
    ide_pri_expect_reply(qts, current, current_reply, 28);

    /* The event stays pending after a request for the header alone. */
    qtest_qmp_assert_success(qts, "{ 'execute': 'blockdev-open-tray',"
                             " 'arguments': { 'id': 'cd0' } }");
    qtest_qmp_assert_success(qts, "{ 'execute': 'blockdev-close-tray',"
                             " 'arguments': { 'id': 'cd0' } }");
    for (i = 0; i < 2; i++) {
        g_assert_cmphex(ide_pri_packet(qts, event_header, reply, 4, 2) & 0xc9,
                        ==, 0x40);
    }
    g_assert_cmphex(ide_pri_packet(qts, event, reply, 8, 2) & 0xc9, ==, 0x40);
    g_assert_cmphex(reply[4], ==, 0x02);
    g_assert_cmphex(ide_pri_packet(qts, event, reply, 8, 2) & 0xc9, ==, 0x40);
    g_assert_cmphex(reply[4], ==, 0x00);
    qtest_quit(qts);

    /* A DVD: the data area starts at sector 30000h, and there is one layer. */
    qts = ide_pri_cdrom_start(",size=4294967296");
    ide_pri_clear_unit_attention(qts);
    g_assert_cmphex(ide_pri_packet(qts, dvd, reply, 20, 2) & 0xc9, ==, 0x40);
    g_assert_cmphex(ldl_be_p(reply + 8), ==, 0x30000);
    g_assert_cmphex(ldl_be_p(reply + 12), ==, 0x30000 + 0x1fffff);
    ide_pri_expect_sense(qts, dvd_layer1, 0x05, 0x24, 0x00);
    qtest_quit(qts);
}

/*
 * READ CD selects fields of the raw Mode 1 sector (MMC-3 5.17, Table 153).
 * The disc is all zero.  The checksum of its sector at LBA 1000 comes from
 * the definitions in ECMA-130 clause 14 and Annex A, not from QEMU's code.
 */
static void test_460gx_atapi_read_cd(void)
{
    static const struct {
        uint8_t type;
        uint8_t fields;
        uint16_t size;
        uint16_t offset;
    } forms[] = {
        { 0x00, 0x10, 2048, 16 },
        { 0x08, 0x18, 2336, 16 },
        { 0x00, 0x20, 4, 12 },
        { 0x00, 0x30, 2052, 12 },
        { 0x00, 0x38, 2340, 12 },
        { 0x00, 0x50, 2048, 16 },
        { 0x00, 0x78, 2340, 12 },
        { 0x00, 0xb0, 2064, 0 },
        { 0x00, 0xb8, 2352, 0 },
        { 0x00, 0x12, 2342, 16 },
        { 0x00, 0xfc, 2648, 0 },
    };
    static const struct {
        uint8_t type;
        uint8_t fields;
        uint8_t channels;
        uint8_t asc;
    } refused[] = {
        { 0x00, 0x90, 0, 0x24 },    /* sync and user data, no header */
        { 0x00, 0x28, 0, 0x24 },    /* header and ECC, no user data */
        { 0x00, 0x16, 0, 0x24 },    /* reserved error field */
        { 0x00, 0x10, 1, 0x24 },    /* sub-channel data */
        { 0x04, 0x10, 0, 0x64 },    /* CD-DA only */
        { 0x0c, 0x10, 0, 0x64 },    /* Mode 2 only */
    };
    static const uint8_t none[12] = { 0xbe, 0, 0, 0, 0, 0, 0, 0, 1, 0x40 };
    static const uint8_t msf[12] = { 0xb9, 0, 0, 0, 15, 25, 0, 15, 26, 0xf8 };
    static const uint8_t msf_empty[12] = { 0xb9, 0, 0, 0, 15, 25, 0, 15, 25,
                                           0xf8 };
    static const uint8_t msf_order[12] = { 0xb9, 0, 0, 0, 15, 25, 0, 15, 24,
                                           0xf8 };
    static const uint8_t msf_pregap[12] = { 0xb9, 0, 0, 0, 1, 0, 0, 2, 1,
                                            0xf8 };
    QTestState *qts = ide_pri_cdrom_start(",size=104857600");
    uint8_t raw[2648], reply[2648];
    g_autofree char *sum = NULL;
    unsigned int i;

    ide_pri_clear_unit_attention(qts);

    memset(raw, 0, sizeof(raw));
    g_assert_cmphex(ide_pri_packet(qts, msf, raw, 2352, 2) & 0xc9, ==, 0x40);
    g_assert_cmphex(ldl_be_p(raw + 12), ==, 0x00152501);
    sum = g_compute_checksum_for_data(G_CHECKSUM_MD5, raw, 2352);
    g_assert_cmpstr(sum, ==, "91baac56f5dcc9352b8e59dc8c1a4225");

    for (i = 0; i < ARRAY_SIZE(forms); i++) {
        const uint8_t cdb[12] = { 0xbe, forms[i].type, 0, 0, 0x03, 0xe8,
                                  0, 0, 1, forms[i].fields };
        unsigned int size = MIN(forms[i].size, 2352 - forms[i].offset);

        if (forms[i].fields & 0x02) {
            size = 2048;
        }
        g_assert_cmphex(ide_pri_packet(qts, cdb, reply, forms[i].size, 2) &
                        0xc9, ==, 0x40);
        g_assert_cmpmem(reply, size, raw + forms[i].offset, size);
        for (; size < forms[i].size; size++) {
            g_assert_cmphex(reply[size], ==, 0);
        }
    }

    for (i = 0; i < ARRAY_SIZE(refused); i++) {
        const uint8_t cdb[12] = { 0xbe, refused[i].type, 0, 0, 0, 0, 0, 0, 1,
                                  refused[i].fields, refused[i].channels };

        ide_pri_expect_sense(qts, cdb, 0x05, refused[i].asc, 0x00);
    }
    ide_pri_expect_sense(qts, none, 0, 0, 0);
    ide_pri_expect_sense(qts, msf_empty, 0, 0, 0);
    ide_pri_expect_sense(qts, msf_order, 0x05, 0x24, 0x00);
    ide_pri_expect_sense(qts, msf_pregap, 0x05, 0x21, 0x00);
    qtest_quit(qts);
}

/*
 * The bus-master IDE registers take byte, word and dword accesses (SSDM
 * 12.3).  Status bits 6:5 are R/W and need no transfer.
 */
#define IA64_IFB_BMIDE_TEST_PORT 0xd000

static void test_460gx_bmide_access_width(void)
{
    const uint64_t base = IA64_LEGACY_IO_BASE +
                          ia64_sparse_io_offset(IA64_IFB_BMIDE_TEST_PORT);
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");

    ia64_cfg_writel(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    PCI_BASE_ADDRESS_4, IA64_IFB_BMIDE_TEST_PORT);
    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_IDE_FUNCTION,
                    PCI_COMMAND, PCI_COMMAND_IO | PCI_COMMAND_MASTER);
    qtest_writeb(qts, base + 2, 0x20);
    g_assert_cmphex(qtest_readb(qts, base + 2), ==, 0x20);
    g_assert_cmphex(qtest_readw(qts, base + 2) & 0xff, ==, 0x20);
    qtest_writew(qts, base + 2, 0x0060);
    g_assert_cmphex(qtest_readb(qts, base + 2), ==, 0x60);
    qtest_writel(qts, base, 0x00400008U);
    g_assert_cmphex(qtest_readb(qts, base), ==, 0x08);
    g_assert_cmphex(qtest_readl(qts, base) & 0x00ff00ffU, ==, 0x00400008U);
    qtest_quit(qts);
}

/*
 * The bridge's RTC is a 256-byte part in two 128-byte banks (SSDM 15.5.1).
 * Ports 0x70/0x71 reach the standard bank.  Ports 0x72/0x73 reach the
 * extended bank only while RTCCFG (function 0, config offset C8h) bit 2 is
 * set; with it clear -- the reset state, and where the vendor firmware leaves
 * it -- they alias the standard bank, which is what lets firmware write its
 * CMOS configuration through one pair and read it back through the other.
 * Bits 4 and 3 lock bytes 38h-3Fh of the extended and standard bank, once,
 * until a hardware reset.
 */
#define IA64_RTC_INDEX          0x70
#define IA64_RTC_DATA           0x71
#define IA64_RTC_EXT_INDEX      0x72
#define IA64_RTC_EXT_DATA       0x73
#define IA64_RTC_SCRATCH        0x40    /* user RAM, outside the lock range */
#define IA64_RTCCFG             0xc8
#define IA64_RTCCFG_UPPER_EN    0x04
#define IA64_RTCCFG_LOCK_UPPER  0x10

static void rtc_bank_write(QTestState *qts, uint16_t index_port,
                           uint8_t index, uint8_t value)
{
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(index_port),
                 index);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(index_port + 1),
                 value);
}

static uint8_t rtc_bank_read(QTestState *qts, uint16_t index_port,
                             uint8_t index)
{
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(index_port),
                 index);
    return qtest_readb(qts,
                       IA64_LEGACY_IO_BASE +
                       ia64_sparse_io_offset(index_port + 1));
}

/*
 * The south bridge's GPIO block (SSDM 11.1.21-22, 11.2.9): 64 bytes of I/O
 * at GPIOBA (D0h) bits 15:6, decoded while GPIOE (D4h) bit 0 is set.  The
 * pins are the sdv board's.
 */
#define IA64_IFB_GPIOBA         0xd0
#define IA64_IFB_GPIOE          0xd4
#define IA64_GPIO_BASE          0x0400

static uint32_t gpio_inl(QTestState *qts, uint16_t port)
{
    return qtest_readl(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port));
}

static void gpio_outl(QTestState *qts, uint16_t port, uint32_t value)
{
    qtest_writel(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port),
                 value);
}

/*
 * The 460gx `nvram=` file keeps the RTC's battery-backed RAM after the flash
 * image: a tag, the standard bank, the extended bank.  The clock comes from
 * -rtc; the rest of both banks, the century byte at 32h with it, survives a
 * restart.  A new battery starts with the century of the -rtc date.
 */
#define IA64_RTC_BATTERY_BANKS  16

static void test_nvram_rtc_battery(void)
{
    const uint64_t image_size = 0x80000;
    g_autofree char *tmpdir = NULL;
    g_autofree char *flash = NULL;
    g_autofree char *quoted_flash = NULL;
    g_autofree char *path = NULL;
    g_autofree char *quoted_path = NULL;
    g_autofree char *contents = NULL;
    g_autoptr(GError) error = NULL;
    const uint8_t *area;
    gsize length = 0;
    QTestState *qts;

    tmpdir = g_dir_make_tmp("ia64-vpc-rtc-XXXXXX", &error);
    g_assert_no_error(error);
    flash = ia64_make_nvram_flash_image(tmpdir);
    quoted_flash = g_shell_quote(flash);
    path = g_build_filename(tmpdir, "nvram.bin", NULL);
    quoted_path = g_shell_quote(path);

    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                      quoted_path, quoted_flash);
    /* A new battery. */
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, 0x03), ==, 0);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x32), ==, 0x20);
    rtc_bank_write(qts, IA64_RTC_INDEX, IA64_RTC_SCRATCH, 0xa5);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x32, 0x19);
    rtc_bank_write(qts, IA64_RTC_EXT_INDEX, 0x03, 0x08);
    /* The area is written when the machine stops. */
    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    qtest_qmp_assert_success(qts, "{ 'execute': 'stop' }");
    g_assert_true(g_file_get_contents(path, &contents, &length, &error));
    g_assert_no_error(error);
    g_assert_cmpuint(length, ==, image_size + IA64_RTC_BATTERY_SIZE);
    area = (const uint8_t *)contents + image_size;
    g_assert_cmpmem(area, 8, "IFB-RTC1", 8);
    g_assert_cmphex(area[IA64_RTC_BATTERY_BANKS + IA64_RTC_SCRATCH], ==, 0xa5);
    g_assert_cmphex(area[IA64_RTC_BATTERY_BANKS + 0x32], ==, 0x19);
    g_assert_cmphex(area[IA64_RTC_BATTERY_BANKS + 128 + 0x03], ==, 0x08);
    qtest_quit(qts);

    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                      quoted_path, quoted_flash);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, IA64_RTC_SCRATCH), ==,
                    0xa5);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x32), ==, 0x19);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, 0x03), ==, 0x08);
    qtest_quit(qts);

    /* A file of the flash alone gets a new battery. */
    g_assert_true(g_file_set_contents(path, contents, image_size, &error));
    g_assert_no_error(error);
    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -S",
                      quoted_path, quoted_flash);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, 0x03), ==, 0);
    qtest_quit(qts);
    g_free(contents);
    contents = NULL;
    g_assert_true(g_file_get_contents(path, &contents, &length, &error));
    g_assert_cmpuint(length, ==, image_size + IA64_RTC_BATTERY_SIZE);

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_unlink(flash), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * A 460gx machine with `nvram=` migrates: the flash and both RTC banks
 * travel in the machine's state, and the destination, started on a new
 * file, leaves them in that file when it stops.
 */
static void test_nvram_migrates(void)
{
    const uint64_t test_value = 0x1122334455667788ULL;
    const uint64_t image_size = 0x80000;
    const uint64_t sector = IA64_NVRAM_BASE - (0x100000000ULL - image_size);
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-vpc-nvram-mig-XXXXXX",
                                             &error);
    g_autofree char *flash = NULL;
    g_autofree char *src_path = NULL;
    g_autofree char *dst_path = NULL;
    g_autofree char *state = NULL;
    g_autofree char *incoming = NULL;
    g_autofree char *quoted_flash = NULL;
    g_autofree char *quoted_src = NULL;
    g_autofree char *quoted_dst = NULL;
    g_autofree char *contents = NULL;
    const uint8_t *area;
    gsize length = 0;
    QTestState *qts;
    unsigned int i;

    g_assert_no_error(error);
    flash = ia64_make_nvram_flash_image(tmpdir);
    quoted_flash = g_shell_quote(flash);
    src_path = g_build_filename(tmpdir, "src.nvram", NULL);
    dst_path = g_build_filename(tmpdir, "dst.nvram", NULL);
    state = g_build_filename(tmpdir, "state", NULL);
    quoted_src = g_shell_quote(src_path);
    quoted_dst = g_shell_quote(dst_path);
    incoming = g_strdup_printf("file:%s", state);

    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M",
                      quoted_src, quoted_flash);
    ia64_460gx_bios_wen(qts, 0x0004);
    ia64_flash_unlock_block(qts, IA64_NVRAM_BASE);
    for (i = 0; i < 8; i++) {
        ia64_flash_program_byte(qts, IA64_NVRAM_BASE + i,
                                (test_value >> (i * 8)) & 0xff);
    }
    qtest_writeb(qts, IA64_NVRAM_BASE, 0xff);        /* read array */
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, test_value);
    rtc_bank_write(qts, IA64_RTC_INDEX, IA64_RTC_SCRATCH, 0xa5);
    rtc_bank_write(qts, IA64_RTC_EXT_INDEX, 0x03, 0x08);
    ia64_migrate_to_file(qts, state);
    qtest_quit(qts);

    qts = qtest_initf("-machine 460gx,nvram=%s -bios %s -m 256M -incoming %s",
                      quoted_dst, quoted_flash, incoming);
    ia64_wait_migration(qts);
    g_assert_cmphex(qtest_readq(qts, IA64_NVRAM_BASE), ==, test_value);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, IA64_RTC_SCRATCH), ==,
                    0xa5);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, 0x03), ==, 0x08);
    qtest_quit(qts);

    g_assert_true(g_file_get_contents(dst_path, &contents, &length, &error));
    g_assert_cmpuint(length, ==, image_size + IA64_RTC_BATTERY_SIZE);
    g_assert_cmphex(ldq_le_p(contents + sector), ==, test_value);
    area = (const uint8_t *)contents + image_size;
    g_assert_cmpmem(area, 8, "IFB-RTC1", 8);
    g_assert_cmphex(area[IA64_RTC_BATTERY_BANKS + IA64_RTC_SCRATCH], ==, 0xa5);
    g_assert_cmphex(area[IA64_RTC_BATTERY_BANKS + 128 + 0x03], ==, 0x08);

    g_assert_cmpint(g_unlink(state), ==, 0);
    g_assert_cmpint(g_unlink(dst_path), ==, 0);
    g_assert_cmpint(g_unlink(src_path), ==, 0);
    g_assert_cmpint(g_unlink(flash), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

static void test_460gx_south_bridge_gpio(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    uint32_t data;

    /*
     * Out of reset the block is not decoded: open bus, and also above port
     * FFFh, where the sparse window's own region covers the ports.
     */
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 4), ==, 0xffffffff);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 0x8004), ==, 0xffffffff);

    /*
     * GPIOBA reads back as written, with the I/O indicator in bit 0:
     * bios130.BIN takes the port of its GPIO accesses from the read-back
     * (run-time 0x3FEB87BC).
     */
    ia64_cfg_writel(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_IFB_GPIOBA,
                    IA64_GPIO_BASE);
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_IFB_GPIOE, 1);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_460GX_IFB_SLOT, 0,
                                   IA64_IFB_GPIOBA), ==, IA64_GPIO_BASE | 1);

    /* Every pin an input: GP Data reads the pins, reserved bits read 0. */
    data = gpio_inl(qts, IA64_GPIO_BASE + 4);
    g_assert_cmphex(data & ~0x1f0f01ffu, ==, 0);
    g_assert_cmphex(data & 0x1ff, ==, 0x1ff);
    /* The board's J29 in NORM: GPIO[13] and GPIO[18] are not both high. */
    g_assert_cmphex(data & (BIT(19) | BIT(24)), !=, BIT(19) | BIT(24));

    /* GP Invert applies to the dedicated pins only. */
    gpio_outl(qts, IA64_GPIO_BASE + 0x14, 0xffffffff);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 0x14), ==, 0x1ff);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 4) & 0x1ff, ==, 0);
    gpio_outl(qts, IA64_GPIO_BASE + 0x14, 0);

    /* Outputs hold what is written; inputs ignore writes. */
    gpio_outl(qts, IA64_GPIO_BASE + 0, 0x0e000000);
    gpio_outl(qts, IA64_GPIO_BASE + 4, 0);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 4) & 0x0e000000, ==, 0);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 4) & 0x1ff, ==, 0x1ff);
    gpio_outl(qts, IA64_GPIO_BASE + 4, 0x0f0f0000);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 4) & 0x0e000000, ==,
                    0x0e000000);

    /* GP Lock freezes a locked output and cannot be cleared by software. */
    gpio_outl(qts, IA64_GPIO_BASE + 0x10, BIT(25));
    gpio_outl(qts, IA64_GPIO_BASE + 0x10, 0);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 0x10), ==, BIT(25));
    gpio_outl(qts, IA64_GPIO_BASE + 4, 0);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 4) & 0x0e000000, ==,
                    BIT(25));

    /* GP Pull-up resets to 3FFh and keeps bits 9:0 only. */
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 0x28), ==, 0x3ff);
    gpio_outl(qts, IA64_GPIO_BASE + 0x28, 0x1fff01ff);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 0x28), ==, 0x1ff);

    /* The block follows GPIOBA. */
    ia64_cfg_writel(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_IFB_GPIOBA, 0x0440);
    g_assert_cmphex(gpio_inl(qts, 0x0440 + 0x28), ==, 0x1ff);
    g_assert_cmphex(gpio_inl(qts, IA64_GPIO_BASE + 0x28), ==, 0xffffffff);

    /* GPIOE clear: open bus again. */
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_IFB_GPIOE, 0);
    g_assert_cmphex(gpio_inl(qts, 0x0440 + 4), ==, 0xffffffff);
    qtest_quit(qts);
}

/*
 * The HP i2000 firmware's EFI GetTime stores 00 in the century byte and puts
 * the old value back on every call, and the XP loader counts seconds by
 * polling GetTime.  Writes to the calendar bytes must leave the divider chain
 * alone, or a poll faster than once a second holds the clock on one second.
 */
static void test_460gx_rtc_writes_keep_divider_phase(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S "
                                 "-rtc clock=vm");
    uint8_t before, century;
    int i;

    before = rtc_bank_read(qts, IA64_RTC_INDEX, 0x00);
    century = rtc_bank_read(qts, IA64_RTC_INDEX, 0x32);
    for (i = 0; i < 300; i++) {
        rtc_bank_write(qts, IA64_RTC_INDEX, 0x32, 0x00);
        rtc_bank_write(qts, IA64_RTC_INDEX, 0x32, century);
        qtest_clock_step(qts, 10 * 1000 * 1000);
    }
    g_assert_cmpuint(bcd(rtc_bank_read(qts, IA64_RTC_INDEX, 0x00)), ==,
                     (bcd(before) + 3) % 60);

    /* A write of the seconds byte itself moves the time, not the phase. */
    before = rtc_bank_read(qts, IA64_RTC_INDEX, 0x00);
    for (i = 0; i < 300; i++) {
        rtc_bank_write(qts, IA64_RTC_INDEX, 0x00,
                       rtc_bank_read(qts, IA64_RTC_INDEX, 0x00));
        qtest_clock_step(qts, 10 * 1000 * 1000);
    }
    g_assert_cmpuint(bcd(rtc_bank_read(qts, IA64_RTC_INDEX, 0x00)), ==,
                     (bcd(before) + 3) % 60);
    qtest_quit(qts);
}

/*
 * MC146818 registers: PF follows the rate even with PIE clear, bit 7 of the
 * hours alarm is its own AM/PM bit in 12-hour mode, RESET clears UIE, and
 * 0Fh is user RAM on a board without the PC's century byte (SSDM Table
 * 15-2).
 */
static void test_460gx_rtc_flags(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M "
                                 "-rtc clock=vm,base=2002-05-01T11:59:58");
    unsigned int i;

    /* 1024 Hz, no interrupt enabled. */
    rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c), ==, 0);
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c), ==, 0x40);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c), ==, 0);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0a, 0x20);    /* no rate, no PF */
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c), ==, 0);

    /* A divider reset stops the taps, with the interrupt enabled too. */
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0a, 0x2f);    /* 2 Hz */
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0b, 0x42);
    qtest_clock_step(qts, 501 * 1000 * 1000);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c), ==, 0xc0);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0a, 0x6f);
    rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c), ==, 0);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0a, 0x2f);
    qtest_clock_step(qts, 499 * 1000 * 1000);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c) & 0x40, ==, 0);
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c), ==, 0xd0);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0b, 0x02);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0a, 0x20);

    /* 12-hour BCD mode, 11:59:5x AM: the alarm is at 12:00:00 PM. */
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0b, 0x80);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x04, 0x11);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x02, 0x59);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x00, 0x58);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x05, 0x92);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x03, 0x00);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x01, 0x00);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0b, 0x20);
    rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c);
    for (i = 0; i < 40; i++) {
        qtest_clock_step(qts, 100 * 1000 * 1000);
        if (rtc_bank_read(qts, IA64_RTC_INDEX, 0x0c) & 0x20) {
            break;
        }
    }
    g_assert_cmpuint(i, <, 40);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x04), ==, 0x92);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x02), ==, 0x00);

    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0b, 0x12);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0f, 0x55);
    qtest_system_reset(qts);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0b), ==, 0x02);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0f), ==, 0x55);
    qtest_quit(qts);
}

static void test_460gx_south_bridge_rtc_banks(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");

    /*
     * Out of reset 0x72/0x73 reach the extended bank: Upper RAM Enable is
     * set, contrary to the SSDM's 00h default, because the vendor firmware
     * never sets it and still keeps its configuration there (it 0xFF-fills
     * extended bytes 08h-1Fh during POST, which through the alias would halt
     * the clock).  So a write through 0x70/0x71 must not show up at 0x72/0x73.
     */
    g_assert_cmphex(ia64_cfg_readb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG), ==,
                    IA64_RTCCFG_UPPER_EN);
    rtc_bank_write(qts, IA64_RTC_INDEX, IA64_RTC_SCRATCH, 0x5a);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, IA64_RTC_SCRATCH),
                    ==, 0x00);
    /* Filling extended 0Ah-0Dh leaves the clock's registers A-D alone. */
    rtc_bank_write(qts, IA64_RTC_EXT_INDEX, 0x0a, 0xff);
    rtc_bank_write(qts, IA64_RTC_EXT_INDEX, 0x0b, 0xff);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0a) & 0x70, ==, 0x20);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x0b) & 0x80, ==, 0x00);

    /* Clearing the bit makes 0x72/0x73 alias the standard bank. */
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG, 0x00);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, IA64_RTC_SCRATCH),
                    ==, 0x5a);

    /* With Upper RAM Enable set again they reach their own bank. */
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG, IA64_RTCCFG_UPPER_EN);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG) &
                    IA64_RTCCFG_UPPER_EN, ==, IA64_RTCCFG_UPPER_EN);
    rtc_bank_write(qts, IA64_RTC_EXT_INDEX, IA64_RTC_SCRATCH, 0xa5);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, IA64_RTC_SCRATCH),
                    ==, 0xa5);
    /* The standard bank kept its own byte: these are two banks, not one. */
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, IA64_RTC_SCRATCH),
                    ==, 0x5a);

    /* Clearing the bit puts the alias back, and the standard byte reappears. */
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG, 0x00);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, IA64_RTC_SCRATCH),
                    ==, 0x5a);

    /*
     * Lock Upper RAM Bytes: 38h-3Fh of the extended bank stop reading and
     * writing, and the bit is write-once -- clearing it must not unlock.
     */
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG, IA64_RTCCFG_UPPER_EN);
    rtc_bank_write(qts, IA64_RTC_EXT_INDEX, 0x38, 0x3c);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, 0x38), ==, 0x3c);
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG, IA64_RTCCFG_UPPER_EN | IA64_RTCCFG_LOCK_UPPER);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, 0x38), ==, 0xff);
    rtc_bank_write(qts, IA64_RTC_EXT_INDEX, 0x38, 0x11);
    ia64_cfg_writeb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG, IA64_RTCCFG_UPPER_EN);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, IA64_460GX_IFB_SLOT, 0, IA64_RTCCFG) &
                    IA64_RTCCFG_LOCK_UPPER, ==, IA64_RTCCFG_LOCK_UPPER);
    /* Byte 40h is outside the locked range and still answers. */
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_EXT_INDEX, IA64_RTC_SCRATCH),
                    ==, 0xa5);

    /*
     * The century byte at 32h is inside the standard bank's user RAM
     * (0Eh-7Fh, SSDM 15.5.1), so it is plain read/write storage.  The realfw
     * path used to model it as a read-only hardware register; that was a
     * deviation, and this pins the documented behaviour so it cannot come
     * back.
     */
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x32, 0x19);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x32), ==, 0x19);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x32, 0x20);
    g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x32), ==, 0x20);

    /*
     * The part has no century register, so the clock keeps a two-digit
     * year and a century byte of 00h neither reads back as anything else
     * nor moves the calendar; 37h is RAM of its own, not an alias of 32h.
     */
    {
        uint8_t year = rtc_bank_read(qts, IA64_RTC_INDEX, 0x09);
        g_autoptr(QDict) rsp = NULL;

        rtc_bank_write(qts, IA64_RTC_INDEX, 0x32, 0x00);
        rtc_bank_write(qts, IA64_RTC_INDEX, 0x37, 0x5a);
        g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x32), ==, 0x00);
        g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x37), ==, 0x5a);
        g_assert_cmphex(rtc_bank_read(qts, IA64_RTC_INDEX, 0x09), ==, year);
        rsp = qtest_qmp(qts, "{'execute': 'qom-get', 'arguments':"
                        " { 'path': '/machine', 'property': 'rtc-time' } }");
        g_assert_cmpint(qdict_get_int(qdict_get_qdict(rsp, "return"),
                                      "tm_year") % 100, ==, bcd(year));
        g_assert_cmpint(qdict_get_int(qdict_get_qdict(rsp, "return"),
                                      "tm_year"), >=, 100);
    }
    qtest_quit(qts);
}

/*
 * The board's hardware monitors on the bridge's SMBus.  The vendor firmware
 * initialises two chips (0x2C and 0x4E) through the bridge's PIIX4-layout
 * host controller during POST and polls each transaction to completion; an
 * empty bus fails them with a device error and the poll never exits, so the
 * monitors have to be there and have to acknowledge.  Drive one byte-data
 * write and read it back the way the firmware does.
 */
#define IA64_SMB_BASE_PORT      0xfff0
#define IA64_SMB_HSTSTS         0x00
#define IA64_SMB_HSTCNT         0x02
#define IA64_SMB_HSTCMD         0x03
#define IA64_SMB_HSTADD         0x04
#define IA64_SMB_HSTDAT0        0x05
#define IA64_SMB_CNT_BYTE_DATA  0x08
#define IA64_SMB_CNT_START      0x40
#define IA64_SMB_STS_HOST_BUSY  0x01
#define IA64_SMB_STS_INTR       0x02
#define IA64_SMB_STS_DEV_ERR    0x04

/*
 * Each group of four ports occupies its own 4 KB page of the sparse window,
 * so a register block's ports are not contiguous in memory: every register
 * has to be translated from its own port number.
 */
static uint64_t smb_reg(uint8_t reg)
{
    return IA64_LEGACY_IO_BASE +
           ia64_sparse_io_offset(IA64_SMB_BASE_PORT + reg);
}

static uint8_t smb_wait(QTestState *qts)
{
    const uint64_t sts = smb_reg(IA64_SMB_HSTSTS);
    uint8_t value = 0;
    unsigned int i;

    for (i = 0; i < 100; i++) {
        value = qtest_readb(qts, sts);
        if (!(value & IA64_SMB_STS_HOST_BUSY)) {
            break;
        }
    }
    return value;
}

static void smb_start(QTestState *qts, uint8_t address, uint8_t command,
                      uint8_t data, bool read)
{
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTSTS), 0xff);   /* clear status */
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTCMD), command);
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTADD),
                 (address << 1) | (read ? 1 : 0));
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTDAT0), data);
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTCNT),
                 IA64_SMB_CNT_START | IA64_SMB_CNT_BYTE_DATA);
}

static void test_460gx_smbus_hwmon(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    unsigned int i;

    /*
     * The firmware finds the controller at 0xFFF0 because the machine
     * programs the bridge's SMBus BAR there, as the real firmware does.
     * Registers the controller does not implement must read zero -- the
     * firmware uses offset 0x0e as a controller-enable check and spins if it
     * floats high.
     */
    g_assert_cmphex(qtest_readb(qts, smb_reg(0x0e)), ==, 0x00);

    /* Both monitors acknowledge: a completed transaction, no device error. */
    for (i = 0; i < 2; i++) {
        const uint8_t address = i == 0 ? 0x2c : 0x4e;

        smb_start(qts, address, 0x13, 0x5a, false);
        g_assert_cmphex(smb_wait(qts) & (IA64_SMB_STS_INTR |
                                         IA64_SMB_STS_DEV_ERR), ==,
                        IA64_SMB_STS_INTR);
    }

    /* The byte written is the byte read back from that register. */
    smb_start(qts, 0x2c, 0x13, 0x00, true);
    g_assert_cmphex(smb_wait(qts) & IA64_SMB_STS_DEV_ERR, ==, 0);
    g_assert_cmphex(qtest_readb(qts, smb_reg(IA64_SMB_HSTDAT0)), ==, 0x5a);

    /* An address with nothing on it reports a device error instead. */
    smb_start(qts, 0x55, 0x00, 0x00, false);
    g_assert_cmphex(smb_wait(qts) & IA64_SMB_STS_DEV_ERR, ==,
                    IA64_SMB_STS_DEV_ERR);
    qtest_quit(qts);
}

/*
 * INTEREN (SSDM 14.3.3 bit 0) enables the interrupt: after a polled
 * transaction a configuration write must not raise INTB for its status.
 */
static void test_460gx_smbus_polled_no_irq(void)
{
    const uint8_t slot = IA64_460GX_IFB_SLOT;
    const uint8_t fn = IA64_460GX_IFB_SMBUS_FUNCTION;
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");

    smb_start(qts, 0x2c, 0x13, 0x5a, false);
    g_assert_cmphex(smb_wait(qts) & IA64_SMB_STS_INTR, ==, IA64_SMB_STS_INTR);
    ia64_cfg_writeb(qts, 0, slot, fn, PCI_INTERRUPT_LINE, 0x0a);
    g_assert_false(ia64_sapic_input(qts, IA64_IOSAPIC_BASE, 46));

    /* The same status with INTEREN set does. */
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTCNT), 0x01);
    ia64_cfg_writeb(qts, 0, slot, fn, PCI_INTERRUPT_LINE, 0x0b);
    g_assert_true(ia64_sapic_input(qts, IA64_IOSAPIC_BASE, 46));
    qtest_quit(qts);
}

/*
 * The host interface executes commands only with HST_EN set (SSDM 14.2.12),
 * has a block protocol at 100b and none above it (14.3.3), and a read of the
 * control register clears the index into the 32-byte array (14.3.8).
 */
#define IA64_SMB_BLKDAT         0x07
#define IA64_SMB_CNT_BLOCK      0x10
#define IA64_SMB_CNT_RESERVED   0x14
#define IA64_SMB_HOSTCFG        0x40

static void test_460gx_smbus_host_interface(void)
{
    static const uint8_t block[] = { 0x11, 0x22, 0x33 };
    const uint8_t slot = IA64_460GX_IFB_SLOT;
    const uint8_t fn = IA64_460GX_IFB_SMBUS_FUNCTION;
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S");
    unsigned int i;

    /* The board's stand-in for POST leaves HST_EN set. */
    g_assert_cmphex(ia64_cfg_readb(qts, 0, slot, fn, IA64_SMB_HOSTCFG), ==,
                    0x01);
    ia64_cfg_writeb(qts, 0, slot, fn, IA64_SMB_HOSTCFG, 0x00);
    smb_start(qts, 0x2c, 0x13, 0x5a, false);
    g_assert_cmphex(qtest_readb(qts, smb_reg(IA64_SMB_HSTSTS)), ==, 0);
    g_assert_cmphex(qtest_readb(qts, smb_reg(IA64_SMB_HSTSTS)), ==, 0);
    ia64_cfg_writeb(qts, 0, slot, fn, IA64_SMB_HOSTCFG, 0x01);

    /* The slave interface's registers read 0. */
    for (i = 0x08; i < 0x10; i++) {
        qtest_writeb(qts, smb_reg(i), 0xff);
        g_assert_cmphex(qtest_readb(qts, smb_reg(i)), ==, 0);
    }

    /* The array reads back from index 0 after a read of SMBHSTCNT. */
    qtest_readb(qts, smb_reg(IA64_SMB_HSTCNT));
    for (i = 0; i < ARRAY_SIZE(block); i++) {
        qtest_writeb(qts, smb_reg(IA64_SMB_BLKDAT), block[i]);
    }
    qtest_readb(qts, smb_reg(IA64_SMB_HSTCNT));
    for (i = 0; i < ARRAY_SIZE(block); i++) {
        g_assert_cmphex(qtest_readb(qts, smb_reg(IA64_SMB_BLKDAT)), ==,
                        block[i]);
    }

    /* A block write to the monitor's registers 13h, 14h, 15h. */
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTSTS), 0xff);
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTCMD), 0x13);
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTADD), 0x2c << 1);
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTDAT0), ARRAY_SIZE(block));
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTCNT),
                 IA64_SMB_CNT_START | IA64_SMB_CNT_BLOCK);
    g_assert_cmphex(smb_wait(qts) & (IA64_SMB_STS_INTR |
                                     IA64_SMB_STS_DEV_ERR), ==,
                    IA64_SMB_STS_INTR);

    /* A reserved protocol starts nothing on the bus. */
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTSTS), 0xff);
    qtest_writeb(qts, smb_reg(IA64_SMB_HSTCNT),
                 IA64_SMB_CNT_START | IA64_SMB_CNT_RESERVED);
    g_assert_cmphex(smb_wait(qts) & IA64_SMB_STS_DEV_ERR, ==,
                    IA64_SMB_STS_DEV_ERR);
    qtest_quit(qts);
}

/*
 * Each Merced cartridge has its information ROM on the same bus, at 51h for
 * the first socket and 53h for the second (249634-002 Tables 6-3, 6-4).
 * bios130.BIN adds up bytes 00h-0Ch, wants the sum in 0Dh, follows the core
 * data pointer in 04h to the speed in MHz at +7, and resets the system when
 * that is not the speed PAL reports.
 */
static uint8_t smb_read_byte(QTestState *qts, uint8_t address, uint8_t reg)
{
    smb_start(qts, address, reg, 0x00, true);
    g_assert_cmphex(smb_wait(qts) & (IA64_SMB_STS_INTR |
                                     IA64_SMB_STS_DEV_ERR), ==,
                    IA64_SMB_STS_INTR);
    return qtest_readb(qts, smb_reg(IA64_SMB_HSTDAT0));
}

static void test_460gx_processor_rom(void)
{
    QTestState *qts;
    unsigned int cpus, socket, i;

    for (cpus = 1; cpus <= 2; cpus++) {
        qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S -smp %u",
                             cpus);
        for (socket = 0; socket < cpus; socket++) {
            const uint8_t address = 0x51 + 2 * socket;
            uint8_t rom[128], sum = 0;

            for (i = 0; i < sizeof(rom); i++) {
                rom[i] = smb_read_byte(qts, address, i);
            }
            for (i = 0; i < 0x0d; i++) {
                sum += rom[i];
            }
            g_assert_cmphex(rom[0x0d], ==, sum);
            g_assert_cmphex(lduw_le_p(rom + 0x01), ==, sizeof(rom));
            g_assert_cmphex(rom[0x04], ==, 0x16);
            /* Family 7; 800 MHz on a 133 MHz bus, as PAL_FREQ_RATIOS. */
            g_assert_cmphex(rom[0x17], ==, 0x07);
            g_assert_cmpuint(lduw_le_p(rom + 0x1d), ==, 800);
            g_assert_cmpuint(lduw_le_p(rom + 0x1f) & 0xfff, ==, 133);

            /* Write-protected, with a don't-care top address bit. */
            smb_start(qts, address, 0x1d, 0x55, false);
            g_assert_cmphex(smb_wait(qts) & IA64_SMB_STS_DEV_ERR, ==, 0);
            g_assert_cmphex(smb_read_byte(qts, address, 0x1d), ==, rom[0x1d]);
            g_assert_cmphex(smb_read_byte(qts, address, 0x84), ==, rom[0x04]);
        }
        /* An empty socket does not answer. */
        smb_start(qts, 0x51 + 2 * cpus, 0x00, 0x00, true);
        g_assert_cmphex(smb_wait(qts) & IA64_SMB_STS_DEV_ERR, ==,
                        IA64_SMB_STS_DEV_ERR);
        qtest_quit(qts);
    }
}

/*
 * The chipset answers PCI configuration cycles at CF8/CFC (460GX SSDM 2.3),
 * the mechanism the vendor firmware enumerates through.  It is real hardware
 * and the machine carries it whichever firmware runs.  Device numbers on the
 * bus CBN names are the chipset's own functions (Table 2-1); every other
 * address forwards to the PCI bus.  CBN resets to FFh, so the chipset's own
 * functions answer on bus FF from power-on and the compatibility bus shows
 * its real devices immediately; the vendor firmware programs the chipset
 * there through POST and moves it to 0xEE only at the end of enumeration.
 */
#define IA64_CF8_PORT   0xcf8
#define IA64_CFC_PORT   0xcfc
#define IA64_CBN_DEVICE 0x10
#define IA64_CBN_REG    0x40
#define IA64_CBN_BUS    0xee

static void cf8_select(QTestState *qts, uint8_t bus, uint8_t device,
                       uint8_t function, uint8_t reg)
{
    qtest_writel(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CF8_PORT),
                 0x80000000U | ((uint32_t)bus << 16) |
                 ((uint32_t)device << 11) | ((uint32_t)function << 8) |
                 (reg & 0xfc));
}

static uint32_t cf8_readl(QTestState *qts, uint8_t bus, uint8_t device,
                          uint8_t function, uint8_t reg)
{
    cf8_select(qts, bus, device, function, reg);
    return qtest_readl(qts, IA64_LEGACY_IO_BASE +
                       ia64_sparse_io_offset(IA64_CFC_PORT));
}

static void cf8_writel(QTestState *qts, uint8_t bus, uint8_t device,
                       uint8_t function, uint8_t reg, uint32_t value)
{
    cf8_select(qts, bus, device, function, reg);
    qtest_writel(qts, IA64_LEGACY_IO_BASE +
                 ia64_sparse_io_offset(IA64_CFC_PORT), value);
}

static bool ia64_cfg_by_ports(QTestState *qts)
{
    QDict *resp = qtest_qmp(qts, "{ 'execute': 'qom-get', 'arguments': "
                            "{ 'path': '/machine', 'property': 'type' } }");
    bool ports = g_str_has_prefix(qdict_get_str(resp, "return"), "460gx");

    qobject_unref(resp);
    return ports;
}

/* The data port's byte lanes: CFCh..CFFh in the sparse I/O view. */
static uint64_t ia64_cfg_cfc_addr(uint8_t reg)
{
    return IA64_LEGACY_IO_BASE +
           ia64_sparse_io_offset(IA64_CFC_PORT + (reg & 3));
}

/*
 * Out of reset the expander ports carry no bus number, so no bus behind them
 * answers a configuration cycle (SSDM 2.3.1) until POST numbers the ports.
 * Stand in for that step before reaching such a bus: give each port that is
 * still unnumbered the bus our firmware gives it
 * (fw_platform_init_expander_ports).  A test that numbers a port itself
 * keeps its numbers.
 */
static void ia64_460gx_number_expanders(QTestState *qts, uint8_t bus)
{
    static const struct {
        uint8_t dev;
        uint8_t bus;
    } ports[] = {
        { 0x12, IA64_460GX_WXB0_BUS },
        { 0x13, IA64_460GX_WXB1_BUS },
        { 0x14, IA64_460GX_GXB_BUS },
    };
    uint8_t cbn = cf8_readl(qts, 0, IA64_CBN_DEVICE, 0, IA64_CBN_REG);
    size_t i;

    if (bus == 0 || bus == cbn) {
        return;
    }
    for (i = 0; i < ARRAY_SIZE(ports); i++) {
        if (cf8_readl(qts, cbn, ports[i].dev, 0, 0x48) & 0xffff) {
            continue;
        }
        cf8_select(qts, cbn, ports[i].dev, 0, 0x48);
        qtest_writew(qts, ia64_cfg_cfc_addr(0x48), ports[i].bus * 0x0101);
    }
}

static void ia64_cfg_ports_select(QTestState *qts, uint8_t bus, uint8_t dev,
                                  uint8_t fn, uint8_t reg)
{
    ia64_460gx_number_expanders(qts, bus);
    cf8_select(qts, bus, dev, fn, reg);
}

static uint32_t ia64_cfg_readl(QTestState *qts, uint8_t bus, uint8_t dev,
                               uint8_t fn, uint8_t reg)
{
    if (ia64_cfg_by_ports(qts)) {
        ia64_cfg_ports_select(qts, bus, dev, fn, reg);
        return qtest_readl(qts, ia64_cfg_cfc_addr(reg));
    }
    return ia64_zx1_cfg_read(qts, bus, dev, fn, reg, 4);
}

static uint16_t ia64_cfg_readw(QTestState *qts, uint8_t bus, uint8_t dev,
                               uint8_t fn, uint8_t reg)
{
    if (ia64_cfg_by_ports(qts)) {
        ia64_cfg_ports_select(qts, bus, dev, fn, reg);
        return qtest_readw(qts, ia64_cfg_cfc_addr(reg));
    }
    return ia64_zx1_cfg_read(qts, bus, dev, fn, reg, 2);
}

static uint8_t ia64_cfg_readb(QTestState *qts, uint8_t bus, uint8_t dev,
                              uint8_t fn, uint8_t reg)
{
    if (ia64_cfg_by_ports(qts)) {
        ia64_cfg_ports_select(qts, bus, dev, fn, reg);
        return qtest_readb(qts, ia64_cfg_cfc_addr(reg));
    }
    return ia64_zx1_cfg_read(qts, bus, dev, fn, reg, 1);
}

static void ia64_cfg_writel(QTestState *qts, uint8_t bus, uint8_t dev,
                            uint8_t fn, uint8_t reg, uint32_t value)
{
    if (ia64_cfg_by_ports(qts)) {
        ia64_cfg_ports_select(qts, bus, dev, fn, reg);
        qtest_writel(qts, ia64_cfg_cfc_addr(reg), value);
        return;
    }
    ia64_zx1_cfg_write(qts, bus, dev, fn, reg, 4, value);
}

static void ia64_cfg_writew(QTestState *qts, uint8_t bus, uint8_t dev,
                            uint8_t fn, uint8_t reg, uint16_t value)
{
    if (ia64_cfg_by_ports(qts)) {
        ia64_cfg_ports_select(qts, bus, dev, fn, reg);
        qtest_writew(qts, ia64_cfg_cfc_addr(reg), value);
        return;
    }
    ia64_zx1_cfg_write(qts, bus, dev, fn, reg, 2, value);
}

static void ia64_cfg_writeb(QTestState *qts, uint8_t bus, uint8_t dev,
                            uint8_t fn, uint8_t reg, uint8_t value)
{
    if (ia64_cfg_by_ports(qts)) {
        ia64_cfg_ports_select(qts, bus, dev, fn, reg);
        qtest_writeb(qts, ia64_cfg_cfc_addr(reg), value);
        return;
    }
    ia64_zx1_cfg_write(qts, bus, dev, fn, reg, 1, value);
}

/*
 * The System Address Controller's register aperture and the platform's
 * diagnostic port.  The firmware arbitrates which processor boots through a
 * semaphore in the SAC block -- it clears bit 7, polls for bit 7, and
 * compares the low seven bits against its own LID.id -- so the block has to
 * answer, and the semaphore has to read granted to id 0.  Chipset hardware,
 * so the machine carries it whichever firmware runs; zx1 has neither.
 */
#define IA64_SAC_BASE      0x00000000feb00000ULL
#define IA64_SAC_BOOT_SEM  0xcc0
#define IA64_POST_PORT     0x80

static void test_460gx_sac_aperture(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    const uint64_t post = IA64_LEGACY_IO_BASE +
        ia64_sparse_io_offset(IA64_POST_PORT);

    /*
     * The BSP-select word (SSDM 4.1.3: "a write once register in the SAC")
     * is claimed by the first access that reaches it, and the claim names
     * the first CPU (LID.id 0 here): SAL reads it once, checks bit 7 and
     * compares the low seven bits with its own id.  Later stores are
     * dropped.
     */
    g_assert_cmphex(qtest_readl(qts, IA64_SAC_BASE + IA64_SAC_BOOT_SEM), ==,
                    0x80);
    qtest_writel(qts, IA64_SAC_BASE + IA64_SAC_BOOT_SEM, 0x83);
    qtest_writeb(qts, IA64_SAC_BASE + IA64_SAC_BOOT_SEM, 0x00);
    g_assert_cmphex(qtest_readl(qts, IA64_SAC_BASE + IA64_SAC_BOOT_SEM), ==,
                    0x80);

    /* The rest of the aperture is read/write scratch, not open bus. */
    qtest_writel(qts, IA64_SAC_BASE + 0x100, 0xa55aa55a);
    g_assert_cmphex(qtest_readl(qts, IA64_SAC_BASE + 0x100), ==, 0xa55aa55a);
    g_assert_cmphex(qtest_readl(qts, IA64_SAC_BASE + 0x200), ==, 0);

    /* The diagnostic port latches the last code written to it. */
    qtest_writeb(qts, post, 0xc6);
    g_assert_cmphex(qtest_readb(qts, post), ==, 0xc6);

    /*
     * The block is sticky: SAL_A's recovery-check pass leaves its result in
     * the word at +0xCB0 and then resets the platform itself, and the pass
     * after the reset reads it to know the memory is initialized (see
     * ia64_460gx_reset).  The configuration store is cleared instead -- CBN
     * goes back to 0 -- and so is the diagnostic latch.
     */
    qtest_writel(qts, IA64_SAC_BASE + 0xcb0, 0x00000001);
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, IA64_SAC_BASE + 0xcb0), ==, 0x00000001);
    g_assert_cmphex(qtest_readl(qts, IA64_SAC_BASE + 0x100), ==, 0xa55aa55a);
    g_assert_cmphex(qtest_readb(qts, post), ==, 0x00);
    g_assert_cmphex(ia64_cfg_readl(qts, 0xff, 0x10, 0, 0x40) & 0xff, ==, 0x00);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmphex(qtest_readb(qts, IA64_SAC_BASE + IA64_SAC_BOOT_SEM), ==,
                    0xff);
    g_assert_cmphex(qtest_readb(qts, post), ==, 0xff);
    qtest_quit(qts);
}

/*
 * The i2000's SMSC LPC47B27x Super I/O (datasheet §20): the index/data pair
 * at 2Eh/2Fh decodes only between the 55h and AAh keys, and a logical
 * device's Activate, base and Interrupt Select registers place its device:
 * UART1 is the board's COM1, LDN 7 its keyboard controller.  Every device
 * is inactive out of a reset (Table 20-1).
 */
#define SIO_CONFIG_PORT    0x2e
#define SIO_ENTER_KEY      0x55
#define SIO_EXIT_KEY       0xaa
#define SIO_REG_CONTROL    0x02
#define SIO_REG_LDN        0x07
#define SIO_REG_DEVID      0x20
#define SIO_REG_POWER      0x22
#define SIO_REG_OSC        0x24
#define SIO_REG_CFGPORT_LO 0x26
#define SIO_REG_CFGPORT_HI 0x27
#define SIO_LDN_ACTIVATE   0x30
#define SIO_LDN_BASE_HI    0x60
#define SIO_LDN_BASE_LO    0x61
#define SIO_LDN_IRQ        0x70
#define SIO_LDN_DMA        0x74
#define SIO_LDN_UART1      0x04
#define SIO_LDN_KBD        0x07
#define SIO_UART_IER       1
#define SIO_UART_FCR       2
#define SIO_UART_LCR       3
#define SIO_UART_MCR       4
#define SIO_UART_LSR       5
#define SIO_UART_MCR_OUT2  0x08
#define SIO_LDN_PME        0x0a
#define SIO_UART_SCR       7
#define SIO_UART_IER_THRI  0x02
#define SIO_UART_FCR_ENABLE 0x01
#define SIO_UART_LCR_DLAB  0x80
#define SIO_UART_LSR_DR    0x01

static uint64_t sio_port(uint32_t port)
{
    return IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port);
}

static uint8_t sio_read(QTestState *qts, uint32_t config, uint8_t index)
{
    qtest_writeb(qts, sio_port(config), index);
    return qtest_readb(qts, sio_port(config + 1));
}

static void sio_write(QTestState *qts, uint32_t config, uint8_t index,
                      uint8_t value)
{
    qtest_writeb(qts, sio_port(config), index);
    qtest_writeb(qts, sio_port(config + 1), value);
}

/* Start UART1 as COM1, as the board's firmware does. */
static void sio_start_uart1(QTestState *qts)
{
    qtest_writeb(qts, sio_port(SIO_CONFIG_PORT), SIO_ENTER_KEY);
    sio_write(qts, SIO_CONFIG_PORT, SIO_REG_LDN, SIO_LDN_UART1);
    sio_write(qts, SIO_CONFIG_PORT, SIO_LDN_BASE_HI, 0x03);
    sio_write(qts, SIO_CONFIG_PORT, SIO_LDN_BASE_LO, 0xf8);
    sio_write(qts, SIO_CONFIG_PORT, SIO_LDN_IRQ, 4);
    sio_write(qts, SIO_CONFIG_PORT, SIO_LDN_ACTIVATE, 1);
    qtest_writeb(qts, sio_port(SIO_CONFIG_PORT), SIO_EXIT_KEY);
}

/* A 16550 keeps its scratch register; nothing decoded keeps nothing. */
static bool sio_uart_at(QTestState *qts, uint32_t base)
{
    qtest_writeb(qts, sio_port(base + SIO_UART_SCR), 0x5a);
    return qtest_readb(qts, sio_port(base + SIO_UART_SCR)) == 0x5a;
}

static void test_460gx_superio(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    uint32_t cfg = SIO_CONFIG_PORT;

    qtest_writeb(qts, sio_port(cfg), SIO_REG_DEVID);
    g_assert_cmphex(qtest_readb(qts, sio_port(cfg)), ==, 0xff);
    g_assert_cmphex(qtest_readb(qts, sio_port(cfg + 1)), ==, 0xff);
    qtest_writeb(qts, sio_port(cfg), SIO_ENTER_KEY);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_DEVID), ==, 0x51);
    g_assert_cmphex(qtest_readb(qts, sio_port(cfg)), ==, SIO_REG_DEVID);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_OSC), ==, 0x04);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_CFGPORT_LO), ==, 0x2e);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_LDN), ==, 0);
    sio_write(qts, cfg, SIO_REG_OSC, 0x44);

    sio_write(qts, cfg, SIO_REG_LDN, SIO_LDN_UART1);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_ACTIVATE), ==, 0);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_BASE_LO), ==, 0);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_IRQ), ==, 0);
    g_assert_false(sio_uart_at(qts, 0x3f8));
    sio_write(qts, cfg, SIO_LDN_BASE_HI, 0x03);
    sio_write(qts, cfg, SIO_LDN_BASE_LO, 0xf8);
    sio_write(qts, cfg, SIO_LDN_IRQ, 4);
    sio_write(qts, cfg, SIO_LDN_ACTIVATE, 1);
    g_assert_true(sio_uart_at(qts, 0x3f8));
    /* UART1 has no DMA Channel Select: unimplemented reads 0. */
    sio_write(qts, cfg, SIO_LDN_DMA, 0x03);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_DMA), ==, 0);

    /* A soft reset (CR02 bit 0) clears Activate and the base. */
    sio_write(qts, cfg, SIO_REG_CONTROL, 0x01);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_LDN), ==, 0);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_OSC), ==, 0x44);
    sio_write(qts, cfg, SIO_REG_LDN, SIO_LDN_UART1);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_ACTIVATE), ==, 0);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_BASE_LO), ==, 0);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_IRQ), ==, 0);
    g_assert_false(sio_uart_at(qts, 0x3f8));

    sio_write(qts, cfg, SIO_LDN_BASE_HI, 0x03);
    sio_write(qts, cfg, SIO_LDN_BASE_LO, 0xe8);
    sio_write(qts, cfg, SIO_LDN_ACTIVATE, 1);
    g_assert_true(sio_uart_at(qts, 0x3e8));
    g_assert_false(sio_uart_at(qts, 0x3f8));
    /* The Activate bit and CR22 bit 4 are one bit (Table 20-3 Note 1). */
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_POWER), ==, 0x10);
    sio_write(qts, cfg, SIO_REG_POWER, 0x00);
    g_assert_false(sio_uart_at(qts, 0x3e8));
    sio_write(qts, cfg, SIO_REG_POWER, 0x10);
    g_assert_cmphex(sio_read(qts, cfg, SIO_LDN_ACTIVATE), ==, 1);
    g_assert_true(sio_uart_at(qts, 0x3e8));

    /* The keyboard controller answers at 60h/64h only while active. */
    g_assert_cmphex(qtest_readb(qts, sio_port(0x64)), ==, 0xff);
    sio_write(qts, cfg, SIO_REG_LDN, SIO_LDN_KBD);
    sio_write(qts, cfg, SIO_LDN_ACTIVATE, 1);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x64)), !=, 0xff);

    /*
     * The runtime block's defaults (Table 19-1): GPIO control 01h, GP34 05h,
     * GP35 04h; no write sets a status or a reserved register.
     */
    sio_write(qts, cfg, SIO_REG_LDN, SIO_LDN_PME);
    sio_write(qts, cfg, SIO_LDN_BASE_HI, 0x08);
    sio_write(qts, cfg, SIO_LDN_BASE_LO, 0x00);
    sio_write(qts, cfg, SIO_LDN_ACTIVATE, 1);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x810)), ==, 0x02);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x81e)), ==, 0x03);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x823)), ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x837)), ==, 0x05);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x838)), ==, 0x04);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x858)), ==, 0x50);
    qtest_writeb(qts, sio_port(0x804), 0xff);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x804)), ==, 0x00);
    qtest_writeb(qts, sio_port(0x82e), 0xff);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x82e)), ==, 0x00);
    qtest_writeb(qts, sio_port(0x84b), 0x5a);
    g_assert_cmphex(qtest_readb(qts, sio_port(0x84b)), ==, 0x5a);

    /* CR24 bits 0, 4, 5 and 7 and CR26 bit 0 read 0 (Table 20-2). */
    sio_write(qts, cfg, SIO_REG_OSC, 0xff);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_OSC), ==, 0x4e);
    sio_write(qts, cfg, SIO_REG_CFGPORT_LO, 0x2f);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_CFGPORT_LO), ==, 0x2e);

    /* The configuration port moves when CR27 is written (Table 20-2). */
    sio_write(qts, cfg, SIO_REG_CFGPORT_LO, 0x4e);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_DEVID), ==, 0x51);
    sio_write(qts, cfg, SIO_REG_CFGPORT_HI, 0x00);
    cfg = 0x4e;
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_DEVID), ==, 0x51);
    g_assert_cmphex(qtest_readb(qts, sio_port(SIO_CONFIG_PORT + 1)), ==, 0xff);
    qtest_writeb(qts, sio_port(cfg), SIO_EXIT_KEY);
    g_assert_cmphex(sio_read(qts, cfg, SIO_REG_DEVID), ==, 0xff);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1 -m 256M -S");
    qtest_writeb(qts, sio_port(SIO_CONFIG_PORT), SIO_ENTER_KEY);
    g_assert_cmphex(sio_read(qts, SIO_CONFIG_PORT, SIO_REG_DEVID), ==, 0xff);
    qtest_quit(qts);
}

#define I8042_DATA         0x60
#define I8042_STATUS       0x64
#define I8042_STATUS_OBF   0x01

/* The board's i8042 delivers bytes about 1 ms apart (kbd-throttle). */
static bool kbd_output_full(QTestState *qts)
{
    int i;

    for (i = 0; i < 10; i++) {
        if (qtest_readb(qts, sio_port(I8042_STATUS)) & I8042_STATUS_OBF) {
            return true;
        }
        qtest_clock_step(qts, 1000000);
    }
    return false;
}

static uint8_t kbd_send(QTestState *qts, uint8_t val)
{
    qtest_writeb(qts, sio_port(I8042_DATA), val);
    g_assert_true(kbd_output_full(qts));
    return qtest_readb(qts, sio_port(I8042_DATA));
}

/* Activate the keyboard controller of the 460gx Super I/O and drain it. */
static QTestState *kbd_start(void)
{
    /* No -S: the throttle timer runs on the virtual clock. */
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M");
    uint32_t cfg = SIO_CONFIG_PORT;
    int i;

    qtest_writeb(qts, sio_port(cfg), SIO_ENTER_KEY);
    sio_write(qts, cfg, SIO_REG_LDN, SIO_LDN_KBD);
    sio_write(qts, cfg, SIO_LDN_IRQ, 1);
    sio_write(qts, cfg, SIO_LDN_ACTIVATE, 1);
    qtest_writeb(qts, sio_port(cfg), SIO_EXIT_KEY);
    for (i = 0; i < 16 && kbd_output_full(qts); i++) {
        qtest_readb(qts, sio_port(I8042_DATA));
    }
    return qts;
}

/*
 * Scan code set 3 key types (IBM PS/2 Hardware Interface Technical
 * Reference, Keyboards, October 1990, pp. 22-23, 26): Set All Keys F7h-FAh
 * are ACKed; after Set Key Type FBh-FDh each scan code is ACKed until a
 * command byte ends the list, and the invalid EFh and F1h get Resend without
 * ending it.  AIX 5L sends FCh with two scan codes.
 */
static void test_460gx_kbd_set3_key_types(void)
{
    static const struct {
        uint8_t val;
        uint8_t reply;
    } seq[] = {
        { 0xf5, 0xfa }, { 0xf0, 0xfa }, { 0x03, 0xfa },
        { 0xf7, 0xfa }, { 0xf8, 0xfa }, { 0xf9, 0xfa }, { 0xfa, 0xfa },
        { 0xfc, 0xfa }, { 0x39, 0xfa }, { 0x19, 0xfa },
        { 0xef, 0xfe }, { 0x11, 0xfa }, { 0xf1, 0xfe }, { 0x58, 0xfa },
        /* Set/Reset Status Indicators ends the list and takes its byte. */
        { 0xed, 0xfa }, { 0x00, 0xfa },
        { 0xfb, 0xfa }, { 0x07, 0xfa },
        { 0xfd, 0xfa }, { 0x0f, 0xfa },
        /* Enable ends it too; a lone scan code is no command. */
        { 0xf4, 0xfa }, { 0x39, 0xfe },
    };
    QTestState *qts = kbd_start();
    size_t i;

    for (i = 0; i < ARRAY_SIZE(seq); i++) {
        g_assert_cmphex(kbd_send(qts, seq[i].val), ==, seq[i].reply);
    }
    qtest_quit(qts);
}

/* A controller command and its response. */
static uint8_t kbc_command(QTestState *qts, uint8_t cmd)
{
    qtest_writeb(qts, sio_port(I8042_STATUS), cmd);
    g_assert_true(kbd_output_full(qts));
    return qtest_readb(qts, sio_port(I8042_DATA));
}

static void kbc_set_mode(QTestState *qts, uint8_t mode)
{
    qtest_writeb(qts, sio_port(I8042_STATUS), 0x60);
    qtest_writeb(qts, sio_port(I8042_DATA), mode);
}

/*
 * IBM PS/2 Hardware Interface Technical Reference, Keyboard/Auxiliary Device
 * Controller, October 1990: status bits 3 and 2 (p. 5), IRQ 1 for a
 * controller response (p. 9), the password test and the input port (pp. 9,
 * 10), the output port's bits 5 and 4 (p. 7) and the test inputs (p. 11).
 */
static void test_460gx_kbd_controller(void)
{
    const uint32_t rte1 = IA64_IOSAPIC_RTE_BASE + 1 * 2;
    QTestState *qts = kbd_start();
    uint32_t cfg = SIO_CONFIG_PORT;

    iosapic_write(qts, rte1, IA64_IOSAPIC_RTE_LEVEL | IA64_IOSAPIC_RTE_MASK |
                             0x40);
    qtest_writeb(qts, sio_port(cfg), SIO_ENTER_KEY);
    sio_write(qts, cfg, SIO_REG_LDN, SIO_LDN_KBD);
    sio_write(qts, cfg, SIO_LDN_IRQ, 1);
    qtest_writeb(qts, sio_port(cfg), SIO_EXIT_KEY);

    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x10);
    qtest_writeb(qts, sio_port(I8042_STATUS), 0x60);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x18);
    qtest_writeb(qts, sio_port(I8042_DATA), 0x04);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x14);
    kbc_set_mode(qts, 0x01);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x10);

    qtest_writeb(qts, sio_port(I8042_STATUS), 0xad);
    qtest_writeb(qts, sio_port(I8042_STATUS), 0x20);
    g_assert_true(kbd_output_full(qts));
    g_assert_cmphex(iosapic_read(qts, rte1) & IA64_IOSAPIC_RTE_DELIVERY,
                    !=, 0);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_DATA)), ==, 0x11);
    g_assert_cmphex(iosapic_read(qts, rte1) & IA64_IOSAPIC_RTE_DELIVERY,
                    ==, 0);

    g_assert_cmphex(kbc_command(qts, 0xe0), ==, 0x02);
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xae);
    g_assert_cmphex(kbc_command(qts, 0xe0), ==, 0x03);
    g_assert_cmphex(kbc_command(qts, 0xa4), ==, 0xf1);
    g_assert_cmphex(kbc_command(qts, 0xc0) & 3, ==, 3);

    /* D0h reads the port of the time before its own response. */
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xd3);
    qtest_writeb(qts, sio_port(I8042_DATA), 0x5a);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)) & 0x21, ==, 0x21);
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xd0);
    qtest_readb(qts, sio_port(I8042_DATA));
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_DATA)) & 0x30, ==, 0x20);

    /* The mouse answers an unknown command with Resend. */
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xd4);
    g_assert_cmphex(kbd_send(qts, 0xe1), ==, 0xfe);
    qtest_quit(qts);
}

static void kbd_key(QTestState *qts, const char *qcode, bool down)
{
    qtest_qmp_assert_success(qts,
        "{ 'execute': 'input-send-event', 'arguments': { 'events': ["
        "{ 'type': 'key', 'data': { 'down': %i,"
        "  'key': { 'type': 'qcode', 'data': %s } } } ] } }", down, qcode);
}

static void kbd_expect(QTestState *qts, const uint8_t *data, int len)
{
    int i;

    for (i = 0; i < len; i++) {
        g_assert_true(kbd_output_full(qts));
        g_assert_cmphex(qtest_readb(qts, sio_port(I8042_DATA)), ==, data[i]);
    }
    g_assert_false(kbd_output_full(qts));
}

/*
 * IBM PS/2 Hardware Interface Technical Reference, Keyboards, October 1990:
 * Resend (p. 22), a command in place of an option byte (pp. 24, 25), the
 * commands that clear the buffer (pp. 21-23), the 16-byte buffer (p. 19) and
 * the code of Alt + Print Screen (p. 31).
 */
static void test_460gx_kbd_commands(void)
{
    static const uint8_t id[] = { 0xfa, 0xab, 0x83 };
    static const uint8_t ack[] = { 0xfa };
    static const uint8_t full[] = {
        0xe1, 0x14, 0x77, 0xe1, 0xf0, 0x14, 0xf0, 0x77,     /* Pause */
        0xe0, 0x12, 0xe0, 0x7c,                             /* PrtSc */
        0xe0, 0x6c,                                         /* Home */
        0x00,                                               /* overrun */
    };
    static const uint8_t alt[] = {
        0x11, 0x84, 0xf0, 0x84, 0xf0, 0x11,
    };
    static const uint8_t replies[] = { 0xfa, 0xab, 0x83, 0x1c };
    QTestState *qts = kbd_start();

    kbc_set_mode(qts, 0x00);
    qtest_writeb(qts, sio_port(I8042_DATA), 0xf2);
    kbd_expect(qts, id, sizeof(id));
    g_assert_cmphex(kbd_send(qts, 0xfe), ==, 0x83);
    g_assert_cmphex(kbd_send(qts, 0xef), ==, 0xfe);
    g_assert_cmphex(kbd_send(qts, 0xef), ==, 0xfe);
    g_assert_cmphex(kbd_send(qts, 0xfe), ==, 0x83);

    g_assert_cmphex(kbd_send(qts, 0xed), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0xee), ==, 0xee);
    g_assert_cmphex(kbd_send(qts, 0xf3), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0xef), ==, 0xfe);
    g_assert_cmphex(kbd_send(qts, 0x00), ==, 0xfe);

    kbd_key(qts, "a", true);
    qtest_writeb(qts, sio_port(I8042_DATA), 0xf4);
    /* 1Ch can be in the output buffer of the controller. */
    qtest_readb(qts, sio_port(I8042_DATA));
    kbd_key(qts, "a", false);
    qtest_writeb(qts, sio_port(I8042_DATA), 0xf4);
    if (kbd_output_full(qts) &&
        qtest_readb(qts, sio_port(I8042_DATA)) != 0xfa) {
        kbd_expect(qts, ack, sizeof(ack));
    }

    /* The six bytes of the PrtSc release do not fit, nor the key after. */
    kbd_key(qts, "pause", true);
    kbd_key(qts, "print", true);
    kbd_key(qts, "home", true);
    kbd_key(qts, "print", false);
    kbd_key(qts, "home", false);
    kbd_expect(qts, full, sizeof(full));

    kbd_key(qts, "alt", true);
    kbd_key(qts, "print", true);
    kbd_key(qts, "print", false);
    kbd_key(qts, "alt", false);
    kbd_expect(qts, alt, sizeof(alt));

    /* A reply goes before the keys and uses no space of theirs. */
    qtest_writeb(qts, sio_port(I8042_DATA), 0xf2);
    kbd_key(qts, "a", true);
    kbd_expect(qts, replies, sizeof(replies));
    qtest_quit(qts);
}

/*
 * The ten cursor keys and the keypad's / with Shift and with Num Lock (IBM
 * PS/2 Hardware Interface Technical Reference, Keyboards, October 1990,
 * Figures 8, 9, 13 and 14); only the make code repeats (p. 27).
 */
static void test_460gx_kbd_shift_codes(void)
{
    static const uint8_t left[] = {
        0x12, 0xe0, 0xf0, 0x12, 0xe0, 0x70, 0xe0, 0x70,
        0xe0, 0xf0, 0x70, 0xe0, 0x12,
        0xe0, 0xf0, 0x12, 0xe0, 0x4a, 0xe0, 0xf0, 0x4a, 0xe0, 0x12,
        0xf0, 0x12,
    };
    static const uint8_t both_down[] = {
        0x12, 0x59, 0xe0, 0xf0, 0x12, 0xe0, 0xf0, 0x59, 0xe0, 0x75,
    };
    static const uint8_t both_up[] = {
        0xe0, 0xf0, 0x75, 0xe0, 0x12, 0xe0, 0x59,
        0xf0, 0x12, 0xf0, 0x59,
    };
    static const uint8_t num_lock[] = {
        0xe0, 0x12, 0xe0, 0x6b, 0xe0, 0xf0, 0x6b, 0xe0, 0xf0, 0x12,
        0xe0, 0x4a, 0xe0, 0xf0, 0x4a,
        0x59, 0xe0, 0x6b, 0xe0, 0xf0, 0x6b, 0xf0, 0x59,
    };
    static const uint8_t set1[] = {
        0x36, 0xe0, 0xb6, 0xe0, 0x53, 0xe0, 0xd3, 0xe0, 0x36, 0xb6,
        0xe0, 0x51, 0xe0, 0xd1,
    };
    QTestState *qts = kbd_start();

    kbc_set_mode(qts, 0x00);
    kbd_key(qts, "shift", true);
    kbd_key(qts, "insert", true);
    kbd_key(qts, "insert", true);
    kbd_key(qts, "insert", false);
    kbd_expect(qts, left, 13);
    kbd_key(qts, "kp_divide", true);
    kbd_key(qts, "kp_divide", false);
    kbd_key(qts, "shift", false);
    kbd_expect(qts, left + 13, sizeof(left) - 13);

    kbd_key(qts, "shift", true);
    kbd_key(qts, "shift_r", true);
    kbd_key(qts, "up", true);
    kbd_expect(qts, both_down, sizeof(both_down));
    kbd_key(qts, "up", false);
    kbd_key(qts, "shift", false);
    kbd_key(qts, "shift_r", false);
    kbd_expect(qts, both_up, sizeof(both_up));

    g_assert_cmphex(kbd_send(qts, 0xed), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0x02), ==, 0xfa);
    kbd_key(qts, "left", true);
    kbd_key(qts, "left", false);
    kbd_expect(qts, num_lock, 10);
    kbd_key(qts, "kp_divide", true);
    kbd_key(qts, "kp_divide", false);
    kbd_expect(qts, num_lock + 10, 5);
    kbd_key(qts, "shift_r", true);
    kbd_key(qts, "left", true);
    kbd_key(qts, "left", false);
    kbd_key(qts, "shift_r", false);
    kbd_expect(qts, num_lock + 15, sizeof(num_lock) - 15);

    /* Set 1 from the controller's translation of set 2 */
    g_assert_cmphex(kbd_send(qts, 0xed), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0x00), ==, 0xfa);
    kbc_set_mode(qts, 0x40);
    kbd_key(qts, "shift_r", true);
    kbd_key(qts, "delete", true);
    kbd_key(qts, "delete", false);
    kbd_key(qts, "shift_r", false);
    kbd_expect(qts, set1, 10);
    kbd_key(qts, "pgdn", true);
    kbd_key(qts, "pgdn", false);
    kbd_expect(qts, set1 + 10, 4);

    /* and from the keyboard */
    kbc_set_mode(qts, 0x00);
    g_assert_cmphex(kbd_send(qts, 0xf0), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0x01), ==, 0xfa);
    kbd_key(qts, "shift_r", true);
    kbd_key(qts, "delete", true);
    kbd_key(qts, "delete", false);
    kbd_key(qts, "shift_r", false);
    kbd_expect(qts, set1, 10);
    qtest_quit(qts);
}

/*
 * Scan code set 3: a key repeats and sends its break code as its type tells
 * (pp. 23, 24, 34-36), and the keypad's - and / have codes of their own.
 */
static void test_460gx_kbd_set3_keys(void)
{
    static const uint8_t def[] = {
        0x1c, 0x1c, 0x12, 0xf0, 0x12, 0x67, 0x84, 0x77,
    };
    static const uint8_t make_break[] = {
        0x1c, 0xf0, 0x1c, 0x84, 0x84, 0xf0, 0x84, 0x67, 0x67,
    };
    static const uint8_t again[] = { 0x1c };
    static const char *const keys[] = {
        "a", "shift", "insert", "kp_subtract", "kp_divide",
    };
    QTestState *qts = kbd_start();
    size_t i;

    kbc_set_mode(qts, 0x00);
    g_assert_cmphex(kbd_send(qts, 0xf0), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0x03), ==, 0xfa);
    for (i = 0; i < ARRAY_SIZE(keys); i++) {
        kbd_key(qts, keys[i], true);
        kbd_key(qts, keys[i], true);
        kbd_key(qts, keys[i], false);
    }
    kbd_expect(qts, def, sizeof(def));

    /* All keys make/break, - typematic/make/break, Insert typematic */
    g_assert_cmphex(kbd_send(qts, 0xfa), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0xfc), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0x1c), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0xfb), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0x67), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0xf4), ==, 0xfa);
    for (i = 0; i < 3; i++) {
        static const char *const k[] = { "a", "kp_subtract", "insert" };

        kbd_key(qts, k[i], true);
        kbd_key(qts, k[i], true);
        kbd_key(qts, k[i], false);
    }
    kbd_expect(qts, make_break, sizeof(make_break));

    /* Set Default brings back the default types, and set 2. */
    g_assert_cmphex(kbd_send(qts, 0xf6), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0xf0), ==, 0xfa);
    g_assert_cmphex(kbd_send(qts, 0x03), ==, 0xfa);
    kbd_key(qts, "a", true);
    kbd_key(qts, "a", false);
    kbd_expect(qts, again, sizeof(again));
    qtest_quit(qts);
}

/*
 * The keyboard's completion code comes 300-500 ms after the ACK of a Reset
 * (p. 20).  Until then the keyboard ignores its lines, and the controller
 * answers a byte for it with FEh and the time-out bit (Keyboard/Auxiliary
 * Device Controller, p. 4).
 */
static void test_460gx_kbd_reset(void)
{
    static const uint8_t bat[] = { 0xaa };
    QTestState *qts = kbd_start();

    kbc_set_mode(qts, 0x00);
    g_assert_cmphex(kbd_send(qts, 0x00), ==, 0xfe);
    g_assert_cmphex(kbd_send(qts, 0xff), ==, 0xfa);
    kbd_key(qts, "a", true);
    kbd_key(qts, "a", false);
    qtest_clock_step(qts, 280 * 1000000LL);
    g_assert_false(kbd_output_full(qts));
    qtest_writeb(qts, sio_port(I8042_DATA), 0xf2);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x51);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_DATA)), ==, 0xfe);
    qtest_clock_step(qts, 220 * 1000000LL);
    kbd_expect(qts, bat, sizeof(bat));
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x10);
    g_assert_cmphex(kbd_send(qts, 0xee), ==, 0xee);
    qtest_quit(qts);
}

static void kbc_write_ram(QTestState *qts, uint8_t addr, uint8_t val)
{
    qtest_writeb(qts, sio_port(I8042_STATUS), 0x60 + addr);
    qtest_writeb(qts, sio_port(I8042_DATA), val);
}

/*
 * The controller's RAM, the poll commands and the password (IBM PS/2 Hardware
 * Interface Technical Reference, Keyboard/Auxiliary Device Controller,
 * October 1990, pp. 2, 3, 8-10), also from a saved state in the secure mode.
 */
static void test_460gx_kbd_password(void)
{
    static const uint8_t last_break[] = { 0x5a, 0xae };
    g_autoptr(GError) error = NULL;
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-kbd-XXXXXX", &error);
    g_autofree char *state = NULL;
    g_autofree char *args = NULL;
    QTestState *qts = kbd_start();
    int i;

    g_assert_no_error(error);
    state = g_build_filename(tmpdir, "state", NULL);
    args = g_strdup_printf("-machine 460gx -cpu merced -m 256M "
                           "-incoming file:%s", state);

    kbc_set_mode(qts, 0x40);
    for (i = 1; i < 0x20; i++) {
        g_assert_cmphex(kbc_command(qts, 0x20 + i), ==, 0x00);
        kbc_write_ram(qts, i, 0x80 | i);
    }
    for (i = 1; i < 0x20; i++) {
        g_assert_cmphex(kbc_command(qts, 0x20 + i), ==, 0x80 | i);
        kbc_write_ram(qts, i, 0);
    }
    g_assert_cmphex(kbc_command(qts, 0x20), ==, 0x40);

    /* Bits 1 and 0 of the port are the data lines, high when idle. */
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xc1);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x38);
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xc2);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x88);
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xff);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x18);

    /* No password: Enable Password does nothing. */
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xa6);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)), ==, 0x18);
    g_assert_cmphex(kbc_command(qts, 0xa4), ==, 0xf1);

    /* "abc" in set 1, with a byte for each end of the secure mode */
    kbc_write_ram(qts, 0x13, 0x51);
    kbc_write_ram(qts, 0x14, 0x5a);
    kbc_write_ram(qts, 0x16, 0x2a);
    kbc_write_ram(qts, 0x17, 0x36);
    qtest_writeb(qts, sio_port(I8042_STATUS), 0xa5);
    qtest_writeb(qts, sio_port(I8042_DATA), 0x1e);
    qtest_writeb(qts, sio_port(I8042_DATA), 0x30);
    qtest_writeb(qts, sio_port(I8042_DATA), 0x2e);
    qtest_writeb(qts, sio_port(I8042_DATA), 0x00);
    g_assert_cmphex(kbc_command(qts, 0xa4), ==, 0xfa);
    g_assert_cmphex(kbc_command(qts, 0xa6), ==, 0x51);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)) & 0x10, ==, 0);

    /* No command and no data until the match */
    qtest_writeb(qts, sio_port(I8042_STATUS), 0x20);
    qtest_writeb(qts, sio_port(I8042_DATA), 0xee);
    g_assert_false(kbd_output_full(qts));
    kbd_key(qts, "a", true);
    kbd_key(qts, "a", false);
    kbd_key(qts, "c", true);
    kbd_key(qts, "c", false);
    kbd_key(qts, "a", true);
    kbd_key(qts, "a", false);
    ia64_migrate_to_file(qts, state);
    qtest_quit(qts);

    qts = qtest_init(args);
    ia64_wait_migration(qts);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)) & 0x10, ==, 0);
    kbd_key(qts, "shift", true);
    kbd_key(qts, "b", true);
    kbd_key(qts, "b", false);
    kbd_key(qts, "shift", false);
    g_assert_false(kbd_output_full(qts));
    kbd_key(qts, "c", true);
    g_assert_cmphex(qtest_readb(qts, sio_port(I8042_STATUS)) & 0x11, ==, 0x11);
    kbd_key(qts, "c", false);
    kbd_expect(qts, last_break, sizeof(last_break));
    g_assert_cmphex(kbd_send(qts, 0xee), ==, 0xee);
    g_assert_cmphex(kbc_command(qts, 0xa4), ==, 0xfa);
    qtest_quit(qts);
    g_assert_cmpint(g_unlink(state), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * UART1's interrupt reaches the ISA IRQ its Interrupt Select register names,
 * and only while the logical device is active.  The PID's Delivery Status of
 * a level-triggered entry shows the input's level (SSDM Table 2-10).
 */
static void test_460gx_superio_irq(void)
{
    const uint32_t rte3 = IA64_IOSAPIC_RTE_BASE + 3 * 2;
    const uint32_t rte4 = IA64_IOSAPIC_RTE_BASE + 4 * 2;
    const uint32_t level_masked = IA64_IOSAPIC_RTE_LEVEL |
                                  IA64_IOSAPIC_RTE_MASK | 0x40;
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    uint32_t cfg = SIO_CONFIG_PORT;

    sio_start_uart1(qts);
    iosapic_write(qts, rte3, level_masked);
    iosapic_write(qts, rte4, level_masked);
    qtest_writeb(qts, sio_port(cfg), SIO_ENTER_KEY);
    sio_write(qts, cfg, SIO_REG_LDN, SIO_LDN_UART1);
    g_assert_cmphex(iosapic_read(qts, rte4) & IA64_IOSAPIC_RTE_DELIVERY,
                    ==, 0);
    /* MCR resets to 0, and OUT2 enables the interrupt output (7.1.7). */
    g_assert_cmphex(qtest_readb(qts, sio_port(0x3f8 + SIO_UART_MCR)), ==, 0);
    qtest_writeb(qts, sio_port(0x3f8 + SIO_UART_IER), SIO_UART_IER_THRI);
    g_assert_cmphex(iosapic_read(qts, rte4) & IA64_IOSAPIC_RTE_DELIVERY,
                    ==, 0);
    qtest_writeb(qts, sio_port(0x3f8 + SIO_UART_MCR), SIO_UART_MCR_OUT2);
    g_assert_cmphex(iosapic_read(qts, rte4) & IA64_IOSAPIC_RTE_DELIVERY,
                    !=, 0);
    qtest_writeb(qts, sio_port(0x3f8 + SIO_UART_MCR), 0);
    g_assert_cmphex(iosapic_read(qts, rte4) & IA64_IOSAPIC_RTE_DELIVERY,
                    ==, 0);
    qtest_writeb(qts, sio_port(0x3f8 + SIO_UART_MCR), SIO_UART_MCR_OUT2);
    sio_write(qts, cfg, SIO_LDN_IRQ, 3);
    g_assert_cmphex(iosapic_read(qts, rte4) & IA64_IOSAPIC_RTE_DELIVERY,
                    ==, 0);
    g_assert_cmphex(iosapic_read(qts, rte3) & IA64_IOSAPIC_RTE_DELIVERY,
                    !=, 0);
    sio_write(qts, cfg, SIO_LDN_ACTIVATE, 0);
    g_assert_cmphex(iosapic_read(qts, rte3) & IA64_IOSAPIC_RTE_DELIVERY,
                    ==, 0);
    qtest_quit(qts);
}

/* The UART receives at the speed of the line, one FIFO at a time at most. */
static void test_460gx_uart_receive_speed(void)
{
    const uint32_t uart = 0x3f8;
    const int64_t char_time = 10 * NANOSECONDS_PER_SECOND / 115200 + 1;
    uint8_t sent[200];
    size_t received = 0, allowed = 1;
    QTestState *qts;
    int sockets[2];

    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    qts = qtest_initf("-machine 460gx -cpu merced -m 256M -S "
                      "-chardev socket,id=uart1,fd=%d -serial chardev:uart1",
                      sockets[1]);
    close(sockets[1]);
    sio_start_uart1(qts);
    qtest_writeb(qts, sio_port(uart + SIO_UART_LCR), SIO_UART_LCR_DLAB);
    qtest_writeb(qts, sio_port(uart), 1);
    qtest_writeb(qts, sio_port(uart + 1), 0);
    qtest_writeb(qts, sio_port(uart + SIO_UART_LCR), 0x03);
    qtest_writeb(qts, sio_port(uart + SIO_UART_FCR), SIO_UART_FCR_ENABLE);

    for (size_t i = 0; i < sizeof(sent); i++) {
        sent[i] = i * 7;
    }
    g_assert_cmpint(send(sockets[0], sent, sizeof(sent), 0), ==, sizeof(sent));

    while (received < sizeof(sent)) {
        gint64 deadline = g_get_monotonic_time() + 100 * G_TIME_SPAN_SECOND;
        size_t before = received;

        while (received == before) {
            g_assert_cmpint(g_get_monotonic_time(), <, deadline);
            while (qtest_readb(qts, sio_port(uart + SIO_UART_LSR)) &
                   SIO_UART_LSR_DR) {
                g_assert_cmpuint(received, <, sizeof(sent));
                g_assert_cmphex(qtest_readb(qts, sio_port(uart)),
                                ==, sent[received]);
                received++;
            }
        }
        g_assert_cmpuint(received, <=, allowed);
        qtest_clock_step(qts, 5 * char_time);
        allowed += 5;
    }
    qtest_quit(qts);
    close(sockets[0]);
}

static void test_460gx_config_ports(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    uint8_t reg;

    /* Out of reset CBN is FFh: the chipset answers there, not on bus 0. */
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x00, 0, PCI_VENDOR_ID), ==,
                    0x84e08086);
    /*
     * CBN lives in bus 0 device 10h, which is a register file of its own --
     * not the expander port that bus CBN carries at the same device number.
     */
    g_assert_cmphex(cf8_readl(qts, 0, IA64_CBN_DEVICE, 0, 0x40) & 0xff,
                    ==, 0xff);
    /* One chipset bus from CBN on: HP-UX's lion_get_cbn reads it at 44h. */
    g_assert_cmphex(cf8_readl(qts, 0, IA64_CBN_DEVICE, 0, 0x44) & 0xff,
                    ==, 0x01);
    /* ... and bus 0 is the real compatibility bus: the PID at 00:00.0. */
    g_assert_cmphex(cf8_readl(qts, 0, IA64_460GX_PID_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x123d8086);
    /* The PID's enable bits are a register, its input states are not. */
    for (reg = 0x6c; reg <= 0x74; reg += 4) {
        cf8_writel(qts, 0, IA64_460GX_PID_SLOT, 0, reg, 0xc0000033);
        g_assert_cmphex(cf8_readl(qts, 0, IA64_460GX_PID_SLOT, 0, reg), ==,
                        reg == 0x6c ? 0xc0000033 : 0);
    }
    g_assert_cmphex(cf8_readl(qts, 0, 5, 0, PCI_VENDOR_ID), ==, 0x12298086);
    /* The i2000's expander ports: WXB at 12h/13h, GXB at 14h (three fns). */
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x12, 1, PCI_VENDOR_ID), ==,
                    0x84e68086);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x13, 1, PCI_VENDOR_ID), ==,
                    0x84e68086);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, PCI_VENDOR_ID), ==,
                    0x84ea8086);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 2, PCI_VENDOR_ID), ==,
                    0x84e28086);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x15, 0, PCI_VENDOR_ID), ==,
                    0xffffffff);

    /* Program CBN through the device reserved for it, as firmware does. */
    cf8_select(qts, 0, IA64_CBN_DEVICE, 0, IA64_CBN_REG);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 IA64_CBN_BUS);

    /* The chipset has moved: the SAC answers on CBN ... */
    g_assert_cmphex(cf8_readl(qts, IA64_CBN_BUS, 0x00, 0, PCI_VENDOR_ID), ==,
                    0x84e08086);
    g_assert_cmphex(cf8_readl(qts, IA64_CBN_BUS, 0x04, 0, PCI_VENDOR_ID), ==,
                    0x84e18086);

    /* ... and bus 0 now forwards to the machine's real devices. */
    g_assert_cmphex(cf8_readl(qts, 0, IA64_460GX_IFB_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x76008086);
    g_assert_cmphex(cf8_readl(qts, 0, IA64_460GX_PID_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x123d8086);
    /*
     * A bus no expander port claims reaches no device: the WXB's bus answers
     * only once its port has a number.  The vendor firmware numbers two buses
     * per expander and scans bus 1, Expander 0's empty bus b, before it gives
     * the WXB's port a bus 2.
     */
    g_assert_cmphex(cf8_readl(qts, IA64_460GX_WXB0_BUS,
                              IA64_460GX_WXB0_SCSI_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0xffffffff);
    cf8_select(qts, IA64_CBN_BUS, 0x12, 0, 0x48);
    qtest_writew(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 0x0202);
    g_assert_cmphex(cf8_readl(qts, 1, IA64_460GX_WXB0_SCSI_SLOT, 0,
                              PCI_VENDOR_ID), ==, 0xffffffff);
    g_assert_cmphex(cf8_readl(qts, 2, IA64_460GX_WXB0_SCSI_SLOT, 0,
                              PCI_VENDOR_ID), ==, 0x12161077);
    cf8_select(qts, IA64_CBN_BUS, 0x12, 0, 0x48);
    qtest_writew(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 IA64_460GX_WXB0_BUS * 0x0101);
    g_assert_cmphex(cf8_readl(qts, IA64_460GX_WXB0_BUS,
                              IA64_460GX_WXB0_SCSI_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x12161077);

    /*
     * "On the bus that the chipset is mapped into (determined by the CBN
     * register), Device Numbers 0-31 are reserved for the 460GX chipset
     * components as shown in Table 2-1.  All other devices numbers are
     * forwarded to the selected bus" (SSDM 2.3.1).  So point CBN at a bus a
     * root really carries: the whole bus becomes chipset space, and the SCSI
     * adapter that answered a moment ago must stop answering.  Looking an
     * unpopulated chipset device number up on the PCI buses instead is what
     * would alias a real device's config space into the chipset's window.
     */
    cf8_select(qts, 0, IA64_CBN_DEVICE, 0, IA64_CBN_REG);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 IA64_460GX_WXB0_BUS);
    /* The SCSI adapter's device number is the SAC's there now, not its own. */
    g_assert_cmphex(cf8_readl(qts, IA64_460GX_WXB0_BUS,
                              IA64_460GX_WXB0_SCSI_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x84e08086);
    /* And a device number the chipset does not populate reads absent. */
    g_assert_cmphex(cf8_readl(qts, IA64_460GX_WXB0_BUS, 0x0f, 0,
                              PCI_VENDOR_ID), ==, 0xffffffff);
    cf8_select(qts, 0, IA64_CBN_DEVICE, 0, IA64_CBN_REG);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 IA64_CBN_BUS);

    /*
     * Expander port 0 sits at device 10h on bus CBN and shares neither
     * storage nor meaning with the CBN window on bus 0: programming its
     * registers must not move the chipset.
     */
    cf8_select(qts, IA64_CBN_BUS, IA64_CBN_DEVICE, 0, IA64_CBN_REG);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 0x55);
    g_assert_cmphex(cf8_readl(qts, 0, IA64_CBN_DEVICE, 0, IA64_CBN_REG) & 0xff,
                    ==, IA64_CBN_BUS);
    g_assert_cmphex(cf8_readl(qts, IA64_CBN_BUS, 0x00, 0, PCI_VENDOR_ID), ==,
                    0x84e08086);
    g_assert_cmphex(cf8_readl(qts, 0x55, 0x00, 0, PCI_VENDOR_ID), ==,
                    0xffffffff);

    /* An empty device number reads as absent, not as zero. */
    g_assert_cmphex(cf8_readl(qts, 0, 0x1d, 0, PCI_VENDOR_ID), ==, 0xffffffff);

    /*
     * Configuration cycles route by each port's Bus Number / Subordinate Bus
     * Number pair (SSDM 2.3.1): number the WXB's port a 0x12 and its bus
     * answers there, the port's own number as a type 0 cycle even before
     * SUBNO is raised.  Bus 0 stays the compatibility bus (2.2.1), and the
     * compatibility port's own number reaches it as well (Table 2-1).
     */
    cf8_select(qts, IA64_CBN_BUS, 0x12, 0, 0x48);
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 0x12);
    g_assert_cmphex(cf8_readl(qts, 0x12, IA64_460GX_WXB0_SCSI_SLOT, 0,
                              PCI_VENDOR_ID), ==, 0x12161077);
    g_assert_cmphex(cf8_readl(qts, 0x13, IA64_460GX_WXB0_SCSI_SLOT, 0,
                              PCI_VENDOR_ID), ==, 0xffffffff);
    cf8_select(qts, IA64_CBN_BUS, IA64_CBN_DEVICE, 0, 0x48);
    qtest_writew(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 0xd0d0);
    g_assert_cmphex(cf8_readl(qts, 0xd0, IA64_460GX_IFB_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x76008086);
    g_assert_cmphex(cf8_readl(qts, 0, IA64_460GX_IFB_SLOT, 0, PCI_VENDOR_ID),
                    ==, 0x76008086);

    /*
     * Port 0xCF9 is the bridge's reset control: a byte write with RST_CPU
     * set resets the system, the dword writes of the config address do not.
     * The reset re-seeds the chipset store, so CBN coming back as FFh -- the
     * chipset answering on bus FF again -- is what shows the machine went
     * through reset.
     */
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0xcf9),
                 0x06);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x00, 0, PCI_VENDOR_ID), ==,
                    0x84e08086);
    g_assert_cmphex(cf8_readl(qts, IA64_CBN_BUS, 0x00, 0, PCI_VENDOR_ID), ==,
                    0xffffffff);
    qtest_quit(qts);

    /* zx1 is a different chipset and answers no configuration cycles here. */
    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmphex(cf8_readl(qts, 0, 0x00, 0, PCI_VENDOR_ID), ==, 0xffffffff);
    qtest_quit(qts);
}

/*
 * The GXB's function 1 on the chipset bus (FFh out of reset) has two aperture
 * bases: the header BAR APBASE (10h) shows while AGPSIZ bit 3 is clear,
 * BAPBASE (98h) while it is set, and neither without a size.  Each is a
 * 64-bit memory BAR whose bits below the size and bits 27:12 read 0 (SSDM
 * 7.1, 7.2.1) and keeps its own contents.  The vendor firmware's 4 GiB
 * BAPBASE stays as written, and so does its later APBASE.
 */
static void test_460gx_agp_aperture(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");

    /* Out of reset there is no size, so neither face shows a base. */
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0xa0) >> 16, ==, 0);
    cf8_writel(qts, 0xff, 0x14, 1, 0x98, 0xf0000000);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x98), ==, 0);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x10), ==, 0);

    /* The vendor firmware: AGPSIZ 09h, then BAPBASE at 4 GiB. */
    cf8_writel(qts, 0xff, 0x14, 1, 0xa0, 0x000900b4);
    cf8_writel(qts, 0xff, 0x14, 1, 0x98, 0x00000000);
    cf8_writel(qts, 0xff, 0x14, 1, 0x9c, 0x00000001);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x98), ==, 0x00000004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x9c), ==, 0x00000001);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x10), ==, 0);
    /* GXBCTL keeps its three control bits; AGPSIZ bits 4:0 are writable. */
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0xa0) & 0x00ff00ff, ==,
                    0x00090004);

    /* Bit 3 clear: APBASE shows its own contents, BAPBASE reads 0. */
    cf8_writel(qts, 0xff, 0x14, 1, 0xa0, 0x00010004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x10), ==, 0x00000004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x14), ==, 0);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x98), ==, 0);
    cf8_writel(qts, 0xff, 0x14, 1, 0x10, 0xd0000000);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x10), ==, 0xd0000004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x14), ==, 0);
    cf8_writel(qts, 0xff, 0x14, 1, 0xa0, 0x00090004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x98), ==, 0x00000004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x9c), ==, 0x00000001);

    /*
     * With an AGP master the vendor firmware then clears bit 3 and writes
     * only APBASE's low dword (`sal_b` 4B513C-4B595C).
     */
    cf8_writel(qts, 0xff, 0x14, 1, 0xa0, 0x00020004);
    cf8_writel(qts, 0xff, 0x14, 1, 0x10, 0x80000000);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x10), ==, 0x80000004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x14), ==, 0);

    /* 1 GB: the base BAR sizes as 1 GB over the GXB's 40 address bits. */
    cf8_writel(qts, 0xff, 0x14, 1, 0xa0, 0x000a0004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x98), ==, 0x00000004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x9c), ==, 0x00000001);
    cf8_writel(qts, 0xff, 0x14, 1, 0x98, 0xffffffff);
    cf8_writel(qts, 0xff, 0x14, 1, 0x9c, 0xffffffff);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x98), ==, 0xc0000004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x9c), ==, 0x000000ff);

    /* No size (the firmware found no SRAM): nothing shows, nothing sticks. */
    cf8_writel(qts, 0xff, 0x14, 1, 0xa0, 0x00100004);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x98), ==, 0);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x10), ==, 0);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0xa0) >> 16, ==, 0x10);

    /* Scope: function 0 and the rest of function 1 are plain storage. */
    cf8_writel(qts, 0xff, 0x14, 0, 0x9c, 0x00000001);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 0, 0x9c), ==, 0x00000001);
    cf8_writel(qts, 0xff, 0x14, 1, 0x94, 0xdeadbeef);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x14, 1, 0x94), ==, 0xdeadbeef);

    qtest_quit(qts);
}

/*
 * The SAC's function-0 indexed register file: 64h selects an entry, 70h-73h is
 * the window onto it.  Undocumented -- the SSDM publishes only the SAC's
 * error, monitor and interrupt registers -- but the vendor firmware walks it
 * unmistakably, writing an entry number to 64h, reading 64h back, then reading
 * and rewriting 70h, over Table 2-1's chipset device numbers.  Backed by one
 * cell, as plain config storage is, every entry aliases: the firmware's own
 * walk reads at one entry what it wrote at the one before, so what it decides
 * about which expander ports exist comes from the alias rather than from the
 * machine.  Each SAC has its own file.
 */
#define IA64_SAC_IDX_REG    0x64
#define IA64_SAC_IDX_DATA   0x70

static void sac_idx_write(QTestState *qts, uint8_t sac, uint8_t entry,
                          uint32_t value)
{
    cf8_select(qts, 0xff, sac, 0, IA64_SAC_IDX_REG);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 entry);
    cf8_select(qts, 0xff, sac, 0, IA64_SAC_IDX_DATA);
    qtest_writel(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 value);
}

static uint32_t sac_idx_read(QTestState *qts, uint8_t sac, uint8_t entry)
{
    cf8_select(qts, 0xff, sac, 0, IA64_SAC_IDX_REG);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 entry);
    return cf8_readl(qts, 0xff, sac, 0, IA64_SAC_IDX_DATA);
}

/*
 * One byte of a Memory Card A DIMM's SPD EEPROM, read the way the vendor
 * firmware's sizing loop does: raise bit 0 of register 48h in the MAC
 * function (4-7) that selects the row within a stack, name the DIMM's I2C
 * address (54h-57h = stack 0, 50h-53h = stack 1, bit 7 = read) in the SAC's
 * IIADR register, then read the byte through the card's function 2.
 */
static uint8_t spd_read(QTestState *qts, unsigned row, unsigned off)
{
    unsigned fn;

    for (fn = 4; fn < 8; fn++) {
        cf8_writel(qts, 0xff, 0x05, fn, 0x48, fn - 4 == row % 4 ? 1 : 0);
    }
    cf8_writel(qts, 0xff, 0x00, 0, 0x68, row < 4 ? 0xd4 : 0xd0);
    return cf8_readl(qts, 0xff, 0x05, 2, off & 0xfc) >> ((off & 3) * 8);
}

/*
 * The SPD images follow -m: rows of four identical DIMMs are populated from
 * the largest Table 5-2 geometry down, 64 MB row increments, eight rows.
 * The sizing loop reads bytes 2, 3, 4, 5 and 17 and computes
 * 2^(rows+columns) x banks x ranks x 8 bytes per DIMM.
 */
static void spd_assert_row(QTestState *qts, unsigned row, unsigned row_bits,
                           unsigned col_bits, unsigned ranks, unsigned banks)
{
    g_assert_cmpuint(spd_read(qts, row, 2), ==, 4);
    g_assert_cmpuint(spd_read(qts, row, 3), ==, row_bits);
    g_assert_cmpuint(spd_read(qts, row, 4), ==, col_bits);
    g_assert_cmpuint(spd_read(qts, row, 5), ==, ranks);
    g_assert_cmpuint(spd_read(qts, row, 17), ==, banks);
}

static void spd_assert_empty(QTestState *qts, unsigned row)
{
    g_assert_cmpuint(spd_read(qts, row, 2), ==, 0);
    g_assert_cmpuint(spd_read(qts, row, 3), ==, 0);
}

static void test_460gx_spd_follows_ram_size(void)
{
    QTestState *qts;
    unsigned row, sum, i;

    /* 1 GiB: one row of 32Mx72 (256 MB) DIMMs, the i2000's four slots. */
    qts = qtest_init("-machine 460gx -cpu merced -m 1G -S");
    spd_assert_row(qts, 0, 13, 10, 1, 4);
    for (row = 1; row < 8; row++) {
        spd_assert_empty(qts, row);
    }
    /* Identity bytes and the byte-63 checksum of that image. */
    g_assert_cmpuint(spd_read(qts, 0, 6), ==, 72);
    g_assert_cmpuint(spd_read(qts, 0, 11), ==, 2);
    g_assert_cmpuint(spd_read(qts, 0, 31), ==, 0x40);
    for (sum = 0, i = 0; i < 63; i++) {
        sum += spd_read(qts, 0, i);
    }
    g_assert_cmpuint(spd_read(qts, 0, 63), ==, sum & 0xff);
    /* Without a row selected, or with two, the tunnel answers nothing. */
    for (i = 4; i < 8; i++) {
        cf8_writel(qts, 0xff, 0x05, i, 0x48, i < 6 ? 1 : 0);
    }
    cf8_writel(qts, 0xff, 0x00, 0, 0x68, 0xd4);
    g_assert_cmpuint(cf8_readl(qts, 0xff, 0x05, 2, 0) & 0xff0000, ==, 0);
    qtest_quit(qts);

    /*
     * 6 GiB + 256 MB: a 4 GB row of 64Mx72x2 (1 GB) DIMMs, a 2 GB row of
     * 64Mx72 (512 MB), then 256 MB as a row of 8Mx72 (64 MB) DIMMs -- the
     * second stack's first row, reached through I2C address 50h.
     */
    qts = qtest_init("-machine 460gx -cpu merced -m 6400M -S");
    spd_assert_row(qts, 0, 13, 11, 2, 4);
    spd_assert_row(qts, 1, 13, 11, 1, 4);
    spd_assert_row(qts, 2, 12, 9, 1, 4);
    g_assert_cmpuint(spd_read(qts, 0, 31), ==, 0x80);
    g_assert_cmpuint(spd_read(qts, 2, 13), ==, 8);
    for (row = 3; row < 8; row++) {
        spd_assert_empty(qts, row);
    }
    qtest_quit(qts);
}

/*
 * The low DRAM band ends at the lowest programmed PCIS: "10_0000h - PCIS[7]"
 * decodes to DRAM, "PCIS[7] - FDFF_FFFFh" to PCI, and DRAM resumes at
 * "1_0000_0000h to TOM" (SSDM Table 4-1) -- memory behind the gap "is moved
 * so that it is addressed above 4 GB" (4.1.5).  The vendor firmware programs
 * PCIS 40h (2 GB) once it has sized 4 GB of DIMMs and reports a TOM of 6 GB.
 */
static void test_460gx_pcis_moves_dram_gap(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 3G -S");
    const uint64_t two_gb = 0x80000000ULL, four_gb = 0x100000000ULL;

    /* Static layout first: 3 GiB contiguous from 0. */
    qtest_writel(qts, two_gb - 0x10, 0x11111111);
    qtest_writel(qts, two_gb, 0x22222222);
    qtest_writel(qts, two_gb + 0x40000000 - 0x10, 0x33333333);
    g_assert_cmphex(qtest_readl(qts, two_gb), ==, 0x22222222);

    /* PCIS 40h on the compatibility port opens the gap at 2 GiB. */
    cf8_writel(qts, 0xff, 0x10, 0, 0x84, 0x40);
    g_assert_cmphex(qtest_readl(qts, two_gb - 0x10), ==, 0x11111111);
    g_assert_cmphex(qtest_readl(qts, two_gb), !=, 0x22222222);
    g_assert_cmphex(qtest_readl(qts, four_gb), ==, 0x22222222);
    g_assert_cmphex(qtest_readl(qts, four_gb + 0x40000000 - 0x10), ==,
                    0x33333333);
    /* What is written above 4 GiB is the same DRAM the gap displaced. */
    qtest_writel(qts, four_gb + 0x100, 0x44444444);

    /* A lower PCIS on another port lowers the band with it. */
    cf8_writel(qts, 0xff, 0x14, 0, 0x84, 0x20);
    g_assert_cmphex(qtest_readl(qts, two_gb - 0x10), !=, 0x11111111);
    g_assert_cmphex(qtest_readl(qts, four_gb + 0x40000000 - 0x10), ==,
                    0x11111111);
    g_assert_cmphex(qtest_readl(qts, four_gb + 0x40000000 + 0x100), ==,
                    0x44444444);

    /* FFh (empty port) and 00h (reset) carry no window: back to static. */
    cf8_writel(qts, 0xff, 0x14, 0, 0x84, 0xff);
    cf8_writel(qts, 0xff, 0x10, 0, 0x84, 0x00);
    g_assert_cmphex(qtest_readl(qts, two_gb), ==, 0x22222222);
    g_assert_cmphex(qtest_readl(qts, two_gb + 0x100), ==, 0x44444444);
    g_assert_cmphex(qtest_readl(qts, two_gb - 0x10), ==, 0x11111111);
    qtest_quit(qts);
}

static void test_460gx_sac_indexed_file(void)
{
    QTestState *qts = ia64_vpc_start("");

    /* The selector reads back, which is how the firmware checks it took. */
    cf8_select(qts, 0xff, 0x00, 0, IA64_SAC_IDX_REG);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 0x13);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x00, 0, IA64_SAC_IDX_REG) & 0xff,
                    ==, 0x13);

    /*
     * An entry nobody has written reads the device-present word (SSDM 2.2.1
     * DEVNPRES, bit n = Table 2-1 device n, set = absent): the two SACs, the
     * SDC, Memory Card A and expander ports 10h, 12h, 13h and 14h are
     * populated, everything else is not.  The vendor firmware takes bit 20
     * (device 14h) as "no GXB" and parks the AGP root when it is set.
     */
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0x14), ==, 0xffe2ffcc);
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0xfe) & (1u << 20), ==, 0);
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0xfe) & (1u << 16), ==, 0);
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0xfe) & (1u << 22), !=, 0);

    /*
     * Function 0's 60h, read as a byte after 78h is written 0, is the
     * number of expanders (Table 2-1: four).  The firmware bounds its port
     * loop with it; open bus there numbers 16 rounds of phantom ports.
     */
    cf8_select(qts, 0xff, 0x00, 0, 0x78);
    qtest_writeb(qts,
                 IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(IA64_CFC_PORT),
                 0x00);
    g_assert_cmphex(cf8_readl(qts, 0xff, 0x00, 0, 0x60) & 0xff, ==, 4);

    /* Entries keep their own values rather than sharing one cell. */
    sac_idx_write(qts, 0x00, 0x10, 0x11223344);
    sac_idx_write(qts, 0x00, 0x12, 0x55667788);
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0x10), ==, 0x11223344);
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0x12), ==, 0x55667788);
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0x14), ==, 0xffe2ffcc);

    /* And the second SAC has a file of its own. */
    sac_idx_write(qts, 0x01, 0x10, 0x99aabbcc);
    g_assert_cmphex(sac_idx_read(qts, 0x01, 0x10), ==, 0x99aabbcc);
    g_assert_cmphex(sac_idx_read(qts, 0x00, 0x10), ==, 0x11223344);

    qtest_quit(qts);
}

/*
 * The 460GX variable gap follows the expander ports' PCIS registers (SSDM
 * 4.1.3.1: each port decodes from PCIS x 32M up to the next port's PCIS).
 * The vendor DSDT hands those slices out as root windows -- PCI0 from
 * PCIS(10h), PCI3 (the GXB) from PCIS(14h) below it -- so a BAR a guest puts
 * in any of them has to decode, and one below every programmed PCIS must
 * not.  FFh is what the firmware writes for an empty port.
 */
static void test_460gx_pcis_window(void)
{
    /* The OHCI at 00:02.0 on the compatibility bus; HcRevision reads 10h. */
    const uint64_t bar = 0xa9000000ULL;
    const uint64_t cfc = IA64_LEGACY_IO_BASE +
                         ia64_sparse_io_offset(IA64_CFC_PORT);
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");

    ia64_cfg_writel(qts, 0, 2, 0, PCI_BASE_ADDRESS_0, bar);
    ia64_cfg_writew(qts, 0, 2, 0, PCI_COMMAND, PCI_COMMAND_MEMORY);
    g_assert_cmphex(qtest_readl(qts, bar), !=, 0x10);

    /* The compatibility port alone opens the gap from B4000000. */
    cf8_select(qts, 0xff, 0x10, 0, 0x84);
    qtest_writeb(qts, cfc, 0x5a);
    g_assert_cmphex(qtest_readl(qts, bar), !=, 0x10);
    g_assert_cmphex(qtest_readl(qts, 0xb5000000ULL), !=, 0x10);
    ia64_cfg_writel(qts, 0, 2, 0, PCI_BASE_ADDRESS_0, 0xb5000000);
    g_assert_cmphex(qtest_readl(qts, 0xb5000000ULL), ==, 0x10);
    ia64_cfg_writel(qts, 0, 2, 0, PCI_BASE_ADDRESS_0, bar);

    /* The GXB's PCIS at A8000000 brings the lower window in. */
    cf8_select(qts, 0xff, 0x14, 0, 0x84);
    qtest_writeb(qts, cfc, 0x54);
    g_assert_cmphex(qtest_readl(qts, bar), ==, 0x10);

    /* An empty port does not extend it. */
    qtest_writeb(qts, cfc, 0xff);
    g_assert_cmphex(qtest_readl(qts, bar), !=, 0x10);
    qtest_quit(qts);
}

static void check_root_window_containment(const char *args)
{
    check_windows_contain_bars(args, root_windows, G_N_ELEMENTS(root_windows));
}

/*
 * Rope 1's root and the display's root own their own windows, cut out of
 * PCI0's, and every BAR the machine assigns lies in its root's: the graphics
 * I/O BAR in rope 4's ports, or rope 3's in slot 2, also with the other
 * graphics adapters and on both risers.  With a QLogic added as well, the
 * board's LSI keeps rope 1's windows and the QLogic takes PCI0's.
 */
static void test_zx1_root_window_containment(void)
{
    check_windows_contain_bars("-machine zx1,ahci=on,ide=on -m 256M -S",
                               zx1_root_windows,
                               G_N_ELEMENTS(zx1_root_windows));
    check_windows_contain_bars("-machine zx1,vga=rage128 -m 256M -S",
                               zx1_root_windows,
                               G_N_ELEMENTS(zx1_root_windows));
    check_windows_contain_bars("-machine zx1,backplane=agp,vga=nv15gl "
                               "-m 256M -S",
                               zx1_root_windows,
                               G_N_ELEMENTS(zx1_root_windows));
    check_windows_contain_bars("-machine zx1,backplane=agp -m 256M -S",
                               zx1_root_windows,
                               G_N_ELEMENTS(zx1_root_windows));
    check_windows_contain_bars("-machine zx1,vga=rv100 -m 256M -S",
                               zx1_root_windows,
                               G_N_ELEMENTS(zx1_root_windows));
    check_windows_contain_bars("-machine zx1,audio=on "
                               "-device isp12160-scsi "
                               "-nic user,model=i82550 "
                               "-nic user,model=e1000 -m 256M -S",
                               zx1_root_windows,
                               G_N_ELEMENTS(zx1_root_windows));
}

static void test_460gx_root_window_containment(void)
{
    /*
     * Every optional device on, a SCSI card added on each root that takes
     * one, and each display adapter in turn: the graphics BARs are the
     * largest on the machine and the ones most likely to grow past the GXB
     * root's window.
     */
    check_root_window_containment("-machine 460gx,audio=on,ide=on "
                                  "-device lsi53c895a,bus=pci "
                                  "-device lsi53c895a,bus=wxb0 "
                                  "-device isp12160-scsi,bus=wxb1 "
                                  "-cpu merced -m 256M -S");
    check_root_window_containment("-machine 460gx,vga=mach64 "
                                  "-cpu merced -m 256M -S");
    check_root_window_containment("-machine 460gx,vga=nv15gl "
                                  "-cpu merced -m 256M -S");
}

/*
 * A SCSI card added with -device to the second WXB root answers there and
 * takes the BARs that the POST writes.
 */
static void test_scsi_addon_resources(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -cpu merced -m 256M -S "
                                     "-device lsi53c895a,bus=wxb1,addr=0");

    g_assert_cmphex(ia64_cfg_readl(qts, IA64_460GX_WXB1_BUS, 0, 0,
                                   PCI_VENDOR_ID), ==, 0x00121000);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_460GX_WXB1_BUS, 0, 0,
                                   PCI_BASE_ADDRESS_0), ==, 0xe001);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_460GX_WXB1_BUS, 0, 0,
                                   PCI_BASE_ADDRESS_1), ==, 0xfc000000);
    g_assert_cmphex(ia64_cfg_readl(qts, IA64_460GX_WXB1_BUS, 0, 0,
                                   PCI_BASE_ADDRESS_2), ==, 0xfc002000);
    g_assert_cmphex(ia64_cfg_readw(qts, IA64_460GX_WXB1_BUS, 0, 0,
                                   PCI_COMMAND) & 0x7, ==, 0x7);
    qtest_quit(qts);
}

static void test_iosapic_version_per_machine(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    uint32_t version;

    version = iosapic_read(qts, 1);
    g_assert_cmphex(version & 0xff, ==, 0x21);
    g_assert_cmpuint((version >> 16) & 0xff, ==, 63);
    qtest_quit(qts);

    /* The rx2600 has no I/O SAPIC at FEC0_0000 (capture ACPI-7). */
    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmpuint(count_unattached_children(qts, "ia64-iosapic"), ==, 0);
    qtest_quit(qts);

    /*
     * The stand-in for i8042=on keeps the ISA range; the ioas' inputs start
     * at 16.
     */
    qts = qtest_init("-machine zx1,i8042=on -m 256M -S");
    version = iosapic_read(qts, 1);
    g_assert_cmphex(version & 0xff, ==, 0x11);
    g_assert_cmpuint((version >> 16) & 0xff, ==, 15);
    qtest_quit(qts);
}

static void test_realfw_chipset_identity(void)
{
    g_autofree char *tmpdir = NULL;
    g_autofree char *path = NULL;
    g_autofree char *quoted_path = NULL;
    g_autofree uint8_t *image = NULL;
    const uint64_t image_size = 0x20000;
    const uint64_t base = 0x100000000ULL - image_size;
    const uint64_t fit_addr = base + 0x10000;
    const uint64_t sale_addr = base + 0x8000;
    g_autoptr(GError) error = NULL;
    QTestState *qts;

    tmpdir = g_dir_make_tmp("ia64-vpc-realfw-XXXXXX", &error);
    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "flash.bin", NULL);
    quoted_path = g_shell_quote(path);
    image = g_malloc0(image_size);
    memset(image, 0xff, image_size);
    memcpy(image + (fit_addr - base), "_FIT_   ", 8);
    stq_le_p(image + (fit_addr - base) + 8, 0x0100000000000010ULL);
    stq_le_p(image + image_size - 32, (1ULL << 63) | fit_addr);
    stq_le_p(image + image_size - 24, (1ULL << 63) | sale_addr);
    g_assert_true(g_file_set_contents(path, (char *)image, image_size,
                                      &error));

    qts = qtest_initf("-machine 460gx -bios %s -m 256M -S", quoted_path);

    /* SAC at device 00h and 01h, SDC at 04h, Memory Card A at 05h. */
    g_assert_cmphex(realfw_cfg_readl(qts, 0x00, 0, PCI_VENDOR_ID), ==,
                    0x84e08086);
    g_assert_cmphex(realfw_cfg_readl(qts, 0x01, 0, PCI_VENDOR_ID), ==,
                    0x84e08086);
    g_assert_cmphex(realfw_cfg_readl(qts, 0x04, 0, PCI_VENDOR_ID), ==,
                    0x84e18086);
    g_assert_cmphex(realfw_cfg_readl(qts, 0x05, 0, PCI_VENDOR_ID), ==,
                    0x84e38086);

    /* Expander port 0: downstream SAC at function 0, the PXB at function 1. */
    g_assert_cmphex(realfw_cfg_readl(qts, 0x10, 0, PCI_VENDOR_ID), ==,
                    0x84e08086);
    g_assert_cmphex(realfw_cfg_readl(qts, 0x10, 1, PCI_VENDOR_ID), ==,
                    0x84cb8086);

    /* Class code and revision travel in the same dword. */
    g_assert_cmphex(realfw_cfg_readl(qts, 0x00, 0, PCI_REVISION_ID), ==,
                    0x06000003);
    g_assert_cmphex(realfw_cfg_readl(qts, 0x10, 1, PCI_REVISION_ID), ==,
                    0x06000005);

    /* Multifunction devices say so; single-function ones do not. */
    g_assert_cmphex(realfw_cfg_readl(qts, 0x00, 0, PCI_CACHE_LINE_SIZE) &
                    0x00800000, ==, 0x00800000);
    g_assert_cmphex(realfw_cfg_readl(qts, 0x04, 0, PCI_CACHE_LINE_SIZE) &
                    0x00800000, ==, 0);

    /*
     * A device number the chipset does not claim forwards to the PCI bus:
     * the south bridge the firmware scans bus 0 for answers from the real
     * 82468GX at 00:03.0, not from a shadow in the config store.
     */
    g_assert_cmphex(realfw_cfg_readl_bus(qts, 0, IA64_460GX_IFB_SLOT, 0,
                                         PCI_VENDOR_ID), ==, 0x76008086);

    qtest_quit(qts);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * The vendor firmware puts the south bridge's ACPI block at A00h: its
 * chipset script writes the base and the enable (bios130.BIN 0x2c7a80), and
 * the FADT's PM1a_EVT/PM1a_CNT, the DSDT and SAL_B's PMI handler use it.
 * The FADT's SMI_CMD B2h with ACPI_ENABLE A0h raises an APMC SMI once the
 * firmware has set SMI_EN and APMC_EN, and SMI# stays asserted until
 * software sets EOS; the PMI handler, not the chipset, sets SCI_EN.  The
 * DSDT's _S5 is SLP_TYP 4, and Windows' HAL writes it with SLP_EN to power
 * off: that must end the machine, not fall through to the HAL's 30-second
 * EFI cold reset.
 */
static uint64_t realfw_port(uint16_t port)
{
    return IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port);
}

static void test_realfw_ifb_acpi_block(void)
{
    g_autofree char *tmpdir = NULL;
    g_autofree char *path = NULL;
    g_autofree char *quoted_path = NULL;
    g_autofree uint8_t *image = NULL;
    const uint64_t image_size = 0x20000;
    const uint64_t base = 0x100000000ULL - image_size;
    const uint64_t fit_addr = base + 0x10000;
    const uint64_t sale_addr = base + 0x8000;
    g_autoptr(GError) error = NULL;
    QTestState *qts;

    tmpdir = g_dir_make_tmp("ia64-vpc-realfw-XXXXXX", &error);
    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "flash.bin", NULL);
    quoted_path = g_shell_quote(path);
    image = g_malloc0(image_size);
    memset(image, 0xff, image_size);
    memcpy(image + (fit_addr - base), "_FIT_   ", 8);
    stq_le_p(image + (fit_addr - base) + 8, 0x0100000000000010ULL);
    stq_le_p(image + image_size - 32, (1ULL << 63) | fit_addr);
    stq_le_p(image + image_size - 24, (1ULL << 63) | sale_addr);
    g_assert_true(g_file_set_contents(path, (char *)image, image_size,
                                      &error));

    qts = qtest_initf("-machine 460gx -bios %s -m 256M -S", quoted_path);

    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1a)), ==, 0xffff);
    ia64_460gx_acpi_init(qts);
    g_assert_cmphex(realfw_cfg_readl_bus(qts, 0, IA64_460GX_IFB_SLOT, 0,
                                         0x40), ==, 0x00000a01);
    g_assert_cmphex(realfw_cfg_readl_bus(qts, 0, IA64_460GX_IFB_SLOT, 0,
                                         0x44) & 1, ==, 1);
    /* PM1a_CNT decodes (not open bus), SCI_EN clear out of reset. */
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a04)), ==, 0);
    /* Global Control at 1Ah: EOS only; the SMI enables are firmware's. */
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1a)), ==, 0x0008);

    /* Without APMC_EN a write to APMC is only stored. */
    qtest_writeb(qts, realfw_port(0x00b2), 0xa0);
    g_assert_cmphex(qtest_readb(qts, realfw_port(0x00b2)), ==, 0xa0);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1c)), ==, 0);

    /*
     * With SMI_EN and APMC_EN it sets APM_STS and asserts SMI#, which clears
     * EOS; SCI_EN is left to the PMI handler.
     */
    qtest_writew(qts, realfw_port(0x0a1a), 0x0409);
    qtest_writeb(qts, realfw_port(0x00b2), 0xa0);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1c)), ==, 0x0008);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1a)), ==, 0x0401);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a04)) & 1, ==, 0);
    /* EOS with APM_STS still set asserts SMI# again. */
    qtest_writew(qts, realfw_port(0x0a1a), 0x0409);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1a)), ==, 0x0401);
    /* APM_STS is write-1-to-clear; EOS after it leaves SMI# deasserted. */
    qtest_writew(qts, realfw_port(0x0a1c), 0x0008);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1c)), ==, 0);
    qtest_writew(qts, realfw_port(0x0a1a), 0x0409);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a1a)), ==, 0x0409);
    /* APMS is plain storage. */
    qtest_writeb(qts, realfw_port(0x00b3), 0x5a);
    g_assert_cmphex(qtest_readb(qts, realfw_port(0x00b3)), ==, 0x5a);

    /*
     * SLP_TYP 0 is the ON state; a reserved type stays ON too and reads
     * back as written (SSDM 11.2.7.3).
     */
    qtest_writew(qts, realfw_port(0x0a04), (1 << 13) | 1);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a04)), ==, 0x0001);
    qtest_writew(qts, realfw_port(0x0a04), (7 << 10) | (1 << 13) | 1);
    g_assert_cmphex(qtest_readw(qts, realfw_port(0x0a04)), ==, 0x1c01);
    /* The vendor _S5 (SLP_TYP 4) with SLP_EN powers the machine off. */
    qtest_writew(qts, realfw_port(0x0a04), (4 << 10) | (1 << 13) | 1);
    qtest_qmp_eventwait(qts, "SHUTDOWN");
    qtest_quit(qts);

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * Power Management 1 and the global lock bits of the bridge (460GX SSDM
 * 11.2.7.1-11.2.7.3, 11.2.8.1-11.2.8.2).
 */
#define IA64_IFB_PM1_STS        0x0a00
#define IA64_IFB_PM1_EN         0x0a02
#define IA64_IFB_PM1_CNT        0x0a04
#define IA64_IFB_GPE0_STS       0x0a0c
#define IA64_IFB_GLBCTL         0x0a1a
#define IA64_IFB_GLBSTS         0x0a1c
#define IA64_PM1_STS_GBL        0x0020
#define IA64_PM1_STS_PWRBTN     0x0100
#define IA64_PM1_STS_RTC        0x0400
#define IA64_PM1_STS_WAK        0x8000
#define IA64_GPE0_STS_PWR_FAIL  0x0800

static void test_460gx_south_bridge_pm(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M "
                                 "-rtc clock=vm");

    ia64_460gx_acpi_init(qts);
    /* PWRBTN_EN gates the SCI, not the status bit. */
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_EN)), ==, 0);
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_powerdown' }");
    qtest_qmp_eventwait(qts, "POWERDOWN");
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_PWRBTN, ==, IA64_PM1_STS_PWRBTN);

    /* The registers take byte accesses too (ACPI 2.0 4.7.3.1). */
    g_assert_cmphex(qtest_readb(qts, realfw_port(IA64_IFB_PM1_STS + 1)) &
                    (IA64_PM1_STS_PWRBTN >> 8), ==, IA64_PM1_STS_PWRBTN >> 8);
    qtest_writeb(qts, realfw_port(IA64_IFB_PM1_STS), 0xff);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_PWRBTN, ==, IA64_PM1_STS_PWRBTN);
    qtest_writeb(qts, realfw_port(IA64_IFB_PM1_STS + 1),
                 IA64_PM1_STS_PWRBTN >> 8);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_PWRBTN, ==, 0);
    qtest_writeb(qts, realfw_port(IA64_IFB_PM1_EN + 1), 0x05);
    qtest_writeb(qts, realfw_port(IA64_IFB_PM1_EN), 0x20);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_EN)), ==,
                    0x0520);
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_EN), 0);
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_powerdown' }");
    qtest_qmp_eventwait(qts, "POWERDOWN");
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_STS), IA64_PM1_STS_PWRBTN);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_PWRBTN, ==, 0);

    /* RTC_STS follows IRQ 8: a periodic interrupt at 1024 Hz. */
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_RTC, ==, 0);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0b, 0x42);
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_RTC, ==, IA64_PM1_STS_RTC);
    rtc_bank_write(qts, IA64_RTC_INDEX, 0x0b, 0x02);

    /* The enable and control registers keep no reserved bit. */
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_EN), 0xffff);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_EN)), ==,
                    0x0521);
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_EN), 0);
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_CNT), 0xdfff);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_CNT)), ==,
                    0x1c01);
    qtest_writeb(qts, realfw_port(IA64_IFB_PM1_CNT + 1), 0x04);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_CNT)), ==,
                    0x0401);

    /* GBL_RLS sets BIOS_STS with BIOS_EN, and BIOS_RLS sets GBL_STS. */
    qtest_writew(qts, realfw_port(IA64_IFB_GLBCTL), 0x0008);
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_CNT), 0x0005);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBSTS)), ==, 0);
    qtest_writew(qts, realfw_port(IA64_IFB_GLBCTL), 0x0019);
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_CNT), 0x0005);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_CNT)), ==, 1);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBSTS)), ==, 1);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBCTL)), ==,
                    0x0011);
    qtest_writew(qts, realfw_port(IA64_IFB_GLBSTS), 1);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBSTS)), ==, 0);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_GBL, ==, 0);
    qtest_writew(qts, realfw_port(IA64_IFB_GLBCTL), 0xffff);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBCTL)), ==,
                    0x17dd);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_GBL, ==, IA64_PM1_STS_GBL);

    qtest_quit(qts);

    /* SLP_TYP 1 is S1; a wake event sets WAK_STS. */
    qts = qtest_init("-machine 460gx -cpu merced -m 256M");
    ia64_460gx_acpi_init(qts);
    qtest_writew(qts, realfw_port(IA64_IFB_PM1_CNT), 0x2401);
    qtest_qmp_eventwait(qts, "SUSPEND");
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_wakeup' }");
    qtest_qmp_eventwait(qts, "WAKEUP");
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_WAK, ==, IA64_PM1_STS_WAK);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_CNT)), ==,
                    0x0401);
    qtest_quit(qts);
}

/*
 * A reset through port CF9h keeps the wake causes and PWR_FAIL, another
 * reset does not (SSDM 11.2.7.1, 11.2.7.5).  A byte or a word at CF8h is
 * not for CONFIG_ADDRESS (2.3.1).
 */
static void test_460gx_cf9_reset(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M");

    ia64_460gx_acpi_init(qts);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GPE0_STS)), ==,
                    IA64_GPE0_STS_PWR_FAIL);
    qtest_writew(qts, realfw_port(IA64_IFB_GPE0_STS), IA64_GPE0_STS_PWR_FAIL);
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_powerdown' }");
    qtest_qmp_eventwait(qts, "POWERDOWN");
    qtest_writew(qts, realfw_port(IA64_IFB_GLBCTL), 0x000a);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    (IA64_PM1_STS_GBL | IA64_PM1_STS_PWRBTN), ==,
                    IA64_PM1_STS_GBL | IA64_PM1_STS_PWRBTN);

    qtest_writel(qts, realfw_port(0xcf8), 0x80001840);
    g_assert_cmphex(qtest_readl(qts, realfw_port(0xcf8)), ==, 0x80001840);
    g_assert_cmphex(qtest_readb(qts, realfw_port(0xcf8)), ==, 0xff);
    qtest_writew(qts, realfw_port(0xcf8), 0);
    qtest_writeb(qts, realfw_port(0xcf9), 0x02);
    g_assert_cmphex(qtest_readl(qts, realfw_port(0xcf8)), ==, 0x80001840);

    qtest_writeb(qts, realfw_port(0xcf9), 0x06);
    qtest_qmp_eventwait(qts, "RESET");
    ia64_460gx_acpi_init(qts);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    (IA64_PM1_STS_GBL | IA64_PM1_STS_PWRBTN), ==,
                    IA64_PM1_STS_PWRBTN);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GPE0_STS)), ==, 0);

    qtest_qmp_assert_success(qts, "{ 'execute': 'system_reset' }");
    qtest_qmp_eventwait(qts, "RESET");
    ia64_460gx_acpi_init(qts);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_PM1_STS)) &
                    IA64_PM1_STS_PWRBTN, ==, 0);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GPE0_STS)), ==,
                    IA64_GPE0_STS_PWR_FAIL);
    qtest_quit(qts);
}

/*
 * A read below 4 GiB that no memory and no device claims returns all ones
 * (SSDM Table 4-1, ioa ERS 6.4), the Processor Interrupt Block included.
 */
static void test_unclaimed_memory(void)
{
    static const char *const machines[] = {
        "-machine 460gx -cpu merced -m 256M -S",
        "-machine zx1 -m 256M -S",
    };
    static const uint32_t addresses[] = {
        0xb0000000, 0xfee00000, 0xfef00000, 0xfe000000,
    };
    size_t i, j;

    for (i = 0; i < G_N_ELEMENTS(machines); i++) {
        QTestState *qts = qtest_init(machines[i]);

        for (j = 0; j < G_N_ELEMENTS(addresses); j++) {
            qtest_writel(qts, addresses[j], 0);
            g_assert_cmphex(qtest_readl(qts, addresses[j]), ==, 0xffffffff);
            g_assert_cmphex(qtest_readb(qts, addresses[j] + 1), ==, 0xff);
        }
        if (i == 0) {
            g_assert_cmphex(qtest_readq(qts, 0xfed00000), ==, UINT64_MAX);
            g_assert_cmphex(qtest_readq(qts, 0xfeb20000), ==, UINT64_MAX);
        }
        qtest_quit(qts);
    }
}

/*
 * Defaults and read/write bits of the bridge's configuration registers: E3h
 * comes out of reset with every firmware range enabled (SSDM 11.1.27.1), and
 * each function's I/O base has 16 bits.
 */
static void test_460gx_south_bridge_config(void)
{
    static const struct {
        uint8_t fn;
        uint32_t mask;
    } bars[] = {
        { IA64_460GX_IFB_IDE_FUNCTION, 0x0000fff1 },
        { IA64_460GX_IFB_USB_FUNCTION, 0x0000ffe1 },
        { IA64_460GX_IFB_SMBUS_FUNCTION, 0x0000fff1 },
    };
    const uint8_t slot = IA64_460GX_IFB_SLOT;
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    unsigned int i;

    g_assert_cmphex(ia64_cfg_readb(qts, 0, slot, 0, 0xe3), ==, 0xff);
    ia64_cfg_writew(qts, 0, slot, 0, 0x84, 0xffff);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, 0, 0x84), ==, 0x15f0);
    ia64_cfg_writew(qts, 0, slot, 0, 0x90, 0xffff);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, 0, 0x90), ==, 0xfcff);
    for (i = 0; i < ARRAY_SIZE(bars); i++) {
        ia64_cfg_writew(qts, 0, slot, bars[i].fn, PCI_COMMAND, 0);
        ia64_cfg_writel(qts, 0, slot, bars[i].fn, PCI_BASE_ADDRESS_4,
                        UINT32_MAX);
        g_assert_cmphex(ia64_cfg_readl(qts, 0, slot, bars[i].fn,
                                       PCI_BASE_ADDRESS_4), ==, bars[i].mask);
    }
    qtest_quit(qts);
}

/*
 * The chipset's error registers read 0 and are write-1-to-clear (SSDM
 * 2.4.1.1-2.4.1.5, 2.4.2.13-14, 2.4.4.1, 2.4.5, 2.4.6.1): a write sets no
 * bit in them.  The Disable bit of the three ITID registers and the WXB's
 * ERRCMD are read/write.
 */
static void test_460gx_error_registers(void)
{
    static const struct {
        uint8_t dev, fn, reg;
        uint32_t reset, written;
    } regs[] = {
        { 0x00, 0, 0x80, 0xff000000, 0xff808080 },
        { 0x00, 1, 0x40, 0, 0 },
        { 0x00, 1, 0x44, 0, 0 },
        { 0x04, 0, 0x80, 0, 0 },
        { 0x04, 0, 0x84, 0, 0 },
        { 0x10, 1, 0x44, 0, 0xffffff00 },
        { 0x12, 1, 0x44, 0x00804000, 0xffffff00 },
        { 0x13, 1, 0x44, 0x00804000, 0xffffff00 },
        { 0x14, 1, 0x80, 0, 0xffffff00 },
    };
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(regs); i++) {
        g_assert_cmphex(cf8_readl(qts, 0xff, regs[i].dev, regs[i].fn,
                                  regs[i].reg), ==, regs[i].reset);
        cf8_writel(qts, 0xff, regs[i].dev, regs[i].fn, regs[i].reg,
                   UINT32_MAX);
        g_assert_cmphex(cf8_readl(qts, 0xff, regs[i].dev, regs[i].fn,
                                  regs[i].reg), ==, regs[i].written);
    }
    qtest_quit(qts);
}

static void test_realfw_flash_window(void)
{
    g_autofree char *tmpdir = NULL;
    g_autofree char *path = NULL;
    g_autofree char *quoted_path = NULL;
    g_autofree uint8_t *image = NULL;
    const uint64_t image_size = 0x20000;
    const uint64_t base = 0x100000000ULL - image_size;
    const uint64_t fit_addr = base + 0x10000;
    const uint64_t sale_addr = base + 0x8000;
    g_autoptr(GError) error = NULL;
    QTestState *qts;

    tmpdir = g_dir_make_tmp("ia64-vpc-realfw-XXXXXX", &error);
    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "flash.bin", NULL);
    quoted_path = g_shell_quote(path);

    image = g_malloc0(image_size);
    memset(image, 0xff, image_size);
    memcpy(image + (fit_addr - base), "_FIT_   ", 8);
    stq_le_p(image + (fit_addr - base) + 8, 0x0100000000000010ULL);
    stq_le_p(image + image_size - 32, (1ULL << 63) | fit_addr);
    stq_le_p(image + image_size - 24, (1ULL << 63) | sale_addr);
    stq_le_p(image + (sale_addr - base), 0x0123456789abcdefULL);
    g_assert_true(g_file_set_contents(path, (char *)image, image_size,
                                      &error));

    qts = ia64_sdv_start("-machine 460gx -bios %s -m 256M -S", quoted_path);
    /* Flash content is visible at its physical home. */
    g_assert_cmphex(qtest_readq(qts, sale_addr), ==, 0x0123456789abcdefULL);
    g_assert_cmphex(qtest_readq(qts, fit_addr) & 0xffffffffffffULL, ==,
                    0x5f5449465fULL | ((uint64_t)' ' << 40));
    /* Reset pointer block at 4 GiB-32/-24. */
    g_assert_cmphex(qtest_readq(qts, 0x100000000ULL - 24), ==,
                    (1ULL << 63) | sale_addr);
    /* The PAL stub's break bundle sits at its fixed home. */
    g_assert_cmphex(qtest_readq(qts, 0xff100000ULL), !=, 0);

    /*
     * The flash is a writable Intel-CFI part.  Read Device ID (0x90) exposes
     * the JEDEC identity the SDV firmware checks: manufacturer 0x89 at byte
     * offset 0, device 0xac (82802AC Firmware Hub) at byte offset 1.
     */
    ia64_460gx_bios_wen(qts, 0x0004);
    qtest_writeb(qts, base, 0x90);
    g_assert_cmphex(qtest_readb(qts, base + 0), ==, 0x89);
    g_assert_cmphex(qtest_readb(qts, base + 1), ==, 0xac);

    /*
     * Clear Status (0x50) followed by Read Status (0x70) must leave the
     * WSM-ready bit (0x80) set on an idle part; the firmware treats a part
     * that reads back "not ready" here as dead.
     */
    qtest_writeb(qts, base, 0x50);
    qtest_writeb(qts, base, 0x70);
    g_assert_cmphex(qtest_readb(qts, base) & 0x80, ==, 0x80);

    /* Back to Read Array (0xff): the stored content is intact. */
    qtest_writeb(qts, base, 0xff);
    g_assert_cmphex(qtest_readq(qts, sale_addr), ==, 0x0123456789abcdefULL);

    /*
     * Register-based block locking.  Every block comes out of reset
     * write-locked, and 0x91 directs the access that follows to the
     * addressed block's lock register at offset 2 -- the sequence the SDV
     * firmware runs before each erase, with 0x00 ("full access") as the
     * value.  A program aimed at a locked block must abort with SR.1 Device
     * Protect set and leave the array alone.
     */
    {
        const uint64_t blk = base + 0x10000;    /* the image's second block */
        const uint64_t cell = blk + 0x1000;     /* erased space inside it */

        /* Out of reset the block is write-locked. */
        qtest_writeb(qts, blk, 0x91);
        g_assert_cmphex(qtest_readb(qts, blk + 2), ==, 0x01);
        qtest_writeb(qts, blk, 0xff);           /* end the register access */

        /* A program aborts with SR.1 and leaves the array alone. */
        qtest_writeb(qts, blk, 0x50);
        qtest_writeb(qts, cell, 0x40);
        qtest_writeb(qts, cell, 0x5a);
        qtest_writeb(qts, blk, 0x70);
        g_assert_cmphex(qtest_readb(qts, blk) & 0x02, ==, 0x02);
        qtest_writeb(qts, blk, 0xff);
        g_assert_cmphex(qtest_readb(qts, cell), ==, 0xff);

        /* Unlock it the way the firmware does, and the program takes. */
        qtest_writeb(qts, blk, 0x91);
        qtest_writeb(qts, blk + 2, 0x00);
        qtest_writeb(qts, blk, 0x50);
        qtest_writeb(qts, cell, 0x40);
        qtest_writeb(qts, cell, 0x5a);
        qtest_writeb(qts, blk, 0x70);
        g_assert_cmphex(qtest_readb(qts, blk) & 0x02, ==, 0x00);
        qtest_writeb(qts, blk, 0xff);
        g_assert_cmphex(qtest_readb(qts, cell), ==, 0x5a);

        /* The register reads back what was written. */
        qtest_writeb(qts, blk, 0x91);
        g_assert_cmphex(qtest_readb(qts, blk + 2), ==, 0x00);
        qtest_writeb(qts, blk, 0xff);

        /*
         * Programming only clears bits.  The firmware walks a marker byte
         * through 3F, 2F, 23, F5, F1 and reads back 21; an overwriting
         * model leaves F1, which its QuickBoot rejects on the next boot.
         */
        {
            static const uint8_t steps[] = { 0x3f, 0x2f, 0x23, 0xf5, 0xf1 };
            const uint64_t mark = blk + 0x200;
            unsigned k;

            for (k = 0; k < ARRAY_SIZE(steps); k++) {
                qtest_writeb(qts, blk, 0x50);
                qtest_writeb(qts, mark, 0x40);
                qtest_writeb(qts, mark, steps[k]);
                qtest_writeb(qts, blk, 0xff);
            }
            g_assert_cmphex(qtest_readb(qts, mark), ==, 0x21);
        }

        /*
         * The CdbDatabase directory-entry state byte, exactly as the vendor
         * setup menu drives it when it saves settings (traced from a "Save
         * New Settings" / "Load Factory Settings" write on bios130.BIN).  A
         * fresh record's state advances 3F -> 2F -> 27 -> 23 as the copy is
         * written and verified, and 23 is the "valid" state QuickBoot loads
         * at POST 0x92.  To retire an old copy the firmware programs 25 over
         * the 23 and then 21: on any bit-clearing part the 25 (which would
         * set bit 2) collapses straight to 21, so the record ends "invalid".
         * A model that overwrote would leave 25, an extra live record the
         * loader would trip over.  This is the state machine the whole
         * database-update sequence rests on.
         */
        {
            const uint64_t st = blk + 0x300;
            const uint8_t write_path[] = { 0x3f, 0x2f, 0x27, 0x23 };
            unsigned k;

            for (k = 0; k < ARRAY_SIZE(write_path); k++) {
                qtest_writeb(qts, blk, 0x50);
                qtest_writeb(qts, st, 0x40);
                qtest_writeb(qts, st, write_path[k]);
                qtest_writeb(qts, blk, 0xff);
            }
            /* Record is committed: the loadable "valid" state. */
            g_assert_cmphex(qtest_readb(qts, st), ==, 0x23);

            /* Invalidate: 25 over 23 collapses to 21 (bit 2 cannot be set). */
            qtest_writeb(qts, blk, 0x50);
            qtest_writeb(qts, st, 0x40);
            qtest_writeb(qts, st, 0x25);
            qtest_writeb(qts, blk, 0xff);
            g_assert_cmphex(qtest_readb(qts, st), ==, 0x21);

            /* Programming the final 21 leaves it 21, not below. */
            qtest_writeb(qts, blk, 0x50);
            qtest_writeb(qts, st, 0x40);
            qtest_writeb(qts, st, 0x21);
            qtest_writeb(qts, blk, 0xff);
            g_assert_cmphex(qtest_readb(qts, st), ==, 0x21);
        }
    }

    /*
     * The south bridge's IDE function is in compatibility mode and decodes
     * the fixed legacy ports the SDV firmware polls -- but only once that
     * firmware has set IDETIM's decode enable, which is what it does before
     * it looks at a port (SSDM 12.2.10, and see the ide-decode-enable test).
     * The machine is stopped here, so the register is still at its reset
     * value and port 0x1f7 is open bus; with the bit set, the empty primary
     * channel reports status 0x00 -- BSY clear, no drive.
     */
    {
        const uint64_t status = IA64_LEGACY_IO_BASE +
            ia64_sparse_io_offset(0x1f7);
        QGenericPCIBus idebus;
        QPCIDevice *ide;

        g_assert_cmphex(qtest_readb(qts, status), ==, 0xff);
        ia64_qpci_init(&idebus, qts);
        ide = qpci_device_find(&idebus.bus,
                               QPCI_DEVFN(IA64_460GX_IFB_SLOT,
                                          IA64_460GX_IFB_IDE_FUNCTION));
        g_assert_nonnull(ide);
        qpci_config_writew(ide, INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
        g_assert_cmphex(qtest_readb(qts, status), ==, 0x00);
        g_free(ide);
    }

    /*
     * realfw mode wires an 8259 PIC for the legacy timer tick, reachable
     * through the ExtINT interrupt-acknowledge byte in the Processor
     * Interrupt Block (lsapic base + 0x1e0000).  Initialize the PIC with
     * vector base 8, as the firmware does; with no IRQ pending the INTA cycle
     * returns the master's spurious vector (base | 7 = 0x0f), confirming the
     * ack byte drives the 8259.  The live IRQ-0 -> vector-8 -> ExtINT path is
     * exercised by booting the real firmware.
     */
    {
        const uint64_t pic_cmd =
            IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x20);
        const uint64_t pic_data =
            IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x21);
        const uint64_t inta = 0xfefe0000ULL;

        qtest_writeb(qts, pic_cmd, 0x11);   /* ICW1: cascade, ICW4 to follow */
        qtest_writeb(qts, pic_data, 0x08);  /* ICW2: interrupt vector base 8 */
        qtest_writeb(qts, pic_data, 0x04);  /* ICW3: slave cascaded on IR2 */
        qtest_writeb(qts, pic_data, 0x01);  /* ICW4: 8086 mode */

        g_assert_cmphex(qtest_readb(qts, inta), ==, 0x0f);
    }

    qtest_quit(qts);

    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

static void assert_pci_device(QPCIBus *bus, const ExpectedPCIDevice *expected)
{
    QPCIDevice *dev = qpci_device_find(bus,
                                       QPCI_DEVFN(expected->slot, 0));
    unsigned bar;

    g_assert_nonnull(dev);
    g_assert_cmphex(qpci_config_readw(dev, PCI_VENDOR_ID), ==,
                    expected->vendor);
    g_assert_cmphex(qpci_config_readw(dev, PCI_DEVICE_ID), ==,
                    expected->device);
    g_assert_cmphex(qpci_config_readw(dev, PCI_COMMAND), ==,
                    expected->command);
    /* The POST writes it, and no firmware runs here. */
    g_assert_cmphex(qpci_config_readb(dev, PCI_INTERRUPT_LINE), ==, 0);
    g_assert_cmphex(qpci_config_readb(dev, PCI_INTERRUPT_PIN), ==,
                    expected->irq_pin);
    for (bar = 0; bar < ARRAY_SIZE(expected->bars); bar++) {
        g_assert_cmphex(qpci_config_readl(dev,
                                         PCI_BASE_ADDRESS_0 + bar * 4),
                        ==, expected->bars[bar]);
    }
    g_free(dev);
}

/*
 * ahci=off removes the AHCI controller at 0:1.0 without renumbering anything
 * else: an installed guest must not see the remaining devices move BDF.
 */
static void test_ahci_off(void)
{
    QTestState *qts = ia64_vpc_start("-machine ahci=off");
    QGenericPCIBus gbus;
    /*
     * Bus 0 after the i2000 relocation: the OHCI at 2, the south bridge at 3
     * and the 82559 at 5.  Graphics went to the GXB root and the SCSI HBA to
     * WXB0; device 4 is the audio slot, filled only with audio=on.
     */
    static const unsigned int kept_slots[] = { 2, 3, 5 };
    unsigned i;

    ia64_qpci_init(&gbus, qts);
    g_assert_null(qpci_device_find(&gbus.bus, QPCI_DEVFN(1, 0)));
    for (i = 0; i < ARRAY_SIZE(kept_slots); i++) {
        QPCIDevice *dev =
            qpci_device_find(&gbus.bus, QPCI_DEVFN(kept_slots[i], 0));

        g_assert_nonnull(dev);
        g_free(dev);
    }
    qtest_quit(qts);
}

/*
 * AHCI is opt-in (ahci=on): the controller then appears at 0:1.0.  It is
 * absent from the default machine (see
 * test_ahci_off_default) because Windows IA-64 ships no SATA driver.
 */
static void test_ahci_on(void)
{
    static const ExpectedPCIDevice ahci_dev = {
        .slot = 1, .vendor = 0x8086, .device = 0x2922,
        .command = PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER,
        .irq_pin = 1,
        .bars = { [4] = 0x0000c101, [5] = 0xee020000 },
    };
    QTestState *qts = ia64_vpc_start("-machine ahci=on");
    QGenericPCIBus gbus;

    ia64_qpci_init(&gbus, qts);
    assert_pci_device(&gbus.bus, &ahci_dev);
    qtest_quit(qts);
}

/* The default machine has no AHCI controller: slot 1 is empty. */
static void test_ahci_off_default(void)
{
    QTestState *qts = ia64_vpc_start(NULL);
    QGenericPCIBus gbus;

    ia64_qpci_init(&gbus, qts);
    g_assert_null(qpci_device_find(&gbus.bus, QPCI_DEVFN(1, 0)));
    qtest_quit(qts);
}

static void test_pci_default_layout(void)
{
    static const ExpectedPCIDevice devices[] = {
        {
            .slot = 2, .vendor = 0x106b, .device = 0x003f,
            .command = PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER,
            .irq_pin = 1,
            .bars = { [0] = 0xee010000 },
        },
        expected_i82559,
    };
    /*
     * The south bridge is the 82468GX I/O and Firmware Bridge at 00:03: a
     * four-function device carrying the LPC/ISA bridge, the IDE controller,
     * the UHCI host controller and the SMBus controller.  Chipset parts have
     * no subsystem identity.  Both IDE channels are in compatibility mode and
     * decode the fixed legacy ports, so that function places only its
     * bus-master BAR and takes no PCI interrupt: it uses ISA IRQs 14 and 15
     * through the bridge.
     */
    static const struct {
        unsigned int function;
        uint16_t device;
        uint16_t class_id;
        uint32_t bar4;
        uint8_t irq_pin;
    } ifb_functions[] = {
        { 0, 0x7600, PCI_CLASS_BRIDGE_ISA, 0, 0 },
        { 1, 0x7601, PCI_CLASS_STORAGE_IDE, 0x0000c001, 0 },
        { 2, 0x7602, PCI_CLASS_SERIAL_USB, 0x0000c121, 4 },
        { 3, 0x7603, PCI_CLASS_SERIAL_SMBUS, 0x0000fff1, 2 },
    };
    /*
     * The SCSI HBA is at 01:00.0 on the first WXB root -- the seat the board
     * gives its QLogic adapter, which is the machine's default.  Its
     * subsystem identity is part of the match ql12160.sys makes, so pin that
     * too, and it has no third BAR where the LSI kept its script RAM.
     */
    static const struct {
        uint32_t reg;
        uint32_t value;
    } wxb0_scsi[] = {
        { PCI_VENDOR_ID, 0x12161077 },
        { PCI_SUBSYSTEM_VENDOR_ID, 0x00071077 },
        { PCI_BASE_ADDRESS_0, 0x0000b001 },
        { PCI_BASE_ADDRESS_1, 0xfa000000 },
        { PCI_BASE_ADDRESS_2, 0x00000000 },
        { PCI_INTERRUPT_LINE, 0x00000100 },
    };
    /*
     * The graphics adapter is no longer on bus 0: it sits at 03:00.0 behind
     * the GXB expander.
     */
    static const struct {
        uint32_t reg;
        uint32_t value;
    } gxb_vga[] = {
        { PCI_VENDOR_ID, 0x52461002 },
        { PCI_BASE_ADDRESS_0, 0xf0000008 },
        { PCI_BASE_ADDRESS_1, 0x0000d801 },
        { PCI_BASE_ADDRESS_2, 0xf5000000 },
        { PCI_INTERRUPT_LINE, 0x000801ff },
    };
    QTestState *qts = ia64_vpc_start(NULL);
    QGenericPCIBus gbus;
    unsigned i;

    ia64_qpci_init(&gbus, qts);
    /*
     * Slot 0 holds the Programmable Interrupt Device's single function, and
     * slot 1 (AHCI, ahci=on) is empty by default.
     */
    for (i = 1; i < 8; i++) {
        QPCIDevice *empty = qpci_device_find(&gbus.bus, QPCI_DEVFN(0, i));

        g_assert_null(empty);
    }
    g_assert_null(qpci_device_find(&gbus.bus, QPCI_DEVFN(1, 0)));
    g_assert_null(qpci_device_find(&gbus.bus, QPCI_DEVFN(6, 0)));
    for (i = 0; i < ARRAY_SIZE(devices); i++) {
        assert_pci_device(&gbus.bus, &devices[i]);
    }
    for (i = 0; i < ARRAY_SIZE(gxb_vga); i++) {
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_460GX_GXB_BUS, 0, 0,
                                       gxb_vga[i].reg), ==,
                        gxb_vga[i].value);
    }
    for (i = 0; i < ARRAY_SIZE(wxb0_scsi); i++) {
        g_assert_cmphex(ia64_cfg_readl(qts, IA64_460GX_WXB0_BUS, 0, 0,
                                       wxb0_scsi[i].reg), ==,
                        wxb0_scsi[i].value);
    }
    for (i = 0; i < G_N_ELEMENTS(ifb_functions); i++) {
        QPCIDevice *fn = qpci_device_find(
            &gbus.bus, QPCI_DEVFN(IA64_460GX_IFB_SLOT,
                                  ifb_functions[i].function));

        g_assert_nonnull(fn);
        g_assert_cmphex(qpci_config_readw(fn, PCI_VENDOR_ID), ==,
                        PCI_VENDOR_ID_INTEL);
        g_assert_cmphex(qpci_config_readw(fn, PCI_DEVICE_ID), ==,
                        ifb_functions[i].device);
        /* A-0 stepping, revision 01h (Specification Update p.55). */
        g_assert_cmphex(qpci_config_readb(fn, PCI_REVISION_ID), ==, 0x01);
        g_assert_cmphex(qpci_config_readw(fn, PCI_CLASS_DEVICE), ==,
                        ifb_functions[i].class_id);
        g_assert_cmphex(qpci_config_readw(fn, PCI_SUBSYSTEM_VENDOR_ID),
                        ==, 0);
        g_assert_cmphex(qpci_config_readw(fn, PCI_SUBSYSTEM_ID), ==, 0);
        g_assert_cmphex(qpci_config_readl(fn, PCI_BASE_ADDRESS_4), ==,
                        ifb_functions[i].bar4);
        g_assert_cmpuint(qpci_config_readb(fn, PCI_INTERRUPT_PIN), ==,
                         ifb_functions[i].irq_pin);
        g_assert_cmphex(qpci_config_readb(fn, PCI_INTERRUPT_LINE), ==, 0);
        g_free(fn);
    }

    {
        QGenericPCIBus wxb0;
        QGenericPCIBus wxb1;
        QPCIDevice *scsi;

        ia64_qpci_init_on_bus(&wxb0, qts, IA64_460GX_WXB0_BUS);
        scsi = qpci_device_find(&wxb0.bus,
                                QPCI_DEVFN(IA64_460GX_WXB0_SCSI_SLOT, 0));
        g_assert_nonnull(scsi);
        g_assert_cmphex(qpci_config_readw(scsi, PCI_VENDOR_ID), ==,
                        0x1077);   /* QLogic */
        g_free(scsi);

        /* Nothing sits on the second WXB root by default. */
        ia64_qpci_init_on_bus(&wxb1, qts, IA64_460GX_WXB1_BUS);
        scsi = qpci_device_find(&wxb1.bus, QPCI_DEVFN(0, 0));
        g_assert_null(scsi);
    }
    assert_pci_device(&gbus.bus, &expected_i82559);
    qtest_quit(qts);
}

static void assert_460gx_pci_unassigned(QTestState *qts)
{
    unsigned functions = 0;
    uint8_t bus, dev, fn, reg;

    for (bus = 0; bus < 4; bus++) {
        for (dev = 0; dev < 32; dev++) {
            for (fn = 0; fn < 8; fn++) {
                uint8_t line;

                if (ia64_cfg_readl(qts, bus, dev, fn, 0) == 0xffffffff) {
                    continue;
                }
                functions++;
                for (reg = PCI_BASE_ADDRESS_0; reg <= PCI_BASE_ADDRESS_5;
                     reg += 4) {
                    g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, fn, reg) &
                                    ~0xfU, ==, 0);
                }
                g_assert_cmphex(ia64_cfg_readl(qts, bus, dev, fn,
                                               PCI_ROM_ADDRESS), ==, 0);
                /* The LPC bridge has them wired to 1 (SSDM 11.1.3). */
                g_assert_cmphex(ia64_cfg_readw(qts, bus, dev, fn,
                                               PCI_COMMAND) & 0x7, ==,
                                bus == 0 && dev == IA64_460GX_IFB_SLOT &&
                                fn == 0 ? 0x7 : 0);
                /* The hot-plug controller resets it to FFh (SSDM 8.3). */
                line = ia64_cfg_readb(qts, bus, dev, fn, PCI_INTERRUPT_LINE);
                g_assert_true(line == 0 || line == 0xff);
            }
        }
    }
    g_assert_cmpuint(functions, >=, 12);
}

/*
 * The BARs, the decode bits and the interrupt lines are the POST's work: the
 * board leaves them clear, at power-on and at a reset.
 */
static void test_460gx_pci_reset_state(void)
{
    QTestState *qts = qtest_init("-machine 460gx,ahci=on,audio=on -m 256M -S "
                                 "-device lsi53c895a,bus=wxb1,addr=0 "
                                 "-nic user,model=e1000");

    ia64_sdv_number_buses(qts);
    assert_460gx_pci_unassigned(qts);
    ia64_sdv_assign_bars(qts);
    ia64_cfg_writeb(qts, 0, IA64_E1000_SLOT, 0, PCI_INTERRUPT_LINE,
                    IA64_E1000_GSI);
    qtest_system_reset(qts);
    ia64_sdv_number_buses(qts);
    assert_460gx_pci_unassigned(qts);
    qtest_quit(qts);
}

/*
 * Neither the board nor the POST writes an interrupt line on zx1, so each
 * function shows its own reset value: 0, 0Eh in the CMD649 (PCI-649 6.1) and
 * FFh in a Rage 128 (RRG-G04100-C 4-7).
 */
static unsigned check_zx1_interrupt_lines(QTestState *qts)
{
    static const uint8_t buses[] = {
        0, IA64_ZX1_ROPE1_BUS, IA64_ZX1_ROPE3_BUS, IA64_MERCURY_BUS,
    };
    unsigned functions = 0;
    unsigned i;
    uint8_t dev, fn;

    for (i = 0; i < ARRAY_SIZE(buses); i++) {
        for (dev = 0; dev < 32; dev++) {
            for (fn = 0; fn < 8; fn++) {
                uint32_t id = ia64_cfg_readl(qts, buses[i], dev, fn, 0);

                if (id == 0xffffffff ||
                    ia64_cfg_readb(qts, buses[i], dev, fn,
                                   PCI_INTERRUPT_PIN) == 0) {
                    continue;
                }
                functions++;
                g_assert_cmphex(ia64_cfg_readb(qts, buses[i], dev, fn,
                                               PCI_INTERRUPT_LINE), ==,
                                id == 0x06491095 ? 0x0e :
                                id == 0x50461002 ? 0xff : 0);
                ia64_cfg_writeb(qts, buses[i], dev, fn, PCI_INTERRUPT_LINE,
                                0x5a);
                g_assert_cmphex(ia64_cfg_readb(qts, buses[i], dev, fn,
                                               PCI_INTERRUPT_LINE), ==, 0x5a);
            }
        }
    }
    return functions;
}

static void test_zx1_interrupt_line_reset(void)
{
    static const struct {
        const char *args;
        unsigned functions;
    } machines[] = {
        /* OHCI, IDE, LAN, AHCI, audio, both SCSI functions, display, card */
        { "-machine zx1,ahci=on,audio=on,scsi=lsi53c1030 "
          "-audio driver=none -device i82550,bus=rope1,addr=2.0", 9 },
        { "-machine zx1,backplane=agp,vga=rage128,scsi=lsi53c895a", 5 },
        { "-machine zx1,backplane=agp,vga=nv15gl,scsi=isp12160", 5 },
    };
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(machines); i++) {
        QTestState *qts = qtest_initf("%s -m 256M -S", machines[i].args);

        g_assert_cmpuint(check_zx1_interrupt_lines(qts), ==,
                         machines[i].functions);
        qtest_system_reset(qts);
        g_assert_cmpuint(check_zx1_interrupt_lines(qts), ==,
                         machines[i].functions);
        qtest_quit(qts);
    }
}

static void test_e1000_resources(void)
{
    QTestState *qts = ia64_vpc_start("-nic user,model=e1000");
    QGenericPCIBus gbus;

    ia64_qpci_init(&gbus, qts);
    assert_pci_device(&gbus.bus, &expected_e1000);
    qtest_quit(qts);
}

static void test_e1000_intx_route(void)
{
    const uint8_t vector = 0x52;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + IA64_E1000_GSI * 2;
    QTestState *qts = ia64_vpc_start("-nic user,model=e1000");

    iosapic_write(qts, rte_low, vector | IA64_IOSAPIC_RTE_LEVEL);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_IMC, UINT32_MAX);
    (void)qtest_readl(qts, IA64_E1000_MMIO_BASE + E1000_ICR);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_IMS,
                 E1000_IMS_TXDW);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_ICS,
                 E1000_ICS_TXDW);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);

    g_assert_cmphex(qtest_readl(qts, IA64_E1000_MMIO_BASE + E1000_ICR) &
                    E1000_ICR_TXDW, !=, 0);
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_EOI, vector);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, ==, 0);
    qtest_quit(qts);
}

static bool e1000_wait_tx_done(QTestState *qts, struct e1000_tx_desc *desc)
{
    int i;

    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS; i++) {
        qtest_memread(qts, IA64_E1000_TX_DESC_ADDR, desc, sizeof(*desc));
        if (le32_to_cpu(desc->upper.data) & E1000_TXD_STAT_DD) {
            return true;
        }
        qtest_clock_step(qts, 1000);
        g_usleep(1000);
    }
    return false;
}

static bool e1000_wait_rx_done(QTestState *qts, struct e1000_rx_desc *desc)
{
    int i;

    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS; i++) {
        qtest_memread(qts, IA64_E1000_RX_DESC_ADDR, desc, sizeof(*desc));
        if (desc->status & E1000_RXD_STAT_DD) {
            return true;
        }
        qtest_clock_step(qts, 1000);
        g_usleep(1000);
    }
    return false;
}

static bool socket_receive_all(int fd, void *buffer, size_t length)
{
    uint8_t *next = buffer;

    while (length != 0) {
        GPollFD poll_fd = {
            .fd = fd,
            .events = G_IO_IN,
        };
        ssize_t received;

        if (g_poll(&poll_fd, 1, IA64_E1000_TEST_TIMEOUT_MS) != 1 ||
            !(poll_fd.revents & G_IO_IN)) {
            return false;
        }
        received = recv(fd, next, length, 0);
        if (received <= 0) {
            return false;
        }
        next += received;
        length -= received;
    }
    return true;
}

static void test_e1000_packet_transfer(void)
{
    static const uint8_t packet[64] = {
        0x52, 0x54, 0x00, 0x12, 0x34, 0x56,
        0x52, 0x54, 0x00, 0x65, 0x43, 0x21,
        0x08, 0x00, 0x45, 0x00, 0x00, 0x32,
        0x12, 0x34, 0x00, 0x00, 0x40, 0x11,
        0x00, 0x00, 0x0a, 0x00, 0x02, 0x0f,
        0x0a, 0x00, 0x02, 0x02,
    };
    struct e1000_tx_desc tx_desc = { 0 };
    struct e1000_rx_desc rx_desc = { 0 };
    uint32_t frame_length;
    uint8_t received[sizeof(packet)];
    uint8_t rx_buffer[sizeof(packet)];
    g_autofree char *args = NULL;
    QTestState *qts;
    int sockets[2];

    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    args = g_strdup_printf("-nic socket,fd=%d,model=e1000,"
                           "mac=52:54:00:12:34:56", sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M %s", args);
    close(sockets[1]);

    qtest_memwrite(qts, IA64_E1000_TX_BUFFER_ADDR, packet, sizeof(packet));
    tx_desc.buffer_addr = cpu_to_le64(IA64_E1000_TX_BUFFER_ADDR);
    tx_desc.lower.data = cpu_to_le32(sizeof(packet) | E1000_TXD_CMD_EOP |
                                    E1000_TXD_CMD_IFCS |
                                    E1000_TXD_CMD_RS);
    qtest_memwrite(qts, IA64_E1000_TX_DESC_ADDR,
                   &tx_desc, sizeof(tx_desc));
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_TDBAL,
                 IA64_E1000_TX_DESC_ADDR);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_TDBAH, 0);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_TDLEN,
                 IA64_E1000_RING_SIZE);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_TDH, 0);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_TCTL,
                 E1000_TCTL_EN | E1000_TCTL_PSP);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_TDT, 1);

    g_assert_true(e1000_wait_tx_done(qts, &tx_desc));
    g_assert_true(socket_receive_all(sockets[0], &frame_length,
                                     sizeof(frame_length)));
    g_assert_cmpuint(ntohl(frame_length), ==, sizeof(packet));
    g_assert_true(socket_receive_all(sockets[0], received, sizeof(received)));
    g_assert_cmpmem(received, sizeof(received), packet, sizeof(packet));

    rx_desc.buffer_addr = cpu_to_le64(IA64_E1000_RX_BUFFER_ADDR);
    qtest_memwrite(qts, IA64_E1000_RX_DESC_ADDR,
                   &rx_desc, sizeof(rx_desc));
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_RDBAL,
                 IA64_E1000_RX_DESC_ADDR);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_RDBAH, 0);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_RDLEN,
                 IA64_E1000_RING_SIZE);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_RDH, 0);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_RCTL,
                 E1000_RCTL_EN | E1000_RCTL_UPE | E1000_RCTL_MPE |
                 E1000_RCTL_BAM | E1000_RCTL_SECRC);
    frame_length = htonl(sizeof(packet));
    g_assert_cmpint(qemu_write_full(sockets[0], &frame_length,
                                    sizeof(frame_length)), ==,
                    sizeof(frame_length));
    g_assert_cmpint(qemu_write_full(sockets[0], packet, sizeof(packet)), ==,
                    sizeof(packet));
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_RDT, 1);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e1000_wait_rx_done(qts, &rx_desc));
    g_assert_cmpuint(le16_to_cpu(rx_desc.length), ==, sizeof(packet));
    qtest_memread(qts, IA64_E1000_RX_BUFFER_ADDR,
                  rx_buffer, sizeof(rx_buffer));
    g_assert_cmpmem(rx_buffer, sizeof(rx_buffer), packet, sizeof(packet));

    qtest_quit(qts);
    close(sockets[0]);
}

/*
 * The PRO/100 on the NIC slot (CSR BAR at IA64_E1000_MMIO_BASE), with the
 * 82559's extended TxCB (configure byte 6 bit 4 clear): the frame is in the
 * two TBDs inside the TCB, and the TBD array address is a null pointer
 * because there is no third one (8255x manual 6.4.2.5).  A received frame's
 * RFD has EOF and F set with the actual count (Figure 25).
 */
#define IA64_E100_SCB_CMD       2U
#define IA64_E100_CU_START      0x10U
#define IA64_E100_CU_BASE       0x60U
#define IA64_E100_RU_START      0x01U
#define IA64_E100_RU_BASE       0x06U
#define IA64_E100_CB_ADDR       0x00120000U
#define IA64_E100_TCB_ADDR      0x00120100U
#define IA64_E100_TX_BUF_ADDR   0x00121000U
#define IA64_E100_RFD_ADDR      0x00122000U
#define IA64_E100_RFD_DATA      16U
#define IA64_E100_CB_C          0x8000U

static void e100_scb_command(QTestState *qts, uint32_t pointer, uint8_t cmd)
{
    qtest_writel(qts, IA64_E1000_MMIO_BASE + IA64_E100_SCB_POINTER, pointer);
    qtest_writeb(qts, IA64_E1000_MMIO_BASE + IA64_E100_SCB_CMD, cmd);
}

static bool e100_wait_complete(QTestState *qts, uint32_t addr)
{
    int i;

    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS; i++) {
        if (qtest_readw(qts, addr) & IA64_E100_CB_C) {
            return true;
        }
        qtest_clock_step(qts, 1000);
        g_usleep(1000);
    }
    return false;
}

/* IA Setup: until then the adapter's own address is broadcast (6.4.2.2). */
static void e100_ia_setup(QTestState *qts, const uint8_t *mac)
{
    qtest_writel(qts, IA64_E100_CB_ADDR, 0x8001U << 16);
    qtest_writel(qts, IA64_E100_CB_ADDR + 4, 0);
    qtest_memwrite(qts, IA64_E100_CB_ADDR + 8, mac, 6);
    e100_scb_command(qts, IA64_E100_CB_ADDR, IA64_E100_CU_START);
    g_assert_true(e100_wait_complete(qts, IA64_E100_CB_ADDR));
}

/*
 * The CSR bytes beyond the SCB (8255x OSDM Table 11): General Control keeps
 * bits 1:0 (Table 34), General Status reports the link (Table 36), the
 * receive byte count reads 0 without early receive, and a word or long access
 * reaches the same byte registers.
 */
static void test_e100_csr_map(void)
{
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    QTestState *qts;
    int sockets[2];

    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M "
                         "-nic socket,fd=%d,model=i82559c", sockets[1]);
    close(sockets[1]);

    qtest_writeb(qts, csr + 0x1c, 0xff);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1c), ==, 0x03);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1d), ==, 0x07);
    g_assert_cmphex(qtest_readw(qts, csr + 0x1c), ==, 0x0703);
    qtest_writew(qts, csr + 0x1c, 0xff00);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1c), ==, 0x00);

    qtest_writel(qts, csr + 0x14, 0x12345678);
    g_assert_cmphex(qtest_readl(qts, csr + 0x14), ==, 0);

    qtest_writeb(qts, csr + 0x18, 0x10);                /* Early Rx Int */
    qtest_writeb(qts, csr + 0x19, 0x02);                /* FC threshold */
    g_assert_cmphex(qtest_readw(qts, csr + 0x18), ==, 0x0210);

    qtest_quit(qts);
    close(sockets[0]);
}

static void test_e100_packet_transfer(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    uint8_t packet[64];
    uint8_t config[22] = { [0] = 22, [8] = 0x01, [10] = 0x2e };
    uint8_t received[sizeof(packet)];
    uint32_t frame_length;
    g_autofree char *args = NULL;
    QTestState *qts;
    int sockets[2];
    unsigned i;

    /* Addressed to the adapter itself, so its receive filter takes it. */
    for (i = 0; i < sizeof(packet); i++) {
        packet[i] = i * 7;
    }
    memcpy(packet, mac, sizeof(mac));
    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    args = g_strdup_printf("-nic socket,fd=%d,model=i82559c,"
                           "mac=52:54:00:12:34:56", sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M %s", args);
    close(sockets[1]);

    e100_scb_command(qts, 0, IA64_E100_CU_BASE);
    e100_scb_command(qts, 0, IA64_E100_RU_BASE);
    e100_ia_setup(qts, mac);

    /* Configure (extended TxCB), then one transmit of two buffers. */
    qtest_writel(qts, IA64_E100_CB_ADDR, 0x0002U << 16);
    qtest_writel(qts, IA64_E100_CB_ADDR + 4, IA64_E100_TCB_ADDR);
    qtest_memwrite(qts, IA64_E100_CB_ADDR + 8, config, sizeof(config));
    qtest_writel(qts, IA64_E100_TCB_ADDR, 0x800cU << 16);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 4, 0);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 8, 0xffffffffU);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 12, (2U << 24) | 0x8000U);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 16, IA64_E100_TX_BUF_ADDR);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 20, 20);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 24, IA64_E100_TX_BUF_ADDR + 0x800);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 28, (1U << 16) | 44);
    qtest_memwrite(qts, IA64_E100_TX_BUF_ADDR, packet, 20);
    qtest_memwrite(qts, IA64_E100_TX_BUF_ADDR + 0x800, packet + 20, 44);
    e100_scb_command(qts, IA64_E100_CB_ADDR, IA64_E100_CU_START);

    g_assert_true(e100_wait_complete(qts, IA64_E100_TCB_ADDR));
    g_assert_true(socket_receive_all(sockets[0], &frame_length,
                                     sizeof(frame_length)));
    g_assert_cmpuint(ntohl(frame_length), ==, sizeof(packet));
    g_assert_true(socket_receive_all(sockets[0], received, sizeof(received)));
    g_assert_cmpmem(received, sizeof(received), packet, sizeof(packet));

    /* One simplified RFD, the last in the RFA. */
    qtest_writel(qts, IA64_E100_RFD_ADDR, 0x8000U << 16);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 4, 0);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 8, 0xffffffffU);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 12, 1536U << 16);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);
    frame_length = htonl(sizeof(packet));
    g_assert_cmpint(qemu_write_full(sockets[0], &frame_length,
                                    sizeof(frame_length)), ==,
                    sizeof(frame_length));
    g_assert_cmpint(qemu_write_full(sockets[0], packet, sizeof(packet)), ==,
                    sizeof(packet));
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==,
                    0xc000U | sizeof(packet));
    qtest_memread(qts, IA64_E100_RFD_ADDR + IA64_E100_RFD_DATA,
                  received, sizeof(received));
    g_assert_cmpmem(received, sizeof(received), packet, sizeof(packet));

    qtest_quit(qts);
    close(sockets[0]);
}

#define IA64_E100_STATS_ADDR    0x00123000U
#define IA64_E100_CU_STATSADDR  0x40U
#define IA64_E100_CU_SHOWSTATS  0x50U

static void e100_configure(QTestState *qts, const uint8_t *config)
{
    qtest_writel(qts, IA64_E100_CB_ADDR, 0x8002U << 16);
    qtest_writel(qts, IA64_E100_CB_ADDR + 4, 0);
    qtest_memwrite(qts, IA64_E100_CB_ADDR + 8, config, 22);
    e100_scb_command(qts, IA64_E100_CB_ADDR, IA64_E100_CU_START);
    g_assert_true(e100_wait_complete(qts, IA64_E100_CB_ADDR));
}

/* One simplified RFD, the last in the RFA, and one frame on the wire. */
static void e100_receive_frame(QTestState *qts, int sock, uint16_t rfd_size,
                               const uint8_t *frame, uint32_t len)
{
    uint32_t length = htonl(len);

    qtest_writel(qts, IA64_E100_RFD_ADDR, 0x8000U << 16);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 4, 0);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 8, 0xffffffffU);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 12, (uint32_t)rfd_size << 16);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);
    g_assert_cmpint(qemu_write_full(sock, &length, sizeof(length)), ==,
                    sizeof(length));
    g_assert_cmpint(qemu_write_full(sock, frame, len), ==, len);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
}

static void e100_send_frame(int sock, const uint8_t *frame, uint32_t len)
{
    uint32_t length = htonl(len);

    g_assert_cmpint(qemu_write_full(sock, &length, sizeof(length)), ==,
                    sizeof(length));
    g_assert_cmpint(qemu_write_full(sock, frame, len), ==, len);
}

static uint32_t e100_rx_resource_errors(QTestState *qts)
{
    e100_scb_command(qts, IA64_E100_STATS_ADDR, IA64_E100_CU_STATSADDR);
    e100_scb_command(qts, 0, IA64_E100_CU_SHOWSTATS);
    return qtest_readl(qts, IA64_E100_STATS_ADDR + 48);
}

static uint32_t e100_rx_good_frames(QTestState *qts)
{
    e100_rx_resource_errors(qts);
    return qtest_readl(qts, IA64_E100_STATS_ADDR + 36);
}

static uint32_t eth_fcs(const uint8_t *p, size_t len)
{
    uint32_t crc = 0xffffffffU;
    size_t i;
    int bit;

    for (i = 0; i < len; i++) {
        crc ^= p[i];
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (crc & 1 ? 0xedb88320U : 0);
        }
    }
    return ~crc;
}

/*
 * 8255x manual Table 52 and configure bytes 6 and 18: a type frame sets
 * status bit 5; with CRC transfer the FCS follows the frame; stripping
 * drops what follows an 802.3 length; a frame that does not fit its RFD
 * sets bit 9 without OK and completes the RFD (6.4.3.3.2 step 4), and counts
 * as a resource error unless bad frames are saved.  With configure byte 9
 * bit 0 the checksum word follows the data (6.4.3.4.1, example 2).
 */
static void test_e100_receive_status(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    static const uint8_t checksum_data[] = {
        0xf1, 0xf5, 0x54, 0x79, 0xe7, 0x9e, 0xf5
    };
    uint8_t config[22] = { [0] = 22, [8] = 0x01, [10] = 0x2e };
    uint8_t frame[64], got[68];
    g_autofree char *args = NULL;
    QTestState *qts;
    int sockets[2];
    unsigned i;

    for (i = 0; i < sizeof(frame); i++) {
        frame[i] = i * 5 + 1;
    }
    memcpy(frame, mac, sizeof(mac));
    frame[12] = 0x08;
    frame[13] = 0x00;
    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    args = g_strdup_printf("-nic socket,fd=%d,model=i82559c,"
                           "mac=52:54:00:12:34:56", sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M %s", args);
    close(sockets[1]);
    e100_scb_command(qts, 0, IA64_E100_CU_BASE);
    e100_scb_command(qts, 0, IA64_E100_RU_BASE);
    e100_ia_setup(qts, mac);
    e100_configure(qts, config);

    e100_receive_frame(qts, sockets[0], 1536, frame, sizeof(frame));
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0xa020);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==,
                    0xc000U | sizeof(frame));

    config[18] = 0x04;
    e100_configure(qts, config);
    e100_receive_frame(qts, sockets[0], 1536, frame, sizeof(frame));
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==,
                    0xc000U | (sizeof(frame) + 4));
    qtest_memread(qts, IA64_E100_RFD_ADDR + IA64_E100_RFD_DATA, got,
                  sizeof(frame) + 4);
    g_assert_cmpmem(got, sizeof(frame), frame, sizeof(frame));
    g_assert_cmphex(ldl_le_p(got + sizeof(frame)), ==,
                    eth_fcs(frame, sizeof(frame)));

    /* An 802.3 frame with 20 bytes of data, padded to 60 by its sender. */
    config[18] = 0x01;
    e100_configure(qts, config);
    frame[12] = 0x00;
    frame[13] = 20;
    e100_receive_frame(qts, sockets[0], 1536, frame, 60);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0xa000);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==,
                    0xc000U | 34);
    frame[12] = 0x08;
    frame[13] = 0x00;

    /* Too large for a 32-byte RFD, then with bad frames saved. */
    config[18] = 0;
    for (i = 0; i < 2; i++) {
        config[6] = i ? 0x80 : 0;
        e100_configure(qts, config);
        e100_receive_frame(qts, sockets[0], 32, frame, sizeof(frame));
        g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
        g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0x8220);
        g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==,
                        0xc000U | 32);
        qtest_memread(qts, IA64_E100_RFD_ADDR + IA64_E100_RFD_DATA, got, 32);
        g_assert_cmpmem(got, 32, frame, 32);
        g_assert_cmpuint(e100_rx_resource_errors(qts), ==, 1);
    }

    config[6] = 0;
    config[9] = 0x01;
    e100_configure(qts, config);
    memset(frame + 14, 0, sizeof(frame) - 14);
    memcpy(frame + 14, checksum_data, sizeof(checksum_data));
    e100_receive_frame(qts, sockets[0], 1536, frame, sizeof(frame));
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==,
                    0xc000U | (sizeof(frame) + 2));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + IA64_E100_RFD_DATA +
                                sizeof(frame)), ==, 0x0f23);

    qtest_quit(qts);
    close(sockets[0]);
}

/*
 * A flexible RFA as HP-UX 11i v1.5's intl100 driver builds it: RFDs of size
 * 0 with the SF bit, the RBD pointer in the first RFD only, and the frames
 * in a chain of RBDs.  The first frame spills from a 40-byte RBD into the
 * next; the second RFD (pointer FFFFFFFFh) takes the RBD after that.
 */
#define IA64_E100_RFD1_ADDR     (IA64_E100_RFD_ADDR + 0x40)
#define IA64_E100_RBD_ADDR      0x00124000U
#define IA64_E100_RB_ADDR       0x00125000U

static void test_e100_flexible_rfa(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    static const uint16_t rb_size[3] = { 40, 1536, 0x8000U | 1536 };
    uint8_t config[22] = { [0] = 22, [8] = 0x01, [10] = 0x2e };
    uint8_t frame[64], got[64];
    g_autofree char *args = NULL;
    QTestState *qts;
    int sockets[2];
    unsigned i;

    for (i = 0; i < sizeof(frame); i++) {
        frame[i] = i * 3 + 7;
    }
    memcpy(frame, mac, sizeof(mac));
    frame[12] = 0x08;
    frame[13] = 0x00;
    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    args = g_strdup_printf("-nic socket,fd=%d,model=i82559c,"
                           "mac=52:54:00:12:34:56", sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M %s", args);
    close(sockets[1]);
    e100_scb_command(qts, 0, IA64_E100_CU_BASE);
    e100_scb_command(qts, 0, IA64_E100_RU_BASE);
    e100_ia_setup(qts, mac);
    e100_configure(qts, config);

    qtest_writel(qts, IA64_E100_RFD_ADDR, 0x0008U << 16);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 4, IA64_E100_RFD1_ADDR);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 8, IA64_E100_RBD_ADDR);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 12, 0);
    qtest_writel(qts, IA64_E100_RFD1_ADDR, 0x8008U << 16);
    qtest_writel(qts, IA64_E100_RFD1_ADDR + 4, IA64_E100_RFD_ADDR);
    qtest_writel(qts, IA64_E100_RFD1_ADDR + 8, 0xffffffffU);
    qtest_writel(qts, IA64_E100_RFD1_ADDR + 12, 0);
    for (i = 0; i < 3; i++) {
        uint32_t rbd = IA64_E100_RBD_ADDR + i * 16;

        qtest_writel(qts, rbd, 0);
        qtest_writel(qts, rbd + 4, rbd + 16);
        qtest_writel(qts, rbd + 8, IA64_E100_RB_ADDR + i * 0x800);
        qtest_writel(qts, rbd + 12, rb_size[i]);
    }
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);

    e100_send_frame(sockets[0], frame, sizeof(frame));
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0xa020);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==, 0x4000);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR), ==, 0x4000U | 40);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR + 16), ==,
                    0xc000U | 24);
    qtest_memread(qts, IA64_E100_RB_ADDR, got, 40);
    qtest_memread(qts, IA64_E100_RB_ADDR + 0x800, got + 40, 24);
    g_assert_cmpmem(got, sizeof(frame), frame, sizeof(frame));

    frame[20] ^= 0xff;
    e100_send_frame(sockets[0], frame, 60);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD1_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD1_ADDR), ==, 0xa020);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR + 32), ==,
                    0xc000U | 60);
    qtest_memread(qts, IA64_E100_RB_ADDR + 0x1000, got, 60);
    g_assert_cmpmem(got, 60, frame, 60);

    qtest_quit(qts);
    close(sockets[0]);
}

/*
 * The end of the free RBD list (82596CA data sheet, "Flexible Memory
 * Structure"; RUS values as in FreeBSD if_fxpreg.h).  A kept frame passes the
 * next free RBD on in the next RFD's RBD pointer.  Using the RBD with EL
 * leaves the RU ready with no RBDs (RUS 12, no RNR); the next frame that
 * needs an RBD stays in the receive FIFO (8255x manual 6.4.3.4) and the RU has
 * no resources (RUS 10, RNR).  RU Abort empties the FIFO, and with RU Start
 * and a new list it clears RUS bit 3.
 */
#define IA64_E100_RFD2_ADDR     (IA64_E100_RFD_ADDR + 0x80)
#define IA64_E100_RU_ABORT      0x04U
#define IA64_E100_SCB_RNR       0x1000U

static bool e100_wait_rus(QTestState *qts, uint8_t rus)
{
    int i;

    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS; i++) {
        if (((qtest_readb(qts, IA64_E1000_MMIO_BASE) >> 2) & 0xf) == rus) {
            return true;
        }
        qtest_clock_step(qts, 1000);
        g_usleep(1000);
    }
    return false;
}

static const uint32_t e100_rfd_ring[3] = {
    IA64_E100_RFD_ADDR, IA64_E100_RFD1_ADDR, IA64_E100_RFD2_ADDR
};

/*
 * Frames A and B use up the two RBDs of a ring of three RFDs; frame C, the
 * same as B, waits with RUS 10.  Returns the test state and the host socket.
 */
static QTestState *e100_use_up_rbds(uint8_t frame[64], int *sock)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    const uint32_t *rfd = e100_rfd_ring;
    uint8_t config[22] = { [0] = 22, [8] = 0x01, [10] = 0x2e };
    g_autofree char *args = NULL;
    QTestState *qts;
    int sockets[2];
    unsigned i;

    for (i = 0; i < 64; i++) {
        frame[i] = i * 5 + 3;
    }
    memcpy(frame, mac, sizeof(mac));
    frame[12] = 0x08;
    frame[13] = 0x00;
    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    args = g_strdup_printf("-nic socket,fd=%d,model=i82559c,"
                           "mac=52:54:00:12:34:56", sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M %s", args);
    close(sockets[1]);
    *sock = sockets[0];
    e100_scb_command(qts, 0, IA64_E100_CU_BASE);
    e100_scb_command(qts, 0, IA64_E100_RU_BASE);
    e100_ia_setup(qts, mac);
    e100_configure(qts, config);

    for (i = 0; i < 3; i++) {
        qtest_writel(qts, rfd[i], 0x0008U << 16);
        qtest_writel(qts, rfd[i] + 4, rfd[(i + 1) % 3]);
        qtest_writel(qts, rfd[i] + 8, i ? 0xffffffffU : IA64_E100_RBD_ADDR);
        qtest_writel(qts, rfd[i] + 12, 0);
    }
    qtest_writel(qts, IA64_E100_RBD_ADDR, 0);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 4, IA64_E100_RBD_ADDR + 16);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 8, IA64_E100_RB_ADDR);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 12, 1536);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 16, 0);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 20, IA64_E100_RBD_ADDR + 32);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 24, IA64_E100_RB_ADDR + 0x800);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 28, 0x8000U | 1536);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);

    e100_send_frame(*sock, frame, 64);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR), ==, 0xc000U | 64);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_RFD1_ADDR + 8), ==,
                    IA64_E100_RBD_ADDR + 16);
    g_assert_cmphex((qtest_readb(qts, IA64_E1000_MMIO_BASE) >> 2) & 0xf, ==,
                    4);

    frame[20] ^= 0xff;
    e100_send_frame(*sock, frame, 60);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD1_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR + 16), ==,
                    0xc000U | 60);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_RFD2_ADDR + 8), ==,
                    0xffffffffU);
    g_assert_true(e100_wait_rus(qts, 12));
    g_assert_cmphex(qtest_readw(qts, IA64_E1000_MMIO_BASE) &
                    IA64_E100_SCB_RNR, ==, 0);

    e100_send_frame(*sock, frame, 60);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_rus(qts, 10));
    g_assert_cmphex(qtest_readw(qts, IA64_E1000_MMIO_BASE) &
                    IA64_E100_SCB_RNR, ==, IA64_E100_SCB_RNR);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD2_ADDR), ==, 0);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR + 32), ==, 0);
    g_assert_cmpuint(e100_rx_resource_errors(qts), ==, 0);
    return qts;
}

static void test_e100_flexible_rfa_no_rbds(void)
{
    uint8_t frame[64], got[64];
    QTestState *qts;
    int sock;

    qts = e100_use_up_rbds(frame, &sock);
    e100_scb_command(qts, 0, IA64_E100_RU_ABORT);
    g_assert_true(e100_wait_rus(qts, 0));
    qtest_writel(qts, IA64_E100_RBD_ADDR, 0);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 28, 1536);
    qtest_writel(qts, IA64_E100_RFD2_ADDR + 8, IA64_E100_RBD_ADDR);
    e100_scb_command(qts, IA64_E100_RFD2_ADDR, IA64_E100_RU_START);
    frame[21] ^= 0xff;
    e100_send_frame(sock, frame, sizeof(frame));
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD2_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD2_ADDR), ==, 0xa020);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR), ==, 0xc000U | 64);
    qtest_memread(qts, IA64_E100_RB_ADDR, got, sizeof(got));
    g_assert_cmpmem(got, sizeof(got), frame, sizeof(frame));
    g_assert_cmphex((qtest_readb(qts, IA64_E1000_MMIO_BASE) >> 2) & 0xf, ==,
                    4);

    qtest_quit(qts);
    close(sock);
}

/*
 * RBD Resume as HP-UX 11i v1.5's intl100 issues it after RUS 10: every RFD
 * and RBD re-armed, EL left on the RBD used last, no RBD pointer in any RFD
 * and no new SCB pointer.  The RU goes on at the current RFD and at the link
 * of the RBD with EL, first with frame C.
 */
#define IA64_E100_RBD_RESUME    0x07U

static void test_e100_flexible_rfa_rbd_resume(void)
{
    const uint32_t rbd2 = IA64_E100_RBD_ADDR + 32;
    uint8_t frame[64], got[64];
    QTestState *qts;
    unsigned i;
    int sock;

    qts = e100_use_up_rbds(frame, &sock);
    for (i = 0; i < 3; i++) {
        qtest_writel(qts, e100_rfd_ring[i], 0x0008U << 16);
        qtest_writel(qts, e100_rfd_ring[i] + 8, 0xffffffffU);
        qtest_writel(qts, e100_rfd_ring[i] + 12, 0);
    }
    qtest_writel(qts, IA64_E100_RBD_ADDR, 0);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 16, 0);
    qtest_writel(qts, rbd2, 0);
    qtest_writel(qts, rbd2 + 4, IA64_E100_RBD_ADDR);
    qtest_writel(qts, rbd2 + 8, IA64_E100_RB_ADDR + 0x1000);
    qtest_writel(qts, rbd2 + 12, 1536);
    qtest_writeb(qts, IA64_E1000_MMIO_BASE + IA64_E100_SCB_CMD,
                 IA64_E100_RBD_RESUME);
    g_assert_true(e100_wait_rus(qts, 4));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD2_ADDR), ==, 0xa020);
    g_assert_cmphex(qtest_readw(qts, rbd2), ==, 0xc000U | 60);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR + 16), ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_RFD_ADDR + 8), ==,
                    IA64_E100_RBD_ADDR);
    qtest_memread(qts, IA64_E100_RB_ADDR + 0x1000, got, 60);
    g_assert_cmpmem(got, 60, frame, 60);

    frame[21] ^= 0xff;
    e100_send_frame(sock, frame, sizeof(frame));
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR), ==, 0xc000U | 64);
    qtest_memread(qts, IA64_E100_RB_ADDR, got, sizeof(got));
    g_assert_cmpmem(got, sizeof(got), frame, sizeof(frame));
    g_assert_cmphex((qtest_readb(qts, IA64_E1000_MMIO_BASE) >> 2) & 0xf, ==,
                    4);

    qtest_quit(qts);
    close(sock);
}

/*
 * The RU outside Ready (8255x manual 6.5.4, 6.4.3.3.3, Table 13 bit 12), on
 * the 82557, which keeps no frames: Idle and Suspended discard a frame without
 * an interrupt and without statistics, No Resources counts it.  RNR comes when the RU leaves Ready,
 * also for an RFD with S; EL and S together end in No Resources.
 */
#define IA64_E100_PORT          8U
#define IA64_E100_STAT_RNR      0x10U

static uint8_t e100_stat(QTestState *qts)
{
    return qtest_readb(qts, IA64_E1000_MMIO_BASE + 1);
}

/* Time for a frame that must have no effect. */
static void e100_let_frame_pass(QTestState *qts)
{
    int i;

    for (i = 0; i < 100; i++) {
        qtest_clock_step(qts, 1000);
        g_usleep(1000);
    }
}

static void e100_start_rfd(QTestState *qts, uint16_t command)
{
    qtest_writel(qts, IA64_E100_RFD_ADDR, (uint32_t)command << 16);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 4, IA64_E100_RFD_ADDR);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 8, 0xffffffffU);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 12, 1536U << 16);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);
}

static void test_e100_ru_states(void)
{
    uint8_t frame[64];
    QTestState *qts;
    int sockets[2];
    int i;

    memset(frame, 0xff, sizeof(frame));
    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M "
                         "-nic socket,fd=%d,model=i82557b", sockets[1]);
    close(sockets[1]);

    /* Idle after the reset, no driver yet. */
    e100_send_frame(sockets[0], frame, sizeof(frame));
    e100_let_frame_pass(qts);
    g_assert_cmphex(e100_stat(qts), ==, 0);
    e100_scb_command(qts, 0, IA64_E100_CU_BASE);
    e100_scb_command(qts, 0, IA64_E100_RU_BASE);
    g_assert_cmpuint(e100_rx_resource_errors(qts), ==, 0);

    e100_start_rfd(qts, 0x4000U);
    e100_send_frame(sockets[0], frame, sizeof(frame));
    g_assert_true(e100_wait_rus(qts, 1));
    g_assert_cmphex(e100_stat(qts) & IA64_E100_STAT_RNR, ==,
                    IA64_E100_STAT_RNR);
    qtest_writeb(qts, IA64_E1000_MMIO_BASE + 1, 0xff);
    e100_send_frame(sockets[0], frame, sizeof(frame));
    e100_let_frame_pass(qts);
    g_assert_cmphex(e100_stat(qts), ==, 0);
    g_assert_cmpuint(e100_rx_resource_errors(qts), ==, 0);

    e100_start_rfd(qts, 0xc000U);
    e100_send_frame(sockets[0], frame, sizeof(frame));
    g_assert_true(e100_wait_rus(qts, 2));
    g_assert_cmphex(e100_stat(qts) & IA64_E100_STAT_RNR, ==,
                    IA64_E100_STAT_RNR);
    qtest_writeb(qts, IA64_E1000_MMIO_BASE + 1, 0xff);
    e100_send_frame(sockets[0], frame, sizeof(frame));
    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS &&
                e100_rx_resource_errors(qts) == 0; i++) {
        qtest_clock_step(qts, 1000);
        g_usleep(1000);
    }
    g_assert_cmpuint(e100_rx_resource_errors(qts), ==, 1);
    g_assert_cmphex(e100_stat(qts) & IA64_E100_STAT_RNR, ==, 0);

    qtest_quit(qts);
    close(sockets[0]);
}

/*
 * IA Setup loads a register, not the EEPROM, and a full reset returns the
 * register to broadcast (8255x manual 6.4.2.2).
 */
static void test_e100_individual_address(void)
{
    static const uint8_t mac[6] = { 0x02, 0x00, 0x00, 0x11, 0x22, 0x33 };
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    uint8_t frame[64], got[64];
    QTestState *qts;
    int sockets[2];
    int pass;

    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M "
                         "-nic socket,fd=%d,model=i82559c,"
                         "mac=52:54:00:12:34:56", sockets[1]);
    close(sockets[1]);

    for (pass = 0; pass < 2; pass++) {
        e100_scb_command(qts, 0, IA64_E100_CU_BASE);
        e100_scb_command(qts, 0, IA64_E100_RU_BASE);
        e100_ia_setup(qts, mac);
        memset(frame, 0x5a, sizeof(frame));
        memcpy(frame, mac, sizeof(mac));
        e100_start_rfd(qts, 0x8000U);
        e100_send_frame(sockets[0], frame, sizeof(frame));
        g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));

        if (pass == 0) {
            qtest_writel(qts, csr + IA64_E100_PORT, 0);
        } else {
            qtest_system_reset(qts);
            ia64_sdv_assign_bars(qts);
        }
        g_assert_cmphex(e100_eeprom_read(qts, csr, 0, 6), ==, 0x5452);
        g_assert_cmphex(e100_eeprom_read(qts, csr, 1, 6), ==, 0x1200);
        g_assert_cmphex(e100_eeprom_read(qts, csr, 2, 6), ==, 0x5634);

        /* The first frame is for the address from before the reset. */
        e100_scb_command(qts, 0, IA64_E100_RU_BASE);
        e100_start_rfd(qts, 0x8000U);
        e100_send_frame(sockets[0], frame, sizeof(frame));
        memset(frame, 0xff, 6);
        e100_send_frame(sockets[0], frame, sizeof(frame));
        g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
        qtest_memread(qts, IA64_E100_RFD_ADDR + IA64_E100_RFD_DATA, got,
                      sizeof(got));
        g_assert_cmpmem(got, sizeof(got), frame, sizeof(frame));
    }

    qtest_quit(qts);
    close(sockets[0]);
}

/* The state shared by the cases below: an 82559C with its address set. */
static QTestState *e100_start(int *sock, uint8_t config[22])
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    static const uint8_t defaults[22] = {
        [0] = 22, [6] = 0x32, [8] = 0x01, [10] = 0x2e, [18] = 0xf2,
    };
    QTestState *qts;
    int sockets[2];

    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    qts = ia64_sdv_start("-machine 460gx -m 256M "
                         "-nic socket,id=net0,fd=%d,model=i82559c,"
                         "mac=52:54:00:12:34:56", sockets[1]);
    close(sockets[1]);
    *sock = sockets[0];
    e100_scb_command(qts, 0, IA64_E100_CU_BASE);
    e100_scb_command(qts, 0, IA64_E100_RU_BASE);
    e100_ia_setup(qts, mac);
    memcpy(config, defaults, sizeof(defaults));
    e100_configure(qts, config);
    return qts;
}

/* Send a frame from one TBD at base + offset with the bits of the TxCB. */
static void e100_transmit(QTestState *qts, uint32_t base, uint32_t bits,
                          const uint8_t *frame, uint32_t len)
{
    const uint32_t tcb = IA64_E100_TCB_ADDR - base;

    qtest_memwrite(qts, IA64_E100_TX_BUF_ADDR, frame, len);
    qtest_writel(qts, IA64_E100_TCB_ADDR, (0x000cU | bits) << 16);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 4, tcb);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 8, tcb + 0x40);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 12, 1U << 24);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 0x40, IA64_E100_TX_BUF_ADDR);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 0x44, (1U << 16) | len);
    e100_scb_command(qts, tcb, IA64_E100_CU_START);
    g_assert_true(e100_wait_complete(qts, IA64_E100_TCB_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_TCB_ADDR), ==, 0xa000);
}

static void e100_expect_sent(int sock, const uint8_t *frame, uint32_t len)
{
    g_autofree uint8_t *got = g_malloc(len);
    uint32_t length;

    g_assert_true(socket_receive_all(sock, &length, sizeof(length)));
    g_assert_cmpuint(ntohl(length), ==, len);
    g_assert_true(socket_receive_all(sock, got, len));
    g_assert_cmpmem(got, len, frame, len);
}

/*
 * The TBD array address is relative to the CU base (8255x manual Table 9).
 * With NSAI (configure byte 10 bit 3) clear the device inserts its address;
 * with NC the source address and the CRC come from memory (6.4.2.5).  In the
 * loopback modes (byte 10 bits 7:6) a frame comes back and is not sent.
 */
static void test_e100_transmit_modes(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    uint8_t config[22], frame[68], sent[64], got[64];
    int sock;
    QTestState *qts = e100_start(&sock, config);

    memset(frame, 0x3c, sizeof(frame));
    memcpy(frame, mac, sizeof(mac));
    e100_scb_command(qts, 0x00110000, IA64_E100_CU_BASE);
    e100_transmit(qts, 0x00110000, 0x8000, frame, 64);
    e100_expect_sent(sock, frame, 64);
    e100_scb_command(qts, 0, IA64_E100_CU_BASE);

    config[10] = 0x26;
    e100_configure(qts, config);
    memcpy(sent, frame, sizeof(sent));
    memcpy(sent + 6, mac, sizeof(mac));
    e100_transmit(qts, 0, 0x8000, frame, 64);
    e100_expect_sent(sock, sent, 64);

    stl_le_p(frame + 64, eth_fcs(frame, 64));
    e100_transmit(qts, 0, 0x8010, frame, 68);
    e100_expect_sent(sock, frame, 64);

    config[10] = 0x6e;
    e100_configure(qts, config);
    e100_start_rfd(qts, 0x8000U);
    e100_transmit(qts, 0, 0x8000, frame, 64);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    qtest_memread(qts, IA64_E100_RFD_ADDR + IA64_E100_RFD_DATA, got, 64);
    g_assert_cmpmem(got, 64, frame, 64);

    /* The next frame on the wire is the one after the loopback mode. */
    config[10] = 0x2e;
    e100_configure(qts, config);
    frame[63] = 0xc3;
    e100_transmit(qts, 0, 0x8000, frame, 64);
    e100_expect_sent(sock, frame, 64);
    qtest_quit(qts);
    close(sock);
}

/* Send a frame that the adapter drops, then one that it takes. */
static void e100_expect_filter(QTestState *qts, int sock,
                               const uint8_t *drop, const uint8_t *keep,
                               uint16_t status)
{
    uint8_t frame[64], got[64];

    e100_start_rfd(qts, 0x8000U);
    memset(frame, 0x77, sizeof(frame));
    if (drop) {
        memcpy(frame, drop, 6);
        e100_send_frame(sock, frame, sizeof(frame));
    }
    memcpy(frame, keep, 6);
    e100_send_frame(sock, frame, sizeof(frame));
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    qtest_memread(qts, IA64_E100_RFD_ADDR + IA64_E100_RFD_DATA, got, 64);
    g_assert_cmpmem(got, 6, keep, 6);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, status);
}

/*
 * The receive filter (8255x manual 6.4.2.3, bytes 15, 18 and 20; Table 52
 * bits 2:1): broadcast disable, the ignored U/L bit, multiple IA through the
 * multicast hash table, promiscuous mode, and 1500 bytes of data at most.  A
 * software reset brings the default configuration back.
 */
static void test_e100_receive_filter(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    static const uint8_t global[6] = { 0x50, 0x54, 0x00, 0x12, 0x34, 0x56 };
    static const uint8_t other[6] = { 0x02, 0x00, 0x00, 0xaa, 0xbb, 0xcc };
    static const uint8_t all[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    uint8_t config[22];
    uint8_t large[1515] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    int sock;
    QTestState *qts = e100_start(&sock, config);

    e100_expect_filter(qts, sock, other, all, 0xa022);
    config[15] = 0x02;
    e100_configure(qts, config);
    e100_expect_filter(qts, sock, all, mac, 0xa020);
    config[15] = 0x03;
    e100_configure(qts, config);
    e100_expect_filter(qts, sock, NULL, all, 0xa026);
    e100_expect_filter(qts, sock, NULL, other, 0xa026);
    config[15] = 0;
    e100_configure(qts, config);
    e100_expect_filter(qts, sock, global, mac, 0xa020);
    config[15] = 0x10;
    e100_configure(qts, config);
    e100_expect_filter(qts, sock, other, global, 0xa020);

    /* Multicast Setup with the address of another station. */
    config[20] = 0x40;
    e100_configure(qts, config);
    qtest_writel(qts, IA64_E100_CB_ADDR, 0x8003U << 16);
    qtest_writew(qts, IA64_E100_CB_ADDR + 8, 6);
    qtest_memwrite(qts, IA64_E100_CB_ADDR + 10, other, 6);
    e100_scb_command(qts, IA64_E100_CB_ADDR, IA64_E100_CU_START);
    g_assert_true(e100_wait_complete(qts, IA64_E100_CB_ADDR));
    e100_expect_filter(qts, sock, NULL, other, 0xa020);

    e100_start_rfd(qts, 0x8000U);
    large[12] = 0x08;
    e100_send_frame(sock, large, sizeof(large));
    e100_send_frame(sock, large, sizeof(large) - 1);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR + 12), ==,
                    0xc000U | (sizeof(large) - 1));

    config[15] = 0x01;
    e100_configure(qts, config);
    g_assert_cmpuint(e100_rx_good_frames(qts), !=, 0);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + IA64_E100_PORT, 0);
    e100_ia_setup(qts, mac);
    g_assert_cmpuint(e100_rx_good_frames(qts), ==, 0);
    e100_expect_filter(qts, sock, other, all, 0xa022);
    qtest_quit(qts);
    close(sock);
}

static bool e100_inta(QTestState *qts)
{
    return ia64_sapic_input(qts, IA64_IOSAPIC_BASE, IA64_E1000_GSI);
}

/*
 * The SCB (8255x manual 6.3.2): a long access acknowledges and commands and
 * leaves CUS and RUS; a masked event does not hold INTA#; SI reads 0; an MDI
 * cycle sets its status only with its enable bit; RU Resume is ignored in the
 * idle state (6.5.4.2); CI (configure byte 6 bit 3) makes no event of the
 * suspended state.  The PHY keeps its registers over a software reset, and
 * reports a link partner only with a link.
 */
static void test_e100_scb(void)
{
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    const uint32_t rd = IA64_E100_MDI_OP_READ;
    uint8_t config[22];
    int sock;
    QTestState *qts = e100_start(&sock, config);

    /* IA Setup and Configure have ended: CNA.  SWI comes on top of it. */
    g_assert_cmphex(qtest_readw(qts, csr), ==, 0x2000);
    qtest_writeb(qts, csr + 3, 0x02);
    g_assert_cmphex(qtest_readb(qts, csr + 3), ==, 0);
    g_assert_cmphex(qtest_readw(qts, csr), ==, 0x2400);
    qtest_writeb(qts, csr + 3, 0x20);
    g_assert_true(e100_inta(qts));
    qtest_writeb(qts, csr + 1, 0x04);
    g_assert_cmphex(qtest_readw(qts, csr), ==, 0x2000);
    g_assert_false(e100_inta(qts));

    e100_start_rfd(qts, 0x8000U);
    g_assert_cmphex(qtest_readb(qts, csr), ==, 0x10);
    qtest_writel(qts, csr, 0x0000ffff);
    g_assert_cmphex(qtest_readl(qts, csr), ==, 0x00000010);
    qtest_writeb(qts, csr + 2, 0x04);                   /* RU Abort */
    qtest_writeb(qts, csr + 2, 0x02);                   /* RU Resume */
    g_assert_cmphex(qtest_readb(qts, csr), ==, 0);
    qtest_writeb(qts, csr + 1, 0xff);

    config[6] |= 0x08;
    e100_configure(qts, config);
    g_assert_cmphex(qtest_readw(qts, csr), ==, 0x2000);
    qtest_writeb(qts, csr + 1, 0xff);
    qtest_writel(qts, IA64_E100_CB_ADDR, 0x4000U << 16);    /* NOP, S */
    e100_scb_command(qts, IA64_E100_CB_ADDR, IA64_E100_CU_START);
    g_assert_true(e100_wait_complete(qts, IA64_E100_CB_ADDR));
    g_assert_cmphex(qtest_readw(qts, csr), ==, 0x0040);

    g_assert_cmphex(e100_mdi_at(qts, csr, rd, 5, 0), ==, 0x41e1);
    g_assert_cmphex(qtest_readb(qts, csr + 1), ==, 0);
    e100_mdi_at(qts, csr, rd | BIT(29), 5, 0);
    g_assert_cmphex(qtest_readb(qts, csr + 1), ==, 0x08);
    e100_mdi_at(qts, csr, IA64_E100_MDI_OP_WRITE, 4, 0x0061);
    qtest_writel(qts, csr + IA64_E100_PORT, 0);
    g_assert_cmphex(e100_mdi_at(qts, csr, rd, 4, 0), ==, 0x0061);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1d), ==, 0x07);
    qtest_qmp_assert_success(qts, "{'execute':'set_link','arguments':"
                             "{'name':'net0','up':false}}");
    g_assert_cmphex(e100_mdi_at(qts, csr, rd, 5, 0), ==, 0);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1d), ==, 0);
    qtest_quit(qts);
    close(sock);
}

/*
 * One frame at the ends of the flexible RFA: a new list in the next RFD's RBD
 * pointer after RUS 12; S with the last RBD (RUS 9); RBD Resume outside the
 * states without RBDs, which changes nothing; EL in the RFD and in the RBD on
 * the same frame (RUS 10); and with bad frames saved, a frame that is larger
 * than the rest of the list.
 */
static void e100_flexible_rfd(QTestState *qts, uint16_t command, uint32_t rbd,
                              uint16_t rb_size)
{
    qtest_writel(qts, IA64_E100_RFD_ADDR, (0x0008U | command) << 16);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 4, IA64_E100_RFD1_ADDR);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 8, rbd);
    qtest_writel(qts, IA64_E100_RFD_ADDR + 12, 0);
    qtest_writel(qts, IA64_E100_RBD_ADDR, 0);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 4, 0xffffffffU);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 8, IA64_E100_RB_ADDR);
    qtest_writel(qts, IA64_E100_RBD_ADDR + 12, 0x8000U | rb_size);
}

static uint8_t e100_rus(QTestState *qts)
{
    return (qtest_readb(qts, IA64_E1000_MMIO_BASE) >> 2) & 0xf;
}

static void test_e100_flexible_rfa_ends(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    const uint32_t rbd1 = IA64_E100_RBD_ADDR + 16;
    uint8_t config[22], frame[64], got[64];
    int sock;
    QTestState *qts = e100_start(&sock, config);

    memset(frame, 0x69, sizeof(frame));
    memcpy(frame, mac, sizeof(mac));

    e100_flexible_rfd(qts, 0, IA64_E100_RBD_ADDR, 1536);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);
    e100_scb_command(qts, 0, IA64_E100_RBD_RESUME);
    g_assert_cmphex(e100_rus(qts), ==, 4);
    e100_send_frame(sock, frame, 60);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD_ADDR));
    g_assert_cmphex(e100_rus(qts), ==, 12);
    qtest_writel(qts, IA64_E100_RFD1_ADDR, 0x0008U << 16);
    qtest_writel(qts, IA64_E100_RFD1_ADDR + 4, IA64_E100_RFD_ADDR);
    qtest_writel(qts, IA64_E100_RFD1_ADDR + 8, rbd1);
    qtest_writel(qts, IA64_E100_RFD1_ADDR + 12, 0);
    qtest_writel(qts, rbd1, 0);
    qtest_writel(qts, rbd1 + 4, rbd1);
    qtest_writel(qts, rbd1 + 8, IA64_E100_RB_ADDR + 0x800);
    qtest_writel(qts, rbd1 + 12, 1536);
    e100_send_frame(sock, frame, 60);
    g_assert_true(e100_wait_complete(qts, IA64_E100_RFD1_ADDR));
    g_assert_cmphex(e100_rus(qts), ==, 4);
    g_assert_cmphex(qtest_readw(qts, rbd1), ==, 0xc000U | 60);

    e100_scb_command(qts, 0, IA64_E100_RU_ABORT);
    e100_flexible_rfd(qts, 0x4000U, IA64_E100_RBD_ADDR, 1536);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);
    e100_send_frame(sock, frame, 60);
    g_assert_true(e100_wait_rus(qts, 9));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0xa020);

    e100_scb_command(qts, 0, IA64_E100_RU_ABORT);
    e100_scb_command(qts, 0, IA64_E100_RBD_RESUME);
    g_assert_cmphex(e100_rus(qts), ==, 0);
    e100_flexible_rfd(qts, 0x8000U, IA64_E100_RBD_ADDR, 1536);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);
    e100_send_frame(sock, frame, 60);
    g_assert_true(e100_wait_rus(qts, 10));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0xa020);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR), ==, 0xc000U | 60);

    e100_scb_command(qts, 0, IA64_E100_RU_ABORT);
    config[6] |= 0x80;
    e100_configure(qts, config);
    e100_flexible_rfd(qts, 0, IA64_E100_RBD_ADDR, 40);
    e100_scb_command(qts, IA64_E100_RFD_ADDR, IA64_E100_RU_START);
    e100_send_frame(sock, frame, 60);
    g_assert_true(e100_wait_rus(qts, 10));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0x8220);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RBD_ADDR), ==, 0xc000U | 40);
    qtest_memread(qts, IA64_E100_RB_ADDR, got, 40);
    g_assert_cmpmem(got, 40, frame, 40);

    qtest_quit(qts);
    close(sock);
}

static uint32_t e100_counter(QTestState *qts, unsigned int offset)
{
    e100_scb_command(qts, IA64_E100_STATS_ADDR, IA64_E100_CU_STATSADDR);
    e100_scb_command(qts, 0, IA64_E100_CU_SHOWSTATS);
    return qtest_readl(qts, IA64_E100_STATS_ADDR + offset);
}

static void e100_wait_counter(QTestState *qts, unsigned int offset,
                              uint32_t value)
{
    int i;

    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS &&
                e100_counter(qts, offset) != value; i++) {
        g_usleep(1000);
    }
    g_assert_cmpuint(e100_counter(qts, offset), ==, value);
}

/* count RFDs of 1536 bytes in a line, the last with the given command. */
static void e100_rfd_line(QTestState *qts, unsigned int count, uint16_t last)
{
    unsigned int i;

    for (i = 0; i < count; i++) {
        const uint32_t rfd = IA64_E100_RB_ADDR + i * 0x800;

        qtest_writel(qts, rfd, i == count - 1 ? (uint32_t)last << 16 : 0);
        qtest_writel(qts, rfd + 4, rfd + 0x800);
        qtest_writel(qts, rfd + 8, 0xffffffffU);
        qtest_writel(qts, rfd + 12, 1536U << 16);
    }
}

/*
 * The 82558 and later keep the frames that come while the RU is suspended or
 * has no resources in their receive FIFO of 3 Kbytes; the first that does not
 * fit is an overrun frame and the next are lost (8255x manual 6.4.3.4).  The
 * FIFO migrates, RU Start and RU Resume empty it into the RFA, and an RFD of
 * size 0 with EL takes no frame.
 */
static void test_e100_receive_fifo(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-e100-XXXXXX", NULL);
    g_autofree char *state = g_strdup_printf("%s/state", tmpdir);
    g_autofree char *args = NULL;
    uint8_t config[22], frame[1000];
    unsigned int i;
    int sock;
    QTestState *qts = e100_start(&sock, config);

    memset(frame, 0x11, sizeof(frame));
    memcpy(frame, mac, sizeof(mac));

    /* Size 0 and EL: the RU stops, writes nothing and keeps the frame. */
    e100_rfd_line(qts, 1, 0x8000U);
    qtest_writel(qts, IA64_E100_RB_ADDR + 12, 0);
    e100_scb_command(qts, IA64_E100_RB_ADDR, IA64_E100_RU_START);
    for (i = 0; i < 5; i++) {
        frame[14] = i;
        e100_send_frame(sock, frame, sizeof(frame));
        if (i == 0) {
            g_assert_true(e100_wait_rus(qts, 2));
        }
    }
    e100_wait_counter(qts, 48, 1);
    g_assert_cmphex(e100_stat(qts) & 0x50, ==, IA64_E100_STAT_RNR);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_RB_ADDR), ==, 0x8000U << 16);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_RB_ADDR + 12), ==, 0);
    g_assert_cmpuint(e100_counter(qts, 52), ==, 0);

    args = g_strdup_printf("-machine 460gx -m 256M -nic user,model=i82559c,"
                           "mac=52:54:00:12:34:56 -incoming file:%s", state);
    ia64_migrate_to_file(qts, state);
    qtest_quit(qts);
    close(sock);
    qts = ia64_sdv_start("%s", args);
    ia64_wait_migration(qts);

    /* Two RFDs, the second with S; RU Resume takes the rest. */
    e100_rfd_line(qts, 2, 0x4000U);
    e100_rfd_line(qts, 5, 0x8000U);
    qtest_writel(qts, IA64_E100_RB_ADDR + 0x800, 0x4000U << 16);
    e100_scb_command(qts, IA64_E100_RB_ADDR, IA64_E100_RU_START);
    g_assert_cmphex(e100_rus(qts), ==, 1);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_RB_ADDR + 0x1000), ==, 0);
    g_assert_cmpuint(e100_counter(qts, 36), ==, 2);
    e100_scb_command(qts, 0, 0x02);
    g_assert_cmphex(e100_rus(qts), ==, 4);
    for (i = 0; i < 3; i++) {
        const uint32_t rfd = IA64_E100_RB_ADDR + i * 0x800;

        g_assert_cmphex(qtest_readw(qts, rfd), ==, 0xa020);
        g_assert_cmphex(qtest_readw(qts, rfd + 12), ==,
                        0xc000U | sizeof(frame));
        g_assert_cmphex(qtest_readb(qts, rfd + 16 + 14), ==, i);
    }
    g_assert_cmphex(qtest_readl(qts, IA64_E100_RB_ADDR + 0x1800), ==, 0);
    g_assert_cmpuint(e100_counter(qts, 36), ==, 3);
    g_assert_cmpuint(e100_counter(qts, 48), ==, 1);
    g_assert_cmpuint(e100_counter(qts, 52), ==, 1);

    qtest_quit(qts);
    g_assert_cmpint(g_unlink(state), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * Header RFDs (8255x manual 6.3.2.2 and 6.4.3.1.2): after Load HDS the size of
 * an RFD with H leaves out the header, and the receive byte count is the
 * header's size.  The early receive interrupt (6.3.7) comes only for a frame
 * with a length field, and its mask bit is SCB bit 27.
 */
static void test_e100_early_receive(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    uint8_t config[22], frame[60];
    int sock;
    QTestState *qts = e100_start(&sock, config);

    memset(frame, 0x42, sizeof(frame));
    memcpy(frame, mac, sizeof(mac));
    frame[12] = 0;
    frame[13] = 46;

    e100_rfd_line(qts, 3, 0x8010U);
    qtest_writel(qts, IA64_E100_RB_ADDR, 0x0010U << 16);
    qtest_writel(qts, IA64_E100_RB_ADDR + 0x800, 0x0010U << 16);
    qtest_writel(qts, IA64_E100_RB_ADDR + 0x800 + 12, 16U << 16);
    e100_scb_command(qts, IA64_E100_RB_ADDR, IA64_E100_RU_START);
    g_assert_cmphex(qtest_readl(qts, csr + 0x14), ==, 1536);
    e100_scb_command(qts, 32, 0x05);
    g_assert_cmphex(qtest_readl(qts, csr + 0x14), ==, 32);
    qtest_writeb(qts, csr + 1, 0xff);
    qtest_writeb(qts, csr + 3, 0xf0);
    g_assert_false(e100_inta(qts));

    /* The register is 0: no early interrupt. */
    e100_send_frame(sock, frame, sizeof(frame));
    g_assert_true(e100_wait_complete(qts, IA64_E100_RB_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RB_ADDR + 12), ==,
                    0xc000U | 60);
    g_assert_cmphex(e100_stat(qts), ==, 0x40);
    qtest_writeb(qts, csr + 1, 0xff);

    /* 32 + 16 bytes of 60 */
    qtest_writeb(qts, csr + 0x18, 2);
    e100_send_frame(sock, frame, sizeof(frame));
    g_assert_true(e100_wait_complete(qts, IA64_E100_RB_ADDR + 0x800));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RB_ADDR + 0x800), ==, 0x8200);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RB_ADDR + 0x800 + 12), ==,
                    0xc000U | 48);
    g_assert_cmphex(e100_stat(qts), ==, 0x42);
    g_assert_true(e100_inta(qts));
    qtest_writeb(qts, csr + 3, 0xf8);
    g_assert_false(e100_inta(qts));
    qtest_writeb(qts, csr + 1, 0xff);

    /* IP, as a type field */
    frame[12] = 0x08;
    frame[13] = 0x00;
    e100_send_frame(sock, frame, sizeof(frame));
    g_assert_true(e100_wait_complete(qts, IA64_E100_RB_ADDR + 0x1000));
    g_assert_cmphex(e100_stat(qts), ==, 0x50);
    g_assert_cmphex(qtest_readl(qts, csr + 0x14), ==, 0);

    qtest_quit(qts);
    close(sock);
}

/*
 * The Dump action command, with the CU base (8255x manual Table 9), PORT Dump
 * with its A006h and a selective reset, and PORT Dump Wake-up without a stored
 * packet (6.3.3.4, 6.3.3.5, 6.4.2.7).
 */
#define IA64_E100_DUMP_ADDR     0x00126000U

static void e100_check_dump(QTestState *qts, const uint8_t *config,
                            uint32_t pointer)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    uint8_t d[600];

    qtest_memread(qts, IA64_E100_DUMP_ADDR, d, sizeof(d));
    g_assert_cmpmem(d + 24, 14, config + 8, 14);
    g_assert_cmpmem(d + 39, 6, mac, 6);
    g_assert_cmpuint(ldl_le_p(d + 44 * 4), ==, 0);
    g_assert_cmpuint(ldl_le_p(d + 53 * 4), ==, 1);
    g_assert_cmphex(ldl_le_p(d + 67 * 4), ==, pointer);
}

static void test_e100_dump(void)
{
    static const uint8_t frame[60] = { 0x02 };
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    const uint32_t base = 0x00100000U;
    uint8_t config[22];
    int sock;
    QTestState *qts = e100_start(&sock, config);

    e100_transmit(qts, 0, 0x8000, frame, sizeof(frame));
    e100_expect_sent(sock, frame, sizeof(frame));

    qtest_memset(qts, IA64_E100_DUMP_ADDR, 0xee, 604);
    e100_scb_command(qts, base, IA64_E100_CU_BASE);
    qtest_writel(qts, IA64_E100_CB_ADDR, 0x8006U << 16);
    qtest_writel(qts, IA64_E100_CB_ADDR + 4, 0);
    qtest_writel(qts, IA64_E100_CB_ADDR + 8, IA64_E100_DUMP_ADDR - base);
    e100_scb_command(qts, IA64_E100_CB_ADDR - base, IA64_E100_CU_START);
    g_assert_true(e100_wait_complete(qts, IA64_E100_CB_ADDR));
    g_assert_cmphex(qtest_readw(qts, IA64_E100_CB_ADDR), ==, 0xa000);
    e100_check_dump(qts, config, IA64_E100_CB_ADDR - base);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_DUMP_ADDR + 596), ==,
                    0xeeeeeeee);

    qtest_memset(qts, IA64_E100_DUMP_ADDR, 0xee, 604);
    qtest_writel(qts, csr + IA64_E100_PORT, IA64_E100_DUMP_ADDR | 3);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_DUMP_ADDR + 596), ==, 0xa006);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_DUMP_ADDR + 600), ==,
                    0xeeeeeeee);
    e100_check_dump(qts, config, IA64_E100_CB_ADDR - base);
    g_assert_cmphex(qtest_readl(qts, csr), ==, 0);

    qtest_memset(qts, IA64_E100_DUMP_ADDR, 0xee, 12);
    qtest_writel(qts, csr + IA64_E100_PORT, IA64_E100_DUMP_ADDR | 7);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_DUMP_ADDR), ==, 0xa000);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_DUMP_ADDR + 4), ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_E100_DUMP_ADDR + 8), ==,
                    0xeeeeeeee);

    qtest_quit(qts);
    close(sock);
}

static void e100_make_pause(uint8_t frame[60], uint16_t time,
                            uint8_t priority)
{
    static const uint8_t head[16] = {
        0x01, 0x80, 0xc2, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x88, 0x08, 0x00, 0x01
    };

    memset(frame, 0, 60);
    memcpy(frame, head, sizeof(head));
    stw_be_p(frame + 16, time);
    frame[18] = priority;
}

static void e100_start_transmit(QTestState *qts, uint8_t cu_command)
{
    qtest_writel(qts, IA64_E100_TCB_ADDR, 0x800cU << 16);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 4, 0);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 8, IA64_E100_TCB_ADDR + 0x40);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 12, 1U << 24);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 0x40, IA64_E100_TX_BUF_ADDR);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 0x44, (1U << 16) | 60);
    e100_scb_command(qts, IA64_E100_TCB_ADDR, cu_command);
}

static void e100_wait_fc(QTestState *qts, uint8_t state)
{
    int i;

    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS &&
                qtest_readb(qts, IA64_E1000_MMIO_BASE + 0x1a) != state; i++) {
        g_usleep(1000);
    }
    g_assert_cmphex(qtest_readb(qts, IA64_E1000_MMIO_BASE + 0x1a), ==, state);
}

/*
 * Frame based flow control (8255x manual 6.3.8, 6.6.2 and 6.6.3).  A pause
 * frame holds the transmissions for its time in slots of 5.12 us or until a
 * pause of 0, with CUS active; above the priority threshold it holds only the
 * low priority queue.  With ReStart the device sends a pause frame when its
 * FIFO passes the threshold, or on Xoff, and one of time 0 when it is empty;
 * with ReStop it sends one more when the time ends.
 */
static void test_e100_flow_control(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    uint8_t config[22], frame[1000] = { 0 }, pause[60], sent[60] = { 0x02 };
    unsigned int i;
    int sock;
    QTestState *qts = e100_start(&sock, config);

    qtest_memwrite(qts, IA64_E100_TX_BUF_ADDR, sent, sizeof(sent));
    config[6] = 0x12;                                   /* all counters */
    config[18] = 0x32;                                  /* threshold 3 */
    config[19] = 0x20;                                  /* Reject FC */
    e100_configure(qts, config);
    qtest_writeb(qts, csr + 1, 0xff);

    e100_make_pause(pause, 100, 3);
    e100_send_frame(sock, pause, sizeof(pause));
    e100_wait_fc(qts, 0x08);
    g_assert_cmphex(e100_stat(qts), ==, 0x01);
    qtest_writeb(qts, csr + 3, 0x04);
    g_assert_false(e100_inta(qts));
    qtest_writeb(qts, csr + 1, 0xff);
    qtest_writeb(qts, csr + 3, 0x00);
    e100_start_transmit(qts, IA64_E100_CU_START);
    qtest_clock_step(qts, 100 * 5120 - 100);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_TCB_ADDR), ==, 0);
    g_assert_cmphex(qtest_readb(qts, csr), ==, 0x80);
    qtest_clock_step(qts, 100);
    g_assert_true(e100_wait_complete(qts, IA64_E100_TCB_ADDR));
    e100_expect_sent(sock, sent, sizeof(sent));
    g_assert_cmphex(qtest_readb(qts, csr + 0x1a), ==, 0);

    /* Pause Low: the high priority queue goes on; then a pause of 0. */
    e100_make_pause(pause, 0xffff, 4);
    e100_send_frame(sock, pause, sizeof(pause));
    e100_wait_fc(qts, 0x10);
    e100_start_transmit(qts, 0x30);
    g_assert_true(e100_wait_complete(qts, IA64_E100_TCB_ADDR));
    e100_expect_sent(sock, sent, sizeof(sent));
    e100_start_transmit(qts, IA64_E100_CU_START);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_TCB_ADDR), ==, 0);
    e100_make_pause(pause, 0, 0);
    e100_send_frame(sock, pause, sizeof(pause));
    g_assert_true(e100_wait_complete(qts, IA64_E100_TCB_ADDR));
    e100_expect_sent(sock, sent, sizeof(sent));
    pause[15] = 2;
    e100_send_frame(sock, pause, sizeof(pause));
    e100_wait_counter(qts, 72, 2);
    g_assert_cmpuint(e100_counter(qts, 68), ==, 2);
    g_assert_cmpuint(e100_counter(qts, 64), ==, 0);

    /* Byte 19 bit 2 ignores it, and the frame follows the address filter. */
    config[19] = 0x04;
    e100_configure(qts, config);
    e100_make_pause(pause, 0xffff, 0);
    e100_send_frame(sock, pause, sizeof(pause));
    e100_wait_counter(qts, 68, 3);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1a), ==, 0);

    /*
     * The device's own pause frames: 011Fh slots, of which it counts 0100h.
     * Two frames of 1000 bytes leave less than 1.25 Kbytes.
     */
    config[16] = 0x1f;
    config[17] = 0x01;
    config[19] = 0x10;
    e100_configure(qts, config);
    qtest_writeb(qts, csr + 0x19, 2);
    e100_rfd_line(qts, 1, 0x8000U);
    qtest_writel(qts, IA64_E100_RB_ADDR + 12, 0);
    e100_scb_command(qts, IA64_E100_RB_ADDR, IA64_E100_RU_START);
    memcpy(frame, mac, sizeof(mac));
    for (i = 0; i < 2; i++) {
        g_assert_cmphex(qtest_readb(qts, csr + 0x1a), ==, 0);
        e100_send_frame(sock, frame, sizeof(frame));
        g_assert_true(e100_wait_rus(qts, 2));
    }
    e100_wait_fc(qts, 0x04);
    e100_make_pause(pause, 0x011f, 0);
    memcpy(pause + 6, mac, sizeof(mac));
    e100_expect_sent(sock, pause, sizeof(pause));
    e100_rfd_line(qts, 3, 0x8000U);
    e100_scb_command(qts, IA64_E100_RB_ADDR, IA64_E100_RU_START);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1a), ==, 0);
    stw_be_p(pause + 16, 0);
    e100_expect_sent(sock, pause, sizeof(pause));

    /* Xoff and ReStop */
    config[19] = 0x08;
    e100_configure(qts, config);
    stw_be_p(pause + 16, 0x011f);
    qtest_writeb(qts, csr + 0x1a, 0x02);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1a), ==, 0x06);
    e100_expect_sent(sock, pause, sizeof(pause));
    qtest_clock_step(qts, 0x100 * 5120);
    e100_expect_sent(sock, pause, sizeof(pause));
    qtest_writeb(qts, csr + 0x1a, 0x01);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1a), ==, 0);
    qtest_clock_step(qts, 0x200 * 5120);
    g_assert_cmpuint(e100_counter(qts, 64), ==, 4);

    qtest_quit(qts);
    close(sock);
}

/*
 * The CNA interrupt delay (8255x manual 6.4.2.5.4): CUS changes at once, and
 * the interrupt comes after CID units of 8 us, or with the next received
 * frame, or not at all when the CU starts again.
 */
static void test_e100_cna_delay(void)
{
    static const uint8_t frame[60] = { 0x02 };
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    uint8_t broadcast[60], config[22];
    int sock;
    QTestState *qts = e100_start(&sock, config);

    memset(broadcast, 0xff, sizeof(broadcast));
    e100_start_rfd(qts, 0x0000U);
    qtest_writeb(qts, csr + 1, 0xff);
    qtest_memwrite(qts, IA64_E100_TX_BUF_ADDR, frame, sizeof(frame));

    e100_start_transmit(qts, IA64_E100_CU_START);
    qtest_writel(qts, IA64_E100_TCB_ADDR, 0x840cU << 16);
    e100_scb_command(qts, IA64_E100_TCB_ADDR, IA64_E100_CU_START);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_TCB_ADDR), ==, 0xa000);
    qtest_writeb(qts, csr + 1, 0xff);
    g_assert_cmphex(qtest_readw(qts, csr), ==, 0x0010);
    qtest_clock_step(qts, 31999);
    g_assert_cmphex(e100_stat(qts), ==, 0);
    e100_scb_command(qts, IA64_E100_TCB_ADDR, IA64_E100_CU_START);
    qtest_clock_step(qts, 31999);
    g_assert_cmphex(e100_stat(qts), ==, 0);
    qtest_clock_step(qts, 1);
    g_assert_cmphex(e100_stat(qts), ==, 0x20);
    qtest_writeb(qts, csr + 1, 0xff);

    e100_scb_command(qts, IA64_E100_TCB_ADDR, IA64_E100_CU_START);
    e100_send_frame(sock, broadcast, sizeof(broadcast));
    e100_wait_counter(qts, 36, 1);
    g_assert_cmphex(e100_stat(qts), ==, 0x60);
    qtest_writeb(qts, csr + 1, 0xff);
    qtest_clock_step(qts, 32000);
    g_assert_cmphex(e100_stat(qts), ==, 0);

    qtest_quit(qts);
    close(sock);
}

/*
 * The Power Management Driver Register (82559 data sheet Table 16) shows a
 * link change and a Magic Packet, and PME Status is the bit of the PMCSR.  In
 * D3 the device takes no frames, and the way back to D0 resets it and its
 * configuration registers, but not the wake-up events (4.1.1).
 */
static void test_e100_power_management(void)
{
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    const uint64_t csr = IA64_E1000_MMIO_BASE;
    const uint8_t slot = expected_i82559.slot;
    const uint8_t pmcsr = 0xdc + PCI_PM_CTRL;
    uint8_t config[22], magic[160] = { 0 };
    unsigned int i;
    int sock;
    QTestState *qts = e100_start(&sock, config);

    g_assert_cmphex(qtest_readb(qts, csr + 0x1b), ==, 0);
    qtest_qmp_assert_success(qts, "{'execute':'set_link','arguments':"
                             "{'name':'net0','up':false}}");
    g_assert_cmphex(qtest_readb(qts, csr + 0x1b), ==, 0x80);
    qtest_writeb(qts, csr + 0x1b, 0x80);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1b), ==, 0);
    config[9] = 0x20;
    e100_configure(qts, config);
    qtest_qmp_assert_success(qts, "{'execute':'set_link','arguments':"
                             "{'name':'net0','up':true}}");
    g_assert_cmphex(qtest_readb(qts, csr + 0x1b), ==, 0x81);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, 0, pmcsr) & 0x8000, ==,
                    0x8000);
    qtest_writeb(qts, csr + 0x1b, 0xff);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1b), ==, 0);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, 0, pmcsr) & 0x8000, ==, 0);

    memset(magic, 0xff, 6);
    memset(magic + 30, 0xff, 6);
    for (i = 0; i < 16; i++) {
        memcpy(magic + 36 + i * 6, mac, sizeof(mac));
    }
    e100_start_rfd(qts, 0x8000U);
    ia64_cfg_writew(qts, 0, slot, 0, pmcsr, 0x0003);
    e100_send_frame(sock, magic, sizeof(magic));
    for (i = 0; i < IA64_E1000_TEST_TIMEOUT_MS &&
                !(ia64_cfg_readw(qts, 0, slot, 0, pmcsr) & 0x8000); i++) {
        g_usleep(1000);
    }
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, 0, pmcsr) & 0x8003, ==,
                    0x8003);
    g_assert_cmphex(qtest_readw(qts, IA64_E100_RFD_ADDR), ==, 0);

    ia64_cfg_writew(qts, 0, slot, 0, pmcsr, 0x0000);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, 0, PCI_COMMAND), ==, 0);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, slot, 0, PCI_BASE_ADDRESS_0) & ~0xfU,
                    ==, 0);
    ia64_cfg_writel(qts, 0, slot, 0, PCI_BASE_ADDRESS_0, csr);
    ia64_cfg_writew(qts, 0, slot, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    g_assert_cmphex(qtest_readb(qts, csr + 0x1b), ==, 0x41);
    g_assert_cmphex(qtest_readl(qts, csr), ==, 0);

    qtest_quit(qts);
    close(sock);
}

/*
 * The 82550's IPCB (manual Table 73) with hardware parsing and the IP
 * checksum bit: the IP header checksum goes into every IPv4 frame, here an
 * ICMP echo, which has no TCP or UDP checksum to compute (manual B.2.3).
 */
static void test_e100_ipcb_ip_checksum(void)
{
    static const uint8_t ip_header[20] = {
        0x45, 0x00, 0x00, 0x3c, 0x12, 0x34, 0x00, 0x00, 0x80, 0x01,
        0x00, 0x00, 10, 0, 2, 15, 10, 0, 2, 2,
    };
    uint8_t frame[74] = { 0x52, 0x55, 0x0a, 0x00, 0x02, 0x02,
                          0x52, 0x54, 0x00, 0x12, 0x34, 0x56, 0x08, 0x00 };
    uint8_t config[22] = { [0] = 22, [8] = 0x01, [10] = 0x2e };
    uint8_t received[sizeof(frame)];
    uint32_t frame_length, sum = 0;
    g_autofree char *args = NULL;
    QTestState *qts;
    int sockets[2];
    unsigned i;

    memcpy(frame + 14, ip_header, sizeof(ip_header));
    frame[34] = 8;
    for (i = 42; i < sizeof(frame); i++) {
        frame[i] = i;
    }
    for (i = 0; i < sizeof(ip_header); i += 2) {
        sum += (ip_header[i] << 8) | ip_header[i + 1];
    }
    sum = (sum & 0xffff) + (sum >> 16);
    sum = ~((sum & 0xffff) + (sum >> 16)) & 0xffff;

    g_assert_cmpint(qemu_socketpair(PF_UNIX, SOCK_STREAM, 0, sockets), ==, 0);
    qemu_clear_cloexec(sockets[1]);
    args = g_strdup_printf("-nic socket,fd=%d,model=i82550,"
                           "mac=52:54:00:12:34:56", sockets[1]);
    qts = qtest_initf("-machine zx1 -m 256M %s", args);
    close(sockets[1]);
    ia64_zx1_open_lmmio(qts);
    /* The e100 helpers reach the CSR at the i2000 LAN's base. */
    ia64_cfg_writel(qts, 0, 3, 0, PCI_BASE_ADDRESS_0, IA64_E1000_MMIO_BASE);
    ia64_cfg_writew(qts, 0, 3, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);

    e100_scb_command(qts, 0, IA64_E100_CU_BASE);
    /* Configure (extended TxCB), then an IPCB with the frame in one TBD. */
    qtest_writel(qts, IA64_E100_CB_ADDR, 0x0002U << 16);
    qtest_writel(qts, IA64_E100_CB_ADDR + 4, IA64_E100_TCB_ADDR);
    qtest_memwrite(qts, IA64_E100_CB_ADDR + 8, config, sizeof(config));
    qtest_writel(qts, IA64_E100_TCB_ADDR, 0x8009U << 16);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 4, 0);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 8, 0);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 12, 1U << 24);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 16, 0x0110U << 16);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 20, 0);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 24, IA64_E100_TX_BUF_ADDR);
    qtest_writel(qts, IA64_E100_TCB_ADDR + 28, 0x8000U | sizeof(frame));
    qtest_memwrite(qts, IA64_E100_TX_BUF_ADDR, frame, sizeof(frame));
    e100_scb_command(qts, IA64_E100_CB_ADDR, IA64_E100_CU_START);

    g_assert_true(e100_wait_complete(qts, IA64_E100_TCB_ADDR));
    g_assert_true(socket_receive_all(sockets[0], &frame_length,
                                     sizeof(frame_length)));
    g_assert_cmpuint(ntohl(frame_length), ==, sizeof(frame));
    g_assert_true(socket_receive_all(sockets[0], received, sizeof(received)));
    g_assert_cmphex((received[24] << 8) | received[25], ==, sum);
    received[24] = received[25] = 0;
    g_assert_cmpmem(received, sizeof(received), frame, sizeof(frame));

    qtest_quit(qts);
    close(sockets[0]);
}

static void check_cmd64x_at(QTestState *qts, unsigned int slot,
                            uint16_t device_id, uint8_t revision)
{
    QGenericPCIBus gbus;
    QPCIDevice *dev;

    ia64_qpci_init(&gbus, qts);
    dev = qpci_device_find(&gbus.bus, QPCI_DEVFN(slot, 0));
    g_assert_nonnull(dev);
    g_assert_cmphex(qpci_config_readw(dev, PCI_VENDOR_ID), ==, 0x1095);
    g_assert_cmphex(qpci_config_readw(dev, PCI_DEVICE_ID), ==, device_id);
    g_assert_cmphex(qpci_config_readb(dev, PCI_REVISION_ID), ==, revision);
    g_assert_cmphex(qpci_config_readw(dev, PCI_CLASS_DEVICE), ==,
                    PCI_CLASS_STORAGE_IDE);
    g_assert_cmphex(qpci_config_readb(dev, PCI_CLASS_PROG), ==, 0x8f);
    g_free(dev);
}

static void assert_cmd646_at(QTestState *qts, unsigned int slot)
{
    check_cmd64x_at(qts, slot, 0x0646, 0x07);
    qtest_quit(qts);
}

static bool qtree_has(QTestState *qts, const char *needle)
{
    char *tree = qtest_hmp(qts, "info qtree");
    bool found = strstr(tree, needle) != NULL;

    g_free(tree);
    return found;
}

/*
 * A hand-attached CMD646 lands where it is told.  Slot 0 of the
 * compatibility bus is the Programmable Interrupt Device's seat on 460gx, so
 * this runs on zx1, where that slot is free.
 */
static void test_pci_explicit_cmd646_slot0(void)
{
    assert_cmd646_at(qtest_initf(
        "-machine zx1,ide=off -m 256M -S "
        "-device cmd646-ide,secondary=1,addr=0,bus=pci"), 0);
}

/*
 * zx1's core I/O IDE is the rx2600's CMD649 at the IDE seat, device 2, with
 * the optical drive at its primary master; -nodefaults leaves the bay empty,
 * a drive given for that position takes it, and ide=off removes the
 * controller.  On 460gx the option has nothing to do: the IDE controller is
 * function 1 of the south bridge, part of the board and not switchable, and
 * slot 0 belongs to the Programmable Interrupt Device, so the option is
 * accepted without effect.
 */
static void test_ide_on_seat(void)
{
    QTestState *qts;
    QGenericPCIBus gbus;
    QPCIDevice *dev;

    qts = qtest_initf("-machine zx1 -m 256M -S");
    check_cmd64x_at(qts, IA64_ZX1_IDE_SLOT, 0x0649, 0x02);
    g_assert_true(qtree_has(qts, "dev: ide-cd"));
    qtest_quit(qts);

    qts = qtest_initf("-machine zx1 -m 256M -S -nodefaults");
    check_cmd64x_at(qts, IA64_ZX1_IDE_SLOT, 0x0649, 0x02);
    g_assert_false(qtree_has(qts, "dev: ide-cd"));
    qtest_quit(qts);

    qts = qtest_initf("-machine zx1 -m 256M -S "
                      "-drive if=ide,index=0,media=disk,driver=null-co");
    g_assert_false(qtree_has(qts, "dev: ide-cd"));
    g_assert_true(qtree_has(qts, "dev: ide-hd"));
    qtest_quit(qts);

    qts = qtest_initf("-machine zx1,ide=off -m 256M -S");
    g_assert_cmphex(ia64_cfg_readl(qts, 0, IA64_ZX1_IDE_SLOT, 0,
                                   PCI_VENDOR_ID), ==, 0xffffffff);
    g_assert_false(qtree_has(qts, "dev: ide-cd"));
    qtest_quit(qts);

    qts = ia64_vpc_start("-machine ide=on");
    ia64_qpci_init(&gbus, qts);
    dev = qpci_device_find(&gbus.bus, QPCI_DEVFN(IA64_460GX_PID_SLOT, 0));
    g_assert_nonnull(dev);
    g_assert_cmphex(qpci_config_readw(dev, PCI_DEVICE_ID), ==, 0x123d);
    g_free(dev);
    dev = qpci_device_find(&gbus.bus,
                           QPCI_DEVFN(IA64_460GX_IFB_SLOT,
                                      IA64_460GX_IFB_IDE_FUNCTION));
    g_assert_nonnull(dev);
    g_assert_cmphex(qpci_config_readw(dev, PCI_VENDOR_ID), ==,
                    PCI_VENDOR_ID_INTEL);
    g_assert_cmphex(qpci_config_readw(dev, PCI_DEVICE_ID), ==, 0x7601);
    g_free(dev);
    qtest_quit(qts);
}

#define ZX1_IDE_TEST_CMD   0x1100U
#define ZX1_IDE_TEST_CTRL  0x1108U

static uint64_t zx1_ide_port(uint32_t port)
{
    return IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(port);
}

/* One ATAPI packet in PIO to the primary master; returns the final status. */
static uint8_t zx1_atapi_packet(QTestState *qts, uint8_t opcode,
                                uint8_t alloc, uint8_t *reply)
{
    const uint64_t cmd = ZX1_IDE_TEST_CMD;
    uint8_t status;
    unsigned int i;

    qtest_writeb(qts, zx1_ide_port(cmd + 6), 0xa0);
    qtest_writeb(qts, zx1_ide_port(cmd + 1), 0x00);
    qtest_writeb(qts, zx1_ide_port(cmd + 4), 0xfe);
    qtest_writeb(qts, zx1_ide_port(cmd + 5), 0xff);
    qtest_writeb(qts, zx1_ide_port(cmd + 7), 0xa0);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 7)) & 0x89, ==, 0x08);
    qtest_writew(qts, zx1_ide_port(cmd), opcode);
    qtest_writew(qts, zx1_ide_port(cmd), 0);
    qtest_writew(qts, zx1_ide_port(cmd), alloc);
    for (i = 3; i < 6; i++) {
        qtest_writew(qts, zx1_ide_port(cmd), 0);
    }
    status = qtest_readb(qts, zx1_ide_port(cmd + 7));
    if (reply != NULL && (status & 0x08)) {
        for (i = 0; i < alloc; i += 2) {
            uint16_t w = qtest_readw(qts, zx1_ide_port(cmd));

            reply[i] = w;
            reply[i + 1] = w >> 8;
        }
        status = qtest_readb(qts, zx1_ide_port(cmd + 7));
    }
    return status;
}

/*
 * An empty optical drive at the primary master of zx1's IDE.  TEST UNIT
 * READY fails with NOT READY / MEDIUM NOT PRESENT; REQUEST SENSE reports
 * that once, and a second one reads NO SENSE, because sense data lives only
 * until it is retrieved or another command arrives (SFF-8020i 10.8.20).  The
 * EFI IDE driver of the HP rx2600 firmware fetches sense data until it gets
 * NO SENSE.  The condition itself stays: the next TEST UNIT READY fails the
 * same way.
 */
static void test_zx1_empty_optical_sense(void)
{
    QTestState *qts = qtest_initf("-machine zx1,ide=on -m 256M -S "
                                  "-drive if=ide,index=0,media=cdrom");
    uint8_t sense[18];
    uint8_t inquiry[36];

    ia64_zx1_route_io_ports(qts, -1);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_0,
                    ZX1_IDE_TEST_CMD | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_1,
                    ZX1_IDE_TEST_CTRL | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_COMMAND, PCI_COMMAND_IO);
    qtest_writeb(qts, zx1_ide_port(ZX1_IDE_TEST_CTRL + 2), 0x02);

    /* The power-on unit attention (10.6) comes first. */
    g_assert_cmphex(zx1_atapi_packet(qts, 0x00, 0, NULL) & 0x01, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(ZX1_IDE_TEST_CMD + 1)), ==,
                    0x60);
    g_assert_cmphex(zx1_atapi_packet(qts, 0x03, sizeof(sense), sense) & 0x01,
                    ==, 0x00);
    g_assert_cmphex(sense[2] & 0x0f, ==, 0x06);
    g_assert_cmphex(sense[12], ==, 0x29);

    g_assert_cmphex(zx1_atapi_packet(qts, 0x00, 0, NULL) & 0x01, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(ZX1_IDE_TEST_CMD + 1)), ==,
                    0x20);

    g_assert_cmphex(zx1_atapi_packet(qts, 0x03, sizeof(sense), sense) & 0x01,
                    ==, 0x00);
    g_assert_cmphex(sense[2] & 0x0f, ==, 0x02);
    g_assert_cmphex(sense[12], ==, 0x3a);

    g_assert_cmphex(zx1_atapi_packet(qts, 0x03, sizeof(sense), sense) & 0x01,
                    ==, 0x00);
    g_assert_cmphex(sense[2] & 0x0f, ==, 0x00);
    g_assert_cmphex(sense[12], ==, 0x00);

    g_assert_cmphex(zx1_atapi_packet(qts, 0x00, 0, NULL) & 0x01, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(ZX1_IDE_TEST_CMD + 1)), ==,
                    0x20);

    g_assert_cmphex(zx1_atapi_packet(qts, 0x12, sizeof(inquiry), inquiry) &
                    0x01, ==, 0x00);
    g_assert_cmphex(inquiry[0] & 0x1f, ==, 0x05);
    g_assert_cmphex(zx1_atapi_packet(qts, 0x03, sizeof(sense), sense) & 0x01,
                    ==, 0x00);
    g_assert_cmphex(sense[2] & 0x0f, ==, 0x00);
    qtest_quit(qts);
}

/*
 * SRST leaves device 0 selected (SFF-8020i 6.3).  The bay drive is alone on
 * the channel: with device 1 still selected, the host's wait for BSY reads
 * the absent device's 00h and can end before the reset has run.
 */
static void test_zx1_ide_srst_selects_device0(void)
{
    QTestState *qts = qtest_initf("-machine zx1,ide=on -m 256M -S "
                                  "-drive if=ide,index=0,media=cdrom");
    const uint64_t cmd = ZX1_IDE_TEST_CMD;
    const uint64_t ctrl = zx1_ide_port(ZX1_IDE_TEST_CTRL + 2);
    unsigned int i;

    ia64_zx1_route_io_ports(qts, -1);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_0,
                    cmd | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_1,
                    ZX1_IDE_TEST_CTRL | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_COMMAND, PCI_COMMAND_IO);
    qtest_writeb(qts, ctrl, 0x02);

    qtest_writeb(qts, zx1_ide_port(cmd + 6), 0xb0);
    g_assert_cmphex(qtest_readb(qts, ctrl), ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 5)), ==, 0xff);

    qtest_writeb(qts, ctrl, 0x06);
    qtest_writeb(qts, ctrl, 0x02);
    for (i = 0; i < 1000 && (qtest_readb(qts, ctrl) & 0x80); i++) {
        /* The reset runs from a bottom half between two qtest commands. */
    }
    g_assert_cmphex(qtest_readb(qts, ctrl) & 0x88, ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 6)) & 0x10, ==, 0);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 4)), ==, 0x14);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 5)), ==, 0xeb);
    qtest_quit(qts);
}

/*
 * MRDMODE's interrupt bits are write-1-to-clear at configuration 71h and at
 * bus-master offset 1 (PCI-649 6.8).
 */
static void test_zx1_ide_mrdmode_ack(void)
{
    QTestState *qts = qtest_initf("-machine zx1,ide=on -m 256M -S "
                                  "-drive if=ide,index=0,media=cdrom");
    const uint32_t bmdma = 0x1200;
    uint8_t mode;

    ia64_zx1_route_io_ports(qts, -1);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_0,
                    ZX1_IDE_TEST_CMD | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_1,
                    ZX1_IDE_TEST_CTRL | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_4,
                    bmdma | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_COMMAND, PCI_COMMAND_IO);

    /* TEST UNIT READY raises INTRQ; the alternate status leaves it. */
    qtest_writeb(qts, zx1_ide_port(ZX1_IDE_TEST_CMD + 6), 0xa0);
    qtest_writeb(qts, zx1_ide_port(ZX1_IDE_TEST_CMD + 7), 0xa1);
    mode = qtest_readb(qts, zx1_ide_port(bmdma + 1));
    g_assert_cmphex(mode & 0x0c, ==, 0x04);
    qtest_writeb(qts, zx1_ide_port(bmdma + 1), mode & ~0x0c);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bmdma + 1)), ==, mode);
    qtest_writeb(qts, zx1_ide_port(bmdma + 1), mode);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bmdma + 1)), ==,
                    mode & ~0x0c);
    qtest_quit(qts);
}

/* Waits for the end of BSY on zx1's primary channel; returns the status. */
static uint8_t zx1_ide_wait_bsy(QTestState *qts)
{
    uint8_t status = 0x80;
    int i;

    for (i = 0; i < 1000 && (status & 0x80); i++) {
        status = qtest_readb(qts, zx1_ide_port(ZX1_IDE_TEST_CTRL + 2));
    }
    return status;
}

/*
 * A PIO packet command with a byte count limit of 0 gets the limit from
 * IDENTIFY PACKET DEVICE word 125, if that is not 0 (ATA8-ACS 7.17.6.44).
 * Build 4033 reads 64 KB at a time and writes the low 16 bits of the length.
 */
static void test_zx1_atapi_zero_byte_count_limit(void)
{
    const uint64_t cmd = ZX1_IDE_TEST_CMD, bm = ZX1_IDE_TEST_CTRL + 0x18;
    static const uint16_t packet[6] = {
        0x0028, 0x0000, 0x0000, 0x0000, 0x0020, 0x0000    /* READ(10), 32 */
    };
    static const uint16_t burst[2] = { 0xf800, 0x0800 };
    QTestState *qts = qtest_initf("-machine zx1,ide=on -m 256M -S "
                                  "-drive if=ide,index=0,media=cdrom,"
                                  "driver=null-co,read-zeroes=on");
    uint16_t word125 = 0;
    uint8_t sense[18];
    unsigned int i, j;

    ia64_zx1_route_io_ports(qts, -1);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_0,
                    ZX1_IDE_TEST_CMD | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_1,
                    ZX1_IDE_TEST_CTRL | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_BASE_ADDRESS_4,
                    bm | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, IA64_ZX1_IDE_SLOT, 0, PCI_COMMAND, PCI_COMMAND_IO);

    /* The power-on unit attention. */
    zx1_atapi_packet(qts, 0x00, 0, NULL);
    zx1_atapi_packet(qts, 0x03, sizeof(sense), sense);
    g_assert_cmphex(zx1_atapi_packet(qts, 0x00, 0, NULL) & 0x01, ==, 0x00);

    qtest_writeb(qts, zx1_ide_port(cmd + 7), 0xa1);
    g_assert_cmphex(zx1_ide_wait_bsy(qts) & 0x09, ==, 0x08);
    for (i = 0; i < 256; i++) {
        uint16_t w = qtest_readw(qts, zx1_ide_port(cmd));

        if (i == 125) {
            word125 = w;
        }
    }
    g_assert_cmphex(word125, ==, burst[0]);

    qtest_writeb(qts, zx1_ide_port(cmd + 1), 0x00);
    qtest_writeb(qts, zx1_ide_port(cmd + 4), 0x00);
    qtest_writeb(qts, zx1_ide_port(cmd + 5), 0x00);
    qtest_writeb(qts, zx1_ide_port(cmd + 7), 0xa0);
    g_assert_cmphex(zx1_ide_wait_bsy(qts) & 0x09, ==, 0x08);
    qtest_readb(qts, zx1_ide_port(cmd + 7));
    qtest_writeb(qts, zx1_ide_port(bm + 2), 0x04);
    for (i = 0; i < ARRAY_SIZE(packet); i++) {
        qtest_writew(qts, zx1_ide_port(cmd), packet[i]);
    }
    for (i = 0; i <= ARRAY_SIZE(burst); i++) {
        bool data = i < ARRAY_SIZE(burst);

        g_assert_cmphex(zx1_ide_wait_bsy(qts) & 0x09, ==, data ? 0x08 : 0x00);
        g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 2)) & 0x04, ==,
                        0x04);
        qtest_readb(qts, zx1_ide_port(cmd + 7));
        qtest_writeb(qts, zx1_ide_port(bm + 2), 0x04);
        if (data) {
            g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 4)) |
                            qtest_readb(qts, zx1_ide_port(cmd + 5)) << 8, ==,
                            burst[i]);
            for (j = 0; j < burst[i]; j += 2) {
                qtest_readw(qts, zx1_ide_port(cmd));
            }
        }
    }
    qtest_quit(qts);
}

/* READ CAPACITY by DMA to the primary master; the bay has no disc. */
static void zx1_atapi_dma_read_capacity(QTestState *qts)
{
    const uint64_t cmd = ZX1_IDE_TEST_CMD;
    unsigned int i;

    qtest_writeb(qts, zx1_ide_port(cmd + 6), 0xa0);
    qtest_writeb(qts, zx1_ide_port(cmd + 1), 0x01);
    qtest_writeb(qts, zx1_ide_port(cmd + 4), 0x08);
    qtest_writeb(qts, zx1_ide_port(cmd + 5), 0x00);
    qtest_writeb(qts, zx1_ide_port(cmd + 7), 0xa0);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(ZX1_IDE_TEST_CTRL + 2)) &
                    0x89, ==, 0x08);
    qtest_writew(qts, zx1_ide_port(cmd), 0x0025);
    for (i = 1; i < 6; i++) {
        qtest_writew(qts, zx1_ide_port(cmd), 0);
    }
}

/*
 * A DMA packet waits for the bus master start, so even a command that fails
 * at once interrupts after the host has armed the bus master and cleared its
 * interrupt bit, as Windows' atapi.sys does; with no start the drive answers
 * after 10 ms.  An interrupt raised inside the packet write was lost to that
 * clear, and the CMD649's native channel held its line with no driver
 * claiming it (checked Server 2003 froze 600 s after boot).
 */
static void test_zx1_atapi_interrupt_after_bm_arm(void)
{
    QTestState *qts = qtest_initf("-machine zx1,ide=on -m 256M "
                                  "-drive if=ide,index=0,media=cdrom");
    const uint8_t dev = IA64_ZX1_IDE_SLOT;
    const uint64_t altstatus = zx1_ide_port(ZX1_IDE_TEST_CTRL + 2);
    const uint32_t bm = 0x1110;

    ia64_zx1_route_io_ports(qts, -1);
    ia64_cfg_writel(qts, 0, dev, 0, PCI_BASE_ADDRESS_0,
                    ZX1_IDE_TEST_CMD | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, dev, 0, PCI_BASE_ADDRESS_1,
                    ZX1_IDE_TEST_CTRL | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, dev, 0, PCI_BASE_ADDRESS_4,
                    bm | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, dev, 0, PCI_COMMAND,
                    PCI_COMMAND_IO | PCI_COMMAND_MASTER);
    qtest_writeb(qts, altstatus, 0x00);

    zx1_atapi_dma_read_capacity(qts);
    g_assert_cmphex(qtest_readb(qts, altstatus) & 0x80, ==, 0x80);
    qtest_writeb(qts, zx1_ide_port(bm + 2), 0x06);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 1)) & 0x04, ==, 0);
    qtest_writeb(qts, zx1_ide_port(bm), 0x09);
    g_assert_cmphex(qtest_readb(qts, altstatus) & 0x81, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 2)) & 0x04, ==, 0x04);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 1)) & 0x04, ==, 0x04);
    /* The Status read takes INTRQ away again. */
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(ZX1_IDE_TEST_CMD + 7)) &
                    0x01, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 1)) & 0x04, ==, 0);

    qtest_writeb(qts, zx1_ide_port(bm), 0x00);
    qtest_writeb(qts, zx1_ide_port(bm + 2), 0x06);
    zx1_atapi_dma_read_capacity(qts);
    qtest_clock_step(qts, 9 * 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, altstatus) & 0x80, ==, 0x80);
    qtest_clock_step(qts, 1000 * 1000);
    g_assert_cmphex(qtest_readb(qts, altstatus) & 0x81, ==, 0x01);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 1)) & 0x04, ==, 0x04);
    qtest_quit(qts);
}

/* MODE SELECT(10) takes its list by DMA too, and a short one fails. */
static void test_zx1_atapi_mode_select_dma(void)
{
    QTestState *qts = qtest_initf("-machine zx1,ide=on -m 256M "
                                  "-drive if=ide,index=0,media=cdrom");
    static const uint8_t list[16] = { 0, 0, 0, 0, 0, 0, 0, 0,
                                      0x01, 0x06, 0x20, 0x07 };
    static const uint8_t packet[12] = { 0x55, 0x10, 0, 0, 0, 0, 0, 0, 16 };
    const uint8_t dev = IA64_ZX1_IDE_SLOT;
    const uint64_t cmd = ZX1_IDE_TEST_CMD;
    const uint64_t altstatus = zx1_ide_port(ZX1_IDE_TEST_CTRL + 2);
    const uint32_t bm = 0x1110, prdt = 0x100000, buffer = 0x101000;
    uint8_t reply[18];
    int pass, i;

    ia64_zx1_route_io_ports(qts, -1);
    ia64_cfg_writel(qts, 0, dev, 0, PCI_BASE_ADDRESS_0,
                    ZX1_IDE_TEST_CMD | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, dev, 0, PCI_BASE_ADDRESS_1,
                    ZX1_IDE_TEST_CTRL | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writel(qts, 0, dev, 0, PCI_BASE_ADDRESS_4,
                    bm | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, dev, 0, PCI_COMMAND,
                    PCI_COMMAND_IO | PCI_COMMAND_MASTER);
    qtest_memwrite(qts, buffer, list, sizeof(list));
    qtest_writel(qts, prdt, buffer);

    /* The power-on unit attention */
    g_assert_cmphex(zx1_atapi_packet(qts, 0x03, sizeof(reply), reply) & 0x01,
                    ==, 0);

    for (pass = 0; pass < 2; pass++) {
        /* A table of 8 bytes, then one of 16 */
        qtest_writel(qts, prdt + 4, 0x80000000 | (pass ? 16 : 8));
        qtest_writel(qts, zx1_ide_port(bm + 4), prdt);
        qtest_writeb(qts, zx1_ide_port(cmd + 6), 0xa0);
        qtest_writeb(qts, zx1_ide_port(cmd + 1), 0x01);
        qtest_writeb(qts, zx1_ide_port(cmd + 7), 0xa0);
        for (i = 0; i < 12; i += 2) {
            qtest_writew(qts, zx1_ide_port(cmd), lduw_le_p(packet + i));
        }
        qtest_writeb(qts, zx1_ide_port(bm + 2), 0x06);
        qtest_writeb(qts, zx1_ide_port(bm), 0x01);
        for (i = 0; i < 1000 && (qtest_readb(qts, altstatus) & 0x88); i++) {
            qtest_clock_step(qts, 1000);
        }
        g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 7)) & 0x89, ==,
                        pass ? 0x00 : 0x01);
        qtest_writeb(qts, zx1_ide_port(bm), 0x00);

        /* MODE SENSE(10) of page 01h: opcode, page and length */
        qtest_writeb(qts, zx1_ide_port(cmd + 1), 0x00);
        qtest_writeb(qts, zx1_ide_port(cmd + 4), 0xfe);
        qtest_writeb(qts, zx1_ide_port(cmd + 5), 0xff);
        qtest_writeb(qts, zx1_ide_port(cmd + 7), 0xa0);
        for (i = 0; i < 6; i++) {
            qtest_writew(qts, zx1_ide_port(cmd),
                         i == 0 ? 0x005a : i == 1 ? 0x0001 : i == 4 ? 16 : 0);
        }
        for (i = 0; i < 16; i += 2) {
            stw_le_p(reply + i, qtest_readw(qts, zx1_ide_port(cmd)));
        }
        g_assert_cmphex(qtest_readb(qts, zx1_ide_port(cmd + 7)) & 0x89, ==, 0);
        g_assert_cmphex(reply[8], ==, 0x01);
        g_assert_cmphex(reply[10], ==, pass ? 0x20 : 0x00);
        g_assert_cmphex(reply[11], ==, pass ? 0x07 : 0x05);
    }
    qtest_quit(qts);
}

/*
 * The zx1 board CMD649 as the PCI-649 Product Specification (Rev. 1.2,
 * chapter 6) and the rx2600 (capture 2026-10-04, 00:02.0) give it: subsystem
 * 1095:0649 with its shadow at 8Ch, the power management capability at 60h,
 * writable timing registers, and the bus master registers of Base Address #4
 * at 70h-7Fh too.
 */
static void test_zx1_cmd649_registers(void)
{
    QTestState *qts = qtest_initf("-machine zx1 -m 256M -S");
    const uint8_t dev = IA64_ZX1_IDE_SLOT;
    const uint32_t bm = 0x1110;

    ia64_zx1_route_io_ports(qts, -1);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, PCI_SUBSYSTEM_VENDOR_ID),
                    ==, 0x06491095);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x8c), ==, 0x06491095);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, dev, 0, PCI_STATUS) & 0x0290, ==,
                    0x0290);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, dev, 0, PCI_CAPABILITY_LIST), ==,
                    0x60);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x60), ==, 0x06220001);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x64), ==, 0xf0006000);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, dev, 0, PCI_MIN_GNT), ==, 0x0402);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, dev, 0, 0x4f), ==, 0x02);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x50), ==, 0x8000ec40);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x54), ==, 0x8c008000);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x58), ==, 0x00004000);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x70), ==, 0xf0000000);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x78), ==, 0xf0008000);

    ia64_cfg_writeb(qts, 0, dev, 0, PCI_CACHE_LINE_SIZE, 0x20);
    ia64_cfg_writeb(qts, 0, dev, 0, PCI_LATENCY_TIMER, 0x40);
    ia64_cfg_writel(qts, 0, dev, 0, 0x40, 0xffffffff);
    ia64_cfg_writel(qts, 0, dev, 0, 0x80, 0xffffffff);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, dev, 0, PCI_CACHE_LINE_SIZE), ==,
                    0x4000);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x40), ==, 0);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x80), ==, 0);

    /* The values Linux leaves on the rx2600, each through its write mask. */
    ia64_cfg_writel(qts, 0, dev, 0, 0x50, 0x40a9e4ff);
    ia64_cfg_writel(qts, 0, dev, 0, 0x54, 0x4c3f403f);
    ia64_cfg_writel(qts, 0, dev, 0, 0x58, 0x3fff003f);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x50), ==, 0x40a9e440);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x54), ==, 0x4c3f403f);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x58), ==, 0x3f00003f);

    /* 2Ch-2Fh take writes only with SUBCONF bit 0; 8Ch-8Fh always. */
    ia64_cfg_writel(qts, 0, dev, 0, PCI_SUBSYSTEM_VENDOR_ID, 0x1234103c);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, PCI_SUBSYSTEM_VENDOR_ID),
                    ==, 0x06491095);
    ia64_cfg_writel(qts, 0, dev, 0, 0x8c, 0x1234103c);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, PCI_SUBSYSTEM_VENDOR_ID),
                    ==, 0x1234103c);
    ia64_cfg_writeb(qts, 0, dev, 0, 0x4f, 0x01);
    ia64_cfg_writel(qts, 0, dev, 0, PCI_SUBSYSTEM_VENDOR_ID, 0x06491095);
    g_assert_cmphex(ia64_cfg_readl(qts, 0, dev, 0, 0x8c), ==, 0x06491095);

    /* 70h-7Fh and Base Address #4 are one register file. */
    ia64_cfg_writel(qts, 0, dev, 0, PCI_BASE_ADDRESS_4,
                    bm | PCI_BASE_ADDRESS_SPACE_IO);
    ia64_cfg_writew(qts, 0, dev, 0, PCI_COMMAND, PCI_COMMAND_IO);
    ia64_cfg_writel(qts, 0, dev, 0, 0x74, 0x400a4003);
    g_assert_cmphex(qtest_readl(qts, zx1_ide_port(bm + 4)), ==, 0x400a4000);
    ia64_cfg_writeb(qts, 0, dev, 0, 0x73, 0xd1);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 3)), ==, 0xd1);
    qtest_writeb(qts, zx1_ide_port(bm), 0x08);
    qtest_writeb(qts, zx1_ide_port(bm + 2), 0x20);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, dev, 0, 0x70) & 0x00ff, ==, 0x08);
    g_assert_cmphex(ia64_cfg_readb(qts, 0, dev, 0, 0x72), ==, 0x20);
    g_assert_cmphex(qtest_readb(qts, zx1_ide_port(bm + 9)), ==, 0x80);
    qtest_quit(qts);
}

/*
 * IDETIM bit 15, the channel's IDE Decode Enable (SSDM 12.2.10).  It resets
 * clear, and while it is clear the channel's ATA command and control blocks
 * are not decoded here at all -- the access falls through to LPC, which on
 * this board answers nothing.  Firmware sets it, and an operating system
 * reads it back to decide whether the channel is there, so a model that
 * decoded the ports regardless would tell the two different stories: Windows'
 * PIIX miniport reports the channel disabled straight from this bit and never
 * touches a port, which is how a guest ends up with no boot device at all.
 *
 * With the block decoded and no drive on the channel the status register
 * reads zero; undecoded it is open bus, so the two are easy to tell apart.
 */
#define IA64_IFB_IDE_PRIMARY_STATUS     0x1f7
#define IA64_IFB_IDE_SECONDARY_STATUS   0x177

static void test_460gx_ide_decode_enable(void)
{
    const uint64_t primary = IA64_LEGACY_IO_BASE +
        ia64_sparse_io_offset(IA64_IFB_IDE_PRIMARY_STATUS);
    const uint64_t secondary = IA64_LEGACY_IO_BASE +
        ia64_sparse_io_offset(IA64_IFB_IDE_SECONDARY_STATUS);
    QTestState *qts = ia64_vpc_start("");
    QGenericPCIBus gbus;
    QPCIDevice *dev;
    uint16_t cmd;

    ia64_qpci_init(&gbus, qts);
    dev = qpci_device_find(&gbus.bus,
                           QPCI_DEVFN(IA64_460GX_IFB_SLOT,
                                      IA64_460GX_IFB_IDE_FUNCTION));
    g_assert_nonnull(dev);

    g_assert_cmphex(qtest_readb(qts, primary), ==, 0xff);
    g_assert_cmphex(qtest_readb(qts, secondary), ==, 0xff);

    /* Each channel's decode follows its own register. */
    qpci_config_writew(dev, INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x8000);
    g_assert_cmphex(qtest_readb(qts, primary), ==, 0x00);
    g_assert_cmphex(qtest_readb(qts, secondary), ==, 0xff);

    qpci_config_writew(dev, INTEL_82468GX_IFB_IDETIM_SECONDARY, 0x8000);
    g_assert_cmphex(qtest_readb(qts, secondary), ==, 0x00);

    /* Clearing it takes the block back off the bus. */
    qpci_config_writew(dev, INTEL_82468GX_IFB_IDETIM_PRIMARY, 0x0000);
    g_assert_cmphex(qtest_readb(qts, primary), ==, 0xff);
    g_assert_cmphex(qtest_readb(qts, secondary), ==, 0x00);

    /* IOSE enables the legacy ports too (SSDM 12.2.3). */
    cmd = qpci_config_readw(dev, PCI_COMMAND);
    qpci_config_writew(dev, PCI_COMMAND, cmd & ~PCI_COMMAND_IO);
    g_assert_cmphex(qtest_readb(qts, secondary), ==, 0xff);
    qpci_config_writew(dev, PCI_COMMAND, cmd);
    g_assert_cmphex(qtest_readb(qts, secondary), ==, 0x00);

    /* The timing fields are writable and do not move the decode. */
    qpci_config_writew(dev, INTEL_82468GX_IFB_IDETIM_SECONDARY, 0xe371);
    g_assert_cmphex(qpci_config_readw(dev,
                                      INTEL_82468GX_IFB_IDETIM_SECONDARY),
                    ==, 0xe371);
    g_assert_cmphex(qtest_readb(qts, secondary), ==, 0x00);

    g_free(dev);
    qtest_quit(qts);
}

/*
 * USBCMD's GRESET and HCRESET reset the host controller, not its PCI
 * function (SSDM 13.3.1): software polls HCRESET until the controller clears
 * it, and clears GRESET itself after 10 ms, both through the I/O space that
 * PCICMD IOSE keeps decoded (13.2.3).  Linux 2.6.8's uhci-hcd reads PCICMD
 * for bus mastering right after its GRESET; a cleared IOSE there leaves the
 * controller undecoded, and its registers read all ones.
 */
#define IA64_IFB_USB_IO_BASE    0xc120
#define IA64_UHCI_USBCMD        0x00
#define IA64_UHCI_PORTSC1       0x10
#define IA64_UHCI_CMD_HCRESET   0x0002
#define IA64_UHCI_CMD_GRESET    0x0004
#define IA64_UHCI_LEGSUP        0xc0

static void uhci_outw(QTestState *qts, uint16_t reg, uint16_t value)
{
    qtest_writew(qts, IA64_LEGACY_IO_BASE +
                 ia64_sparse_io_offset(IA64_IFB_USB_IO_BASE + reg), value);
}

static uint16_t uhci_inw(QTestState *qts, uint16_t reg)
{
    return qtest_readw(qts, IA64_LEGACY_IO_BASE +
                       ia64_sparse_io_offset(IA64_IFB_USB_IO_BASE + reg));
}

static void test_460gx_uhci_reset_keeps_pci_config(void)
{
    static const uint16_t resets[] = {
        IA64_UHCI_CMD_GRESET, IA64_UHCI_CMD_HCRESET,
    };
    QTestState *qts = ia64_vpc_start("");
    QGenericPCIBus gbus;
    QPCIDevice *dev;
    uint16_t cmd;
    unsigned int i;

    ia64_qpci_init(&gbus, qts);
    dev = qpci_device_find(&gbus.bus,
                           QPCI_DEVFN(IA64_460GX_IFB_SLOT,
                                      IA64_460GX_IFB_USB_FUNCTION));
    g_assert_nonnull(dev);
    cmd = qpci_config_readw(dev, PCI_COMMAND);
    g_assert_cmphex(cmd & PCI_COMMAND_IO, ==, PCI_COMMAND_IO);

    for (i = 0; i < ARRAY_SIZE(resets); i++) {
        qpci_config_writew(dev, IA64_UHCI_LEGSUP, 0x0000);
        uhci_outw(qts, IA64_UHCI_USBCMD, resets[i]);
        if (resets[i] == IA64_UHCI_CMD_GRESET) {
            uhci_outw(qts, IA64_UHCI_USBCMD, 0);
        }
        g_assert_cmphex(qpci_config_readw(dev, PCI_COMMAND), ==, cmd);
        g_assert_cmphex(qpci_config_readl(dev, PCI_BASE_ADDRESS_4), ==,
                        IA64_IFB_USB_IO_BASE | PCI_BASE_ADDRESS_SPACE_IO);
        g_assert_cmphex(qpci_config_readw(dev, IA64_UHCI_LEGSUP), ==, 0x0000);
        /* PORTSC bit 7 is reserved and reads 1. */
        g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==, 0x0000);
        g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1) & 0x0080, ==, 0x0080);
    }

    g_free(dev);
    qtest_quit(qts);
}

/*
 * PORTSC bit 11 is R/WC and bit 10 RO, and no over-current comes; bits 15:13
 * are reserved (SSDM 13.3.7).  Writing 1s must not set any of them.
 */
static void test_460gx_uhci_portsc_reserved(void)
{
    QTestState *qts = ia64_vpc_start("");

    uhci_outw(qts, IA64_UHCI_PORTSC1, 0xec00);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1) & 0xec00, ==, 0);
    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x1000);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1) & 0xfc00, ==, 0x1000);
    qtest_quit(qts);
}

/*
 * Legacy Support bit 12 shows the controller's interrupt and bit 13 passes
 * it to PIRQD (SSDM 13.2.16).  An invalid TD, all zeroes, raises it.
 */
#define IA64_UHCI_USBSTS        0x02
#define IA64_UHCI_USBINTR       0x04
#define IA64_UHCI_FRNUM         0x06
#define IA64_UHCI_FLBASEADD     0x08
#define IA64_UHCI_CMD_RS        0x0001
#define IA64_UHCI_CMD_EGSM      0x0008
#define IA64_UHCI_PORTSC_RD     0x0040
#define IA64_UHCI_LEGSUP_IRQS   0x1000
#define IA64_UHCI_LEGSUP_PIRQD  0x2000

static void test_460gx_uhci_legacy_irq(void)
{
    const uint8_t slot = IA64_460GX_IFB_SLOT;
    const uint8_t fn = IA64_460GX_IFB_USB_FUNCTION;
    QTestState *qts = ia64_sdv_start("-machine 460gx -m 256M");

    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, fn, IA64_UHCI_LEGSUP), ==,
                    IA64_UHCI_LEGSUP_PIRQD);
    ia64_cfg_writew(qts, 0, slot, fn, PCI_COMMAND,
                    PCI_COMMAND_IO | PCI_COMMAND_MASTER);
    qtest_writel(qts, 0x00100000, 0x00100010);
    qtest_writel(qts, 0x00100014, 0x00800000);
    uhci_outw(qts, IA64_UHCI_FLBASEADD + 2, 0x0010);
    uhci_outw(qts, IA64_UHCI_USBCMD, IA64_UHCI_CMD_RS);
    qtest_clock_step(qts, 2 * 1000 * 1000);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, fn, IA64_UHCI_LEGSUP), ==,
                    IA64_UHCI_LEGSUP_PIRQD | IA64_UHCI_LEGSUP_IRQS);
    g_assert_true(ia64_sapic_input(qts, IA64_IOSAPIC_BASE, 47));
    ia64_cfg_writew(qts, 0, slot, fn, IA64_UHCI_LEGSUP, 0);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, fn, IA64_UHCI_LEGSUP), ==,
                    IA64_UHCI_LEGSUP_IRQS);
    g_assert_false(ia64_sapic_input(qts, IA64_IOSAPIC_BASE, 47));
    uhci_outw(qts, IA64_UHCI_USBSTS, 0x003f);
    g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, fn, IA64_UHCI_LEGSUP), ==, 0);

    /* HCRESET puts FRNUM back to 0 (13.3.4). */
    uhci_outw(qts, IA64_UHCI_USBCMD, IA64_UHCI_CMD_HCRESET);
    uhci_outw(qts, IA64_UHCI_FRNUM, 0x0123);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 0x0123);
    uhci_outw(qts, IA64_UHCI_USBCMD, IA64_UHCI_CMD_HCRESET);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 0);
    qtest_quit(qts);
}

/*
 * The 82468GX's UHCI controller against the UHCI Design Guide 1.1 and the
 * 460GX SSDM, chapter 13: a schedule in memory, with a frame list whose
 * entries are all equal.
 */
#define UHCI_T_FRAMES           0x00100000
#define UHCI_T_QH(n)            (0x00102000 + (n) * 0x10)
#define UHCI_T_TD(n)            (0x00103000 + (n) * 0x20)
#define UHCI_T_BUF(n)           (0x00104000 + (n) * 0x1000)
#define UHCI_T_NOWHERE          0x40000000
#define UHCI_LINK_T             0x1
#define UHCI_LINK_Q             0x2
#define UHCI_LINK_VF            0x4
#define UHCI_TD_SPD             (1u << 29)
#define UHCI_TD_CERR(n)         ((uint32_t)(n) << 27)
#define UHCI_TD_LS              (1u << 26)
#define UHCI_TD_ISO             (1u << 25)
#define UHCI_TD_IOC             (1u << 24)
#define UHCI_TD_ACTIVE          (1u << 23)
#define UHCI_TD_STALLED         (1u << 22)
#define UHCI_TD_NAK             (1u << 19)
#define UHCI_TD_TIMEOUT         (1u << 18)
#define UHCI_PID_IN             0x69
#define UHCI_PID_OUT            0xe1
#define UHCI_PID_SETUP          0x2d
#define UHCI_TOKEN(pid, addr, ep, len) \
    ((((uint32_t)(len) - 1) << 21) | ((ep) << 15) | ((addr) << 8) | (pid))
#define IA64_UHCI_SOFMOD        0x0c
#define IA64_UHCI_PORTSC2       0x12
#define IA64_UHCI_CMD_FGR       0x0010
#define IA64_UHCI_STS_INT       0x0001
#define IA64_UHCI_STS_ERR       0x0002
#define IA64_UHCI_STS_RD        0x0004
#define IA64_UHCI_STS_HSE       0x0008
#define IA64_UHCI_STS_HCPE      0x0010
#define IA64_UHCI_STS_HALTED    0x0020
#define IA64_UHCI_PORTSC_EN     0x0004
#define IA64_UHCI_PORTSC_PR     0x0200
#define IA64_UHCI_PORTSC_SUSP   0x1000
#define UHCI_FRAME_NS           (1000 * 1000)

static void uhci_t_td(QTestState *qts, unsigned int n, uint32_t link,
                      uint32_t ctrl, uint32_t token, uint32_t buffer)
{
    qtest_writel(qts, UHCI_T_TD(n), link);
    qtest_writel(qts, UHCI_T_TD(n) + 4, ctrl);
    qtest_writel(qts, UHCI_T_TD(n) + 8, token);
    qtest_writel(qts, UHCI_T_TD(n) + 12, buffer);
}

static uint32_t uhci_t_ctrl(QTestState *qts, unsigned int n)
{
    return qtest_readl(qts, UHCI_T_TD(n) + 4);
}

static void uhci_t_qh(QTestState *qts, unsigned int n, uint32_t link,
                      uint32_t element)
{
    qtest_writel(qts, UHCI_T_QH(n), link);
    qtest_writel(qts, UHCI_T_QH(n) + 4, element);
}

static void uhci_t_frames(QTestState *qts, uint32_t link)
{
    unsigned int i;

    for (i = 0; i < 1024; i++) {
        qtest_writel(qts, UHCI_T_FRAMES + i * 4, link);
    }
}

static void uhci_t_run(QTestState *qts, uint32_t link)
{
    uhci_t_frames(qts, link);
    uhci_outw(qts, IA64_UHCI_FLBASEADD, UHCI_T_FRAMES & 0xffff);
    uhci_outw(qts, IA64_UHCI_FLBASEADD + 2, UHCI_T_FRAMES >> 16);
    uhci_outw(qts, IA64_UHCI_FRNUM, 0);
    uhci_outw(qts, IA64_UHCI_USBCMD, IA64_UHCI_CMD_RS);
}

static void uhci_t_stop(QTestState *qts)
{
    uhci_outw(qts, IA64_UHCI_USBCMD, 0);
    uhci_outw(qts, IA64_UHCI_USBSTS, 0x003f);
}

static QTestState *uhci_t_start(const char *args)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -m 256M %s", args);
    uint16_t cmd = ia64_cfg_readw(qts, 0, IA64_460GX_IFB_SLOT,
                                  IA64_460GX_IFB_USB_FUNCTION, PCI_COMMAND);

    ia64_cfg_writew(qts, 0, IA64_460GX_IFB_SLOT, IA64_460GX_IFB_USB_FUNCTION,
                    PCI_COMMAND, cmd | PCI_COMMAND_IO | PCI_COMMAND_MASTER);
    uhci_outw(qts, IA64_UHCI_USBCMD, IA64_UHCI_CMD_HCRESET);
    return qts;
}

/* A control transfer; the status word of the last TD that was executed. */
static uint32_t uhci_t_control(QTestState *qts, uint8_t addr,
                               uint8_t type, uint8_t request, uint16_t value,
                               uint16_t len, uint32_t buffer)
{
    const uint32_t ctrl = UHCI_TD_CERR(3) | UHCI_TD_ACTIVE;
    unsigned int td = 1;

    qtest_writel(qts, UHCI_T_BUF(7), type | request << 8 |
                                     (uint32_t)value << 16);
    qtest_writel(qts, UHCI_T_BUF(7) + 4, (uint32_t)len << 16);
    uhci_t_td(qts, 32, UHCI_T_TD(33) | UHCI_LINK_VF, ctrl,
              UHCI_TOKEN(UHCI_PID_SETUP, addr, 0, 8), UHCI_T_BUF(7));
    if (len) {
        uhci_t_td(qts, 33, UHCI_T_TD(34) | UHCI_LINK_VF, ctrl,
                  UHCI_TOKEN(UHCI_PID_IN, addr, 0, len), buffer);
        td++;
    }
    uhci_t_td(qts, 32 + td, UHCI_LINK_T, ctrl | UHCI_TD_IOC,
              UHCI_TOKEN(len ? UHCI_PID_OUT : UHCI_PID_IN, addr, 0, 0), 0);
    uhci_t_qh(qts, 15, UHCI_LINK_T, UHCI_T_TD(32));
    uhci_t_run(qts, UHCI_T_QH(15) | UHCI_LINK_Q);
    qtest_clock_step(qts, 4 * UHCI_FRAME_NS);
    uhci_t_stop(qts);
    while (td && (uhci_t_ctrl(qts, 32 + td) & UHCI_TD_ACTIVE)) {
        td--;
    }
    return uhci_t_ctrl(qts, 32 + td);
}

static uint16_t uhci_t_legsup(QTestState *qts)
{
    return ia64_cfg_readw(qts, 0, IA64_460GX_IFB_SLOT,
                          IA64_460GX_IFB_USB_FUNCTION, IA64_UHCI_LEGSUP);
}

/*
 * A TD that is not active still gives its IOC interrupt at the end of the
 * frame (UHCI 1.1, 3.2.2), here once around the frame list.
 */
static void test_460gx_uhci_ioc(void)
{
    QTestState *qts = uhci_t_start("");

    uhci_t_td(qts, 0, UHCI_LINK_T, UHCI_TD_IOC,
              UHCI_TOKEN(UHCI_PID_IN, 0, 0, 0), 0);
    uhci_t_run(qts, UHCI_LINK_T);
    qtest_writel(qts, UHCI_T_FRAMES, UHCI_T_TD(0));
    uhci_outw(qts, IA64_UHCI_USBINTR, 0x0004);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, 0);
    qtest_clock_step(qts, UHCI_FRAME_NS + 100);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, IA64_UHCI_STS_INT);
    g_assert_cmphex(uhci_t_legsup(qts), ==,
                    IA64_UHCI_LEGSUP_PIRQD | IA64_UHCI_LEGSUP_IRQS);
    g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, UHCI_TD_IOC);
    uhci_outw(qts, IA64_UHCI_USBSTS, IA64_UHCI_STS_INT);
    qtest_clock_step(qts, 1022LL * UHCI_FRAME_NS);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, 0);
    qtest_clock_step(qts, 2LL * UHCI_FRAME_NS);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, IA64_UHCI_STS_INT);
    qtest_quit(qts);
}

/* The bridge has no name of its own below /machine/unattached. */
static char *uhci_t_ifb_path(QTestState *qts)
{
    g_autoptr(QDict) response = NULL;
    QListEntry *entry;

    response = qtest_qmp(qts, "{'execute':'qom-list','arguments':"
                              " {'path':'/machine/unattached'}}");
    QLIST_FOREACH_ENTRY(qdict_get_qlist(response, "return"), entry) {
        QDict *child = qobject_to(QDict, qlist_entry_obj(entry));

        if (g_str_equal(qdict_get_str(child, "type"),
                        "child<intel-82468gx-ifb>")) {
            return g_strdup_printf("/machine/unattached/%s",
                                   qdict_get_str(child, "name"));
        }
    }
    g_assert_not_reached();
}

/*
 * LEGSUP sends the controller's interrupt to SMI# in place of PIRQD, and
 * GLBSTS shows it as long as the controller has it (SSDM 11.2.8.2, 13.2.16).
 */
static void test_460gx_uhci_smi(void)
{
    QTestState *qts = uhci_t_start("");
    g_autofree char *ifb = uhci_t_ifb_path(qts);
    const uint8_t slot = IA64_460GX_IFB_SLOT;
    const uint8_t fn = IA64_460GX_IFB_USB_FUNCTION;

    ia64_460gx_acpi_init(qts);
    qtest_irq_intercept_out_named(qts, ifb, "smi");
    ia64_cfg_writew(qts, 0, slot, fn, IA64_UHCI_LEGSUP, 0x0010);
    uhci_t_td(qts, 0, UHCI_LINK_T, UHCI_TD_IOC,
              UHCI_TOKEN(UHCI_PID_IN, 0, 0, 0), 0);
    uhci_t_run(qts, UHCI_LINK_T);
    qtest_writel(qts, UHCI_T_FRAMES, UHCI_T_TD(0));
    uhci_outw(qts, IA64_UHCI_USBINTR, 0x0004);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBSTS)), ==, 0);
    qtest_clock_step(qts, 2 * UHCI_FRAME_NS);
    g_assert_cmphex(uhci_t_legsup(qts), ==, 0x0010 | IA64_UHCI_LEGSUP_IRQS);
    g_assert_false(ia64_sapic_input(qts, IA64_IOSAPIC_BASE, 47));

    /* Without SMI_EN the cause is in GLBSTS only. */
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBSTS)), ==, 2);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_writew(qts, realfw_port(IA64_IFB_GLBCTL), 0x0009);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_writew(qts, realfw_port(IA64_IFB_GLBSTS), 0xffff);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBSTS)), ==, 2);
    uhci_outw(qts, IA64_UHCI_USBSTS, IA64_UHCI_STS_INT);
    g_assert_cmphex(qtest_readw(qts, realfw_port(IA64_IFB_GLBSTS)), ==, 0);
    qtest_quit(qts);
}

/*
 * No answer: C_ERR counts down once in a frame and stops the TD at 0; a C_ERR
 * of 0 is no limit, and an isochronous TD has one try (3.2.2, 4.1.1).
 */
static void test_460gx_uhci_error_counter(void)
{
    const uint32_t timeout = UHCI_TD_ACTIVE | UHCI_TD_TIMEOUT | 0x7ff;
    const uint32_t in = UHCI_TOKEN(UHCI_PID_IN, 5, 1, 8);
    const uint32_t in0 = UHCI_TOKEN(UHCI_PID_IN, 0, 0, 8);
    const uint32_t dead = UHCI_TD_STALLED | UHCI_TD_TIMEOUT | 0x7ff;
    QTestState *qts = uhci_t_start("-device usb-kbd,bus=usb-bus.0");

    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_EN);
    uhci_t_td(qts, 0, UHCI_T_TD(1), UHCI_TD_CERR(3) | UHCI_TD_ACTIVE, in,
              UHCI_T_BUF(0));
    uhci_t_td(qts, 1, UHCI_T_TD(2), UHCI_TD_ACTIVE, in, UHCI_T_BUF(0));
    uhci_t_td(qts, 2, UHCI_T_TD(3), UHCI_TD_ISO | UHCI_TD_ACTIVE, in,
              UHCI_T_BUF(0));
    /* The device at address 0 does not know a low-speed token... */
    uhci_t_td(qts, 3, UHCI_T_TD(4),
              UHCI_TD_CERR(1) | UHCI_TD_LS | UHCI_TD_ACTIVE, in0,
              UHCI_T_BUF(0));
    /* ...nor a SETUP for its interrupt endpoint. */
    uhci_t_td(qts, 4, UHCI_LINK_T, UHCI_TD_CERR(1) | UHCI_TD_ACTIVE,
              UHCI_TOKEN(UHCI_PID_SETUP, 0, 1, 8), UHCI_T_BUF(0));

    uhci_t_run(qts, UHCI_T_TD(0));
    qtest_clock_step(qts, UHCI_FRAME_NS + 100);
    g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, UHCI_TD_CERR(2) | timeout);
    g_assert_cmphex(uhci_t_ctrl(qts, 1), ==, timeout);
    g_assert_cmphex(uhci_t_ctrl(qts, 2), ==,
                    UHCI_TD_ISO | UHCI_TD_TIMEOUT | 0x7ff);
    g_assert_cmphex(uhci_t_ctrl(qts, 3), ==, UHCI_TD_LS | dead);
    g_assert_cmphex(uhci_t_ctrl(qts, 4), ==, dead);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, IA64_UHCI_STS_ERR);
    uhci_outw(qts, IA64_UHCI_USBSTS, IA64_UHCI_STS_ERR);
    qtest_clock_step(qts, UHCI_FRAME_NS);
    g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, UHCI_TD_CERR(1) | timeout);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, 0);
    qtest_clock_step(qts, UHCI_FRAME_NS);
    g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, dead);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, IA64_UHCI_STS_ERR);
    qtest_clock_step(qts, 5 * UHCI_FRAME_NS);
    g_assert_cmphex(uhci_t_ctrl(qts, 1), ==, timeout);
    qtest_quit(qts);
}

/*
 * An invalid TD and a failed bus cycle halt the controller with an interrupt
 * that USBINTR cannot mask (4.2.2, 4.2.3).  Without bus mastering the frame
 * counter runs, but there is no memory access.
 */
static void test_460gx_uhci_fatal_errors(void)
{
    const uint8_t slot = IA64_460GX_IFB_SLOT;
    const uint8_t fn = IA64_460GX_IFB_USB_FUNCTION;
    const uint32_t active = UHCI_TD_CERR(3) | UHCI_TD_ACTIVE;
    static const uint32_t tokens[] = {
        UHCI_TOKEN(0x00, 5, 1, 8),
        UHCI_TOKEN(0xc3, 5, 1, 8),
        UHCI_TOKEN(UHCI_PID_IN, 5, 1, 0x501),
        UHCI_TOKEN(UHCI_PID_OUT, 5, 1, 0x7ff),
    };
    static const uint32_t nowhere[] = {
        UHCI_T_NOWHERE, UHCI_T_NOWHERE | UHCI_LINK_Q, UHCI_T_TD(1),
    };
    QTestState *qts = uhci_t_start("-device usb-kbd,bus=usb-bus.0");
    unsigned int i;

    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_EN);
    for (i = 0; i < ARRAY_SIZE(tokens); i++) {
        uhci_t_td(qts, 0, UHCI_LINK_T, active, tokens[i], UHCI_T_BUF(0));
        uhci_t_run(qts, UHCI_T_TD(0));
        qtest_clock_step(qts, 3 * UHCI_FRAME_NS);
        g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==,
                        IA64_UHCI_STS_HCPE | IA64_UHCI_STS_HALTED);
        g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==, 0);
        g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 0);
        g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, active);
        g_assert_cmphex(uhci_t_legsup(qts) & IA64_UHCI_LEGSUP_IRQS, ==,
                        IA64_UHCI_LEGSUP_IRQS);
        uhci_t_stop(qts);
        g_assert_cmphex(uhci_t_legsup(qts) & IA64_UHCI_LEGSUP_IRQS, ==, 0);
    }

    uhci_t_td(qts, 1, UHCI_LINK_T, active,
              UHCI_TOKEN(UHCI_PID_SETUP, 0, 0, 8), UHCI_T_NOWHERE);
    for (i = 0; i < ARRAY_SIZE(nowhere); i++) {
        ia64_cfg_writew(qts, 0, slot, fn, PCI_STATUS, 0xf900);
        g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, fn, PCI_STATUS) &
                        PCI_STATUS_REC_MASTER_ABORT, ==, 0);
        uhci_t_run(qts, nowhere[i]);
        qtest_clock_step(qts, 2 * UHCI_FRAME_NS);
        g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==,
                        IA64_UHCI_STS_HSE | IA64_UHCI_STS_HALTED);
        g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==, 0);
        g_assert_cmphex(ia64_cfg_readw(qts, 0, slot, fn, PCI_STATUS) &
                        PCI_STATUS_REC_MASTER_ABORT, ==,
                        PCI_STATUS_REC_MASTER_ABORT);
        uhci_t_stop(qts);
    }

    ia64_cfg_writew(qts, 0, slot, fn, PCI_COMMAND, PCI_COMMAND_IO);
    uhci_t_run(qts, UHCI_T_NOWHERE);
    qtest_clock_step(qts, 5 * UHCI_FRAME_NS + 100);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, 0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 5);
    qtest_quit(qts);
}

/*
 * The status of a TD is that of its last transaction, a stall is an error of
 * the TD, and a queue whose last TD has Vf set does not end the frame.
 */
static void test_460gx_uhci_transfers(void)
{
    const uint32_t active = UHCI_TD_CERR(3) | UHCI_TD_ACTIVE;
    QTestState *qts = uhci_t_start("-device usb-kbd,bus=usb-bus.0");

    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_EN);
    g_assert_cmphex(uhci_t_control(qts, 0, 0x80, 6, 0x0100, 8, UHCI_T_BUF(0)),
                    ==, UHCI_TD_CERR(3) | UHCI_TD_IOC | 0x7ff);
    g_assert_cmphex(uhci_t_ctrl(qts, 32), ==, UHCI_TD_CERR(3) | 7);
    g_assert_cmphex(uhci_t_ctrl(qts, 33), ==, UHCI_TD_CERR(3) | 7);
    g_assert_cmphex(qtest_readw(qts, UHCI_T_BUF(0)), ==, 0x0112);

    /* A request that the device does not have. */
    g_assert_cmphex(uhci_t_control(qts, 0, 0x80, 0x55, 0, 8, UHCI_T_BUF(0)),
                    ==, UHCI_TD_CERR(3) | UHCI_TD_STALLED | 0x7ff);

    qtest_writel(qts, UHCI_T_BUF(7), 0x01000680);
    qtest_writel(qts, UHCI_T_BUF(7) + 4, 0x00080000);
    uhci_t_td(qts, 0, UHCI_LINK_VF | UHCI_LINK_T,
              active | UHCI_TD_NAK | UHCI_TD_TIMEOUT | 0x123,
              UHCI_TOKEN(UHCI_PID_SETUP, 0, 0, 8), UHCI_T_BUF(7));
    uhci_t_td(qts, 1, UHCI_LINK_T, active, UHCI_TOKEN(UHCI_PID_IN, 5, 1, 8),
              UHCI_T_BUF(0));
    uhci_t_qh(qts, 0, UHCI_T_QH(1) | UHCI_LINK_Q, UHCI_T_TD(0));
    uhci_t_qh(qts, 1, UHCI_LINK_T, UHCI_T_TD(1));
    uhci_t_run(qts, UHCI_T_QH(0) | UHCI_LINK_Q);
    qtest_clock_step(qts, UHCI_FRAME_NS + 100);
    g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, UHCI_TD_CERR(3) | 7);
    g_assert_cmphex(uhci_t_ctrl(qts, 1), ==, UHCI_TD_CERR(2) |
                    UHCI_TD_ACTIVE | UHCI_TD_TIMEOUT | 0x7ff);
    g_assert_cmphex(qtest_readl(qts, UHCI_T_QH(0) + 4), ==,
                    UHCI_LINK_VF | UHCI_LINK_T);
    qtest_quit(qts);
}

/*
 * HCRESET changes PORTSC bits 8 and 3:0 only and does not reset the device;
 * GRESET stays until software clears it and resets the bus (2.1.1, 13.3.1).
 */
static void test_460gx_uhci_resets(void)
{
    QTestState *qts = uhci_t_start("-device usb-kbd,bus=usb-bus.0");

    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x000e);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0095);
    g_assert_cmphex(uhci_t_control(qts, 0, 0x00, 5, 3, 0, 0), ==,
                    UHCI_TD_CERR(3) | UHCI_TD_IOC | 0x7ff);

    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_SUSP | 0x0004);
    uhci_outw(qts, IA64_UHCI_USBINTR, 0x000f);
    uhci_outw(qts, IA64_UHCI_SOFMOD, 0x0012);
    uhci_outw(qts, IA64_UHCI_USBCMD, IA64_UHCI_CMD_HCRESET);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==, 0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBINTR), ==, 0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_SOFMOD), ==, 0x0040);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x109b);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC2), ==, 0x0080);
    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x000e);
    g_assert_cmphex(uhci_t_control(qts, 3, 0x80, 6, 0x0100, 8, UHCI_T_BUF(0)),
                    ==, UHCI_TD_CERR(3) | UHCI_TD_IOC | 0x7ff);

    uhci_outw(qts, IA64_UHCI_USBCMD,
              IA64_UHCI_CMD_GRESET | IA64_UHCI_CMD_RS);
    qtest_clock_step(qts, 10 * UHCI_FRAME_NS);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==, IA64_UHCI_CMD_GRESET);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0080);
    uhci_outw(qts, IA64_UHCI_USBCMD, 0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0093);
    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x000e);
    g_assert_cmphex(uhci_t_control(qts, 0, 0x80, 6, 0x0100, 8, UHCI_T_BUF(0)),
                    ==, UHCI_TD_CERR(3) | UHCI_TD_IOC | 0x7ff);
    qtest_quit(qts);
}

/*
 * The states of a port (2.1.7): the line status, the reset, the suspend and
 * the resume from the port and from the device.
 */
static void test_460gx_uhci_port_states(void)
{
    const uint32_t ok = UHCI_TD_CERR(3) | UHCI_TD_IOC | 0x7ff;
    const uint32_t lost = UHCI_TD_ACTIVE | UHCI_TD_CERR(3);
    QTestState *qts = uhci_t_start("-device usb-kbd,bus=usb-bus.0");
    uint16_t portsc;

    /* No resume from a disabled port, and no enable during the reset. */
    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_RD | 0x000a);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0091);
    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x0004);
    g_assert_cmphex(uhci_t_control(qts, 0, 0x00, 5, 3, 0, 0), ==, ok);
    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_PR | 0x0004);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0281);
    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_PR | 0x0004);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0281);
    uhci_outw(qts, IA64_UHCI_PORTSC1, 0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0091);
    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x0004);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0095);

    /* The reset put the device back to address 0. */
    g_assert_cmphex(uhci_t_control(qts, 3, 0x80, 6, 0x0100, 8, UHCI_T_BUF(0)) &
                    UHCI_TD_ACTIVE, ==, 0);
    g_assert_cmphex(uhci_t_ctrl(qts, 32) & (UHCI_TD_STALLED | UHCI_TD_ACTIVE),
                    ==, UHCI_TD_STALLED);
    g_assert_cmphex(uhci_t_control(qts, 0, 0x00, 3, 1, 0, 0), ==, ok);

    /* A suspended port passes nothing. */
    uhci_outw(qts, IA64_UHCI_PORTSC1, IA64_UHCI_PORTSC_SUSP | 0x0004);
    uhci_t_td(qts, 0, UHCI_LINK_T, lost,
              UHCI_TOKEN(UHCI_PID_IN, 0, 0, 0), 0);
    uhci_t_run(qts, UHCI_T_TD(0));
    qtest_clock_step(qts, UHCI_FRAME_NS + 100);
    uhci_t_stop(qts);
    g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, UHCI_TD_CERR(2) |
                    UHCI_TD_ACTIVE | UHCI_TD_TIMEOUT | 0x7ff);

    /* The K-state of the device, whose remote wake-up is on. */
    qtest_qmp_assert_success(qts, "{ 'execute': 'input-send-event',"
                             " 'arguments': { 'events': [ { 'type': 'key',"
                             " 'data': { 'down': true, 'key': { 'type':"
                             " 'qcode', 'data': 'a' } } } ] } }");
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x10e5);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS) & IA64_UHCI_STS_RD, ==, 0);
    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x0004);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_PORTSC1), ==, 0x0095);

    /* In global suspend the device wakes the bus from an enabled port. */
    uhci_outw(qts, IA64_UHCI_USBCMD, IA64_UHCI_CMD_EGSM);
    qtest_qmp_assert_success(qts, "{ 'execute': 'input-send-event',"
                             " 'arguments': { 'events': [ { 'type': 'key',"
                             " 'data': { 'down': false, 'key': { 'type':"
                             " 'qcode', 'data': 'a' } } } ] } }");
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS) & IA64_UHCI_STS_RD, ==,
                    IA64_UHCI_STS_RD);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==,
                    IA64_UHCI_CMD_EGSM | IA64_UHCI_CMD_FGR);
    portsc = uhci_inw(qts, IA64_UHCI_PORTSC1);
    g_assert_cmphex(portsc, ==, 0x00a5);
    qtest_quit(qts);
}

/*
 * The access rules and the reserved bits of the registers, and the length of
 * a frame: 11936 + SOFMOD clocks of 12 MHz (2.1).
 */
static void test_460gx_uhci_registers(void)
{
    QTestState *qts = uhci_t_start("");
    const uint64_t io = IA64_LEGACY_IO_BASE;
    const uint16_t port = IA64_IFB_USB_IO_BASE;

    uhci_outw(qts, IA64_UHCI_USBINTR, 0xffff);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBINTR), ==, 0x000f);
    uhci_outw(qts, IA64_UHCI_USBCMD, 0xfff0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==, 0x01f0);
    qtest_writeb(qts, io + ia64_sparse_io_offset(port), 0x00);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBCMD), ==, 0x01f0);
    g_assert_cmphex(qtest_readb(qts, io + ia64_sparse_io_offset(port + 1)),
                    ==, 0x01);
    uhci_outw(qts, IA64_UHCI_USBCMD, 0);
    qtest_writeb(qts, io + ia64_sparse_io_offset(port + 0x0c), 0xff);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_SOFMOD) & 0xff, ==, 0x7f);
    uhci_outw(qts, IA64_UHCI_FLBASEADD, 0x7fff);
    uhci_outw(qts, IA64_UHCI_FLBASEADD + 2, 0x1234);
    qtest_writeb(qts, io + ia64_sparse_io_offset(port + 0x0a), 0x56);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FLBASEADD), ==, 0x7000);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FLBASEADD + 2), ==, 0x1256);
    uhci_outw(qts, IA64_UHCI_FRNUM, 0xffff);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 0x07ff);

    /* 100.6 ms are 100 frames of 1.00525 ms, and 101 of 0.99467 ms. */
    uhci_t_run(qts, UHCI_LINK_T);
    uhci_outw(qts, IA64_UHCI_FRNUM, 0x0200);
    qtest_clock_step(qts, 100600 * 1000);
    g_assert_cmpuint(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 100);
    uhci_t_stop(qts);
    uhci_outw(qts, IA64_UHCI_SOFMOD, 0);
    uhci_t_run(qts, UHCI_LINK_T);
    qtest_clock_step(qts, 100600 * 1000);
    g_assert_cmpuint(uhci_inw(qts, IA64_UHCI_FRNUM), ==, 101);
    qtest_quit(qts);
}

/*
 * A transfer that the device still works on: the TD shows the NAK, and after
 * RS = 0 the controller is halted and changes nothing more in memory.
 */
static void test_460gx_uhci_stop(void)
{
    const uint32_t ok = UHCI_TD_CERR(3) | UHCI_TD_IOC | 0x7ff;
    const uint32_t active = UHCI_TD_CERR(3) | UHCI_TD_ACTIVE;
    static const uint8_t test_unit_ready[31] = {
        0x55, 0x53, 0x42, 0x43, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6,
    };
    static const uint8_t read10[31] = {
        0x55, 0x53, 0x42, 0x43, 2, 0, 0, 0, 0, 2, 0, 0, 0x80, 0, 10,
        0x28, 0, 0, 0, 0, 0, 0, 0, 1,
    };
    QTestState *qts = uhci_t_start("-blockdev driver=null-co,node-name=d,"
                                   "read-zeroes=on,latency-ns=200000000 "
                                   "-device usb-storage,bus=usb-bus.0,"
                                   "drive=d");

    uhci_outw(qts, IA64_UHCI_PORTSC1, 0x000e);
    g_assert_cmphex(uhci_t_control(qts, 0, 0x00, 9, 1, 0, 0), ==, ok);

    /* A new unit's first command takes the unit attention. */
    qtest_memwrite(qts, UHCI_T_BUF(0), test_unit_ready, 31);
    uhci_t_td(qts, 0, UHCI_T_TD(1) | UHCI_LINK_VF, active,
              UHCI_TOKEN(UHCI_PID_OUT, 0, 2, 31), UHCI_T_BUF(0));
    uhci_t_td(qts, 1, UHCI_LINK_T, active,
              UHCI_TOKEN(UHCI_PID_IN, 0, 1, 13), UHCI_T_BUF(1));
    uhci_t_run(qts, UHCI_T_TD(0));
    qtest_clock_step(qts, 2 * UHCI_FRAME_NS + 100);
    uhci_t_stop(qts);
    g_assert_cmphex(uhci_t_ctrl(qts, 1), ==, UHCI_TD_CERR(3) | 12);

    qtest_memwrite(qts, UHCI_T_BUF(0), read10, 31);
    uhci_t_td(qts, 0, UHCI_T_TD(1) | UHCI_LINK_VF, active,
              UHCI_TOKEN(UHCI_PID_OUT, 0, 2, 31), UHCI_T_BUF(0));
    uhci_t_td(qts, 1, UHCI_LINK_T, active | UHCI_TD_SPD,
              UHCI_TOKEN(UHCI_PID_IN, 0, 1, 64), UHCI_T_BUF(1));
    qtest_writel(qts, UHCI_T_BUF(1), 0x5a5a5a5a);
    uhci_t_qh(qts, 0, UHCI_LINK_T, UHCI_T_TD(0));
    uhci_t_run(qts, UHCI_T_QH(0) | UHCI_LINK_Q);
    qtest_clock_step(qts, 2 * UHCI_FRAME_NS + 100);
    g_assert_cmphex(uhci_t_ctrl(qts, 0), ==, UHCI_TD_CERR(3) | 30);
    g_assert_cmphex(uhci_t_ctrl(qts, 1), ==,
                    active | UHCI_TD_SPD | UHCI_TD_NAK | 0x7ff);

    uhci_outw(qts, IA64_UHCI_USBCMD, 0);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, IA64_UHCI_STS_HALTED);
    g_usleep(300 * 1000);
    qtest_clock_step(qts, 5 * UHCI_FRAME_NS);
    g_assert_cmphex(uhci_t_ctrl(qts, 1), ==,
                    active | UHCI_TD_SPD | UHCI_TD_NAK | 0x7ff);
    g_assert_cmphex(qtest_readl(qts, UHCI_T_BUF(1)), ==, 0x5a5a5a5a);
    g_assert_cmphex(uhci_inw(qts, IA64_UHCI_USBSTS), ==, IA64_UHCI_STS_HALTED);
    qtest_quit(qts);
}

static void lsi_write_script_insn(QTestState *qts, uint32_t *addr,
                                  uint32_t insn, uint32_t arg)
{
    qtest_writel(qts, *addr, insn);
    qtest_writel(qts, *addr + 4, arg);
    *addr += 8;
}

static bool lsi_run_nodata_command(QTestState *qts, const uint8_t *cdb,
                                   size_t cdb_len, uint8_t *status)
{
    const uint8_t identify = 0x80;
    uint32_t addr = IA64_LSI_SCRIPT_ADDR;
    uint8_t dstat = 0;
    unsigned int i;

    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                          IA64_LSI_MSGOUT_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_CMD,
                                               cdb_len),
                          IA64_LSI_CDB_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                          IA64_LSI_STATUS_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                          IA64_LSI_COMPLETE_ADDR);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_DISCONNECT, 0);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);

    qtest_memwrite(qts, IA64_LSI_MSGOUT_ADDR, &identify, sizeof(identify));
    qtest_memwrite(qts, IA64_LSI_CDB_ADDR, cdb, cdb_len);
    qtest_writeb(qts, IA64_LSI_STATUS_ADDR, 0xff);
    qtest_writeb(qts, IA64_LSI_COMPLETE_ADDR, 0xff);

    qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_DSTAT);
    qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_SIST0);
    qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_SIST1);
    qtest_writeb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_ISTAT0,
                 IA64_LSI_ISTAT0_INTF);
    qtest_writel(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_DSP,
                 IA64_LSI_SCRIPT_ADDR);

    for (i = 0; i < 1000; i++) {
        if (qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_ISTAT0) &
            IA64_LSI_ISTAT0_DIP) {
            dstat = qtest_readb(qts,
                                IA64_LSI_MMIO_BASE + IA64_LSI_REG_DSTAT);
            if (dstat & IA64_LSI_DSTAT_SIR) {
                break;
            }
        }
        g_usleep(1000);
    }

    *status = qtest_readb(qts, IA64_LSI_STATUS_ADDR);
    return (dstat & IA64_LSI_DSTAT_SIR) != 0;
}

static void test_lsi_async_nodata_command(void)
{
    const uint8_t test_unit_ready[6] = { 0 };
    const uint8_t synchronize_cache[10] = { 0x35 };
    QTestState *qts;
    uint8_t status;
    unsigned int i;

    qts = ia64_vpc_start_lsi(
        "-blockdev driver=null-co,read-zeroes=on,"
                  "node-name=disk0,size=1048576 "
        "-device scsi-hd,drive=disk0,bus=scsi.0,scsi-id=0");

    /* Consume the initial unit attention before testing async completion. */
    g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                         sizeof(test_unit_ready), &status));
    for (i = 0; i < 8; i++) {
        g_assert_true(lsi_run_nodata_command(qts, synchronize_cache,
                                             sizeof(synchronize_cache),
                                             &status));
        g_assert_cmpuint(status, ==, 0);
    }
    qtest_quit(qts);
}

/*
 * Regression for the lsi_dnad_addr stale-selector leak.  A non-zero Dynamic
 * Block Move Selector (DBMS) left over from an earlier 64-bit direct move must
 * NOT be OR-ed into bits [63:32] of a later plain (non-EN64DBMV) block move --
 * a plain move takes its upper address bits from the Static selector (SBMS).
 * Before the fix a stale DBMS leaked into every subsequent fetch/store,
 * including the SCSI CDB fetch in lsi_do_command(), pushing it to an unmapped
 * >4GB address; on IA-64 XP at 6GB (where above-4GB DMA sets DBMS) this
 * corrupted disk page-ins and bugchecked the guest (STOP 0xF4).
 */
#define IA64_LSI_REG_SBMS            0xb0
#define IA64_LSI_REG_DBMS            0xb4
static void test_lsi_dbms_no_leak(void)
{
    const uint8_t test_unit_ready[6] = { 0 };
    QTestState *qts;
    uint8_t status;

    qts = ia64_vpc_start_lsi(
        "-blockdev driver=null-co,read-zeroes=on,"
                  "node-name=disk0,size=1048576 "
        "-device scsi-hd,drive=disk0,bus=scsi.0,scsi-id=0");

    /* Consume the initial unit attention with a clean selector. */
    g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                         sizeof(test_unit_ready), &status));

    /*
     * Poison DBMS with a high-32 that, if leaked, moves every transfer 4GB up
     * into unmapped space; keep SBMS clear.  The next plain command must
     * consult SBMS (0), never this stale dynamic selector.
     */
    qtest_writel(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_SBMS, 0x00000000);
    qtest_writel(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_DBMS, 0x00000001);

    /*
     * With the leak the message-out / CDB / status moves all target >4GB
     * holes and the command cannot complete GOOD; the fix ignores DBMS, so
     * the command still selects, transfers and reports GOOD status.
     */
    g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                         sizeof(test_unit_ready), &status));
    g_assert_cmpuint(status, ==, 0);

    qtest_quit(qts);
}

/*
 * Regression for the lsi_memcpy 64-bit MOVE MEMORY fix.  A 64-bit memory move
 * takes bits [63:32] of the destination from the Memory Move Write Selector
 * (MMWS) and of the source from MMRS (LSI53C895A 4-103/4-104).  Before the fix
 * lsi_memcpy() was 32-bit and ignored them, so an above-4GB memory move was
 * truncated to the wrong page -- which broke the Linux sym53c8xx cache snoop
 * test (a MOVE MEMORY) on large-memory guests.
 */
#define IA64_LSI_REG_MMRS            0xa0
#define IA64_LSI_REG_MMWS            0xa4
static void test_lsi_memory_move_mmws(void)
{
    static const uint8_t src_pattern[16] = {
        0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a,
        0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a };
    const uint32_t src = IA64_LSI_MSGOUT_ADDR;   /* low source */
    const uint32_t dst = IA64_LSI_CDB_ADDR;      /* low destination */
    uint32_t addr = IA64_LSI_SCRIPT_ADDR;
    QTestState *qts;
    uint8_t dstat = 0;
    unsigned int i;

    qts = ia64_vpc_start_lsi(NULL);   /* a memory move needs no SCSI target */

    qtest_memwrite(qts, src, src_pattern, sizeof(src_pattern));
    qtest_memset(qts, dst, 0xaa, sizeof(src_pattern));

    /*
     * MMWS=1 must push the destination 4GB up, into an unmapped hole on this
     * 256M machine; MMRS=0 keeps the source low.  The low destination must
     * therefore stay untouched.  Without the fix MMWS is ignored and the low
     * destination is overwritten with the source pattern.
     */
    qtest_writel(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_MMRS, 0x00000000);
    qtest_writel(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_MMWS, 0x00000001);

    /* SCRIPT: MOVE MEMORY (3 dwords: insn, src, dst) then INTERRUPT. */
    qtest_writel(qts, addr, 0xc0000000u | sizeof(src_pattern)); addr += 4;
    qtest_writel(qts, addr, src); addr += 4;
    qtest_writel(qts, addr, dst); addr += 4;
    qtest_writel(qts, addr, IA64_LSI_SCRIPT_INTERRUPT); addr += 4;
    qtest_writel(qts, addr, 0); addr += 4;

    qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_DSTAT);
    qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_SIST0);
    qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_SIST1);
    qtest_writel(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_DSP,
                 IA64_LSI_SCRIPT_ADDR);

    for (i = 0; i < 1000; i++) {
        if (qtest_readb(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_ISTAT0) &
            IA64_LSI_ISTAT0_DIP) {
            dstat = qtest_readb(qts,
                                IA64_LSI_MMIO_BASE + IA64_LSI_REG_DSTAT);
            if (dstat & IA64_LSI_DSTAT_SIR) {
                break;
            }
        }
        g_usleep(1000);
    }
    g_assert_true((dstat & IA64_LSI_DSTAT_SIR) != 0);

    for (i = 0; i < sizeof(src_pattern); i++) {
        g_assert_cmphex(qtest_readb(qts, dst + i), ==, 0xaa);
    }
    qtest_quit(qts);
}

#define IA64_LSI_BUFFER_ADDR         0x00120000U
#define IA64_LSI_TABLE_ADDR          0x00110040U
#define IA64_LSI_PHASE_DO            0
#define IA64_LSI_PHASE_DI            1

static uint8_t lsi_readb(QTestState *qts, unsigned reg)
{
    return qtest_readb(qts, IA64_LSI_MMIO_BASE + reg);
}

static uint32_t lsi_readl(QTestState *qts, unsigned reg)
{
    return qtest_readl(qts, IA64_LSI_MMIO_BASE + reg);
}

static void lsi_writeb(QTestState *qts, unsigned reg, uint8_t value)
{
    qtest_writeb(qts, IA64_LSI_MMIO_BASE + reg, value);
}

static void lsi_writel(QTestState *qts, unsigned reg, uint32_t value)
{
    qtest_writel(qts, IA64_LSI_MMIO_BASE + reg, value);
}

/* Reset the adapter, for a script that stopped in the middle of a command. */
static void lsi_software_reset(QTestState *qts)
{
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x40);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x40);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0);
}

/* Run the script and return DSTAT, SIST0 << 8 and SIST1 << 16. */
static uint32_t lsi_run_script(QTestState *qts, uint32_t script)
{
    uint8_t istat0 = 0;
    uint32_t cause = 0;
    unsigned int i;

    lsi_writel(qts, IA64_LSI_REG_DSP, script);
    for (i = 0; i < 1000 && !(istat0 & 3); i++) {
        istat0 = lsi_readb(qts, IA64_LSI_REG_ISTAT0);
        if (!(istat0 & 3)) {
            g_usleep(1000);
        }
    }
    g_assert_cmphex(istat0 & 3, !=, 0);
    /* DFE, the empty FIFO, is not an interrupt condition. */
    cause = lsi_readb(qts, IA64_LSI_REG_DSTAT) & 0x7f;
    cause |= lsi_readb(qts, IA64_LSI_REG_SIST0) << 8;
    cause |= lsi_readb(qts, IA64_LSI_REG_SIST1) << 16;
    return cause;
}

/* An INQUIRY whose data phase is the given block move of 512 bytes. */
static uint32_t lsi_run_inquiry(QTestState *qts, uint32_t move, uint32_t arg,
                                uint32_t *move_addr)
{
    static const uint8_t cdb[6] = { 0x12, 0, 0, 0, 252, 0 };
    uint32_t addr = IA64_LSI_SCRIPT_ADDR;

    qtest_writeb(qts, IA64_LSI_MSGOUT_ADDR, 0x80);
    qtest_memwrite(qts, IA64_LSI_CDB_ADDR, cdb, sizeof(cdb));
    qtest_memset(qts, IA64_LSI_BUFFER_ADDR, 0xaa, 512);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                          IA64_LSI_MSGOUT_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_CMD,
                                               sizeof(cdb)),
                          IA64_LSI_CDB_ADDR);
    *move_addr = addr;
    lsi_write_script_insn(qts, &addr, move, arg);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 1);
    /* The phase mismatch jump targets */
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0x11);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0x22);
    lsi_writel(qts, 0xc0, *move_addr + 16);     /* PMJAD1 */
    lsi_writel(qts, 0xc4, *move_addr + 24);     /* PMJAD2 */
    return lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR);
}

/*
 * A target that ends the data phase early leaves a phase mismatch, and RBC,
 * UA, ESA, IA and SBC describe the block move for the jump routine (LSI53C895A
 * technical manual 4-98, 4-109 to 4-112).
 */
static void test_lsi_phase_mismatch(void)
{
    const uint32_t di = IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512);
    uint32_t addr;
    uint32_t len;
    QTestState *qts;

    qts = ia64_vpc_start_lsi("-device scsi-cd,bus=scsi.0,scsi-id=0");

    g_assert_cmphex(lsi_run_inquiry(qts, di, IA64_LSI_BUFFER_ADDR, &addr), ==,
                    0x8000);
    len = 5 + qtest_readb(qts, IA64_LSI_BUFFER_ADDR + 4);
    g_assert_cmpuint(len, <, 252);
    g_assert_cmphex(qtest_readb(qts, IA64_LSI_BUFFER_ADDR + len), ==, 0xaa);
    g_assert_cmphex(lsi_readl(qts, 0xc8), ==, 0x01000000 | (512 - len));
    g_assert_cmphex(lsi_readl(qts, 0xcc), ==, IA64_LSI_BUFFER_ADDR + len);
    g_assert_cmphex(lsi_readl(qts, 0xd0), ==, addr);
    g_assert_cmphex(lsi_readl(qts, 0xd4), ==, addr);
    g_assert_cmphex(lsi_readl(qts, 0xd8), ==, len);
    g_assert_cmphex(lsi_readl(qts, 0xdc), ==, 0);   /* ENPMJ is clear */
    g_assert_cmphex(lsi_readl(qts, IA64_LSI_REG_DSP), ==, addr + 8);
    /* SFBR holds the first byte: the peripheral device type. */
    g_assert_cmphex(lsi_readb(qts, 0x08), ==, 0x05);
    /* The initiator is connected, and SATN/ went with the last message byte. */
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x08);
    g_assert_cmphex(lsi_readb(qts, 0x09) & 0x08, ==, 0);
    lsi_software_reset(qts);

    /* A table indirect move: ESA is the entry, RBC keeps its upper byte. */
    lsi_writel(qts, 0x10, IA64_LSI_TABLE_ADDR - 8);
    qtest_writel(qts, IA64_LSI_TABLE_ADDR, 0x5a000200);
    qtest_writel(qts, IA64_LSI_TABLE_ADDR + 4, IA64_LSI_BUFFER_ADDR);
    g_assert_cmphex(lsi_run_inquiry(qts, 0x11000000, 8, &addr), ==, 0x8000);
    g_assert_cmphex(lsi_readl(qts, 0xc8), ==, 0x5a000000 | (512 - len));
    g_assert_cmphex(lsi_readl(qts, 0xcc), ==, IA64_LSI_BUFFER_ADDR + len);
    g_assert_cmphex(lsi_readl(qts, 0xd0), ==, IA64_LSI_TABLE_ADDR);
    g_assert_cmphex(lsi_readl(qts, 0xd4), ==, addr);
    lsi_software_reset(qts);

    /* ENPMJ with PMJCTL: the direction of the move selects the target. */
    lsi_writeb(qts, 0x56, 0xc0);
    g_assert_cmphex(lsi_run_inquiry(qts, di, IA64_LSI_BUFFER_ADDR, &addr), ==,
                    IA64_LSI_DSTAT_SIR);
    g_assert_cmphex(lsi_readl(qts, 0x30), ==, 0x22);
    g_assert_cmphex(lsi_readl(qts, 0xdc), ==, len);
    lsi_software_reset(qts);

    /* A move that meets the wrong data phase at its start jumps as well. */
    lsi_writeb(qts, 0x56, 0xc0);
    g_assert_cmphex(lsi_run_inquiry(qts,
                                    IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DO,
                                                         512),
                                    IA64_LSI_BUFFER_ADDR, &addr), ==,
                    IA64_LSI_DSTAT_SIR);
    g_assert_cmphex(lsi_readl(qts, 0x30), ==, 0x11);
    g_assert_cmphex(lsi_readl(qts, 0xc8), ==, 512);
    g_assert_cmphex(lsi_readl(qts, 0xcc), ==, IA64_LSI_BUFFER_ADDR);
    g_assert_cmphex(lsi_readl(qts, 0xd8), ==, 0);
    lsi_software_reset(qts);

    /* Another phase needs ENNDJ, without which it interrupts. */
    lsi_writeb(qts, 0x56, 0xc0);
    g_assert_cmphex(lsi_run_inquiry(qts,
                                    IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                                    IA64_LSI_STATUS_ADDR, &addr), ==, 0x8000);
    lsi_software_reset(qts);
    lsi_writeb(qts, 0x56, 0xe0);
    g_assert_cmphex(lsi_run_inquiry(qts,
                                    IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                                    IA64_LSI_STATUS_ADDR, &addr), ==,
                    IA64_LSI_DSTAT_SIR);
    g_assert_cmphex(lsi_readl(qts, 0x30), ==, 0x22);

    qtest_quit(qts);
}

/* The instructions that raise an illegal instruction interrupt (4-42). */
static void test_lsi_illegal_instructions(void)
{
    const uint32_t buf = IA64_LSI_BUFFER_ADDR;
    const uint32_t mmio = (uint32_t)IA64_LSI_MMIO_BASE;
    const struct {
        const char *name;
        uint32_t insn;
        uint32_t arg;
        uint32_t arg2;
        bool legal;
    } cases[] = {
        { "block move of 0 bytes", 0x01000000, buf },
        { "wait reselect with SATN/", 0x51000000, buf },
        { "clear with SATN/", 0x61000008, 0 },
        { "clear", 0x60000008, 0, IA64_LSI_SCRIPT_INTERRUPT, true },
        { "jump with an opcode above 3", 0xa0080000, buf },
        { "jump with bit 22", 0x80480000, buf },
        { "jump on carry and data", 0x80240000, buf },
        { "jump on carry and phase", 0x80220000, buf },
        { "jump on carry", 0x80280000, buf, IA64_LSI_SCRIPT_INTERRUPT, true },
        { "memory move with a reserved bit", 0xc2000004, buf, buf + 16 },
        { "memory move of unlike alignment", 0xc0000004, buf + 1, buf + 16 },
        { "load of 0 bytes", 0xe1340000, buf },
        { "load of 5 bytes", 0xe1340005, buf },
        { "load across a dword", 0xe1350004, buf + 1 },
        { "load of unlike alignment", 0xe1340001, buf + 1 },
        { "load with a reserved bit", 0xe5340004, buf },
        { "load from the operating registers", 0xe1340004, mmio + 0x5c },
        { "store to the operating registers", 0xe0340004, mmio + 0x5c },
        { "load", 0xe1340004, buf, IA64_LSI_SCRIPT_INTERRUPT, true },
        { "store of the last 3 bytes", 0xe0350003, buf + 5,
          IA64_LSI_SCRIPT_INTERRUPT, true },
    };
    QTestState *qts = ia64_vpc_start_lsi(NULL);
    unsigned int i;

    qtest_writel(qts, buf, 0x44332211);
    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        uint32_t cause;

        qtest_writel(qts, IA64_LSI_SCRIPT_ADDR, cases[i].insn);
        qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 4, cases[i].arg);
        qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 8, cases[i].arg2);
        qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 12, 0);
        qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 16,
                     IA64_LSI_SCRIPT_INTERRUPT);
        qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 20, 0);
        g_test_message("%s", cases[i].name);
        cause = lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR);
        if (cause != (cases[i].legal ? IA64_LSI_DSTAT_SIR : 0x01)) {
            g_test_message("%s: %06x", cases[i].name, cause);
            g_test_fail();
        }
    }
    g_assert_cmphex(lsi_readl(qts, 0x34), ==, 0x44332211);
    g_assert_cmphex(qtest_readl(qts, buf + 4), ==, 0x44332200);

    qtest_quit(qts);
}

/* The LSI in the 460gx's SCSI seat */
static QPCIDevice *lsi_find(QGenericPCIBus *gbus, QTestState *qts)
{
    unsigned int bus;
    unsigned int slot;

    ia64_qpci_init(gbus, qts);
    for (bus = 0; bus < 8; bus++) {
        for (slot = 0; slot < 32; slot++) {
            if (ia64_cfg_readl(qts, bus, slot, 0, 0) == 0x00121000) {
                return qpci_device_find(&gbus->bus,
                                        bus << 8 | QPCI_DEVFN(slot, 0));
            }
        }
    }
    g_assert_not_reached();
}

static void test_lsi_registers(void)
{
    static const struct {
        uint8_t reg;
        uint8_t reset;
        uint8_t write;
        uint8_t read;
    } regs[] = {
        { 0x04, 0x00, 0x47, 0x47 },     /* SCID */
        { 0x08, 0x00, 0x5a, 0x5a },     /* SFBR */
        { 0x15, 0x00, 0xff, 0x01 },     /* ISTAT1: SYNC_IRQD */
        { 0x1b, 0x00, 0x0e, 0x0a },     /* CTEST3: CLF clears itself */
        { 0x22, 0x00, 0xd8, 0x18 },     /* CTEST5: ADCK, BBCK */
        { 0x44, 0x00, 0x00, 0x00 },     /* SLPAR */
        { 0x45, 0x00, 0x3c, 0x3c },     /* SWIDE */
        { 0x46, 0xf0, 0x05, 0xf5 },     /* MACNTL: the chip type is read only */
        { 0x47, 0x0f, 0x8f, 0x8f },     /* GPCNTL0 */
        { 0x49, 0x00, 0x70, 0x70 },     /* STIME1 */
        { 0x4c, 0x03, 0xff, 0x03 },     /* STEST0 */
        { 0x4e, 0x00, 0x42, 0x02 },     /* STEST2: ROF */
        { 0x4f, 0x00, 0x82, 0x80 },     /* STEST3: CSF */
        { 0x54, 0x00, 0xa5, 0xa5 },     /* SODL */
        { 0x5a, 0x0f, 0xf0, 0x00 },     /* GPCNTL1 */
        { 0x5b, 0x00, 0xf3, 0x03 },     /* GPREG1, now all outputs */
        { 0xd0, 0x00, 0x77, 0x77 },     /* ESA */
        { 0xd8, 0x00, 0x77, 0x00 },     /* SBC */
    };
    QTestState *qts = ia64_vpc_start_lsi(NULL);
    QGenericPCIBus gbus;
    QPCIDevice *dev = lsi_find(&gbus, qts);
    uint16_t cmd;
    unsigned int i;

    /* Table 4.1 */
    g_assert_cmphex(qpci_config_readw(dev, PCI_STATUS) & PCI_STATUS_CAP_LIST,
                    ==, PCI_STATUS_CAP_LIST);
    g_assert_cmphex(qpci_config_readb(dev, PCI_LATENCY_TIMER) & 7, ==, 0);
    g_assert_cmphex(qpci_config_readb(dev, PCI_CAPABILITY_LIST), ==, 0x40);
    g_assert_cmphex(qpci_config_readl(dev, 0x40), ==, 0x06020001);
    g_assert_cmphex(qpci_config_readb(dev, PCI_MIN_GNT), ==, 0x11);
    g_assert_cmphex(qpci_config_readb(dev, PCI_MAX_LAT), ==, 0x40);

    for (i = 0; i < ARRAY_SIZE(regs); i++) {
        uint8_t reset = lsi_readb(qts, regs[i].reg);
        uint8_t value;

        lsi_writeb(qts, regs[i].reg, regs[i].write);
        value = lsi_readb(qts, regs[i].reg);
        if (reset != regs[i].reset || value != regs[i].read) {
            g_test_message("register %02x: %02x, %02x", regs[i].reg, reset,
                           value);
            g_test_fail();
        }
    }
    /* A software reset keeps only DCNTL's COM bit. */
    lsi_writeb(qts, 0x3b, 0x21);
    lsi_software_reset(qts);
    g_assert_cmphex(lsi_readb(qts, 0x3b), ==, 0x01);
    for (i = 0; i < ARRAY_SIZE(regs); i++) {
        g_assert_cmphex(lsi_readb(qts, regs[i].reg), ==, regs[i].reset);
    }

    /* CTEST2: the decoded spaces, and the PCI configuration shadows */
    cmd = qpci_config_readw(dev, PCI_COMMAND) | PCI_COMMAND_MEMORY;
    qpci_config_writew(dev, PCI_COMMAND, cmd | PCI_COMMAND_IO);
    g_assert_cmphex(lsi_readb(qts, 0x1a) & 0x38, ==, 0x30);
    qpci_config_writew(dev, PCI_COMMAND, cmd & ~PCI_COMMAND_IO);
    g_assert_cmphex(lsi_readb(qts, 0x1a) & 0x38, ==, 0x10);
    lsi_writel(qts, 0x34, 0x12345678);
    lsi_writel(qts, 0x5c, 0x9abcdef0);
    lsi_writeb(qts, 0x1a, 0x08);
    lsi_writel(qts, 0xa8, 0);
    g_assert_cmphex(lsi_readl(qts, 0x34), ==,
                    qpci_config_readl(dev, PCI_BASE_ADDRESS_1) & ~0x3ff);
    g_assert_cmphex(lsi_readl(qts, 0x5c), ==,
                    qpci_config_readl(dev, PCI_BASE_ADDRESS_2) & ~0x1fff);
    g_assert_cmphex(lsi_readl(qts, 0xa8), ==,
                    qpci_config_readb(dev, PCI_REVISION_ID) << 16 | 0x0012);
    lsi_writeb(qts, 0x1a, 0x00);
    g_assert_cmphex(lsi_readl(qts, 0x34), ==, 0x12345678);
    g_assert_cmphex(lsi_readl(qts, 0x5c), ==, 0x9abcdef0);
    g_assert_cmphex(lsi_readl(qts, 0xa8), ==, 0);

    g_free(dev);
    qtest_quit(qts);
}

static bool lsi_inta(QTestState *qts)
{
    return ia64_sapic_input(qts, IA64_IOSAPIC_BASE, 19);
}

/* Interrupt masking (LSI53C895A technical manual 2-45 to 2-47, 4-52). */
static void test_lsi_interrupts(void)
{
    QTestState *qts = ia64_vpc_start_lsi(NULL);
    QGenericPCIBus gbus;
    QPCIDevice *dev = lsi_find(&gbus, qts);

    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR, IA64_LSI_SCRIPT_INTERRUPT);
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 4, 0);

    lsi_writeb(qts, 0x39, IA64_LSI_DSTAT_SIR);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    g_assert_true(lsi_inta(qts));
    /* IRQD turns the pin off and on. */
    lsi_writeb(qts, 0x3b, 0x02);
    g_assert_false(lsi_inta(qts));
    lsi_writeb(qts, 0x3b, 0x00);
    g_assert_true(lsi_inta(qts));
    /* Neither the mask nor SYNC_IRQD deasserts IRQ/; the DSTAT read does. */
    lsi_writeb(qts, 0x39, 0);
    lsi_writeb(qts, 0x15, 1);
    g_assert_true(lsi_inta(qts));
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    g_assert_false(lsi_inta(qts));
    /* SYNC_IRQD holds back a new interrupt until it is cleared. */
    lsi_writeb(qts, 0x39, IA64_LSI_DSTAT_SIR);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 1, ==, 1);
    g_assert_false(lsi_inta(qts));
    lsi_writeb(qts, 0x15, 0);
    g_assert_true(lsi_inta(qts));
    lsi_readb(qts, IA64_LSI_REG_DSTAT);
    g_assert_false(lsi_inta(qts));

    /* A masked nonfatal condition does not set SIP, but posts in SIST1. */
    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND / 1000);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
    lsi_writeb(qts, 0x41, 0x02);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 2);
    g_assert_true(lsi_inta(qts));
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_SIST1), ==, 0x02);
    g_assert_false(lsi_inta(qts));

    /* Reading DSTAT clears it with an interrupt on the fly pending. */
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR, 0x98180000);
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 8, IA64_LSI_SCRIPT_INTERRUPT);
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 12, 0);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 7, ==, 5);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 7, ==, 4);
    g_assert_true(lsi_inta(qts));
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, IA64_LSI_ISTAT0_INTF);
    g_assert_false(lsi_inta(qts));

    g_free(dev);
    qtest_quit(qts);
}

/* SIST0 and SIST1 in one read cycle: one level of interrupts */
static uint16_t lsi_read_sist(QTestState *qts)
{
    return qtest_readw(qts, IA64_LSI_MMIO_BASE + IA64_LSI_REG_SIST0);
}

/* The length of a timer, by the steps of the virtual clock until it expires. */
static int64_t lsi_time_gen(QTestState *qts, uint8_t stime1)
{
    int64_t start = qtest_clock_step(qts, 1);
    int64_t now;

    lsi_writeb(qts, 0x49, 0);
    lsi_writeb(qts, 0x49, stime1);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    do {
        now = qtest_clock_step_next(qts);
    } while (!(lsi_readb(qts, IA64_LSI_REG_SIST1) & 0x02));
    return now - start;
}

/* A disk that keeps a command while the test wants it to. */
#define IA64_LSI_SLOW_DISK \
    "-drive driver=raw,file.driver=blkdebug,file.image.driver=null-co," \
        "file.image.read-zeroes=on,file.image.size=1048576,if=none,id=slow " \
    "-device scsi-hd,drive=slow,bus=scsi.0,scsi-id=0 "

static QTestState *lsi_start_slow_disk(const char *extra_args)
{
    static const uint8_t test_unit_ready[6] = { 0 };
    g_autofree char *args = g_strconcat(IA64_LSI_SLOW_DISK, extra_args, NULL);
    QTestState *qts = ia64_vpc_start_lsi(args);
    uint8_t status;

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                         sizeof(test_unit_ready), &status));
    return qts;
}

/*
 * Start a command that waits at blkdebug's @event.  The next instruction, whose
 * address this returns, is @move, or Wait Disconnect after two message bytes if
 * @move is zero; an interrupt ends the script.  Only without @move the IDENTIFY
 * message lets the target disconnect.
 */
static uint32_t lsi_start_slow_command(QTestState *qts, const char *event,
                                       const uint8_t *cdb, uint32_t move)
{
    uint32_t addr = IA64_LSI_SCRIPT_ADDR;
    uint32_t next;

    g_free(qtest_hmp(qts, "qemu-io slow \"break %s A\"", event));
    qtest_writeb(qts, IA64_LSI_MSGOUT_ADDR, move ? 0x80 : 0xc0);
    qtest_memwrite(qts, IA64_LSI_CDB_ADDR, cdb, 10);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                          IA64_LSI_MSGOUT_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_CMD, 10),
                          IA64_LSI_CDB_ADDR);
    next = addr;
    if (move) {
        lsi_write_script_insn(qts, &addr, move, IA64_LSI_BUFFER_ADDR);
    } else {
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 2),
                              IA64_LSI_COMPLETE_ADDR);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_DISCONNECT, 0);
    }
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    return next;
}

/* Let the command end, and wait for the bits of @istat0. */
static void lsi_end_slow_command(QTestState *qts, uint8_t istat0)
{
    unsigned int i;

    g_free(qtest_hmp(qts, "qemu-io slow \"resume A\""));
    for (i = 0; i < 1000; i++) {
        if ((lsi_readb(qts, IA64_LSI_REG_ISTAT0) & istat0) == istat0) {
            return;
        }
        g_usleep(1000);
    }
    g_assert_not_reached();
}

/*
 * The general purpose timer (STIME1, 4-87) and the handshake-to-handshake
 * timer (STIME0, 4-85).
 */
static void test_lsi_timers(void)
{
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    static const uint8_t synchronize_cache[10] = { 0x35 };
    /* The periods at 20 MHz, the clock of the manual's table, in ns */
    static const struct {
        uint8_t scntl3;
        uint8_t stest1;
        uint8_t stime1;
        int64_t ns;
    } times[] = {
        { 0x03, 0x00, 0x01, 144667 },       /* 40 MHz / 2 */
        { 0x07, 0x0c, 0x01, 144667 },       /* 160 MHz / 8 */
        { 0x07, 0x08, 0x01, 578667 },       /* the quadrupler not selected */
        { 0x04, 0x00, 0x08, 27776000 },     /* 40 MHz / 3 */
        { 0x03, 0x00, 0x21, 144667 * 16 },
        { 0x03, 0x00, 0x0f, 2370219 * 1000LL },
        { 0x03, 0x00, 0x2f, 37923499 * 1000LL },
    };
    QTestState *qts = ia64_vpc_start_lsi(NULL);
    QGenericPCIBus gbus;
    QPCIDevice *dev = lsi_find(&gbus, qts);
    uint32_t next;
    unsigned int i;

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    for (i = 0; i < ARRAY_SIZE(times); i++) {
        int64_t ns;

        lsi_writeb(qts, 0x03, times[i].scntl3);
        lsi_writeb(qts, 0x4d, times[i].stest1);
        ns = lsi_time_gen(qts, times[i].stime1);
        g_assert_cmpint(ns, >, times[i].ns - times[i].ns / 1000);
        g_assert_cmpint(ns, <, times[i].ns + times[i].ns / 1000);
    }

    /* It expires once, and only a write of zero starts or stops it. */
    lsi_writeb(qts, 0x03, 0x03);
    lsi_time_gen(qts, 0x01);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    lsi_writeb(qts, 0x49, 0x00);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, 100000);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, 100000);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0200);
    lsi_writeb(qts, 0x49, 0x00);
    lsi_writeb(qts, 0x49, 0x01);
    lsi_writeb(qts, 0x49, 0x00);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    lsi_writeb(qts, 0x49, 0x01);
    lsi_software_reset(qts);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);

    /* Masked, the timer leaves the SCRIPTS alone; enabled, it stops them. */
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR, 0x50000000);
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 4, 0);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0200);
    lsi_writeb(qts, 0x41, 0x02);
    lsi_writeb(qts, 0x49, 0x00);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x00);
    g_assert_true(lsi_inta(qts));
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0200);
    g_assert_false(lsi_inta(qts));
    g_free(dev);
    qtest_quit(qts);

    /*
     * The target takes longer for its data than the handshake-to-handshake
     * time.  A new start of the SCRIPTS still waits for them.
     */
    qts = lsi_start_slow_disk(NULL);
    lsi_writeb(qts, 0x03, 0x03);
    lsi_writeb(qts, 0x41, 0x01);
    lsi_writeb(qts, 0x48, 0x1c);
    next = lsi_start_slow_command(qts, "read_aio", read,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512));
    qtest_clock_step(qts, 100000);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
    qtest_clock_step(qts, 100000);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x00);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0100);
    lsi_writel(qts, IA64_LSI_REG_DSP, next);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
    lsi_end_slow_command(qts, 0x01);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    qtest_quit(qts);

    /* Without a data phase; the timer does not start again on a free bus. */
    qts = lsi_start_slow_disk(NULL);
    lsi_writeb(qts, 0x03, 0x03);
    lsi_writeb(qts, 0x41, 0x03);
    lsi_writeb(qts, 0x48, 0x1c);
    next = lsi_start_slow_command(qts, "flush_to_os", synchronize_cache,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1));
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0100);
    g_assert_cmphex(lsi_readl(qts, IA64_LSI_REG_DSP), ==, next);
    lsi_writel(qts, IA64_LSI_REG_DSP, next);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0200);
    g_assert_cmphex(lsi_readl(qts, IA64_LSI_REG_DSP), ==, next);
    lsi_writel(qts, IA64_LSI_REG_DSP, next);
    lsi_end_slow_command(qts, 0x01);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    lsi_writeb(qts, 0x01, 0x08);
    lsi_writeb(qts, 0x01, 0x00);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0002);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);

    /* HTHBA starts it with the selection, before the first handshake. */
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 8, IA64_LSI_SCRIPT_INTERRUPT);
    for (i = 0; i < 2; i++) {
        lsi_writeb(qts, 0x49, i ? 0x40 : 0x00);
        lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                        0x80 | IA64_LSI_DSTAT_SIR);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        g_assert_cmphex(lsi_read_sist(qts), ==, i ? 0x0100 : 0);
        lsi_writeb(qts, 0x01, 0x08);
        lsi_writeb(qts, 0x01, 0x00);
        g_assert_cmphex(lsi_read_sist(qts), ==, 0x0002);
    }
    qtest_quit(qts);
}

/* The selection of target 5, which is not there, takes 144.7 + 200 us. */
static void lsi_select_absent(QTestState *qts, uint32_t insn, uint32_t arg)
{
    uint32_t addr = IA64_LSI_SCRIPT_ADDR;

    lsi_writeb(qts, 0x03, 0x03);
    lsi_writeb(qts, 0x48, 0x01);
    lsi_writeb(qts, 0x34, 0x00);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT | 5 << 16, 0);
    lsi_write_script_insn(qts, &addr, 0x78345a00, 0);   /* 5Ah to SCRATCHA */
    lsi_write_script_insn(qts, &addr, insn, arg);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    /* The SCRIPTS go on when the arbitration is won. */
    g_assert_cmphex(lsi_readb(qts, 0x34), ==, 0x5a);
}

/*
 * The timer test mode (STEST3 TTM, 4-94) starts all three timers and makes
 * their periods much shorter.  The manual has no value for these: here 100 ms
 * are enough for periods of 2.4 and 37.9 s.
 */
static void test_lsi_timer_test_mode(void)
{
    static const struct {
        uint8_t stime0;
        uint8_t stime1;
        uint16_t sist;
        bool fatal;
    } timers[] = {
        { 0x00, 0x2f, 0x0200, false },
        { 0xf0, 0x10, 0x0100, false },
        { 0x0f, 0x00, 0x0400, true },
    };
    const int64_t test_time = 100 * 1000000LL;
    QTestState *qts = ia64_vpc_start_lsi(NULL);
    QGenericPCIBus gbus;
    QPCIDevice *dev = lsi_find(&gbus, qts);
    unsigned int i;

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    lsi_writeb(qts, 0x03, 0x03);

    /* A period of zero disables a timer. */
    lsi_writeb(qts, 0x4f, 0x04);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    lsi_writeb(qts, 0x4f, 0x00);

    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR, 0x50000000);    /* Wait Reselect */
    qtest_writel(qts, IA64_LSI_SCRIPT_ADDR + 4, 0);
    for (i = 0; i < 2 * ARRAY_SIZE(timers); i++) {
        unsigned int n = i / 2;
        bool enabled = i % 2;
        bool stop = enabled || timers[n].fatal;

        lsi_writeb(qts, 0x41, enabled ? 0x07 : 0x00);
        lsi_writeb(qts, 0x48, timers[n].stime0);
        lsi_writeb(qts, 0x49, timers[n].stime1);
        lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
        qtest_clock_step(qts, test_time);
        g_assert_cmphex(lsi_read_sist(qts), ==, 0);
        lsi_writeb(qts, 0x4f, 0x04);
        g_assert_cmphex(lsi_readb(qts, 0x4f), ==, 0x04);
        g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
        qtest_clock_step(qts, test_time);
        g_assert_cmphex(lsi_readb(qts, 0x15), ==, stop ? 0x00 : 0x02);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 0x02, ==,
                        stop ? 0x02 : 0);
        g_assert_cmpint(lsi_inta(qts), ==, enabled);
        g_assert_cmphex(lsi_read_sist(qts), ==, timers[n].sist);
        g_assert_false(lsi_inta(qts));

        /* Only the change of the bit starts the timer again. */
        lsi_writeb(qts, 0x4f, 0x84);
        qtest_clock_step(qts, 60 * NANOSECONDS_PER_SECOND);
        g_assert_cmphex(lsi_read_sist(qts), ==, 0);
        lsi_writeb(qts, 0x4f, 0x00);
        lsi_writeb(qts, 0x4f, 0x04);
        qtest_clock_step(qts, test_time);
        g_assert_cmphex(lsi_read_sist(qts), ==, timers[n].sist);

        /* A period of zero stops it. */
        lsi_writeb(qts, 0x4f, 0x00);
        lsi_writeb(qts, 0x4f, 0x04);
        lsi_writeb(qts, 0x48, 0x00);
        lsi_writeb(qts, 0x49, 0x00);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        g_assert_cmphex(lsi_read_sist(qts), ==, 0);
        lsi_writeb(qts, 0x4f, 0x00);
    }

    /* Without the mode, a free bus and no selection stop these two. */
    lsi_writeb(qts, 0x48, 0xff);
    lsi_writeb(qts, 0x4f, 0x04);
    lsi_writeb(qts, 0x4f, 0x00);
    qtest_clock_step(qts, 60 * NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);

    /* A selection that is under way ends sooner, and with UDC. */
    lsi_software_reset(qts);
    lsi_select_absent(qts, IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                      IA64_LSI_MSGOUT_ADDR);
    lsi_writeb(qts, 0x48, 0x0f);
    qtest_clock_step(qts, test_time);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
    lsi_writeb(qts, 0x4f, 0x04);
    qtest_clock_step(qts, test_time);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x00);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0404);
    g_free(dev);
    qtest_quit(qts);
}

/* A command with a data phase, or without one if the drive ends it. */
static uint8_t lsi_run_data(QTestState *qts, unsigned int phase,
                            const uint8_t *cdb, size_t cdb_len, uint32_t size)
{
    uint32_t addr = IA64_LSI_SCRIPT_ADDR;

    qtest_writeb(qts, IA64_LSI_MSGOUT_ADDR, 0x80);
    qtest_memwrite(qts, IA64_LSI_CDB_ADDR, cdb, cdb_len);
    qtest_writeb(qts, IA64_LSI_STATUS_ADDR, 0xff);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                          IA64_LSI_MSGOUT_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_CMD, cdb_len),
                          IA64_LSI_CDB_ADDR);
    /* JUMP, WHEN NOT the data phase, over the move */
    lsi_write_script_insn(qts, &addr, 0x80030000 | phase << 24, addr + 16);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_MOVE(phase, size),
                          IA64_LSI_BUFFER_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                          IA64_LSI_STATUS_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                          IA64_LSI_COMPLETE_ADDR);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_DISCONNECT, 0);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    g_assert_cmphex(lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR), ==,
                    IA64_LSI_DSTAT_SIR);
    return qtest_readb(qts, IA64_LSI_STATUS_ADDR);
}

static uint8_t lsi_run_data_in(QTestState *qts, const uint8_t *cdb,
                               size_t cdb_len, void *data, uint32_t size)
{
    uint8_t status = lsi_run_data(qts, IA64_LSI_PHASE_DI, cdb, cdb_len, size);

    qtest_memread(qts, IA64_LSI_BUFFER_ADDR, data, size);
    return status;
}

static void lsi_expect_sense(QTestState *qts, const uint8_t *cdb,
                             size_t cdb_len, uint8_t key, uint8_t asc)
{
    static const uint8_t request_sense[6] = { 0x03, 0, 0, 0, 18 };
    uint8_t reply[18];

    g_assert_cmphex(lsi_run_data_in(qts, cdb, cdb_len, reply, 1), ==, 0x02);
    g_assert_cmphex(lsi_run_data_in(qts, request_sense,
                                    sizeof(request_sense), reply,
                                    sizeof(reply)), ==, 0);
    g_assert_cmphex(reply[2] & 0xf, ==, key);
    g_assert_cmphex(reply[12], ==, asc);
}

/*
 * READ CD and READ CD MSF of a SCSI drive return the same fields as the ATAPI
 * drive's (MMC-3 5.17), here from sectors with data of their own.
 */
static void test_scsi_read_cd(void)
{
    static const struct {
        uint8_t fields;
        uint16_t size;
        uint16_t offset;
    } forms[] = {
        { 0x10, 2048, 16 },
        { 0xf8, 2352, 0 },
        { 0x18, 2336, 16 },
        { 0x20, 4, 12 },
        { 0x12, 2342, 16 },
    };
    static const uint8_t test_unit_ready[6] = { 0 };
    static const uint8_t none[12] = { 0xbe, 0, 0, 0, 0, 0, 0, 0, 1, 0x40 };
    static const uint8_t sub_channel[12] = { 0xbe, 0, 0, 0, 0, 0, 0, 0, 1,
                                             0x10, 1 };
    static const uint8_t cd_da[12] = { 0xbe, 0x04, 0, 0, 0, 0, 0, 0, 1, 0x10 };
    static const uint8_t range[12] = { 0xbe, 0, 0, 0, 0, 0x4f, 0, 0, 2, 0x10 };
    static const uint8_t msf[12] = { 0xb9, 0, 0, 0, 2, 9, 0, 2, 12, 0xf8 };
    static const uint8_t msf_order[12] = { 0xb9, 0, 0, 0, 2, 9, 0, 2, 8,
                                           0xf8 };
    g_autofree char *image = NULL;
    g_autofree char *args = NULL;
    g_autofree uint8_t *disc = g_malloc(80 * 2048);
    uint8_t data[3 * 2352], raw[3 * 2352], reply[1];
    QTestState *qts;
    unsigned int i, j;
    int fd;

    for (i = 0; i < 80 * 2048; i++) {
        disc[i] = i / 2048 * 7 + i;
    }
    fd = g_file_open_tmp("ia64-read-cd-XXXXXX.iso", &image, NULL);
    g_assert_cmpint(fd, >=, 0);
    g_assert_cmpint(qemu_write_full(fd, disc, 80 * 2048), ==, 80 * 2048);
    close(fd);

    args = g_strdup_printf("-drive if=none,id=cd0,media=cdrom,format=raw,"
                           "file=%s "
                           "-device scsi-cd,drive=cd0,bus=scsi.0,scsi-id=0",
                           image);
    qts = ia64_vpc_start_lsi(args);
    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    lsi_run_data_in(qts, test_unit_ready, sizeof(test_unit_ready), reply, 1);

    /* LBA 9 to 11 are 00:02:09 to 00:02:11. */
    g_assert_cmphex(lsi_run_data_in(qts, msf, sizeof(msf), raw, sizeof(raw)),
                    ==, 0);
    for (j = 0; j < 3; j++) {
        const uint8_t *sector = raw + j * 2352;

        g_assert_cmphex(ldl_be_p(sector), ==, 0x00ffffff);
        g_assert_cmphex(ldl_be_p(sector + 12), ==,
                        0x00020001 | (j ? 0x10 + j - 1 : 0x09) << 8);
        g_assert_cmpmem(sector + 16, 2048, disc + (9 + j) * 2048, 2048);
    }

    for (i = 0; i < ARRAY_SIZE(forms); i++) {
        const uint8_t cdb[12] = { 0xbe, 0x08, 0, 0, 0, 9, 0, 0, 3,
                                  forms[i].fields };
        unsigned int size = forms[i].fields & 0x02 ? 2048 : forms[i].size;

        g_assert_cmphex(lsi_run_data_in(qts, cdb, sizeof(cdb), data,
                                        3 * forms[i].size), ==, 0);
        for (j = 0; j < 3; j++) {
            const uint8_t *sector = data + j * forms[i].size;

            g_assert_cmpmem(sector, size, raw + j * 2352 + forms[i].offset,
                            size);
            g_assert_true(buffer_is_zero(sector + size, forms[i].size - size));
        }
    }

    g_assert_cmphex(lsi_run_data_in(qts, none, sizeof(none), reply, 1), ==, 0);
    lsi_expect_sense(qts, sub_channel, 12, 0x05, 0x24);
    lsi_expect_sense(qts, cd_da, 12, 0x05, 0x64);
    lsi_expect_sense(qts, range, 12, 0x05, 0x21);
    lsi_expect_sense(qts, msf_order, 12, 0x05, 0x24);
    qtest_quit(qts);
    g_assert_cmpint(g_unlink(image), ==, 0);
}

/*
 * A drive with random readable media lets the host change TB, RC, PER, DTE and
 * DCR of the error recovery page, and takes 0 for all of them (MMC-3 6.4.3.6).
 */
static void test_scsi_cd_error_page(void)
{
    static const uint8_t test_unit_ready[6] = { 0 };
    static const uint8_t select[6] = { 0x15, 0x10, 0, 0, 16, 0 };
    static const uint8_t request_sense[6] = { 0x03, 0, 0, 0, 18 };
    static const struct {
        uint8_t page[4];        /* bytes 2, 3 and 8, and the status */
    } writes[] = {
        { { 0x00, 0x00, 0, 0x00 } },
        { { 0x37, 0xff, 0, 0x00 } },
        { { 0x80, 0x05, 0, 0x00 } },
        { { 0x00, 0x01, 1, 0x02 } },    /* the write retry count */
        { { 0x40, 0x01, 0, 0x02 } },    /* ARRE */
    };
    uint8_t sense[6] = { 0x1a, 0, 0, 0, 16, 0 };
    uint8_t want[2] = { 0x80, 0x20 }, reply[18];
    QTestState *qts = ia64_vpc_start_lsi(
        "-device scsi-cd,bus=scsi.0,scsi-id=0");
    unsigned int i;

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    lsi_run_data_in(qts, test_unit_ready, sizeof(test_unit_ready), reply, 1);
    sense[2] = 0x41;
    g_assert_cmphex(lsi_run_data_in(qts, sense, 6, reply, 16), ==, 0);
    g_assert_cmphex(ldl_be_p(reply + 4), ==, 0x010ab7ff);
    for (i = 0; i <= ARRAY_SIZE(writes); i++) {
        uint8_t list[16] = { [4] = 0x01, [5] = 0x0a };

        sense[2] = 0x01;
        g_assert_cmphex(lsi_run_data_in(qts, sense, 6, reply, 16), ==, 0);
        g_assert_cmpmem(reply + 6, 2, want, 2);
        g_assert_true(buffer_is_zero(reply + 8, 8));
        sense[2] = 0x81;
        g_assert_cmphex(lsi_run_data_in(qts, sense, 6, reply, 16), ==, 0);
        g_assert_cmphex(lduw_be_p(reply + 6), ==, 0x8020);
        if (i == ARRAY_SIZE(writes)) {
            break;
        }
        list[6] = writes[i].page[0];
        list[7] = writes[i].page[1];
        list[12] = writes[i].page[2];
        qtest_memwrite(qts, IA64_LSI_BUFFER_ADDR, list, sizeof(list));
        g_assert_cmphex(lsi_run_data(qts, IA64_LSI_PHASE_DO, select, 6, 16),
                        ==, writes[i].page[3]);
        if (writes[i].page[3]) {
            g_assert_cmphex(lsi_run_data_in(qts, request_sense, 6, reply, 18),
                            ==, 0);
            g_assert_cmphex(reply[2] & 0xf, ==, 0x05);
            g_assert_cmphex(reply[12], ==, 0x26);
        } else {
            memcpy(want, &list[6], 2);
        }
    }
    /* A bus reset brings the defaults back. */
    lsi_writeb(qts, 0x01, 0x08);
    lsi_writeb(qts, 0x01, 0x00);
    lsi_read_sist(qts);
    lsi_run_data_in(qts, test_unit_ready, sizeof(test_unit_ready), reply, 1);
    sense[2] = 0x01;
    g_assert_cmphex(lsi_run_data_in(qts, sense, 6, reply, 16), ==, 0);
    g_assert_cmphex(lduw_be_p(reply + 6), ==, 0x8020);
    qtest_quit(qts);
}

/* The selection time-out (LSI53C895A technical manual 4-22, 4-86 and 5-16) */
static void test_lsi_selection(void)
{
    static const uint8_t test_unit_ready[6] = { 0 };
    static const struct {
        uint32_t insn;
        uint32_t arg;
    } waits[] = {
        { IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1), IA64_LSI_MSGOUT_ADDR },
        { 0x9e030000, 0 },              /* INT, WHEN NOT MSG_OUT */
        { IA64_LSI_SCRIPT_SELECT, 0 },
        { IA64_LSI_SCRIPT_DISCONNECT, 0 },
        { 0x50000000, 0 },              /* Wait Reselect */
    };
    QTestState *qts = ia64_vpc_start_lsi(
        "-device scsi-cd,bus=scsi.0,scsi-id=0");
    uint8_t status;
    unsigned int i;

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    for (i = 0; i < ARRAY_SIZE(waits); i++) {
        lsi_select_absent(qts, waits[i].insn, waits[i].arg);
        g_assert_cmphex(lsi_readb(qts, 0x01) & 0x10, ==, 0x10);
        g_assert_cmphex(lsi_readb(qts, 0x0b), ==, 0x18);
        g_assert_cmphex(lsi_readb(qts, 0x0d) & 0x04, ==, 0x04);
        qtest_clock_step(qts, 344000);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0);
        g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
        g_assert_cmphex(lsi_read_sist(qts), ==, 0);
        qtest_clock_step(qts, 1000);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x02);
        g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x00);
        g_assert_cmphex(lsi_read_sist(qts), ==, 0x0404);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==, 0x80);
        g_assert_cmphex(lsi_readl(qts, IA64_LSI_REG_DSP), ==,
                        IA64_LSI_SCRIPT_ADDR + 24);
        g_assert_cmphex(lsi_readb(qts, 0x01) & 0x10, ==, 0);
        g_assert_cmphex(lsi_readb(qts, 0x0b), ==, 0);
    }

    /* The SCRIPTS end before the selection, or never. */
    lsi_select_absent(qts, IA64_LSI_SCRIPT_INTERRUPT, 0);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    qtest_clock_step(qts, 345000);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0404);
    lsi_select_absent(qts, 0x80880000, 0xfffff8);       /* JUMP to itself */
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
    qtest_clock_step(qts, 345000);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x00);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0404);

    /* A period of zero disables the time-out. */
    lsi_select_absent(qts, waits[0].insn, waits[0].arg);
    lsi_writeb(qts, 0x48, 0x00);
    qtest_clock_step(qts, 100 * NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    lsi_writeb(qts, 0x48, 0x01);
    qtest_clock_step(qts, 345000);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0404);

    /* An abort, a bus reset or a software reset ends the selection. */
    for (i = 0; i < 3; i++) {
        lsi_select_absent(qts, waits[0].insn, waits[0].arg);
        if (i == 0) {
            lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x80);
            lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x00);
            g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==, 0x90);
        } else if (i == 1) {
            lsi_writeb(qts, 0x01, 0x08);
            lsi_writeb(qts, 0x01, 0x00);
            g_assert_cmphex(lsi_read_sist(qts), ==, 0x0002);
        } else {
            lsi_software_reset(qts);
        }
        g_assert_cmphex(lsi_readb(qts, 0x01) & 0x10, ==, 0);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0);
        g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                             sizeof(test_unit_ready),
                                             &status));
    }
    qtest_quit(qts);
}

/* Stacked interrupts (LSI53C895A technical manual 2.2.16.5) */
static void test_lsi_stacked_interrupts(void)
{
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    QTestState *qts = ia64_vpc_start_lsi(NULL);
    QGenericPCIBus gbus;
    QPCIDevice *dev = lsi_find(&gbus, qts);

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    /* The bus reset and the abort wait behind the timer's interrupt. */
    lsi_writeb(qts, 0x39, 0x7d);
    lsi_writeb(qts, 0x40, 0x8f);
    lsi_writeb(qts, 0x41, 0x02);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    lsi_writeb(qts, 0x01, 0x08);
    lsi_writeb(qts, 0x01, 0x00);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x80);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x00);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 2);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==, 0x80);
    /* A read of the register without the condition clears nothing. */
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_SIST0), ==, 0);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 2);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0200);
    /* The second level holds both. */
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 3);
    g_assert_true(lsi_inta(qts));
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0002);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 1);
    g_assert_true(lsi_inta(qts));
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==, 0x90);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
    g_assert_false(lsi_inta(qts));

    /* A masked nonfatal condition starts no stack. */
    lsi_writeb(qts, 0x41, 0x00);
    lsi_writeb(qts, 0x49, 0x00);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
    lsi_writeb(qts, 0x01, 0x08);
    lsi_writeb(qts, 0x01, 0x00);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0202);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);

    /* The software reset clears both levels. */
    lsi_writeb(qts, 0x01, 0x08);
    lsi_writeb(qts, 0x01, 0x00);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x80);
    lsi_software_reset(qts);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==, 0x80);
    g_assert_false(lsi_inta(qts));
    g_free(dev);
    qtest_quit(qts);

    /* The target reselects while the interrupt of the SCRIPTS is pending. */
    qts = lsi_start_slow_disk(
        "-global lsi53c895a.disconnect-on-data-wait=on");
    lsi_writeb(qts, 0x04, 0x47);
    lsi_writeb(qts, 0x40, 0x10);
    lsi_start_slow_command(qts, "read_aio", read, 0);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x01);
    lsi_end_slow_command(qts, 0x08);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x09);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x0a);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0010);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x08);
    qtest_quit(qts);
}

/*
 * A snapshot keeps the stacked interrupts, the rest of a timer's time and a
 * selection.
 */
/* The command that the test keeps has ended, but the SCRIPTS may not know. */
static void lsi_end_slow_command_unseen(QTestState *qts)
{
    g_free(qtest_hmp(qts, "qemu-io slow \"resume A\""));
    g_free(qtest_hmp(qts, "qemu-io slow \"aio_flush\""));
}

static uint32_t lsi_wait_interrupt(QTestState *qts)
{
    unsigned int i;

    for (i = 0; i < 1000 && !(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3); i++) {
        g_usleep(1000);
    }
    return (lsi_readb(qts, IA64_LSI_REG_DSTAT) & 0x7f) |
           lsi_read_sist(qts) << 8;
}

#define IA64_LSI_SCRIPT_RESELECT     0x50000000U
#define IA64_LSI_SCRIPT_SET_ATN      0x58000008U
#define IA64_LSI_SCRIPT_WRITE_REG(reg, value) \
    (0x78000000U | (reg) << 16 | (value) << 8)
#define IA64_LSI_MESSAGE_ADDR        0x00110050U

static void lsi_check_target(QTestState *qts, uint8_t expected)
{
    static const uint8_t test_unit_ready[6] = { 0 };
    uint8_t status;

    g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                         sizeof(test_unit_ready), &status));
    g_assert_cmphex(status, ==, expected);
}

/*
 * The CPU stops the SCRIPTS and clears CON while a target prepares the status.
 * Select waits until that target leaves the bus (5-16).
 */
static void test_lsi_select_busy(void)
{
    static const uint8_t synchronize_cache[10] = { 0x35 };
    QTestState *qts = lsi_start_slow_disk(NULL);

    lsi_start_slow_command(qts, "flush_to_os", synchronize_cache,
                           IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1));
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x80);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==, 0x90);
    lsi_writeb(qts, 0x01, 0);

    /* TEST UNIT READY */
    qtest_memset(qts, IA64_LSI_CDB_ADDR, 0, 10);
    qtest_writeb(qts, IA64_LSI_BUFFER_ADDR, 0xaa);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
    g_assert_cmphex(qtest_readb(qts, IA64_LSI_BUFFER_ADDR), ==, 0xaa);
    lsi_end_slow_command(qts, 0x01);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    g_assert_cmphex(qtest_readb(qts, IA64_LSI_BUFFER_ADDR), ==, 0);

    /* No target answers while the chip asserts SCSI RST/. */
    lsi_software_reset(qts);
    lsi_writeb(qts, 0x48, 0x01);
    lsi_writeb(qts, 0x01, 0x08);
    lsi_read_sist(qts);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0404);
    lsi_writeb(qts, 0x01, 0);
    lsi_check_target(qts, 2);
    lsi_check_target(qts, 0);
    qtest_quit(qts);
}

/* A message between two phases of a command, and messages that are too short */
static void test_lsi_messages(void)
{
    static const struct {
        uint8_t bytes[4];
        uint8_t len;
    } incomplete[] = {
        { { 0x20 }, 1 }, { { 0x21 }, 1 }, { { 0x22 }, 1 }, { { 0x01 }, 1 },
        { { 0x01, 0x03, 0x01 }, 3 }, { { 0x01, 0x02, 0x03 }, 3 },
        { { 0x01, 0x06, 0x04, 0x0a }, 4 },
    };
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    QTestState *qts = lsi_start_slow_disk(NULL);
    unsigned int i;

    for (i = 0; i < 2; i++) {
        uint32_t addr = IA64_LSI_SCRIPT_ADDR;

        if (i) {
            qtest_memset(qts, IA64_LSI_CDB_ADDR, 0, 10);
        } else {
            qtest_memwrite(qts, IA64_LSI_CDB_ADDR, read, sizeof(read));
        }
        qtest_writeb(qts, IA64_LSI_MESSAGE_ADDR, 0x08);     /* NO OPERATION */
        qtest_memset(qts, IA64_LSI_BUFFER_ADDR, 0xaa, 512);
        qtest_writeb(qts, IA64_LSI_STATUS_ADDR, 0xaa);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                              IA64_LSI_MSGOUT_ADDR);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_CMD, 10),
                              IA64_LSI_CDB_ADDR);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SET_ATN, 0);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                              IA64_LSI_MESSAGE_ADDR);
        if (!i) {
            lsi_write_script_insn(qts, &addr,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512),
                                  IA64_LSI_BUFFER_ADDR);
        }
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                              IA64_LSI_STATUS_ADDR);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                              IA64_LSI_COMPLETE_ADDR);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_DISCONNECT, 0);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
        g_assert_cmphex(lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR), ==,
                        IA64_LSI_DSTAT_SIR);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_STATUS_ADDR), ==, 0);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_BUFFER_ADDR + 511), ==,
                        i ? 0xaa : 0);
    }

    for (i = 0; i < ARRAY_SIZE(incomplete); i++) {
        uint32_t addr = IA64_LSI_SCRIPT_ADDR;

        qtest_memwrite(qts, IA64_LSI_MESSAGE_ADDR, incomplete[i].bytes, 4);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO,
                                                   incomplete[i].len),
                              IA64_LSI_MESSAGE_ADDR);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                              IA64_LSI_COMPLETE_ADDR);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
        g_assert_cmphex(lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR), ==,
                        IA64_LSI_DSTAT_SIR);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_COMPLETE_ADDR), ==, 7);
        lsi_software_reset(qts);
        lsi_check_target(qts, 0);
    }
    qtest_quit(qts);
}

/* A command that fails while its target is disconnected */
static void test_lsi_disconnected_error(void)
{
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    QTestState *qts = lsi_start_slow_disk(
        "-global lsi53c895a.disconnect-on-data-wait=on "
        "-set drive.slow.file.inject-error.0.event=read_aio "
        "-set drive.slow.file.inject-error.0.errno=5");
    unsigned int i;

    /*
     * The error comes before Wait Reselect, or after it, or the target
     * reselects at Wait Disconnect.
     */
    for (i = 0; i < 3; i++) {
        uint32_t addr = IA64_LSI_SCRIPT_ADDR + 0x100;
        uint32_t cause;

        lsi_start_slow_command(qts, "read_aio", read, 0);
        g_assert_cmphex(lsi_wait_interrupt(qts), ==, IA64_LSI_DSTAT_SIR);
        g_assert_cmphex(qtest_readw(qts, IA64_LSI_COMPLETE_ADDR), ==, 0x0402);

        qtest_writeb(qts, IA64_LSI_STATUS_ADDR, 0xaa);
        if (i == 2) {
            lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_DISCONNECT, 0);
        }
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_RESELECT, addr);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                              IA64_LSI_COMPLETE_ADDR);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                              IA64_LSI_STATUS_ADDR);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                              IA64_LSI_COMPLETE_ADDR);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_DISCONNECT, 0);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
        if (i == 1) {
            lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR + 0x100);
            g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
            lsi_end_slow_command_unseen(qts);
            cause = lsi_wait_interrupt(qts);
        } else {
            lsi_end_slow_command_unseen(qts);
            cause = lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR + 0x100);
        }
        g_assert_cmphex(cause, ==, IA64_LSI_DSTAT_SIR);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_STATUS_ADDR), ==, 2);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_COMPLETE_ADDR), ==, 0);
    }

    /* A software reset drops the status that nobody fetched. */
    lsi_start_slow_command(qts, "read_aio", read, 0);
    g_assert_cmphex(lsi_wait_interrupt(qts), ==, IA64_LSI_DSTAT_SIR);
    lsi_end_slow_command_unseen(qts);
    lsi_software_reset(qts);
    lsi_check_target(qts, 0);
    qtest_quit(qts);
}

#define IA64_LSI_SCRIPT_JUMP_IF(phase) (0x800a0000U | (phase) << 24)
#define IA64_LSI_STATUS_NONE         0xaa
#define IA64_LSI_UNTAGGED            -1
#define IA64_LSI_HEAD_OF_QUEUE       0x100
#define IA64_LSI_ORDERED             0x200
#define IA64_LSI_STAY_CONNECTED      0x400

/* Returns the status, or IA64_LSI_STATUS_NONE if the target queued @cdb. */
static uint8_t lsi_queue_command(QTestState *qts, uint8_t id, uint8_t lun,
                                 int tag, const uint8_t *cdb, uint8_t len)
{
    bool stay = tag >= 0 && (tag & IA64_LSI_STAY_CONNECTED);
    const uint8_t message[3] = { (stay ? 0x80 : 0xc0) | lun,
                                 0x20 + ((tag >> 8) & 3), tag };
    uint32_t addr = IA64_LSI_SCRIPT_ADDR;
    uint8_t status;

    qtest_memwrite(qts, IA64_LSI_MESSAGE_ADDR, message, sizeof(message));
    qtest_memwrite(qts, IA64_LSI_CDB_ADDR, cdb, len);
    qtest_writeb(qts, IA64_LSI_STATUS_ADDR, IA64_LSI_STATUS_NONE);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT | id << 16, 0);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO,
                                               tag < 0 ? 1 : 3),
                          IA64_LSI_MESSAGE_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_CMD, len),
                          IA64_LSI_CDB_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_JUMP_IF(IA64_LSI_PHASE_MI),
                          addr + 48);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_JUMP_IF(IA64_LSI_PHASE_ST),
                          addr + 16);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, cdb[4]),
                          IA64_LSI_BUFFER_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                          IA64_LSI_STATUS_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                          IA64_LSI_COMPLETE_ADDR);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 2),
                          IA64_LSI_COMPLETE_ADDR);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    g_assert_cmphex(lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR), ==,
                    IA64_LSI_DSTAT_SIR);
    status = qtest_readb(qts, IA64_LSI_STATUS_ADDR);
    if (status == IA64_LSI_STATUS_NONE) {
        /* SAVE DATA POINTER, DISCONNECT */
        g_assert_cmphex(qtest_readw(qts, IA64_LSI_COMPLETE_ADDR), ==, 0x0402);
    } else {
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_COMPLETE_ADDR), ==, 0);
    }
    return status;
}

static uint8_t lsi_queue_read(QTestState *qts, uint8_t id, int tag)
{
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };

    return lsi_queue_command(qts, id, 0, tag, read, sizeof(read));
}

/* Start a script that ends the next queued command. */
static void lsi_wait_reselect(QTestState *qts)
{
    uint32_t addr = IA64_LSI_SCRIPT_ADDR + 0x100;

    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_RESELECT, addr);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 3),
                          IA64_LSI_MESSAGE_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_JUMP_IF(IA64_LSI_PHASE_ST),
                          addr + 16);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512),
                          IA64_LSI_BUFFER_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                          IA64_LSI_STATUS_ADDR);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                          IA64_LSI_COMPLETE_ADDR);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR + 0x100);
}

/* Returns the tag of the command that ended. */
static uint8_t lsi_end_queued_command(QTestState *qts)
{
    g_assert_cmphex(lsi_wait_interrupt(qts), ==, IA64_LSI_DSTAT_SIR);
    g_assert_cmphex(qtest_readb(qts, IA64_LSI_STATUS_ADDR), ==, 0);
    return qtest_readb(qts, IA64_LSI_MESSAGE_ADDR + 2);
}

/* Returns the sense key and the additional sense code. */
static uint32_t lsi_request_sense(QTestState *qts)
{
    static const uint8_t request_sense[6] = { 0x03, 0, 0, 0, 18, 0 };

    g_assert_cmphex(lsi_queue_command(qts, 0, 0, IA64_LSI_UNTAGGED,
                                      request_sense, sizeof(request_sense)),
                    ==, 0);
    return (qtest_readb(qts, IA64_LSI_BUFFER_ADDR + 2) & 0x0f) << 16 |
           qtest_readb(qts, IA64_LSI_BUFFER_ADDR + 12) << 8 |
           qtest_readb(qts, IA64_LSI_BUFFER_ADDR + 13);
}

/*
 * A drive aborts the commands of an initiator that uses a tag twice, or that
 * mixes commands with and without a tag (Seagate SCSI manual 77738479, 4.10).
 */
static void test_lsi_overlapped_commands(void)
{
    static const struct {
        int queued;
        int added;
        uint32_t sense;
    } overlaps[] = {
        { 5, 5, 0x0b4d05 },
        { 0, 0, 0x0b4d00 },
        { 5, IA64_LSI_UNTAGGED, 0x0b4e00 },
        { IA64_LSI_UNTAGGED, 5, 0x0b4e00 },
        { IA64_LSI_UNTAGGED, IA64_LSI_UNTAGGED, 0x0b4e00 },
    };
    static const uint8_t test_unit_ready[6] = { 0 };
    static const uint8_t bad_read[10] = { 0x28, 0, 0x10, 0, 0, 0, 0, 0, 1, 0 };
    static const uint8_t inquiry[6] = { 0x12, 0, 0, 0, 36, 0 };
    QTestState *qts = lsi_start_slow_disk(
        "-global lsi53c895a.disconnect-on-data-wait=on "
        "-drive driver=null-co,read-zeroes=on,size=1048576,if=none,id=other "
        "-device scsi-hd,drive=other,bus=scsi.0,scsi-id=1");
    unsigned int i;

    g_assert_cmphex(lsi_queue_read(qts, 1, 9), ==, 2);  /* unit attention */
    g_assert_cmphex(lsi_queue_read(qts, 1, 9), ==, IA64_LSI_STATUS_NONE);

    for (i = 0; i < ARRAY_SIZE(overlaps); i++) {
        g_assert_cmphex(lsi_queue_read(qts, 0, overlaps[i].queued), ==,
                        IA64_LSI_STATUS_NONE);
        if (overlaps[i].queued >= 0) {
            g_assert_cmphex(lsi_queue_read(qts, 0, 6), ==,
                            IA64_LSI_STATUS_NONE);
        }
        g_assert_cmphex(lsi_queue_read(qts, 0, overlaps[i].added), ==, 2);
        g_assert_cmphex(lsi_request_sense(qts), ==, overlaps[i].sense);
        /* The queue is empty: a command without a tag is no overlap. */
        g_assert_cmphex(lsi_queue_command(qts, 0, 0, IA64_LSI_UNTAGGED,
                                          test_unit_ready,
                                          sizeof(test_unit_ready)), ==, 0);
    }

    /*
     * The sense data of a command can be read while others are queued, also
     * after a command for another logical unit.
     */
    g_assert_cmphex(lsi_queue_read(qts, 0, 7), ==, IA64_LSI_STATUS_NONE);
    for (i = 0; i < 2; i++) {
        g_assert_cmphex(lsi_queue_command(qts, 0, 0, 8, bad_read,
                                          sizeof(bad_read)), ==, 2);
        if (i) {
            g_assert_cmphex(lsi_queue_command(qts, 0, 1, IA64_LSI_UNTAGGED,
                                              inquiry, sizeof(inquiry)),
                            ==, 0);
            g_assert_cmphex(lsi_queue_command(qts, 0, 1, IA64_LSI_UNTAGGED,
                                              test_unit_ready,
                                              sizeof(test_unit_ready)),
                            ==, 2);
        }
        g_assert_cmphex(lsi_request_sense(qts), ==, 0x052100);
    }
    g_assert_cmphex(lsi_queue_read(qts, 0, 7), ==, 2);
    g_assert_cmphex(lsi_request_sense(qts), ==, 0x0b4d07);

    /* This holds for the next command only. */
    g_assert_cmphex(lsi_queue_read(qts, 0, 7), ==, IA64_LSI_STATUS_NONE);
    g_assert_cmphex(lsi_queue_command(qts, 0, 0, 8, bad_read,
                                      sizeof(bad_read)), ==, 2);
    g_assert_cmphex(lsi_queue_read(qts, 0, 8), ==, IA64_LSI_STATUS_NONE);
    g_assert_cmphex(lsi_queue_read(qts, 0, IA64_LSI_UNTAGGED), ==, 2);
    g_assert_cmphex(lsi_request_sense(qts), ==, 0x0b4e00);

    /* The other target kept its command. */
    g_assert_cmphex(lsi_queue_read(qts, 1, 9), ==, 2);
    qtest_quit(qts);
}

/*
 * An ordered command waits for the commands before it, and holds those after
 * it.  A head of queue command goes first (Seagate SCSI manual 77738479, 4.7.2).
 */
static void test_lsi_queue_tags(void)
{
    static const uint8_t synchronize_cache[10] = { 0x35 };
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 100, 0, 0, 1, 0 };
    g_autofree char *tmpdir = NULL;
    g_autofree char *path = NULL;
    g_autofree char *args = NULL;
    g_autoptr(GError) error = NULL;
    unsigned int i, tag;

    tmpdir = g_dir_make_tmp("ia64-lsi-tags-XXXXXX", &error);
    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "snapshot.qcow2", NULL);
    args = g_strdup_printf(
        "-set drive.slow.readonly=on -set drive.slow.rerror=stop "
        "-set drive.slow.file.inject-error.0.event=read_aio "
        "-set drive.slow.file.inject-error.0.errno=5 "
        "-set drive.slow.file.inject-error.0.sector=100 "
        "-set drive.slow.file.inject-error.0.once=on "
        "-global lsi53c895a.disconnect-on-data-wait=on "
        "-drive if=none,id=snap,format=qcow2,file=%s", path);

    /* The second time, the machine stops and goes on from a snapshot. */
    for (i = 0; i < (have_qemu_img() ? 2 : 1); i++) {
        QTestState *qts;

        if (i) {
            g_assert_true(mkimg(path, "qcow2", 64));
        }
        qts = lsi_start_slow_disk(
            i ? args : "-global lsi53c895a.disconnect-on-data-wait=on");
        g_free(qtest_hmp(qts, "qemu-io slow \"break read_aio A\""));
        g_assert_cmphex(lsi_queue_command(qts, 0, 0, 1, read, sizeof(read)),
                        ==, IA64_LSI_STATUS_NONE);
        g_assert_cmphex(lsi_queue_command(qts, 0, 0, IA64_LSI_ORDERED | 2,
                                          synchronize_cache,
                                          sizeof(synchronize_cache)),
                        ==, IA64_LSI_STATUS_NONE);
        g_assert_cmphex(lsi_queue_read(qts, 0, IA64_LSI_ORDERED | 3), ==,
                        IA64_LSI_STATUS_NONE);
        g_assert_cmphex(lsi_queue_read(qts, 0, 4), ==, IA64_LSI_STATUS_NONE);
        g_assert_cmphex(lsi_queue_read(qts, 0, IA64_LSI_HEAD_OF_QUEUE | 5),
                        ==, IA64_LSI_STATUS_NONE);
        lsi_wait_reselect(qts);
        g_assert_cmphex(lsi_end_queued_command(qts), ==, 5);

        lsi_wait_reselect(qts);
        g_usleep(20000);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
        g_free(qtest_hmp(qts, "qemu-io slow \"resume A\""));
        if (i) {
            g_autofree char *saved = NULL;
            g_autofree char *loaded = NULL;

            qtest_qmp_eventwait(qts, "STOP");
            saved = qtest_hmp(qts, "savevm tags");
            g_assert_cmpstr(saved, ==, "");
            loaded = qtest_hmp(qts, "loadvm tags");
            g_assert_cmpstr(loaded, ==, "");
            qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
        }
        for (tag = 1; tag <= 4; tag++) {
            g_assert_cmphex(lsi_end_queued_command(qts), ==, tag);
            if (tag < 4) {
                lsi_wait_reselect(qts);
            }
        }
        qtest_quit(qts);
    }
    g_unlink(path);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/* A target queues 64 commands (Seagate SCSI manual 77738479, pages 33, 48). */
/*
 * A target may disconnect only if the IDENTIFY message allows it, and then it
 * cannot queue a tagged command (Seagate 77738479 rev. J, 3.5.3.1 and 4.7.2).
 */
static void test_lsi_disconnect_privilege(void)
{
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    QTestState *qts = lsi_start_slow_disk(
        "-global lsi53c895a.disconnect-on-data-wait=on");

    lsi_start_slow_command(qts, "read_aio", read,
                           IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512));
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x08);
    lsi_end_slow_command(qts, 0x01);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==,
                    0x80 | IA64_LSI_DSTAT_SIR);
    lsi_software_reset(qts);
    lsi_check_target(qts, 0);

    g_free(qtest_hmp(qts, "qemu-io slow \"break read_aio A\""));
    g_assert_cmphex(lsi_queue_read(qts, 0, IA64_LSI_STAY_CONNECTED | 1), ==,
                    0x08);
    g_assert_cmphex(lsi_queue_read(qts, 0, 1), ==, IA64_LSI_STATUS_NONE);
    g_assert_cmphex(lsi_queue_read(qts, 0, IA64_LSI_STAY_CONNECTED | 2), ==,
                    0x08);
    g_free(qtest_hmp(qts, "qemu-io slow \"resume A\""));
    qtest_quit(qts);
}

static void test_lsi_queue_full(void)
{
    static const uint8_t abort[2] = { 0xc0, 0x06 };
    QTestState *qts = lsi_start_slow_disk(
        "-global lsi53c895a.disconnect-on-data-wait=on "
        "-drive driver=null-co,read-zeroes=on,size=1048576,if=none,id=other "
        "-device scsi-hd,drive=other,bus=scsi.0,scsi-id=1");
    uint32_t addr;
    unsigned int i;

    for (i = 0; i < 64; i++) {
        g_assert_cmphex(lsi_queue_read(qts, 0, i), ==, IA64_LSI_STATUS_NONE);
    }
    g_assert_cmphex(lsi_queue_read(qts, 0, 64), ==, 0x28);
    g_assert_cmphex(lsi_queue_read(qts, 0, 64), ==, 0x28);

    /* Each target has its own queue; the first answer is a unit attention. */
    g_assert_cmphex(lsi_queue_read(qts, 1, 64), ==, 2);
    g_assert_cmphex(lsi_queue_read(qts, 1, 64), ==, IA64_LSI_STATUS_NONE);

    /* The end of a command makes room for one. */
    lsi_wait_reselect(qts);
    lsi_end_queued_command(qts);
    g_assert_cmphex(lsi_readb(qts, 0x0a) & 0x0f, ==, 0);    /* SSID */
    g_assert_cmphex(lsi_queue_read(qts, 0, 64), ==, IA64_LSI_STATUS_NONE);
    g_assert_cmphex(lsi_queue_read(qts, 0, 65), ==, 0x28);

    /* ABORT empties the queue. */
    addr = IA64_LSI_SCRIPT_ADDR;
    qtest_memwrite(qts, IA64_LSI_MESSAGE_ADDR, abort, sizeof(abort));
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 2),
                          IA64_LSI_MESSAGE_ADDR);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    g_assert_cmphex(lsi_run_script(qts, IA64_LSI_SCRIPT_ADDR), ==,
                    IA64_LSI_DSTAT_SIR);
    for (i = 0; i < 64; i++) {
        g_assert_cmphex(lsi_queue_read(qts, 0, i), ==, IA64_LSI_STATUS_NONE);
    }
    g_assert_cmphex(lsi_queue_read(qts, 0, 64), ==, 0x28);
    qtest_quit(qts);
}

/*
 * The SCRIPTS go on when the disk has ended a read, and reset the bus or the
 * chip there.  A block move can also go to the operating registers.
 */
static void test_lsi_reset_in_script(void)
{
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    QTestState *qts = lsi_start_slow_disk(NULL);
    uint32_t addr;

    addr = lsi_start_slow_command(qts, "read_aio", read,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI,
                                                       512)) + 8;
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_WRITE_REG(0x01, 0x08),
                          0);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    lsi_end_slow_command(qts, 0x02);
    g_assert_cmphex(lsi_readb(qts, 0x01), ==, 0x08);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0002);
    lsi_writeb(qts, 0x01, 0);
    lsi_check_target(qts, 2);

    addr = lsi_start_slow_command(qts, "read_aio", read,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI,
                                                       512)) + 8;
    lsi_write_script_insn(qts, &addr,
                          IA64_LSI_SCRIPT_WRITE_REG(IA64_LSI_REG_ISTAT0, 0x40),
                          0);
    lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);
    lsi_end_slow_command(qts, 0x40);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0), ==, 0x40);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0);
    lsi_check_target(qts, 0);

    /* 512 bytes of zero start the SCRIPTS at 0 through DSP. */
    addr = lsi_start_slow_command(qts, "read_aio", read,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI,
                                                       512));
    qtest_writel(qts, addr + 4, IA64_LSI_MMIO_BASE);
    lsi_end_slow_command_unseen(qts);
    lsi_software_reset(qts);
    lsi_check_target(qts, 0);
    qtest_quit(qts);
}

/* A snapshot while the disk still has to do a command, or has done it */
static void test_lsi_savevm_command(void)
{
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 100, 0, 0, 1, 0 };
    static const uint8_t bad_read[10] = { 0x28, 0, 0x10, 0, 0, 0, 0, 0, 1, 0 };
    g_autofree char *tmpdir = NULL;
    g_autofree char *path = NULL;
    g_autofree char *args = NULL;
    g_autoptr(GError) error = NULL;
    unsigned int i;

    if (!have_qemu_img()) {
        g_test_skip("qemu-img is required for internal snapshot testing");
        return;
    }
    tmpdir = g_dir_make_tmp("ia64-lsi-savevm-XXXXXX", &error);
    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "snapshot.qcow2", NULL);
    g_assert_true(mkimg(path, "qcow2", 64));

    /* The disk stops the machine at a read error, and reads again later. */
    for (i = 0; i < 2; i++) {
        g_autofree char *saved = NULL;
        g_autofree char *loaded = NULL;
        QTestState *qts;
        uint32_t next;

        g_free(args);
        args = g_strdup_printf(
            "-set drive.slow.readonly=on -set drive.slow.rerror=stop "
            "-set drive.slow.file.inject-error.0.event=read_aio "
            "-set drive.slow.file.inject-error.0.errno=5 "
            "-set drive.slow.file.inject-error.0.sector=100 "
            "-set drive.slow.file.inject-error.0.once=on "
            "-global lsi53c895a.disconnect-on-data-wait=%s "
            "-drive if=none,id=snap,format=qcow2,file=%s",
            i ? "on" : "off", path);
        qts = lsi_start_slow_disk(args);
        next = lsi_start_slow_command(qts, "read_aio", read, i ? 0 :
                                      IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI,
                                                           512));
        if (i) {
            next += 16;
            lsi_write_script_insn(qts, &next, IA64_LSI_SCRIPT_RESELECT, 0);
            lsi_write_script_insn(qts, &next,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MI, 1),
                                  IA64_LSI_COMPLETE_ADDR);
            lsi_write_script_insn(qts, &next,
                                  IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512),
                                  IA64_LSI_BUFFER_ADDR);
            lsi_write_script_insn(qts, &next, IA64_LSI_SCRIPT_INTERRUPT, 0);
            next -= 32;
            g_assert_cmphex(lsi_wait_interrupt(qts), ==, IA64_LSI_DSTAT_SIR);
            lsi_writel(qts, IA64_LSI_REG_DSP, next);
        }
        g_free(qtest_hmp(qts, "qemu-io slow \"resume A\""));
        qtest_qmp_eventwait(qts, "STOP");
        qtest_memset(qts, IA64_LSI_BUFFER_ADDR, 0xaa, 512);
        saved = qtest_hmp(qts, "savevm command");
        g_assert_cmpstr(saved, ==, "");

        loaded = qtest_hmp(qts, "loadvm command");
        g_assert_cmpstr(loaded, ==, "");
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
        qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
        g_assert_cmphex(lsi_wait_interrupt(qts), ==, IA64_LSI_DSTAT_SIR);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_BUFFER_ADDR + 511), ==, 0);
        lsi_software_reset(qts);
        lsi_check_target(qts, 0);
        qtest_quit(qts);
    }

    /* After the snapshot, REQUEST SENSE is still no overlapped command. */
    {
        g_autofree char *saved = NULL;
        g_autofree char *loaded = NULL;
        QTestState *qts = lsi_start_slow_disk(args);

        g_free(qtest_hmp(qts, "qemu-io slow \"break read_aio A\""));
        g_assert_cmphex(lsi_queue_command(qts, 0, 0, 7, read, sizeof(read)),
                        ==, IA64_LSI_STATUS_NONE);
        g_assert_cmphex(lsi_queue_command(qts, 0, 0, 8, bad_read,
                                          sizeof(bad_read)), ==, 2);
        g_free(qtest_hmp(qts, "qemu-io slow \"resume A\""));
        qtest_qmp_eventwait(qts, "STOP");
        saved = qtest_hmp(qts, "savevm allegiance");
        g_assert_cmpstr(saved, ==, "");
        lsi_software_reset(qts);

        loaded = qtest_hmp(qts, "loadvm allegiance");
        g_assert_cmpstr(loaded, ==, "");
        qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
        lsi_request_sense(qts);
        qtest_quit(qts);
    }

    /* Data that wait for the SCRIPTS are not saved: the snapshot fails. */
    {
        g_autofree char *saved = NULL;
        QTestState *qts;
        uint32_t next;

        g_free(args);
        args = g_strdup_printf("-set drive.slow.readonly=on "
                               "-drive if=none,id=snap,format=qcow2,file=%s",
                               path);
        qts = lsi_start_slow_disk(args);
        qtest_memset(qts, IA64_LSI_BUFFER_ADDR, 0xaa, 512);
        next = lsi_start_slow_command(qts, "read_aio", read,
                                      IA64_LSI_SCRIPT_INTERRUPT);
        lsi_end_slow_command_unseen(qts);
        g_assert_cmphex(lsi_wait_interrupt(qts), ==, IA64_LSI_DSTAT_SIR);
        saved = qtest_hmp(qts, "savevm data");
        g_assert_nonnull(strstr(saved, "SCSI command"));

        qtest_writel(qts, next, IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512));
        g_assert_cmphex(lsi_run_script(qts, next), ==, IA64_LSI_DSTAT_SIR);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_BUFFER_ADDR + 511), ==, 0);
        qtest_quit(qts);
    }
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

static void test_lsi_savevm(void)
{
    g_autofree char *tmpdir = NULL;
    g_autofree char *path = NULL;
    g_autofree char *args = NULL;
    g_autofree char *saved = NULL;
    g_autofree char *loaded = NULL;
    g_autoptr(GError) error = NULL;
    QTestState *qts;

    if (!have_qemu_img()) {
        g_test_skip("qemu-img is required for internal snapshot testing");
        return;
    }
    tmpdir = g_dir_make_tmp("ia64-lsi-savevm-XXXXXX", &error);
    g_assert_no_error(error);
    path = g_build_filename(tmpdir, "snapshot.qcow2", NULL);
    g_assert_true(mkimg(path, "qcow2", 64));
    args = g_strdup_printf("-drive if=none,id=snap,format=qcow2,file=%s "
                           "-device scsi-hd,drive=snap,bus=scsi.0,scsi-id=0",
                           path);
    qts = ia64_vpc_start_lsi(args);
    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    lsi_writeb(qts, 0x03, 0x03);
    lsi_writeb(qts, 0x01, 0x08);
    lsi_writeb(qts, 0x01, 0x00);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x80);
    lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x00);
    lsi_writeb(qts, 0x49, 0x01);
    qtest_clock_step(qts, 100000);
    saved = qtest_hmp(qts, "savevm lsi");
    g_assert_cmpstr(saved, ==, "");

    lsi_software_reset(qts);
    loaded = qtest_hmp(qts, "loadvm lsi");
    g_assert_cmpstr(loaded, ==, "");
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0002);
    g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT), ==, 0x90);
    qtest_clock_step(qts, 30000);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    qtest_clock_step(qts, 30000);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0200);

    g_free(saved);
    g_free(loaded);
    lsi_select_absent(qts, IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                      IA64_LSI_MSGOUT_ADDR);
    qtest_clock_step(qts, 200000);
    saved = qtest_hmp(qts, "savevm selection");
    g_assert_cmpstr(saved, ==, "");
    lsi_software_reset(qts);
    loaded = qtest_hmp(qts, "loadvm selection");
    g_assert_cmpstr(loaded, ==, "");
    qtest_clock_step(qts, 100000);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x02);
    g_assert_cmphex(lsi_readb(qts, 0x01) & 0x10, ==, 0x10);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    qtest_clock_step(qts, 50000);
    g_assert_cmphex(lsi_readb(qts, 0x15), ==, 0x00);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0404);

    /*
     * The timer test mode runs the selection timer without a selection, and the
     * general purpose timer, which still has a period.
     */
    g_free(saved);
    g_free(loaded);
    lsi_writeb(qts, 0x4f, 0x04);
    saved = qtest_hmp(qts, "savevm timer-test");
    g_assert_cmpstr(saved, ==, "");
    lsi_software_reset(qts);
    loaded = qtest_hmp(qts, "loadvm timer-test");
    g_assert_cmpstr(loaded, ==, "");
    g_assert_cmphex(lsi_read_sist(qts), ==, 0);
    qtest_clock_step(qts, 100 * 1000000LL);
    g_assert_cmphex(lsi_read_sist(qts), ==, 0x0600);
    qtest_quit(qts);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * An abort (ISTAT0 ABRT, 4-48) and a SCSI bus reset (SCNTL1 RST, 4-25) end the
 * script for good, whenever the disk has its data.  The reset also frees the
 * bus and takes the command back.
 */
static void test_lsi_abort_and_reset(void)
{
    static const uint8_t test_unit_ready[6] = { 0 };
    static const uint8_t read[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    const uint32_t di = IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_DI, 512);
    uint8_t status;
    unsigned int i;

    for (i = 0; i < 2; i++) {
        QTestState *qts = ia64_vpc_start_lsi(
            "-drive driver=null-co,read-zeroes=on,size=1048576,if=none,id=slow,"
                "throttling.iops-total=1 "
            "-device scsi-hd,drive=slow,bus=scsi.0,scsi-id=0");
        uint32_t addr = IA64_LSI_SCRIPT_ADDR;
        unsigned int n = 0;

        g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                             sizeof(test_unit_ready),
                                             &status));
        qtest_memwrite(qts, IA64_LSI_CDB_ADDR, read, sizeof(read));
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_SELECT, 0);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_MO, 1),
                              IA64_LSI_MSGOUT_ADDR);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_CMD,
                                                   sizeof(read)),
                              IA64_LSI_CDB_ADDR);
        lsi_write_script_insn(qts, &addr, di, IA64_LSI_BUFFER_ADDR);
        lsi_write_script_insn(qts, &addr,
                              IA64_LSI_SCRIPT_MOVE(IA64_LSI_PHASE_ST, 1),
                              IA64_LSI_STATUS_ADDR);
        lsi_write_script_insn(qts, &addr, IA64_LSI_SCRIPT_INTERRUPT, 0);

        /* The limit applies on the virtual clock, which stands still. */
        do {
            qtest_memset(qts, IA64_LSI_BUFFER_ADDR, 0xaa, 512);
            lsi_writel(qts, IA64_LSI_REG_DSP, IA64_LSI_SCRIPT_ADDR);
            g_usleep(100000);
            g_assert_cmpuint(++n, <, 4);
        } while (lsi_readb(qts, IA64_LSI_REG_DSTAT) & IA64_LSI_DSTAT_SIR);
        g_assert_cmphex(lsi_readb(qts, 0x01) & 0x10, ==, 0x10);

        if (i == 0) {
            lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0x80);
            lsi_writeb(qts, IA64_LSI_REG_ISTAT0, 0);
            g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT) & 0x7f, ==,
                            0x10);
            qtest_clock_step(qts, 10 * NANOSECONDS_PER_SECOND);
            g_usleep(100000);
        } else {
            lsi_writeb(qts, 0x01, 0x08);
            g_assert_cmphex(lsi_readb(qts, 0x01) & 0x10, ==, 0);
            lsi_writeb(qts, 0x01, 0x00);
            g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_SIST0), ==, 0x02);
        }
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_ISTAT0) & 3, ==, 0);
        g_assert_cmphex(lsi_readb(qts, IA64_LSI_REG_DSTAT) & 0x7f, ==, 0);
        g_assert_cmphex(qtest_readb(qts, IA64_LSI_BUFFER_ADDR), ==, 0xaa);
        if (i == 1) {
            /* CHECK CONDITION: the unit attention after the reset */
            g_assert_true(lsi_run_nodata_command(qts, test_unit_ready,
                                                 sizeof(test_unit_ready),
                                                 &status));
            g_assert_cmphex(status, ==, 2);
        }
        qtest_quit(qts);
    }
}

static void iosapic_select(QTestState *qts, uint32_t reg)
{
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_IOREGSEL, reg);
}

static uint32_t iosapic_read(QTestState *qts, uint32_t reg)
{
    iosapic_select(qts, reg);
    return qtest_readl(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_IOWIN);
}

static void iosapic_write(QTestState *qts, uint32_t reg, uint32_t value)
{
    iosapic_select(qts, reg);
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_IOWIN, value);
}

static char *find_unattached_child(QTestState *qts, const char *qom_type)
{
    g_autoptr(QDict) response = NULL;
    g_autofree char *child_type = g_strdup_printf("child<%s>", qom_type);
    QList *children;
    QListEntry *entry;

    response = qtest_qmp(qts,
                         "{'execute':'qom-list','arguments':"
                         " {'path':'/machine/unattached'}}");
    g_assert(qdict_haskey(response, "return"));
    children = qdict_get_qlist(response, "return");
    QLIST_FOREACH_ENTRY(children, entry) {
        QDict *child = qobject_to(QDict, qlist_entry_obj(entry));

        if (g_str_equal(qdict_get_str(child, "type"), child_type)) {
            return g_strdup_printf("/machine/unattached/%s",
                                   qdict_get_str(child, "name"));
        }
    }

    g_error("QOM child of type %s was not found", qom_type);
    return NULL;
}

static unsigned count_unattached_children(QTestState *qts,
                                          const char *qom_type)
{
    g_autoptr(QDict) response = NULL;
    g_autofree char *child_type = g_strdup_printf("child<%s>", qom_type);
    QList *children;
    QListEntry *entry;
    unsigned count = 0;

    response = qtest_qmp(qts,
                         "{'execute':'qom-list','arguments':"
                         " {'path':'/machine/unattached'}}");
    g_assert(qdict_haskey(response, "return"));
    children = qdict_get_qlist(response, "return");
    QLIST_FOREACH_ENTRY(children, entry) {
        QDict *child = qobject_to(QDict, qlist_entry_obj(entry));

        if (g_str_equal(qdict_get_str(child, "type"), child_type)) {
            count++;
        }
    }
    return count;
}

/*
 * PS/2 follows the platform.  The 460GX workstations carry a Super-I/O
 * keyboard controller and used it, so 460gx keeps PS/2 and adds no USB HID.
 * The zx1 generation dropped PS/2, so zx1 has no i8042 and gets the USB
 * keyboard and tablet instead; the firmware probes which it has.
 */
static void test_default_input_per_machine(void)
{
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");

    g_assert_cmpuint(count_unattached_children(qts, "i8042"), ==, 1);
    g_assert_cmpuint(count_unattached_children(qts, "usb-kbd"), ==, 0);
    g_assert_cmpuint(count_unattached_children(qts, "usb-tablet"), ==, 0);
    qtest_quit(qts);

    qts = qtest_init("-machine zx1 -m 256M -S");
    g_assert_cmpuint(count_unattached_children(qts, "i8042"), ==, 0);
    g_assert_cmpuint(count_unattached_children(qts, "usb-kbd"), ==, 1);
    g_assert_cmpuint(count_unattached_children(qts, "usb-tablet"), ==, 1);
    qtest_quit(qts);

    /* Either default can still be overridden. */
    qts = qtest_init("-machine zx1,i8042=on -m 256M -S");
    g_assert_cmpuint(count_unattached_children(qts, "i8042"), ==, 1);
    g_assert_cmpuint(count_unattached_children(qts, "usb-kbd"), ==, 0);
    qtest_quit(qts);
}

static void test_default_usb_input(void)
{
    QTestState *qts = qtest_init("-machine 460gx,i8042=off "
                                 "-m 256M -S");

    g_assert_cmpuint(count_unattached_children(qts, "usb-kbd"), ==, 1);
    g_assert_cmpuint(count_unattached_children(qts, "usb-tablet"), ==, 1);
    g_assert_cmpuint(count_unattached_children(qts, "usb-mouse"), ==, 0);
    qtest_quit(qts);
}

static void test_iosapic_level_remote_irr(void)
{
    const unsigned pin = 23;
    const uint8_t vector = 0x51;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + pin * 2;
    /* Without -S: the resample timer runs only on a running clock. */
    QTestState *qts = qtest_init("-machine 460gx -m 256M "
                                 "-nic user,model=e1000");
    g_autofree char *iosapic_path =
        find_unattached_child(qts, "ia64-iosapic");
    uint32_t rte;

    /* Delivery status and Remote IRR are read-only guest-visible bits. */
    iosapic_write(qts, rte_low,
                  vector | IA64_IOSAPIC_RTE_LEVEL |
                  IA64_IOSAPIC_RTE_DELIVERY |
                  IA64_IOSAPIC_RTE_REMOTE_IRR);
    rte = iosapic_read(qts, rte_low);
    g_assert_cmphex(rte & (IA64_IOSAPIC_RTE_DELIVERY |
                          IA64_IOSAPIC_RTE_REMOTE_IRR), ==, 0);

    /* The PID's Delivery Status follows the asserted level (Table 2-10). */
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    rte = iosapic_read(qts, rte_low);
    g_assert_cmphex(rte & IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);
    g_assert_cmphex(rte & IA64_IOSAPIC_RTE_DELIVERY, !=, 0);

    /*
     * An EOI while the level remains asserted sends a new message, but not
     * inside the EOI write: it crosses the buses first (251350-001 2.5.2.1).
     */
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_EOI, vector);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, ==, 0);
    qtest_clock_step(qts, IA64_IOSAPIC_RESAMPLE_NS - 1);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, ==, 0);
    qtest_clock_step(qts, 1);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);

    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 0);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_EOI, vector);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, ==, 0);
    qtest_clock_step(qts, IA64_IOSAPIC_RESAMPLE_NS);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, ==, 0);

    /* A line that drops before the resample sends nothing. */
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_EOI, vector);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 0);
    qtest_clock_step(qts, IA64_IOSAPIC_RESAMPLE_NS);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, ==, 0);
    qtest_quit(qts);
}

static uint64_t cpu_sapic_irr_word(QTestState *qts, unsigned word)
{
    g_autofree char *out = qtest_hmp(qts, "info registers");
    char *line = strstr(out, "SAPIC IRR:");
    uint64_t w[4];

    g_assert_nonnull(line);
    g_assert_cmpint(sscanf(line, "SAPIC IRR: %" SCNx64 " %" SCNx64
                           " %" SCNx64 " %" SCNx64,
                           &w[0], &w[1], &w[2], &w[3]), ==, 4);
    g_assert_cmpuint(word, <, 4);
    return w[word];
}

/*
 * With MSI enabled, the 53C1030's doorbell interrupt reaches the processor
 * as the vector its message data names: rope 1's ioa turns the write into
 * an interrupt transaction (ioa ERS 9.2), whose address bits 19:12 name the
 * processor.  Without firmware a processor's LID ID is its index.
 */
/* IRR word @word of processor @cpu, from "info registers -a". */
static uint64_t cpu_n_sapic_irr_word(QTestState *qts, unsigned int cpu,
                                     unsigned word)
{
    g_autofree char *out = qtest_hmp(qts, "info registers -a");
    g_autofree char *header = g_strdup_printf("CPU#%u", cpu);
    char *line = strstr(out, header);
    uint64_t w[4];

    g_assert_nonnull(line);
    line = strstr(line, "SAPIC IRR:");
    g_assert_nonnull(line);
    g_assert_cmpint(sscanf(line, "SAPIC IRR: %" SCNx64 " %" SCNx64
                           " %" SCNx64 " %" SCNx64,
                           &w[0], &w[1], &w[2], &w[3]), ==, 4);
    g_assert_cmpuint(word, <, 4);
    return w[word];
}

static void mpt_msi_to(unsigned int cpu)
{
    const uint64_t bar = IA64_ZX1_MPT_FN0_MEM0_BASE;
    const uint8_t vector = 0x51;
    const uint64_t bit = 1ULL << (vector % 64);
    QTestState *qts = qtest_init("-machine zx1,scsi=lsi53c1030 -smp 2 "
                                 "-m 256M -S");
    gint64 deadline = g_get_monotonic_time() + 15 * G_USEC_PER_SEC;
    uint16_t control;

    zx1_open_lmmio(qts);
    ia64_cfg_writel(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 0,
                    0x5c, 0xfee00000 | (cpu << 12));
    ia64_cfg_writel(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 0, 0x60, 0);
    ia64_cfg_writew(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 0,
                    0x64, vector);
    control = ia64_cfg_readw(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 0,
                             0x5a);
    g_assert_cmphex(control, ==, 0x0080);
    ia64_cfg_writew(qts, IA64_ZX1_SCSI_BUS, IA64_ZX1_SCSI_SLOT, 0, 0x5a,
                    control | 1);
    g_assert_cmphex(cpu_n_sapic_irr_word(qts, cpu, vector / 64) & bit, ==, 0);

    /* Unmask the doorbell interrupt and start a handshake. */
    qtest_writel(qts, bar + 0x34, 0x00000008);
    qtest_writel(qts, bar, 0x42000000 | (3U << 16));
    while (!(cpu_n_sapic_irr_word(qts, cpu, vector / 64) & bit)) {
        g_assert_cmpint(g_get_monotonic_time(), <, deadline);
        g_usleep(1000);
    }
    g_assert_cmphex(cpu_n_sapic_irr_word(qts, 1 - cpu, vector / 64) & bit,
                    ==, 0);
    qtest_quit(qts);
}

static void test_zx1_mpt_msi(void)
{
    mpt_msi_to(0);
    mpt_msi_to(1);
}

typedef struct E1000Board {
    const char *args;
    uint8_t bus;
    uint8_t slot;
} E1000Board;

static const E1000Board e1000_boards[] = {
    { "-machine zx1", 0, 0x0a },
    { "-machine 460gx -cpu merced", IA64_460GX_WXB0_BUS, 0x05 },
};

/*
 * The 8254x's capability list (Intel 317453, 4.1): PCI-X at E4h, whose
 * status follows the EEPROM's word 0Fh, and MSI at F0h.  The values are those
 * of real cards on a conventional PCI bus.  The 82543GC has only power
 * management.
 */
static void test_e1000_capabilities(void)
{
    static const struct {
        const char *model;
        uint32_t pcix_status;
        bool dmcr_map;
    } parts[] = {
        { "e1000", 0x04400000, true },
        { "e1000-82543gc", 0, false },
        { "e1000-82544gc", 0x00400000, false },
        { "e1000-82545em", 0x04430000, true },
    };
    static const uint32_t cumulative[] = { 0, 0, 1, 2 };
    unsigned int b, i, n;

    for (b = 0; b < ARRAY_SIZE(e1000_boards); b++) {
        const E1000Board *board = &e1000_boards[b];
        const uint8_t bus = board->bus, slot = board->slot;

        for (i = 0; i < ARRAY_SIZE(parts); i++) {
            const uint32_t status = parts[i].pcix_status;
            QTestState *qts = qtest_initf("%s -m 256M -S -device %s,addr=0x%x",
                                          board->args, parts[i].model, slot);

            g_test_message("%s, %s", board->args, parts[i].model);
            g_assert_cmphex(ia64_cfg_readb(qts, bus, slot, 0,
                                           PCI_CAPABILITY_LIST), ==, 0xdc);
            g_assert_cmphex(ia64_cfg_readw(qts, bus, slot, 0, 0xdc), ==,
                            status ? 0xe401 : 0x0001);
            if (status == 0) {
                for (n = 0xe4; n < 0x100; n += 4) {
                    ia64_cfg_writel(qts, bus, slot, 0, n, UINT32_MAX);
                    g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, n), ==,
                                    0);
                }
                qtest_quit(qts);
                continue;
            }

            /* The bus and device number are not known until a write. */
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xe4), ==,
                            0x0002f007);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xe8), ==,
                            status | 0xfff8);
            ia64_cfg_writeb(qts, bus, slot, 0, PCI_INTERRUPT_LINE, 0x20);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xe8), ==,
                            status);

            ia64_cfg_writel(qts, bus, slot, 0, 0xe4, UINT32_MAX);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xe4), ==,
                            0x007ff007);
            ia64_cfg_writel(qts, bus, slot, 0, 0xe8, UINT32_MAX);
            for (n = 0; n < ARRAY_SIZE(cumulative); n++) {
                ia64_cfg_writew(qts, bus, slot, 0, 0xe6, n << 2);
                g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xe8), ==,
                                status | (parts[i].dmcr_map ? 0 :
                                          cumulative[n] << 26));
            }

            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xf0), ==,
                            0x00800005);
            for (n = 0xf0; n < 0x100; n += 4) {
                ia64_cfg_writel(qts, bus, slot, 0, n, UINT32_MAX);
            }
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xf0), ==,
                            0x00810005);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xf4), ==,
                            0xfffffffc);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xf8), ==,
                            0xffffffff);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xfc), ==,
                            0x0000ffff);

            qtest_system_reset(qts);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xe4), ==,
                            0x0002f007);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xe8), ==,
                            status | 0xfff8);
            g_assert_cmphex(ia64_cfg_readl(qts, bus, slot, 0, 0xf0), ==,
                            0x00800005);
            qtest_quit(qts);
        }
    }
}

static bool cpu_has_vector(QTestState *qts, unsigned int cpu, uint8_t vector)
{
    return cpu_n_sapic_irr_word(qts, cpu, vector / 64) >> (vector % 64) & 1;
}

static void wait_cpu_vector(QTestState *qts, unsigned int cpu, uint8_t vector)
{
    gint64 deadline = g_get_monotonic_time() + 15 * G_USEC_PER_SEC;

    while (!cpu_has_vector(qts, cpu, vector)) {
        g_assert_cmpint(g_get_monotonic_time(), <, deadline);
        g_usleep(1000);
    }
}

/* Place the card's registers and return their address. */
static uint64_t e1000_enable(QTestState *qts, const E1000Board *board)
{
    uint64_t bar;

    if (ia64_cfg_by_ports(qts)) {
        ia64_sdv_number_buses(qts);
        ia64_cfg_writel(qts, board->bus, board->slot, 0,
                        PCI_BASE_ADDRESS_0, 0xfa200000);
    } else {
        ia64_zx1_assign_bars(qts);
    }
    bar = ia64_cfg_readl(qts, board->bus, board->slot, 0,
                         PCI_BASE_ADDRESS_0) & ~0xfU;
    g_assert_cmphex(bar, !=, 0);
    ia64_cfg_writew(qts, board->bus, board->slot, 0, PCI_COMMAND,
                    PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    return bar;
}

static void e1000_msi_target(QTestState *qts, const E1000Board *board,
                             unsigned int cpu, uint16_t data)
{
    ia64_cfg_writel(qts, board->bus, board->slot, 0, 0xf4,
                    0xfee00000 | cpu << 12);
    ia64_cfg_writew(qts, board->bus, board->slot, 0, 0xfc, data);
}

/*
 * With MSI enabled the 8254x sends one message for its unmasked causes, and
 * no other before the interrupt cause register was read (317453, 4.1.3).  The
 * message is a write to FEEx_xxxxh, which the zx1's ioa (ERS 9.2) and the
 * 460GX (SSDM 4.1.3) turn into an interrupt of the processor that it names.
 */
static void test_e1000_msi(void)
{
    unsigned int b, cpu;

    for (b = 0; b < ARRAY_SIZE(e1000_boards); b++) {
        const E1000Board *board = &e1000_boards[b];
        /* No -S: the card's throttle timer needs the virtual clock. */
        QTestState *qts = qtest_initf("%s -smp 2 -m 256M "
                                      "-device e1000,addr=0x%x",
                                      board->args, board->slot);
        uint64_t bar;

        g_test_message("%s", board->args);
        bar = e1000_enable(qts, board);
        ia64_cfg_writew(qts, board->bus, board->slot, 0, 0xf2,
                        PCI_MSI_FLAGS_ENABLE);
        qtest_writel(qts, bar + E1000_IMC, UINT32_MAX);
        (void)qtest_readl(qts, bar + E1000_ICR);
        qtest_writel(qts, bar + E1000_IMS, E1000_IMS_TXDW);

        for (cpu = 0; cpu < 2; cpu++) {
            const uint8_t first = 0x51 + cpu * 0x10, second = first + 1;

            /* A masked cause sends nothing. */
            e1000_msi_target(qts, board, cpu, first);
            qtest_writel(qts, bar + E1000_ICS, E1000_ICS_RXT0);
            qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
            g_assert_false(cpu_has_vector(qts, cpu, first));

            qtest_writel(qts, bar + E1000_ICS, E1000_ICS_TXDW);
            wait_cpu_vector(qts, cpu, first);
            g_assert_false(cpu_has_vector(qts, 1 - cpu, first));

            /*
             * Nothing more before ICR is read, for a new cause or for the
             * mask; a "lowest priority" message then goes to its address.
             */
            e1000_msi_target(qts, board, cpu, 0x0100 | second);
            qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
            qtest_writel(qts, bar + E1000_IMC, E1000_IMS_TXDW);
            qtest_writel(qts, bar + E1000_IMS, E1000_IMS_TXDW);
            qtest_writel(qts, bar + E1000_ICS, E1000_ICS_TXDW);
            qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
            g_assert_cmphex(qtest_readl(qts, bar + E1000_ICR), ==,
                            E1000_ICR_TXDW | E1000_ICR_RXT0);
            g_assert_false(cpu_has_vector(qts, cpu, second));
            qtest_writel(qts, bar + E1000_ICS, E1000_ICS_TXDW);
            qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
            wait_cpu_vector(qts, cpu, second);
            (void)qtest_readl(qts, bar + E1000_ICR);
            qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        }
        qtest_quit(qts);
    }
}

/*
 * One MDC cycle on CTRL's pins 2 (MDIO) and 3 (MDC): drive @bit, or nothing if
 * it is negative, and return MDIO's level after the rising edge.
 */
static unsigned int e1000_mdc(QTestState *qts, uint64_t bar, int bit)
{
    uint32_t ctrl = E1000_CTRL_SLU | E1000_CTRL_SWDPIO3;

    if (bit >= 0) {
        ctrl |= E1000_CTRL_SWDPIO2 | (bit ? E1000_CTRL_SWDPIN2 : 0);
    }
    qtest_writel(qts, bar + E1000_CTRL, ctrl);
    qtest_writel(qts, bar + E1000_CTRL, ctrl | E1000_CTRL_SWDPIN3);
    return !!(qtest_readl(qts, bar + E1000_CTRL) & E1000_CTRL_SWDPIN2);
}

static void e1000_mdio_send(QTestState *qts, uint64_t bar, uint32_t value,
                            unsigned int bits)
{
    while (bits--) {
        g_assert_cmpuint(e1000_mdc(qts, bar, value >> bits & 1), ==,
                         value >> bits & 1);
    }
}

/* The second bit of the turnaround, which the PHY drives low, and the data */
static uint32_t e1000_mdio_receive(QTestState *qts, uint64_t bar)
{
    uint32_t value = 0;
    unsigned int i;

    for (i = 0; i < 17; i++) {
        value = value << 1 | e1000_mdc(qts, bar, -1);
    }
    e1000_mdc(qts, bar, -1);
    return value;
}

static uint32_t e1000_mdio_read(QTestState *qts, uint64_t bar,
                                unsigned int phy, unsigned int reg)
{
    e1000_mdio_send(qts, bar, UINT32_MAX, 32);
    e1000_mdio_send(qts, bar, 0x6 << 10 | phy << 5 | reg, 14);
    return e1000_mdio_receive(qts, bar);
}

static void e1000_mdio_write(QTestState *qts, uint64_t bar, unsigned int phy,
                             unsigned int reg, uint16_t value)
{
    e1000_mdio_send(qts, bar, UINT32_MAX, 32);
    e1000_mdio_send(qts, bar, 0x5U << 28 | phy << 23 | reg << 18 |
                              0x2 << 16 | value, 32);
}

/*
 * The 82543GC's MDIC register does not work, and the PRO/1000 T card has its
 * PHY on software-definable pins: MDIO and MDC on CTRL's 2 and 3, the reset,
 * which is active low, on CTRL_EXT's 4.
 */
static void test_e1000_82543gc_phy(void)
{
    const uint32_t none = 0x1ffff;
    unsigned int b;

    for (b = 0; b < ARRAY_SIZE(e1000_boards); b++) {
        const E1000Board *board = &e1000_boards[b];
        /* No -S: autonegotiation needs the virtual clock. */
        g_autofree char *args =
            g_strdup_printf("%s -m 256M -device e1000-82543gc,addr=0x%x",
                            board->args, board->slot);
        g_autofree char *tmpdir = g_dir_make_tmp("ia64-e1000-XXXXXX", NULL);
        g_autofree char *state = g_strdup_printf("%s/state", tmpdir);
        QTestState *qts = qtest_init(args);
        uint64_t bar = e1000_enable(qts, board);
        uint32_t advertised;

        g_test_message("%s", board->args);
        qtest_writel(qts, bar + E1000_MDIC, E1000_MDIC_OP_READ |
                     1 << E1000_MDIC_PHY_SHIFT | 2 << E1000_MDIC_REG_SHIFT);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_MDIC) &
                        (E1000_MDIC_READY | E1000_MDIC_ERROR), ==,
                        E1000_MDIC_READY | E1000_MDIC_ERROR);

        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 2), ==, 0x0141);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 3), ==, 0x0c54);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 15), ==, 0x3000);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 0, 2), ==, none);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 17, 2), ==, none);

        advertised = e1000_mdio_read(qts, bar, 1, 4);
        g_assert_cmphex(advertised, !=, 0x0181);
        e1000_mdio_write(qts, bar, 1, 2, 0x0181);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 2), ==, 0x0141);
        e1000_mdio_write(qts, bar, 3, 4, 0x0181);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 4), ==, advertised);
        e1000_mdio_write(qts, bar, 1, 4, 0x0181);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 4), ==, 0x0181);

        /* A frame of clause 45, then one with no preamble but one idle bit. */
        e1000_mdio_send(qts, bar, 0x3 << 28 | 0x1 << 23 | 0x18c2, 32);
        e1000_mdio_send(qts, bar, 1, 1);
        e1000_mdio_send(qts, bar, 0x6 << 10 | 1 << 5 | 2, 14);
        g_assert_cmphex(e1000_mdio_receive(qts, bar), ==, 0x0141);

        /* Without a clock on pin 3, or with the pin an input, nothing moves. */
        qtest_writel(qts, bar + E1000_CTRL,
                     E1000_CTRL_SWDPIO2 | E1000_CTRL_SWDPIO3);
        qtest_writel(qts, bar + E1000_CTRL, E1000_CTRL_SWDPIO2);
        qtest_writel(qts, bar + E1000_CTRL,
                     E1000_CTRL_SWDPIO2 | E1000_CTRL_SWDPIN3);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 2), ==, 0x0141);

        /* A snapshot in the middle of a frame */
        e1000_mdio_send(qts, bar, 0x6 << 10 | 1 << 5 | 4, 14);
        ia64_migrate_to_file(qts, state);
        qtest_quit(qts);
        qts = qtest_initf("%s -incoming file:%s", args, state);
        ia64_wait_migration(qts);
        g_assert_cmphex(e1000_mdio_receive(qts, bar), ==, 0x0181);

        qtest_writel(qts, bar + E1000_CTRL_EXT, 0x00003100);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_CTRL_EXT), ==, 0x100);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 2), ==, none);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_STATUS) &
                        E1000_STATUS_LU, ==, 0);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_STATUS) &
                        E1000_STATUS_LU, ==, 0);
        qtest_writel(qts, bar + E1000_CTRL_EXT, 0x110);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 4), ==, advertised);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_STATUS) &
                        E1000_STATUS_LU, !=, 0);
        /* BMSR: autonegotiation is complete, the link is up. */
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 1) & 0x24, ==, 0x24);

        qtest_quit(qts);
        g_assert_cmpint(g_unlink(state), ==, 0);
        g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
    }
}

/* The other parts have the PHY behind MDIC, and nothing on the pins. */
static void test_e1000_mdic(void)
{
    static const struct {
        const char *model;
        uint16_t id;
    } parts[] = {
        { "e1000", 0x0c20 },
        { "e1000-82544gc", 0x0c30 },
        { "e1000-82545em", 0x0c20 },
    };
    const E1000Board *board = &e1000_boards[0];
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(parts); i++) {
        QTestState *qts = qtest_initf("%s -m 256M -S -device %s,addr=0x%x",
                                      board->args, parts[i].model,
                                      board->slot);
        uint64_t bar = e1000_enable(qts, board);
        const uint32_t read = E1000_MDIC_OP_READ | 1 << E1000_MDIC_PHY_SHIFT |
                              3 << E1000_MDIC_REG_SHIFT;

        g_test_message("%s", parts[i].model);
        qtest_writel(qts, bar + E1000_MDIC, read);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_MDIC), ==,
                        read | E1000_MDIC_READY | parts[i].id);
        g_assert_cmphex(e1000_mdio_read(qts, bar, 1, 2), ==, 0);

        qtest_writel(qts, bar + E1000_CTRL_EXT, 0x100);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_CTRL_EXT), ==, 0x100);
        g_assert_cmphex(qtest_readl(qts, bar + E1000_STATUS) &
                        E1000_STATUS_LU, !=, 0);
        qtest_quit(qts);
    }
}

/* INTA# and the message exclude each other (PCI 2.2, 6.8.3.3). */
static void test_e1000_msi_intx(void)
{
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + IA64_E1000_GSI * 2;
    const uint8_t pin = 0x51, message = 0x61;
    QTestState *qts = ia64_sdv_start("-machine 460gx -m 256M "
                                     "-nic user,model=e1000");

    iosapic_write(qts, rte_low, pin | IA64_IOSAPIC_RTE_LEVEL);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_IMC, UINT32_MAX);
    (void)qtest_readl(qts, IA64_E1000_MMIO_BASE + E1000_ICR);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_IMS, E1000_IMS_TXDW);

    ia64_cfg_writel(qts, 0, IA64_E1000_SLOT, 0, 0xf4, 0xfee00000);
    ia64_cfg_writew(qts, 0, IA64_E1000_SLOT, 0, 0xfc, message);
    ia64_cfg_writew(qts, 0, IA64_E1000_SLOT, 0, 0xf2, PCI_MSI_FLAGS_ENABLE);
    qtest_writel(qts, IA64_E1000_MMIO_BASE + E1000_ICS, E1000_ICS_TXDW);
    wait_cpu_vector(qts, 0, message);
    g_assert_cmphex(iosapic_read(qts, rte_low) & IA64_IOSAPIC_RTE_REMOTE_IRR,
                    ==, 0);

    /* The cause is still pending, so the pin takes it over. */
    ia64_cfg_writew(qts, 0, IA64_E1000_SLOT, 0, 0xf2, 0);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND);
    g_assert_cmphex(iosapic_read(qts, rte_low) & IA64_IOSAPIC_RTE_REMOTE_IRR,
                    !=, 0);
    wait_cpu_vector(qts, 0, pin);
    qtest_quit(qts);
}

/*
 * SAPIC delivery from the I/O SAPIC is queued to the target vCPU with
 * async_run_on_cpu(), so an immediate IRR readback races the (idle)
 * qtest vCPU thread draining its work queue.  Pulse a disambiguating
 * fence vector through a spare pin and wait for it to appear: the
 * per-CPU work queue is FIFO, so once the fence delivery is visible,
 * every delivery requested before it -- including an erroneous one --
 * is visible too, and both the ==0 and !=0 assertions below are exact.
 * IRR bits are never accepted (no code runs on a qtest vCPU), so each
 * fence needs a vector of its own.
 */
static void iosapic_irr_fence(QTestState *qts, const char *iosapic_path,
                              uint8_t fence_vector)
{
    const unsigned pin = 20;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + pin * 2;
    const unsigned word = fence_vector / 64;
    const uint64_t bit = 1ULL << (fence_vector % 64);
    gint64 deadline = g_get_monotonic_time() + 15 * G_USEC_PER_SEC;

    iosapic_write(qts, rte_low, fence_vector);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 0);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    while (!(cpu_sapic_irr_word(qts, word) & bit)) {
        g_assert_cmpint(g_get_monotonic_time(), <, deadline);
        g_usleep(1000);
    }
}

/*
 * A redirection-table write is not an interrupt request, and a redundant
 * assert of an already-high input is not a new edge: an edge-triggered
 * entry delivers only on a 0->1 input transition (460GX SSDM 248704-001
 * sec 2.6.2).  Windows rewrites RTEs continually during PnP enumeration,
 * so delivering on RTE writes injected interrupts no device had raised.
 */
static void test_iosapic_edge_rte_write_is_not_a_request(void)
{
    const unsigned pin = 21;
    const uint8_t vector = 0x53;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + pin * 2;
    const unsigned word = vector / 64;
    const uint64_t bit = 1ULL << (vector % 64);
    QTestState *qts = ia64_vpc_start(NULL);
    g_autofree char *iosapic_path =
        find_unattached_child(qts, "ia64-iosapic");

    /* Input already asserted before the route is programmed. */
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    iosapic_write(qts, rte_low, vector);
    iosapic_irr_fence(qts, iosapic_path, 0x60);
    g_assert_cmphex(cpu_sapic_irr_word(qts, word) & bit, ==, 0);

    /* Rewriting the entry is not a request either. */
    iosapic_write(qts, rte_low, vector);
    iosapic_irr_fence(qts, iosapic_path, 0x61);
    g_assert_cmphex(cpu_sapic_irr_word(qts, word) & bit, ==, 0);

    /* Nor is a redundant assert of the already-high input. */
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    iosapic_irr_fence(qts, iosapic_path, 0x62);
    g_assert_cmphex(cpu_sapic_irr_word(qts, word) & bit, ==, 0);

    /* The 0->1 transition is. */
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 0);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    iosapic_irr_fence(qts, iosapic_path, 0x63);
    g_assert_cmphex(cpu_sapic_irr_word(qts, word) & bit, !=, 0);
    qtest_quit(qts);
}

/*
 * The 460GX PID's face (SSDM 2.6.3.1, 2.6.3.4): the ID register keeps bits
 * 27:24 and reads DT set (SAPIC mode); reserved RTE bits read 0; Delivery
 * Status follows an asserted level input, masked or not.
 */
static void test_iosapic_pid_register_face(void)
{
    const unsigned pin = 40;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + pin * 2;
    QTestState *qts = qtest_init("-machine 460gx -cpu merced -m 256M -S");
    g_autofree char *iosapic_path =
        find_unattached_child(qts, "ia64-iosapic");

    iosapic_write(qts, 0, UINT32_MAX);
    g_assert_cmphex(iosapic_read(qts, 0), ==, 0x0f008000);
    /* The arbitration ID is loaded with the ID (2.6.3.3). */
    g_assert_cmphex(iosapic_read(qts, 2), ==, 0x0f000000);
    /* The select register has bits 7:0 (Table 2-3). */
    g_assert_cmphex(iosapic_read(qts, 0xabcdef00), ==, 0x0f008000);
    g_assert_cmphex(qtest_readl(qts, IA64_IOSAPIC_BASE +
                                     IA64_IOSAPIC_IOREGSEL), ==, 0);
    iosapic_write(qts, rte_low, UINT32_MAX);
    iosapic_write(qts, rte_low + 1, UINT32_MAX);
    g_assert_cmphex(iosapic_read(qts, rte_low), ==, 0x0003afff);
    g_assert_cmphex(iosapic_read(qts, rte_low + 1), ==, 0xffff0000);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    g_assert_cmphex(iosapic_read(qts, rte_low) & IA64_IOSAPIC_RTE_DELIVERY,
                    !=, 0);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 0);
    g_assert_cmphex(iosapic_read(qts, rte_low) & IA64_IOSAPIC_RTE_DELIVERY,
                    ==, 0);
    qtest_quit(qts);
}

/*
 * The zx1 ioa's face (ioa ERS 11.3.5.2, Figure 11.3): no FLUSHEN, no
 * destination mode, no visible Remote IRR; no ID register at index 0.
 */
static void test_iosapic_ioa_register_face(void)
{
    const uint64_t window = IA64_LBA_CSR_BASE + 0x800;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE;
    QTestState *qts = qtest_init("-machine zx1 -m 256M -S");

    ia64_zx1_open_rope_window(qts);

    /* The select register has eight bits (ERS 11.3.1). */
    qtest_writel(qts, window + IA64_IOSAPIC_IOREGSEL, 0xabcdef00);
    g_assert_cmphex(qtest_readl(qts, window + IA64_IOSAPIC_IOREGSEL), ==, 0);
    qtest_writel(qts, window + IA64_IOSAPIC_IOWIN, UINT32_MAX);
    g_assert_cmphex(qtest_readl(qts, window + IA64_IOSAPIC_IOWIN), ==, 0);
    qtest_writel(qts, window + IA64_IOSAPIC_IOREGSEL, rte_low);
    qtest_writel(qts, window + IA64_IOSAPIC_IOWIN, UINT32_MAX);
    g_assert_cmphex(qtest_readl(qts, window + IA64_IOSAPIC_IOWIN), ==,
                    0x0001a7ff);
    qtest_quit(qts);
}

/*
 * The ioa's Software Interrupt register (ERS 11.3.4): any write raises the
 * SW_int entry, the eleventh (Table 11.1); reads return 0.
 */
static void test_iosapic_ioa_software_interrupt(void)
{
    const uint64_t window = IA64_LBA_CSR_BASE + 0x800;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + 10 * 2;
    const uint8_t vector = 0x61;
    gint64 deadline = g_get_monotonic_time() + 15 * G_USEC_PER_SEC;
    QTestState *qts = ia64_vpc_start_zx1(NULL);

    ia64_zx1_open_rope_window(qts);

    qtest_writel(qts, window + IA64_IOSAPIC_IOREGSEL, rte_low);
    qtest_writel(qts, window + IA64_IOSAPIC_IOWIN, vector);
    g_assert_cmphex(cpu_sapic_irr_word(qts, vector / 64) &
                    (1ULL << (vector % 64)), ==, 0);
    qtest_writel(qts, window + 0x50, 0);
    g_assert_cmphex(qtest_readl(qts, window + 0x50), ==, 0);
    while (!(cpu_sapic_irr_word(qts, vector / 64) &
             (1ULL << (vector % 64)))) {
        g_assert_cmpint(g_get_monotonic_time(), <, deadline);
        g_usleep(1000);
    }
    qtest_quit(qts);
}

static void wait_sapic_irr(QTestState *qts, uint8_t vector)
{
    gint64 deadline = g_get_monotonic_time() + 15 * G_USEC_PER_SEC;

    while (!(cpu_sapic_irr_word(qts, vector / 64) &
             (1ULL << (vector % 64)))) {
        g_assert_cmpint(g_get_monotonic_time(), <, deadline);
        g_usleep(1000);
    }
}

/*
 * The PDH UARTs and the SCI are inputs 7, 8 and 9 of rope 1's I/O SAPIC:
 * GSI 34 to 36 under its base of 27, as the rx2600's SPCR, HCDP and FADT
 * name them.
 */
static void test_iosapic_rope1_pdh_inputs(void)
{
    const uint64_t rope = 0xfed20000;
    const uint64_t window = rope + 0x2000 + 0x800;
    const uint64_t evt = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_EVT;
    const uint8_t vector[] = { 0x62, 0x63, 0x64 };
    /* Not stopped: a stopped VM runs no virtual-clock timers. */
    QTestState *qts = qtest_init("-machine zx1 -m 256M");
    unsigned int i;

    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x03a8, rope | 1);
    for (i = 0; i < 3; i++) {
        qtest_writel(qts, window + IA64_IOSAPIC_IOREGSEL,
                     IA64_IOSAPIC_RTE_BASE + (7 + i) * 2);
        qtest_writel(qts, window + IA64_IOSAPIC_IOWIN,
                     vector[i] | (i == 2 ? IA64_IOSAPIC_RTE_LEVEL : 0));
    }
    /* With the transmitter empty, enabling its interrupt raises the line. */
    for (i = 0; i < IA64_PDH_UARTS; i++) {
        qtest_writeb(qts, IA64_PDH_UART_BASE + i * IA64_PDH_UART_STRIDE + 1,
                     0x02);
        wait_sapic_irr(qts, vector[i]);
    }
    /*
     * The 32-bit PM timer's top bit raises nothing with TMR_EN set (no
     * TMR_STS, longspeak.c); the power button's status raises the SCI.
     */
    qtest_writew(qts, evt, 0xffff);
    qtest_writew(qts, evt + IA64_ACPI_PM1_EVT_EN_OFFSET,
                 IA64_ACPI_PM1_EVT_TMR_EN);
    qtest_clock_step(qts, 601 * 1000LL * 1000 * 1000);
    g_assert_false(pic_vector_asserted(qts, vector[2]));
    qtest_writew(qts, evt + IA64_ACPI_PM1_EVT_EN_OFFSET, 0x0100);
    qtest_qmp_assert_success(qts, "{ 'execute': 'system_powerdown' }");
    wait_sapic_irr(qts, vector[2]);
    qtest_quit(qts);
}

static void test_iosapic_lowest_priority(void)
{
    const unsigned pin = 22;
    const uint8_t vector = 0x52;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + pin * 2;
    QTestState *qts = ia64_vpc_start(NULL);
    g_autofree char *iosapic_path =
        find_unattached_child(qts, "ia64-iosapic");

    iosapic_write(qts, rte_low,
                  vector | IA64_IOSAPIC_RTE_LOWEST |
                  IA64_IOSAPIC_RTE_LEVEL);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);

    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 0);
    qtest_writel(qts, IA64_IOSAPIC_BASE + IA64_IOSAPIC_EOI, vector);
    qtest_quit(qts);
}

/* The 460gx board's PM block is the IFB's at A00h; PM1a_CNT is A04h. */
static void test_sparse_io_pm_register(void)
{
    const uint32_t port = IA64_460GX_ACPI_PM_IO_BASE +
                          IA64_ACPI_PM1_CNT_OFFSET;
    const uint64_t dense = IA64_LEGACY_IO_BASE + port;
    const uint64_t sparse = IA64_LEGACY_IO_BASE +
                            ia64_sparse_io_offset(port);
    QTestState *qts = ia64_vpc_start(NULL);

    ia64_460gx_acpi_init(qts);
    g_assert_cmphex(sparse, ==, 0x00000ffffc281a04ULL);

    qtest_writew(qts, dense, 0);
    g_assert_cmphex(qtest_readw(qts, sparse) & 1, ==, 0);

    qtest_writew(qts, sparse, 1);
    g_assert_cmphex(qtest_readw(qts, sparse) & 1, ==, 1);
    g_assert_cmphex(qtest_readw(qts, dense) & 1, ==, 1);

    qtest_writew(qts, sparse, 0);
    g_assert_cmphex(qtest_readw(qts, dense) & 1, ==, 0);
    qtest_quit(qts);
}

static void test_openbus_io_port(void)
{
    /*
     * A legacy I/O port that no device claims floats the bus high: a byte
     * read returns 0xff, not 0x00.  Real SDV firmware byte-reads a Super I/O
     * device-ID register through the 0x2e/0x2f pair and accepts 0xff there
     * as "no chip fitted"; the 460gx board now carries the chip at 0x2e, so
     * the alternate pair at 0x4e/0x4f, which the same firmware also probes,
     * is the one that must float.  A port a device does answer keeps
     * returning its own value.  (Sparse I/O maps consecutive ports to
     * non-consecutive addresses, so only single-port byte reads are probed.)
     */
    const uint64_t sio2f = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x4f);
    const uint64_t sio2e = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x4e);
    const uint32_t pm_port = IA64_460GX_ACPI_PM_IO_BASE +
                             IA64_ACPI_PM1_CNT_OFFSET;
    const uint64_t pm = IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(pm_port);
    QTestState *qts = ia64_vpc_start(NULL);

    g_assert_cmphex(qtest_readb(qts, sio2f), ==, 0xff);
    g_assert_cmphex(qtest_readb(qts, sio2e), ==, 0xff);

    /* A claimed port answers its own value, never the open-bus 0xff. */
    ia64_460gx_acpi_init(qts);
    qtest_writew(qts, pm, 0);
    g_assert_cmphex(qtest_readb(qts, pm), !=, 0xff);

    qtest_quit(qts);
}

static bool sapic_irr_has_vector(QTestState *qts, uint8_t vector)
{
    g_autofree char *registers = qtest_hmp(qts, "info registers");
    const char *line = strstr(registers, "SAPIC IRR:");
    uint64_t irr[4];

    g_assert_nonnull(line);
    g_assert_cmpint(sscanf(line, "SAPIC IRR: %" SCNx64 " %" SCNx64
                          " %" SCNx64 " %" SCNx64,
                          &irr[0], &irr[1], &irr[2], &irr[3]), ==, 4);
    return (irr[vector / 64] & BIT_ULL(vector % 64)) != 0;
}

/*
 * SAPIC delivery is asynchronous; a single readback races it under host
 * load.  Spin like the other interrupt tests do.
 */
static bool sapic_wait_irr_vector(QTestState *qts, uint8_t vector)
{
    int i;

    for (i = 0; i < 1000; i++) {
        if (sapic_irr_has_vector(qts, vector)) {
            return true;
        }
        g_usleep(1000);
    }
    return false;
}

static void test_savevm_restores_platform_state(void)
{
    uint64_t vga_fb;
    uint64_t vga_mmio;
    /*
     * The ATI scratch register below is this adapter's, so ask for it, and
     * for the i8042 whose stand-in IOSAPIC holds the redirection entry.
     */
    const char *machine = "ia64-vpc,vga=rage128,i8042=on";
    const uint64_t ram_addr = 0x00300000;
    const uint64_t saved_ram = 0x0123456789abcdefULL;
    const uint64_t changed_ram = 0xfedcba9876543210ULL;
    const uint16_t saved_pm_enable = 0x0100;
    const uint16_t changed_pm_enable = 0x0400;
    const uint32_t saved_vram = 0x00112233;
    const uint32_t changed_vram = 0x00aabbcc;
    const uint32_t saved_ati_scratch = 0x13579bdf;
    const uint32_t changed_ati_scratch = 0x2468ace0;
    /* The zx1 stand-in has the 16 ISA inputs; no device drives input 15. */
    const unsigned pin = 15;
    const uint8_t saved_vector = 0x55;
    const uint8_t changed_vector = 0x56;
    const uint32_t rte_low = IA64_IOSAPIC_RTE_BASE + pin * 2;
    const uint64_t pm_enable_addr =
        IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_EVT +
        IA64_ACPI_PM1_EVT_EN_OFFSET;
    g_autofree char *tmpdir = NULL;
    g_autofree char *disk_path = NULL;
    g_autofree char *quoted_disk_path = NULL;
    g_autofree char *args = NULL;
    g_autofree char *iosapic_path = NULL;
    g_autofree char *response = NULL;
    g_autoptr(GError) error = NULL;
    uint8_t int10_response[2];
    TestInt10Registers int10_regs;
    QTestState *qts;

    if (!have_qemu_img()) {
        g_test_skip("qemu-img is required for internal snapshot testing");
        return;
    }

    tmpdir = g_dir_make_tmp("ia64-vpc-savevm-XXXXXX", &error);
    g_assert_no_error(error);
    g_assert_nonnull(tmpdir);
    disk_path = g_build_filename(tmpdir, "snapshot.qcow2", NULL);
    g_assert_true(mkimg(disk_path, "qcow2", 64));
    quoted_disk_path = g_shell_quote(disk_path);
    args = g_strdup_printf("-drive file=%s,format=qcow2,if=scsi",
                           quoted_disk_path);

    qts = qtest_initf("-machine %s -m 256M -smp 4 -S %s",
                      machine, args);
    iosapic_path = find_unattached_child(qts, "ia64-iosapic");
    /* The display decodes at its BARs in rope 4's window, as POST left them. */
    zx1_open_lmmio(qts);
    vga_fb = ia64_cfg_readl(qts, IA64_MERCURY_BUS, IA64_ZX1_PCIX_VGA_SLOT, 0,
                            PCI_BASE_ADDRESS_0) & PCI_BASE_ADDRESS_MEM_MASK;
    vga_mmio = ia64_cfg_readl(qts, IA64_MERCURY_BUS, IA64_ZX1_PCIX_VGA_SLOT,
                              0, PCI_BASE_ADDRESS_2) &
               PCI_BASE_ADDRESS_MEM_MASK;
    g_assert_cmphex(vga_fb, ==, 0xc8000000);

    qtest_writeq(qts, ram_addr, saved_ram);
    qtest_writew(qts, pm_enable_addr, saved_pm_enable);
    int10_regs = (TestInt10Registers) {
        .ax = 0x4f02,
        .bx = 0x4143,
    };
    g_assert_cmpuint(int10_call(qts, &int10_regs,
                                int10_response, sizeof(int10_response)), ==, 0);
    g_assert_cmphex(int10_regs.ax, ==, 0x004f);
    qtest_writel(qts, vga_fb, saved_vram);
    qtest_writel(qts, vga_mmio + IA64_ATI_BIOS_0_SCRATCH,
                 saved_ati_scratch);
    iosapic_write(qts, rte_low,
                  saved_vector | IA64_IOSAPIC_RTE_LEVEL);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    g_assert_true(sapic_wait_irr_vector(qts, saved_vector));
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);

    response = qtest_hmp(qts, "savevm platform-state");
    g_assert_cmpstr(response, ==, "");
    g_clear_pointer(&response, g_free);

    /*
     * Reset first so that the CPU's Local SAPIC state differs as well as
     * the memory-mapped machine and IOSAPIC state.
     */
    qtest_system_reset(qts);
    zx1_open_lmmio(qts);
    qtest_writeq(qts, ram_addr, changed_ram);
    qtest_writew(qts, pm_enable_addr, changed_pm_enable);
    int10_regs = (TestInt10Registers) {
        .ax = 0x4f02,
        .bx = 0x4144,
    };
    g_assert_cmpuint(int10_call(qts, &int10_regs,
                                int10_response, sizeof(int10_response)), ==, 0);
    g_assert_cmphex(int10_regs.ax, ==, 0x004f);
    qtest_writel(qts, vga_fb, changed_vram);
    qtest_writel(qts, vga_mmio + IA64_ATI_BIOS_0_SCRATCH,
                 changed_ati_scratch);
    iosapic_write(qts, rte_low,
                  changed_vector | IA64_IOSAPIC_RTE_LEVEL);
    qtest_set_irq_in(qts, iosapic_path, NULL, pin, 1);
    g_assert_true(sapic_wait_irr_vector(qts, changed_vector));
    g_assert_false(sapic_irr_has_vector(qts, saved_vector));

    response = qtest_hmp(qts, "loadvm platform-state");
    g_assert_cmpstr(response, ==, "");

    g_assert_cmphex(qtest_readq(qts, ram_addr), ==, saved_ram);
    g_assert_cmphex(qtest_readw(qts, pm_enable_addr), ==, saved_pm_enable);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_XRES), ==, 800);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_YRES), ==, 600);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_BPP), ==, 32);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_ENABLE) & 0x41,
                    ==, 0x41);
    g_assert_cmphex(qtest_readl(qts, vga_fb), ==, saved_vram);
    g_assert_cmphex(qtest_readl(qts,
                               vga_mmio +
                               IA64_ATI_BIOS_0_SCRATCH),
                    ==, saved_ati_scratch);
    g_assert_cmphex(iosapic_read(qts, rte_low) & 0xff, ==, saved_vector);
    g_assert_cmphex(iosapic_read(qts, rte_low) &
                    IA64_IOSAPIC_RTE_REMOTE_IRR, !=, 0);
    g_assert_true(sapic_irr_has_vector(qts, saved_vector));
    g_assert_false(sapic_irr_has_vector(qts, changed_vector));

    qtest_quit(qts);
    g_assert_cmpint(g_unlink(disk_path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * The 460GX keeps its ACPI block in the 82468GX IFB, so the machine's
 * stand-in ACPI fields must stay out of its snapshot.
 */
static void test_savevm_460gx_restores_ram(void)
{
    const uint64_t ram_addr = 0x00300000;
    const uint64_t saved_ram = 0x0123456789abcdefULL;
    g_autofree char *tmpdir = NULL;
    g_autofree char *disk_path = NULL;
    g_autofree char *quoted_disk_path = NULL;
    g_autofree char *response = NULL;
    g_autoptr(GError) error = NULL;
    QTestState *qts;

    if (!have_qemu_img()) {
        g_test_skip("qemu-img is required for internal snapshot testing");
        return;
    }

    tmpdir = g_dir_make_tmp("ia64-460gx-savevm-XXXXXX", &error);
    g_assert_no_error(error);
    g_assert_nonnull(tmpdir);
    disk_path = g_build_filename(tmpdir, "snapshot.qcow2", NULL);
    g_assert_true(mkimg(disk_path, "qcow2", 64));
    quoted_disk_path = g_shell_quote(disk_path);

    qts = qtest_initf("-machine 460gx -m 256M -smp 2 -S "
                      "-drive file=%s,format=qcow2,if=none,id=snap",
                      quoted_disk_path);
    qtest_writeq(qts, ram_addr, saved_ram);

    response = qtest_hmp(qts, "savevm platform-state");
    g_assert_cmpstr(response, ==, "");
    g_clear_pointer(&response, g_free);

    qtest_writeq(qts, ram_addr, ~saved_ram);
    response = qtest_hmp(qts, "loadvm platform-state");
    g_assert_cmpstr(response, ==, "");
    g_assert_cmphex(qtest_readq(qts, ram_addr), ==, saved_ram);

    qtest_quit(qts);
    g_assert_cmpint(g_unlink(disk_path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * ATI RAGE 128 (Rage 128 Pro, 1002:5046) device-model regression tests.
 *
 * These drive the emulated adapter directly over its PCI BARs and lock in the
 * fork's ATI fixes and the register behaviour documented in the RAGE 128 PRO
 * Register Reference Guide: the indirect PLL register file, DAC load-sense,
 * MM_INDEX/MM_DATA indirection, the PCI-ROM-BAR ATI-table patch, and 2D solid
 * fills at every supported depth (including the 24bpp path that used to abort
 * on 3-byte pixel accesses).
 */
/* The graphics adapter is at 03:00.0, behind the GXB expander root. */
#define ATI_SLOT                IA64_460GX_GXB_VGA_SLOT

/* Register offsets (RAGE 128 PRO RRG / hw/display/ati_regs.h). */
#define ATI_MM_INDEX            0x0000
#define ATI_MM_DATA             0x0004
#define ATI_CLOCK_CNTL_INDEX    0x0008
#define ATI_CLOCK_CNTL_DATA     0x000c
#define ATI_CRTC_GEN_CNTL       0x0050
#define ATI_DAC_CNTL            0x0058
#define ATI_PALETTE_INDEX       0x00b0
#define ATI_PALETTE_DATA        0x00b4
#define ATI_CONFIG_MEMSIZE      0x00f8
#define ATI_CRTC_H_TOTAL_DISP   0x0200
#define ATI_CRTC_V_TOTAL_DISP   0x0208
#define ATI_CRTC_OFFSET_CNTL    0x0228
#define ATI_CRTC_PITCH          0x022c
#define ATI_DST_OFFSET          0x1404
#define ATI_DST_PITCH           0x1408
#define ATI_DST_Y_X             0x1438
#define ATI_DST_HEIGHT_WIDTH    0x143c
#define ATI_DP_GUI_MASTER_CNTL  0x146c
#define ATI_DP_BRUSH_FRGD_CLR   0x147c
#define ATI_DP_CNTL             0x16c0
#define ATI_DP_WRITE_MASK       0x16cc
#define ATI_DEFAULT_SC_BR       0x16e8

/* Bit / field values. */
#define ATI_PLL_WR_EN           0x00000080
#define ATI_CRTC_PIX_WIDTH_8BPP 0x00000200
#define ATI_CRTC_PIX_WIDTH_16BPP 0x00000400
#define ATI_CRTC_EXT_DISP_EN    0x01000000
#define ATI_CRTC_EN             0x02000000
#define ATI_CRTC_TILE_EN        0x00008000
#define ATI_DAC_8BIT_EN         0x00000100
#define ATI_DAC_CMP_EN          0x00000008
#define ATI_DAC_CMP_OUTPUT      0x00000080
#define ATI_MM_INDEX_VRAM       0x80000000
#define ATI_DP_LEFT_TO_RIGHT    0x00000001
#define ATI_DP_TOP_TO_BOTTOM    0x00000002
#define ATI_GMC_DST_POC         0x00000002 /* DST pitch/offset from registers */
#define ATI_GMC_BRUSH_SOLID     0x000000d0
#define ATI_GMC_ROP3_PATCOPY    0x00f00000

typedef struct {
    QTestState *qts;
    QGenericPCIBus gbus;
    QPCIDevice *dev;
    uint64_t mmio;                     /* BAR2 - MMIO register aperture */
    uint64_t fb;                       /* BAR0 - linear framebuffer      */
} ATITestDev;

static void ati_dev_open_chip(ATITestDev *a, const char *extra,
                              uint16_t device)
{
    a->qts = extra ? ia64_vpc_start(extra) : ia64_vpc_start(NULL);
    ia64_qpci_init_on_bus(&a->gbus, a->qts, IA64_460GX_GXB_BUS);
    a->dev = qpci_device_find(&a->gbus.bus, QPCI_DEVFN(ATI_SLOT, 0));
    g_assert_nonnull(a->dev);
    g_assert_cmphex(qpci_config_readw(a->dev, PCI_VENDOR_ID), ==, 0x1002);
    g_assert_cmphex(qpci_config_readw(a->dev, PCI_DEVICE_ID), ==, device);
    a->mmio = qpci_config_readl(a->dev, PCI_BASE_ADDRESS_2) & 0xfffffff0;
    a->fb = qpci_config_readl(a->dev, PCI_BASE_ADDRESS_0) & 0xfffffff0;
    g_assert_cmphex(a->mmio, ==, 0xf5000000);
    g_assert_cmphex(a->fb, ==, 0xf0000000);
}

/* The Pro tests name it: the 460gx board's own card is the GL. */
static void ati_dev_open(ATITestDev *a, const char *extra)
{
    g_autofree char *args = g_strdup_printf("-machine vga=rage128 %s",
                                            extra ?: "");

    ati_dev_open_chip(a, args, 0x5046);
    qtest_writel(a->qts, a->mmio + ATI_DP_WRITE_MASK, 0xffffffff);
}

static void ati_dev_close(ATITestDev *a)
{
    g_free(a->dev);
    qtest_quit(a->qts);
}

static inline void ati_wr(ATITestDev *a, uint32_t off, uint32_t v)
{
    qtest_writel(a->qts, a->mmio + off, v);
}

static inline uint32_t ati_rd(ATITestDev *a, uint32_t off)
{
    return qtest_readl(a->qts, a->mmio + off);
}

/* Read PLL register 'idx' through the CLOCK_CNTL_INDEX/DATA window. */
static uint32_t ati_pll_rd(ATITestDev *a, uint32_t idx)
{
    ati_wr(a, ATI_CLOCK_CNTL_INDEX, idx & 0x3f);
    return ati_rd(a, ATI_CLOCK_CNTL_DATA);
}

/* Write PLL register 'idx' with PLL_WR_EN asserted. */
static void ati_pll_wr(ATITestDev *a, uint32_t idx, uint32_t v)
{
    ati_wr(a, ATI_CLOCK_CNTL_INDEX, ATI_PLL_WR_EN | (idx & 0x3f));
    ati_wr(a, ATI_CLOCK_CNTL_DATA, v);
}

/*
 * The GXB's function 1 on the chipset bus: the AGP bridge's identity, its AGP
 * capability at E0h (agp460 reads the target capability there), and the GART
 * SRAM window at FE20_0000.  Status: sideband, fast writes, 1x/2x/4x (SSDM
 * 1.5.3), 16 requests (p.2-25) and 4G (Spec Update, GXB erratum 2).
 */
#define IA64_AGP_BAPBASE        0x98
#define IA64_AGP_GXBCTL         0xa0
#define IA64_AGP_AGPSIZ         0xa2
#define IA64_AGP_CAP            0xe0
#define IA64_AGP_GART_WINDOW    0x00000000fe200000ULL
#define IA64_AGP_APERTURE_BASE  IA64_460GX_AGP_APERTURE_BASE
#define IA64_GXB_READB(q, r)    ia64_cfg_readb((q), 0xff, 0x14, 1, (r))
#define IA64_GXB_READL(q, r)    cf8_readl((q), 0xff, 0x14, 1, (r))
#define IA64_GXB_WRITEL(q, r, v) cf8_writel((q), 0xff, 0x14, 1, (r), (v))

static void test_agp_gxb(void)
{
    QTestState *qts = qtest_init("-machine 460gx -m 256M -S");

    g_assert_cmphex(IA64_GXB_READL(qts, PCI_VENDOR_ID), ==, 0x84ea8086);
    g_assert_cmphex(IA64_GXB_READL(qts, PCI_CLASS_REVISION) >> 16, ==,
                    PCI_CLASS_BRIDGE_HOST);
    g_assert_cmphex(IA64_GXB_READB(qts, PCI_STATUS) & PCI_STATUS_CAP_LIST, ==,
                    PCI_STATUS_CAP_LIST);
    g_assert_cmphex(IA64_GXB_READB(qts, PCI_CAPABILITY_LIST), ==,
                    IA64_AGP_CAP);
    g_assert_cmphex(IA64_GXB_READL(qts, IA64_AGP_CAP), ==, 0x00200002);
    g_assert_cmphex(IA64_GXB_READL(qts, IA64_AGP_CAP + PCI_AGP_STATUS), ==,
                    0x0f000237);
    /* The command takes rate, fast write, 4G, AGP and sideband enables. */
    IA64_GXB_WRITEL(qts, IA64_AGP_CAP + PCI_AGP_COMMAND, 0xffffffff);
    g_assert_cmphex(IA64_GXB_READL(qts, IA64_AGP_CAP + PCI_AGP_COMMAND), ==,
                    0x00000337);

    /* 4 KiB GART pages, and no aperture until firmware sets a size. */
    g_assert_cmphex(IA64_GXB_READB(qts, IA64_AGP_GXBCTL) & 0x02, ==, 0);
    g_assert_cmphex(IA64_GXB_READB(qts, IA64_AGP_AGPSIZ), ==, 0);

    /*
     * The SRAM window is writable at its fixed address.  Parity bit 26 is
     * the hardware's: it reads back even parity over the entry (SSDM
     * 7.1.1.3), whatever was written there.
     */
    qtest_writel(qts, IA64_AGP_GART_WINDOW + 4 * 7, 0x03001234);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW + 4 * 7), ==,
                    0x07001234);
    qtest_writel(qts, IA64_AGP_GART_WINDOW + 4 * 8, 0x04000005);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW + 4 * 8), ==,
                    0x00000005);
    /*
     * The board's 1 MB SRAM fills the GXB's SADDR[17:0]: the vendor
     * firmware's probe entry at FE2F_FFF0 holds a value of its own.  The
     * SAC sends FE20_0000-FE3F_FFFF to the GXB (p.4-3), which does not
     * decode FE30_0000 up (7.1.2), and FE00_0000 is not the SRAM.
     */
    qtest_writel(qts, IA64_AGP_GART_WINDOW + 0xffff0, 0x005a5a5a);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW + 0xffff0), ==,
                    0x005a5a5a);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW), ==, 0);
    qtest_writel(qts, IA64_AGP_GART_WINDOW + 1 * MiB, 0x03005678);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW + 1 * MiB), ==,
                    0xffffffff);
    g_assert_cmphex(qtest_readl(qts, 0xfe000000ULL + 4 * 7), ==, 0xffffffff);

    qtest_quit(qts);
}

/*
 * A 256 KB SRAM leaves SADDR[17:16] open, so it repeats through the GXB's
 * 1 MB range: the vendor firmware's probe at FE2F_FFF0 finds a cell there too.
 */
static void test_agp_sram_alias(void)
{
    QTestState *qts = qtest_init("-machine 460gx -m 256M -S "
                                 "-global ia64-agp-gxb.sram-size=262144");

    qtest_writel(qts, IA64_AGP_GART_WINDOW + 0xffff0, 0x005a5a5a);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW + 0x3fff0), ==,
                    0x005a5a5a);
    qtest_writel(qts, IA64_AGP_GART_WINDOW + 256 * KiB, 0x00000011);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW), ==, 0x00000011);
    qtest_quit(qts);
}

/*
 * agp=off leaves the GART SRAM out: the window keeps nothing, and the
 * bridge's AGP capability is still there, as on the silicon.
 */
static void test_agp_off(void)
{
    QTestState *qts = qtest_init("-machine 460gx,agp=off -m 3G -S");

    g_assert_cmphex(IA64_GXB_READL(qts, PCI_VENDOR_ID), ==, 0x84ea8086);
    g_assert_cmphex(IA64_GXB_READL(qts, IA64_AGP_CAP) & 0xff, ==,
                    PCI_CAP_ID_AGP);
    qtest_writel(qts, IA64_AGP_GART_WINDOW, 0x005a5a5a);
    g_assert_cmphex(qtest_readl(qts, IA64_AGP_GART_WINDOW), ==, 0);
    qtest_quit(qts);
}

/* Config space: the machine reports the documented SVID=vendor/SID=device. */
static void test_ati_config_ids(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    0x1002);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_SUBSYSTEM_ID), ==, 0x5046);
    ati_dev_close(&a);
}

/*
 * With agp=on the Rage 128 Pro shows its AGP 2.0 capability at 50h: 1x, 2x
 * and 4x, sideband, 32 requests, SBA_EN read-only 1 (RRG-G04500-C).  Power
 * management follows at 5Ch: PMI 1.1, D1.
 */
static void test_ati_pro_agp_capability(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    g_assert_true(qpci_config_readw(a.dev, PCI_STATUS) & PCI_STATUS_CAP_LIST);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_CAPABILITY_LIST), ==, 0x50);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x50), ==, 0x00205c02);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x54), ==, 0x1f000207);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x58), ==, 0x00000200);
    qpci_config_writel(a.dev, 0x58, 0xffffffff);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x58), ==, 0xff000307);
    ati_dev_close(&a);

    ati_dev_open(&a, "-machine agp=off");
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_CAPABILITY_LIST), ==, 0x5c);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x5c), ==, 0x02020001);
    ati_dev_close(&a);
}

/*
 * The Rage 128 GL AGP (1002:5246, RRG-G04100-C): AGP 1.0 at 50h with 1x and
 * 2x, pointing on to power management at 5Ch, the end of the list: PMI 1.0,
 * D1 but not D2, only POWER_STATE writable.
 */
static void test_ati_gl_capabilities(void)
{
    ATITestDev a;

    ati_dev_open_chip(&a, NULL, 0x5246);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    0x1002);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_SUBSYSTEM_ID), ==, 0x5246);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_CAPABILITY_LIST), ==, 0x50);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x50), ==, 0x00105c02);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x54), ==, 0x1f000203);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x58), ==, 0x00000200);
    qpci_config_writel(a.dev, 0x58, 0xffffffff);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x58), ==, 0xff000303);
    qpci_config_writel(a.dev, 0x58, 0);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x58), ==, 0);

    g_assert_cmphex(qpci_config_readl(a.dev, 0x5c), ==, 0x02010001);
    qpci_config_writew(a.dev, 0x60, 0xffff);
    g_assert_cmphex(qpci_config_readw(a.dev, 0x60), ==, 0x0003);
    qpci_config_writew(a.dev, 0x60, 0x0002);            /* no D2 */
    g_assert_cmphex(qpci_config_readw(a.dev, 0x60), ==, 0x0003);
    qpci_config_writew(a.dev, 0x60, 0x0000);
    g_assert_cmphex(qpci_config_readw(a.dev, 0x60), ==, 0x0000);
    ati_dev_close(&a);

    ati_dev_open_chip(&a, "-machine agp=off", 0x5246);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_CAPABILITY_LIST), ==, 0x5c);
    ati_dev_close(&a);
}

/*
 * The same GL strapped for PCI (1002:5245, "RE"): no AGP capability, also on
 * a board with agp=on, so power management at 5Ch is the whole list; and
 * CONFIG_XSTRAP reads PCI mode 2 where the AGP part reads mode 4
 * (GCS-C04100 Table 4-8).
 */
static void test_ati_gl_pci(void)
{
    ATITestDev a;

    ati_dev_open_chip(&a, "-machine vga=rage128glpci", 0x5245);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    0x1002);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_SUBSYSTEM_ID), ==, 0x5245);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_CAPABILITY_LIST), ==, 0x5c);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x5c), ==, 0x02010001);
    g_assert_cmphex(qtest_readl(a.qts, a.mmio + 0xe4), ==, 0x12);
    ati_dev_close(&a);

    ati_dev_open_chip(&a, NULL, 0x5246);
    g_assert_cmphex(qtest_readl(a.qts, a.mmio + 0xe4), ==, 0);
    ati_dev_close(&a);
}

/*
 * Indirect PLL register file: the state after POST, PLL_WR_EN gating, the
 * 6-bit index mask, and the PPLL_ATOMIC_UPDATE "update pending" bit (bit 15
 * of indices 0x03..0x07) that hardware reports as clear once settled.
 */
static void test_ati_pll_regfile(void)
{
    ATITestDev a;
    uint32_t pll;

    ati_dev_open(&a, NULL);

    /* PPLL, XPLL and MPLL out of reset and awake, and the clock sources */
    g_assert_cmphex(ati_pll_rd(&a, 0x01), ==, 0x000000f7);
    g_assert_cmphex(ati_pll_rd(&a, 0x02), ==, 0x0000cc00);
    g_assert_cmphex(ati_pll_rd(&a, 0x0b), ==, 0x0000cc00);
    g_assert_cmphex(ati_pll_rd(&a, 0x0e), ==, 0x0000cc00);
    g_assert_cmphex(ati_pll_rd(&a, 0x08) & 3, ==, 3);
    g_assert_cmphex(ati_pll_rd(&a, 0x10), ==, 0x7a770000);
    /* XCLK = 2 * 29.50 MHz * N / M / 2 = 120 MHz, the BIOS table's clock */
    pll = ati_pll_rd(&a, 0x0a);
    g_assert_cmpuint(pll & 0xff, !=, 0);
    g_assert_cmphex(ati_pll_rd(&a, 0x0d) & 0xf, ==, 2);
    g_assert_cmpuint(2950 * ((pll >> 8) & 0xff) / (pll & 0xff), ==, 12000);
    /* MEM_ADDR_CONFIG: 128 bits, 16 MB as 11 rows, 8 columns and 2 banks */
    g_assert_cmphex(ati_rd(&a, 0x148), ==, 0x00020102);
    /* BM_QUEUE_FREE_STATUS: every bus-master queue free */
    g_assert_cmphex(ati_rd(&a, 0xa14), ==, 0x00802222);

    /* a write without PLL_WR_EN is dropped */
    ati_wr(&a, ATI_CLOCK_CNTL_INDEX, 0x02);           /* no WR_EN */
    ati_wr(&a, ATI_CLOCK_CNTL_DATA, 0xdeadbeef);
    g_assert_cmphex(ati_pll_rd(&a, 0x02), ==, 0x0000cc00);

    /* with PLL_WR_EN it sticks; the index masks to 6 bits on read-back */
    ati_pll_wr(&a, 0x02, 0x00001234);
    ati_wr(&a, ATI_CLOCK_CNTL_INDEX, 0x40 | 0x02);    /* high bits ignored */
    g_assert_cmphex(ati_rd(&a, ATI_CLOCK_CNTL_DATA), ==, 0x00001234);

    /* PPLL_ATOMIC_UPDATE: bit 15 of idx 0x03 reads back cleared */
    ati_pll_wr(&a, 0x03, 0x0000800c);
    g_assert_cmphex(ati_pll_rd(&a, 0x03), ==, 0x0000000c);
    /* a non-atomic index keeps bit 15 */
    ati_pll_wr(&a, 0x02, 0x00008111);
    g_assert_cmphex(ati_pll_rd(&a, 0x02), ==, 0x00008111);

    ati_dev_close(&a);
}

/*
 * DAC load-sense: with the comparator enabled the model reports a connected
 * CRT (DAC_CMP_OUTPUT set); with it disabled the bit stays clear.
 */
static void test_ati_dac_load_sense(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    ati_wr(&a, ATI_DAC_CNTL, 0);
    g_assert_cmphex(ati_rd(&a, ATI_DAC_CNTL) & ATI_DAC_CMP_OUTPUT, ==, 0);
    ati_wr(&a, ATI_DAC_CNTL, ATI_DAC_CMP_EN);
    g_assert_cmphex(ati_rd(&a, ATI_DAC_CNTL) & ATI_DAC_CMP_OUTPUT, ==,
                    ATI_DAC_CMP_OUTPUT);
    ati_dev_close(&a);
}

/* MM_INDEX/MM_DATA indirection to both the register file and to VRAM. */
static void test_ati_mm_index_indirect(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);

    /* register indirection: reach DAC_CNTL through MM_DATA */
    ati_wr(&a, ATI_DAC_CNTL, ATI_DAC_CMP_EN);
    ati_wr(&a, ATI_MM_INDEX, ATI_DAC_CNTL);
    g_assert_cmphex(ati_rd(&a, ATI_MM_DATA) & ATI_DAC_CMP_OUTPUT, ==,
                    ATI_DAC_CMP_OUTPUT);

    /* VRAM indirection (MM_INDEX bit 31): write then read back, and confirm
     * it really landed in VRAM as seen through the framebuffer BAR. */
    ati_wr(&a, ATI_MM_INDEX, ATI_MM_INDEX_VRAM | 0x40000);
    ati_wr(&a, ATI_MM_DATA, 0xcafef00d);
    ati_wr(&a, ATI_MM_INDEX, ATI_MM_INDEX_VRAM | 0x40000);
    g_assert_cmphex(ati_rd(&a, ATI_MM_DATA), ==, 0xcafef00d);
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x40000), ==, 0xcafef00d);

    ati_dev_close(&a);
}

/*
 * GUI_SCRATCH_REG0-5 (RAGE 128 PRO RRG): six read/write scratch registers,
 * 0 at reset.  The r128 DRM frees its DMA buffers by the age the CCE writes
 * to REG1, so a register that reads back 0 hangs it once every buffer has
 * been used.
 */
#define ATI_GUI_SCRATCH_REG0    0x15e0

static void test_ati_gui_scratch(void)
{
    ATITestDev a;
    unsigned i;

    ati_dev_open(&a, NULL);
    for (i = 0; i < 6; i++) {
        g_assert_cmphex(ati_rd(&a, ATI_GUI_SCRATCH_REG0 + i * 4), ==, 0);
    }
    for (i = 0; i < 6; i++) {
        ati_wr(&a, ATI_GUI_SCRATCH_REG0 + i * 4, 0x5a000000 | i);
    }
    for (i = 0; i < 6; i++) {
        g_assert_cmphex(ati_rd(&a, ATI_GUI_SCRATCH_REG0 + i * 4), ==,
                        0x5a000000 | i);
    }
    ati_dev_close(&a);
}

/*
 * PCI ROM BAR: the machine patches the stock SeaVGABIOS with the ATI tables a
 * native Rage 128 driver validates (ia64_vpc_install_ati_rom_tables): the
 * " 761295520" signature at 0x30, a PCIR structure restated to the
 * adapter's id, and a valid overall checksum over the (grown) declared image.
 */
static void ati_check_rom_bar_tables(const char *extra, uint16_t device,
                                     uint32_t pll_max)
{
    ATITestDev a;
    uint32_t rom_bar;
    uint64_t rom_base;
    uint8_t *rom;
    uint32_t declared, pcir, i;
    uint8_t checksum = 0;
    int sig_at = -1;

    ati_dev_open_chip(&a, extra, device);
    /*
     * The machine assigns the ROM BAR but deliberately leaves decode OFF (an
     * XP VideoPortGetAccessRanges workaround); readers enable it transiently,
     * exactly as videoprt/pci.sys do around VideoPortGetRomImage.
     */
    rom_bar = qpci_config_readl(a.dev, PCI_ROM_ADDRESS);
    rom_base = rom_bar & 0xfffff800;
    g_assert_cmphex(rom_base, ==, 0xf6000000);
    qpci_config_writel(a.dev, PCI_ROM_ADDRESS, rom_base | 1); /* enable decode */

    rom = g_malloc(0x10000);
    qtest_memread(a.qts, rom_base, rom, 0x10000);
    g_assert_cmphex(rom[0], ==, 0x55);
    g_assert_cmphex(rom[1], ==, 0xaa);
    declared = (uint32_t)rom[2] * 512;
    g_assert_cmpuint(declared, >, 0);
    g_assert_cmpuint(declared, <=, 0x10000);

    /* signature the ATI drivers look for, at the documented 0x30 */
    g_assert_cmpmem(rom + 0x30, 10, " 761295520", 10);
    for (i = 0; i + 10 <= declared; i++) {
        if (memcmp(rom + i, " 761295520", 10) == 0) {
            sig_at = i;
            break;
        }
    }
    g_assert_cmpint(sig_at, ==, 0x30);

    /*
     * The ATI header and PLL block must sit inside the first 8 KB: the
     * miniport maps the C0000h shadow of this image one page at a time.
     */
    {
        uint32_t hdr = lduw_le_p(rom + 0x48);
        uint32_t pll = lduw_le_p(rom + hdr + 0x30);

        g_assert_cmpuint(hdr + 0x40, <=, 0x2000);
        g_assert_cmpuint(pll + 0x32, <=, 0x2000);
        g_assert_cmphex(lduw_le_p(rom + hdr + 0x14), ==, hdr);
        g_assert_cmpuint(lduw_le_p(rom + pll + 0x08), ==, 12000);
        g_assert_cmpuint(lduw_le_p(rom + pll + 0x0a), ==, 12000);
        g_assert_cmpuint(lduw_le_p(rom + pll + 0x0e), ==, 2950);
        g_assert_cmpuint(ldl_le_p(rom + pll + 0x16), ==, pll_max);
        g_assert_cmpuint(ldl_le_p(rom + pll + 0x22), ==, pll_max);
        g_assert_cmpuint(lduw_le_p(rom + pll + 0x2e), ==, pll_max & 0xffff);
    }

    /* PCIR restated to this adapter (EFI 1.10 wants it to match the header) */
    pcir = lduw_le_p(rom + 0x18);
    g_assert_cmpuint(pcir + 0x18, <=, declared);
    g_assert_cmpmem(rom + pcir, 4, "PCIR", 4);
    g_assert_cmphex(lduw_le_p(rom + pcir + 4), ==, 0x1002);
    g_assert_cmphex(lduw_le_p(rom + pcir + 6), ==, device);
    g_assert_cmphex(lduw_le_p(rom + pcir + 0x10), ==, declared / 512);

    /* the grown image checksums to zero */
    for (i = 0; i < declared; i++) {
        checksum += rom[i];
    }
    g_assert_cmphex(checksum, ==, 0);

    g_free(rom);
    ati_dev_close(&a);
}

static void test_ati_rom_bar_tables(void)
{
    ati_check_rom_bar_tables("-machine vga=rage128", 0x5046, 40000);
}

/* The GL's PLLs reach 250 MHz (GCS-C04100 section 4.7). */
static void test_ati_gl_rom_bar_tables(void)
{
    ati_check_rom_bar_tables(NULL, 0x5246, 25000);
    ati_check_rom_bar_tables("-machine vga=rage128glpci", 0x5245, 25000);
}

/*
 * Program a solid-colour rectangle through the 2D engine and read it back out
 * of VRAM.  Exercises the DP_GUI_MASTER_CNTL datatype decode, the RAGE 128
 * DST_PITCH*bpp byte-stride rule, the brush/ROP fill path and ati_stpix.  At
 * 24bpp this is the case that used to abort in stn_he_p on a 3-byte store.
 */
static void ati_do_fill(ATITestDev *a, unsigned datatype, unsigned bypp,
                        uint32_t pitch_regs, uint32_t color)
{
    const uint32_t dst_off = 0x100000;
    const unsigned width = 32, height = 4;
    unsigned x, y, b;
    uint32_t gmc = (datatype << 8) | ATI_GMC_BRUSH_SOLID |
                   ATI_GMC_ROP3_PATCOPY | ATI_GMC_DST_POC;

    ati_wr(a, ATI_DEFAULT_SC_BR, 0x1fff1fff);         /* no clipping */
    ati_wr(a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(a, ATI_DST_OFFSET, dst_off);
    ati_wr(a, ATI_DST_PITCH, pitch_regs);
    ati_wr(a, ATI_DP_BRUSH_FRGD_CLR, color);
    ati_wr(a, ATI_DP_GUI_MASTER_CNTL, gmc);
    ati_wr(a, ATI_DST_Y_X, 0);
    /* the DST_HEIGHT_WIDTH write triggers the blit */
    ati_wr(a, ATI_DST_HEIGHT_WIDTH, (height << 16) | width);

    /* every pixel of the rectangle carries the fill colour, byte-exact */
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            uint64_t p = a->fb + dst_off + y * (width * bypp) + x * bypp;

            for (b = 0; b < bypp; b++) {
                g_assert_cmphex(qtest_readb(a->qts, p + b), ==,
                                (color >> (b * 8)) & 0xff);
            }
        }
    }
}

static void test_ati_2d_solid_fill(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    /* DST_PITCH is in units of 8 pixels; byte stride = pitch * bpp. */
    ati_do_fill(&a, 2, 1, 32 / 8,     0x0000005a);     /* 8bpp  */
    ati_do_fill(&a, 3, 2, 32 / 8,     0x00001234);     /* 16bpp */
    ati_do_fill(&a, 6, 4, 32 / 8,     0x11223344);     /* 32bpp */
    ati_dev_close(&a);
}

/*
 * 24bpp fill: the RAGE 128 treats the surface as byte-wide, so the driver
 * pre-triples the pitch register; the model must store 3-byte pixels without
 * tripping stn_he_p (fixed in 605127d/d2140f0) and land them contiguously.
 */
static void test_ati_2d_fill_24bpp(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    /* 24bpp: driver folds the *3 into the register -> (width/8)*3. */
    ati_do_fill(&a, 5, 3, (32 / 8) * 3, 0x00334455);
    ati_dev_close(&a);
}

/* Extra setup-engine / 2D-engine register offsets. */
#define ATI_DP_BRUSH_BKGD_CLR   0x1478
#define ATI_BRUSH_Y_X           0x1474
#define ATI_BRUSH_DATA0         0x1480
#define ATI_BRUSH_DATA1         0x1484
#define ATI_SRC_OFFSET          0x15ac
#define ATI_SRC_PITCH           0x15b0
#define ATI_SRC_Y_X             0x1434
#define ATI_SC_TOP_LEFT         0x16ec
#define ATI_SC_BOTTOM_RIGHT     0x16f0
#define ATI_SCALE_3D_CNTL       0x1a00
#define ATI_SETUP_CNTL          0x1bc4
#define ATI_SU_DDA_BASE         0x1a40      /* per-channel {dx,dy,val}, 12B/ch */
#define ATI_GMC_SRC_POC         0x00000001
#define ATI_ROP3_SRCCOPY        0x00cc0000
#define ATI_ROP3_SRCINVERT      0x00660000
/* Draw what the 3D pipe delivers: SCALE_3D_FCN stays, and SRCCOPY. */
#define ATI_GMC_3D              (0x08000000 | ATI_ROP3_SRCCOPY)
#define ATI_ROP3_SRCPAINT       0x00ee0000

static inline void ati_vram_wr32(ATITestDev *a, uint32_t off, uint32_t v)
{
    qtest_writel(a->qts, a->fb + off, v);
}

static inline uint32_t ati_vram_rd32(ATITestDev *a, uint32_t off)
{
    return qtest_readl(a->qts, a->fb + off);
}

/*
 * Caption gradient: the ati2draa driver programs the 2D setup engine's
 * per-channel colour DDA (0x1a40..) and issues a solid rectangle paint with
 * SCALE_3D_CNTL enabled and SETUP_CNTL COLOR_FCN = Gouraud; the engine then
 * interpolates the colour across the rectangle instead of using the brush.
 * Colour_c(x,y) = val_c + (dx_c*(x-x0) + dy_c*(y-y0))*step, clamped, where
 * step is 3 at 24bpp, by which the driver divides both slopes, and 1
 * otherwise.  The test programs a known plane and checks the engine
 * reproduces the formula.
 */
static void ati_run_gradient(ATITestDev *a, unsigned datatype, unsigned bypp,
                             int step, const int32_t val[3],
                             const int32_t dx[3], const int32_t dy[3])
{
    const uint32_t dst_off = 0x100000;
    const unsigned w = 32, h = 4, pitch = (bypp == 3) ? (w / 8) * 3 : w / 8;
    const uint32_t stride = pitch * ((bypp == 3) ? 8 : bypp * 8);
    unsigned ch, x, y, b;

    ati_wr(a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(a, ATI_SC_TOP_LEFT, 0);
    ati_wr(a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(a, ATI_DST_OFFSET, dst_off);
    ati_wr(a, ATI_DST_PITCH, pitch);
    ati_wr(a, ATI_DP_GUI_MASTER_CNTL,
           (datatype << 8) | ATI_GMC_DST_POC | ATI_GMC_3D);
    ati_wr(a, ATI_SCALE_3D_CNTL, 0x40);               /* setup block enable */
    ati_wr(a, ATI_SETUP_CNTL, 4 << 3);                /* COLOR_FCN = Gouraud */
    for (ch = 0; ch < 3; ch++) {
        ati_wr(a, ATI_SU_DDA_BASE + ch * 0xc + 0, (uint32_t)dx[ch]);
        ati_wr(a, ATI_SU_DDA_BASE + ch * 0xc + 4, (uint32_t)dy[ch]);
        ati_wr(a, ATI_SU_DDA_BASE + ch * 0xc + 8, (uint32_t)val[ch]);
    }
    ati_wr(a, ATI_DST_Y_X, 0);
    ati_wr(a, ATI_DST_HEIGHT_WIDTH, (h << 16) | w);   /* triggers the paint */

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint8_t exp[3];                            /* R,G,B */
            uint64_t p = a->fb + dst_off + y * stride + x * bypp;

            for (ch = 0; ch < 3; ch++) {
                int64_t v = (int64_t)val[ch] +
                            (int64_t)dx[ch] * (int)x * step +
                            (int64_t)dy[ch] * (int)y * step;
                int iv = (int)(v >> 16);

                exp[ch] = iv < 0 ? 0 : iv > 255 ? 255 : iv;
            }
            if (bypp >= 3) {                            /* stored B,G,R(,A) */
                g_assert_cmphex(qtest_readb(a->qts, p + 0), ==, exp[2]);
                g_assert_cmphex(qtest_readb(a->qts, p + 1), ==, exp[1]);
                g_assert_cmphex(qtest_readb(a->qts, p + 2), ==, exp[0]);
            } else if (bypp == 2) {                     /* RGB565 */
                uint16_t px = qtest_readw(a->qts, p);
                g_assert_cmpuint((px >> 11) & 0x1f, ==, exp[0] >> 3);
                g_assert_cmpuint((px >> 5) & 0x3f, ==, exp[1] >> 2);
                g_assert_cmpuint(px & 0x1f, ==, exp[2] >> 3);
            }
            (void)b;
        }
    }
}

static void test_ati_gradient_32bpp(void)
{
    ATITestDev a;
    /* horizontal ramp on R, flat G/B (16.16). */
    const int32_t val[3] = { 16 << 16, 64 << 16, 128 << 16 };
    const int32_t dx[3]  = { 1 << 16, 0, 0 };
    const int32_t dy[3]  = { 0, 0, 0 };

    ati_dev_open(&a, NULL);
    ati_run_gradient(&a, 6, 4, 1, val, dx, dy);
    ati_dev_close(&a);
}

static void test_ati_gradient_24bpp(void)
{
    ATITestDev a;
    const int32_t val[3] = { 16 << 16, 64 << 16, 128 << 16 };
    const int32_t dx[3]  = { (1 << 16) / 3, 0, 0 };
    const int32_t dy[3]  = { 0, 0, 0 };

    ati_dev_open(&a, NULL);
    ati_run_gradient(&a, 5, 3, 3, val, dx, dy);
    ati_run_gradient(&a, 5, 3, 3, val, dy, dx);
    ati_dev_close(&a);
}

static void ati_gradient_plane(ATITestDev *a)
{
    for (unsigned i = 0; i < 9; i++) {
        ati_wr(a, ATI_SU_DDA_BASE + i * 4, i % 3 == 2 ? 16 << 16 : 0);
    }
}

/*
 * A row past 4 GB, which DST_Y and the largest DST_PITCH reach, is outside
 * VRAM: its offset must not wrap to a valid one.  6 GB of RAM put the end of
 * such a dirty range past the first block of the dirty bitmap (8 GB).
 */
static void test_ati_gradient_past_vram(void)
{
    ATITestDev a;
    const uint32_t stride = 0x3fff * 32, base = 0x200000;
    const uint32_t wrapped = (uint32_t)(8193ull * stride);

    ati_dev_open(&a, "-m 6G");
    ati_vram_wr32(&a, 0, 0x12345678);
    ati_vram_wr32(&a, wrapped, 0x12345678);
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    ati_wr(&a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(&a, ATI_DST_OFFSET, 0);
    ati_wr(&a, ATI_DST_PITCH, stride / 32);
    ati_wr(&a, ATI_DP_GUI_MASTER_CNTL,
           (6 << 8) | ATI_GMC_DST_POC | ATI_GMC_3D);
    ati_wr(&a, ATI_SCALE_3D_CNTL, 0x40);
    ati_wr(&a, ATI_SETUP_CNTL, 4 << 3);
    ati_gradient_plane(&a);
    ati_wr(&a, ATI_DST_Y_X, 8000 << 16);
    ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (400 << 16) | 16);
    g_assert_cmphex(ati_vram_rd32(&a, 0), ==, 0x12345678);
    g_assert_cmphex(ati_vram_rd32(&a, wrapped), ==, 0x12345678);

    /* Starts in VRAM and ends past 4 GB: only the part in VRAM is dirty. */
    ati_gradient_plane(&a);
    ati_wr(&a, ATI_DST_OFFSET, base);
    ati_wr(&a, ATI_DST_Y_X, 0);
    ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (8192 << 16) | 1);
    g_assert_cmphex(ati_vram_rd32(&a, base), ==, 0xff101010);
    g_assert_cmphex(ati_vram_rd32(&a, base + stride), ==, 0xff101010);
    ati_dev_close(&a);
}

/*
 * ROP3 00h (BLACKNESS) and FFh (WHITENESS) write every bit of a 32 bpp pixel
 * 0 or 1, whatever the VGA palette holds.
 */
static void test_ati_black_white(void)
{
    ATITestDev a;
    const uint32_t dst_off = 0x100000;
    const unsigned w = 8;
    unsigned rop, x;

    ati_dev_open(&a, NULL);
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    ati_wr(&a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(&a, ATI_DST_OFFSET, dst_off);
    ati_wr(&a, ATI_DST_PITCH, w / 8);
    for (rop = 0; rop < 2; rop++) {
        for (x = 0; x < w; x++) {
            qtest_writel(a.qts, a.fb + dst_off + x * 4, 0x12345678);
        }
        /* datatype 32bpp, solid brush, ROP 00h or FFh, dst from regs */
        ati_wr(&a, ATI_DP_GUI_MASTER_CNTL, (6 << 8) | (0xd << 4) |
               (rop ? 0x00ff0000 : 0) | ATI_GMC_DST_POC);
        ati_wr(&a, ATI_DST_Y_X, 0);
        ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (1 << 16) | 4);
        for (x = 0; x < w; x++) {
            g_assert_cmphex(qtest_readl(a.qts, a.fb + dst_off + x * 4), ==,
                            x >= 4 ? 0x12345678 :
                            rop ? 0xffffffff : 0x00000000);
        }
    }
    ati_dev_close(&a);
}

/*
 * 8x8 monochrome pattern brush (PATCOPY, brush type 0): the pattern bit at
 * (x,y) selects foreground vs background.  With GMC_BYTE_PIX_ORDER (bit 14)
 * clear the leftmost pixel is the byte's MSB ("0=pixel order from MSBit to
 * LSBit", RRG DP_GUI_MASTER_CNTL); set, its LSB, as r128_accel.c uses it.
 */
static void test_ati_pattern_brush(void)
{
    ATITestDev a;
    const uint32_t dst_off = 0x100000;
    const unsigned w = 8, h = 4;
    unsigned x, y, lsb_first;

    ati_dev_open(&a, NULL);
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    ati_wr(&a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(&a, ATI_DST_OFFSET, dst_off);
    ati_wr(&a, ATI_DST_PITCH, w / 8);
    ati_wr(&a, ATI_DP_BRUSH_FRGD_CLR, 0xaa);
    ati_wr(&a, ATI_DP_BRUSH_BKGD_CLR, 0xbb);
    ati_wr(&a, ATI_BRUSH_Y_X, 0);
    ati_wr(&a, ATI_BRUSH_DATA0, 0x55555555);          /* each row 0b01010101 */
    ati_wr(&a, ATI_BRUSH_DATA1, 0x55555555);
    for (lsb_first = 0; lsb_first < 2; lsb_first++) {
        /* datatype 8bpp, brush 0 (8x8 mono), ROP PATCOPY, dst from regs */
        ati_wr(&a, ATI_DP_GUI_MASTER_CNTL,
               (2 << 8) | ATI_GMC_ROP3_PATCOPY | ATI_GMC_DST_POC |
               (lsb_first << 14));
        ati_wr(&a, ATI_DST_Y_X, 0);
        ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (h << 16) | w);

        for (y = 0; y < h; y++) {
            for (x = 0; x < w; x++) {
                uint8_t exp = ((x & 1) ^ lsb_first) ? 0xaa : 0xbb;

                g_assert_cmphex(qtest_readb(a.qts,
                                            a.fb + dst_off + y * w + x),
                                ==, exp);
            }
        }
    }
    ati_dev_close(&a);
}

/*
 * Source/destination ROP blits (32bpp): the engine combines a source and the
 * existing destination per the ROP3 code.  Regresses the general-ROP path
 * (SRCINVERT was the XOR-trail case, SRCPAINT the OR case).
 */
static void ati_rop_case(ATITestDev *a, uint32_t rop3, uint32_t sc,
                         uint32_t dc, uint32_t expect)
{
    const uint32_t src_off = 0x200000, dst_off = 0x100000;
    const unsigned w = 8, h = 2;
    const uint32_t stride = (w / 8) * 32;              /* 32bpp byte stride */
    unsigned x, y;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            ati_vram_wr32(a, src_off + y * stride + x * 4, sc);
            ati_vram_wr32(a, dst_off + y * stride + x * 4, dc);
        }
    }
    ati_wr(a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(a, ATI_SC_TOP_LEFT, 0);
    ati_wr(a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(a, ATI_SRC_OFFSET, src_off);
    ati_wr(a, ATI_SRC_PITCH, w / 8);
    ati_wr(a, ATI_SRC_Y_X, 0);
    ati_wr(a, ATI_DST_OFFSET, dst_off);
    ati_wr(a, ATI_DST_PITCH, w / 8);
    ati_wr(a, ATI_DP_GUI_MASTER_CNTL,
           (6 << 8) | rop3 | ATI_GMC_SRC_POC | ATI_GMC_DST_POC);
    ati_wr(a, ATI_DST_Y_X, 0);
    ati_wr(a, ATI_DST_HEIGHT_WIDTH, (h << 16) | w);

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            g_assert_cmphex(ati_vram_rd32(a, dst_off + y * stride + x * 4),
                            ==, expect);
        }
    }
}

static void test_ati_rop_src_dst(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    ati_rop_case(&a, ATI_ROP3_SRCCOPY, 0x11223344, 0x55667788, 0x11223344);
    ati_rop_case(&a, ATI_ROP3_SRCINVERT, 0x11223344, 0x0f0f0f0f, 0x1e2d3c4b);
    ati_rop_case(&a, ATI_ROP3_SRCPAINT, 0x11002200, 0x00330044, 0x11332244);
    ati_dev_close(&a);
}

/*
 * Overlapping same-surface SRCCOPY (a window move / scroll): pixman shears
 * overlapping copies, so the model memmoves each row walking away from the
 * destination.  Copy a strip of distinct-per-row values down by two rows and
 * confirm no row is clobbered before it is read.  Regresses the drag smear.
 */
static void test_ati_overlap_copy(void)
{
    ATITestDev a;
    const uint32_t off = 0x100000;
    const unsigned w = 8, h = 4;
    const uint32_t stride = (w / 8) * 32;
    unsigned x, y;

    ati_dev_open(&a, NULL);
    for (y = 0; y < 6; y++) {                          /* seed 6 distinct rows */
        for (x = 0; x < w; x++) {
            ati_vram_wr32(&a, off + y * stride + x * 4, 0x1000 + y);
        }
    }
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    ati_wr(&a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(&a, ATI_SRC_OFFSET, off);
    ati_wr(&a, ATI_SRC_PITCH, w / 8);
    ati_wr(&a, ATI_SRC_Y_X, 0);                        /* src rows 0..3 */
    ati_wr(&a, ATI_DST_OFFSET, off);
    ati_wr(&a, ATI_DST_PITCH, w / 8);
    ati_wr(&a, ATI_DP_GUI_MASTER_CNTL,
           (6 << 8) | ATI_ROP3_SRCCOPY | ATI_GMC_SRC_POC | ATI_GMC_DST_POC);
    ati_wr(&a, ATI_DST_Y_X, 2 << 16);                  /* dst rows 2..5 */
    ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (h << 16) | w);

    /* rows 0,1 untouched; rows 2..5 are the copied old rows 0..3 */
    for (x = 0; x < w; x++) {
        g_assert_cmphex(ati_vram_rd32(&a, off + 0 * stride + x * 4), ==,
                        0x1000);
        g_assert_cmphex(ati_vram_rd32(&a, off + 1 * stride + x * 4), ==,
                        0x1001);
        g_assert_cmphex(ati_vram_rd32(&a, off + 2 * stride + x * 4), ==,
                        0x1000);
        g_assert_cmphex(ati_vram_rd32(&a, off + 3 * stride + x * 4), ==,
                        0x1001);
        g_assert_cmphex(ati_vram_rd32(&a, off + 4 * stride + x * 4), ==,
                        0x1002);
        g_assert_cmphex(ati_vram_rd32(&a, off + 5 * stride + x * 4), ==,
                        0x1003);
    }
    ati_dev_close(&a);
}

/*
 * 14-bit SIGNED destination coordinates (ati_sext14): a caption whose left
 * edge is off-screen is encoded as a negative 14-bit X.  Exercised on the
 * gradient path, which is where it matters (an off-origin caption ramp).
 * Without sign extension DST_X = 0x3ffe reads as +16382, placing the whole
 * rectangle past the right scissor edge so columns 0..3 stay clear; with it
 * the origin is -2 and those columns render, interpolated from x0 = -2.
 */
static void test_ati_sext14_coord(void)
{
    ATITestDev a;
    const uint32_t dst_off = 0x100000;
    const int x0 = -2;
    const int32_t val[3] = { 16 << 16, 64 << 16, 128 << 16 };
    const int32_t dx[3]  = { 1 << 16, 0, 0 };
    unsigned x, ch;

    ati_dev_open(&a, NULL);
    for (x = 0; x < 8; x++) {                          /* clear the row */
        ati_vram_wr32(&a, dst_off + x * 4, 0);
    }
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    ati_wr(&a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(&a, ATI_DST_OFFSET, dst_off);
    ati_wr(&a, ATI_DST_PITCH, 8 / 8);
    ati_wr(&a, ATI_DP_GUI_MASTER_CNTL,
           (6 << 8) | ATI_GMC_DST_POC | ATI_GMC_3D);
    ati_wr(&a, ATI_SCALE_3D_CNTL, 0x40);
    ati_wr(&a, ATI_SETUP_CNTL, 4 << 3);
    for (ch = 0; ch < 3; ch++) {
        ati_wr(&a, ATI_SU_DDA_BASE + ch * 0xc + 0, (uint32_t)dx[ch]);
        ati_wr(&a, ATI_SU_DDA_BASE + ch * 0xc + 4, 0);
        ati_wr(&a, ATI_SU_DDA_BASE + ch * 0xc + 8, (uint32_t)val[ch]);
    }
    ati_wr(&a, ATI_DST_Y_X, 0x3ffe);                   /* x = -2 (sext14) */
    ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (1 << 16) | 6);   /* covers x -2..3 */

    /* columns 0..3 render with R interpolated from the negative origin */
    for (x = 0; x < 4; x++) {
        int r = 16 + ((int)x - x0);                    /* val_R + dx_R*(x-x0) */
        g_assert_cmphex(ati_vram_rd32(&a, dst_off + x * 4), ==,
                        0xff000000u | (uint32_t)r << 16 | (64 << 8) | 128);
    }
    for (x = 4; x < 8; x++) {                          /* untouched */
        g_assert_cmphex(ati_vram_rd32(&a, dst_off + x * 4), ==, 0);
    }
    ati_dev_close(&a);
}

#define ATI_CLR_CMP_CLR_SRC     0x15c4
#define ATI_CLR_CMP_MASK        0x15cc
#define ATI_CLR_CMP_CNTL        0x15c0
#define ATI_GMC_CLR_CMP_FCN_CLR 0x10000000 /* DP_GUI_MASTER_CNTL bit 28 */

/*
 * A GUI-master-control write with GMC_CLR_CMP_CNTL_DIS (bit 28) must clear the
 * colour-compare function (CLR_CMP_CNTL FN_SRC/FN_DST).  The XFree86 r128
 * driver sets this bit in the base control word of every op, so a colour key
 * enabled by a transparent (window-decoration) blit does not leak into the
 * following text/fill ops.  Without this, a stale key drops keyed pixels and
 * corrupts KDE's terminal text and window frames.
 */
static void test_ati_clr_cmp_clear(void)
{
    ATITestDev a;
    const uint32_t src_off = 0x200000, dst_off = 0x100000;
    const unsigned w = 4, h = 1;
    const uint32_t stride = (w / 8 ? w / 8 : 1) * 32;
    const uint32_t key = 0x00aaaaaa, other = 0x00112233;
    unsigned x;

    ati_dev_open(&a, NULL);

    /* src: [key, other, key, other]; dst pre-cleared to 0 */
    ati_vram_wr32(&a, src_off + 0 * 4, key);
    ati_vram_wr32(&a, src_off + 1 * 4, other);
    ati_vram_wr32(&a, src_off + 2 * 4, key);
    ati_vram_wr32(&a, src_off + 3 * 4, other);
    for (x = 0; x < w; x++) {
        ati_vram_wr32(&a, dst_off + x * 4, 0);
    }

    /* Enable a NEQ colour key on 'key' (draw only where src != key). */
    ati_wr(&a, ATI_CLR_CMP_CLR_SRC, key);
    ati_wr(&a, ATI_CLR_CMP_MASK, 0xffffffff);
    ati_wr(&a, ATI_CLR_CMP_CNTL, 5);              /* FN_SRC = CMP_NEQ */

    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    ati_wr(&a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(&a, ATI_SRC_OFFSET, src_off);
    ati_wr(&a, ATI_SRC_PITCH, 1);
    ati_wr(&a, ATI_SRC_Y_X, 0);
    ati_wr(&a, ATI_DST_OFFSET, dst_off);
    ati_wr(&a, ATI_DST_PITCH, 1);
    /*
     * This control write carries GMC_CLR_CMP_CNTL_DIS, so it must clear the
     * key first: the copy then draws ALL four source pixels, key ones included.
     */
    ati_wr(&a, ATI_DP_GUI_MASTER_CNTL,
           (6 << 8) | ATI_ROP3_SRCCOPY | ATI_GMC_SRC_POC | ATI_GMC_DST_POC |
           ATI_GMC_CLR_CMP_FCN_CLR);
    ati_wr(&a, ATI_DST_Y_X, 0);
    ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (h << 16) | w);

    /* every source pixel copied, including the two that matched the key */
    g_assert_cmphex(ati_vram_rd32(&a, dst_off + 0 * 4), ==, key);
    g_assert_cmphex(ati_vram_rd32(&a, dst_off + 1 * 4), ==, other);
    g_assert_cmphex(ati_vram_rd32(&a, dst_off + 2 * 4), ==, key);
    g_assert_cmphex(ati_vram_rd32(&a, dst_off + 3 * 4), ==, other);

    (void)stride;
    ati_dev_close(&a);
}

/* PM4 indirect-buffer launch registers and the CCE type-0 packet header. */
#define ATI_PM4_IW_INDOFF       0x0738
#define ATI_PM4_IW_INDSIZE      0x073c
/* CCE_PACKET0(reg, n): type-0, writes n+1 registers from reg. n=0 -> one. */
#define ATI_CCE_PACKET0_1(reg)  ((reg) >> 2)

/*
 * PM4 indirect buffers.  The r128 DRM (unlike the XP inbox driver, which
 * inlines type-3 packets in the ring) batches all 2D work into DMA buffers and
 * only writes the buffer's card VM byte offset and dword length into the ring;
 * writing PM4_IW_INDSIZE makes the CCE fetch and run that buffer as a packet
 * stream.  Build such a buffer in VRAM -- with no GART configured it is read
 * straight from local video memory -- carrying the CCE_PACKET0 register writes
 * for a solid fill, and confirm the fill reaches VRAM.  Critically, nothing
 * may draw until the INDSIZE write fires the launch (writing INDOFF alone is
 * inert), which is exactly the path that was dropped before: the greeter's
 * whole render batch went unexecuted.
 */
static void test_ati_cce_indirect_buffer(void)
{
    ATITestDev a;
    const uint32_t buf_off = 0x200000;   /* indirect buffer, in VRAM  */
    const uint32_t dst_off = 0x100000;   /* fill destination, in VRAM */
    const unsigned width = 32, height = 4;
    const uint32_t color = 0xa1b2c3d4;
    const uint32_t gmc = (6 << 8) | ATI_GMC_BRUSH_SOLID |    /* 32bpp */
                         ATI_GMC_ROP3_PATCOPY | ATI_GMC_DST_POC;
    const uint32_t prog[] = {
        ATI_CCE_PACKET0_1(ATI_DEFAULT_SC_BR),      0x1fff1fff,
        ATI_CCE_PACKET0_1(ATI_DP_CNTL),
            ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM,
        ATI_CCE_PACKET0_1(ATI_DST_OFFSET),         dst_off,
        ATI_CCE_PACKET0_1(ATI_DST_PITCH),          32 / 8,
        ATI_CCE_PACKET0_1(ATI_DP_BRUSH_FRGD_CLR),  color,
        ATI_CCE_PACKET0_1(ATI_DP_GUI_MASTER_CNTL), gmc,
        ATI_CCE_PACKET0_1(ATI_DST_Y_X),            0,
        ATI_CCE_PACKET0_1(ATI_DST_HEIGHT_WIDTH),   (height << 16) | width,
    };
    unsigned i, x, y;

    ati_dev_open(&a, NULL);

    /* Lay the packet stream into VRAM and pre-poison the fill target. */
    for (i = 0; i < ARRAY_SIZE(prog); i++) {
        ati_vram_wr32(&a, buf_off + i * 4, prog[i]);
    }
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            ati_vram_wr32(&a, dst_off + (y * width + x) * 4, 0xdeadbeef);
        }
    }

    /* INDOFF alone is inert -- the launch is the INDSIZE write. */
    ati_wr(&a, ATI_PM4_IW_INDOFF, buf_off);
    g_assert_cmphex(ati_vram_rd32(&a, dst_off), ==, 0xdeadbeef);

    /* Writing INDSIZE fetches and runs the buffer; the fill lands in VRAM. */
    ati_wr(&a, ATI_PM4_IW_INDSIZE, ARRAY_SIZE(prog));
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            g_assert_cmphex(ati_vram_rd32(&a, dst_off + (y * width + x) * 4),
                            ==, color);
        }
    }

    ati_dev_close(&a);
}

/*
 * SCALE_OFFSET is a 26-bit byte offset (RAGE 128 SDK table F-17), so it can
 * lie above the VRAM: such a source has no texels and must not read host
 * memory.
 */
static void test_ati_scale_offset_past_vram(void)
{
    ATITestDev a;
    const uint32_t buf_off = 0x200000, src_off = 0x100000;
    const uint32_t texel = 0x12345678;
    uint32_t prog[] = {
        0xc0009600 | (12 << 16),                  /* CNTL_SCALING */
        (6 << 8) | ATI_GMC_DST_POC | ATI_GMC_3D | 0xf0,
        0x80 << 21,                               /* DST_PITCH_OFFSET */
        0, 0, 0,
        6,                                        /* SCALE_DATATYPE */
        src_off,                                  /* SCALE_OFFSET */
        2,                                        /* SCALE_PITCH */
        0,
        1 << 16, 1 << 16,                         /* SCALE_X_INC, Y_INC */
        0,
        (16 << 16) | 16,
    };
    uint32_t vram;

    ati_dev_open(&a, NULL);
    vram = ati_rd(&a, ATI_CONFIG_MEMSIZE);
    g_assert_cmphex(vram, <, 0x4000000);
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    for (unsigned i = 0; i < ARRAY_SIZE(prog); i++) {
        ati_vram_wr32(&a, buf_off + i * 4, prog[i]);
    }
    ati_vram_wr32(&a, src_off, texel);
    ati_wr(&a, ATI_PM4_IW_INDOFF, buf_off);
    ati_wr(&a, ATI_PM4_IW_INDSIZE, ARRAY_SIZE(prog));
    g_assert_cmphex(ati_vram_rd32(&a, 0), ==, texel);

    for (uint32_t off = vram; off < 0x4000000; off += 0x40000) {
        ati_vram_wr32(&a, 0, texel);
        ati_vram_wr32(&a, buf_off + 7 * 4, off);
        ati_wr(&a, ATI_PM4_IW_INDOFF, buf_off);
        ati_wr(&a, ATI_PM4_IW_INDSIZE, ARRAY_SIZE(prog));
        g_assert_cmphex(ati_vram_rd32(&a, 0), ==, 0);
        g_assert_cmphex(ati_vram_rd32(&a, 15 * 0x1000 + 15 * 4), ==, 0);
    }
    ati_dev_close(&a);
}

/*
 * vga=nv15gl: the points of the 2D objects are signed.  NVIDIA's driver draws
 * an image that starts left of the screen with a negative point and the
 * clip rectangle.  The point of a stretched image is where its corner lands,
 * also when the clip rectangle starts inside the image.
 */
#define NV_RAMHT                0x002210
#define NV_RAMIN                0x700000
#define NV_USER                 0x800000
#define NV_TEST_RAMHT           0x10000
#define NV_TEST_OBJECTS         0x20000

static void nv_object(QTestState *qts, uint64_t mmio, uint32_t handle,
                      uint32_t word0)
{
    uint32_t obj = NV_TEST_OBJECTS + handle * 0x10;
    uint32_t hash = NV_TEST_RAMHT + handle * 8;
    unsigned i;

    for (i = 0; i < 4; i++) {
        qtest_writel(qts, mmio + NV_RAMIN + obj + i * 4, i ? 0 : word0);
    }
    qtest_writel(qts, mmio + NV_RAMIN + hash, handle);
    qtest_writel(qts, mmio + NV_RAMIN + hash + 4, 0x10000 | obj >> 4);
}

static void nv_mthd(QTestState *qts, uint64_t mmio, unsigned subc,
                    uint32_t method, uint32_t param)
{
    qtest_writel(qts, mmio + NV_USER + subc * 0x2000 + method, param);
    qtest_clock_step(qts, 1000000);
}

static void test_nv15_2d_points(void)
{
    enum { DMA = 1, SURF, CLIP, IFC, BLIT, SIFC };
    QTestState *qts = ia64_vpc_start("-machine vga=nv15gl");
    QGenericPCIBus gbus;
    QPCIDevice *dev;
    uint64_t mmio, fb;
    unsigned i, x, y;

    ia64_qpci_init_on_bus(&gbus, qts, IA64_460GX_GXB_BUS);
    dev = qpci_device_find(&gbus.bus, QPCI_DEVFN(ATI_SLOT, 0));
    g_assert_nonnull(dev);
    g_assert_cmphex(qpci_config_readw(dev, PCI_VENDOR_ID), ==, 0x10de);
    mmio = qpci_config_readl(dev, PCI_BASE_ADDRESS_0) & 0xfffffff0;
    fb = qpci_config_readl(dev, PCI_BASE_ADDRESS_1) & 0xfffffff0;

    qtest_writel(qts, mmio + NV_RAMHT, NV_TEST_RAMHT >> 8);
    nv_object(qts, mmio, DMA, 0x0000203d);          /* linear, video memory */
    nv_object(qts, mmio, SURF, 0x62);
    nv_object(qts, mmio, CLIP, 0x19);
    nv_object(qts, mmio, IFC, 0x65 | 3 << 15);      /* SRCCOPY */
    nv_object(qts, mmio, BLIT, 0x9f | 3 << 15);
    nv_object(qts, mmio, SIFC, 0x66 | 3 << 15);
    for (i = SURF; i <= SIFC; i++) {
        nv_mthd(qts, mmio, i, 0, i);
    }
    nv_mthd(qts, mmio, SURF, 0x184, DMA);
    nv_mthd(qts, mmio, SURF, 0x188, DMA);
    nv_mthd(qts, mmio, SURF, 0x300, 1);             /* Y8 */
    nv_mthd(qts, mmio, SURF, 0x304, 64 << 16 | 64);
    nv_mthd(qts, mmio, SURF, 0x308, 0);
    nv_mthd(qts, mmio, SURF, 0x30c, 0);
    nv_mthd(qts, mmio, CLIP, 0x300, 0);
    nv_mthd(qts, mmio, CLIP, 0x304, 16 << 16 | 64);
    nv_mthd(qts, mmio, IFC, 0x188, CLIP);
    nv_mthd(qts, mmio, BLIT, 0x188, CLIP);

    for (i = 0; i < 2; i++) {
        for (x = 0; x < 64 * 16; x += 4) {
            qtest_writel(qts, fb + x, 0);
        }
        if (i == 0) {
            nv_mthd(qts, mmio, IFC, 0x300, 1);
            nv_mthd(qts, mmio, IFC, 0x304, 0xffff0000 | (uint16_t)-3);
            nv_mthd(qts, mmio, IFC, 0x308, 3 << 16 | 8);
            nv_mthd(qts, mmio, IFC, 0x30c, 3 << 16 | 8);
            for (x = 0; x < 24; x += 4) {
                nv_mthd(qts, mmio, IFC, 0x400 + x,
                        0x04030201 + x * 0x01010101);
            }
        } else {
            for (y = 0; y < 3; y++) {
                for (x = 0; x < 8; x++) {
                    qtest_writeb(qts, fb + (8 + y) * 64 + 32 + x,
                                 y * 8 + x + 1);
                }
            }
            nv_mthd(qts, mmio, BLIT, 0x300, 8 << 16 | 32);
            nv_mthd(qts, mmio, BLIT, 0x304, 0xffff0000 | (uint16_t)-3);
            nv_mthd(qts, mmio, BLIT, 0x308, 3 << 16 | 8);
        }
        for (y = 0; y < 4; y++) {
            for (x = 0; x < 64; x++) {
                g_assert_cmphex(qtest_readb(qts, fb + y * 64 + x), ==,
                                x < 5 && y < 2 ? (y + 1) * 8 + x + 4 : 0);
            }
        }
    }

    /* 4x2 pixels, twice the size, at 2,1; only 5,2 to 8,3 is drawn. */
    for (x = 0; x < 64 * 8; x += 4) {
        qtest_writel(qts, fb + x, 0);
    }
    nv_mthd(qts, mmio, SIFC, 0x300, 1);
    nv_mthd(qts, mmio, SIFC, 0x304, 2 << 16 | 4);
    nv_mthd(qts, mmio, SIFC, 0x308, 2 << 20);
    nv_mthd(qts, mmio, SIFC, 0x30c, 2 << 20);
    nv_mthd(qts, mmio, SIFC, 0x310, 2 << 16 | 5);
    nv_mthd(qts, mmio, SIFC, 0x314, 2 << 16 | 4);
    nv_mthd(qts, mmio, SIFC, 0x318, (1 << 4) << 16 | 2 << 4);
    nv_mthd(qts, mmio, SIFC, 0x400, 0x04030201);
    nv_mthd(qts, mmio, SIFC, 0x404, 0x08070605);
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 64; x++) {
            bool in = x >= 5 && x < 9 && y >= 2 && y < 4;

            g_assert_cmphex(qtest_readb(qts, fb + y * 64 + x), ==,
                            in ? (y - 1) / 2 * 4 + (x - 2) / 2 + 1 : 0);
        }
    }
    g_free(dev);
    qtest_quit(qts);
}

/*
 * At 24 bpp the edges of the scissor count bytes, as in the registers that the
 * XFree86 driver writes; after SET_MODE_24BPP the packets give pixels.
 */
static void test_ati_scissor_24bpp(void)
{
    ATITestDev a;
    const uint32_t buf_off = 0x200000;
    const uint32_t prog[] = {
        0xc0001f00, 1,                            /* SET_MODE_24BPP */
        0xc0011e00, 2, (7 << 16) | 3,             /* SET_SCISSORS */
    };
    unsigned i, x;

    ati_dev_open(&a, NULL);
    for (i = 0; i < ARRAY_SIZE(prog); i++) {
        ati_vram_wr32(&a, buf_off + i * 4, prog[i]);
    }
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_DP_CNTL, ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM);
    ati_wr(&a, ATI_DST_OFFSET, 0);
    ati_wr(&a, ATI_DST_PITCH, 0x180 / 8);
    ati_wr(&a, ATI_DP_BRUSH_FRGD_CLR, 0x112233);
    for (i = 0; i < 2; i++) {
        for (x = 0; x < 32; x += 4) {
            ati_vram_wr32(&a, x, 0);
        }
        ati_wr(&a, ATI_DP_GUI_MASTER_CNTL, (5 << 8) | ATI_GMC_BRUSH_SOLID |
               ATI_GMC_ROP3_PATCOPY | ATI_GMC_DST_POC);
        if (i) {
            ati_wr(&a, ATI_PM4_IW_INDOFF, buf_off);
            ati_wr(&a, ATI_PM4_IW_INDSIZE, ARRAY_SIZE(prog));
        } else {
            ati_wr(&a, ATI_SC_TOP_LEFT, 2 * 3);
            ati_wr(&a, ATI_SC_BOTTOM_RIGHT, (7 << 16) | (4 * 3 - 1));
        }
        ati_wr(&a, ATI_DST_Y_X, 0);
        ati_wr(&a, ATI_DST_HEIGHT_WIDTH, (1 << 16) | 8);
        for (x = 0; x < 8; x++) {
            g_assert_cmphex(ati_vram_rd32(&a, x * 3) & 0xffffff, ==,
                            x == 2 || x == 3 ? 0x112233 : 0);
        }
    }
    ati_dev_close(&a);
}

/*
 * The packets of the Windows driver for a stretch and for AlphaBlend() with a
 * constant alpha: dword 6 of the data block is the start in the source in half
 * texels, and the alpha is that of the interpolator.
 */
static void test_ati_scale_start_blend(void)
{
    ATITestDev a;
    const uint32_t buf_off = 0x200000, src_off = 0x100000;
    uint32_t prog[] = {
        0xc0009600 | (12 << 16),                  /* CNTL_SCALING */
        (6 << 8) | ATI_GMC_DST_POC | ATI_GMC_3D | 0xf0,
        0x80 << 21,                               /* DST_PITCH_OFFSET */
        0x00000500,                               /* scale, replicate */
        0x00800000, 0x02180840,                   /* TEX_CNTL, COMB_CTL */
        6, src_off, 2,                            /* DATATYPE, OFFSET, PITCH */
        (2 * 5) << 16 | (2 * 3),                  /* from texel 3,5 */
        1 << 16, 1 << 16,                         /* SCALE_X_INC, Y_INC */
        (8 << 16) | 4,                            /* DST_X, DST_Y */
        (2 << 16) | 2,                            /* DST_H, DST_W */
    };
    unsigned i;

    ati_dev_open(&a, NULL);
    ati_wr(&a, ATI_DEFAULT_SC_BR, 0x1fff1fff);
    ati_wr(&a, ATI_SC_TOP_LEFT, 0);
    for (i = 0; i < 16 * 16; i++) {
        ati_vram_wr32(&a, src_off + i * 4, 0xff000000 | i << 16 | 0x8040);
    }
    for (i = 0; i < ARRAY_SIZE(prog); i++) {
        ati_vram_wr32(&a, buf_off + i * 4, prog[i]);
    }
    ati_wr(&a, ATI_PM4_IW_INDOFF, buf_off);
    ati_wr(&a, ATI_PM4_IW_INDSIZE, ARRAY_SIZE(prog));
    g_assert_cmphex(ati_vram_rd32(&a, 4 * 0x1000 + 8 * 4), ==, 0xff538040);
    g_assert_cmphex(ati_vram_rd32(&a, 5 * 0x1000 + 9 * 4), ==, 0xff648040);

    ati_wr(&a, ATI_SU_DDA_BASE + 0x48, 0);
    ati_wr(&a, ATI_SU_DDA_BASE + 0x4c, 0);
    ati_wr(&a, ATI_SU_DDA_BASE + 0x50, 0x33 << 16);
    ati_vram_wr32(&a, 4 * 0x1000 + 8 * 4, 0x00ff00ff);
    ati_vram_wr32(&a, buf_off + 3 * 4, 0x00540500);
    ati_vram_wr32(&a, buf_off + 4 * 4, 0x00880200);
    ati_wr(&a, ATI_PM4_IW_INDOFF, buf_off);
    ati_wr(&a, ATI_PM4_IW_INDSIZE, ARRAY_SIZE(prog));
    /* A fifth of the texel and four fifths of the pixel. */
    g_assert_cmphex(ati_vram_rd32(&a, 4 * 0x1000 + 8 * 4) & 0xffffff, ==,
                    (17 + 204) << 16 | 26 << 8 | (13 + 204));
    /* The same colour over itself stays. */
    g_assert_cmphex(ati_vram_rd32(&a, 5 * 0x1000 + 9 * 4) & 0xffffff, ==,
                    0x648040);
    ati_dev_close(&a);
}

/*
 * Mode 3 (colour, CR0-7 unlocked, odd/even text at B8000, 80 columns) on the
 * VGA CRTC, 1024x768 at 16 bpp on the accelerator CRTC.
 */
static void ati_ext_disp_setup(ATITestDev *a)
{
    QTestState *qts = a->qts;

    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3c2), 0x67);
    vga_index_wr(qts, 0x3d4, 0x11, 0x0e);
    vga_index_wr(qts, 0x3ce, 0x05, 0x10);
    vga_index_wr(qts, 0x3ce, 0x06, 0x0e);
    vga_index_wr(qts, 0x3d4, 0x01, 0x4f);
    vga_index_wr(qts, 0x3d4, 0x13, 0x28);

    ati_wr(a, ATI_CRTC_H_TOTAL_DISP, 0x007f00a7);
    ati_wr(a, ATI_CRTC_V_TOTAL_DISP, 0x02ff0325);
    ati_wr(a, ATI_CRTC_PITCH, 1024 / 8);
}

static void ati_ext_disp(ATITestDev *a, bool on)
{
    ati_wr(a, ATI_CRTC_GEN_CNTL, ATI_CRTC_EN | ATI_CRTC_PIX_WIDTH_16BPP |
                                 (on ? ATI_CRTC_EXT_DISP_EN : 0));
}

/*
 * The accelerator CRTC registers are not the VGA CRTC registers, and
 * CRTC_EXT_DISP_EN only selects which of them drives the display (RAGE 128
 * PRO RRG 2.1.3-2.1.4 and CRTC_GEN_CNTL), so the VGA registers keep what the
 * guest wrote.
 */
static void test_ati_ext_disp_keeps_vga(void)
{
    ATITestDev a;
    QTestState *qts;

    ati_dev_open(&a, NULL);
    qts = a.qts;
    ati_ext_disp_setup(&a);

    ati_ext_disp(&a, true);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x01), ==, 0x4f);
    /* A write while the accelerator CRTC drives the display is kept. */
    vga_index_wr(qts, 0x3d4, 0x13, 0x50);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x13), ==, 0x50);
    /* So is the guest's value across a new accelerator pitch. */
    ati_wr(&a, ATI_CRTC_PITCH, 1280 / 8);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);

    ati_ext_disp(&a, false);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x01), ==, 0x4f);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x13), ==, 0x50);

    /*
     * The sequencer's reset and memory mode do not leave the extended
     * display, and the VGA registers still read what the guest wrote.
     */
    ati_ext_disp(&a, true);
    vga_index_wr(qts, 0x3d4, 0x01, 0x27);
    vga_index_wr(qts, 0x3c4, 0x00, 0x01);
    vga_index_wr(qts, 0x3c4, 0x04, 0x02);
    vga_index_wr(qts, 0x3c4, 0x00, 0x03);
    g_assert_cmphex(test_vbe_read(qts, VBE_DISPI_INDEX_ENABLE) &
                    VBE_DISPI_ENABLED, ==, VBE_DISPI_ENABLED);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x01), ==, 0x27);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x13), ==, 0x50);
    ati_ext_disp(&a, false);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x01), ==, 0x27);

    ati_dev_close(&a);
}

/* The VGA values held during the extended display survive a snapshot. */
static void test_ati_ext_disp_vga_savevm(void)
{
    g_autofree char *tmpdir = NULL;
    g_autofree char *disk_path = NULL;
    g_autofree char *quoted_disk_path = NULL;
    g_autofree char *args = NULL;
    g_autofree char *response = NULL;
    g_autoptr(GError) error = NULL;
    ATITestDev a;
    QTestState *qts;

    if (!have_qemu_img()) {
        g_test_skip("qemu-img is required for internal snapshot testing");
        return;
    }

    tmpdir = g_dir_make_tmp("ia64-ati-vga-savevm-XXXXXX", &error);
    g_assert_no_error(error);
    g_assert_nonnull(tmpdir);
    disk_path = g_build_filename(tmpdir, "snapshot.qcow2", NULL);
    g_assert_true(mkimg(disk_path, "qcow2", 64));
    quoted_disk_path = g_shell_quote(disk_path);
    args = g_strdup_printf("-drive file=%s,format=qcow2,if=none,id=snap",
                           quoted_disk_path);

    ati_dev_open(&a, args);
    qts = a.qts;
    ati_ext_disp_setup(&a);
    ati_ext_disp(&a, true);
    vga_index_wr(qts, 0x3d4, 0x13, 0x50);
    response = qtest_hmp(qts, "savevm vga-held");
    g_assert_cmpstr(response, ==, "");
    g_clear_pointer(&response, g_free);

    /* Leave nothing for a snapshot that restores no held state to find. */
    ati_ext_disp(&a, false);
    vga_index_wr(qts, 0x3d4, 0x13, 0x77);

    response = qtest_hmp(qts, "loadvm vga-held");
    g_assert_cmpstr(response, ==, "");
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x13), ==, 0x50);
    ati_ext_disp(&a, false);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x01), ==, 0x4f);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x13), ==, 0x50);

    ati_dev_close(&a);
    g_assert_cmpint(g_unlink(disk_path), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/*
 * r128 AGP_BASE (0x0170) and where the r128 MC images the AGP aperture
 * (R128_AGP_OFFSET).  IA64_AGP_GART_WINDOW / IA64_AGP_APERTURE_BASE are shared
 * with test_agp_gxb above.
 */
#define ATI_AGP_BASE            0x0170
#define R128_AGP_OFFSET         0x02000000u

/*
 * End-to-end >4 GiB DMA path: an r128 CCE fetch of an AGP-resident indirect
 * buffer, routed through the 460GX GXB GART to DRAM.  This is the whole reason
 * approach B exists -- prove the two halves compose:
 *
 *   1. r128 AGP forwarding: with AGP_BASE set, a card VM address at/above
 *      R128_AGP_OFFSET maps to AGP bus AGP_BASE + (vm - R128_AGP_OFFSET) and is
 *      issued as a DMA, hitting the GXB IOMMU (ati.c ati_cce_vm_dword);
 *   2. GXB GART: that aperture page is relocated by its GATT entry to the DRAM
 *      page the driver mapped.
 *
 * The indirect buffer (a solid-fill packet stream) lives ONLY in DRAM, reached
 * exclusively through the aperture -- the VM offset used is past the 16 MiB
 * framebuffer, so if either half were broken the CCE would read zeros and the
 * fill would never land.
 */
static void agp_gart_dma_fill(ATITestDev *a, uint32_t aperture)
{
    const uint32_t dram_page = 0x08000000;       /* scratch DRAM (128 MiB)  */
    const uint32_t agp_vm = R128_AGP_OFFSET;     /* aperture page 0         */
    const uint32_t dst_off = 0x100000;           /* fill target, in VRAM    */
    const unsigned width = 32, height = 4;
    const uint32_t color = 0xcafe1260;
    const uint32_t gmc = (6 << 8) | ATI_GMC_BRUSH_SOLID |
                         ATI_GMC_ROP3_PATCOPY | ATI_GMC_DST_POC;
    const uint32_t prog[] = {
        ATI_CCE_PACKET0_1(ATI_DEFAULT_SC_BR),      0x1fff1fff,
        ATI_CCE_PACKET0_1(ATI_DP_CNTL),
            ATI_DP_LEFT_TO_RIGHT | ATI_DP_TOP_TO_BOTTOM,
        ATI_CCE_PACKET0_1(ATI_DST_OFFSET),         dst_off,
        ATI_CCE_PACKET0_1(ATI_DST_PITCH),          32 / 8,
        ATI_CCE_PACKET0_1(ATI_DP_BRUSH_FRGD_CLR),  color,
        ATI_CCE_PACKET0_1(ATI_DP_GUI_MASTER_CNTL), gmc,
        ATI_CCE_PACKET0_1(ATI_DST_Y_X),            0,
        ATI_CCE_PACKET0_1(ATI_DST_HEIGHT_WIDTH),   (height << 16) | width,
    };
    unsigned i, x, y;

    /* The AGP fetch is a bus-master DMA cycle: enable bus mastering. */
    qpci_config_writew(a->dev, PCI_COMMAND,
                       qpci_config_readw(a->dev, PCI_COMMAND) |
                       PCI_COMMAND_MASTER);

    /* Map aperture page 0 -> the DRAM scratch page: valid | phys[35:12]. */
    qtest_writel(a->qts, IA64_AGP_GART_WINDOW + 0,
                 0x03000000u | (dram_page >> 12));
    /* Point the card's AGP window at the chipset aperture base. */
    ati_wr(a, ATI_AGP_BASE, aperture);

    /* Indirect buffer lives in DRAM, reachable only through the aperture. */
    for (i = 0; i < ARRAY_SIZE(prog); i++) {
        qtest_writel(a->qts, dram_page + i * 4, prog[i]);
    }
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            ati_vram_wr32(a, dst_off + (y * width + x) * 4, 0xdeadbeef);
        }
    }

    /* Launch: CCE fetches the buffer via AGP -> GART -> DRAM and runs it. */
    ati_wr(a, ATI_PM4_IW_INDOFF, agp_vm);
    ati_wr(a, ATI_PM4_IW_INDSIZE, ARRAY_SIZE(prog));
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            g_assert_cmphex(ati_vram_rd32(a, dst_off + (y * width + x) * 4),
                            ==, color);
        }
    }
}

/* The aperture our firmware programs: 256 MB from BAPBASE. */
static void test_agp_gart_dma(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    IA64_GXB_WRITEL(a.qts, IA64_AGP_GXBCTL, 0x00090000);
    IA64_GXB_WRITEL(a.qts, IA64_AGP_BAPBASE, IA64_AGP_APERTURE_BASE);
    IA64_GXB_WRITEL(a.qts, IA64_AGP_BAPBASE + 4, 0);
    agp_gart_dma_fill(&a, IA64_AGP_APERTURE_BASE);
    ati_dev_close(&a);
}

/*
 * With AGPSIZ bit 3 clear the GART follows APBASE, the header BAR, as it
 * does after agp460 writes a base back there.
 */
static void test_agp_gart_dma_moved(void)
{
    ATITestDev a;

    ati_dev_open(&a, NULL);
    IA64_GXB_WRITEL(a.qts, IA64_AGP_GXBCTL, 0x00010000);
    IA64_GXB_WRITEL(a.qts, PCI_BASE_ADDRESS_0, 0xc0000000);
    IA64_GXB_WRITEL(a.qts, PCI_BASE_ADDRESS_1, 0);
    agp_gart_dma_fill(&a, 0xc0000000);
    ati_dev_close(&a);
}

/*
 * Mach64 3D Rage (DEV_4754) tests.  The adapter is selected with
 * -machine 460gx,vga=mach64; its BAR2 register block and BAR0 framebuffer
 * land on the same fixed windows the machine assigns to any VGA-slot device.
 * A Block-0 register at Mach64 block index r decodes to BAR2 + 0x400 + r*4.
 */
#define M64_REG(r)              (0x400u + (unsigned)(r) * 4u)
#define M64_CONFIG_STAT1        0x25
#define M64_CONFIG_CHIP_ID      0x38
#define M64_MEM_VGA_WP_SEL      0x2d
#define M64_SRC_OFF_PITCH       0x60
#define M64_DST_X               0x41
#define M64_DST_Y               0x42
#define M64_DST_WIDTH           0x44
#define M64_DST_HEIGHT          0x45
#define M64_SRC_CNTL            0x6d
#define M64_DP_SET_GUI_ENGINE   0xbf
#define M64_PAT_REG0            0xa0
#define M64_PAT_REG1            0xa1
#define M64_PAT_CNTL            0xa2
#define M64_HOST_DATA0          0x80
#define M64_HOST_CNTL           0x90
#define M64_SRC_Y_X             0x63
#define M64_SRC_HEIGHT1_WIDTH1  0x66
#define M64_SRC_Y_X_START       0x69
#define M64_SRC_HEIGHT2_WIDTH2  0x6c
#define M64_CLR_CMP_CLR         0xc0
#define M64_CLR_CMP_MSK         0xc1
#define M64_CLR_CMP_CNTL        0xc2
#define M64_ALPHA_TST_CNTL      0x54
#define M64_SCALE_OFF           0x70
#define M64_SCALE_WIDTH         0x77
#define M64_SCALE_HEIGHT        0x78
#define M64_SCALE_PITCH         0x7b
#define M64_SCALE_X_INC         0x7c
#define M64_SCALE_Y_INC         0x7d
#define M64_SCALE_VACC          0x7e
#define M64_SCALE_3D_CNTL       0x7f
#define M64_SCALE_HACC          0xf2
#define M64_MEM_VGA_RP_SEL      0x2e
#define M64_CONFIG_CNTL         0x37
#define M64_CFG_MEM_VGA_AP_EN   0x00000004
#define M64_SCRATCH_REG0        0x20
#define M64_DST_OFF_PITCH       0x40
#define M64_DST_Y_X             0x43
#define M64_DST_CNTL            0x4c
#define M64_DST_DIR_DOWN_RIGHT  0x00000003
#define M64_DST_HEIGHT_WIDTH    0x46
#define M64_SC_LEFT             0xa8
#define M64_SC_RIGHT            0xa9
#define M64_SC_TOP              0xab
#define M64_SC_BOTTOM           0xac
#define M64_DP_BKGD_CLR         0xb0
#define M64_DP_FRGD_CLR         0xb1
#define M64_DP_WRITE_MASK       0xb2
#define M64_DP_PIX_WIDTH        0xb4
#define M64_DP_MIX              0xb5
#define M64_DP_SRC              0xb6

/* Mach64 DP_*_PIX_WIDTH codes (2 = 8bpp, 4 = 16bpp, 6 = 32bpp). */
#define M64_PIX_WIDTH_8BPP      2
#define M64_PIX_WIDTH_16BPP     4
#define M64_PIX_WIDTH_32BPP     6

typedef struct {
    QTestState *qts;
    QGenericPCIBus gbus;
    QPCIDevice *dev;
    uint64_t mmio;
    uint64_t fb;
} Mach64TestDev;

static void mach64_dev_open_id(Mach64TestDev *a, const char *extra,
                               uint16_t dev_id)
{
    a->qts = ia64_vpc_start(extra ?: "-machine vga=mach64");
    /* Every graphics adapter sits on the GXB root, whatever the model. */
    ia64_qpci_init_on_bus(&a->gbus, a->qts, IA64_460GX_GXB_BUS);
    a->dev = qpci_device_find(&a->gbus.bus, QPCI_DEVFN(ATI_SLOT, 0));
    g_assert_nonnull(a->dev);
    g_assert_cmphex(qpci_config_readw(a->dev, PCI_VENDOR_ID), ==, 0x1002);
    g_assert_cmphex(qpci_config_readw(a->dev, PCI_DEVICE_ID), ==, dev_id);
    a->mmio = qpci_config_readl(a->dev, PCI_BASE_ADDRESS_2) & 0xfffffff0;
    a->fb = qpci_config_readl(a->dev, PCI_BASE_ADDRESS_0) & 0xfffffff0;
    g_assert_cmphex(a->mmio, ==, 0xf5000000);
    g_assert_cmphex(a->fb, ==, 0xf0000000);
}

static void mach64_dev_open(Mach64TestDev *a)
{
    /* default adapter is the Rage XL (0x4752). */
    mach64_dev_open_id(a, "-machine vga=mach64", 0x4752);
}

static void mach64_dev_close(Mach64TestDev *a)
{
    g_free(a->dev);
    qtest_quit(a->qts);
}

static inline void m64_wr(Mach64TestDev *a, unsigned reg, uint32_t v)
{
    qtest_writel(a->qts, a->mmio + M64_REG(reg), v);
}

static inline uint32_t m64_rd(Mach64TestDev *a, unsigned reg)
{
    return qtest_readl(a->qts, a->mmio + M64_REG(reg));
}

#define M64_CRTC_OFF_PITCH          0x05
#define M64_DAC_REGS                0x30
#define M64_DAC_CNTL                0x31
#define M64_DAC_8BIT_EN             0x00000100u
#define M64_CRTC_OFFSET_LOCK        0x00100000u
#define M64_CRTC_INT_CNTL           0x06
#define M64_CRTC_VBLANK_INT_EN      0x00000002u
#define M64_CRTC_VBLANK_INT         0x00000004u
#define M64_CRTC_VBLANK_BIT2_INT    0x80000000u
#define M64_CRTC2_STATUS            0x1000a800u  /* CRTC2 VBLANK, its INTs, VLINE_SYNC */
#define M64_HW_DEBUG                0x1f
#define M64_SEL_VBLANK_DBL_BUF      0x00100000u
#define M64_VBLANK_STEP_NS          (NANOSECONDS_PER_SECOND / 60 + 1000000)

/*
 * zx1's Rage XL, behind Mercury.  The machine runs (no -S) so that the
 * virtual clock, and with it the vertical blank, moves with clock_step.
 */
static void mach64_zx1_open(Mach64TestDev *a)
{
    a->qts = qtest_init("-machine zx1,vga=mach64 -m 256M");
    zx1_open_lmmio(a->qts);
    ia64_qpci_init_on_bus(&a->gbus, a->qts, IA64_MERCURY_BUS);
    a->dev = qpci_device_find(&a->gbus.bus,
                              QPCI_DEVFN(IA64_ZX1_PCIX_VGA_SLOT, 0));
    g_assert_nonnull(a->dev);
    g_assert_cmphex(qpci_config_readw(a->dev, PCI_DEVICE_ID), ==, 0x4752);
    a->mmio = qpci_config_readl(a->dev, PCI_BASE_ADDRESS_2) & 0xfffffff0;
    g_assert_cmphex(a->mmio, !=, 0);
}

static bool mach64_inta(Mach64TestDev *a)
{
    return ia64_sapic_input(a->qts, IA64_ZX1_ROPE_SAPIC(IA64_ZX1_AGP_ROPE), 0);
}

/*
 * VBLANK_BIT2_INT (CRTC_INT_CNTL bit 31) latches at the start of each
 * vertical blank while HW_DEBUG.SEL_VBLANK_DBL_BUF is 0, and with it set
 * only at the blank that uses a newly written CRTC_OFFSET.  ati2drad's
 * vsync flip waits for the bit after acknowledging it.  It has no enable
 * bit and raises no interrupt.
 */
static void test_mach64_vblank_bit2(void)
{
    Mach64TestDev a;
    uint32_t v;

    mach64_zx1_open(&a);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) &
                    M64_CRTC_VBLANK_BIT2_INT, ==, 0);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    v = m64_rd(&a, M64_CRTC_INT_CNTL);
    g_assert_cmphex(v & M64_CRTC_VBLANK_BIT2_INT, !=, 0);
    g_assert_cmphex(v & M64_CRTC_VBLANK_INT, !=, 0);
    g_assert_cmphex(v & M64_CRTC2_STATUS, ==, 0);
    g_assert_false(mach64_inta(&a));

    /* Double-buffer mode: only the blank that uses a new offset. */
    m64_wr(&a, M64_HW_DEBUG, M64_SEL_VBLANK_DBL_BUF);
    m64_wr(&a, M64_CRTC_INT_CNTL, M64_CRTC_VBLANK_BIT2_INT);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) &
                    M64_CRTC_VBLANK_BIT2_INT, ==, 0);
    m64_wr(&a, M64_CRTC_OFF_PITCH, (80u << 22) | 0x100);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_OFF_PITCH), ==,
                    (80u << 22) | M64_CRTC_OFFSET_LOCK | 0x100);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_OFF_PITCH), ==, (80u << 22) | 0x100);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) &
                    M64_CRTC_VBLANK_BIT2_INT, !=, 0);
    mach64_dev_close(&a);
}

#define M64_CRTC_H_TOTAL_DISP       0x00
#define M64_CRTC_V_TOTAL_DISP       0x02
#define M64_CRTC_GEN_CNTL           0x07
#define M64_CRTC_OVERLAY_EOF_INT    0x00200000u
#define M64_OVL_Y_X_START           0x100
#define M64_OVL_Y_X_END             0x101
#define M64_OVL_GRAPHICS_KEY_CLR    0x104
#define M64_OVL_GRAPHICS_KEY_MSK    0x105
#define M64_OVL_KEY_CNTL            0x106
#define M64_OVL_SCALE_INC           0x108
#define M64_OVL_SCALE_CNTL          0x109
#define M64_SCALER_HEIGHT_WIDTH     0x10a
#define M64_SCALER_BUF0_OFFSET      0x10d
#define M64_SCALER_BUF_PITCH        0x10f
#define M64_CAPTURE_Y_X             0x110
#define M64_VIDEO_FORMAT            0x112
#define M64_OVL_LOCK                0x80000000u
#define M64_OVL_ON                  0xc0000000u  /* SCALE_EN | OVERLAY_EN */
#define M64_OVL_REPLICATE           0x0000000cu  /* SCALE_HORZ/VERT_MODE */
#define M64_OVL_W                   64
#define M64_OVL_H                   32
#define M64_OVL_SRC                 0x10000u
#define M64_OVL_KEY                 0x00100010u
#define M64_OVL_GFX                 0x00203040u

/* Block 1 sits below block 0 in BAR2: index 0x100 + n at BAR2 + n * 4. */
static void m64_wr1(Mach64TestDev *a, unsigned reg, uint32_t v)
{
    qtest_writel(a->qts, a->mmio + (reg - 0x100) * 4, v);
}

static uint32_t m64_rd1(Mach64TestDev *a, unsigned reg)
{
    return qtest_readl(a->qts, a->mmio + (reg - 0x100) * 4);
}

static void m64_ovl_pixel(Mach64TestDev *a, const char *ppm, unsigned x,
                          unsigned y, uint32_t rgb)
{
    qtest_qmp_assert_success(a->qts,
                             "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    test_assert_ppm_pixel(ppm, M64_OVL_W, M64_OVL_H, x, y, rgb >> 16,
                          (rgb >> 8) & 0xff, rgb & 0xff);
}

/*
 * A 64x32 32 bpp screen in M64_OVL_GFX, with the key colour on columns
 * 8..23 of lines 4..11 except for one pixel at (20, 10), and a 4x2 video
 * source scaled 4:1 into the window (8, 4)-(23, 11).
 */
static void m64_ovl_setup(Mach64TestDev *a, uint32_t format,
                          const void *src, size_t src_bytes,
                          unsigned src_pitch)
{
    g_autofree uint32_t *fb = g_new(uint32_t, M64_OVL_W * M64_OVL_H);

    for (unsigned y = 0; y < M64_OVL_H; y++) {
        for (unsigned x = 0; x < M64_OVL_W; x++) {
            bool key = x >= 8 && x <= 23 && y >= 4 && y <= 11 &&
                       !(x == 20 && y == 10);

            fb[y * M64_OVL_W + x] = cpu_to_le32(key ? M64_OVL_KEY
                                                    : M64_OVL_GFX);
        }
    }
    qtest_memwrite(a->qts, a->fb, fb, M64_OVL_W * M64_OVL_H * 4);
    qtest_memwrite(a->qts, a->fb + M64_OVL_SRC, src, src_bytes);

    m64_wr(a, M64_CRTC_H_TOTAL_DISP, ((M64_OVL_W / 8 - 1) << 16) | 9);
    m64_wr(a, M64_CRTC_V_TOTAL_DISP, ((M64_OVL_H - 1) << 16) | 40);
    /* The picture goes through the palette, here the identity. */
    m64_wr(a, M64_DAC_CNTL, M64_DAC_8BIT_EN);
    qtest_writeb(a->qts, a->mmio + M64_REG(M64_DAC_REGS), 0);
    for (unsigned i = 0; i < 256 * 3; i++) {
        qtest_writeb(a->qts, a->mmio + M64_REG(M64_DAC_REGS) + 1, i / 3);
    }
    m64_wr(a, M64_CRTC_OFF_PITCH, (M64_OVL_W / 8) << 22);
    m64_wr(a, M64_CRTC_GEN_CNTL, 0x03000000 | (M64_PIX_WIDTH_32BPP << 8));

    m64_wr1(a, M64_OVL_GRAPHICS_KEY_CLR, M64_OVL_KEY);
    m64_wr1(a, M64_OVL_GRAPHICS_KEY_MSK, 0x00ffffff);
    m64_wr1(a, M64_OVL_KEY_CNTL, 0x50);        /* graphics == key */
    m64_wr1(a, M64_VIDEO_FORMAT, format);
    m64_wr1(a, M64_SCALER_HEIGHT_WIDTH, (4 << 16) | 2);
    m64_wr1(a, M64_SCALER_BUF_PITCH, src_pitch);
    m64_wr1(a, M64_SCALER_BUF0_OFFSET, M64_OVL_SRC);
    m64_wr1(a, M64_OVL_SCALE_INC, (0x400 << 16) | 0x400);
    m64_wr1(a, M64_OVL_Y_X_START, M64_OVL_LOCK | (8 << 16) | 4);
    m64_wr1(a, M64_OVL_Y_X_END, (23 << 16) | 11);
}

/*
 * The overlay shows its scaled video where the graphics pixel matches the
 * key, once the next vertical sync takes the double-buffered registers
 * (RAGE XL RRG p. 4-30, BYPASS_SUBPIC_DBF clear).  An RGB source goes
 * through 565, and with SCALE_PIX_EXPAND clear its low bits read 0.
 */
static void test_mach64_overlay_rgb(void)
{
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-m64ovl-XXXXXX", NULL);
    g_autofree char *ppm = g_build_filename(tmpdir, "ovl.ppm", NULL);
    const uint32_t src[8] = {
        cpu_to_le32(0x00f80000), cpu_to_le32(0x0000fc00),
        cpu_to_le32(0x000000f8), cpu_to_le32(0x00ffffff),
        cpu_to_le32(0x00808080), cpu_to_le32(0x00f8fcf8),
        cpu_to_le32(0x00000000), cpu_to_le32(0x00123456),
    };
    Mach64TestDev a;

    g_assert_nonnull(tmpdir);
    mach64_zx1_open(&a);
    a.fb = qpci_config_readl(a.dev, PCI_BASE_ADDRESS_0) & 0xfffffff0;
    m64_ovl_setup(&a, 0x00060000, src, sizeof(src), 4);
    m64_wr1(&a, M64_OVL_SCALE_CNTL, M64_OVL_ON);
    g_assert_cmphex(m64_rd1(&a, M64_SCALER_BUF_PITCH), ==, 4);
    g_assert_cmphex(m64_rd1(&a, M64_CAPTURE_Y_X), ==, 0);

    /* Not yet taken: the key colour still shows. */
    m64_ovl_pixel(&a, ppm, 8, 4, M64_OVL_KEY);

    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) & M64_CRTC_OVERLAY_EOF_INT,
                    !=, 0);
    m64_ovl_pixel(&a, ppm, 8, 4, 0xf80000);
    m64_ovl_pixel(&a, ppm, 13, 7, 0x00fc00);
    m64_ovl_pixel(&a, ppm, 23, 4, 0xf8fcf8);    /* ffffff through 565 */
    m64_ovl_pixel(&a, ppm, 21, 11, 0x103450);   /* 123456 through 565 */
    m64_ovl_pixel(&a, ppm, 20, 10, M64_OVL_GFX);    /* no key there */
    m64_ovl_pixel(&a, ppm, 7, 4, M64_OVL_GFX);
    m64_ovl_pixel(&a, ppm, 24, 4, M64_OVL_GFX);

    /* A locked start waits for an unlocking write of the pair. */
    m64_wr1(&a, M64_OVL_Y_X_START, M64_OVL_LOCK | (12 << 16) | 4);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    m64_ovl_pixel(&a, ppm, 8, 4, 0xf80000);
    m64_wr1(&a, M64_OVL_Y_X_END, (23 << 16) | 11);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    m64_ovl_pixel(&a, ppm, 8, 4, M64_OVL_KEY);

    /* Disabled, the key colour shows again. */
    m64_wr1(&a, M64_OVL_SCALE_CNTL, 0);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    m64_ovl_pixel(&a, ppm, 13, 7, M64_OVL_KEY);

    g_assert_cmpint(g_unlink(ppm), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
    mach64_dev_close(&a);
}

/*
 * A VYUY422 (YUY2) source converts to RGB by the CCIR-601 equations of the
 * RAGE PRO PRG sec 8.4.5: Y 235 gives f6f6f6 and Y 16 black.
 */
static void test_mach64_overlay_yuv(void)
{
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-m64ovl-XXXXXX", NULL);
    g_autofree char *ppm = g_build_filename(tmpdir, "ovl.ppm", NULL);
    /* Bytes Y0 U Y1 V, two pixel pairs per line, two lines. */
    const uint8_t src[16] = {
        235, 128, 16, 128,  16, 128, 235, 128,
        16, 128, 16, 128,   235, 128, 235, 128,
    };
    const uint8_t ramp[16] = {
        128, 64, 128, 128,  128, 192, 128, 128,
        128, 64, 128, 128,  128, 192, 128, 128,
    };
    Mach64TestDev a;

    g_assert_nonnull(tmpdir);
    mach64_zx1_open(&a);
    a.fb = qpci_config_readl(a.dev, PCI_BASE_ADDRESS_0) & 0xfffffff0;
    m64_ovl_setup(&a, 0x000b0000, src, sizeof(src), 4);
    m64_wr1(&a, M64_OVL_SCALE_CNTL, M64_OVL_ON | M64_OVL_REPLICATE);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    m64_ovl_pixel(&a, ppm, 8, 4, 0xf6f6f6);
    m64_ovl_pixel(&a, ppm, 12, 4, 0x000000);
    m64_ovl_pixel(&a, ppm, 23, 7, 0xf6f6f6);
    m64_ovl_pixel(&a, ppm, 8, 8, 0x000000);
    m64_ovl_pixel(&a, ppm, 23, 11, 0xf6f6f6);

    /* The chroma of the odd pixels is (U0 + U1) / 2 (PRG sec 8.8.2). */
    qtest_memwrite(a.qts, a.fb + M64_OVL_SRC, ramp, sizeof(ramp));
    m64_ovl_pixel(&a, ppm, 8, 4, 0x7e9700);
    m64_ovl_pixel(&a, ppm, 12, 4, 0x7e7e7e);
    m64_ovl_pixel(&a, ppm, 16, 4, 0x7e65fe);
    m64_ovl_pixel(&a, ppm, 23, 4, 0x7e65fe);

    /* OVERLAY_EXCLUSIVE_EN shows the video whatever the keys say. */
    m64_ovl_pixel(&a, ppm, 20, 10, M64_OVL_GFX);
    m64_wr1(&a, M64_OVL_KEY_CNTL, 0x80000000);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    m64_ovl_pixel(&a, ppm, 20, 10, 0x7e65fe);

    g_assert_cmpint(g_unlink(ppm), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
    mach64_dev_close(&a);
}

/*
 * A pixel width that shows no new mode leaves the picture as it is, and
 * CRTC_H_TOTAL_DISP can then be wider than the picture.  The overlay ends at
 * the edge of the picture: the next line, which the last dump does not
 * redraw, keeps its colour.
 */
static void test_mach64_wide_crtc(void)
{
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-m64wide-XXXXXX", NULL);
    g_autofree char *ppm = g_build_filename(tmpdir, "wide.ppm", NULL);
    const uint32_t src[8] = { 0 };
    Mach64TestDev a;

    g_assert_nonnull(tmpdir);
    mach64_zx1_open(&a);
    a.fb = qpci_config_readl(a.dev, PCI_BASE_ADDRESS_0) & 0xfffffff0;
    m64_ovl_setup(&a, 0x00060000, src, sizeof(src), 4);
    m64_wr1(&a, M64_OVL_KEY_CNTL, 0x80000000);          /* exclusive */
    m64_wr1(&a, M64_OVL_Y_X_START, (8 << 16) | 4);
    m64_wr1(&a, M64_OVL_Y_X_END, (2047 << 16) | 11);
    m64_wr1(&a, M64_OVL_SCALE_CNTL, M64_OVL_ON);
    m64_wr(&a, M64_CRTC_GEN_CNTL, 0x03000700);
    m64_wr(&a, M64_CRTC_H_TOTAL_DISP, 0x00ff01ff);      /* 2048 pixels */
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);

    for (unsigned i = 0; i < 3; i++) {
        m64_ovl_pixel(&a, ppm, 63, 11, 0);
    }
    m64_ovl_pixel(&a, ppm, 0, 12, M64_OVL_GFX);

    g_assert_cmpint(g_unlink(ppm), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
    mach64_dev_close(&a);
}

/*
 * The CRTC_INT_CNTL status bits clear when 1 is written to them and stay
 * when 0 is written (RAGE XL RRG pp. 4-51..4-53); the interrupt line is the
 * OR of the enabled status bits.
 */
static void test_mach64_int_ack(void)
{
    const uint32_t both = M64_CRTC_VBLANK_BIT2_INT | M64_CRTC_VBLANK_INT;
    Mach64TestDev a;

    mach64_zx1_open(&a);
    m64_wr(&a, M64_CRTC_INT_CNTL, M64_CRTC_VBLANK_BIT2_INT);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) &
                    M64_CRTC_VBLANK_BIT2_INT, ==, 0);
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) & both, ==, both);

    /* Writing 0 to the status bits keeps them. */
    m64_wr(&a, M64_CRTC_INT_CNTL, 0);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) & both, ==, both);
    qtest_writeb(a.qts, a.mmio + M64_REG(M64_CRTC_INT_CNTL) + 3, 0);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) & both, ==, both);

    /* A 1 clears only its own bit, also as a byte write. */
    qtest_writeb(a.qts, a.mmio + M64_REG(M64_CRTC_INT_CNTL),
                 M64_CRTC_VBLANK_INT);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) & both, ==,
                    M64_CRTC_VBLANK_BIT2_INT);

    /* An enabled status bit raises INTA; its ack lowers it. */
    qtest_clock_step(a.qts, M64_VBLANK_STEP_NS);
    g_assert_false(mach64_inta(&a));
    m64_wr(&a, M64_CRTC_INT_CNTL, M64_CRTC_VBLANK_INT_EN);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) &
                    (M64_CRTC_VBLANK_INT_EN | M64_CRTC_VBLANK_INT), ==,
                    M64_CRTC_VBLANK_INT_EN | M64_CRTC_VBLANK_INT);
    g_assert_true(mach64_inta(&a));
    m64_wr(&a, M64_CRTC_INT_CNTL,
           M64_CRTC_VBLANK_INT_EN | M64_CRTC_VBLANK_INT);
    g_assert_false(mach64_inta(&a));
    g_assert_cmphex(m64_rd(&a, M64_CRTC_INT_CNTL) &
                    M64_CRTC_VBLANK_INT_EN, !=, 0);
    mach64_dev_close(&a);
}

static void test_mach64_ids(void)
{
    Mach64TestDev a;

    /* Default: Rage XL 0x4752, auto revision 0x27 (the id both XP builds match). */
    mach64_dev_open(&a);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_REVISION_ID), ==, 0x27);
    /* CONFIG_CHIP_ID: device id in the type field, PCI revision in [31:24]. */
    g_assert_cmphex(m64_rd(&a, M64_CONFIG_CHIP_ID) & 0xffff, ==, 0x4752);
    g_assert_cmphex(m64_rd(&a, M64_CONFIG_CHIP_ID) >> 24, ==, 0x27);
    /* RAGE XL RRG 6.1: ADAPTER_ID, its write port at 4Ch and CONFIG_STAT1. */
    g_assert_cmphex(qpci_config_readl(a.dev, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    0x69871002);
    g_assert_cmphex(m64_rd(&a, M64_CONFIG_STAT1), ==, 0x10026987);
    qpci_config_writel(a.dev, 0x4c, 0x80081002);
    g_assert_cmphex(qpci_config_readl(a.dev, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    0x80081002);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_STATUS) & 0xfff0, ==, 0x0290);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_CAPABILITY_LIST), ==, 0x5c);
    g_assert_cmphex(qpci_config_readl(a.dev, 0x5c), ==, 0x06020001);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_MIN_GNT), ==, 8);
    /* a scratch register round-trips. */
    m64_wr(&a, M64_SCRATCH_REG0, 0xdeadbeef);
    g_assert_cmphex(m64_rd(&a, M64_SCRATCH_REG0), ==, 0xdeadbeef);
    mach64_dev_close(&a);

    /* x-device-id=0x4754 selects 3D Rage II with auto revision 0x9A. */
    mach64_dev_open_id(&a, "-machine vga=mach64 -global mach64-vga.x-device-id=0x4754",
                       0x4754);
    g_assert_cmphex(qpci_config_readb(a.dev, PCI_REVISION_ID), ==, 0x9a);
    g_assert_cmphex(m64_rd(&a, M64_CONFIG_CHIP_ID) & 0xffff, ==, 0x4754);
    g_assert_cmphex(qpci_config_readw(a.dev, PCI_SUBSYSTEM_ID), ==, 0x4754);
    mach64_dev_close(&a);
}

static void mach64_do_fill(Mach64TestDev *a, unsigned pixw, unsigned bypp,
                           uint32_t color)
{
    const unsigned width = 32, height = 4;
    const unsigned pitch_px = 32;

    m64_wr(a, M64_DP_PIX_WIDTH, pixw);                 /* DST pixel width */
    m64_wr(a, M64_DST_OFF_PITCH, (pitch_px / 8) << 22);/* offset 0, pitch */
    m64_wr(a, M64_DP_FRGD_CLR, color);
    m64_wr(a, M64_DP_MIX, 0x7u << 16);                 /* FRGD_MIX = SRC */
    m64_wr(a, M64_DP_SRC, 0x1u << 8);                  /* FRGD_SRC = FRGD_CLR */
    m64_wr(a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(a, M64_SC_LEFT, 0);
    m64_wr(a, M64_SC_RIGHT, 0x1fff);
    m64_wr(a, M64_SC_TOP, 0);
    m64_wr(a, M64_SC_BOTTOM, 0x3fff);
    /*
     * DST_CNTL "must be set for all draw operations" (RAGE XL RRG): its
     * direction bits say which way the rectangle runs from DST_Y_X, and the
     * reset value takes it up and to the left.
     */
    m64_wr(a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(a, M64_DST_Y_X, 0);                          /* x=0, y=0 */
    /* the DST_HEIGHT_WIDTH write (W high, H low) triggers the fill */
    m64_wr(a, M64_DST_HEIGHT_WIDTH, (width << 16) | height);

    for (unsigned y = 0; y < height; y++) {
        for (unsigned x = 0; x < width; x++) {
            uint64_t p = a->fb + y * (pitch_px * bypp) + x * bypp;

            for (unsigned b = 0; b < bypp; b++) {
                g_assert_cmphex(qtest_readb(a->qts, p + b), ==,
                                (color >> (b * 8)) & 0xff);
            }
        }
    }
}

/*
 * Colour compare: a true comparison keeps the destination pixel (RAGE XL RRG
 * CLR_CMP_CNTL MM 0_C2).  Source keying with EQUAL is a transparent blit;
 * destination keying with NOT EQUAL paints only where the key already is.
 */
static void test_mach64_colour_compare(void)
{
    const uint32_t key = 0x00ff00ff, dst = 0x00123456, pitch = 32 * 4;
    const uint32_t src[8] = {
        key, 0x00010203, key, key, 0x00a0b0c0, 0x00d0e0f0, key, 0x00777777,
    };
    Mach64TestDev a;

    mach64_dev_open(&a);
    for (unsigned i = 0; i < 8; i++) {
        qtest_writel(a.qts, a.fb + 10 * pitch + i * 4, src[i]);
        qtest_writel(a.qts, a.fb + 20 * pitch + i * 4, dst);
        /* every other destination pixel carries the key for the second case */
        qtest_writel(a.qts, a.fb + 30 * pitch + i * 4, (i & 1) ? key : dst);
    }
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_32BPP);
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_SRC_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(&a, M64_CLR_CMP_CLR, key);
    m64_wr(&a, M64_CLR_CMP_MSK, 0xffffffff);

    /* source keyed: CLR_CMP_SRC = 2D source, FCN = EQUAL */
    m64_wr(&a, M64_CLR_CMP_CNTL, (1u << 24) | 5);
    m64_wr(&a, M64_DP_SRC, 0x3u << 8);                  /* FRGD_SRC = blit */
    m64_wr(&a, M64_SRC_Y_X, 10);
    m64_wr(&a, M64_DST_Y_X, 20);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (8u << 16) | 1);
    for (unsigned i = 0; i < 8; i++) {
        g_assert_cmphex(qtest_readl(a.qts, a.fb + 20 * pitch + i * 4), ==,
                        src[i] == key ? dst : src[i]);
    }

    /* destination keyed: CLR_CMP_SRC = destination, FCN = NOT EQUAL */
    m64_wr(&a, M64_CLR_CMP_CNTL, 4);
    m64_wr(&a, M64_DP_SRC, 0x1u << 8);                  /* FRGD_SRC = colour */
    m64_wr(&a, M64_DP_FRGD_CLR, 0x00abcdef);
    m64_wr(&a, M64_DST_Y_X, 30);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (8u << 16) | 1);
    for (unsigned i = 0; i < 8; i++) {
        g_assert_cmphex(qtest_readl(a.qts, a.fb + 30 * pitch + i * 4), ==,
                        (i & 1) ? 0x00abcdef : dst);
    }

    mach64_dev_close(&a);
}

/* One draw of w x h pixels to 0,20 from the scaler. */
static void mach64_scale(Mach64TestDev *a, uint32_t cntl, unsigned w,
                         unsigned h)
{
    for (unsigned i = 0; i < 64; i++) {
        qtest_writel(a->qts, a->fb + 20 * 128 + i * 4, 0x77777777);
    }
    m64_wr(a, M64_SCALE_3D_CNTL, 0x40 | cntl);
    m64_wr(a, M64_SCALE_HACC, 0);
    m64_wr(a, M64_SCALE_VACC, 0);
    m64_wr(a, M64_DST_Y_X, 20);
    m64_wr(a, M64_DST_HEIGHT_WIDTH, (w << 16) | h);
}

static uint32_t mach64_scaled(Mach64TestDev *a, unsigned x, unsigned y)
{
    return qtest_readl(a->qts, a->fb + (20 + y) * 128 + x * 4);
}

/*
 * The front-end scaler, draw source 5 (RAGE PRO PRG sec 8.9): linear filter
 * with 4-bit coefficients, pixel replication, YUV 4:2:2 and the key on the
 * scaler source.
 */
static void test_mach64_front_scaler(void)
{
    static const uint32_t src[2][4] = {
        { 0x00000000, 0x00204060, 0x00ff00ff, 0x00808080 },
        { 0x00404040, 0x00608000, 0x00112233, 0x00c0c0c0 },
    };
    Mach64TestDev a;

    mach64_dev_open(&a);
    for (unsigned i = 0; i < 8; i++) {
        qtest_writel(a.qts, a.fb + 0x8000 + i * 4, src[i / 4][i % 4]);
    }
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(&a, M64_CLR_CMP_CNTL, 0);
    m64_wr(&a, M64_DP_SRC, 0x5u << 8);
    m64_wr(&a, M64_SCALE_OFF, 0x8000);
    m64_wr(&a, M64_SCALE_PITCH, 4);
    m64_wr(&a, M64_SCALE_WIDTH, 4);
    m64_wr(&a, M64_SCALE_HEIGHT, 2);
    m64_wr(&a, M64_SCALE_X_INC, 0x8000);
    m64_wr(&a, M64_SCALE_Y_INC, 0x8000);
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_32BPP * 0x10000001u);

    /* Twice the size, blended; the last column and line have no neighbour. */
    mach64_scale(&a, 0, 8, 4);
    g_assert_cmphex(mach64_scaled(&a, 0, 0), ==, 0x00000000);
    g_assert_cmphex(mach64_scaled(&a, 1, 0), ==, 0x00102030);
    g_assert_cmphex(mach64_scaled(&a, 2, 0), ==, 0x00204060);
    g_assert_cmphex(mach64_scaled(&a, 7, 0), ==, 0x00808080);
    g_assert_cmphex(mach64_scaled(&a, 0, 1), ==, 0x00202020);
    g_assert_cmphex(mach64_scaled(&a, 1, 1), ==, 0x00304028);
    g_assert_cmphex(mach64_scaled(&a, 6, 3), ==, 0x00c0c0c0);
    /* "This register is incremented during the scale operation". */
    g_assert_cmphex(m64_rd(&a, M64_SCALE_VACC), ==, 4 * 0x8000);

    /* SCALE_PIX_REP */
    mach64_scale(&a, 0x100, 8, 2);
    g_assert_cmphex(mach64_scaled(&a, 1, 0), ==, 0x00000000);
    g_assert_cmphex(mach64_scaled(&a, 3, 1), ==, 0x00204060);

    /* A key hit in any of the blended pixels keeps the destination. */
    m64_wr(&a, M64_CLR_CMP_CLR, 0x00ff00ff);
    m64_wr(&a, M64_CLR_CMP_MSK, 0xffffffff);
    m64_wr(&a, M64_CLR_CMP_CNTL, (2u << 24) | 5);
    mach64_scale(&a, 0, 8, 1);
    g_assert_cmphex(mach64_scaled(&a, 2, 0), ==, 0x00204060);
    g_assert_cmphex(mach64_scaled(&a, 3, 0), ==, 0x77777777);
    g_assert_cmphex(mach64_scaled(&a, 5, 0), ==, 0x77777777);
    g_assert_cmphex(mach64_scaled(&a, 6, 0), ==, 0x00808080);
    /* NEAREST_TEX_VIS tests one pixel, here the right one of the two. */
    mach64_scale(&a, 0x200, 8, 1);
    g_assert_cmphex(mach64_scaled(&a, 3, 0), ==, 0x77777777);
    g_assert_cmphex(mach64_scaled(&a, 5, 0), ==, 0x00bf40bf);
    m64_wr(&a, M64_CLR_CMP_CNTL, 0);

    /* 32 bpp to 16 bpp: truncated, or rounded with ROUND_EN */
    m64_wr(&a, M64_DP_PIX_WIDTH,
           M64_PIX_WIDTH_32BPP << 28 | M64_PIX_WIDTH_16BPP);
    m64_wr(&a, M64_SCALE_X_INC, 0x10000);
    m64_wr(&a, M64_DST_OFF_PITCH, (64 / 8) << 22);
    qtest_writel(a.qts, a.fb + 0x8000, 0x000f0f0f);
    mach64_scale(&a, 0, 2, 1);
    g_assert_cmphex(mach64_scaled(&a, 0, 0), ==, 0x220c0861);
    mach64_scale(&a, 0x10, 2, 1);
    g_assert_cmphex(mach64_scaled(&a, 0, 0) & 0xffff, ==, 0x1082);

    /* The key of a 16 bpp source is in the format of the source. */
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_16BPP * 0x10000001u);
    qtest_writel(a.qts, a.fb + 0x8000, 0x1234f81f);
    m64_wr(&a, M64_CLR_CMP_CLR, 0xf81f);
    m64_wr(&a, M64_CLR_CMP_CNTL, (2u << 24) | 5);
    mach64_scale(&a, 0, 2, 1);
    g_assert_cmphex(mach64_scaled(&a, 0, 0), ==, 0x12347777);
    m64_wr(&a, M64_CLR_CMP_CNTL, 0);

    /* YUV 4:2:2, bytes Y0 U Y1 V: grey, and the chroma between two pairs */
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_PIX_WIDTH, 0xbu << 28 | M64_PIX_WIDTH_32BPP);
    qtest_writel(a.qts, a.fb + 0x8000, 0x80508090);
    qtest_writel(a.qts, a.fb + 0x8004, 0x80508050);
    mach64_scale(&a, 0, 3, 1);
    g_assert_cmphex(mach64_scaled(&a, 0, 0), ==, 0x00909090);
    g_assert_cmphex(mach64_scaled(&a, 1, 0), ==, 0x00484848);

    /* ALPHA_DST_SEL, and an alpha blend with the texel's alpha */
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_32BPP * 0x10000001u);
    qtest_writel(a.qts, a.fb + 0x8000, 0x80ffffff);
    qtest_writel(a.qts, a.fb + 0x8004, 0x00ffffff);
    m64_wr(&a, M64_ALPHA_TST_CNTL, 4u << 8);
    mach64_scale(&a, 0x40000800 | 4u << 16 | 5u << 19, 2, 1);
    g_assert_cmphex(mach64_scaled(&a, 0, 0), ==, 0x80bbbbbb);
    g_assert_cmphex(mach64_scaled(&a, 1, 0), ==, 0x00777777);

    mach64_dev_close(&a);
}

/*
 * DST_X is a signed 14-bit number (RAGE XL RRG MM 0_41): a rectangle that
 * starts left of the screen is clipped by the scissor, not wrapped to x=8188.
 */
static void test_mach64_negative_x(void)
{
    const uint32_t pitch = 32 * 4, bg = 0x00111111, fg = 0x00ff8800;
    Mach64TestDev a;

    mach64_dev_open(&a);
    for (unsigned y = 0; y < 4; y++) {
        for (unsigned x = 0; x < 32; x++) {
            qtest_writel(a.qts, a.fb + y * pitch + x * 4, bg);
        }
    }
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_32BPP);
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_FRGD_CLR, fg);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_SRC, 0x1u << 8);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 31);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 3);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(&a, M64_DST_Y_X, (0x3ffcu << 16) | 2);       /* x = -4, y = 2 */
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (8u << 16) | 1);

    for (unsigned x = 0; x < 32; x++) {
        g_assert_cmphex(qtest_readl(a.qts, a.fb + 2 * pitch + x * 4), ==,
                        x < 4 ? fg : bg);
        g_assert_cmphex(qtest_readl(a.qts, a.fb + 1 * pitch + x * 4), ==, bg);
    }

    mach64_dev_close(&a);
}

/*
 * The pixel left of VRAM offset 0 is outside VRAM as a source and as a
 * destination: offset + pixel size must not wrap to 0.
 */
static void test_mach64_before_vram(void)
{
    static const unsigned pixw[] = {
        M64_PIX_WIDTH_8BPP, M64_PIX_WIDTH_16BPP, M64_PIX_WIDTH_32BPP,
    };
    const uint32_t bg = 0x11111111;
    Mach64TestDev a;

    mach64_dev_open(&a);
    m64_wr(&a, M64_DST_OFF_PITCH, (64 / 8) << 22);
    m64_wr(&a, M64_SRC_OFF_PITCH, (64 / 8) << 22);
    m64_wr(&a, M64_DP_FRGD_CLR, 0x55555555);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0x3fff);
    m64_wr(&a, M64_SC_RIGHT, 63);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 63);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    for (unsigned i = 0; i < ARRAY_SIZE(pixw); i++) {
        for (unsigned x = 0; x < 8; x++) {
            qtest_writel(a.qts, a.fb + x * 4, bg);
        }
        m64_wr(&a, M64_DP_PIX_WIDTH, pixw[i] * 0x010101);

        m64_wr(&a, M64_DP_SRC, 0x1u << 8);              /* fill at x = -1 */
        m64_wr(&a, M64_DST_Y_X, 0x3fffu << 16);
        m64_wr(&a, M64_DST_HEIGHT_WIDTH, (1u << 16) | 1);

        m64_wr(&a, M64_DP_SRC, 0x3u << 8);              /* copy from x = -1 */
        m64_wr(&a, M64_SRC_Y_X, 0x3fffu << 16);
        m64_wr(&a, M64_DST_Y_X, 4u << 16);
        m64_wr(&a, M64_DST_HEIGHT_WIDTH, (1u << 16) | 1);

        for (unsigned x = 0; x < 8; x++) {
            g_assert_cmphex(qtest_readl(a.qts, a.fb + x * 4), ==, bg);
        }
    }

    mach64_dev_close(&a);
}

/*
 * HOST_BYTE_ALIGN: each row of monochrome host data starts on a byte
 * boundary (RAGE XL RRG HOST_CNTL MM 0_90), as Windows sends a glyph wider
 * than eight pixels.  Rows of five pixels, the pad bits set to catch a
 * model that packs them.
 */
static void test_mach64_host_byte_align(void)
{
    static const uint8_t rows[3] = { 0xaf, 0x57, 0xcf };   /* 5 bits + 111 */
    const uint32_t pitch = 32;
    Mach64TestDev a;

    mach64_dev_open(&a);
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_8BPP);  /* src/host mono */
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_FRGD_CLR, 0xaa);
    m64_wr(&a, M64_DP_BKGD_CLR, 0x11);
    m64_wr(&a, M64_DP_MIX, (0x7u << 16) | 0x7);
    m64_wr(&a, M64_DP_SRC, (0x2u << 16) | (0x1u << 8)); /* mono from host */
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(&a, M64_HOST_CNTL, 1);
    m64_wr(&a, M64_DST_Y_X, 0);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (5u << 16) | 3);
    m64_wr(&a, M64_HOST_DATA0, rows[0] | (rows[1] << 8) | (rows[2] << 16));

    for (unsigned y = 0; y < 3; y++) {
        for (unsigned x = 0; x < 5; x++) {
            bool on = (rows[y] >> (7 - x)) & 1;

            g_assert_cmphex(qtest_readb(a.qts, a.fb + y * pitch + x), ==,
                            on ? 0xaa : 0x11);
        }
    }

    mach64_dev_close(&a);
}

/*
 * DST_X_TILE / DST_Y_TILE move DST_X / DST_Y past the rectangle once it is
 * drawn (RAGE XL RRG DST_CNTL MM 0_4C), so a second launch without a new
 * DST_Y_X lands next to the first.
 */
static void test_mach64_tile_side_effect(void)
{
    const uint32_t pitch = 32;
    Mach64TestDev a;

    mach64_dev_open(&a);
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_8BPP);
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_SRC, 0x1u << 8);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);

    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT | 0x08);   /* X_TILE */
    m64_wr(&a, M64_DST_Y_X, 0);
    m64_wr(&a, M64_DP_FRGD_CLR, 0x21);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (4u << 16) | 1);
    m64_wr(&a, M64_DP_FRGD_CLR, 0x42);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (4u << 16) | 1);
    for (unsigned x = 0; x < 8; x++) {
        g_assert_cmphex(qtest_readb(a.qts, a.fb + x), ==, x < 4 ? 0x21 : 0x42);
    }

    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT | 0x10);   /* Y_TILE */
    m64_wr(&a, M64_DST_Y_X, 4);
    m64_wr(&a, M64_DP_FRGD_CLR, 0x63);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (2u << 16) | 2);
    m64_wr(&a, M64_DP_FRGD_CLR, 0x84);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (2u << 16) | 2);
    for (unsigned y = 4; y < 8; y++) {
        g_assert_cmphex(qtest_readb(a.qts, a.fb + y * pitch), ==,
                        y < 6 ? 0x63 : 0x84);
    }

    mach64_dev_close(&a);
}

/*
 * Packed 24 bpp is an 8 bpp draw with DST_24_ROT_EN: each byte takes one
 * component of the colour, starting where DST_24_ROT says (RAGE PRO PRG sec
 * 6.4.1), and DP_HOST_TRIPLE_EN spends each monochrome host bit on the three
 * bytes of a pixel (RAGE XL RRG DP_PIX_WIDTH MM 0_B4).
 */
static void test_mach64_packed_24bpp(void)
{
    const uint32_t fg = 0x00aabbcc, bg = 0x00010203, pitch = 64;
    const uint8_t bits = 0xb1;                      /* 1011 0001 */
    Mach64TestDev a;

    mach64_dev_open(&a);
    for (unsigned i = 0; i < 2 * pitch; i++) {
        qtest_writeb(a.qts, a.fb + i, 0);
    }
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_8BPP);
    m64_wr(&a, M64_DST_OFF_PITCH, (64 / 8) << 22);
    m64_wr(&a, M64_DP_WRITE_MASK, 0x00ffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);

    /* three pixels from pixel 2: DST_X = 6, DST_24_ROT = (6 / 4) mod 6 = 1 */
    m64_wr(&a, M64_DP_FRGD_CLR, fg);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_SRC, 0x1u << 8);
    m64_wr(&a, M64_DST_CNTL, 0x83 | (1u << 8));
    m64_wr(&a, M64_DST_Y_X, 6u << 16);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (9u << 16) | 1);
    for (unsigned b = 0; b < 18; b++) {
        uint8_t want = (b >= 6 && b < 15) ? (fg >> (8 * (b % 3))) & 0xff : 0;

        g_assert_cmphex(qtest_readb(a.qts, a.fb + b), ==, want);
    }

    /* eight pixels of text, one host bit each */
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_8BPP | 0x2000);
    m64_wr(&a, M64_DP_BKGD_CLR, bg);
    m64_wr(&a, M64_DP_MIX, (0x7u << 16) | 0x7);
    m64_wr(&a, M64_DP_SRC, (0x2u << 16) | (0x1u << 8));
    m64_wr(&a, M64_DST_CNTL, 0x83);
    m64_wr(&a, M64_DST_Y_X, 1);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (24u << 16) | 1);
    m64_wr(&a, M64_HOST_DATA0, bits);
    for (unsigned b = 0; b < 24; b++) {
        uint32_t clr = ((bits >> (7 - b / 3)) & 1) ? fg : bg;

        g_assert_cmphex(qtest_readb(a.qts, a.fb + pitch + b), ==,
                        (clr >> (8 * (b % 3))) & 0xff);
    }

    mach64_dev_close(&a);
}

/*
 * A launch with COLOR_REG_WRITE_EN only loads the SGRAM colour register
 * (RAGE XL RRG SRC_CNTL MM 0_6D); the 1x1 rectangle drivers aim at 0,0 must
 * not land on the screen.
 */
static void test_mach64_colour_reg_write(void)
{
    Mach64TestDev a;

    mach64_dev_open(&a);
    qtest_writeb(a.qts, a.fb, 0x5a);
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_8BPP);
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_FRGD_CLR, 0xc3);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_SRC, 0x1u << 8);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(&a, M64_SRC_CNTL, 0x2040);      /* FAST_FILL_EN | COLOR_REG_WRITE */
    m64_wr(&a, M64_DST_Y_X, 0);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (1u << 16) | 1);
    g_assert_cmphex(qtest_readb(a.qts, a.fb), ==, 0x5a);

    mach64_dev_close(&a);
}

/*
 * Of the separate destination registers DST_WIDTH launches the rectangle,
 * unless DST_WIDTH_FILL_DIS rides along, and DST_HEIGHT does not (RAGE XL RRG
 * MM 0_44, 0_45).  A span fill sets the height once and steps down with
 * DST_Y_TILE between DST_X / DST_WIDTH pairs.
 */
static void test_mach64_dst_width_launch(void)
{
    const uint32_t pitch = 32;
    Mach64TestDev a;

    mach64_dev_open(&a);
    for (unsigned i = 0; i < 8 * pitch; i++) {
        qtest_writeb(a.qts, a.fb + i, 0);
    }
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_8BPP);
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_FRGD_CLR, 0x77);
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_SRC, 0x1u << 8);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT | 0x10);   /* Y_TILE */

    m64_wr(&a, M64_DST_Y, 2);
    m64_wr(&a, M64_DST_HEIGHT, 1);                 /* holds, draws nothing */
    m64_wr(&a, M64_DST_X, 1);
    m64_wr(&a, M64_DST_WIDTH, 3);                  /* row 2, x 1..3 */
    m64_wr(&a, M64_DST_X, 0);
    m64_wr(&a, M64_DST_WIDTH, 5);                  /* row 3, x 0..4 */
    m64_wr(&a, M64_DST_X, 6);
    m64_wr(&a, M64_DST_WIDTH, 0x80000002);         /* FILL_DIS: no draw */

    for (unsigned y = 0; y < 6; y++) {
        for (unsigned x = 0; x < 10; x++) {
            bool on = (y == 2 && x >= 1 && x <= 3) || (y == 3 && x <= 4);

            g_assert_cmphex(qtest_readb(a.qts, a.fb + y * pitch + x), ==,
                            on ? 0x77 : 0);
        }
    }

    mach64_dev_close(&a);
}

/*
 * A general-pattern blit source repeats SRC_WIDTH1 x SRC_HEIGHT1 from SRC_Y_X;
 * with rotation the first run starts at the brush phase and later runs restart
 * at SRC_Y_X_START every SRC_WIDTH2 x SRC_HEIGHT2 (RAGE PRO PRG sec 6.2.3.5-6).
 * Windows fills an 8 bpp tooltip from an 8x8 dither brush this way.
 */
static void test_mach64_pattern_source(void)
{
    const uint32_t brush = 0x10000, pitch = 32;
    Mach64TestDev a;

    mach64_dev_open(&a);
    for (unsigned i = 0; i < 64; i++) {
        qtest_writeb(a.qts, a.fb + brush + i, 0x40 + i);
    }
    m64_wr(&a, M64_DP_PIX_WIDTH,
           M64_PIX_WIDTH_8BPP | (M64_PIX_WIDTH_8BPP << 8));
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_SRC_OFF_PITCH, (1u << 22) | (brush / 8));   /* pitch 8 */
    m64_wr(&a, M64_DP_MIX, 0x7u << 16);
    m64_wr(&a, M64_DP_SRC, 0x3u << 8);                  /* FRGD_SRC = blit */
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);

    /* general pattern: 8x8 from 0,0 */
    m64_wr(&a, M64_SRC_CNTL, 1);
    m64_wr(&a, M64_SRC_Y_X, 0);
    m64_wr(&a, M64_SRC_HEIGHT1_WIDTH1, (8u << 16) | 8);
    m64_wr(&a, M64_DST_Y_X, 0);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (20u << 16) | 10);
    for (unsigned y = 0; y < 10; y++) {
        for (unsigned x = 0; x < 20; x++) {
            g_assert_cmphex(qtest_readb(a.qts, a.fb + y * pitch + x), ==,
                            0x40 + (x % 8) + (y % 8) * 8);
        }
    }

    /* with rotation: brush phase 3,2 */
    m64_wr(&a, M64_SRC_CNTL, 3);
    m64_wr(&a, M64_SRC_Y_X, (3u << 16) | 2);
    m64_wr(&a, M64_SRC_HEIGHT1_WIDTH1, (5u << 16) | 6);
    m64_wr(&a, M64_SRC_Y_X_START, 0);
    m64_wr(&a, M64_SRC_HEIGHT2_WIDTH2, (8u << 16) | 8);
    m64_wr(&a, M64_DST_Y_X, 12);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (20u << 16) | 10);
    for (unsigned y = 0; y < 10; y++) {
        for (unsigned x = 0; x < 20; x++) {
            g_assert_cmphex(qtest_readb(a.qts, a.fb + (12 + y) * pitch + x), ==,
                            0x40 + (3 + x) % 8 + ((2 + y) % 8) * 8);
        }
    }

    mach64_dev_close(&a);
}

/*
 * DP_MONO_SRC = pattern: the 8x8 mono pattern chooses the foreground or the
 * background source per pixel (RAGE XL RRG DP_SRC MM 0_B6), with the
 * foreground source left on DP_FRGD_CLR.  With DP_BYTE_PIX_ORDER clear the
 * leftmost pixel takes bit 7 of its row (Table 5-2).
 */
static void test_mach64_mono_pattern(void)
{
    const uint32_t pitch = 32;
    Mach64TestDev a;

    mach64_dev_open(&a);
    m64_wr(&a, M64_DP_PIX_WIDTH, M64_PIX_WIDTH_8BPP);
    m64_wr(&a, M64_DST_OFF_PITCH, (32 / 8) << 22);
    m64_wr(&a, M64_DP_FRGD_CLR, 0xf0);
    m64_wr(&a, M64_DP_BKGD_CLR, 0x0f);
    m64_wr(&a, M64_DP_MIX, (0x7u << 16) | 0x7);
    m64_wr(&a, M64_DP_SRC, (0x1u << 16) | (0x1u << 8)); /* mono = pattern */
    m64_wr(&a, M64_PAT_REG0, 0x0ff00180);          /* rows 80 01 f0 0f */
    m64_wr(&a, M64_PAT_REG1, 0);
    m64_wr(&a, M64_PAT_CNTL, 1);
    m64_wr(&a, M64_DP_WRITE_MASK, 0xffffffff);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 0x1fff);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 0x3fff);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(&a, M64_DST_Y_X, 0);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (8u << 16) | 4);

    for (unsigned y = 0; y < 4; y++) {
        uint8_t row = 0x0ff00180 >> (8 * y);

        for (unsigned x = 0; x < 8; x++) {
            g_assert_cmphex(qtest_readb(a.qts, a.fb + y * pitch + x), ==,
                            ((row >> (7 - x)) & 1) ? 0xf0 : 0x0f);
        }
    }

    mach64_dev_close(&a);
}

/*
 * DP_SET_GUI_ENGINE opens the scissors completely (RAGE XL RRG Table 5-11),
 * so a rectangle outside the old scissor is drawn afterwards.
 */
static void test_mach64_sge_scissor(void)
{
    Mach64TestDev a;

    mach64_dev_open(&a);
    qtest_writeb(a.qts, a.fb + 20, 0);
    m64_wr(&a, M64_SC_LEFT, 0);
    m64_wr(&a, M64_SC_RIGHT, 3);
    m64_wr(&a, M64_SC_TOP, 0);
    m64_wr(&a, M64_SC_BOTTOM, 3);
    /* 8 bpp, pitch 1024, DRAWING_COMBO 1 (solid foreground paint) */
    m64_wr(&a, M64_DP_SET_GUI_ENGINE, 0x00102050);
    m64_wr(&a, M64_DP_FRGD_CLR, 0x99);
    m64_wr(&a, M64_DST_CNTL, M64_DST_DIR_DOWN_RIGHT);
    m64_wr(&a, M64_DST_Y_X, 20u << 16);
    m64_wr(&a, M64_DST_HEIGHT_WIDTH, (1u << 16) | 1);
    g_assert_cmphex(qtest_readb(a.qts, a.fb + 20), ==, 0x99);

    mach64_dev_close(&a);
}

static void test_mach64_2d_solid_fill(void)
{
    Mach64TestDev a;

    mach64_dev_open(&a);
    mach64_do_fill(&a, M64_PIX_WIDTH_8BPP,  1, 0x0000005a);
    mach64_do_fill(&a, M64_PIX_WIDTH_16BPP, 2, 0x00001234);
    mach64_do_fill(&a, M64_PIX_WIDTH_32BPP, 4, 0x11223344);
    mach64_dev_close(&a);
}

/*
 * DDC/EDID monitor detection.  The native Rage XL miniport bit-bangs I2C over
 * "LCD register 7" (LCD_INDEX selects 7, LCD_DATA is the GPIO byte) to read the
 * monitor EDID; without a valid EDID it spins forever in a DAC load-sense
 * fallback.  Drive that same register here as an I2C master and confirm the
 * i2c-ddc slave ACKs and returns a well-formed EDID.  This exercises exactly
 * the register bit model the guest driver depends on, with no guest boot.
 */
#define M64_LCD_INDEX           0x29
#define M64_LCD_DATA            0x2a
#define M64_DDC_INDEX_I2C       7
/*
 * LCD-reg-7 DDC uses the Mach64 direction+state open-drain model split across
 * two bytes of LCD_DATA, each accessed on its own (read-modify-write):
 *   byte 1 (dword bits 13/14) = STATE     (SDA bit5, SCL bit6 within the byte)
 *   byte 3 (dword bits 29/30) = DIRECTION (SDA bit5, SCL bit6; 1 = output)
 * A line is low only when output with state 0; otherwise released.  A state
 * read gives the driven value while output, else the live bus level.
 */
#define M64_DDC_SDA             (1u << 5)      /* within a byte */
#define M64_DDC_SCL             (1u << 6)
#define M64_DDC_STATE_BYTE      1              /* value / live level */
#define M64_DDC_DIR_BYTE        3              /* direction (1 = output) */

/* RMW one byte of LCD_DATA (byte-wise, exactly like the miniport). */
static void ddc_bit(Mach64TestDev *a, unsigned byteoff, uint8_t mask, int set)
{
    uint64_t addr = a->mmio + M64_REG(M64_LCD_DATA) + byteoff;
    uint8_t v = qtest_readb(a->qts, addr);
    v = set ? (v | mask) : (v & ~mask);
    qtest_writeb(a->qts, addr, v);
}

/* Drive a line to `level` (1 = release/high, 0 = pull low): output+state 0 to
 * pull low, input to release. */
static void ddc_line(Mach64TestDev *a, uint8_t mask, int level)
{
    if (level) {
        ddc_bit(a, M64_DDC_DIR_BYTE, mask, 0);      /* input -> released */
    } else {
        ddc_bit(a, M64_DDC_STATE_BYTE, mask, 0);    /* state 0 */
        ddc_bit(a, M64_DDC_DIR_BYTE, mask, 1);      /* output -> pulls low */
    }
}

static void ddc_drive(Mach64TestDev *a, int scl, int sda)
{
    ddc_line(a, M64_DDC_SCL, scl);
    ddc_line(a, M64_DDC_SDA, sda);
}

static int ddc_sda(Mach64TestDev *a)
{
    ddc_bit(a, M64_DDC_DIR_BYTE, M64_DDC_SDA, 0);   /* input: release SDA */
    return !!(qtest_readb(a->qts, a->mmio + M64_REG(M64_LCD_DATA) +
                          M64_DDC_STATE_BYTE) & M64_DDC_SDA);
}

static void i2c_start(Mach64TestDev *a)
{
    ddc_drive(a, 1, 1);
    ddc_drive(a, 1, 0);         /* SDA falls while SCL high */
    ddc_drive(a, 0, 0);
}

static void i2c_stop(Mach64TestDev *a)
{
    ddc_drive(a, 0, 0);
    ddc_drive(a, 1, 0);
    ddc_drive(a, 1, 1);         /* SDA rises while SCL high */
}

/* Clock one bit out; returns nothing. */
static void i2c_wr_bit(Mach64TestDev *a, int b)
{
    ddc_drive(a, 0, b);
    ddc_drive(a, 1, b);         /* slave samples on the rising edge */
    ddc_drive(a, 0, b);
}

/* Release SDA, clock, sample the line the slave now drives. */
static int i2c_rd_bit(Mach64TestDev *a)
{
    int b;
    ddc_drive(a, 0, 1);
    ddc_drive(a, 1, 1);
    b = ddc_sda(a);
    ddc_drive(a, 0, 1);
    return b;
}

/* Returns 1 if the slave ACKed (pulled SDA low on the 9th clock). */
static int i2c_wr_byte(Mach64TestDev *a, uint8_t v)
{
    int i;
    for (i = 7; i >= 0; i--) {
        i2c_wr_bit(a, (v >> i) & 1);
    }
    return i2c_rd_bit(a) == 0;
}

static uint8_t i2c_rd_byte(Mach64TestDev *a, int ack)
{
    uint8_t v = 0;
    int i;
    for (i = 7; i >= 0; i--) {
        v = (v << 1) | i2c_rd_bit(a);
    }
    i2c_wr_bit(a, ack ? 0 : 1);   /* master ACK (0) to continue, NAK (1) to end */
    return v;
}

/*
 * The linear aperture is 16 MiB: 8 MiB of frame buffer followed by its
 * big-endian view ("the big endian aperture starts at the standard linear
 * aperture address plus 8MB", RAGE PRO PRG sec 3.2.2.3).  CFG_MEM_AP_SIZE says
 * so and is read-only on PCI (RRG 0_37).  Windows' miniport takes the frame
 * buffer as half the aperture, so a short BAR halves the usable memory.
 */
static void test_mach64_linear_aperture(void)
{
    Mach64TestDev a;

    mach64_dev_open(&a);

    /* CFG_MEM_AP_SIZE reads 2x8MB and does not take a write. */
    g_assert_cmphex(m64_rd(&a, M64_CONFIG_CNTL) & 3, ==, 2);
    m64_wr(&a, M64_CONFIG_CNTL, 1);
    g_assert_cmphex(m64_rd(&a, M64_CONFIG_CNTL) & 3, ==, 2);

    /* The same word, read back byte-swapped through the second half. */
    qtest_writel(a.qts, a.fb + 0x1234, 0x11223344);
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x1234), ==, 0x11223344);
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x800000 + 0x1234), ==,
                    0x44332211);

    /* a write through the big-endian half lands swapped in the buffer */
    qtest_writel(a.qts, a.fb + 0x800000 + 0x2000, 0xaabbccdd);
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x2000), ==, 0xddccbbaa);

    mach64_dev_close(&a);
}

/*
 * Small dual paged apertures: 0xA0000 and 0xA8000 page independently into the
 * frame buffer, reads through MEM_VGA_RP_SEL and writes through
 * MEM_VGA_WP_SEL (RAGE PRO PRG sec 3.2.2.2).  The adapter BIOS sizes video
 * memory through them, so a regression here costs the guest 7 of its 8 MiB.
 */
static void test_mach64_vga_paged_aperture(void)
{
    Mach64TestDev a;
    unsigned i;

    mach64_dev_open(&a);

    /* Mark four pages through the linear aperture. */
    for (i = 0; i < 4; i++) {
        qtest_writel(a.qts, a.fb + (0x7c + i) * 0x8000, 0xa5000000 + i);
    }

    m64_wr(&a, M64_MEM_VGA_RP_SEL, (0x7du << 16) | 0x7cu);
    m64_wr(&a, M64_MEM_VGA_WP_SEL, (0x7fu << 16) | 0x7eu);
    m64_wr(&a, M64_CONFIG_CNTL, M64_CFG_MEM_VGA_AP_EN);

    /* Reads follow RP_SEL: low window page 0x7c, high window page 0x7d. */
    g_assert_cmphex(qtest_readl(a.qts, 0xa0000), ==, 0xa5000000);
    g_assert_cmphex(qtest_readl(a.qts, 0xa8000), ==, 0xa5000001);

    /* Writes follow WP_SEL, which is independent of the read pages. */
    qtest_writel(a.qts, 0xa0000, 0x1234abcd);
    qtest_writel(a.qts, 0xa8000, 0x5678ef01);
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x7e * 0x8000), ==, 0x1234abcd);
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x7f * 0x8000), ==, 0x5678ef01);
    /* the read pages are untouched */
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x7c * 0x8000), ==, 0xa5000000);

    /* Clearing CFG_MEM_VGA_AP_EN takes the aperture away again. */
    m64_wr(&a, M64_CONFIG_CNTL, 0);
    qtest_writel(a.qts, 0xa0000, 0xffffffff);
    g_assert_cmphex(qtest_readl(a.qts, a.fb + 0x7e * 0x8000), ==, 0x1234abcd);

    mach64_dev_close(&a);
}

static void test_mach64_ddc_edid(void)
{
    Mach64TestDev a;
    uint8_t edid[128];
    unsigned sum = 0;
    int i;

    mach64_dev_open(&a);
    m64_wr(&a, M64_LCD_INDEX, M64_DDC_INDEX_I2C);

    /* DDC2B: address the EDID EEPROM at 0xA0, set the byte offset to 0, then
     * repeated-start into a read of all 128 bytes of block 0. */
    i2c_start(&a);
    g_assert_cmpint(i2c_wr_byte(&a, 0xA0), ==, 1);   /* slave must ACK its addr */
    g_assert_cmpint(i2c_wr_byte(&a, 0x00), ==, 1);   /* offset 0 */
    i2c_start(&a);
    g_assert_cmpint(i2c_wr_byte(&a, 0xA1), ==, 1);   /* read */
    for (i = 0; i < 128; i++) {
        edid[i] = i2c_rd_byte(&a, i < 127);
    }
    i2c_stop(&a);

    /* Fixed EDID 1.x header and a correct block checksum. */
    g_assert_cmphex(edid[0], ==, 0x00);
    g_assert_cmphex(edid[1], ==, 0xff);
    g_assert_cmphex(edid[2], ==, 0xff);
    g_assert_cmphex(edid[7], ==, 0x00);
    for (i = 0; i < 128; i++) {
        sum += edid[i];
    }
    g_assert_cmphex(sum & 0xff, ==, 0);
    g_assert_cmphex(edid[20] & 0x80, ==, 0);         /* analog input */

    mach64_dev_close(&a);
}

#define M64_CRTC_H_SYNC_STRT_WID    0x01
#define M64_CRTC_V_SYNC_STRT_WID    0x03
#define M64_CLOCK_CNTL              0x24
#define M64_CRTC_EXT_DISP_EN        0x01000000u
#define M64_CRTC_EN                 0x02000000u
#define M64_CRTC_DIS_BITS           0x0000004cu  /* DISPLAY_DIS, V/HSYNC_DIS */

static uint8_t m64_pll_rd(Mach64TestDev *a, unsigned index)
{
    m64_wr(a, M64_CLOCK_CNTL, (m64_rd(a, M64_CLOCK_CNTL) & 3) | index << 10);
    return m64_rd(a, M64_CLOCK_CNTL) >> 16;
}

/*
 * ATI extended INT 10h A009 on the own-firmware stub: the query header of
 * PRG-215R3 Table A-6, whose memory type at 0Dh is the CONFIG_STAT0 strap
 * (5, SGRAM 1:1) with block write allowed (bits 7:4 zero).
 */
static void test_mach64_int10_query(void)
{
    Mach64TestDev a;
    TestInt10Registers regs = { 0 };
    uint8_t response[64];

    mach64_dev_open(&a);
    regs.ax = 0xa009;
    regs.dx = 0x5000;
    g_assert_cmpuint(int10_call(a.qts, &regs, response, sizeof(response)),
                     ==, 0x20);
    g_assert_cmphex(regs.ax, ==, 0x0009);
    g_assert_cmphex(lduw_le_p(response + 0x08), ==, 0x4752);
    g_assert_cmphex(response[0x0d], ==, m64_rd(&a, 0x39) & 7);
    g_assert_cmphex(response[0x0d], ==, 0x05);
    mach64_dev_close(&a);
}

/*
 * ATI extended INT 10h A002 (PRG-215R3 A.6) on the own-firmware stub: a CRT
 * parameter table at DX:BX (CH = 81h, Table A-9) programs the accelerator
 * CRTC and switches to the extended display; A001 with CL = 0 goes back to
 * VGA.  The table holds VESA DMT 1024x768 at 60 Hz with negative syncs, the
 * polarity in bit 5 of each sync-width byte as the miniports build it.
 */
static void test_mach64_int10_load_set(void)
{
    static const uint8_t table[30] = {
        0x00, 0x00, 0x80, 0x81, 0x10, 0x00,
        0xa7, 0x7f, 0x82, 0x31,             /* H total, disp, sync start, wid */
        0x25, 0x03, 0xff, 0x02, 0x02, 0x03, /* V total, disp, sync start */
        0x26, 0xff, 0x64, 0x19,             /* V sync wid, CLOCK_CNTL, 65 MHz */
    };
    Mach64TestDev a;
    TestInt10Registers regs = { 0 };
    uint8_t response[64];
    uint32_t gen;

    mach64_dev_open(&a);
    qtest_memwrite(a.qts, 0x50000, table, sizeof(table));
    regs.ax = 0xa002;
    regs.cx = 0x8186;           /* table at DX:BX, pitch = width, 32 bpp */
    regs.dx = 0x5000;
    regs.bx = 0x0000;
    g_assert_cmpuint(int10_call(a.qts, &regs, response, sizeof(response)),
                     ==, 0);
    g_assert_cmphex(regs.ax, ==, 0x0002);

    gen = m64_rd(&a, M64_CRTC_GEN_CNTL);
    g_assert_cmphex(gen & (M64_CRTC_EXT_DISP_EN | M64_CRTC_EN), ==,
                    M64_CRTC_EXT_DISP_EN | M64_CRTC_EN);
    g_assert_cmphex(gen & M64_CRTC_DIS_BITS, ==, 0);
    g_assert_cmphex((gen >> 8) & 7, ==, M64_PIX_WIDTH_32BPP);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_H_TOTAL_DISP), ==, 0x007f00a7);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_H_SYNC_STRT_WID), ==, 0x00310082);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_V_TOTAL_DISP), ==, 0x02ff0325);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_V_SYNC_STRT_WID), ==, 0x00260302);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_OFF_PITCH) & ~M64_CRTC_OFFSET_LOCK,
                    ==, (1024u / 8) << 22);
    g_assert_cmphex(m64_rd(&a, M64_DAC_CNTL) & M64_DAC_8BIT_EN, ==,
                    M64_DAC_8BIT_EN);
    /* The identity in the palette, as the BIOS leaves it (PRG 5.4.1.4). */
    m64_wr(&a, M64_DAC_REGS, 0xa5ff0000);       /* DAC_R_INDEX, DAC_MASK */
    for (int i = 0; i < 3; i++) {
        g_assert_cmphex(qtest_readb(a.qts, a.mmio + M64_REG(M64_DAC_REGS) + 1),
                        ==, 0xa5);
    }
    /*
     * VCLK3: 2 * 29.50 MHz * FB / (PLL_REF_DIV 24h * 4) = 65 MHz gives
     * FB = 159 with post divider select 2 (RRG VCLK3_FB_DIV).
     */
    g_assert_cmphex(m64_rd(&a, M64_CLOCK_CNTL) & 3, ==, 3);
    g_assert_cmphex(m64_pll_rd(&a, 0x0a), ==, 159);
    g_assert_cmphex(m64_pll_rd(&a, 0x06) >> 6, ==, 2);

    /* A built-in resolution code (CH = 55h), 16 bpp, pitch 1024. */
    memset(&regs, 0, sizeof(regs));
    regs.ax = 0xa002;
    regs.cx = 0x5504;
    int10_call(a.qts, &regs, response, sizeof(response));
    g_assert_cmphex(regs.ax, ==, 0x0002);
    gen = m64_rd(&a, M64_CRTC_GEN_CNTL);
    g_assert_cmphex((gen >> 8) & 7, ==, M64_PIX_WIDTH_16BPP);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_H_TOTAL_DISP), ==, 0x007f00a7);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_V_TOTAL_DISP), ==, 0x02ff0325);

    /* An undefined depth code is an error (AH = 1). */
    memset(&regs, 0, sizeof(regs));
    regs.ax = 0xa002;
    regs.cx = 0x5507;
    int10_call(a.qts, &regs, response, sizeof(response));
    g_assert_cmphex(regs.ax, ==, 0x0102);

    /* A001, CL = 0: back to the VGA display. */
    memset(&regs, 0, sizeof(regs));
    regs.ax = 0xa001;
    int10_call(a.qts, &regs, response, sizeof(response));
    g_assert_cmphex(regs.ax, ==, 0x0001);
    g_assert_cmphex(m64_rd(&a, M64_CRTC_GEN_CNTL) & M64_CRTC_EXT_DISP_EN,
                    ==, 0);

    /* A standard mode set (bootvid's AX=0012) leaves the extended display. */
    memset(&regs, 0, sizeof(regs));
    regs.ax = 0xa001;
    regs.cx = 0x0001;
    int10_call(a.qts, &regs, response, sizeof(response));
    g_assert_cmphex(m64_rd(&a, M64_CRTC_GEN_CNTL) & M64_CRTC_EXT_DISP_EN,
                    ==, M64_CRTC_EXT_DISP_EN);
    memset(&regs, 0, sizeof(regs));
    regs.ax = 0x0012;
    int10_call(a.qts, &regs, response, sizeof(response));
    g_assert_cmphex(m64_rd(&a, M64_CRTC_GEN_CNTL) & M64_CRTC_EXT_DISP_EN,
                    ==, 0);

    mach64_dev_close(&a);
}

/*
 * CRTC_EXT_DISP_EN only selects the accelerator CRTC over the VGA one
 * (264VT/3D RAGE RRG, CRTC_GEN_CNTL), so the VGA registers keep what the
 * guest wrote.  The XFree86 4.1 MMIO-only driver never writes them and finds
 * the text mode again when the bit is cleared.
 */
static void test_mach64_ext_disp_keeps_vga(void)
{
    const uint32_t gen = M64_CRTC_EN | (M64_PIX_WIDTH_16BPP << 8);
    Mach64TestDev a;
    QTestState *qts;

    a.qts = qts = qtest_init("-machine zx1,vga=mach64 -m 256M -S");
    zx1_open_lmmio(qts);
    ia64_qpci_init_on_bus(&a.gbus, qts, IA64_MERCURY_BUS);
    a.dev = qpci_device_find(&a.gbus.bus,
                             QPCI_DEVFN(IA64_ZX1_PCIX_VGA_SLOT, 0));
    g_assert_nonnull(a.dev);
    a.mmio = qpci_config_readl(a.dev, PCI_BASE_ADDRESS_2) & 0xfffffff0;
    g_assert_cmphex(a.mmio, !=, 0);

    /* Mode 3: colour, CR0-7 unlocked, odd/even text at B8000, 80 columns. */
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3c2), 0x67);
    vga_index_wr(qts, 0x3d4, 0x11, 0x0e);
    vga_index_wr(qts, 0x3ce, 0x05, 0x10);
    vga_index_wr(qts, 0x3ce, 0x06, 0x0e);
    vga_index_wr(qts, 0x3d4, 0x01, 0x4f);
    vga_index_wr(qts, 0x3d4, 0x13, 0x28);

    m64_wr(&a, M64_CRTC_H_TOTAL_DISP, 0x007f00a7);
    m64_wr(&a, M64_CRTC_V_TOTAL_DISP, 0x02ff0325);
    m64_wr(&a, M64_CRTC_OFF_PITCH, (1024u / 8) << 22);
    m64_wr(&a, M64_CRTC_GEN_CNTL, gen | M64_CRTC_EXT_DISP_EN);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x01), ==, 0x4f);
    /* A write while the accelerator CRTC drives the display is kept. */
    vga_index_wr(qts, 0x3d4, 0x13, 0x50);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x13), ==, 0x50);

    m64_wr(&a, M64_CRTC_GEN_CNTL, gen);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x05), ==, 0x10);
    g_assert_cmphex(vga_index_rd(qts, 0x3ce, 0x06), ==, 0x0e);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x01), ==, 0x4f);
    g_assert_cmphex(vga_index_rd(qts, 0x3d4, 0x13), ==, 0x50);
    mach64_dev_close(&a);
}

typedef enum { EXT_ATI, EXT_MACH64, EXT_NV } ExtDisplay;

static void int10_screen(QTestState *qts, unsigned width, unsigned height,
                         bool white)
{
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-int10-ext-XXXXXX", NULL);
    g_autofree char *ppm = g_build_filename(tmpdir, "screen.ppm", NULL);
    uint8_t level = white ? 0xff : 0;

    qtest_qmp_assert_success(qts,
                             "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    test_assert_ppm_pixel(ppm, width, height, 7, 0, level, level, level);
    g_assert_cmpint(g_unlink(ppm), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
}

/* The display's own 1024x768 mode, as a native driver leaves it. */
static void int10_native_mode(QTestState *qts, uint64_t mmio, ExtDisplay kind)
{
    static const uint8_t nv[][2] = {
        { 0x1f, 0x57 }, { 0x11, 0x00 }, { 0x01, 0x7f }, { 0x07, 0x40 },
        { 0x12, 0xff }, { 0x13, 0x00 }, { 0x19, 0x40 }, { 0x28, 0x03 },
    };

    /* The attribute controller blanks the screen after a reset. */
    qtest_readb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3da));
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3c0), 0x20);

    switch (kind) {
    case EXT_ATI:
        qtest_writel(qts, mmio + ATI_CRTC_H_TOTAL_DISP, 0x007f00a7);
        qtest_writel(qts, mmio + ATI_CRTC_V_TOTAL_DISP, 0x02ff0325);
        qtest_writel(qts, mmio + ATI_CRTC_PITCH, 1024 / 8);
        qtest_writel(qts, mmio + ATI_CRTC_GEN_CNTL,
                     ATI_CRTC_EN | ATI_CRTC_PIX_WIDTH_16BPP |
                     ATI_CRTC_EXT_DISP_EN);
        break;
    case EXT_MACH64:
        qtest_writel(qts, mmio + 0x400 + M64_CRTC_H_TOTAL_DISP * 4,
                     0x007f00a7);
        qtest_writel(qts, mmio + 0x400 + M64_CRTC_V_TOTAL_DISP * 4,
                     0x02ff0325);
        qtest_writel(qts, mmio + 0x400 + M64_CRTC_OFF_PITCH * 4,
                     (1024u / 8) << 22);
        qtest_writel(qts, mmio + 0x400 + M64_CRTC_GEN_CNTL * 4,
                     M64_CRTC_EN | (M64_PIX_WIDTH_16BPP << 8) |
                     M64_CRTC_EXT_DISP_EN);
        break;
    case EXT_NV:
        for (size_t i = 0; i < G_N_ELEMENTS(nv); i++) {
            vga_index_wr(qts, 0x3d4, nv[i][0], nv[i][1]);
        }
        break;
    }
}

/*
 * A mode set through the video BIOS takes the display back from the native
 * driver.  Windows 2600 draws its last screen and its bugcheck screen after
 * INT 10h AX=0012h (WXPSP1/NT/base/boot/bootvid/bootvid.c:236-246).
 */
typedef struct {
    const char *vga;
    ExtDisplay kind;
    bool zx1;
} Int10Card;

static void test_int10_leaves_native_mode(gconstpointer data)
{
    const Int10Card *card = data;
    g_autofree char *args = g_strdup_printf("-machine vga=%s", card->vga);
    QTestState *qts = card->zx1 ? ia64_vpc_start_zx1(args)
                                : ia64_vpc_start(args);
    uint8_t bar = card->kind == EXT_NV ? PCI_BASE_ADDRESS_0
                                       : PCI_BASE_ADDRESS_2;
    TestInt10Registers regs;
    uint8_t response[2];
    uint64_t mmio;

    if (card->zx1) {
        zx1_open_lmmio(qts);
    }
    mmio = ia64_cfg_readl(qts, card->zx1 ? IA64_MERCURY_BUS
                                         : IA64_460GX_GXB_BUS,
                          card->zx1 ? IA64_ZX1_PCIX_VGA_SLOT : ATI_SLOT,
                          0, bar) & PCI_BASE_ADDRESS_MEM_MASK;
    int10_native_mode(qts, mmio, card->kind);
    int10_screen(qts, 1024, 768, false);
    regs = (TestInt10Registers) { .ax = 0x0012 };
    int10_call(qts, &regs, response, sizeof(response));
    qtest_writeb(qts, IA64_VGA_LEGACY_BASE, 0xff);
    int10_screen(qts, 640, 480, true);

    int10_native_mode(qts, mmio, card->kind);
    regs = (TestInt10Registers) { .ax = 0x4f02, .bx = 0x4143 };
    int10_call(qts, &regs, response, sizeof(response));
    g_assert_cmphex(regs.ax, ==, 0x004f);
    int10_screen(qts, 800, 600, false);
    qtest_quit(qts);
}

/*
 * The X.Org radeon driver tiles the screen of the RV100 at 8 bpp too; the
 * pixels are then palette indices.
 */
static void test_rv100_tiled_palette(void)
{
    static const struct {
        unsigned x, y;
        uint32_t address;
        uint8_t index;
        uint32_t rgb;
    } points[] = {
        { 130, 10, 0x802, 0x21, 0x123456 },
        { 70, 5, 0x446, 0xfe, 0xfedcba },
    };
    g_autofree char *tmpdir = g_dir_make_tmp("ia64-rv100-XXXXXX", NULL);
    g_autofree char *ppm = g_build_filename(tmpdir, "tiled.ppm", NULL);
    QTestState *qts = ia64_vpc_start_zx1("-machine vga=rv100");
    uint64_t mmio, fb;

    zx1_open_lmmio(qts);
    mmio = ia64_cfg_readl(qts, IA64_MERCURY_BUS, IA64_ZX1_PCIX_VGA_SLOT, 0,
                          PCI_BASE_ADDRESS_2) & PCI_BASE_ADDRESS_MEM_MASK;
    fb = ia64_cfg_readl(qts, IA64_MERCURY_BUS, IA64_ZX1_PCIX_VGA_SLOT, 0,
                        PCI_BASE_ADDRESS_0) & PCI_BASE_ADDRESS_MEM_MASK;

    qtest_readb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3da));
    qtest_writeb(qts, IA64_LEGACY_IO_BASE + ia64_sparse_io_offset(0x3c0), 0x20);
    qtest_writel(qts, mmio + ATI_DAC_CNTL, ATI_DAC_8BIT_EN);
    qtest_memset(qts, fb, 0, 0x2000);
    for (size_t i = 0; i < G_N_ELEMENTS(points); i++) {
        qtest_writeb(qts, fb + points[i].address, points[i].index);
        qtest_writeb(qts, mmio + ATI_PALETTE_INDEX, points[i].index);
        qtest_writel(qts, mmio + ATI_PALETTE_DATA, points[i].rgb);
    }
    qtest_writel(qts, mmio + ATI_CRTC_H_TOTAL_DISP, ((256 / 8 - 1) << 16) | 40);
    qtest_writel(qts, mmio + ATI_CRTC_V_TOTAL_DISP, (31 << 16) | 40);
    qtest_writel(qts, mmio + ATI_CRTC_PITCH, 256 / 8);
    qtest_writel(qts, mmio + ATI_CRTC_OFFSET_CNTL, ATI_CRTC_TILE_EN);
    qtest_writel(qts, mmio + ATI_CRTC_GEN_CNTL,
                 ATI_CRTC_EN | ATI_CRTC_PIX_WIDTH_8BPP | ATI_CRTC_EXT_DISP_EN);

    qtest_qmp_assert_success(qts,
                             "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    for (size_t i = 0; i < G_N_ELEMENTS(points); i++) {
        test_assert_ppm_pixel(ppm, 256, 32, points[i].x, points[i].y,
                              points[i].rgb >> 16, points[i].rgb >> 8,
                              points[i].rgb);
    }
    g_assert_cmpint(g_unlink(ppm), ==, 0);
    g_assert_cmpint(g_rmdir(tmpdir), ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    static const Int10Card int10_card[] = {
        { "rage128", EXT_ATI }, { "rage128gl", EXT_ATI },
        { "rv100", EXT_ATI, true }, { "mach64", EXT_MACH64 },
        { "nv15gl", EXT_NV },
    };
    unsigned cpus;

    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/ia64-vpc/acpi-pm-mmio", test_acpi_pm_mmio);
    qtest_add_func("/ia64-vpc/acpi-pdh-gpe", test_acpi_pdh_gpe);
    qtest_add_func("/ia64-vpc/acpi-pm-timer-ext", test_acpi_pm_timer_ext);
    qtest_add_func("/ia64-vpc/vga/int10-rom", test_int10_rom);
    qtest_add_func("/ia64-vpc/vga/int10-rom-gl", test_int10_rom_gl);
    qtest_add_func("/ia64-vpc/vga/int10-vbe", test_int10_vbe);
    qtest_add_func("/ia64-vpc/vga/int10-vbe-std", test_int10_vbe_std);
    qtest_add_func("/ia64-vpc/vga/int10-legacy", test_int10_legacy);
    for (size_t i = 0; i < G_N_ELEMENTS(int10_card); i++) {
        g_autofree char *name =
            g_strdup_printf("/ia64-vpc/vga/int10-leaves-native-mode/%s",
                            int10_card[i].vga);

        qtest_add_data_func(name, &int10_card[i],
                            test_int10_leaves_native_mode);
    }
    qtest_add_func("/ia64-vpc/ati/rv100-tiled-palette",
                   test_rv100_tiled_palette);
    qtest_add_func("/ia64-vpc/vga/int10-legacy-std",
                   test_int10_legacy_std);
    qtest_add_func("/ia64-vpc/ram/high-remap-above-4g", test_ram_high_remap);
    qtest_add_func("/ia64-vpc/ram/map-zx1", test_ram_map_zx1);
    qtest_add_func("/ia64-vpc/nvram/defaults", test_nvram_defaults);
    qtest_add_func("/ia64-vpc/lba/agp-capability", test_lba_agp_capability);
    qtest_add_func("/ia64-vpc/lba/rope-window", test_lba_rope_window);
    qtest_add_func("/ia64-vpc/pdh/store-persists", test_pdh_store_persists);
    qtest_add_func("/ia64-vpc/acpi/longspeak-s5-power-off",
                   test_longspeak_s5_power_off);
    qtest_add_func("/ia64-vpc/flash/sdv-part", test_flash_part_sdv);
    qtest_add_func("/ia64-vpc/flash/sdv-registers", test_flash_registers_sdv);
    qtest_add_func("/ia64-vpc/flash/longspeak-part", test_flash_part_longspeak);
    qtest_add_func("/ia64-vpc/sba/ioc-identity", test_sba_ioc_identity);
    qtest_add_func("/ia64-vpc/sba/tristated-processors",
                   test_sba_tristated_processors);
    qtest_add_func("/ia64-vpc/sba/mio-registers", test_sba_mio_registers);
    qtest_add_func("/ia64-vpc/pdh/longspeak-map", test_pdh_longspeak_map);
    qtest_add_func("/ia64-vpc/pdh/unimp-logged-once",
                   test_pdh_unimp_logged_once);
    qtest_add_func("/ia64-vpc/pdh/bmc", test_pdh_bmc);
    qtest_add_func("/ia64-vpc/pdh/bmc-ports", test_pdh_bmc_ports);
    qtest_add_func("/ia64-vpc/pdh/bmc-identity", test_pdh_bmc_identity);
    qtest_add_func("/ia64-vpc/pdh/bmc-shared", test_pdh_bmc_shared);
    qtest_add_func("/ia64-vpc/pdh/bmc-kcs-restart", test_pdh_bmc_kcs_restart);
    qtest_add_func("/ia64-vpc/pdh/bmc-watchdog", test_pdh_bmc_watchdog);
    qtest_add_func("/ia64-vpc/pdh/bmc-sdr", test_pdh_bmc_sdr);
    qtest_add_func("/ia64-vpc/pdh/bmc-sel", test_pdh_bmc_sel);
    qtest_add_func("/ia64-vpc/pdh/bmc-sel-reservation",
                   test_pdh_bmc_sel_reservation);
    qtest_add_func("/ia64-vpc/pdh/bmc-fpl", test_pdh_bmc_fpl);
    qtest_add_func("/ia64-vpc/pdh/bmc-system", test_pdh_bmc_system);
    qtest_add_func("/ia64-vpc/pdh/bmc-tokens", test_pdh_bmc_tokens);
    qtest_add_func("/ia64-vpc/pdh/bmc-token-checksum",
                   test_pdh_bmc_token_checksum);
    qtest_add_func("/ia64-vpc/pdh/bmc-tokens-persist",
                   test_pdh_bmc_tokens_persist);
    qtest_add_func("/ia64-vpc/pdh/bmc-logs-persist",
                   test_pdh_bmc_logs_persist);
    qtest_add_func("/ia64-vpc/pdh/store-migrates", test_pdh_store_migrates);
    qtest_add_func("/ia64-vpc/pdh/clock", test_pdh_clock);
    qtest_add_func("/ia64-vpc/pdh/clock-control", test_pdh_clock_control);
    qtest_add_func("/ia64-vpc/pdh/dimm-spd", test_pdh_dimm_spd);
    qtest_add_func("/ia64-vpc/pdh/product-area", test_pdh_product_area);
    qtest_add_func("/ia64-vpc/pdh/board-fru-layout",
                   test_pdh_board_fru_layout);
    qtest_add_func("/ia64-vpc/pdh/system-uuid", test_pdh_system_uuid);
    qtest_add_func("/ia64-vpc/pdh/bmc-watchdog-reset",
                   test_pdh_bmc_watchdog_reset);
    qtest_add_func("/ia64-vpc/pdh/io-backplane-fru",
                   test_pdh_io_backplane_fru);
    qtest_add_func("/ia64-vpc/zx1/backplane-pcix", test_zx1_backplane_pcix);
    qtest_add_func("/ia64-vpc/zx1/backplane-refusals",
                   test_zx1_backplane_refusals);
    qtest_add_func("/ia64-vpc/zx1/backplane-agp-seats",
                   test_zx1_backplane_agp_seats);
    qtest_add_func("/ia64-vpc/mercury/config-dispatch",
                   test_mercury_config_dispatch);
    qtest_add_func("/ia64-vpc/ahci/off", test_ahci_off);
    qtest_add_func("/ia64-vpc/ahci/off-default", test_ahci_off_default);
    qtest_add_func("/ia64-vpc/ahci/on", test_ahci_on);
    qtest_add_func("/ia64-vpc/cpu/geographic-ids", test_cpu_geographic_ids);
    qtest_add_func("/ia64-vpc/cpu/io-block-window", test_io_block_window);
    qtest_add_func("/ia64-vpc/cpu/merced", test_cpu_merced);
    qtest_add_func("/ia64-vpc/cpu/itanium-alias", test_cpu_itanium_alias);
    qtest_add_func("/ia64-vpc/nvram/defaults-options",
                   test_nvram_defaults_options);
    for (cpus = 1; cpus <= 8; cpus++) {
        g_autofree char *path =
            g_strdup_printf("/ia64-vpc/smp/topology/%u", cpus);

        qtest_add_data_func(path, GUINT_TO_POINTER(cpus), test_smp_topology);
    }
    qtest_add_func("/ia64-vpc/smp/explicit-topology",
                   test_smp_explicit_topology);
    {
        unsigned i;

        for (i = 0; i < G_N_ELEMENTS(smp_multicore_topologies); i++) {
            const TestSmpMulticoreTopology *topology =
                &smp_multicore_topologies[i];
            g_autofree char *path = g_strdup_printf(
                "/ia64-vpc/smp/multicore/%s", topology->name);

            qtest_add_data_func(path, topology,
                                test_smp_multicore_topology);
        }
    }
    qtest_add_func("/ia64-vpc/smp/reject-full-alat",
                   test_smp_rejects_full_alat);
    qtest_add_func("/ia64-vpc/input/default-per-machine",
                   test_default_input_per_machine);
    qtest_add_func("/ia64-vpc/input/default-usb",
                   test_default_usb_input);
    qtest_add_func("/ia64-vpc/rtc/aligned-read", test_rtc_aligned_read);
    qtest_add_func("/ia64-vpc/nvram/commit-and-restart",
                   test_nvram_commit_and_restart);
    qtest_add_func("/ia64-vpc/nvram/refuses-mismatched-file",
                   test_nvram_refuses_mismatched_file);
    qtest_add_func("/ia64-vpc/pci/default-layout", test_pci_default_layout);
    qtest_add_func("/ia64-vpc/pci/explicit-cmd646-slot0",
                   test_pci_explicit_cmd646_slot0);
    qtest_add_func("/ia64-vpc/pci/ide-on-seat", test_ide_on_seat);
    qtest_add_func("/ia64-vpc/zx1/empty-optical-sense",
                   test_zx1_empty_optical_sense);
    qtest_add_func("/ia64-vpc/zx1/ide-srst-selects-device0",
                   test_zx1_ide_srst_selects_device0);
    qtest_add_func("/ia64-vpc/zx1/ide-mrdmode-ack", test_zx1_ide_mrdmode_ack);
    qtest_add_func("/ia64-vpc/zx1/atapi-interrupt-after-bm-arm",
                   test_zx1_atapi_interrupt_after_bm_arm);
    qtest_add_func("/ia64-vpc/zx1/atapi-mode-select-dma",
                   test_zx1_atapi_mode_select_dma);
    qtest_add_func("/ia64-vpc/zx1/atapi-zero-byte-count-limit",
                   test_zx1_atapi_zero_byte_count_limit);
    qtest_add_func("/ia64-vpc/zx1/cmd649-registers",
                   test_zx1_cmd649_registers);
    qtest_add_func("/ia64-vpc/pci/460gx-reset-state",
                   test_460gx_pci_reset_state);
    qtest_add_func("/ia64-vpc/pci/zx1-interrupt-line-reset",
                   test_zx1_interrupt_line_reset);
    qtest_add_func("/ia64-vpc/network/resources", test_e1000_resources);
    qtest_add_func("/ia64-vpc/network/intx-route",
                   test_e1000_intx_route);
    qtest_add_func("/ia64-vpc/network/e1000-capabilities",
                   test_e1000_capabilities);
    qtest_add_func("/ia64-vpc/network/e1000-msi", test_e1000_msi);
    qtest_add_func("/ia64-vpc/network/e1000-82543gc-phy",
                   test_e1000_82543gc_phy);
    qtest_add_func("/ia64-vpc/network/e1000-mdic", test_e1000_mdic);
    qtest_add_func("/ia64-vpc/network/e1000-msi-intx", test_e1000_msi_intx);
    qtest_add_func("/ia64-vpc/network/packet-transfer",
                   test_e1000_packet_transfer);
    qtest_add_func("/ia64-vpc/e100/csr-map", test_e100_csr_map);
    qtest_add_func("/ia64-vpc/e100/packet-transfer",
                   test_e100_packet_transfer);
    qtest_add_func("/ia64-vpc/e100/receive-status",
                   test_e100_receive_status);
    qtest_add_func("/ia64-vpc/e100/flexible-rfa", test_e100_flexible_rfa);
    qtest_add_func("/ia64-vpc/e100/flexible-rfa-no-rbds",
                   test_e100_flexible_rfa_no_rbds);
    qtest_add_func("/ia64-vpc/e100/flexible-rfa-rbd-resume",
                   test_e100_flexible_rfa_rbd_resume);
    qtest_add_func("/ia64-vpc/e100/ru-states", test_e100_ru_states);
    qtest_add_func("/ia64-vpc/e100/individual-address",
                   test_e100_individual_address);
    qtest_add_func("/ia64-vpc/e100/transmit-modes", test_e100_transmit_modes);
    qtest_add_func("/ia64-vpc/e100/receive-filter", test_e100_receive_filter);
    qtest_add_func("/ia64-vpc/e100/scb", test_e100_scb);
    qtest_add_func("/ia64-vpc/e100/flexible-rfa-ends",
                   test_e100_flexible_rfa_ends);
    qtest_add_func("/ia64-vpc/e100/receive-fifo", test_e100_receive_fifo);
    qtest_add_func("/ia64-vpc/e100/early-receive", test_e100_early_receive);
    qtest_add_func("/ia64-vpc/e100/dump", test_e100_dump);
    qtest_add_func("/ia64-vpc/e100/flow-control", test_e100_flow_control);
    qtest_add_func("/ia64-vpc/e100/cna-delay", test_e100_cna_delay);
    qtest_add_func("/ia64-vpc/e100/power-management",
                   test_e100_power_management);
    qtest_add_func("/ia64-vpc/e100/ipcb-ip-checksum",
                   test_e100_ipcb_ip_checksum);
    qtest_add_func("/ia64-vpc/lsi/async-nodata-command",
                   test_lsi_async_nodata_command);
    qtest_add_func("/ia64-vpc/lsi/dbms-no-leak",
                   test_lsi_dbms_no_leak);
    qtest_add_func("/ia64-vpc/lsi/memory-move-mmws",
                   test_lsi_memory_move_mmws);
    qtest_add_func("/ia64-vpc/lsi/phase-mismatch", test_lsi_phase_mismatch);
    qtest_add_func("/ia64-vpc/lsi/illegal-instructions",
                   test_lsi_illegal_instructions);
    qtest_add_func("/ia64-vpc/lsi/registers", test_lsi_registers);
    qtest_add_func("/ia64-vpc/lsi/interrupts", test_lsi_interrupts);
    qtest_add_func("/ia64-vpc/lsi/timers", test_lsi_timers);
    qtest_add_func("/ia64-vpc/lsi/timer-test-mode", test_lsi_timer_test_mode);
    qtest_add_func("/ia64-vpc/lsi/selection", test_lsi_selection);
    qtest_add_func("/ia64-vpc/lsi/read-cd", test_scsi_read_cd);
    qtest_add_func("/ia64-vpc/lsi/cd-error-page", test_scsi_cd_error_page);
    qtest_add_func("/ia64-vpc/lsi/stacked-interrupts",
                   test_lsi_stacked_interrupts);
    qtest_add_func("/ia64-vpc/lsi/savevm", test_lsi_savevm);
    qtest_add_func("/ia64-vpc/lsi/savevm-command", test_lsi_savevm_command);
    qtest_add_func("/ia64-vpc/lsi/abort-and-reset", test_lsi_abort_and_reset);
    qtest_add_func("/ia64-vpc/lsi/select-busy", test_lsi_select_busy);
    qtest_add_func("/ia64-vpc/lsi/messages", test_lsi_messages);
    qtest_add_func("/ia64-vpc/lsi/disconnected-error",
                   test_lsi_disconnected_error);
    qtest_add_func("/ia64-vpc/lsi/queue-tags", test_lsi_queue_tags);
    qtest_add_func("/ia64-vpc/lsi/disconnect-privilege",
                   test_lsi_disconnect_privilege);
    qtest_add_func("/ia64-vpc/lsi/queue-full", test_lsi_queue_full);
    qtest_add_func("/ia64-vpc/lsi/overlapped-commands",
                   test_lsi_overlapped_commands);
    qtest_add_func("/ia64-vpc/lsi/reset-in-script", test_lsi_reset_in_script);
    qtest_add_func("/ia64-vpc/iosapic/level-remote-irr",
                   test_iosapic_level_remote_irr);
    qtest_add_func("/ia64-vpc/iosapic/lowest-priority",
                   test_iosapic_lowest_priority);
    qtest_add_func("/ia64-vpc/iosapic/pid-register-face",
                   test_iosapic_pid_register_face);
    qtest_add_func("/ia64-vpc/iosapic/ioa-register-face",
                   test_iosapic_ioa_register_face);
    qtest_add_func("/ia64-vpc/iosapic/rope1-pdh-inputs",
                   test_iosapic_rope1_pdh_inputs);
    qtest_add_func("/ia64-vpc/iosapic/ioa-software-interrupt",
                   test_iosapic_ioa_software_interrupt);
    qtest_add_func("/ia64-vpc/iosapic/edge-rte-write-not-a-request",
                   test_iosapic_edge_rte_write_is_not_a_request);
    qtest_add_func("/ia64-vpc/sparse-io/openbus", test_openbus_io_port);
    qtest_add_func("/ia64-vpc/sparse-io/pm-register",
                   test_sparse_io_pm_register);
    qtest_add_func("/ia64-vpc/savevm/platform-state",
                   test_savevm_restores_platform_state);
    qtest_add_func("/ia64-vpc/savevm/460gx",
                   test_savevm_460gx_restores_ram);
    qtest_add_func("/ia64-vpc/agp/gxb", test_agp_gxb);
    qtest_add_func("/ia64-vpc/realfw/flash-window", test_realfw_flash_window);
    qtest_add_func("/ia64-vpc/realfw/ifb-acpi-block",
                   test_realfw_ifb_acpi_block);
    qtest_add_func("/ia64-vpc/agp/off", test_agp_off);
    qtest_add_func("/ia64-vpc/agp/sram-alias", test_agp_sram_alias);
    qtest_add_func("/ia64-vpc/ati/config-ids", test_ati_config_ids);
    qtest_add_func("/ia64-vpc/ati/pro-agp-capability",
                   test_ati_pro_agp_capability);
    qtest_add_func("/ia64-vpc/ati/gl-capabilities", test_ati_gl_capabilities);
    qtest_add_func("/ia64-vpc/ati/gl-pci", test_ati_gl_pci);
    qtest_add_func("/ia64-vpc/ati/gl-rom-bar-tables",
                   test_ati_gl_rom_bar_tables);
    qtest_add_func("/ia64-vpc/ati/pll-regfile", test_ati_pll_regfile);
    qtest_add_func("/ia64-vpc/ati/dac-load-sense", test_ati_dac_load_sense);
    qtest_add_func("/ia64-vpc/ati/mm-index-indirect",
                   test_ati_mm_index_indirect);
    qtest_add_func("/ia64-vpc/ati/gui-scratch", test_ati_gui_scratch);
    qtest_add_func("/ia64-vpc/ati/rom-bar-tables", test_ati_rom_bar_tables);
    qtest_add_func("/ia64-vpc/ati/2d-solid-fill", test_ati_2d_solid_fill);
    qtest_add_func("/ia64-vpc/ati/2d-fill-24bpp", test_ati_2d_fill_24bpp);
    qtest_add_func("/ia64-vpc/ati/gradient-32bpp", test_ati_gradient_32bpp);
    qtest_add_func("/ia64-vpc/ati/gradient-24bpp", test_ati_gradient_24bpp);
    qtest_add_func("/ia64-vpc/ati/gradient-past-vram",
                   test_ati_gradient_past_vram);
    qtest_add_func("/ia64-vpc/ati/pattern-brush", test_ati_pattern_brush);
    qtest_add_func("/ia64-vpc/ati/black-white", test_ati_black_white);
    qtest_add_func("/ia64-vpc/ati/rop-src-dst", test_ati_rop_src_dst);
    qtest_add_func("/ia64-vpc/ati/overlap-copy", test_ati_overlap_copy);
    qtest_add_func("/ia64-vpc/ati/sext14-coord", test_ati_sext14_coord);
    qtest_add_func("/ia64-vpc/ati/clr-cmp-clear", test_ati_clr_cmp_clear);
    qtest_add_func("/ia64-vpc/ati/cce-indirect-buffer",
                   test_ati_cce_indirect_buffer);
    qtest_add_func("/ia64-vpc/ati/scale-offset-past-vram",
                   test_ati_scale_offset_past_vram);
    qtest_add_func("/ia64-vpc/ati/scissor-24bpp", test_ati_scissor_24bpp);
    qtest_add_func("/ia64-vpc/nv15gl/2d-points", test_nv15_2d_points);
    qtest_add_func("/ia64-vpc/ati/scale-start-blend",
                   test_ati_scale_start_blend);
    qtest_add_func("/ia64-vpc/ati/ext-disp-keeps-vga",
                   test_ati_ext_disp_keeps_vga);
    qtest_add_func("/ia64-vpc/ati/ext-disp-vga-savevm",
                   test_ati_ext_disp_vga_savevm);
    qtest_add_func("/ia64-vpc/agp/gart-dma", test_agp_gart_dma);
    qtest_add_func("/ia64-vpc/agp/gart-dma-moved", test_agp_gart_dma_moved);
    qtest_add_func("/ia64-vpc/mach64/ids", test_mach64_ids);
    qtest_add_func("/ia64-vpc/mach64/vblank-bit2", test_mach64_vblank_bit2);
    qtest_add_func("/ia64-vpc/mach64/int-ack", test_mach64_int_ack);
    qtest_add_func("/ia64-vpc/mach64/overlay-rgb", test_mach64_overlay_rgb);
    qtest_add_func("/ia64-vpc/mach64/overlay-yuv", test_mach64_overlay_yuv);
    qtest_add_func("/ia64-vpc/mach64/wide-crtc", test_mach64_wide_crtc);
    qtest_add_func("/ia64-vpc/mach64/2d-solid-fill",
                   test_mach64_2d_solid_fill);
    qtest_add_func("/ia64-vpc/mach64/negative-x", test_mach64_negative_x);
    qtest_add_func("/ia64-vpc/mach64/before-vram", test_mach64_before_vram);
    qtest_add_func("/ia64-vpc/mach64/host-byte-align",
                   test_mach64_host_byte_align);
    qtest_add_func("/ia64-vpc/mach64/tile-side-effect",
                   test_mach64_tile_side_effect);
    qtest_add_func("/ia64-vpc/mach64/packed-24bpp",
                   test_mach64_packed_24bpp);
    qtest_add_func("/ia64-vpc/mach64/colour-reg-write",
                   test_mach64_colour_reg_write);
    qtest_add_func("/ia64-vpc/mach64/dst-width-launch",
                   test_mach64_dst_width_launch);
    qtest_add_func("/ia64-vpc/mach64/pattern-source",
                   test_mach64_pattern_source);
    qtest_add_func("/ia64-vpc/mach64/mono-pattern", test_mach64_mono_pattern);
    qtest_add_func("/ia64-vpc/mach64/sge-scissor", test_mach64_sge_scissor);
    qtest_add_func("/ia64-vpc/mach64/colour-compare",
                   test_mach64_colour_compare);
    qtest_add_func("/ia64-vpc/mach64/front-scaler",
                   test_mach64_front_scaler);
    qtest_add_func("/ia64-vpc/mach64/linear-aperture",
                   test_mach64_linear_aperture);
    qtest_add_func("/ia64-vpc/mach64/vga-paged-aperture",
                   test_mach64_vga_paged_aperture);
    qtest_add_func("/ia64-vpc/mach64/ddc-edid", test_mach64_ddc_edid);
    qtest_add_func("/ia64-vpc/mach64/int10-query", test_mach64_int10_query);
    qtest_add_func("/ia64-vpc/mach64/int10-load-set",
                   test_mach64_int10_load_set);
    qtest_add_func("/ia64-vpc/mach64/ext-disp-keeps-vga",
                   test_mach64_ext_disp_keeps_vga);
    qtest_add_func("/ia64-vpc/eepro100/csr-windows",
                   test_eepro100_csr_windows);
    qtest_add_func("/ia64-vpc/zx1/root-window-containment",
                   test_zx1_root_window_containment);
    qtest_add_func("/ia64-vpc/zx1/mpt-seat", test_zx1_mpt_seat);
    qtest_add_func("/ia64-vpc/zx1/mio-io-routing", test_zx1_mio_io_routing);
    qtest_add_func("/ia64-vpc/zx1/ioa-intx-routing",
                   test_zx1_ioa_intx_routing);
    qtest_add_func("/ia64-vpc/zx1/mpt-msi", test_zx1_mpt_msi);
    qtest_add_func("/ia64-vpc/zx1/bus0-population",
                   test_zx1_bus0_population);
    qtest_add_func("/ia64-vpc/zx1/nec-ohci-identity",
                   test_zx1_nec_ohci_identity);
    qtest_add_func("/ia64-vpc/eepro100/board-eeprom",
                   test_eepro100_board_eeprom);
    qtest_add_func("/ia64-vpc/eepro100/board-identity",
                   test_eepro100_board_identity);
    qtest_add_func("/ia64-vpc/eepro100/eeprom-map",
                   test_eepro100_eeprom_map);
    qtest_add_func("/ia64-vpc/pci/460gx-no-chipset-bus",
                   test_460gx_no_chipset_bus);
    qtest_add_func("/ia64-vpc/pci/460gx-platform-identities",
                   test_460gx_platform_identities);
    qtest_add_func("/ia64-vpc/pci/460gx-hotplug-controller",
                   test_460gx_hotplug_controller);
    qtest_add_func("/ia64-vpc/pci/pci22-config-headers",
                   test_pci22_config_headers);
    qtest_add_func("/ia64-vpc/pci/decode-enables", test_pci_decode_enables);
    qtest_add_func("/ia64-vpc/pci/460gx-config-ports", test_460gx_config_ports);
    qtest_add_func("/ia64-vpc/pci/460gx-agp-aperture",
                   test_460gx_agp_aperture);
    qtest_add_func("/ia64-vpc/isa/460gx-superio", test_460gx_superio);
    qtest_add_func("/ia64-vpc/isa/460gx-superio-irq",
                   test_460gx_superio_irq);
    qtest_add_func("/ia64-vpc/isa/460gx-uart-receive-speed",
                   test_460gx_uart_receive_speed);
    qtest_add_func("/ia64-vpc/isa/460gx-kbd-set3-key-types",
                   test_460gx_kbd_set3_key_types);
    qtest_add_func("/ia64-vpc/isa/460gx-kbd-controller",
                   test_460gx_kbd_controller);
    qtest_add_func("/ia64-vpc/isa/460gx-kbd-shift-codes",
                   test_460gx_kbd_shift_codes);
    qtest_add_func("/ia64-vpc/isa/460gx-kbd-set3-keys",
                   test_460gx_kbd_set3_keys);
    qtest_add_func("/ia64-vpc/isa/460gx-kbd-reset",
                   test_460gx_kbd_reset);
    qtest_add_func("/ia64-vpc/isa/460gx-kbd-password",
                   test_460gx_kbd_password);
    qtest_add_func("/ia64-vpc/isa/460gx-kbd-commands",
                   test_460gx_kbd_commands);
    qtest_add_func("/ia64-vpc/pci/460gx-sac-indexed-file",
                   test_460gx_sac_indexed_file);
    qtest_add_func("/ia64-vpc/pci/460gx-sac-aperture", test_460gx_sac_aperture);
    qtest_add_func("/ia64-vpc/pci/460gx-pcis-moves-dram-gap",
                   test_460gx_pcis_moves_dram_gap);
    qtest_add_func("/ia64-vpc/pci/460gx-spd-follows-ram-size",
                   test_460gx_spd_follows_ram_size);
    qtest_add_func("/ia64-vpc/pci/460gx-pcis-window", test_460gx_pcis_window);
    qtest_add_func("/ia64-vpc/pci/460gx-smbus-polled-no-irq",
                   test_460gx_smbus_polled_no_irq);
    qtest_add_func("/ia64-vpc/pci/460gx-smbus-hwmon", test_460gx_smbus_hwmon);
    qtest_add_func("/ia64-vpc/pci/460gx-processor-rom",
                   test_460gx_processor_rom);
    qtest_add_func("/ia64-vpc/nvram/rtc-battery", test_nvram_rtc_battery);
    qtest_add_func("/ia64-vpc/nvram/migrates", test_nvram_migrates);
    qtest_add_func("/ia64-vpc/pci/460gx-south-bridge-gpio",
                   test_460gx_south_bridge_gpio);
    qtest_add_func("/ia64-vpc/pci/460gx-south-bridge-rtc-banks",
                   test_460gx_south_bridge_rtc_banks);
    qtest_add_func("/ia64-vpc/pci/460gx-rtc-writes-keep-divider-phase",
                   test_460gx_rtc_writes_keep_divider_phase);
    qtest_add_func("/ia64-vpc/pci/460gx-south-bridge-timer",
                   test_460gx_south_bridge_timer);
    qtest_add_func("/ia64-vpc/pci/460gx-south-bridge-pic",
                   test_460gx_south_bridge_pic);
    qtest_add_func("/ia64-vpc/pci/460gx-pit-ticks-survive",
                   test_460gx_pit_ticks_survive);
    qtest_add_func("/ia64-vpc/pci/460gx-south-bridge-pm",
                   test_460gx_south_bridge_pm);
    qtest_add_func("/ia64-vpc/pci/460gx-cf9-reset", test_460gx_cf9_reset);
    qtest_add_func("/ia64-vpc/pci/460gx-pic-ltim-disabled",
                   test_460gx_pic_ltim_disabled);
    qtest_add_func("/ia64-vpc/pci/unclaimed-memory", test_unclaimed_memory);
    qtest_add_func("/ia64-vpc/pci/460gx-south-bridge-config",
                   test_460gx_south_bridge_config);
    qtest_add_func("/ia64-vpc/pci/460gx-error-registers",
                   test_460gx_error_registers);
    qtest_add_func("/ia64-vpc/pci/460gx-smbus-host-interface",
                   test_460gx_smbus_host_interface);
    qtest_add_func("/ia64-vpc/pci/460gx-rtc-flags", test_460gx_rtc_flags);
    qtest_add_func("/ia64-vpc/pci/460gx-pic-special-mask-eoi",
                   test_460gx_pic_special_mask_eoi);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-legacy-irq",
                   test_460gx_uhci_legacy_irq);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-ioc", test_460gx_uhci_ioc);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-smi", test_460gx_uhci_smi);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-error-counter",
                   test_460gx_uhci_error_counter);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-fatal-errors",
                   test_460gx_uhci_fatal_errors);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-transfers",
                   test_460gx_uhci_transfers);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-resets",
                   test_460gx_uhci_resets);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-port-states",
                   test_460gx_uhci_port_states);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-registers",
                   test_460gx_uhci_registers);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-stop", test_460gx_uhci_stop);
    qtest_add_func("/ia64-vpc/pci/460gx-ide-decode-enable",
                   test_460gx_ide_decode_enable);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-portsc-reserved",
                   test_460gx_uhci_portsc_reserved);
    qtest_add_func("/ia64-vpc/pci/460gx-uhci-reset-keeps-pci-config",
                   test_460gx_uhci_reset_keeps_pci_config);
    qtest_add_func("/ia64-vpc/pci/460gx-pit-mode2-out-level",
                   test_460gx_pit_mode2_out_level);
    qtest_add_func("/ia64-vpc/pci/460gx-pic-edge-withdrawal",
                   test_460gx_pic_edge_withdrawal);
    qtest_add_func("/ia64-vpc/pci/460gx-ide-srst-no-interrupt",
                   test_460gx_ide_srst_no_interrupt);
    qtest_add_func("/ia64-vpc/pci/460gx-ide-irq-after-bsy",
                   test_460gx_ide_irq_after_bsy);
    qtest_add_func("/ia64-vpc/pci/460gx-atapi-replies",
                   test_460gx_atapi_replies);
    qtest_add_func("/ia64-vpc/pci/460gx-bmide-access-width",
                   test_460gx_bmide_access_width);
    qtest_add_func("/ia64-vpc/pci/460gx-atapi-resets",
                   test_460gx_atapi_resets);
    qtest_add_func("/ia64-vpc/pci/460gx-atapi-commands",
                   test_460gx_atapi_commands);
    qtest_add_func("/ia64-vpc/pci/460gx-atapi-read-cd",
                   test_460gx_atapi_read_cd);
    qtest_add_func("/ia64-vpc/pci/460gx-atapi-packet-drq",
                   test_460gx_atapi_packet_drq);
    qtest_add_func("/ia64-vpc/pci/460gx-root-window-containment",
                   test_460gx_root_window_containment);
    qtest_add_func("/ia64-vpc/pci/scsi-addon-resources",
                   test_scsi_addon_resources);
    qtest_add_func("/ia64-vpc/pci/460gx-expander-roots",
                   test_460gx_expander_roots);
    qtest_add_func("/ia64-vpc/iosapic/version-per-machine",
                   test_iosapic_version_per_machine);
    qtest_add_func("/ia64-vpc/realfw/chipset-identity",
                   test_realfw_chipset_identity);
    qtest_add_func("/ia64-vpc/scsi/isp12160-mailbox",
                   test_isp12160_mailbox);
    qtest_add_func("/ia64-vpc/scsi/isp12160-firmware-checksum",
                   test_isp12160_firmware_checksum);
    qtest_add_func("/ia64-vpc/scsi/isp12160-aix-contract",
                   test_isp12160_aix_contract);
    qtest_add_func("/ia64-vpc/scsi/isp12160-hpux-contract",
                   test_isp12160_hpux_contract);
    qtest_add_func("/ia64-vpc/scsi/isp12160-residual",
                   test_isp12160_residual);
    qtest_add_func("/ia64-vpc/scsi/isp12160-bsd-contract",
                   test_isp12160_bsd_contract);
    qtest_add_func("/ia64-vpc/scsi/isp12160-abort-reset",
                   test_isp12160_abort_reset);
    qtest_add_func("/ia64-vpc/audio/cs4281-codec",
                   test_cs4281_codec_access);
    qtest_add_func("/ia64-vpc/audio/cs4281-playback", test_cs4281_playback);
    qtest_add_func("/ia64-vpc/audio/cs4281-formats", test_cs4281_formats);
    qtest_add_func("/ia64-vpc/audio/cs4281-volume", test_cs4281_volume);
    qtest_add_func("/ia64-vpc/audio/cs4281-capture", test_cs4281_capture);
    qtest_add_func("/ia64-vpc/audio/cs4281-interrupts",
                   test_cs4281_interrupts);
    qtest_add_func("/ia64-vpc/audio/cs4281-counts", test_cs4281_counts);
    qtest_add_func("/ia64-vpc/audio/cs4281-polled", test_cs4281_polled);
    qtest_add_func("/ia64-vpc/audio/cs4281-power", test_cs4281_power);
    qtest_add_func("/ia64-vpc/audio/cs4281-codec-power",
                   test_cs4281_codec_power);
    qtest_add_func("/ia64-vpc/audio/cs4281-midi", test_cs4281_midi);
    qtest_add_func("/ia64-vpc/audio/cs4281-pins", test_cs4281_pins);
    qtest_add_func("/ia64-vpc/audio/cs4281-migration",
                   test_cs4281_migration);
    qtest_add_func("/ia64-vpc/audio/cs4281-own-registers",
                   test_cs4281_own_registers);
    qtest_add_func("/ia64-vpc/ohci/port-resume", test_ohci_port_resume);
    qtest_add_func("/ia64-vpc/ohci/port-reset-power-off",
                   test_ohci_port_reset_power_off);
    qtest_add_func("/ia64-vpc/ohci/no-device", test_ohci_no_device);
    qtest_add_func("/ia64-vpc/ohci/isochronous", test_ohci_isochronous);
    qtest_add_func("/ia64-vpc/ohci/interrupt-routing",
                   test_ohci_interrupt_routing);
    qtest_add_func("/ia64-vpc/ohci/suspend-connect",
                   test_ohci_suspend_connect);
    qtest_add_func("/ia64-vpc/ohci/no-power-switching",
                   test_ohci_no_power_switching);
    qtest_add_func("/ia64-vpc/ohci/connect-after-reset",
                   test_ohci_connect_after_reset);
    qtest_add_func("/ia64-vpc/ohci/power-switching",
                   test_ohci_power_switching);
    qtest_add_func("/ia64-vpc/ohci/power-control-mask",
                   test_ohci_power_control_mask);
    qtest_add_func("/ia64-vpc/ohci/short-packet", test_ohci_short_packet);
    qtest_add_func("/ia64-vpc/ohci/reset-drops-interrupt",
                   test_ohci_reset_drops_interrupt);
    qtest_add_func("/ia64-vpc/ohci/interrupt-enable-reset",
                   test_ohci_interrupt_enable_reset);
    qtest_add_func("/ia64-vpc/ohci/periodic-one-td-per-frame",
                   test_ohci_periodic_one_td_per_frame);
    qtest_add_func("/ia64-vpc/ohci/controller-resume",
                   test_ohci_controller_resume);
    qtest_add_func("/ia64-vpc/ohci/reset-suspended-port",
                   test_ohci_reset_suspended_port);

    return g_test_run();
}
