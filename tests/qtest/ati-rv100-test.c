/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QTest cases for the ATI RV100 (Radeon 7000/VE) that zx1 seats with
 * vga=rv100: the adapter of the rx2600's iLO MP card.  The expected values
 * are that card's (rx2600 run 4, 2026-10-10: configuration space, BAR sizes,
 * memory type).
 */

#include "qemu/osdep.h"
#include "qemu/bswap.h"
#include "qemu/timer.h"
#include "hw/pci/pci_regs.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "ia64-ddc.h"
#include "ia64-zx1-cfg.h"
#include "libqtest.h"
#include "qobject/qdict.h"

#define RV100_ARGS      "-machine zx1,vga=rv100 -m 256M -S"
/* The default zx1 carries the PCI-X riser: the adapter is in its slot. */
static uint32_t rv100_cfg_readl(QTestState *qts, uint8_t reg)
{
    return ia64_zx1_cfg_read(qts, IA64_MERCURY_BUS, IA64_ZX1_PCIX_VGA_SLOT, 0,
                             reg, 4);
}

static void rv100_cfg_writel(QTestState *qts, uint8_t reg, uint32_t value)
{
    ia64_zx1_cfg_write(qts, IA64_MERCURY_BUS, IA64_ZX1_PCIX_VGA_SLOT, 0, reg,
                       4, value);
}

/*
 * The card's BARs lie in rope 4's window, which decodes once the mio's
 * distributed LMMIO is on, as the firmware programs it.
 */
static void rv100_lmmio_on(QTestState *qts)
{
    qtest_writeq(qts, IA64_SBA_CSR_BASE + 0x360, 0x80000001);
}

/* The machine with the BARs our firmware gives the card (ia64-zx1-cfg.h). */
static QTestState *rv100_init(const char *args)
{
    QTestState *qts = qtest_init(args);

    ia64_zx1_assign_bars(qts);
    return qts;
}

static uint64_t rv100_mmio(QTestState *qts)
{
    rv100_lmmio_on(qts);
    return rv100_cfg_readl(qts, PCI_BASE_ADDRESS_2) & PCI_BASE_ADDRESS_MEM_MASK;
}

/* Configuration space 00h-63h as the MP card's RV100 shows it. */
static void test_rv100_config_image(void)
{
    static const struct {
        uint8_t reg;
        uint32_t sized;
    } bars[] = {
        { PCI_BASE_ADDRESS_0, 0xfc000008 },     /* 64 MiB, prefetchable */
        { PCI_BASE_ADDRESS_1, 0xffffff01 },     /* I/O, 256 bytes */
        { PCI_BASE_ADDRESS_2, 0xffff0000 },     /* registers, 64 KiB */
        { PCI_BASE_ADDRESS_3, 0x00000000 },
        { PCI_ROM_ADDRESS, 0xfffe0000 },        /* 128 KiB */
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint8_t reg;
    size_t i;

    g_assert_cmphex(rv100_cfg_readl(qts, PCI_VENDOR_ID), ==, 0x51591002);
    g_assert_cmphex(rv100_cfg_readl(qts, PCI_COMMAND) >> 16, ==, 0x0290);
    g_assert_cmphex(rv100_cfg_readl(qts, PCI_REVISION_ID), ==, 0x03000000);
    g_assert_cmphex((rv100_cfg_readl(qts, PCI_CACHE_LINE_SIZE) >> 16) & 0xff,
                    ==, 0x00);
    g_assert_cmphex(rv100_cfg_readl(qts, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    0x1292103c);
    g_assert_cmphex(rv100_cfg_readl(qts, PCI_CAPABILITY_LIST) & 0xff, ==, 0x50);
    g_assert_cmphex(rv100_cfg_readl(qts, PCI_INTERRUPT_LINE) >> 8, ==,
                    0x000801);
    for (reg = 0x40; reg < 0x4c; reg += 4) {
        g_assert_cmphex(rv100_cfg_readl(qts, reg), ==, 0);
    }
    g_assert_cmphex(rv100_cfg_readl(qts, 0x4c), ==, 0x1292103c);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x50), ==, 0x06020001);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x54), ==, 0);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x58), ==, 0x00205002);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x5c), ==, 0x2f000200);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x60), ==, 0x00000200);

    /* Only the power state field of PMCSR is writable. */
    rv100_cfg_writel(qts, 0x54, 0xffffffff);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x54) & 0xffff, ==,
                    PCI_PM_CTRL_STATE_MASK);
    rv100_cfg_writel(qts, 0x54, 0);
    /* The AGP block outside the list: identifier and status are read-only. */
    rv100_cfg_writel(qts, 0x58, 0xffffffff);
    rv100_cfg_writel(qts, 0x5c, 0xffffffff);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x58), ==, 0x00205002);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x5c), ==, 0x2f000200);
    /* AGP_ENABLE does not stick: the card is on PCI (XFree86 4.3's probe). */
    rv100_cfg_writel(qts, 0x60, 0x00000300);
    g_assert_cmphex(rv100_cfg_readl(qts, 0x60) & 0x100, ==, 0);
    rv100_cfg_writel(qts, 0x60, 0x00000200);

    for (i = 0; i < G_N_ELEMENTS(bars); i++) {
        uint32_t saved = rv100_cfg_readl(qts, bars[i].reg);

        rv100_cfg_writel(qts, bars[i].reg, 0xffffffff);
        g_assert_cmphex(rv100_cfg_readl(qts, bars[i].reg) &
                        (bars[i].reg == PCI_ROM_ADDRESS ? ~1u : ~0u), ==,
                        bars[i].sized);
        rv100_cfg_writel(qts, bars[i].reg, saved);
    }
    qtest_quit(qts);
}

/*
 * The Radeon register BAR: 2000h-3FFFh are registers of their own, not the
 * Rage 128's mirror of 0000h-1FFFh, and 4000h-FFFFh read 0.  The memory
 * reports 16 MB of DDR.
 */
static void test_rv100_register_aperture(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);

    g_assert_cmphex(mmio, !=, 0);
    /* BIOS_0_SCRATCH (10h) keeps what is written to it. */
    qtest_writel(qts, mmio + 0x0010, 0x11223344);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0010), ==, 0x11223344);
    qtest_writel(qts, mmio + 0x2010, 0x55667788);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0010), ==, 0x11223344);
    qtest_writel(qts, mmio + 0x4010, 0x99aabbcc);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x4010), ==, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0xfffc), ==, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0010), ==, 0x11223344);

    /* CONFIG_MEMSIZE (F8h) and MEM_SDRAM_MODE_REG (158h) bit 30, DDR. */
    g_assert_cmphex(qtest_readl(qts, mmio + 0x00f8), ==, 16 * 1024 * 1024);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0158) & (1u << 30), !=, 0);
    qtest_quit(qts);
}

/*
 * The Radeon legacy BIOS tables behind the ATI signature: header through 48h
 * with its size byte at +06h, the PLL block through +30h with the MP card's
 * values (reference 27.00 MHz, divider 60, 120-350 MHz), and the connector
 * table through +50h with one VGA connector (CRT, DDC_VGA, primary DAC), the
 * empty init tables and the memory table; no other table pointer is set.
 * limit: the bytes a driver maps.
 */
static void check_radeon_tables(const uint8_t *rom, uint32_t limit)
{
    uint32_t declared = rom[2] * 512U;
    uint32_t hdr, pll, conn, init, mem, i;
    uint8_t sum = 0;

    g_assert_cmphex(lduw_le_p(rom), ==, 0xaa55);
    g_assert_cmpmem(rom + 0x30, 10, " 761295520", 10);
    hdr = lduw_le_p(rom + 0x48);
    g_assert_cmphex(hdr, >=, 0x4a);
    g_assert_cmphex(rom[hdr + 0x00], ==, 2);
    g_assert_cmphex(rom[hdr + 0x06], ==, 0x80);
    pll = lduw_le_p(rom + hdr + 0x30);
    conn = lduw_le_p(rom + hdr + 0x50);
    for (i = 0x0e; i < 0x80; i += 2) {
        if (i != 0x30 && i != 0x46 && i != 0x48 && i != 0x4e && i != 0x50) {
            g_assert_cmphex(lduw_le_p(rom + hdr + i), ==, 0);
        }
    }
    /* ASIC_INIT_1, PLL_INIT and ASIC_INIT_2: one empty table, 0 before it. */
    init = lduw_le_p(rom + hdr + 0x0c);
    g_assert_cmphex(init, !=, 0);
    g_assert_cmphex(lduw_le_p(rom + hdr + 0x46), ==, init);
    g_assert_cmphex(lduw_le_p(rom + hdr + 0x4e), ==, init);
    g_assert_cmphex(rom[init - 1], ==, 0);
    g_assert_cmphex(lduw_le_p(rom + init), ==, 0);
    g_assert_cmphex(init + 2, <=, limit);
    /* MEM_CONFIG: step 2 MB, revision 0, 8 x 2 MB at MEM_CNTL[15:8] 03h. */
    mem = lduw_le_p(rom + hdr + 0x48);
    g_assert_cmphex(mem + 6, <=, limit);
    g_assert_cmphex(rom[mem - 2], ==, 2);
    g_assert_cmphex(rom[mem - 1], ==, 0);
    g_assert_cmphex(rom[mem], ==, 8);
    g_assert_cmphex(rom[mem + 1], ==, 0x03);
    g_assert_cmphex(rom[mem + 2], ==, 0);
    /*
     * The RAM reset table is empty for Linux, which starts two bytes after
     * the terminator, and for ati2mtag, which starts there only when the
     * first of those bytes is not 0 and sizes the memory only when the
     * second is at most 1.
     */
    g_assert_cmphex(rom[mem + 3], !=, 0);
    g_assert_cmphex(rom[mem + 4], <=, 1);
    g_assert_cmphex(rom[mem + 5], ==, 0xff);
    g_assert_cmphex(hdr + 0x80, <=, limit);
    g_assert_cmphex(pll + 0x32, <=, limit);
    g_assert_cmphex(conn + 6, <=, limit);

    g_assert_cmpuint(lduw_le_p(rom + pll + 0x08), ==, 16600);
    g_assert_cmpuint(lduw_le_p(rom + pll + 0x0a), ==, 16600);
    g_assert_cmpuint(lduw_le_p(rom + pll + 0x0e), ==, 2700);
    g_assert_cmpuint(lduw_le_p(rom + pll + 0x10), ==, 60);
    g_assert_cmpuint(ldl_le_p(rom + pll + 0x12), ==, 12000);
    g_assert_cmpuint(ldl_le_p(rom + pll + 0x16), ==, 35000);
    /* The engine and memory PLLs: the POST state's reference divider. */
    g_assert_cmpuint(lduw_le_p(rom + pll + 0x1c), ==, 27);
    g_assert_cmpuint(lduw_le_p(rom + pll + 0x28), ==, 27);

    g_assert_cmphex(rom[conn], ==, 0x10);
    g_assert_cmphex(rom[conn + 1], ==, 0x01);
    g_assert_cmphex(lduw_le_p(rom + conn + 2), ==, 0x2300);
    g_assert_cmphex(lduw_le_p(rom + conn + 4), ==, 0);

    for (i = 0; i < declared; i++) {
        sum += rom[i];
    }
    g_assert_cmphex(sum, ==, 0);
}

/* The C0000h ROM: ati2mtag maps 800h bytes of it (GetVgaEnabledResources). */
static void test_rv100_int10_rom_tables(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint8_t rom[0x800];

    qtest_memread(qts, 0xc0000, rom, sizeof(rom));
    g_assert_cmphex(rom[2], ==, sizeof(rom) / 512);
    check_radeon_tables(rom, sizeof(rom));
    qtest_quit(qts);
}

/* The ROM BAR image, with decode enabled the way pci.sys does it. */
static void test_rv100_rom_bar_tables(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint32_t bar = rv100_cfg_readl(qts, PCI_ROM_ADDRESS) & PCI_ROM_ADDRESS_MASK;
    g_autofree uint8_t *rom = g_malloc(0x20000);
    uint32_t pcir;

    g_assert_cmphex(bar, !=, 0);
    rv100_lmmio_on(qts);
    rv100_cfg_writel(qts, PCI_ROM_ADDRESS, bar | PCI_ROM_ADDRESS_ENABLE);
    qtest_memread(qts, bar, rom, 0x20000);
    check_radeon_tables(rom, 0x2000);
    pcir = lduw_le_p(rom + 0x18);
    g_assert_cmpmem(rom + pcir, 4, "PCIR", 4);
    g_assert_cmphex(ldl_le_p(rom + pcir + 4), ==, 0x51591002);
    qtest_quit(qts);
}

/* An I/O port at the sparse address the IA-64 HAL builds. */
static uint64_t rv100_io(uint16_t port)
{
    return IA64_PCI_IO_BASE + (((uint64_t)(port >> 2) << 12) | (port & 0xfff));
}

/*
 * CONFIG_CNTL APER_REG_ENDIAN (bit 4) reverses the byte lanes of each dword in
 * the memory-mapped register aperture; HP-UX's X server writes 30000030h, a
 * value that reads the same in either lane order.  The I/O aperture stays
 * little-endian.  BIOS_4_SCRATCH holds the POST's colour CRT on the primary
 * DAC.
 */
static void test_rv100_register_swap(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint16_t io = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_1) &
                  PCI_BASE_ADDRESS_IO_MASK;

    rv100_cfg_writel(qts, PCI_COMMAND, PCI_COMMAND_IO | PCI_COMMAND_MEMORY);
    g_assert_cmphex(io, !=, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0020), ==, 2);

    qtest_writel(qts, mmio + 0x0010, 0x11223344);
    qtest_writel(qts, mmio + 0x00e0, 0x30000030);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0010), ==, 0x44332211);
    g_assert_cmphex(qtest_readw(qts, mmio + 0x0010), ==, 0x2211);
    g_assert_cmphex(qtest_readw(qts, mmio + 0x0012), ==, 0x4433);
    g_assert_cmphex(qtest_readb(qts, mmio + 0x0010), ==, 0x11);
    g_assert_cmphex(qtest_readb(qts, mmio + 0x0013), ==, 0x44);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0020), ==, 0x02000000);
    qtest_writel(qts, mmio + 0x0014, 0xaabbccdd);
    qtest_writew(qts, mmio + 0x0018, 0x1122);
    g_assert_cmphex(qtest_readl(qts, rv100_io(io + 0x10)), ==, 0x11223344);
    g_assert_cmphex(qtest_readl(qts, rv100_io(io + 0x14)), ==, 0xddccbbaa);
    g_assert_cmphex(qtest_readl(qts, rv100_io(io + 0x18)), ==, 0x22110000);

    qtest_writel(qts, mmio + 0x00e0, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0010), ==, 0x11223344);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0014), ==, 0xddccbbaa);
    qtest_quit(qts);
}

/* The firmware's INT 10h interface at 1E0h: AX BX CX DX DI ES, then EXEC. */
static uint16_t rv100_int10(QTestState *qts, uint16_t ax, uint16_t bx)
{
    qtest_writew(qts, rv100_io(0x1e0), ax);
    qtest_writew(qts, rv100_io(0x1e2), bx);
    qtest_writew(qts, rv100_io(0x1ec), 0x4941);
    return qtest_readw(qts, rv100_io(0x1e0));
}

static uint32_t rv100_pll_read(QTestState *qts, uint64_t mmio, uint8_t index)
{
    qtest_writel(qts, mmio + 0x08, index);
    return qtest_readl(qts, mmio + 0x0c);
}

/*
 * A VBE mode set programs the RV100's own CRTC and pixel PLL, as the card's
 * BIOS does: ati2mtag takes a card with H_TOTAL 0 or FFh for one that was
 * never POSTed.  1024x768 is the DMT timing (1344 x 806, 65.00 MHz): with the
 * card's 27.00 MHz / 60 the PLL runs at 130 MHz, feedback 289, post /2.
 */
static void test_rv100_vbe_mode_crtc(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint32_t htotal;

    g_assert_cmphex(rv100_int10(qts, 0x4f02, 0x4144), ==, 0x004f);
    htotal = qtest_readl(qts, mmio + 0x200);
    g_assert_cmphex(htotal, ==, (127u << 16) | 167);
    g_assert_cmphex(htotal & 0xff, !=, 0);
    g_assert_cmphex(htotal & 0xff, !=, 0xff);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x208), ==, (767u << 16) | 805);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x050), ==,
                    (1u << 25) | (1u << 24) | (6u << 8));
    g_assert_cmphex(qtest_readl(qts, mmio + 0x22c) & 0x7ff, ==, 128);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x03) & 0x3ff, ==, 60);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x07) & 0x707ff, ==,
                    (1u << 16) | 289);
    /* An 8-bit DAC and the identity in the palette. */
    g_assert_cmphex(qtest_readl(qts, mmio + 0x058) & 0x100, ==, 0x100);
    qtest_writeb(qts, mmio + 0x0b2, 0xa5);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b4), ==, 0xa5a5a5);

    /*
     * Text mode 3: the CRTC stays on and leaves the extended display, and the
     * palette has the colours of a 6-bit DAC.
     */
    rv100_int10(qts, 0x0003, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x050) & (3u << 24), ==, 1u << 25);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x058) & 0x100, ==, 0);
    qtest_writeb(qts, mmio + 0x0b2, 0x07);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b4), ==, 0x2a2a2a);
    qtest_quit(qts);
}

/*
 * The Radeon's PLL file runs to 3Fh: P2PLL_DIV_0 (2Ch), SCLK_MORE_CNTL (35h).
 * A data write takes effect without PLL_WR_EN, as HP-UX 11.22's X server
 * programs PPLL_DIV_3.
 */
