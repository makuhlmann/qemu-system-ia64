/*
 * zx1 configuration cycles for the qtests, as our firmware makes them: through
 * the CONFIG_ADDRESS/DATA pair of the ioa whose rope holds the bus, the rope's
 * own bus as bus 0 (ioa ERS 8.10; roms/ia64-firmware/platform.c
 * pci_config_ioa_select).  Out of reset no ioa has its bus numbers, so the
 * ranges are the ones our firmware gives each ioa's BUS_NUMBER.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef IA64_ZX1_CFG_H
#define IA64_ZX1_CFG_H

#include "hw/ia64/ia64_vpc_abi.h"
#include "hw/pci/pci_ids.h"
#include "hw/pci/pci_regs.h"
#include "libqtest.h"

#define IA64_ZX1_IOA_CONFIG_ADDRESS 0x40U
#define IA64_ZX1_IOA_CONFIG_DATA    0x48U
#define IA64_ZX1_MIO_LMMIO_DIST_BASE 0x360U
#define IA64_ZX1_MIO_IOS_DIST_BASE   0x390U
#define IA64_ZX1_MIO_IOS_DIST_ROUTE  0x3a0U
#define IA64_ZX1_MIO_VGA_ROUTE       0x3b0U
#define IA64_ZX1_MIO_IOS_DIR_BASE    0x3c0U
#define IA64_ZX1_MIO_IOS_DIR_MASK    0x3c8U
#define IA64_ZX1_MIO_IOS_DIR_ROUTE   0x3d0U

static const struct {
    uint8_t rope;
    uint8_t first;
    uint8_t last;
} ia64_zx1_rope_buses[] = {
    { 0, 0x00, IA64_ZX1_ROPE_BUSES - 1 },
    { 1, IA64_ZX1_ROPE1_BUS, IA64_ZX1_ROPE1_BUS + IA64_ZX1_ROPE_BUSES - 1 },
    { 2, IA64_ZX1_ROPE2_BUS, IA64_ZX1_ROPE2_BUS + IA64_ZX1_ROPE_BUSES - 1 },
    { 3, IA64_ZX1_ROPE3_BUS, IA64_ZX1_ROPE3_BUS + IA64_ZX1_ROPE_BUSES - 1 },
    { IA64_ZX1_AGP_ROPE, IA64_MERCURY_BUS,
      IA64_MERCURY_BUS + 2 * IA64_ZX1_ROPE_BUSES - 1 },
    { 6, IA64_ZX1_ROPE6_BUS, IA64_ZX1_ROPE6_BUS + IA64_ZX1_ROPE_BUSES - 1 },
};

/*
 * The ioas answer only in the rope window, which ROPE_CONFIG_BASE opens (mio
 * ERS register 19); our POST opens it at FED2_0000, as the HP POST does.
 */
static inline void ia64_zx1_open_rope_window(QTestState *qts)
{
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_SBA_ROPE_CONFIG_BASE_REG,
                 IA64_ZX1_ROPE_WINDOW_BASE | 1);
}

/*
 * Select @bus:@dev.@fn register @reg in its ioa and return the address of
 * the byte lane in CONFIG_DATA; 0 when no rope holds the bus.
 */
static inline uint64_t ia64_zx1_cfg_select(QTestState *qts, uint8_t bus,
                                           uint8_t dev, uint8_t fn,
                                           uint8_t reg)
{
    uint64_t csr;
    size_t i;

    for (i = 0; i < sizeof(ia64_zx1_rope_buses) /
                    sizeof(ia64_zx1_rope_buses[0]); i++) {
        if (bus >= ia64_zx1_rope_buses[i].first &&
            bus <= ia64_zx1_rope_buses[i].last) {
            break;
        }
    }
    if (i == sizeof(ia64_zx1_rope_buses) / sizeof(ia64_zx1_rope_buses[0])) {
        return 0;
    }
    ia64_zx1_open_rope_window(qts);
    csr = IA64_ZX1_ROPE_WINDOW_BASE +
          ia64_zx1_rope_buses[i].rope * IA64_ZX1_ROPE_CSR_STRIDE;
    qtest_writel(qts, csr + IA64_ZX1_IOA_CONFIG_ADDRESS,
                 ((uint32_t)(bus == ia64_zx1_rope_buses[i].first ? 0 : bus)
                  << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) |
                 (reg & 0xfcU));
    return csr + IA64_ZX1_IOA_CONFIG_DATA + (reg & 3U);
}

static inline uint32_t ia64_zx1_cfg_read(QTestState *qts, uint8_t bus,
                                         uint8_t dev, uint8_t fn,
                                         uint8_t reg, unsigned size)
{
    uint64_t data = ia64_zx1_cfg_select(qts, bus, dev, fn, reg);

    if (data == 0) {
        return size == 4 ? 0xffffffffU : (1U << (size * 8)) - 1U;
    }
    switch (size) {
    case 1:
        return qtest_readb(qts, data);
    case 2:
        return qtest_readw(qts, data);
    default:
        return qtest_readl(qts, data);
    }
}

static inline void ia64_zx1_cfg_write(QTestState *qts, uint8_t bus,
                                      uint8_t dev, uint8_t fn, uint8_t reg,
                                      unsigned size, uint32_t value)
{
    uint64_t data = ia64_zx1_cfg_select(qts, bus, dev, fn, reg);

    if (data == 0) {
        return;
    }
    switch (size) {
    case 1:
        qtest_writeb(qts, data, value);
        break;
    case 2:
        qtest_writew(qts, data, value);
        break;
    default:
        qtest_writel(qts, data, value);
        break;
    }
}


/*
 * The level at input @pin of the I/O SAPIC at @sapic: the interrupt pin of a
 * PCI 2.2 function shows in none of its configuration registers.  The entry
 * gets a vector that no test uses, masked, and "info pic" prints it as long
 * as the input is asserted.
 */
static inline bool ia64_sapic_input(QTestState *qts, uint64_t sapic,
                                    unsigned int pin)
{
    g_autofree char *pic = NULL;

    qtest_writel(qts, sapic, 0x10 + pin * 2);
    qtest_writel(qts, sapic + 0x10, 0x1a0ff);
    pic = qtest_hmp(qts, "info pic");
    return strstr(pic, "vec=0xff ") != NULL;
}

/* The I/O SAPIC of the ioa on @rope */
#define IA64_ZX1_ROPE_SAPIC(rope) \
    (IA64_ZX1_ROPE_WINDOW_BASE + (rope) * IA64_ZX1_ROPE_CSR_STRIDE + \
     IA64_ZX1_IOA_IOSAPIC_OFFSET)

/*
 * What our POST does before anything reads a BAR (roms/ia64-firmware/
 * platform.c fw_platform_zx1_pci_plan, zx1 reference 8.5): on each rope's
 * root bus, every memory BAR and ROM largest first from the rope's LMMIO
 * base, a BAR under 4 KiB in a 4 KiB slot, equal sizes to the higher device,
 * function and BAR; the ports the same from the rope's first port; the ROMs
 * with their decode off; then each function's command (a VGA-compatible
 * display's I/O decode with no I/O BAR too), cache line and latency timer.
 * The board assigns no BARs on zx1, so a qtest that needs them calls this
 * after every start or reset of the machine.
 */
typedef struct {
    uint64_t size;
    uint64_t plan;
    uint8_t dev;
    uint8_t fn;
    uint8_t bar;        /* 0-5, 6 for the ROM */
    bool io;
    bool wide;
} IA64Zx1Bar;

static const struct {
    uint8_t rope;
    uint64_t mmio;
    uint64_t mmio_size;
    uint32_t io_start;
    uint32_t io_end;
} ia64_zx1_rope_windows[] = {
    { 0, IA64_ZX1_ROPE0_MMIO_BASE, IA64_ZX1_ROPE0_MMIO_SIZE,
      IA64_ZX1_LAN_IO_BASE, IA64_ZX1_ROPE_IO_SIZE - 1 },
    { 1, IA64_ZX1_ROPE1_MMIO_BASE, IA64_ZX1_ROPE1_MMIO_SIZE,
      IA64_ZX1_ROPE1_IO_BASE, IA64_ZX1_IOS_DIR_BASE - 1 },
    { 2, IA64_ZX1_ROPE2_MMIO_BASE, IA64_ZX1_ROPE2_WINDOW_SIZE,
      IA64_ZX1_IOS_DIR_BASE, 3 * IA64_ZX1_ROPE_IO_SIZE - 1 },
    { 3, IA64_ZX1_ROPE3_MMIO_BASE, IA64_ZX1_DISPLAY_MMIO_SIZE,
      IA64_ZX1_ROPE3_IO_BASE, 4 * IA64_ZX1_ROPE_IO_SIZE - 1 },
    { IA64_ZX1_AGP_ROPE, IA64_ZX1_ROPE4_MMIO_BASE, IA64_ZX1_DISPLAY_MMIO_SIZE,
      4 * IA64_ZX1_ROPE_IO_SIZE, 6 * IA64_ZX1_ROPE_IO_SIZE - 1 },
    { 6, IA64_ZX1_ROPE6_MMIO_BASE, IA64_ZX1_ROPE6_MMIO_SIZE,
      6 * IA64_ZX1_ROPE_IO_SIZE, 7 * IA64_ZX1_ROPE_IO_SIZE - 1 },
};