static void test_rv100_pll_file(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);

    qtest_writel(qts, mmio + 0x08, 0x307);
    qtest_writel(qts, mmio + 0x0c, 0x0001012c);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0c), ==, 0x0001012c);

    qtest_writel(qts, mmio + 0x08, 0x2c | 0x80);
    qtest_writel(qts, mmio + 0x0c, 0x00030121);
    qtest_writel(qts, mmio + 0x08, 0x35 | 0x80);
    qtest_writel(qts, mmio + 0x0c, 0x00000501);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x2c), ==, 0x00030121);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x2b), ==, 0);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x35), ==, 0x00000501);

    /* A divider update (bit 15) is complete at once, on both pixel PLLs. */
    for (int i = 0; i < 2; i++) {
        uint8_t ref_div = i ? 0x2b : 0x03;

        qtest_writel(qts, mmio + 0x08, ref_div | 0x80);
        qtest_writel(qts, mmio + 0x0c, 0x0000803c);
        g_assert_cmphex(rv100_pll_read(qts, mmio, ref_div), ==, 0x3c);
    }
    qtest_quit(qts);
}

/*
 * D9: out of reset the PLL file is the RV100's POST state.  The pixel PLL
 * has the BIOS divider 60 and drives the display; the engine and memory
 * clocks come out at the BIOS table's 166 MHz whether a driver computes
 * 2 * fb * ref / M / post (Linux radeon_clocks.c) or fb * ref / M
 * (radeonfb's probe); no PLL is in reset or asleep, and the crystal is in use.
 */
static void test_rv100_pll_post_state(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint32_t spll = rv100_pll_read(qts, mmio, 0x0a);
    uint32_t m = spll & 0xff;
    uint32_t sclk_post = rv100_pll_read(qts, mmio, 0x0d) & 7;
    uint32_t mclk_post = rv100_pll_read(qts, mmio, 0x12) & 7;

    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x03) & 0x3ff, ==, 60);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x08) & 3, ==, 3);
    g_assert_cmphex(spll, ==, (166u << 16) | (166u << 8) | 27);
    g_assert_cmpuint(sclk_post, ==, 2);
    g_assert_cmpuint(mclk_post, ==, 2);
    g_assert_cmpuint(2 * ((spll >> 16) & 0xff) * 2700 / m / 2, ==, 16600);
    g_assert_cmpuint(2 * ((spll >> 8) & 0xff) * 2700 / m / 2, ==, 16600);
    g_assert_cmpuint(((spll >> 16) & 0xff) * 2700 / m, ==, 16600);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x02) & 3, ==, 0);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x0c) & 3, ==, 0);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x0e) & 3, ==, 0);
    g_assert_cmphex(rv100_pll_read(qts, mmio, 0x01) & (1u << 4), ==, 0);
    qtest_quit(qts);
}

/* The RGB of pixel (x, y) in a 1024x768 screendump. */
static uint32_t rv100_ppm_pixel(const char *filename, unsigned x, unsigned y)
{
    g_autofree char *contents = NULL;
    g_autoptr(GError) error = NULL;
    const uint8_t *px;
    char *end;
    gsize length;

    g_assert_true(g_file_get_contents(filename, &contents, &length, &error));
    g_assert_no_error(error);
    g_assert_true(g_str_has_prefix(contents, "P6\n"));
    g_assert_cmpuint(g_ascii_strtoull(contents + 3, &end, 10), ==, 1024);
    g_assert_cmpuint(g_ascii_strtoull(end, &end, 10), ==, 768);
    g_assert_cmpuint(g_ascii_strtoull(end, &end, 10), ==, 255);
    end++;
    g_assert_cmpuint(length - (end - contents), >=, 1024 * 768 * 3);
    px = (const uint8_t *)end + ((gsize)y * 1024 + x) * 3;
    return (px[0] << 16) | (px[1] << 8) | px[2];
}

/*
 * The Radeon's ARGB cursor (CRTC_CUR_MODE 2, 256 bytes a row, premultiplied
 * alpha): XFree86 4.3 loads every cursor so, and read as the Rage 128's
 * AND/XOR image it showed as a black block.  Drawn by the device
 * (guest_hwcursor) over grey 40h: opaque red and blue stay, green at alpha
 * 80h blends, alpha 0 leaves the background.
 */
static void test_rv100_argb_cursor(void)
{
    QTestState *qts = rv100_init(RV100_ARGS
                                 " -global ati-vga.guest_hwcursor=true");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree char *tmpdir = NULL;
    g_autofree char *ppm = NULL;
    g_autoptr(GError) error = NULL;
    uint32_t gen;
    unsigned x, y;

    g_assert_cmphex(rv100_int10(qts, 0x4f02, 0x4144), ==, 0x004f);
    for (y = 48; y < 54; y++) {
        for (x = 96; x < 112; x++) {
            qtest_writel(qts, fb + (y * 1024 + x) * 4, 0x00404040);
        }
    }
    qtest_writel(qts, fb + 0x400000, 0xffff0000);
    qtest_writel(qts, fb + 0x400004, 0x80008000);
    qtest_writel(qts, fb + 0x400008, 0);
    qtest_writel(qts, fb + 0x400100, 0xff0000ff);
    qtest_writel(qts, mmio + 0x260, 0x400000);              /* CUR_OFFSET */
    qtest_writel(qts, mmio + 0x268, 0);                     /* ..._OFF */
    qtest_writel(qts, mmio + 0x264, (100u << 16) | 50);     /* ..._POSN */
    gen = qtest_readl(qts, mmio + 0x050);
    qtest_writel(qts, mmio + 0x050, (gen & ~(7u << 20)) | (2u << 20) |
                 (1u << 16));

    tmpdir = g_dir_make_tmp("ati-rv100-cursor-XXXXXX", &error);
    g_assert_no_error(error);
    ppm = g_build_filename(tmpdir, "cursor.ppm", NULL);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 100, 50), ==, 0xff0000);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 101, 50), ==, 0x20a020);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 102, 50), ==, 0x404040);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 100, 51), ==, 0x0000ff);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 99, 50), ==, 0x404040);

    /*
     * The palette changes the background, not the cursor.  With DAC_CNTL2
     * bit 5 (DAC2_PALETTE_ACC_CTL) the access is to the other palette.
     */
    qtest_writeb(qts, mmio + 0x0b0, 0x40);                  /* PALETTE_INDEX */
    qtest_writel(qts, mmio + 0x0b4, 0x00104080);            /* ..._DATA */
    qtest_writel(qts, mmio + 0x07c, 1u << 5);
    qtest_writeb(qts, mmio + 0x0b0, 0x40);
    qtest_writel(qts, mmio + 0x0b4, 0x00ffffff);
    qtest_writeb(qts, mmio + 0x0b0, 0x40);
    qtest_writel(qts, mmio + 0x0b8, 0x3fffffff);            /* ..._30_DATA */
    qtest_writel(qts, mmio + 0x0b8, 0x12345678);
    qtest_writeb(qts, mmio + 0x0b2, 0x40);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b8), ==, 0x3fffffff);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b8), ==, 0x12345678);
    qtest_writel(qts, mmio + 0x07c, 0);
    /* DAC_PALETTE2_SNOOP_EN */
    qtest_writel(qts, mmio + 0x058, 0x140);
    qtest_writeb(qts, mmio + 0x0b0, 0x41);
    qtest_writel(qts, mmio + 0x0b4, 0x00112233);
    qtest_writel(qts, mmio + 0x058, 0x100);
    qtest_writel(qts, mmio + 0x07c, 1u << 5);
    qtest_writeb(qts, mmio + 0x0b2, 0x40);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b4), ==, 0x00ffffff);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b4), ==, 0x00112233);
    qtest_writel(qts, mmio + 0x07c, 0);
    qtest_writeb(qts, mmio + 0x0b2, 0x40);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b4), ==, 0x00104080);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 99, 50), ==, 0x104080);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 100, 50), ==, 0xff0000);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 101, 50), ==, 0x08a040);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 102, 50), ==, 0x104080);
    unlink(ppm);
    rmdir(tmpdir);
    qtest_quit(qts);
}

/*
 * With the CRTC off, CRTC_H_TOTAL_DISP can be wider than the picture, which
 * keeps the size of the last mode.  The cursor and the overlay end at the
 * edge of the picture: the next line, which the last dump does not redraw,
 * stays grey.  Past the end of its source the overlay is black.  The cursor
 * then moves: the last of its 64 lines is redrawn too.
 */
static void test_rv100_wide_crtc(void)
{
    static const struct {
        uint16_t reg;
        uint32_t value;
    } setup[] = {
        { 0x0260, 0x400000 }, { 0x0268, 0 },        /* CUR_OFFSET, _OFF */
        { 0x0264, 1000u << 16 | 100 },              /* CUR_HORZ_VERT_POSN */
        { 0x0400, 50u << 16 | 1000 }, { 0x0404, 50u << 16 | 2047 },
        { 0x0424, 1u << 20 },                       /* V_INC */
        { 0x0428, 2u << 20 }, { 0x042c, 2u << 20 }, /* V_ACCUM_INIT */
        { 0x0430, 1u << 16 | 0xfff },
        { 0x0440, 0x200000 }, { 0x0460, 64 },       /* VID_BUF0, PITCH0 */
        { 0x0480, 0x08001000 },                     /* H_INC: UV, Y */
        { 0x0484, 1 | 1 << 8 },                     /* STEP_BY */
        { 0x0488, 3u << 28 }, { 0x048c, 3u << 28 }, /* H_ACCUM_INIT */
        { 0x0494, 3 }, { 0x0498, 1 }, { 0x049c, 1 },
        { 0x04a0, 0xf },                            /* FILTER_CNTL */
        { 0x04f4, 1u | 1u << 4 | 1u << 8 },         /* KEY_CNTL: show all */
        { 0x0420, 0x41000b00 },                     /* enable, YUY2 */
    };
    QTestState *qts = rv100_init(RV100_ARGS
                                 " -global ati-vga.guest_hwcursor=true");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree char *tmpdir = NULL;
    g_autofree char *ppm = NULL;
    g_autoptr(GError) error = NULL;
    uint32_t gen;

    g_assert_cmphex(rv100_int10(qts, 0x4f02, 0x4144), ==, 0x004f);
    qtest_memset(qts, fb + 50 * 4096, 0x40, 2 * 4096);
    qtest_memset(qts, fb + 200 * 4096, 0x40, 65 * 4096);
    qtest_memset(qts, fb + 0x400000, 0xff, 64 * 256);
    for (unsigned i = 0; i < ARRAY_SIZE(setup); i++) {
        qtest_writel(qts, mmio + setup[i].reg, setup[i].value);
    }
    qtest_clock_step(qts, 20 * 1000 * 1000);        /* takes the window */
    gen = qtest_readl(qts, mmio + 0x050);
    qtest_writel(qts, mmio + 0x050, (gen & ~(7u << 20 | 1u << 25)) |
                 2u << 20 | 1u << 16);              /* ARGB cursor, CRTC off */
    qtest_writel(qts, mmio + 0x200, 0x01ff01ff);    /* 4096 pixels */

    tmpdir = g_dir_make_tmp("ati-rv100-wide-XXXXXX", &error);
    g_assert_no_error(error);
    ppm = g_build_filename(tmpdir, "wide.ppm", NULL);
    /* A full update leaves the dirty pages to the next one. */
    for (unsigned i = 0; i < 3; i++) {
        if (i == 2) {
            qtest_writel(qts, mmio + 0x0264, 1000u << 16 | 200);
        }
        qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                                 " {'filename':%s}}", ppm);
    }
    g_assert_cmphex(rv100_ppm_pixel(ppm, 1023, 50), ==, 0);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 0, 51), ==, 0x404040);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 1023, 263), ==, 0xffffff);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 0, 264), ==, 0x404040);
    unlink(ppm);
    rmdir(tmpdir);
    qtest_quit(qts);
}

/*
 * The Radeon registers that drivers program and read back (RV100 plan, M3):
 * stored, CONFIG_MEMSIZE writable within its size field, the destination
 * caches never busy, GPIO_CRT2_DDC an idle line with pull-ups.
 */
static void test_rv100_stored_registers(void)
{
    static const uint16_t stored[] = {
        0x007c, 0x0094, 0x0188, 0x018c, 0x01c0, 0x023c, 0x027c, 0x02f0,
        0x033c, 0x03f0, 0x0d04, 0x0d08, 0x0d60, 0x1720, 0x1c3c, 0x3250,
        0x3258, 0x3428, 0x0b04, 0x0b08, 0x0b0c, 0x0b74, 0x0b78, 0x0b7c,
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(stored); i++) {
        qtest_writel(qts, mmio + stored[i], 0x5a000000 | stored[i]);
    }
    for (i = 0; i < G_N_ELEMENTS(stored); i++) {
        g_assert_cmphex(qtest_readl(qts, mmio + stored[i]), ==,
                        0x5a000000 | stored[i]);
    }
    qtest_writel(qts, mmio + 0x0b10, 0xffffffff);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0b10), ==, 0);

    g_assert_cmphex(qtest_readl(qts, mmio + 0x00f8), ==, 16 * 1024 * 1024);
    qtest_writel(qts, mmio + 0x00f8, 0x02000fff);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x00f8), ==, 0x02000000);

    qtest_writel(qts, mmio + 0x342c, 0x0000000f);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x342c), ==, 0);
    qtest_writel(qts, mmio + 0x325c, 0x0000000f);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x325c), ==, 0);

    g_assert_cmphex(qtest_readl(qts, mmio + 0x0150), ==, 7);

    g_assert_cmphex(qtest_readl(qts, mmio + 0x006c) & 0x300, ==, 0x300);
    qtest_writel(qts, mmio + 0x006c, 1u << 17);     /* drive SCL low */
    g_assert_cmphex(qtest_readl(qts, mmio + 0x006c) & 0x300, ==, 0x100);
    qtest_writel(qts, mmio + 0x006c, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x006c) & 0x300, ==, 0x300);
    qtest_quit(qts);
}

typedef struct RV100Lines {
    QTestState *qts;
    uint64_t mmio;
} RV100Lines;

/* GPIO_VGA_DDC drives the lines low with the enables, bits 17 SCL, 16 SDA. */
static bool rv100_ddc(void *opaque, bool scl, bool sda)
{
    RV100Lines *l = opaque;

    qtest_writel(l->qts, l->mmio + 0x0060, (scl ? 0 : 1u << 17) |
                                           (sda ? 0 : 1u << 16));
    return qtest_readl(l->qts, l->mmio + 0x0060) & (1u << 8);
}

/* A further read starts at the header again. */
static void test_rv100_monitor_edid(void)
{
    RV100Lines l = { .qts = rv100_init(RV100_ARGS) };

    l.mmio = rv100_mmio(l.qts);
    ia64_ddc_check_analog(rv100_ddc, &l);
    ia64_ddc_check_analog(rv100_ddc, &l);
    qtest_quit(l.qts);
}

/* The VGA registers in the register aperture are the I/O ports' registers. */
static void test_rv100_vga_mmio(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);

    qtest_writeb(qts, mmio + 0x3c4, 0x02);          /* SEQ index: map mask */
    qtest_writeb(qts, mmio + 0x3c5, 0x05);
    qtest_writeb(qts, rv100_io(0x3c4), 0x02);
    g_assert_cmphex(qtest_readb(qts, rv100_io(0x3c5)), ==, 0x05);
    qtest_writeb(qts, rv100_io(0x3c5), 0x0a);
    g_assert_cmphex(qtest_readb(qts, mmio + 0x3c5), ==, 0x0a);
    g_assert_cmphex(qtest_readw(qts, mmio + 0x3c4), ==, 0x0a02);
    g_assert_cmphex(qtest_readb(qts, mmio + 0x3cc),
                    ==, qtest_readb(qts, rv100_io(0x3cc)));
    qtest_quit(qts);
}

/*
 * GEN_INT_STATUS: the engine is always idle (GUI_IDLE_STAT, bit 19), and
 * SW_INT_FIRE raises SW_INT_TEST until it is acknowledged.
 */
static void test_rv100_sw_int(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);

    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & (1u << 19), !=, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & (1u << 25), ==, 0);
    qtest_writel(qts, mmio + 0x040, 1u << 25);      /* SW_INT_ENABLE */
    qtest_writel(qts, mmio + 0x044, 1u << 26);      /* SW_INT_FIRE */
    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & (3u << 25), ==, 1u << 25);
    qtest_writel(qts, mmio + 0x044, 1u << 25);      /* acknowledge */
    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & (3u << 25), ==, 0);
    qtest_writel(qts, mmio + 0x044, 1u << 19);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & (1u << 19), !=, 0);
    qtest_quit(qts);
}

/*
 * The raster has the lines of CRTC_V_TOTAL_DISP: at 1024x768 (806 lines)
 * the line counter passes the 768 displayed lines, and CRTC_STATUS shows
 * vertical blank on the lines after them.
 */
static void test_rv100_raster_lines(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint32_t line, max = 0;
    unsigned i;

    qtest_writel(qts, mmio + 0x208, (767u << 16) | 805); /* CRTC_V_TOTAL_DISP */
    qtest_writel(qts, mmio + 0x050, 1u << 24);           /* CRTC_EXT_DISP_EN */
    for (i = 0; i < 806 / 4; i++) {
        line = qtest_readl(qts, mmio + 0x210) >> 16;     /* CRTC_VLINE_CRNT_VLINE */
        g_assert_cmpuint(line, <, 806);
        g_assert_cmpuint(qtest_readl(qts, mmio + 0x05c) & 1, ==, line >= 768);
        max = MAX(max, line);
        qtest_clock_step(qts, NANOSECONDS_PER_SECOND / 60 / 806 * 4);
    }
    g_assert_cmpuint(max, >=, 768);

    /* CRTC_VBLANK_INT can be polled with its interrupt off. */
    g_assert_cmphex(qtest_readl(qts, mmio + 0x040), ==, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & 7, ==, 1);
    qtest_writel(qts, mmio + 0x044, 1);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND / 60 / 2);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & 7, ==, 0);
    qtest_clock_step(qts, NANOSECONDS_PER_SECOND / 60 / 2);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x044) & 7, ==, 1);

    /*
     * A page flip as Linux does it (r100.c r100_page_flip): the locked
     * address is pending until the lock goes.
     */
    qtest_writel(qts, mmio + 0x224, 0x80200000);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x224), ==, 0xc0200000);
    qtest_writel(qts, mmio + 0x224, 0x00200000);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x224), ==, 0x00200000);
    qtest_quit(qts);
}

/* A 1x4 solid fill at the card address dst, 32 bpp, pitch 256 bytes. */
static void rv100_fill(QTestState *qts, uint64_t mmio, uint32_t dst,
                       uint32_t colour)
{
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);   /* default scissor */
    qtest_writel(qts, mmio + 0x16cc, 0xffffffff);   /* DP_WRITE_MASK */
    qtest_writel(qts, mmio + 0x146c,                /* DP_GUI_MASTER_CNTL */
                 0x00000002 | 0x000000d0 | (6u << 8) | (3u << 12) |
                 0x00f00000 | (2u << 24) | 0x10000000);
    qtest_writel(qts, mmio + 0x142c, (4u << 22) | (dst >> 10));
    qtest_writel(qts, mmio + 0x147c, colour);       /* DP_BRUSH_FRGD_CLR */
    qtest_writel(qts, mmio + 0x16c0, 3);            /* DP_CNTL: +x, +y */
    qtest_writel(qts, mmio + 0x1438, 0);            /* DST_Y_X */
    qtest_writel(qts, mmio + 0x143c, (1u << 16) | 4); /* DST_HEIGHT_WIDTH */
}

/*
 * The 2D engine addresses the card's memory map: MC_FB_LOCATION puts VRAM
 * at card address 0 after POST (XFree86 4.3's offsets count from there),
 * and ati2mtag moves it to F000_0000h; a fill lands at its offset in VRAM
 * either way, and an address outside VRAM writes nothing.
 */
static void test_rv100_mc_fb_location(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i;

    g_assert_cmphex(qtest_readl(qts, mmio + 0x148), ==, 0x00ff0000);
    rv100_fill(qts, mmio, 0x100000, 0x00112233);
    for (i = 0; i < 4; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + i * 4), ==,
                        0x00112233);
    }

    qtest_writel(qts, mmio + 0x148, 0xf0fff000);    /* VRAM at F000_0000h */
    rv100_fill(qts, mmio, 0xf0200000, 0x00445566);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200000), ==, 0x00445566);
    g_assert_cmphex(qtest_readl(qts, fb + 0x20000c), ==, 0x00445566);
    rv100_fill(qts, mmio, 0x00100000, 0x00778899);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x00112233);
    qtest_quit(qts);
}

/*
 * The engine's coordinates are 14-bit signed: a fill that starts 5 pixels
 * left of its surface (x 3FFBh) draws its 3 pixels inside the scissor and
 * nothing before the row, as XP 3790's glyphs at the edge of a surface do.
 */
static void test_rv100_negative_x(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i;

    rv100_fill(qts, mmio, 0x100000, 0);
    qtest_writel(qts, mmio + 0x1438, (1u << 16) | 0x3ffb);  /* DST_Y_X */
    qtest_writel(qts, mmio + 0x143c, (1u << 16) | 8);       /* DST_H_W */
    for (i = 0; i < 3; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100100 + i * 4), ==,
                        0x00000000);
    }
    qtest_writel(qts, mmio + 0x147c, 0x00556677);
    qtest_writel(qts, mmio + 0x1438, (1u << 16) | 0x3ffb);
    qtest_writel(qts, mmio + 0x143c, (1u << 16) | 8);
    for (i = 0; i < 3; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100100 + i * 4), ==,
                        0x00556677);
    }
    g_assert_cmphex(qtest_readl(qts, fb + 0x10010c), !=, 0x00556677);
    for (i = 1; i <= 5; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100100 - i * 4), !=,
                        0x00556677);
    }
    qtest_quit(qts);
}

/*
 * The Radeon's scissor corner is exclusive (xf86-video-ati adds 1 to the
 * last pixel): a fill clipped to SC_BOTTOM_RIGHT (3, 1) covers columns 0-2
 * of row 0 only.
 */
static void test_rv100_scissor(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i;

    rv100_fill(qts, mmio, 0x100000, 0);
    qtest_writel(qts, mmio + 0x146c,                /* + GMC_DST_CLIPPING */
                 0x00000002 | 0x00000008 | 0x000000d0 | (6u << 8) |
                 (3u << 12) | 0x00f00000 | (2u << 24) | 0x10000000);
    qtest_writel(qts, mmio + 0x16ec, 0);            /* SC_TOP_LEFT */
    qtest_writel(qts, mmio + 0x16f0, (1u << 16) | 3);   /* SC_BOTTOM_RIGHT */
    qtest_writel(qts, mmio + 0x147c, 0x00aabbcc);
    qtest_writel(qts, mmio + 0x1438, 0);
    qtest_writel(qts, mmio + 0x143c, (2u << 16) | 4);
    for (i = 0; i < 3; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + i * 4), ==,
                        0x00aabbcc);
    }
    g_assert_cmphex(qtest_readl(qts, fb + 0x10000c), ==, 0);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100100), ==, 0);
    qtest_quit(qts);
}

/*
 * ROP3 B8h (PSDPxax), which XP 3790's ati2dvag uses for masked drawing:
 * where the source is white the destination stays, where it is black the
 * pattern (a solid brush here) is written; generally each result bit is bit
 * (P << 2 | S << 1 | D) of the code.
 */
static void test_rv100_rop3(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;

    qtest_writel(qts, fb + 0x200000, 0x00ffffff);   /* source */
    qtest_writel(qts, fb + 0x200004, 0x00000000);
    qtest_writel(qts, fb + 0x200008, 0x00f0f0f0);
    qtest_writel(qts, fb + 0x100000, 0x00123456);   /* destination */
    qtest_writel(qts, fb + 0x100004, 0x00123456);
    qtest_writel(qts, fb + 0x100008, 0x00123456);
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);   /* default scissor */
    qtest_writel(qts, mmio + 0x16cc, 0xffffffff);   /* DP_WRITE_MASK */
    qtest_writel(qts, mmio + 0x16c0, 3);            /* DP_CNTL */
    qtest_writel(qts, mmio + 0x146c,                /* DP_GUI_MASTER_CNTL */
                 0x00000003 | 0x000000d0 | (6u << 8) | (3u << 12) |
                 0x00b80000 | (2u << 24) | 0x10000000);
    qtest_writel(qts, mmio + 0x1428, (4u << 22) | (0x200000 >> 10));
    qtest_writel(qts, mmio + 0x142c, (4u << 22) | (0x100000 >> 10));
    qtest_writel(qts, mmio + 0x147c, 0x00ff00ff);   /* brush foreground */
    qtest_writel(qts, mmio + 0x1434, 0);            /* SRC_Y_X */
    qtest_writel(qts, mmio + 0x1438, 0);            /* DST_Y_X */
    qtest_writel(qts, mmio + 0x143c, (1u << 16) | 3);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x00123456);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100004), ==, 0x00ff00ff);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100008), ==,
                    (0x00f0f0f0 & 0x00123456) | (0xff0f0f0f & 0x00ff00ff));
    qtest_quit(qts);
}

/*
 * A CP set-up as the DRMs and ati2mtag make it: a PCI GART of 4 pages at card
 * address E000_0000h (page table at 100000h in RAM, pages at 200000h), the
 * ring in its page 0 (RB_BUFSZ 8: 512 dwords), the read pointer written back
 * to page 1 and the scratch registers behind it.
 */
#define RV100_PT        0x00100000u
#define RV100_PAGES     0x00200000u
#define RV100_GART      0xe0000000u

static void rv100_cp_setup(QTestState *qts, uint64_t mmio, uint32_t csq_mode)
{
    unsigned i;

    /* Memory decode and bus master, as pci.sys and Linux leave the card. */
    rv100_cfg_writel(qts, PCI_COMMAND,
                     (rv100_cfg_readl(qts, PCI_COMMAND) & 0xffff) |
                     PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    for (i = 0; i < 4; i++) {
        qtest_writel(qts, RV100_PT + i * 4, RV100_PAGES + i * 0x1000);
    }
    qtest_memset(qts, RV100_PAGES, 0, 4 * 0x1000);
    qtest_writel(qts, mmio + 0x1d8, RV100_PT);              /* AIC_PT_BASE */
    qtest_writel(qts, mmio + 0x1dc, RV100_GART);            /* AIC_LO_ADDR */
    qtest_writel(qts, mmio + 0x1e0, RV100_GART + 0x3fff);   /* AIC_HI_ADDR */
    qtest_writel(qts, mmio + 0x1d0, 1);                     /* AIC_CNTL */
    qtest_writel(qts, mmio + 0x700, RV100_GART);            /* CP_RB_BASE */
    qtest_writel(qts, mmio + 0x704, 8);                     /* CP_RB_CNTL */
    qtest_writel(qts, mmio + 0x70c, RV100_GART + 0x1000);   /* ..._RPTR_ADDR */
    qtest_writel(qts, mmio + 0x774, RV100_GART + 0x1020);   /* SCRATCH_ADDR */
    qtest_writel(qts, mmio + 0x770, 0x3);                   /* SCRATCH_UMSK */
    qtest_writel(qts, mmio + 0x740, csq_mode << 28);        /* CP_CSQ_CNTL */
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);   /* default scissor */
    qtest_writel(qts, mmio + 0x16cc, 0xffffffff);   /* DP_WRITE_MASK */
    qtest_writel(qts, mmio + 0x16c0, 3);            /* DP_CNTL: +x, +y */
}

/*
 * The DRMs load the CP microcode from address 0 in DATAH/DATAL pairs: the
 * address advances after each low word (RAGE 128 SDK manual 5.2.2).
 */
static void test_rv100_cp_microcode_address(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    unsigned i;

    qtest_writel(qts, mmio + 0x7d4, 0);             /* CP_ME_RAM_ADDR */
    for (i = 0; i < 3; i++) {
        qtest_writel(qts, mmio + 0x7dc, 0x01234567);    /* DATAH */
        g_assert_cmpuint(qtest_readl(qts, mmio + 0x7d4), ==, i);
        qtest_writel(qts, mmio + 0x7e0, 0x89abcdef);    /* DATAL */
    }
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x7d4), ==, 3);
    qtest_quit(qts);
}

/* CNTL_PAINT_MULTI: a 4x1 solid fill at VRAM 100000h, as XP's ring has it. */
static unsigned rv100_paint_packet(uint32_t *p, uint32_t colour)
{
    p[0] = 0xc0049a00;
    p[1] = 0x00000002 | 0x000000d0 | (6u << 8) | (3u << 12) | 0x00f00000 |
           (2u << 24) | 0x10000000;
    p[2] = (4u << 22) | (0x100000 >> 10);
    p[3] = colour;
    p[4] = 0;
    p[5] = (4u << 16) | 1;
    return 6;
}

static void rv100_put_dwords(QTestState *qts, uint64_t addr,
                             const uint32_t *p, unsigned n)
{
    unsigned i;

    for (i = 0; i < n; i++) {
        qtest_writel(qts, addr + i * 4, p[i]);
    }
}

/*
 * D11: the CP fetches its ring through the PCI GART, runs the 2D packet and
 * a type-0 write to SCRATCH_REG1, writes the read pointer back to
 * CP_RB_RPTR_ADDR and the scratch register to SCRATCH_ADDR + 4.
 */
static void test_rv100_cp_ring_gart(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[8];
    unsigned n, i;

    rv100_cp_setup(qts, mmio, 4);
    n = rv100_paint_packet(ring, 0x00abcdef);
    ring[n++] = 0x00000579;                 /* type 0: SCRATCH_REG1 (15E4h) */
    ring[n++] = 0x12345678;
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);     /* CP_RB_WPTR */

    for (i = 0; i < 4; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + i * 4), ==,
                        0x00abcdef);
    }
    g_assert_cmphex(qtest_readl(qts, fb + 0x100010), !=, 0x00abcdef);
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, n);
    g_assert_cmpuint(qtest_readl(qts, RV100_PAGES + 0x1000), ==, n);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x15e4), ==, 0x12345678);
    g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x1024), ==, 0x12345678);
    qtest_quit(qts);
}

/*
 * With CP_CSQ_CNTL 0 the CP is off: the ring is not fetched, nothing moves;
 * once on, it runs what is queued.
 */
static void test_rv100_cp_off(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[8];
    unsigned n;

    rv100_cp_setup(qts, mmio, 0);
    n = rv100_paint_packet(ring, 0x00abcdef);
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), !=, 0x00abcdef);
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, 0);
    g_assert_cmpuint(qtest_readl(qts, RV100_PAGES + 0x1000), ==, 0);
    /* Turned on, the CP fetches what is queued. */
    qtest_writel(qts, mmio + 0x740, 8u << 28);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x00abcdef);
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, n);
    qtest_quit(qts);
}

/*
 * An indirect buffer: the ring writes CP_IB_BASE and CP_IB_BUFSZ (738h,
 * 73Ch) in one type-0 packet, as the DRMs do; the buffer in GART page 2
 * holds the fill.  It runs in mode 4 (PRIBM_INDBM) and in mode 8, the Rage
 * 128's 64BM_64VCBM_64INDBM that ati2mtag uses, not in mode 2.
 */
static void rv100_cp_ib(QTestState *qts, uint64_t mmio, uint32_t csq_mode)
{
    uint32_t ib[8], ring[4];
    unsigned n;

    rv100_cp_setup(qts, mmio, csq_mode);
    n = rv100_paint_packet(ib, 0x00456789);
    rv100_put_dwords(qts, RV100_PAGES + 0x2000, ib, n);
    ring[0] = (1u << 16) | (0x738 >> 2);
    ring[1] = RV100_GART + 0x2000;
    ring[2] = n;
    rv100_put_dwords(qts, RV100_PAGES, ring, 3);
    qtest_writel(qts, mmio + 0x714, 3);
}

static void test_rv100_cp_indirect(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;

    rv100_cp_ib(qts, mmio, 2);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), !=, 0x00456789);
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, 3);
    qtest_quit(qts);

    qts = rv100_init(RV100_ARGS);
    mmio = rv100_mmio(qts);
    rv100_cp_ib(qts, mmio, 4);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x00456789);
    g_assert_cmphex(qtest_readl(qts, fb + 0x10000c), ==, 0x00456789);
    qtest_quit(qts);

    qts = rv100_init(RV100_ARGS);
    mmio = rv100_mmio(qts);
    rv100_cp_ib(qts, mmio, 8);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x00456789);
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, 3);
    qtest_quit(qts);
}

/* A buffer whose length is a power of two runs once: an XOR shows it. */
static void test_rv100_cp_indirect_once(void)
{
    static const uint32_t ib[8] = {
        0x146c >> 2, 0x025a36d2,                    /* GMC: solid, DPx */
        0x142c >> 2, (4u << 22) | (0x100000 >> 10),
        0x1438 >> 2, 0,
        0x143c >> 2, (1u << 16) | 1,
    };
    static const uint32_t ring[3] = {
        (1u << 16) | (0x738 >> 2), RV100_GART + 0x2000, ARRAY_SIZE(ib),
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;

    rv100_cp_setup(qts, mmio, 4);
    qtest_writel(qts, fb + 0x100000, 0x00112233);
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    qtest_writel(qts, mmio + 0x147c, 0x00456789);
    rv100_put_dwords(qts, RV100_PAGES + 0x2000, ib, ARRAY_SIZE(ib));
    rv100_put_dwords(qts, RV100_PAGES, ring, ARRAY_SIZE(ring));
    qtest_writel(qts, mmio + 0x714, ARRAY_SIZE(ring));
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==,
                    0x00112233 ^ 0x00456789);
    qtest_quit(qts);
}

/*
 * A CNTL_PAINT_MULTI with an 8x8 mono pattern, as ati2mtag sends it: GMC bit
 * 31 (BRUSH_FLAG) clear, so four brush dwords and no BRUSH_Y_X (AMD R5xx
 * Acceleration v1.5, SETTINGS).  The 8x2 rectangle gets both colours; read
 * as five brush dwords it would land elsewhere.
 */
static void test_rv100_cp_mono_brush(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[16];
    unsigned n = 0, x, fg = 0, bg = 0;

    rv100_cp_setup(qts, mmio, 8);
    ring[n++] = 0xc0089a00;                         /* 9 dwords follow */
    ring[n++] = 0x00000002 | (0u << 4) | (6u << 8) | (3u << 12) |
                0x00f00000 | (2u << 24) | 0x10000000;
    ring[n++] = (4u << 22) | (0x100000 >> 10);
    ring[n++] = 0x00000011;                         /* background */
    ring[n++] = 0x00000022;                         /* foreground */
    ring[n++] = 0xaa55aa55;
    ring[n++] = 0xaa55aa55;
    ring[n++] = 0;                                  /* x 0, y 0 */
    ring[n++] = (8u << 16) | 2;                     /* 8 x 2 */
    ring[n++] = 0x80000000;                         /* type 2 filler */
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);

    for (x = 0; x < 8; x++) {
        uint32_t px = qtest_readl(qts, fb + 0x100000 + x * 4);

        g_assert_true(px == 0x11 || px == 0x22);
        fg += px == 0x22;
        bg += px == 0x11;
        g_assert_cmphex(qtest_readl(qts, fb + 0x100100 + x * 4), !=, px);
    }
    g_assert_cmpuint(fg, ==, 4);
    g_assert_cmpuint(bg, ==, 4);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100020), ==, 0);
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, n);
    qtest_quit(qts);
}

static uint32_t rv100_clut_entry(uint8_t i)
{
    return 0xff000000 | i << 16 | (255 - i) << 8 | (i ^ 0x5a);
}

/* LOAD_PALETTE of the 2D CLUT; @p takes 258 dwords. */
static unsigned rv100_palette_packet(uint32_t *p)
{
    unsigned n = 0;

    p[n++] = 0xc1002c00;                            /* 257 dwords follow */
    p[n++] = 2;                                     /* 256 entries */
    for (unsigned i = 0; i < 256; i++) {
        p[n++] = rv100_clut_entry(i);
    }
    return n;
}

/*
 * A HOSTDATA_BLT of six palettized pixels to frame buffer offset 100000h with
 * GMC 5CCC16F2h: SRC_TYPE 5 through bit 27, byte-aligned host data, SRCCOPY.
 */