static inline gint ia64_zx1_bar_order(gconstpointer a, gconstpointer b)
{
    const IA64Zx1Bar *x = a, *y = b;
    uint32_t kx = (uint32_t)x->dev << 16 | (uint32_t)x->fn << 8 | x->bar;
    uint32_t ky = (uint32_t)y->dev << 16 | (uint32_t)y->fn << 8 | y->bar;

    if (x->size != y->size) {
        return x->size > y->size ? -1 : 1;
    }
    return kx > ky ? -1 : kx < ky ? 1 : 0;
}

static inline uint32_t ia64_zx1_cfg_probe(QTestState *qts, uint8_t bus,
                                          uint8_t dev, uint8_t fn,
                                          uint8_t reg, uint32_t ones)
{
    ia64_zx1_cfg_write(qts, bus, dev, fn, reg, 4, ones);
    return ia64_zx1_cfg_read(qts, bus, dev, fn, reg, 4);
}

static inline void ia64_zx1_size_function(QTestState *qts, uint8_t bus,
                                          uint8_t dev, uint8_t fn,
                                          GArray *mem, GArray *io)
{
    unsigned bar;
    uint32_t probe;

    ia64_zx1_cfg_write(qts, bus, dev, fn, 0x04, 2, 0);
    for (bar = 0; bar < 6; bar++) {
        IA64Zx1Bar entry = { .dev = dev, .fn = fn, .bar = bar };
        uint8_t reg = 0x10 + bar * 4;

        probe = ia64_zx1_cfg_probe(qts, bus, dev, fn, reg, 0xffffffffU);
        if (probe == 0) {
            continue;
        }
        if (probe & 1) {
            uint32_t mask = probe & ~3U;

            if ((mask >> 16) == 0) {
                mask |= 0xffff0000U;
            }
            entry.io = true;
            entry.size = (uint32_t)(~mask + 1);
            g_array_append_val(io, entry);
            continue;
        }
        if (((probe >> 1) & 3) == 2 && bar < 5) {
            uint64_t mask = (uint64_t)ia64_zx1_cfg_probe(qts, bus, dev, fn,
                                                         reg + 4,
                                                         0xffffffffU) << 32;

            entry.wide = true;
            entry.size = ~(mask | (probe & ~0xfU)) + 1;
            bar++;
        } else {
            entry.size = (uint32_t)(~(probe & ~0xfU) + 1);
        }
        entry.size = MAX(entry.size, 0x1000);
        g_array_append_val(mem, entry);
    }
    probe = ia64_zx1_cfg_probe(qts, bus, dev, fn, 0x30, 0xfffff800U) &
            0xfffff800U;
    if (probe != 0) {
        IA64Zx1Bar entry = { .dev = dev, .fn = fn, .bar = 6,
                             .size = MAX((uint32_t)(~probe + 1), 0x1000) };

        g_array_append_val(mem, entry);
    }
}

static inline void ia64_zx1_place(GArray *bars, uint64_t start, uint64_t end)
{
    uint64_t next = start;
    guint i;

    g_array_sort(bars, ia64_zx1_bar_order);
    for (i = 0; i < bars->len; i++) {
        IA64Zx1Bar *b = &g_array_index(bars, IA64Zx1Bar, i);
        uint64_t at = ROUND_UP(next, b->size);

        g_assert_cmphex(at + b->size - 1, <=, end);
        b->plan = at;
        next = at + b->size;
    }
}

/*
 * The mio claims PCI memory only in its LMMIO ranges (mio ERS 2.5.2), and
 * none is open out of reset: open the distributed range from 2 GiB, as our
 * POST does (fw_platform_init_zx1_ranges).
 */
static inline void ia64_zx1_open_lmmio(QTestState *qts)
{
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_ZX1_MIO_LMMIO_DIST_BASE,
                 IA64_ZX1_LMMIO_BASE | 1);
}

/*
 * The mio claims no I/O port out of reset.  Route the ports as our POST does
 * (fw_platform_init_zx1_ranges): 8 KiB a rope, 3000h-3FFFh to rope 2, the
 * VGA ports without their aliases to @vga_rope, or nowhere when it is -1.
 */
static inline void ia64_zx1_route_io_ports(QTestState *qts, int vga_rope)
{
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_ZX1_MIO_IOS_DIST_ROUTE,
                 13ULL << 58);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_ZX1_MIO_IOS_DIR_BASE,
                 IA64_ZX1_IOS_DIR_BASE | 1);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_ZX1_MIO_IOS_DIR_MASK,
                 0xfffff000ULL);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_ZX1_MIO_IOS_DIR_ROUTE,
                 IA64_ZX1_IOS_DIR_ROPE);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_ZX1_MIO_VGA_ROUTE,
                 vga_rope < 0 ? 0 : (3ULL << 62) | (uint64_t)vga_rope);
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_ZX1_MIO_IOS_DIST_BASE, 1);
}