static unsigned rv100_clut_blt_packet(uint32_t *p, const uint8_t ci[6])
{
    unsigned n = 0;

    p[n++] = 0xc0089400;                            /* 9 dwords follow */
    p[n++] = 0x5ccc16f2;
    p[n++] = (4u << 22) | (0x100000 >> 10);
    p[n++] = 0;                                     /* foreground */
    p[n++] = 0;                                     /* background */
    p[n++] = 0;                                     /* y 0, x 0 */
    p[n++] = (1u << 16) | 6;                        /* 6 x 1 */
    p[n++] = 2;                                     /* dword count */
    p[n++] = ldl_le_p(ci);
    p[n++] = lduw_le_p(ci + 4);
    return n;
}

static void rv100_check_clut_blt(QTestState *qts, uint64_t fb,
                                 const uint8_t ci[6])
{
    for (unsigned i = 0; i < 6; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + i * 4), ==,
                        rv100_clut_entry(ci[i]));
    }
}

/*
 * ati2dvag's palettized bitmap rows: LOAD_PALETTE fills the 2D CLUT, then a
 * HOSTDATA_BLT sends a byte per pixel; each pixel takes its CLUT entry.
 */
static void test_rv100_cp_clut(void)
{
    static const uint8_t ci[6] = { 0x00, 0x01, 0x80, 0xff, 0x07, 0x42 };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[272];
    unsigned n;

    qtest_memset(qts, fb + 0x100000, 0, 0x100);
    rv100_cp_setup(qts, mmio, 8);
    n = rv100_palette_packet(ring);
    n += rv100_clut_blt_packet(ring + n, ci);
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);

    rv100_check_clut_blt(qts, fb, ci);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100018), ==, 0);
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, n);
    qtest_quit(qts);
}

/* The same translation of an 8 bpp source in card memory. */
static void test_rv100_cp_clut_copy(void)
{
    static const uint8_t ci[6] = { 0x00, 0x01, 0x80, 0xff, 0x07, 0x42 };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[272];
    unsigned n;

    qtest_memset(qts, fb + 0x100000, 0, 0x100);
    qtest_memwrite(qts, fb + 0x200000 + 2 * 64 + 5, ci, sizeof(ci));
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    rv100_cp_setup(qts, mmio, 8);
    n = rv100_palette_packet(ring);
    ring[n++] = 0xc0059200;                         /* BITBLT */
    ring[n++] = 0x5acc16f3;
    ring[n++] = (1u << 22) | (0x200000 >> 10);      /* pitch 64 */
    ring[n++] = (4u << 22) | (0x100000 >> 10);
    ring[n++] = (5u << 16) | 2;                     /* from x 5, y 2 */
    ring[n++] = 0;
    ring[n++] = (6u << 16) | 1;
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);

    rv100_check_clut_blt(qts, fb, ci);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100018), ==, 0);
    qtest_quit(qts);
}

static void rv100_wait_migration(QTestState *qts)
{
    for (;;) {
        QDict *rsp = qtest_qmp(qts, "{ 'execute': 'query-migrate' }");
        QDict *ret = qdict_get_qdict(rsp, "return");
        const char *status = qdict_haskey(ret, "status") ?
                             qdict_get_str(ret, "status") : "none";
        bool done = !strcmp(status, "completed");

        g_assert_cmpstr(status, !=, "failed");
        qobject_unref(rsp);
        if (done) {
            return;
        }
        g_usleep(1000);
    }
}

/*
 * The CP's state migrates: a ring that ran through the PCI GART before the
 * move continues after it, from the restored read pointer, through the
 * restored GART and ring registers; the stored Radeon registers and the 2D
 * CLUT come along.
 */
static void test_rv100_cp_migration(void)
{
    static const uint8_t ci[6] = { 0x10, 0xfe, 0x33, 0x00, 0x81, 0x7f };
    QTestState *src = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(src);
    uint64_t fb = rv100_cfg_readl(src, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree char *tmpdir = NULL;
    g_autofree char *file = NULL;
    g_autofree char *uri = NULL;
    g_autoptr(GError) error = NULL;
    QTestState *dst;
    uint32_t ring[272];
    unsigned n, more;

    rv100_cp_setup(src, mmio, 8);
    n = rv100_palette_packet(ring);
    n += rv100_paint_packet(ring + n, 0x00abcdef);
    rv100_put_dwords(src, RV100_PAGES, ring, n);
    qtest_writel(src, mmio + 0x714, n);
    qtest_writel(src, mmio + 0x027c, 0x5a00027c);   /* CRTC_MORE_CNTL */
    qtest_writel(src, mmio + 0x0b0c, 0x00000000);   /* SURFACE0_INFO */
    qtest_writel(src, mmio + 0x00f8, 0x02000000);   /* CONFIG_MEMSIZE */
    qtest_writel(src, mmio + 0x157c, 0x00fedcba);   /* BRUSH_DATA63 */

    tmpdir = g_dir_make_tmp("ati-rv100-mig-XXXXXX", &error);
    g_assert_no_error(error);
    file = g_build_filename(tmpdir, "state", NULL);
    uri = g_strdup_printf("exec:cat > %s", file);
    qtest_qmp_assert_success(src, "{ 'execute': 'migrate',"
                             " 'arguments': { 'uri': %s } }", uri);
    rv100_wait_migration(src);
    qtest_quit(src);

    dst = qtest_initf(RV100_ARGS " -incoming 'exec:cat %s'", file);
    rv100_wait_migration(dst);
    g_assert_cmphex(qtest_readl(dst, fb + 0x100000), ==, 0x00abcdef);
    g_assert_cmpuint(qtest_readl(dst, mmio + 0x710), ==, n);
    g_assert_cmphex(qtest_readl(dst, mmio + 0x0740), ==, 8u << 28);
    g_assert_cmphex(qtest_readl(dst, mmio + 0x027c), ==, 0x5a00027c);
    g_assert_cmphex(qtest_readl(dst, mmio + 0x00f8), ==, 0x02000000);
    g_assert_cmphex(qtest_readl(dst, mmio + 0x157c), ==, 0x00fedcba);
    g_assert_cmphex(rv100_pll_read(dst, mmio, 0x0a), ==,
                    (166u << 16) | (166u << 8) | 27);

    /* The ring goes on where it stopped. */
    more = rv100_paint_packet(ring, 0x00135791);
    rv100_put_dwords(dst, RV100_PAGES + n * 4, ring, more);
    n += more;
    qtest_writel(dst, mmio + 0x714, n);
    g_assert_cmphex(qtest_readl(dst, fb + 0x100000), ==, 0x00135791);
    g_assert_cmpuint(qtest_readl(dst, RV100_PAGES + 0x1000), ==, n);

    more = rv100_clut_blt_packet(ring, ci);
    rv100_put_dwords(dst, RV100_PAGES + n * 4, ring, more);
    n += more;
    qtest_writel(dst, mmio + 0x714, n);
    rv100_check_clut_blt(dst, fb, ci);
    qtest_quit(dst);
    unlink(file);
    rmdir(tmpdir);
}

static uint32_t f32_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* SE_VTX_FMT, SE_VF_CNTL, then the vertex dwords through SE_PORT_DATA0. */
static void rv100_draw_port(QTestState *qts, uint64_t mmio, uint32_t format,
                            uint32_t vf_cntl, const uint32_t *data, unsigned n)
{
    unsigned i;

    qtest_writel(qts, mmio + 0x2080, format);
    qtest_writel(qts, mmio + 0x2084, vf_cntl);
    for (i = 0; i < n; i++) {
        qtest_writel(qts, mmio + 0x2000, data[i]);
    }
}

/*
 * SE_PORT_DATA0-31 hold one vertex batch of at most 4096 dwords: data with
 * no vertex count in SE_VF_CNTL, or with a count above that, is dropped,
 * and the card goes on drawing, with the 3D engine's draws on and off.
 */
static void test_rv100_3d_port_bounds(void)
{
    static const uint32_t vf_cntl[] = {
        0,
        (0xffffu << 16) | (3u << 4) | 4,    /* 65535 vertices, triangles */
    };
    unsigned i, j, on;

    for (on = 0; on < 2; on++) {
        QTestState *qts = rv100_init(on ? RV100_ARGS
                                     " -global ati-vga.x-r100-3d=on" :
                                     RV100_ARGS
                                     " -global ati-vga.x-r100-3d=off");
        uint64_t mmio = rv100_mmio(qts);
        uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                      PCI_BASE_ADDRESS_MEM_MASK;

        for (j = 0; j < ARRAY_SIZE(vf_cntl); j++) {
            qtest_writel(qts, mmio + 0x2080, 1u << 3); /* SE_VTX_FMT: PKCOLOR */
            qtest_writel(qts, mmio + 0x2084, vf_cntl[j]);
            for (i = 0; i < 5000; i++) {
                qtest_writel(qts, mmio + 0x2000 + (i & 31) * 4, i);
            }
            g_assert_cmphex(qtest_readl(qts, mmio + 0x2080), ==, 1u << 3);
            g_assert_cmphex(qtest_readl(qts, mmio + 0x2084), ==, vf_cntl[j]);
        }
        rv100_fill(qts, mmio, 0x100000, 0x00112233);
        g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x00112233);
        qtest_quit(qts);
    }
}

/*
 * x-r100-3d=on: a rectangle list through SE_PORT_DATA0 (colours in RGBA
 * order) and a triangle list in a 3D_DRAW_IMMD packet on the CP ring
 * (colours in ARGB order) land in an ARGB8888 colour buffer at card
 * address 0.  The rectangle's fourth corner is implied; its right and
 * bottom edges are exclusive.
 */
static void test_rv100_3d_draw(void)
{
    const uint32_t rect[] = {
        f32_bits(4.0f), f32_bits(24.0f), 0xff563412,
        f32_bits(24.0f), f32_bits(24.0f), 0xff563412,
        f32_bits(24.0f), f32_bits(4.0f), 0xff563412,
    };
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-r100-3d=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[16];
    unsigned n = 0, i;

#define PIXEL(x, y) (fb + ((y) * 64 + (x)) * 4)
    qtest_memset(qts, fb, 0, 64 * 64 * 4);
    qtest_writel(qts, mmio + 0x1c40, 0);                /* RB3D_COLOROFFSET */
    qtest_writel(qts, mmio + 0x1c48, 64);               /* RB3D_COLORPITCH */
    qtest_writel(qts, mmio + 0x26c0, 0);                /* RE_TOP_LEFT */
    qtest_writel(qts, mmio + 0x1c44, (63u << 16) | 63); /* RE_WIDTH_HEIGHT */
    qtest_writel(qts, mmio + 0x1c3c, 6u << 10);         /* RB3D_CNTL ARGB8888 */

    rv100_draw_port(qts, mmio, 1u << 3,
                    (3u << 16) | (1u << 6) | (3u << 4) | 8, rect, 9);
    g_assert_cmphex(qtest_readl(qts, PIXEL(4, 4)), ==, 0xff123456);
    g_assert_cmphex(qtest_readl(qts, PIXEL(23, 23)), ==, 0xff123456);
    g_assert_cmphex(qtest_readl(qts, PIXEL(24, 10)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PIXEL(10, 24)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PIXEL(3, 3)), ==, 0);

    rv100_cp_setup(qts, mmio, 8);
    ring[n++] = 0xc0000000 | (10u << 16) | (0x29 << 8); /* 3D_DRAW_IMMD */
    ring[n++] = 1u << 3;                                /* PKCOLOR */
    ring[n++] = (3u << 16) | (3u << 4) | 4;             /* triangle list */
    ring[n++] = f32_bits(32.0f);
    ring[n++] = f32_bits(24.0f);
    ring[n++] = 0xff654321;
    ring[n++] = f32_bits(52.0f);
    ring[n++] = f32_bits(4.0f);
    ring[n++] = 0xff654321;
    ring[n++] = f32_bits(52.0f);
    ring[n++] = f32_bits(24.0f);
    ring[n++] = 0xff654321;
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);                 /* CP_RB_WPTR */
    g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, n);
    for (i = 48; i < 52; i++) {
        g_assert_cmphex(qtest_readl(qts, PIXEL(i, 22)), ==, 0xff654321);
    }
    g_assert_cmphex(qtest_readl(qts, PIXEL(34, 6)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PIXEL(10, 10)), ==, 0xff123456);
#undef PIXEL
    qtest_quit(qts);
}

/*
 * Face culling as Mesa's R100 driver uses it (radeonFrontFace,
 * radeonCullFace): with Y down, (4,4) (4,20) (20,4) is counter-clockwise for
 * FFACE_CULL_DIR. SE_CNTL bit 0 picks the front winding, bits 2:1 and 4:3
 * cull (0) or draw (3) back and front faces.
 */
static void test_rv100_3d_cull(void)
{
    static const struct {
        uint32_t se_cntl;
        bool drawn;
    } cases[] = {
        { 1 | (0u << 1) | (3u << 3), true },    /* CCW front, cull back */
        { 0 | (0u << 1) | (3u << 3), false },   /* CW front, cull back */
        { 1 | (3u << 1) | (0u << 3), false },   /* CCW front, cull front */
        { 0 | (3u << 1) | (0u << 3), true },    /* CW front, cull front */
    };
    const uint32_t tri[] = {
        f32_bits(4.0f), f32_bits(4.0f), 0xff00ff00,
        f32_bits(4.0f), f32_bits(20.0f), 0xff00ff00,
        f32_bits(20.0f), f32_bits(4.0f), 0xff00ff00,
    };
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-r100-3d=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    size_t i;

    qtest_writel(qts, mmio + 0x1c40, 0);                /* RB3D_COLOROFFSET */
    qtest_writel(qts, mmio + 0x1c48, 64);               /* RB3D_COLORPITCH */
    qtest_writel(qts, mmio + 0x26c0, 0);                /* RE_TOP_LEFT */
    qtest_writel(qts, mmio + 0x1c44, (63u << 16) | 63); /* RE_WIDTH_HEIGHT */
    qtest_writel(qts, mmio + 0x1c3c, 6u << 10);         /* RB3D_CNTL ARGB8888 */
    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        qtest_writel(qts, fb + (6 * 64 + 6) * 4, 0);
        qtest_writel(qts, mmio + 0x1c4c,                /* SE_CNTL */
                     cases[i].se_cntl | (2u << 8) | (2u << 10));
        rv100_draw_port(qts, mmio, 1u << 3,
                        (3u << 16) | (3u << 4) | 4, tri, 9);
        g_assert_cmphex(qtest_readl(qts, fb + (6 * 64 + 6) * 4), ==,
                        cases[i].drawn ? 0xff00ff00 : 0);
    }
    qtest_quit(qts);
}

/*
 * x-tiling: a point lands where the tile layouts put it.  Expected offsets
 * from Mesa 7.11 radeon_span.c radeon_ptr_4byte and radeon_ptr_2byte_8x2
 * (low terms per the AMD R5xx guide's 8x2 micro tile) and XFree86 4.3
 * radeon_mba_z32; buffers at card address 100000h, 256 pixels per line.
 */
static void test_rv100_3d_tiling(void)
{
    static const struct {
        unsigned cpp, x, y, mode;
        uint32_t offset;
    } cases[] = {
        { 2, 70, 13, 0, 0x1a8c }, { 2, 70, 13, 1, 0x15cc },
        { 2, 70, 13, 2, 0x191c }, { 2, 70, 13, 3, 0x099c },
        { 2, 201, 37, 1, 0x4bd2 }, { 2, 201, 37, 3, 0x5d32 },
        { 4, 70, 13, 0, 0x3518 }, { 4, 70, 13, 1, 0x2ad8 },
        { 4, 70, 13, 2, 0x3238 }, { 4, 70, 13, 3, 0x15b8 },
        { 4, 201, 37, 1, 0x98e4 }, { 4, 201, 37, 3, 0xb194 },
    };
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-r100-3d=on"
                                 " -global ati-vga.x-tiling=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t pt[4];
    size_t i;

    qtest_writel(qts, mmio + 0x26c0, 0);                /* RE_TOP_LEFT */
    qtest_writel(qts, mmio + 0x1c44, (255u << 16) | 255); /* RE_WIDTH_HEIGHT */
    qtest_writel(qts, mmio + 0x1c40, 0x100000);         /* RB3D_COLOROFFSET */
    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        uint32_t format = 6;                            /* ARGB8888 */
        uint32_t pitch = 256;

        if (cases[i].cpp == 2) {
            format = 4;                                 /* RGB565 */
        }

        if (cases[i].mode & 1) {
            pitch |= 1u << 16;                          /* COLOR_TILE_ENABLE */
        }
        if (cases[i].mode & 2) {
            pitch |= 1u << 17;                          /* COLOR_MICROTILE */
        }
        qtest_memset(qts, fb + 0x100000, 0, 0x10000);
        qtest_writel(qts, mmio + 0x1c3c, format << 10);  /* RB3D_CNTL */
        qtest_writel(qts, mmio + 0x1c48, pitch);        /* RB3D_COLORPITCH */
        pt[0] = f32_bits(cases[i].x);
        pt[1] = f32_bits(cases[i].y);
        pt[2] = 0xff123456;
        rv100_draw_port(qts, mmio, 1u << 3, (1u << 16) | (3u << 4) | 1, pt, 3);
        if (cases[i].cpp == 2) {
            g_assert_cmphex(qtest_readw(qts, fb + 0x100000 + cases[i].offset),
                            ==, 0x11aa);        /* 123456h in RGB565 */
        } else {
            g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + cases[i].offset),
                            ==, 0xff123456);
        }
    }

    /* 32-bit Z at 200000h with the tile bits set: (70,13) is at 14B8h. */
    qtest_memset(qts, fb + 0x200000, 0, 0x10000);
    qtest_writel(qts, mmio + 0x1c24, 0x200000);         /* RB3D_DEPTHOFFSET */
    qtest_writel(qts, mmio + 0x1c28, 0x30000 | 256);    /* RB3D_DEPTHPITCH */
    qtest_writel(qts, mmio + 0x1c2c,                    /* RB3D_ZSTENCILCNTL */
                 4 | (7u << 4) | (1u << 30));           /* 32-bit, ALWAYS */
    qtest_writel(qts, mmio + 0x1c3c, (6u << 10) | (1u << 8));
    pt[0] = f32_bits(70);
    pt[1] = f32_bits(13);
    pt[2] = f32_bits(0.5f);
    pt[3] = 0xff123456;
    rv100_draw_port(qts, mmio, (1u << 31) | (1u << 3),
                    (1u << 16) | (3u << 4) | 1, pt, 4);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200000 + 0x14b8), !=, 0);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200000 + (13 * 256 + 70) * 4),
                    ==, 0);

    /* Without them it is linear, as X.Org and Mesa use it on the RV100. */
    qtest_writel(qts, fb + 0x200000 + 0x14b8, 0);
    qtest_writel(qts, mmio + 0x1c28, 256);
    rv100_draw_port(qts, mmio, (1u << 31) | (1u << 3),
                    (1u << 16) | (3u << 4) | 1, pt, 4);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200000 + 0x14b8), ==, 0);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200000 + (13 * 256 + 70) * 4),
                    !=, 0);
    qtest_quit(qts);

    /* With x-tiling off every buffer is linear, as the CRTC reads it. */
    qts = rv100_init(RV100_ARGS " -global ati-vga.x-r100-3d=on"
                     " -global ati-vga.x-tiling=off");
    mmio = rv100_mmio(qts);
    fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) & PCI_BASE_ADDRESS_MEM_MASK;
    qtest_writel(qts, mmio + 0x26c0, 0);
    qtest_writel(qts, mmio + 0x1c44, (255u << 16) | 255);
    qtest_writel(qts, mmio + 0x1c40, 0x100000);
    qtest_writel(qts, mmio + 0x1c3c, 6u << 10);
    qtest_writel(qts, mmio + 0x1c48, 256 | (3u << 16));
    pt[0] = f32_bits(70);
    pt[1] = f32_bits(13);
    pt[2] = 0xff123456;
    rv100_draw_port(qts, mmio, 1u << 3, (1u << 16) | (3u << 4) | 1, pt, 3);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + 0x3518), ==, 0xff123456);
    qtest_quit(qts);
}

/*
 * x-tiling with CRTC_TILE_EN: the CRTC scans out a macro-tiled front
 * buffer.  Pixels sit where Mesa's radeon_ptr_4byte puts them (1024x768x32,
 * pitch 4096 bytes); CRTC_OFFSET and TILE_LINE are programmed as
 * xf86-video-ati 6.14 legacy_crtc.c does for a pan to (72, 21).
 */
static void test_rv100_tiled_scanout(void)
{
    static const struct {
        unsigned dx, dy;
        uint32_t offset;
    } probes[] = {
        { 0, 0, 0x108e0 }, { 5, 0, 0x108f4 }, { 60, 3, 0x19210 },
        { 200, 10, 0x1a740 }, { 500, 40, 0x3c570 }, { 900, 700, 0x2d7c70 },
        { 3, 11, 0x20c2c },
    };
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-tiling=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree char *tmpdir = NULL;
    g_autofree char *ppm = NULL;
    g_autoptr(GError) error = NULL;
    size_t i;

    g_assert_cmphex(rv100_int10(qts, 0x4f02, 0x4144), ==, 0x004f);
    for (i = 0; i < ARRAY_SIZE(probes); i++) {
        qtest_writel(qts, fb + probes[i].offset, 0x00102030 * (i + 1));
    }
    qtest_writel(qts, mmio + 0x224, 0x10d20);           /* CRTC_OFFSET */
    qtest_writel(qts, mmio + 0x228, (1u << 15) | 5);    /* ..._CNTL */

    tmpdir = g_dir_make_tmp("ati-rv100-tiled-XXXXXX", &error);
    g_assert_no_error(error);
    ppm = g_build_filename(tmpdir, "tiled.ppm", NULL);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    for (i = 0; i < ARRAY_SIZE(probes); i++) {
        g_assert_cmphex(rv100_ppm_pixel(ppm, probes[i].dx, probes[i].dy),
                        ==, (0x00102030 * (i + 1)) & 0xffffff);
    }

    /* A write into one 8-line band reaches the next refresh. */
    qtest_writel(qts, fb + probes[4].offset, 0x00fedcba);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 500, 40), ==, 0xfedcba);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 200, 10), ==, 0x4080c0);

    /* Without CRTC_TILE_EN the same memory is read linearly again. */
    qtest_writel(qts, fb + (26 * 1024 + 79) * 4, 0x00abcdef);
    qtest_writel(qts, mmio + 0x228, 0);
    qtest_writel(qts, mmio + 0x224, (21 * 1024 + 72) * 4);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 7, 5), ==, 0xabcdef);
    unlink(ppm);
    rmdir(tmpdir);
    qtest_quit(qts);
}

/*
 * x-tiling: the 2D engine writes and reads tiled surfaces (PITCH_OFFSET bit
 * 30, macro) where the layout puts pixels, and the tiled CRTC shows its
 * fill.  Surface at 0, 1024x768x32, pitch 4096; (72, 21) and (77, 21) sit at
 * 108E0h and 108F4h (Mesa radeon_ptr_4byte).
 */
static void rv100_2d_op(QTestState *qts, uint64_t mmio, uint32_t gmc,
                        uint32_t src_po, uint32_t dst_po, uint32_t src_yx,
                        uint32_t dst_yx, uint32_t hw)
{
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);   /* default scissor */
    qtest_writel(qts, mmio + 0x16cc, 0xffffffff);   /* DP_WRITE_MASK */
    qtest_writel(qts, mmio + 0x146c, gmc);          /* DP_GUI_MASTER_CNTL */
    qtest_writel(qts, mmio + 0x1428, src_po);       /* SRC_PITCH_OFFSET */
    qtest_writel(qts, mmio + 0x142c, dst_po);       /* DST_PITCH_OFFSET */
    qtest_writel(qts, mmio + 0x16c0, 3);            /* DP_CNTL: +x, +y */
    qtest_writel(qts, mmio + 0x1434, src_yx);       /* SRC_Y_X */
    qtest_writel(qts, mmio + 0x1438, dst_yx);       /* DST_Y_X */
    qtest_writel(qts, mmio + 0x143c, hw);           /* DST_HEIGHT_WIDTH */
}

/*
 * BRUSH_Y_X aligns the 8x8 pattern with Y in bits 12:8 (AMD R5xx guide,
 * SETTINGS BRUSH_Y_X); bits 20:16 start the line pattern and do not move
 * the fill.  A diagonal pattern, row r = 1 << r, shows the row offset.
 */
static void test_rv100_brush_align(void)
{
    const uint32_t gmc = 0x2 | (6u << 8) | (3u << 12) | 0x00f00000 |
                         (2u << 24) | 0x10000000;
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned x, y;

    qtest_writel(qts, mmio + 0x1480, 0x08040201);   /* BRUSH_DATA0 */
    qtest_writel(qts, mmio + 0x1484, 0x80402010);   /* BRUSH_DATA1 */
    qtest_writel(qts, mmio + 0x147c, 0x00ff0000);   /* brush foreground */
    qtest_writel(qts, mmio + 0x1478, 0x000000ff);   /* brush background */
    qtest_writel(qts, mmio + 0x1474, (5u << 16) | (3u << 8)); /* BRUSH_Y_X */
    rv100_2d_op(qts, mmio, gmc, 0, (4u << 22) | (0x100000 >> 10), 0, 0,
                (8u << 16) | 8);
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 8; x++) {
            g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + y * 256 + x * 4),
                            ==, x == ((y + 3) & 7) ? 0x00ff0000 : 0x000000ff);
        }
    }
    qtest_quit(qts);
}

/*
 * ROP3 00h (BLACKNESS) and FFh (WHITENESS) write every bit of a 32 bpp pixel
 * 0 or 1, the alpha byte too; XP takes a non-zero alpha in an icon bitmap
 * cleared with BLACKNESS as per-pixel alpha.
 */
static void test_rv100_black_white(void)
{
    static const struct {
        uint32_t rop;
        uint32_t px;
    } cases[] = { { 0x00, 0x00000000 }, { 0xff, 0xffffffff } };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i, x;

    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        for (x = 0; x < 5; x++) {
            qtest_writel(qts, fb + 0x100000 + x * 4, 0x12345678);
        }
        rv100_2d_op(qts, mmio, 0x2 | 0xd0 | (6u << 8) | (3u << 12) |
                    (cases[i].rop << 16) | (2u << 24) | 0x10000000,
                    0, (4u << 22) | (0x100000 >> 10), 0, 0, (1u << 16) | 4);
        for (x = 0; x < 4; x++) {
            g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + x * 4), ==,
                            cases[i].px);
        }
        g_assert_cmphex(qtest_readl(qts, fb + 0x100010), ==, 0x12345678);
    }
    qtest_quit(qts);
}

static void test_rv100_2d_tiled(void)
{
    const uint32_t tiled = (1u << 30) | (64u << 22);    /* macro, 4096 */
    const uint32_t gmc_fill = 0x2 | 0xd0 | (6u << 8) | (3u << 12) |
                              0x00f00000 | (2u << 24) | 0x10000000;
    const uint32_t gmc_copy = 0x3 | 0xf0 | (6u << 8) | (3u << 12) |
                              0x00cc0000 | (2u << 24) | 0x10000000;
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-tiling=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree char *tmpdir = NULL;
    g_autofree char *ppm = NULL;
    g_autoptr(GError) error = NULL;

    g_assert_cmphex(rv100_int10(qts, 0x4f02, 0x4144), ==, 0x004f);
    qtest_memset(qts, fb, 0, 0x40000);

    /* A 6x1 fill at (72, 21) into the tiled surface. */
    qtest_writel(qts, mmio + 0x147c, 0x00c0ffee);   /* DP_BRUSH_FRGD_CLR */
    rv100_2d_op(qts, mmio, gmc_fill, 0, tiled, 0, (21u << 16) | 72,
                (1u << 16) | 6);
    g_assert_cmphex(qtest_readl(qts, fb + 0x108e0), ==, 0x00c0ffee);
    g_assert_cmphex(qtest_readl(qts, fb + 0x108f4), ==, 0x00c0ffee);
    g_assert_cmphex(qtest_readl(qts, fb + (21 * 1024 + 72) * 4), ==, 0);

    /* The tiled CRTC, panned to (72, 21) as legacy_crtc.c does, shows it. */
    qtest_writel(qts, mmio + 0x224, 0x10d20);
    qtest_writel(qts, mmio + 0x228, (1u << 15) | 5);
    tmpdir = g_dir_make_tmp("ati-rv100-2dtile-XXXXXX", &error);
    g_assert_no_error(error);
    ppm = g_build_filename(tmpdir, "2d.ppm", NULL);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 0, 0), ==, 0xc0ffee);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 5, 0), ==, 0xc0ffee);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 6, 0), ==, 0);

    /* A blit from the tiled surface to a linear one at 200000h. */
    qtest_writel(qts, fb + 0x108e0, 0x00112233);
    rv100_2d_op(qts, mmio, gmc_copy, tiled, (64u << 22) | (0x200000 >> 10),
                (21u << 16) | 72, 0, (1u << 16) | 6);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200000), ==, 0x00112233);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200014), ==, 0x00c0ffee);

    /*
     * A two-line mono host-data blit (8x2 at (72, 21)) in one flush, inside
     * a window's scissor: the second line is a second span on the same
     * context.  (72, 22) and (79, 22) sit at 109A0h and 109BCh.
     */
    qtest_writel(qts, mmio + 0x15d8, 0x00f0f0f0);   /* DP_SRC_FRGD_CLR */
    qtest_writel(qts, mmio + 0x15dc, 0x00000000);   /* DP_SRC_BKGD_CLR */
    qtest_writel(qts, mmio + 0x16ec, (20u << 16) | 70); /* SC_TOP_LEFT */
    qtest_writel(qts, mmio + 0x16f0, (24u << 16) | 90); /* SC_BOTTOM_RIGHT */
    rv100_2d_op(qts, mmio, 0x2 | 0x8 | 0xf0 | (6u << 8) | 0x00cc0000 |
                (3u << 24) | 0x10000000, 0, tiled, 0, (21u << 16) | 72,
                (2u << 16) | 8);                    /* GMC_DST_CLIPPING */
    qtest_writel(qts, mmio + 0x17e0, 0xffffffff);   /* HOST_DATA_LAST */
    g_assert_cmphex(qtest_readl(qts, fb + 0x108fc), ==, 0x00f0f0f0);
    g_assert_cmphex(qtest_readl(qts, fb + 0x109a0), ==, 0x00f0f0f0);
    g_assert_cmphex(qtest_readl(qts, fb + 0x109bc), ==, 0x00f0f0f0);

    /* A line along y = 21 from x = 72 to 78 (end excluded), tiled. */
    qtest_memset(qts, fb, 0, 0x40000);
    qtest_writel(qts, mmio + 0x147c, 0x00a5a5a5);
    rv100_2d_op(qts, mmio, gmc_fill, 0, tiled, 0, 0, 0);
    qtest_writel(qts, mmio + 0x1600, (21u << 16) | 72); /* DST_LINE_START */
    qtest_writel(qts, mmio + 0x1604, (21u << 16) | 78); /* DST_LINE_END */
    g_assert_cmphex(qtest_readl(qts, fb + 0x108e0), ==, 0x00a5a5a5);
    g_assert_cmphex(qtest_readl(qts, fb + 0x108f4), ==, 0x00a5a5a5);

    /*
     * A line at (1000, 16) shows on a screen panned to (960, 16), at 17800h:
     * the linear place of the line is below the start of that screen.
     */
    qtest_writel(qts, mmio + 0x224, 0x17800);
    qtest_writel(qts, mmio + 0x228, 1u << 15);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 40, 0), ==, 0);
    qtest_writel(qts, mmio + 0x1600, (16u << 16) | 1000);
    qtest_writel(qts, mmio + 0x1604, (16u << 16) | 1006);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 40, 0), ==, 0xa5a5a5);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 46, 0), ==, 0);
    unlink(ppm);
    rmdir(tmpdir);
    qtest_quit(qts);
}

/*
 * A tiled surface in the PCI GART has the layout of one in VRAM: Mesa 7.0's
 * r100 driver keeps textures there.
 */
static void test_rv100_2d_gart_tiled(void)
{
    const uint32_t gmc_copy = 0x3 | 0xf0 | (6u << 8) | (3u << 12) |
                              0x00cc0000 | (2u << 24) | 0x10000000;
    const uint32_t size = 64 * 32 * 4;
    static const uint32_t tile[] = { 1u << 30, 1u << 31, 3u << 30 };
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-tiling=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree uint8_t *linear = g_malloc(size);
    g_autofree uint8_t *vram = g_malloc(size);
    g_autofree uint8_t *gart = g_malloc(size);

    rv100_cp_setup(qts, mmio, 0);
    for (unsigned i = 0; i < size; i += 4) {
        stl_le_p(linear + i, 0x01000000 + i);
    }
    qtest_memwrite(qts, fb + 0x100000, linear, size);
    for (unsigned i = 0; i < ARRAY_SIZE(tile); i++) {
        uint32_t po = tile[i] | 4u << 22;

        rv100_2d_op(qts, mmio, gmc_copy, 4u << 22 | 0x100000 >> 10,
                    po | 0x200000 >> 10, 0, 0, 32u << 16 | 64);
        rv100_2d_op(qts, mmio, gmc_copy, 4u << 22 | 0x100000 >> 10,
                    po | RV100_GART >> 10, 0, 0, 32u << 16 | 64);
        qtest_memread(qts, fb + 0x200000, vram, size);
        qtest_memread(qts, RV100_PAGES, gart, size);
        g_assert_true(memcmp(vram, linear, size));
        g_assert_cmpmem(gart, size, vram, size);

        qtest_memset(qts, fb + 0x300000, 0, size);
        rv100_2d_op(qts, mmio, gmc_copy, po | RV100_GART >> 10,
                    4u << 22 | 0x300000 >> 10, 0, 0, 32u << 16 | 64);
        qtest_memread(qts, fb + 0x300000, vram, size);
        g_assert_cmpmem(vram, size, linear, size);
    }
    qtest_quit(qts);
}

/*
 * A pitch of 0 repeats the first line of the source, and a rectangle may lie
 * past the pitch: so Mesa 7.0's r100 driver loads the small mipmap levels.
 */
static void test_rv100_2d_pitch(void)
{
    const uint32_t gmc_copy = 0x3 | 0xf0 | (6u << 8) | (3u << 12) |
                              0x00cc0000 | (2u << 24) | 0x10000000;
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;

    rv100_cp_setup(qts, mmio, 0);
    qtest_writel(qts, fb + 0x100000, 0x11223344);
    qtest_writel(qts, fb + 0x100004, 0x55667788);
    rv100_2d_op(qts, mmio, gmc_copy, 0x100000 >> 10,
                1u << 22 | RV100_GART >> 10, 0, 16, 2u << 16 | 2);
    for (unsigned i = 0; i < 64; i++) {
        uint32_t v = i == 16 || i == 32 ? 0x11223344 :
                     i == 17 || i == 33 ? 0x55667788 : 0;

        g_assert_cmphex(qtest_readl(qts, RV100_PAGES + i * 4), ==, v);
    }
    qtest_quit(qts);
}

/*
 * The overlay: a 4x2 picture in YUY2 at its own size in a window at (100, 50),
 * whose graphics pixels have the key colour but for one.  The colour matrix
 * has its reset values.
 */