static inline void ia64_zx1_assign_bars(QTestState *qts)
{
    int vga_rope = -1;
    size_t r;

    ia64_zx1_open_lmmio(qts);
    ia64_zx1_open_rope_window(qts);
    for (r = 0; r < G_N_ELEMENTS(ia64_zx1_rope_windows); r++) {
        uint8_t rope = ia64_zx1_rope_windows[r].rope;
        g_autoptr(GArray) mem = g_array_new(false, false, sizeof(IA64Zx1Bar));
        g_autoptr(GArray) io = g_array_new(false, false, sizeof(IA64Zx1Bar));
        g_autoptr(GArray) fns = g_array_new(false, false, sizeof(uint16_t));
        uint8_t bus = 0;
        size_t i;
        guint k, n;

        if (qtest_readl(qts, IA64_ZX1_ROPE_WINDOW_BASE +
                             rope * IA64_ZX1_ROPE_CSR_STRIDE) !=
            ((uint32_t)IA64_LBA_DEVICE_ID << 16 | IA64_LBA_VENDOR_ID)) {
            continue;
        }
        for (i = 0; i < G_N_ELEMENTS(ia64_zx1_rope_buses); i++) {
            if (ia64_zx1_rope_buses[i].rope == rope) {
                bus = ia64_zx1_rope_buses[i].first;
            }
        }
        for (uint8_t dev = 0; dev < 32; dev++) {
            for (uint8_t fn = 0; fn < 8; fn++) {
                uint32_t id = ia64_zx1_cfg_read(qts, bus, dev, fn, 0, 4);
                uint8_t header;

                if ((id & 0xffff) == 0xffff) {
                    if (fn == 0) {
                        break;
                    }
                    continue;
                }
                header = ia64_zx1_cfg_read(qts, bus, dev, fn, 0x0e, 1);
                if ((header & 0x7f) == 0) {
                    uint16_t devfn = dev << 3 | fn;

                    g_array_append_val(fns, devfn);
                    ia64_zx1_size_function(qts, bus, dev, fn, mem, io);
                }
                if (fn == 0 && !(header & 0x80)) {
                    break;
                }
            }
        }
        ia64_zx1_place(mem, ia64_zx1_rope_windows[r].mmio,
                       ia64_zx1_rope_windows[r].mmio +
                       ia64_zx1_rope_windows[r].mmio_size - 1);
        ia64_zx1_place(io, ia64_zx1_rope_windows[r].io_start,
                       ia64_zx1_rope_windows[r].io_end);
        for (k = 0; k < fns->len; k++) {
            uint16_t devfn = g_array_index(fns, uint16_t, k);
            uint8_t dev = devfn >> 3, fn = devfn & 7;
            uint16_t command = PCI_COMMAND_MASTER | PCI_COMMAND_SERR;

            if (ia64_zx1_cfg_read(qts, bus, dev, fn, PCI_CLASS_DEVICE, 2) ==
                PCI_CLASS_DISPLAY_VGA) {
                command |= PCI_COMMAND_IO;
                vga_rope = rope;
            }

            for (n = 0; n < mem->len; n++) {
                IA64Zx1Bar *b = &g_array_index(mem, IA64Zx1Bar, n);

                if (b->dev != dev || b->fn != fn) {
                    continue;
                }
                if (b->bar == 6) {
                    ia64_zx1_cfg_write(qts, bus, dev, fn, 0x30, 4, b->plan);
                    continue;
                }
                command |= PCI_COMMAND_MEMORY;
                ia64_zx1_cfg_write(qts, bus, dev, fn, 0x10 + b->bar * 4, 4,
                                   b->plan);
                if (b->wide) {
                    ia64_zx1_cfg_write(qts, bus, dev, fn, 0x14 + b->bar * 4,
                                       4, b->plan >> 32);
                }
            }
            for (n = 0; n < io->len; n++) {
                IA64Zx1Bar *b = &g_array_index(io, IA64Zx1Bar, n);

                if (b->dev == dev && b->fn == fn) {
                    command |= PCI_COMMAND_IO;
                    ia64_zx1_cfg_write(qts, bus, dev, fn, 0x10 + b->bar * 4,
                                       4, b->plan);
                }
            }
            ia64_zx1_cfg_write(qts, bus, dev, fn, PCI_CACHE_LINE_SIZE, 1, 0x20);
            ia64_zx1_cfg_write(qts, bus, dev, fn, PCI_LATENCY_TIMER, 1, 0x80);
            ia64_zx1_cfg_write(qts, bus, dev, fn, PCI_COMMAND, 2, command);
        }
    }
    ia64_zx1_route_io_ports(qts, vga_rope);
}

#endif