static void test_rv100_overlay(void)
{
    static const struct {
        uint16_t reg;
        uint32_t value;
    } setup[] = {
        { 0x0400, 50u << 16 | 100 }, { 0x0404, 51u << 16 | 103 },
        { 0x0410, 1 },
        { 0x0424, 1u << 20 },                       /* V_INC */
        { 0x0428, 2u << 20 }, { 0x042c, 2u << 20 }, /* V_ACCUM_INIT */
        { 0x0430, 1u << 16 | 0xfff }, { 0x0434, 0 },
        { 0x043c, 0 },
        { 0x0440, 0x200000 }, { 0x0460, 64 },       /* VID_BUF0, PITCH0 */
        { 0x0480, 0x08001000 },                     /* H_INC: UV, Y */
        { 0x0484, 1 | 1 << 8 },                     /* STEP_BY */
        { 0x0488, 3u << 28 }, { 0x048c, 3u << 28 }, /* H_ACCUM_INIT */
        { 0x0494, 3 }, { 0x0498, 1 }, { 0x049c, 1 },
        { 0x04a0, 0xf },                            /* FILTER_CNTL */
        { 0x04ec, 0x00102030 }, { 0x04f0, 0x00102030 },
        { 0x04f4, 1u | 2u << 4 | 1u << 8 },         /* KEY_CNTL */
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree char *tmpdir = NULL;
    g_autofree char *ppm = NULL;
    g_autoptr(GError) error = NULL;

    g_assert_cmphex(rv100_int10(qts, 0x4f02, 0x4144), ==, 0x004f);
    for (unsigned i = 0; i < 16; i++) {
        qtest_writel(qts, fb + ((48 + i / 8) * 1024 + 98 + i % 8) * 4, 0);
        qtest_writel(qts, fb + ((50 + i / 8) * 1024 + 98 + i % 8) * 4,
                     0x00102030);
    }
    qtest_writel(qts, fb + (50 * 1024 + 102) * 4, 0x00445566);
    qtest_writel(qts, fb + 0x200000, 0x80eb8010);   /* black, white */
    qtest_writel(qts, fb + 0x200004, 0x80108010);
    qtest_writel(qts, fb + 0x200040, 0xf0515a51);   /* red */
    qtest_writel(qts, fb + 0x200044, 0xf0515a51);
    for (unsigned i = 0; i < ARRAY_SIZE(setup); i++) {
        qtest_writel(qts, mmio + setup[i].reg, setup[i].value);
    }
    qtest_writel(qts, mmio + 0x0420, 0x41000b00);   /* enable, YUY2 */
    /* The release of the lock takes effect with the next vertical blank. */
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0410) & 8, ==, 8);
    qtest_writel(qts, mmio + 0x0410, 0);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0410) & 0x10, ==, 0);
    qtest_clock_step(qts, 20 * 1000 * 1000);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x0410) & 0x10, ==, 0x10);

    tmpdir = g_dir_make_tmp("ati-rv100-overlay-XXXXXX", &error);
    g_assert_no_error(error);
    ppm = g_build_filename(tmpdir, "overlay.ppm", NULL);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 99, 50), ==, 0x102030);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 100, 50), ==, 0x000000);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 101, 50), ==, 0xffffff);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 102, 50), ==, 0x445566);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 103, 50), ==, 0x000000);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 104, 50), ==, 0x102030);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 102, 51) >> 16, >=, 0xfe);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 102, 51) & 0xffff, ==, 0);

    qtest_writel(qts, mmio + 0x0420, 0);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 101, 50), ==, 0x102030);
    unlink(ppm);
    rmdir(tmpdir);
    qtest_quit(qts);
}

/*
 * A tiled line to an address outside MC_FB_LOCATION draws nothing.  6 GB of
 * RAM put a wrong mark past the first block of the dirty bitmap (8 GB).
 */
static void test_rv100_2d_tiled_line_past_vram(void)
{
    const uint32_t gmc_fill = 0x2 | 0xd0 | (6u << 8) | (3u << 12) |
                              0x00f00000 | (2u << 24) | 0x10000000;
    const uint32_t outside = (1u << 30) | (4u << 22) | (0xfc000000 >> 10);
    QTestState *qts = rv100_init(RV100_ARGS " -m 6G");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;

    qtest_memset(qts, fb, 0, 0x4000);
    qtest_writel(qts, mmio + 0x147c, 0x00a5a5a5);   /* DP_BRUSH_FRGD_CLR */
    rv100_2d_op(qts, mmio, gmc_fill, 0, outside, 0, 0, 0);
    qtest_writel(qts, mmio + 0x1600, 0);            /* DST_LINE_START */
    qtest_writel(qts, mmio + 0x1604, (21u << 16) | 78); /* DST_LINE_END */
    for (unsigned i = 0; i < 0x4000; i += 4) {
        g_assert_cmphex(qtest_readl(qts, fb + i), ==, 0);
    }
    qtest_quit(qts);
}

/*
 * The 2D engine reaches linear surfaces in the PCI GART aperture as X.Org's
 * KMS driver keeps its pixmaps on a card with 32 MB of VRAM or less
 * (xf86-video-ati radeon_kms.c): a copy from GART memory to VRAM, from VRAM
 * to GART memory, and a fill into GART memory.  Pitch 256 bytes; the GART
 * surface starts at E000_0400h (RAM 200400h).
 */
static void test_rv100_2d_gart(void)
{
    const uint32_t gmc_fill = 0x2 | 0xd0 | (6u << 8) | (3u << 12) |
                              0x00f00000 | (2u << 24) | 0x10000000;
    const uint32_t gmc_copy = 0x3 | 0xf0 | (6u << 8) | (3u << 12) |
                              0x00cc0000 | (2u << 24) | 0x10000000;
    const uint32_t gart_po = (4u << 22) | ((RV100_GART + 0x400) >> 10);
    const uint32_t vram_po = (4u << 22) | (0x100000 >> 10);
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i;

    rv100_cp_setup(qts, mmio, 0);
    qtest_memset(qts, fb + 0x100000, 0, 0x1000);
    for (i = 0; i < 4; i++) {
        qtest_writel(qts, RV100_PAGES + 0x400 + i * 4, 0x00100000 * (i + 1));
        qtest_writel(qts, RV100_PAGES + 0x500 + i * 4, 0x00000100 * (i + 1));
    }

    /* 4x2 at (0, 0) of the GART surface to (8, 1) in VRAM. */
    rv100_2d_op(qts, mmio, gmc_copy, gart_po, vram_po, 0, (1u << 16) | 8,
                (2u << 16) | 4);
    for (i = 0; i < 4; i++) {
        g_assert_cmphex(qtest_readl(qts, fb + 0x100120 + i * 4), ==,
                        0x00100000 * (i + 1));
        g_assert_cmphex(qtest_readl(qts, fb + 0x100220 + i * 4), ==,
                        0x00000100 * (i + 1));
    }
    g_assert_cmphex(qtest_readl(qts, fb + 0x100130), ==, 0);

    /* Back from VRAM (8, 1) to (2, 3) of the GART surface. */
    rv100_2d_op(qts, mmio, gmc_copy, vram_po, gart_po, (1u << 16) | 8,
                (3u << 16) | 2, (1u << 16) | 4);
    for (i = 0; i < 4; i++) {
        g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x708 + i * 4), ==,
                        0x00100000 * (i + 1));
    }
    g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x704), ==, 0);

    /* A 3x1 fill at (1, 4) of the GART surface. */
    qtest_writel(qts, mmio + 0x147c, 0x00c0ffee);   /* DP_BRUSH_FRGD_CLR */
    rv100_2d_op(qts, mmio, gmc_fill, 0, gart_po, 0, (4u << 16) | 1,
                (1u << 16) | 3);
    g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x800), ==, 0);
    for (i = 1; i < 4; i++) {
        g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x800 + i * 4), ==,
                        0x00c0ffee);
    }
    g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x810), ==, 0);
    qtest_quit(qts);
}

/*
 * The source colour key as ati2dvag sets it for a transparent blit:
 * CLR_CMP_CNTL 01000004h (CLR_CMP_SRC source, CMP_EQ_COLOR), key FF00FFh,
 * which on a Radeon keeps the key pixels off the destination; 5 draws only
 * them.  The control has no GMC_CLR_CMP_CNTL_DIS, which would clear the key.
 */
static void test_rv100_clr_cmp(void)
{
    const uint32_t gmc = 0x3 | 0xf0 | (6u << 8) | (3u << 12) | 0x00cc0000 |
                         (2u << 24);
    static const uint32_t src[3] = { 0x00ff00ff, 0x00123456, 0x00ff00ff };
    static const struct {
        uint32_t cntl;
        uint32_t dst[3];
    } cases[] = {
        { 0x01000004, { 0x00abcdef, 0x00123456, 0x00abcdef } },
        { 0x01000005, { 0x00ff00ff, 0x00abcdef, 0x00ff00ff } },
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i, x;

    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        for (x = 0; x < 3; x++) {
            qtest_writel(qts, fb + 0x200000 + x * 4, src[x]);
            qtest_writel(qts, fb + 0x100000 + x * 4, 0x00abcdef);
        }
        qtest_writel(qts, mmio + 0x15c4, 0x00ff00ff);   /* CLR_CMP_CLR_SRC */
        qtest_writel(qts, mmio + 0x15cc, 0x00ffffff);   /* CLR_CMP_MASK */
        qtest_writel(qts, mmio + 0x15c0, cases[i].cntl); /* CLR_CMP_CNTL */
        rv100_2d_op(qts, mmio, gmc, (4u << 22) | (0x200000 >> 10),
                    (4u << 22) | (0x100000 >> 10), 0, 0, (1u << 16) | 3);
        for (x = 0; x < 3; x++) {
            g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + x * 4), ==,
                            cases[i].dst[x]);
        }
    }
    qtest_quit(qts);
}

/*
 * GMC words of the tests below at 32 bpp, without the bits that clear the
 * colour compare (28) and open the masks (30).
 */
#define RV100_GMC32(brush, rop) \
    (0x2u | (brush) << 4 | (6u << 8) | (3u << 12) | (rop) << 16 | (2u << 24))
#define RV100_PO256(offset)     ((4u << 22) | (offset) >> 10)
#define RV100_YX(y, x)          ((uint32_t)(y) << 16 | ((x) & 0xffff))

static uint32_t rv100_px(QTestState *qts, uint64_t fb, int x, int y)
{
    return qtest_readl(qts, fb + 0x100000 + y * 256 + x * 4);
}

/*
 * DP_WRITE_MASK keeps the bits that are 0 for fills and copies.  Bit 30 of
 * DP_GUI_MASTER_CNTL sets it and CLR_CMP_MASK to all ones (R5xx guide,
 * GMC_WR_MSK_DIS), which ati2dvag relies on.
 */
static void test_rv100_write_mask(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i;

    for (i = 0; i < 4; i++) {
        qtest_writel(qts, fb + 0x100000 + i * 4, 0x11223344);
        qtest_writel(qts, fb + 0x200000 + i * 4, 0xaabbccdd);
    }
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);   /* default scissor */
    qtest_writel(qts, mmio + 0x146c, RV100_GMC32(13, 0xf0));
    qtest_writel(qts, mmio + 0x142c, RV100_PO256(0x100000));
    qtest_writel(qts, mmio + 0x16cc, 0x0000ff0f);   /* DP_WRITE_MASK */
    qtest_writel(qts, mmio + 0x147c, 0x55667788);
    qtest_writel(qts, mmio + 0x1438, 0);
    qtest_writel(qts, mmio + 0x143c, RV100_YX(1, 1));
    g_assert_cmphex(rv100_px(qts, fb, 0, 0), ==, 0x11227748);

    qtest_writel(qts, mmio + 0x146c, RV100_GMC32(15, 0xcc) | 1);
    qtest_writel(qts, mmio + 0x1428, RV100_PO256(0x200000));
    qtest_writel(qts, mmio + 0x1434, 0);
    qtest_writel(qts, mmio + 0x1438, 1);
    qtest_writel(qts, mmio + 0x143c, RV100_YX(1, 1));
    g_assert_cmphex(rv100_px(qts, fb, 1, 0), ==, 0x1122cc4d);

    qtest_writel(qts, mmio + 0x15cc, 0x00ffffff);
    qtest_writel(qts, mmio + 0x146c, RV100_GMC32(13, 0xf0) | 1u << 30);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x16cc), ==, 0xffffffff);
    g_assert_cmphex(qtest_readl(qts, mmio + 0x15cc), ==, 0xffffffff);
    qtest_writel(qts, mmio + 0x1438, 2);
    qtest_writel(qts, mmio + 0x143c, RV100_YX(1, 1));
    g_assert_cmphex(rv100_px(qts, fb, 2, 0), ==, 0x55667788);
    g_assert_cmphex(rv100_px(qts, fb, 3, 0), ==, 0x11223344);
    qtest_quit(qts);
}

/*
 * Brush type 10, an 8x8 pattern in the destination's format: PAINT_MULTI
 * brings 16 dwords per byte of a pixel (R5xx guide, BRUSH_PACKET) and
 * BRUSH_Y_X, here 2 lines and 1 pixel into the pattern.  Pattern pixel n has
 * the value n + 1.
 */
static void test_rv100_cp_colour_brush(void)
{
    static const struct {
        unsigned type, bypp;
    } formats[] = { { 2, 1 }, { 4, 2 }, { 6, 4 } };
    unsigned f, i, x, y;

    for (f = 0; f < ARRAY_SIZE(formats); f++) {
        QTestState *qts = rv100_init(RV100_ARGS);
        uint64_t mmio = rv100_mmio(qts);
        uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                      PCI_BASE_ADDRESS_MEM_MASK;
        unsigned bypp = formats[f].bypp, per = 4 / bypp, n = 0;
        uint32_t ring[80];

        qtest_memset(qts, fb + 0x100000, 0, 0x1000);
        qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
        rv100_cp_setup(qts, mmio, 8);
        ring[n++] = 0xc0009a00 | (16 * bypp + 4) << 16;
        ring[n++] = 0x2 | (10u << 4) | (formats[f].type << 8) | (3u << 12) |
                    0x00f00000 | (2u << 24) | 0xd0000000;
        ring[n++] = RV100_PO256(0x100000);
        for (i = 0; i < 16 * bypp; i++) {
            uint32_t v = 0;

            for (x = 0; x < per; x++) {
                v |= (i * per + x + 1) << (x * bypp * 8);
            }
            ring[n++] = v;
        }
        ring[n++] = RV100_YX(0, 2 << 8 | 1);        /* BRUSH_Y_X */
        ring[n++] = 0;                              /* x 0, y 0 */
        ring[n++] = RV100_YX(10, 9);                /* 10 wide, 9 high */
        rv100_put_dwords(qts, RV100_PAGES, ring, n);
        qtest_writel(qts, mmio + 0x714, n);
        g_assert_cmpuint(qtest_readl(qts, mmio + 0x710), ==, n);

        for (y = 0; y < 10; y++) {
            for (x = 0; x < 11; x++) {
                uint32_t v = qtest_readl(qts, fb + 0x100000 + y * 256 +
                                         (x * bypp & ~3)) >>
                             (x * bypp % 4 * 8);

                v &= (1ull << (bypp * 8)) - 1;
                g_assert_cmphex(v, ==, x < 10 && y < 9 ?
                                ((y + 2) % 8) * 8 + (x + 1) % 8 + 1 : 0);
            }
        }
        qtest_quit(qts);
    }
}

/*
 * A leave-alone pattern masks the pixels for an operation without a pattern
 * too: Dn (55h) and WHITENESS through the bits 0 and 2 of each line.
 */
static void test_rv100_brush_masks(void)
{
    static const struct {
        unsigned rop;
        uint32_t set;
    } cases[] = { { 0x55, 0xffeeddcc }, { 0xff, 0xffffffff }, { 0x00, 0 } };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i, x;

    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    qtest_writel(qts, mmio + 0x1480, 0x05050505);
    qtest_writel(qts, mmio + 0x1484, 0x05050505);
    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        for (x = 0; x < 9; x++) {
            qtest_writel(qts, fb + 0x100000 + x * 4, 0x00112233);
        }
        qtest_writel(qts, mmio + 0x146c, RV100_GMC32(1, cases[i].rop) |
                     1u << 30);
        qtest_writel(qts, mmio + 0x142c, RV100_PO256(0x100000));
        qtest_writel(qts, mmio + 0x1438, 0);
        qtest_writel(qts, mmio + 0x143c, RV100_YX(1, 8));
        for (x = 0; x < 9; x++) {
            uint32_t want = 0x00112233;

            if (x == 0 || x == 2) {
                want = cases[i].set;
            }
            g_assert_cmphex(rv100_px(qts, fb, x, 0), ==, want);
        }
    }
    qtest_quit(qts);
}

/*
 * POLYSCANLINES brings the number of scans after its settings, and per scan
 * the number of segments, height and top, and the segments' ends (R5xx guide
 * 6.2.2.5); PLY_NEXTSCAN draws one more.
 */
static void test_rv100_cp_polyscanlines(void)
{
    static const char *const want[] = {
        "..##..###.",
        "..##..###.",
        ".#........",
        "...####...",
        "..........",
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[20];
    unsigned n = 0;
    int x, y;

    qtest_memset(qts, fb + 0x100000, 0, 0x1000);
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    rv100_cp_setup(qts, mmio, 8);
    ring[n++] = 0xc00a9800;
    ring[n++] = 0x52f036d2;
    ring[n++] = RV100_PO256(0x100000);
    ring[n++] = 0x00abcdef;
    ring[n++] = 2;
    ring[n++] = 2;
    ring[n++] = 2u << 16 | 0;
    ring[n++] = 4u << 16 | 2;
    ring[n++] = 9u << 16 | 6;
    ring[n++] = 1;
    ring[n++] = 1u << 16 | 2;
    ring[n++] = 2u << 16 | 1;
    ring[n++] = 0xc0011d00;
    ring[n++] = 1u << 16 | 3;
    ring[n++] = 7u << 16 | 3;
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);
    for (y = 0; y < ARRAY_SIZE(want); y++) {
        for (x = 0; x < 10; x++) {
            g_assert_cmphex(rv100_px(qts, fb, x, y), ==,
                            want[y][x] == '#' ? 0x00abcdef : 0);
        }
    }
    qtest_quit(qts);
}

/*
 * Host data draws when it fills the rectangle, without HOST_DATA_LAST: three
 * colour pixels, then three byte-aligned mono lines in one dword, each before
 * the next GMC.  HOST_DATA_LAST at the end of each line does not end the
 * rectangle.
 */
static void test_rv100_host_data_end(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned x, y;

    qtest_memset(qts, fb + 0x100000, 0, 0x1000);
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    qtest_writel(qts, mmio + 0x16c0, 3);            /* DP_CNTL: +x, +y */
    qtest_writel(qts, mmio + 0x146c, 0x53cc36f2);   /* colour, host data */
    qtest_writel(qts, mmio + 0x142c, RV100_PO256(0x100000));
    qtest_writel(qts, mmio + 0x1438, 0);
    qtest_writel(qts, mmio + 0x143c, RV100_YX(1, 3));
    for (x = 0; x < 3; x++) {
        qtest_writel(qts, mmio + 0x17c0 + x * 4, 0x00aabb00 + x);
    }
    for (x = 0; x < 4; x++) {
        g_assert_cmphex(rv100_px(qts, fb, x, 0), ==,
                        x < 3 ? 0x00aabb00 + x : 0);
    }
    qtest_writel(qts, mmio + 0x146c, 0x54cc46f2);   /* mono, byte-aligned */
    qtest_writel(qts, mmio + 0x15d8, 0x00f0f0f0);
    qtest_writel(qts, mmio + 0x15dc, 0x00010101);
    qtest_writel(qts, mmio + 0x1438, RV100_YX(1, 0));
    qtest_writel(qts, mmio + 0x143c, RV100_YX(3, 5));
    qtest_writel(qts, mmio + 0x17c0, 0x00150a11);
    for (y = 0; y < 3; y++) {
        for (x = 0; x < 6; x++) {
            g_assert_cmphex(rv100_px(qts, fb, x, y + 1), ==,
                            x == 5 ? 0 : 0x00150a11 >> (y * 8 + x) & 1 ?
                            0x00f0f0f0 : 0x00010101);
        }
    }
    qtest_writel(qts, mmio + 0x146c, 0x53cc46fa);   /* mono, clipped */
    qtest_writel(qts, mmio + 0x16ec, RV100_YX(4, 0));
    qtest_writel(qts, mmio + 0x16f0, RV100_YX(7, 8));
    qtest_writel(qts, mmio + 0x1438, RV100_YX(4, 0));
    qtest_writel(qts, mmio + 0x143c, RV100_YX(3, 32));
    for (y = 0; y < 3; y++) {
        qtest_writel(qts, mmio + 0x17e0, 0x5a << y);
    }
    for (y = 0; y < 3; y++) {
        for (x = 0; x < 9; x++) {
            g_assert_cmphex(rv100_px(qts, fb, x, y + 4), ==,
                            x == 8 ? 0 : 0x5a << y >> x & 1 ?
                            0x00f0f0f0 : 0x00010101);
        }
    }
    /* Data for a source that is not the host data draws nothing. */
    qtest_writel(qts, mmio + 0x1438, RV100_YX(8, 0));
    qtest_writel(qts, mmio + 0x143c, RV100_YX(8, 64));
    qtest_writel(qts, mmio + 0x146c, 0x52cc36f2);
    for (y = 0; y < 64; y++) {
        qtest_writel(qts, mmio + 0x17c0, 0xffffffff);
    }
    g_assert_cmphex(rv100_px(qts, fb, 0, 8), ==, 0);
    qtest_quit(qts);
}

/*
 * CLR_CMP_CNTL beyond the source key: CMP_ENABLE (25:24) selects the
 * destination compare (0), the source compare (1) or both (2), CLR_CMP_DST 4
 * preserves the pixels that equal the reference and 5 the others, and
 * CLR_CMP_SRC 7 flips the pixels that equal the key (R5xx guide,
 * TRANS_BITBLT).  The source is compared for a raster operation without a
 * source too, if there is one (RAGE 128 SDK, p. 4-7).
 */
static void test_rv100_clr_cmp_dst(void)
{
    static const uint32_t src[4] = { 0x0a, 0x0a, 0x0b, 0x0b };
    static const uint32_t dst[4] = { 0x01, 0x02, 0x01, 0x02 };
    static const struct {
        uint32_t cntl;
        uint32_t want[4];
        uint32_t gmc;
    } cases[] = {
        { 0x00000400, { 0x01, 0x0a, 0x01, 0x0b } },
        { 0x00000500, { 0x0a, 0x02, 0x0b, 0x02 } },
        { 0x00000100, { 0x01, 0x02, 0x01, 0x02 } },
        { 0x00000004, { 0x0a, 0x0a, 0x0b, 0x0b } },
        { 0x01000400, { 0x0a, 0x0a, 0x0b, 0x0b } },
        { 0x02000404, { 0x01, 0x02, 0x01, 0x0b } },
        { 0x01000007, { 0xfa, 0xfa, 0x0b, 0x0b } },
        { 0x01000004, { 0x01, 0x02, 0, 0 }, RV100_GMC32(15, 0x00) | 1 },
        { 0x01000005, { 0, 0, 0x01, 0x02 }, RV100_GMC32(15, 0x00) | 1 },
        { 0x01000004, { 0x01, 0x02, ~0x01, ~0x02 }, RV100_GMC32(15, 0x55) | 1 },
        { 0x01000004, { 0, 0, 0, 0 },
          (RV100_GMC32(15, 0x00) | 1) & ~(7u << 24) },
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i, x;

    qtest_writel(qts, mmio + 0x15c4, 0x0a);         /* CLR_CMP_CLR_SRC */
    qtest_writel(qts, mmio + 0x15c8, 0x01);         /* CLR_CMP_CLR_DST */
    qtest_writel(qts, mmio + 0x15cc, 0x00ffffff);   /* CLR_CMP_MASK */
    qtest_writel(qts, mmio + 0x15d8, 0xf0);         /* DP_SRC_FRGD_CLR */
    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        for (x = 0; x < 4; x++) {
            qtest_writel(qts, fb + 0x200000 + x * 4, src[x]);
            qtest_writel(qts, fb + 0x100000 + x * 4, dst[x]);
        }
        qtest_writel(qts, mmio + 0x15c0, cases[i].cntl);
        rv100_2d_op(qts, mmio, cases[i].gmc ?: RV100_GMC32(15, 0xcc) | 1,
                    RV100_PO256(0x200000), RV100_PO256(0x100000), 0, 0,
                    RV100_YX(1, 4));
        for (x = 0; x < 4; x++) {
            g_assert_cmphex(rv100_px(qts, fb, x, 0), ==, cases[i].want[x]);
        }
    }
    qtest_quit(qts);
}

static void rv100_line(QTestState *qts, uint64_t mmio, uint32_t from,
                       uint32_t to)
{
    qtest_writel(qts, mmio + 0x1600, from);         /* DST_LINE_START */
    qtest_writel(qts, mmio + 0x1604, to);           /* DST_LINE_END */
}

static void rv100_line_setup(QTestState *qts, uint64_t mmio, uint64_t fb,
                             uint32_t gmc)
{
    qtest_memset(qts, fb + 0x100000, 0, 0x4000);
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    qtest_writel(qts, mmio + 0x146c, gmc | 1u << 30);
    qtest_writel(qts, mmio + 0x142c, RV100_PO256(0x100000));
    qtest_writel(qts, mmio + 0x147c, 0x00c0c0c0);
}

/*
 * DST_LINE_START/END: the last pixel is left out, a line midway between two
 * pixels steps when it goes up and not when it goes down (xf86-video-ati's
 * miSetZeroLineBias), and the raster operation and the write mask apply.
 */
static void test_rv100_lines(void)
{
    static const struct {
        int x0, y0, x1, y1;
        int at[4][2];
    } lines[] = {
        /* Slope 1/2 down and up, to the right and to the left. */
        { 8, 8, 12, 10, { { 8, 8 }, { 9, 8 }, { 10, 9 }, { 11, 9 } } },
        { 8, 8, 12, 6, { { 8, 8 }, { 9, 7 }, { 10, 7 }, { 11, 6 } } },
        { 8, 8, 4, 10, { { 8, 8 }, { 7, 8 }, { 6, 9 }, { 5, 9 } } },
        { 8, 8, 4, 6, { { 8, 8 }, { 7, 7 }, { 6, 7 }, { 5, 6 } } },
        /* Slope 2. */
        { 8, 8, 10, 12, { { 8, 8 }, { 8, 9 }, { 9, 10 }, { 9, 11 } } },
        { 8, 8, 10, 4, { { 8, 8 }, { 9, 7 }, { 9, 6 }, { 10, 5 } } },
        { 8, 8, 6, 12, { { 8, 8 }, { 8, 9 }, { 7, 10 }, { 7, 11 } } },
        { 8, 8, 12, 8, { { 8, 8 }, { 9, 8 }, { 10, 8 }, { 11, 8 } } },
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i, j, n;
    int x, y;

    for (i = 0; i < ARRAY_SIZE(lines); i++) {
        rv100_line_setup(qts, mmio, fb, RV100_GMC32(13, 0xf0));
        rv100_line(qts, mmio, RV100_YX(lines[i].y0, lines[i].x0),
                   RV100_YX(lines[i].y1, lines[i].x1));
        for (j = 0; j < 4; j++) {
            g_assert_cmphex(rv100_px(qts, fb, lines[i].at[j][0],
                                     lines[i].at[j][1]), ==, 0x00c0c0c0);
        }
        for (n = 0, y = 0; y < 16; y++) {
            for (x = 0; x < 16; x++) {
                n += rv100_px(qts, fb, x, y) != 0;
            }
        }
        g_assert_cmpuint(n, ==, 4);
    }

    /* DPa (A0h) and Dn (55h) over 00f0f0f0, the second behind a mask. */
    rv100_line_setup(qts, mmio, fb, RV100_GMC32(13, 0xa0));
    qtest_writel(qts, fb + 0x100000, 0x00f0f0f0);
    qtest_writel(qts, fb + 0x100004, 0x00f0f0f0);
    rv100_line(qts, mmio, RV100_YX(0, 0), RV100_YX(0, 1));
    g_assert_cmphex(rv100_px(qts, fb, 0, 0), ==, 0x00c0c0c0);
    qtest_writel(qts, mmio + 0x146c, RV100_GMC32(13, 0x55));
    qtest_writel(qts, mmio + 0x16cc, 0x000000ff);
    rv100_line(qts, mmio, RV100_YX(0, 1), RV100_YX(0, 2));
    g_assert_cmphex(rv100_px(qts, fb, 1, 0), ==, 0x00f0f00f);
    g_assert_cmphex(rv100_px(qts, fb, 2, 0), ==, 0);
    qtest_quit(qts);
}

/*
 * The pens, brush types 6 and 7: 32 pixels from the least significant bit of
 * BRUSH_DATA0 on, along the line whatever its direction, from the phase in
 * DST_LINE_PATCOUNT or BRUSH_Y_X bits 20:16.  Type 7 leaves the background
 * alone.  The lines of one POLYLINE continue the pattern.
 */
static void test_rv100_pens(void)
{
    const uint32_t pat = 0x000f0f35;
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    uint32_t ring[16];
    unsigned i, n = 0;

    rv100_line_setup(qts, mmio, fb, RV100_GMC32(6, 0xf0) | 1u << 14);
    qtest_writel(qts, mmio + 0x1478, 0x00000040);   /* background */
    qtest_writel(qts, mmio + 0x1480, pat);
    qtest_writel(qts, mmio + 0x1600, RV100_YX(0, 0));
    qtest_writel(qts, mmio + 0x1608, 5);            /* DST_LINE_PATCOUNT */
    qtest_writel(qts, mmio + 0x1604, RV100_YX(0, 40));
    for (i = 0; i < 40; i++) {
        g_assert_cmphex(rv100_px(qts, fb, i, 0), ==,
                        pat >> ((i + 5) % 32) & 1 ? 0x00c0c0c0 : 0x40);
    }
    g_assert_cmphex(rv100_px(qts, fb, 40, 0), ==, 0);

    qtest_memset(qts, fb + 0x100000, 0, 0x4000);
    qtest_writel(qts, mmio + 0x146c, RV100_GMC32(7, 0xf0) | 1u << 30);
    qtest_writel(qts, mmio + 0x1608, 0);
    rv100_line(qts, mmio, RV100_YX(16, 3), RV100_YX(0, 3));     /* upwards */
    for (i = 0; i < 16; i++) {
        g_assert_cmphex(rv100_px(qts, fb, 3, 16 - i), ==,
                        pat >> i & 1 ? 0x00c0c0c0 : 0);
    }

    qtest_memset(qts, fb + 0x100000, 0, 0x4000);
    rv100_cp_setup(qts, mmio, 8);
    ring[n++] = 0xc0079500;                         /* POLYLINE */
    ring[n++] = RV100_GMC32(7, 0xf0) | 3u << 30;
    ring[n++] = RV100_PO256(0x100000);
    ring[n++] = 0x00c0c0c0;
    ring[n++] = pat;
    ring[n++] = RV100_YX(1, 0);                     /* BRUSH_Y_X */
    ring[n++] = RV100_YX(0, 0);
    ring[n++] = RV100_YX(0, 6);
    ring[n++] = RV100_YX(10, 6);
    rv100_put_dwords(qts, RV100_PAGES, ring, n);
    qtest_writel(qts, mmio + 0x714, n);
    for (i = 0; i < 16; i++) {
        g_assert_cmphex(rv100_px(qts, fb, MIN(i, 6), i > 6 ? i - 6 : 0), ==,
                        pat >> (i + 1) & 1 ? 0x00c0c0c0 : 0);
    }
    qtest_quit(qts);
}

/* A line reaches a surface in the PCI GART too. */
static void test_rv100_line_gart(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i;

    rv100_cp_setup(qts, mmio, 0);
    rv100_line_setup(qts, mmio, fb, RV100_GMC32(13, 0xf0));
    qtest_writel(qts, mmio + 0x142c, (4u << 22) | (RV100_GART + 0x400) >> 10);
    rv100_line(qts, mmio, RV100_YX(0, 1), RV100_YX(3, 4));
    for (i = 0; i < 3; i++) {
        g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x404 + i * 260), ==,
                        0x00c0c0c0);
    }
    g_assert_cmphex(qtest_readl(qts, RV100_PAGES + 0x404 + 3 * 260), ==, 0);
    qtest_quit(qts);
}

/*
 * SRC_SC_BOTTOM_RIGHT cuts what a copy reads, as an exclusive corner; a
 * scissor edge left of or above the surface is a sign and a magnitude
 * (xf86-video-ati RADEONSetClippingRectangle); and DP_GUI_MASTER_CNTL turns
 * the drawing direction back to right and down.
 */
static void test_rv100_clip_and_direction(void)
{
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned x, y;

    qtest_memset(qts, fb + 0x100000, 0, 0x4000);
    qtest_memset(qts, fb + 0x200000, 0x5a, 0x4000);
    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    qtest_writel(qts, mmio + 0x16c0, 0);            /* DP_CNTL: left, up */
    qtest_writel(qts, mmio + 0x146c, RV100_GMC32(15, 0xcc) | 1u << 30 | 0xd);
    qtest_writel(qts, mmio + 0x142c, RV100_PO256(0x100000));
    qtest_writel(qts, mmio + 0x1428, RV100_PO256(0x200000));
    qtest_writel(qts, mmio + 0x16f4, RV100_YX(5, 9));   /* source corner */
    qtest_writel(qts, mmio + 0x16ec, RV100_YX(0x8004, 0x8004));
    qtest_writel(qts, mmio + 0x16f0, RV100_YX(16, 7));
    qtest_writel(qts, mmio + 0x1434, RV100_YX(2, 4));
    qtest_writel(qts, mmio + 0x1438, RV100_YX(1, 1));
    qtest_writel(qts, mmio + 0x143c, RV100_YX(8, 8));
    for (y = 0; y < 10; y++) {
        for (x = 0; x < 10; x++) {
            g_assert_cmphex(rv100_px(qts, fb, x, y), ==,
                            x >= 1 && x < 6 && y >= 1 && y < 4 ?
                            0x5a5a5a5a : 0);
        }
    }
    qtest_quit(qts);
}

/*
 * An 8-bit host-data blit to a micro-tiled surface, the XP driver's upload of
 * a compressed texture: the R100's micro tile is 16 bytes by 2 lines for every
 * format (Linux 2.6 radeon_state.c radeon_cp_dispatch_texture).
 */
static void test_rv100_host_data_micro8(void)
{
    const uint32_t vram_po = (1u << 31) | (1u << 22) | (0x100000 >> 10);
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i, x, y;

    qtest_memset(qts, fb + 0x100000, 0, 0x1000);
    rv100_2d_op(qts, mmio, 0x2 | 0xf0 | (2u << 8) | (3u << 12) | 0x00cc0000 |
                (3u << 24) | 0x10000000, 0, vram_po, 0, 0, (4u << 16) | 32);
    for (i = 0; i < 32; i++) {
        qtest_writel(qts, mmio + (i == 31 ? 0x17e0 : 0x17c0),
                     0x03020100u + i * 0x04040404u);
    }
    for (y = 0; y < 4; y++) {
        for (x = 0; x < 32; x += 4) {
            g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + (y / 2) * 128 +
                                        (x / 16) * 32 + (y % 2) * 16 + x % 16),
                            ==, 0x03020100u + (y * 8 + x / 4) * 0x04040404u);
        }
    }
    qtest_quit(qts);
}

/*
 * Byte-aligned mono host data (GMC SRC_SOURCE 4): each 10-pixel line starts
 * on a byte, so its last byte carries six bits of padding.  Lines: all set;
 * the two ends set; alternating from the second pixel.  Bytes FF C0, 80 40,
 * 55 40; foreground red, background blue; linear, pitch 256 at 100000h.
 */
static void test_rv100_host_data_bytealign(void)
{
    const uint32_t vram_po = (4u << 22) | (0x100000 >> 10);
    static const uint32_t line[3] = { 0x3ff, 0x201, 0x155 };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned x, y;

    qtest_memset(qts, fb + 0x100000, 0, 0x1000);
    qtest_writel(qts, mmio + 0x15d8, 0x00ff0000);   /* DP_SRC_FRGD_CLR */
    qtest_writel(qts, mmio + 0x15dc, 0x000000ff);   /* DP_SRC_BKGD_CLR */
    rv100_2d_op(qts, mmio, 0x2 | 0xf0 | (6u << 8) | 0x00cc0000 | (4u << 24) |
                0x10000000, 0, vram_po, 0, 0, (3u << 16) | 10);
    qtest_writel(qts, mmio + 0x17c0, 0x4080c0ff);   /* HOST_DATA0 */
    qtest_writel(qts, mmio + 0x17e0, 0x00004055);   /* HOST_DATA_LAST */
    for (y = 0; y < 3; y++) {
        for (x = 0; x < 10; x++) {
            g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + y * 256 + x * 4),
                            ==, line[y] & (0x200 >> x) ? 0x00ff0000 :
                                                         0x000000ff);
        }
        g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + y * 256 + 40), ==, 0);
    }
    qtest_quit(qts);
}

/*
 * x-tiling: SURFACE0-7 show the host a tiled buffer as a linear image
 * (r100_set_surface_reg: INFO = pitch / 16 | mode << 16, inclusive bounds).
 * A 4096-byte-pitch colour surface at 100000h puts linear (72, 21) at
 * 108E0h; a 1024-byte-pitch depth surface at 200000h puts (70, 13) at 14B8h
 * (XFree86 4.3 radeon_mba_z32).  The 2D engine and the CPU agree through it,
 * and a 3D point in a tiled 16-bit buffer reaches the tiled CRTC.
 */
static void test_rv100_surfaces(void)
{
    const uint32_t tiled = (1u << 30) | (64u << 22) | (0x100000 >> 10);
    const uint32_t gmc_fill = 0x2 | 0xd0 | (6u << 8) | (3u << 12) |
                              0x00f00000 | (2u << 24) | 0x10000000;
    const uint32_t gmc_copy = 0x3 | 0xf0 | (6u << 8) | (3u << 12) |
                              0x00cc0000 | (2u << 24) | 0x10000000;
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-tiling=on"
                                 " -global ati-vga.x-r100-3d=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    g_autofree char *tmpdir = NULL;
    g_autofree char *ppm = NULL;
    g_autoptr(GError) error = NULL;
    uint32_t pt[3];

    qtest_memset(qts, fb + 0x100000, 0, 0x110000);
    qtest_writel(qts, mmio + 0xb04, 0x100000);          /* LOWER_BOUND */
    qtest_writel(qts, mmio + 0xb08, 0x100000 + 0x40000 - 1);
    qtest_writel(qts, mmio + 0xb0c, 4096 / 16);         /* colour macro */
    qtest_writel(qts, mmio + 0xb14, 0x200000);
    qtest_writel(qts, mmio + 0xb18, 0x200000 + 0x10000 - 1);
    qtest_writel(qts, mmio + 0xb1c, (2u << 16) | 1024 / 16);  /* depth 32 */

    /* The CPU writes linearly; the tiled place holds it. */
    qtest_writel(qts, fb + 0x100000 + 21 * 4096 + 72 * 4, 0x00123456);
    qtest_writel(qts, fb + 0x200000 + 13 * 1024 + 70 * 4, 0x00abcdef);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + 21 * 4096 + 72 * 4), ==,
                    0x00123456);
    qtest_writel(qts, mmio + 0xb00, 1u << 8);           /* TRANSLATION_DIS */
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + 0x108e0), ==,
                    0x00123456);
    g_assert_cmphex(qtest_readl(qts, fb + 0x200000 + 0x14b8), ==, 0x00abcdef);
    qtest_writel(qts, mmio + 0xb00, 0);

    /* CPU through the surface, then a 2D tiled-to-linear blit: unchanged. */
    rv100_2d_op(qts, mmio, gmc_copy, tiled, (64u << 22) | (0x300000 >> 10),
                (21u << 16) | 72, 0, (1u << 16) | 1);
    g_assert_cmphex(qtest_readl(qts, fb + 0x300000), ==, 0x00123456);

    /* A 2D tiled fill, read back by the CPU through the surface. */
    qtest_writel(qts, mmio + 0x147c, 0x00c0ffee);
    rv100_2d_op(qts, mmio, gmc_fill, 0, tiled, 0, (30u << 16) | 200,
                (2u << 16) | 3);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + 31 * 4096 + 202 * 4),
                    ==, 0x00c0ffee);

    /*
     * A 3D point at (100, 50) in a macro-tiled RGB565 buffer at 0 (pitch
     * 2048 bytes: 18288h), shown by the CRTC with CRTC_TILE_EN.
     */
    g_assert_cmphex(rv100_int10(qts, 0x4f02, 0x4117), ==, 0x004f);
    qtest_memset(qts, fb, 0, 0x100000);
    qtest_writel(qts, mmio + 0x224, 0);                 /* CRTC_OFFSET */
    qtest_writel(qts, mmio + 0x228, 1u << 15);          /* CRTC_TILE_EN */
    qtest_writel(qts, mmio + 0x26c0, 0);
    qtest_writel(qts, mmio + 0x1c44, (767u << 16) | 1023);
    qtest_writel(qts, mmio + 0x1c40, 0);
    qtest_writel(qts, mmio + 0x1c48, 1024 | (1u << 16));
    qtest_writel(qts, mmio + 0x1c3c, 4u << 10);
    pt[0] = f32_bits(100);
    pt[1] = f32_bits(50);
    pt[2] = 0xff123456;
    rv100_draw_port(qts, mmio, 1u << 3, (1u << 16) | (3u << 4) | 1, pt, 3);
    g_assert_cmphex(qtest_readw(qts, fb + 0x18288), ==, 0x11aa);
    tmpdir = g_dir_make_tmp("ati-rv100-surf-XXXXXX", &error);
    g_assert_no_error(error);
    ppm = g_build_filename(tmpdir, "surf.ppm", NULL);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             " {'filename':%s}}", ppm);
    g_assert_cmphex(rv100_ppm_pixel(ppm, 100, 50), ==, 0x103450);
    unlink(ppm);
    rmdir(tmpdir);
    qtest_quit(qts);

    /* With x-tiling off the same surface translates nothing. */
    qts = rv100_init(RV100_ARGS " -global ati-vga.x-tiling=off");
    mmio = rv100_mmio(qts);
    fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) & PCI_BASE_ADDRESS_MEM_MASK;
    qtest_writel(qts, mmio + 0xb04, 0x100000);
    qtest_writel(qts, mmio + 0xb08, 0x100000 + 0x40000 - 1);
    qtest_writel(qts, mmio + 0xb0c, 4096 / 16);
    qtest_writel(qts, fb + 0x100000 + 21 * 4096 + 72 * 4, 0x00123456);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + 0x108e0), ==, 0);
    qtest_quit(qts);
}

/*
 * The byte swap for a big-endian CPU (radeon_reg.h): SURFACE_CNTL
 * NONSURF_AP0_SWP_16BPP and _32BPP (bits 20 and 21) for the aperture, and the
 * same bits in SURFACEn_INFO for a surface, tiled or not.  The 2D engine works
 * on the frame buffer itself.
 */
static void test_rv100_aperture_swap(void)
{
    QTestState *qts = rv100_init(RV100_ARGS " -global ati-vga.x-tiling=on");
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;

    qtest_memset(qts, fb + 0x100000, 0, 0x40000);
    qtest_writel(qts, mmio + 0xb00, 0x00a00000);        /* HP-UX's X server */
    qtest_writel(qts, fb + 0x100000, 0x11223344);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x11223344);
    g_assert_cmphex(qtest_readb(qts, fb + 0x100000), ==, 0x44);
    qtest_writew(qts, fb + 0x100004, 0x5566);
    qtest_writel(qts, mmio + 0xb00, 1u << 20);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x33441122);
    qtest_writel(qts, mmio + 0xb00, 0);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000), ==, 0x44332211);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100004), ==, 0x66550000);

    /* A linear surface with the 16-bit swap in an aperture without one. */
    qtest_writel(qts, mmio + 0xb14, 0x101000);
    qtest_writel(qts, mmio + 0xb18, 0x101fff);
    qtest_writel(qts, mmio + 0xb1c, 1u << 20);
    qtest_writel(qts, fb + 0x101000, 0x11223344);
    qtest_writel(qts, fb + 0x102000, 0x11223344);
    qtest_writel(qts, mmio + 0xb1c, 0);
    g_assert_cmphex(qtest_readl(qts, fb + 0x101000), ==, 0x22114433);
    g_assert_cmphex(qtest_readl(qts, fb + 0x102000), ==, 0x11223344);

    /* A macro-tiled surface with the 32-bit swap: (72, 21) is at 108E0h. */
    qtest_writel(qts, mmio + 0xb04, 0x100000);
    qtest_writel(qts, mmio + 0xb08, 0x100000 + 0x40000 - 1);
    qtest_writel(qts, mmio + 0xb0c, (1u << 21) | 4096 / 16);
    qtest_writel(qts, fb + 0x100000 + 21 * 4096 + 72 * 4, 0x00123456);
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + 21 * 4096 + 72 * 4), ==,
                    0x00123456);
    qtest_writel(qts, mmio + 0xb00, 1u << 8);           /* TRANSLATION_DIS */
    g_assert_cmphex(qtest_readl(qts, fb + 0x100000 + 0x108e0), ==,
                    0x56341200);
    qtest_quit(qts);
}

/*
 * A rectangle may start above or left of its surface when the pixels are
 * still in the card's memory: line -1 of a surface at 200000h is the last line
 * before it.  Every way to draw calculates the place with signed numbers.
 */
static void test_rv100_negative_corner(void)
{
    static const struct {
        uint32_t gmc;       /* without the brush */
        uint32_t cmp_cntl;
        unsigned brush;
        uint32_t want;
    } ops[] = {
        { 0x42cc360b, 0, 13, 0x00123456 },              /* copy */
        { 0x42cc360b, 4 | 1u << 24, 13, 0x00123456 },   /* with a colour key */
        { 0x4266360b, 0, 13, 0x00ed3456 },              /* XOR */
        { 0x42b8360b, 0, 13, 0x00770001 },              /* ternary */
        { 0x42f0360b, 0, 13, 0x00770011 },              /* solid fill */
        { 0x42f0360b, 0, 0, 0x00770011 },               /* mono pattern */
        { 0x425a360b, 0, 13, 0x00880011 },              /* solid XOR */
        { 0x4255360b, 0, 13, 0xff00ffff },              /* invert */
        { 0x4200360b, 0, 13, 0x00000000 },
    };
    QTestState *qts = rv100_init(RV100_ARGS);
    uint64_t mmio = rv100_mmio(qts);
    uint64_t fb = rv100_cfg_readl(qts, PCI_BASE_ADDRESS_0) &
                  PCI_BASE_ADDRESS_MEM_MASK;
    unsigned i, x;

    qtest_writel(qts, mmio + 0x16e8, 0x1fff1fff);
    qtest_writel(qts, mmio + 0x16c0, 3);            /* DP_CNTL: +x, +y */
    qtest_writel(qts, mmio + 0x15cc, 0x00ffffff);
    for (i = 0; i < ARRAY_SIZE(ops); i++) {
        for (x = 0; x < 4; x++) {
            qtest_writel(qts, fb + 0x100000 - 256 + x * 4, 0x00123456);
            qtest_writel(qts, fb + 0x200000 - 256 + x * 4, 0x00ff0000);
        }
        qtest_writel(qts, mmio + 0x146c, ops[i].gmc | ops[i].brush << 4);
        qtest_writel(qts, mmio + 0x15c0, ops[i].cmp_cntl);
        qtest_writel(qts, mmio + 0x1478, 0);
        qtest_writel(qts, mmio + 0x147c, 0x00770011);
        qtest_writel(qts, mmio + 0x1480, 0xffffffff);
        qtest_writel(qts, mmio + 0x1484, 0xffffffff);
        qtest_writel(qts, mmio + 0x1428, RV100_PO256(0x100000));
        qtest_writel(qts, mmio + 0x142c, RV100_PO256(0x200000));
        qtest_writel(qts, mmio + 0x16ec, 0x80010000);   /* SC_TOP = -1 */
        qtest_writel(qts, mmio + 0x16f0, RV100_YX(16, 256));
        qtest_writel(qts, mmio + 0x1434, RV100_YX(0x3fff, 1));
        qtest_writel(qts, mmio + 0x1438, RV100_YX(0x3fff, 1));
        qtest_writel(qts, mmio + 0x143c, RV100_YX(1, 2));
        for (x = 0; x < 4; x++) {
            g_assert_cmphex(qtest_readl(qts, fb + 0x200000 - 256 + x * 4),
                            ==, x == 1 || x == 2 ? ops[i].want : 0x00ff0000);
        }
    }
    qtest_quit(qts);
}

/* XP 2600, the 460GX's Windows, has no Radeon driver: 460gx refuses it. */
static void test_rv100_not_on_460gx(void)
{
    const char *argv[] = {
        qtest_qemu_binary(NULL),
        "-machine", "460gx,vga=rv100",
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
    g_assert_nonnull(strstr(stderr_text,
                            "vga=rv100 is the rx2600's adapter (zx1 only)"));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/ati-rv100/config-image", test_rv100_config_image);
    qtest_add_func("/ati-rv100/register-aperture",
                   test_rv100_register_aperture);
    qtest_add_func("/ati-rv100/register-swap", test_rv100_register_swap);
    qtest_add_func("/ati-rv100/int10-rom-tables", test_rv100_int10_rom_tables);
    qtest_add_func("/ati-rv100/rom-bar-tables", test_rv100_rom_bar_tables);
    qtest_add_func("/ati-rv100/vbe-mode-crtc", test_rv100_vbe_mode_crtc);
    qtest_add_func("/ati-rv100/pll-file", test_rv100_pll_file);
    qtest_add_func("/ati-rv100/pll-post-state", test_rv100_pll_post_state);
    qtest_add_func("/ati-rv100/argb-cursor", test_rv100_argb_cursor);
    qtest_add_func("/ati-rv100/wide-crtc", test_rv100_wide_crtc);
    qtest_add_func("/ati-rv100/stored-registers",
                   test_rv100_stored_registers);
    qtest_add_func("/ati-rv100/monitor-edid", test_rv100_monitor_edid);
    qtest_add_func("/ati-rv100/vga-mmio", test_rv100_vga_mmio);
    qtest_add_func("/ati-rv100/sw-int", test_rv100_sw_int);
    qtest_add_func("/ati-rv100/raster-lines", test_rv100_raster_lines);
    qtest_add_func("/ati-rv100/mc-fb-location", test_rv100_mc_fb_location);
    qtest_add_func("/ati-rv100/negative-x", test_rv100_negative_x);
    qtest_add_func("/ati-rv100/rop3", test_rv100_rop3);
    qtest_add_func("/ati-rv100/brush-align", test_rv100_brush_align);
    qtest_add_func("/ati-rv100/black-white", test_rv100_black_white);
    qtest_add_func("/ati-rv100/scissor", test_rv100_scissor);
    qtest_add_func("/ati-rv100/cp-ring-gart", test_rv100_cp_ring_gart);
    qtest_add_func("/ati-rv100/2d-gart", test_rv100_2d_gart);
    qtest_add_func("/ati-rv100/host-data-micro8", test_rv100_host_data_micro8);
    qtest_add_func("/ati-rv100/host-data-bytealign",
                   test_rv100_host_data_bytealign);
    qtest_add_func("/ati-rv100/clr-cmp", test_rv100_clr_cmp);
    qtest_add_func("/ati-rv100/cp-off", test_rv100_cp_off);
    qtest_add_func("/ati-rv100/cp-microcode-address",
                   test_rv100_cp_microcode_address);
    qtest_add_func("/ati-rv100/cp-indirect", test_rv100_cp_indirect);
    qtest_add_func("/ati-rv100/cp-indirect-once", test_rv100_cp_indirect_once);
    qtest_add_func("/ati-rv100/cp-mono-brush", test_rv100_cp_mono_brush);
    qtest_add_func("/ati-rv100/write-mask", test_rv100_write_mask);
    qtest_add_func("/ati-rv100/cp-colour-brush", test_rv100_cp_colour_brush);
    qtest_add_func("/ati-rv100/brush-masks", test_rv100_brush_masks);
    qtest_add_func("/ati-rv100/host-data-end", test_rv100_host_data_end);
    qtest_add_func("/ati-rv100/cp-polyscanlines",
                   test_rv100_cp_polyscanlines);
    qtest_add_func("/ati-rv100/clr-cmp-dst", test_rv100_clr_cmp_dst);
    qtest_add_func("/ati-rv100/lines", test_rv100_lines);
    qtest_add_func("/ati-rv100/pens", test_rv100_pens);
    qtest_add_func("/ati-rv100/line-gart", test_rv100_line_gart);
    qtest_add_func("/ati-rv100/negative-corner", test_rv100_negative_corner);
    qtest_add_func("/ati-rv100/clip-and-direction",
                   test_rv100_clip_and_direction);
    qtest_add_func("/ati-rv100/cp-clut", test_rv100_cp_clut);
    qtest_add_func("/ati-rv100/cp-clut-copy", test_rv100_cp_clut_copy);
    qtest_add_func("/ati-rv100/cp-migration", test_rv100_cp_migration);
    qtest_add_func("/ati-rv100/3d-port-bounds", test_rv100_3d_port_bounds);
    qtest_add_func("/ati-rv100/3d-draw", test_rv100_3d_draw);
    qtest_add_func("/ati-rv100/3d-cull", test_rv100_3d_cull);
    qtest_add_func("/ati-rv100/3d-tiling", test_rv100_3d_tiling);
    qtest_add_func("/ati-rv100/tiled-scanout", test_rv100_tiled_scanout);
    qtest_add_func("/ati-rv100/2d-tiled", test_rv100_2d_tiled);
    qtest_add_func("/ati-rv100/2d-gart-tiled", test_rv100_2d_gart_tiled);
    qtest_add_func("/ati-rv100/2d-pitch", test_rv100_2d_pitch);
    qtest_add_func("/ati-rv100/overlay", test_rv100_overlay);
    qtest_add_func("/ati-rv100/2d-tiled-line-past-vram",
                   test_rv100_2d_tiled_line_past_vram);
    qtest_add_func("/ati-rv100/surfaces", test_rv100_surfaces);
    qtest_add_func("/ati-rv100/aperture-swap", test_rv100_aperture_swap);
    qtest_add_func("/ati-rv100/not-on-460gx", test_rv100_not_on_460gx);

    return g_test_run();
}
