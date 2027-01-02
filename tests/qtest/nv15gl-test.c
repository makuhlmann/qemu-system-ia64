/*
 * QTest smoke test for the NVIDIA Quadro2 Pro (NV15GL) on the ia64-vpc machine.
 *
 * The card is opt-in (vga=nv15gl).  ia64_sdv_assign_bars() maps its BARs, so
 * the register aperture and framebuffer are reachable without firmware.  This
 * locks in the device's PCI identity / BAR geometry contract and a couple of
 * live-aperture reads, so a future refactor cannot silently change them.  It
 * runs on the 460gx machine, whose graphics adapter is device
 * IA64_460GX_GXB_VGA_SLOT of the GXB expander root (bus IA64_460GX_GXB_BUS),
 * as in the i2000; the zx1 machine instead places it behind the Mercury host
 * bridge (see ia64_mercury.c), which this device-model test does not need to
 * exercise.
 *
 * This work is licensed under the terms of the GNU GPL, version 2 or later.
 * See the COPYING file in the top-level directory.
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "libqos/generic-pcihost.h"
#include "libqos/pci.h"
#include "hw/pci/pci_ids.h"
#include "hw/pci/pci_regs.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "ia64-ddc.h"
#include "ia64-sdv-cfg.h"

/*
 * Where ia64_sdv_assign_bars() puts the card: FB at 0xF0000000 (128 MiB,
 * BAR1), MMIO register aperture at 0xF8000000 (16 MiB, BAR0), expansion ROM
 * at 0xF9000000 (BAR6).
 */
#define IA64_NV15_FB_BASE     (IA64_PCI_MMIO_BASE + 0x02000000ULL)
#define IA64_NV15_MMIO_BASE   (IA64_PCI_MMIO_BASE + 0x0A000000ULL)
#define IA64_NV15_ROM_BASE    (IA64_PCI_MMIO_BASE + 0x0B000000ULL)


#define NV15_VENDOR_ID        0x10deU
#define NV15_DEVICE_ID        0x0153U   /* Quadro2 Pro */
#define NV15_SUBSYS_VENDOR    0x10deU
#define NV15_SUBSYS_ID        0x006dU
/* PMC_BOOT_0 (MMIO offset 0): chipset id 0x15 (NV15) in bits [27:20]. */
#define NV15_PMC_BOOT_0       0x0000U
#define NV15_PMC_BOOT_0_VALUE 0x01500000U

static QTestState *nv15_start(void)
{
    return ia64_sdv_start("-machine 460gx,vga=nv15gl -m 256M -S");
}

/* The device realizes and the machine reaches the qtest stub. */
static void nv15_smoke(void)
{
    QTestState *qts = nv15_start();

    qtest_quit(qts);
}

/*
 * The 460GX has only the CF8/CFC pair for configuration space (no ECAM
 * window), reached through the sparse I/O view of the legacy port space.
 * These accessors point the one-bus libqos helper at the GXB root, where
 * the adapter lives.
 */
static uint64_t nv15_port_addr(uint32_t port)
{
    return IA64_PCI_IO_BASE + (((uint64_t)(port >> 2) << 12) | (port & 0xfff));
}

static uint64_t nv15_cf8_select(QTestState *qts, int devfn, uint8_t offset)
{
    qtest_writel(qts, nv15_port_addr(0xcf8),
                 0x80000000U | ((uint32_t)IA64_460GX_GXB_BUS << 16) |
                 ((uint32_t)devfn << 8) | (offset & 0xfc));
    return nv15_port_addr(0xcfc + (offset & 3));
}

static uint8_t nv15_config_readb(QPCIBus *bus, int devfn, uint8_t offset)
{
    return qtest_readb(bus->qts, nv15_cf8_select(bus->qts, devfn, offset));
}

static uint16_t nv15_config_readw(QPCIBus *bus, int devfn, uint8_t offset)
{
    return qtest_readw(bus->qts, nv15_cf8_select(bus->qts, devfn, offset));
}

static uint32_t nv15_config_readl(QPCIBus *bus, int devfn, uint8_t offset)
{
    return qtest_readl(bus->qts, nv15_cf8_select(bus->qts, devfn, offset));
}

static void nv15_config_writeb(QPCIBus *bus, int devfn, uint8_t offset,
                               uint8_t value)
{
    qtest_writeb(bus->qts, nv15_cf8_select(bus->qts, devfn, offset), value);
}

static void nv15_config_writew(QPCIBus *bus, int devfn, uint8_t offset,
                               uint16_t value)
{
    qtest_writew(bus->qts, nv15_cf8_select(bus->qts, devfn, offset), value);
}

static void nv15_config_writel(QPCIBus *bus, int devfn, uint8_t offset,
                               uint32_t value)
{
    qtest_writel(bus->qts, nv15_cf8_select(bus->qts, devfn, offset), value);
}

static void nv15_qpci_init(QGenericPCIBus *gbus, QTestState *qts)
{
    qpci_init_generic(gbus, qts, NULL, false);
    gbus->gpex_pio_base = IA64_PCI_IO_BASE;
    gbus->bus.config_readb = nv15_config_readb;
    gbus->bus.config_readw = nv15_config_readw;
    gbus->bus.config_readl = nv15_config_readl;
    gbus->bus.config_writeb = nv15_config_writeb;
    gbus->bus.config_writew = nv15_config_writew;
    gbus->bus.config_writel = nv15_config_writel;
}

/* PCI identity, class, subsystem id and BAR geometry. */
static void nv15_pci_contract(void)
{
    QTestState *qts = nv15_start();
    QGenericPCIBus gbus;
    QPCIDevice *dev;

    nv15_qpci_init(&gbus, qts);

    dev = qpci_device_find(&gbus.bus, QPCI_DEVFN(IA64_460GX_GXB_VGA_SLOT, 0));
    g_assert_nonnull(dev);
    g_assert_cmphex(qpci_config_readw(dev, PCI_VENDOR_ID), ==, NV15_VENDOR_ID);
    g_assert_cmphex(qpci_config_readw(dev, PCI_DEVICE_ID), ==, NV15_DEVICE_ID);
    g_assert_cmphex(qpci_config_readw(dev, PCI_CLASS_DEVICE), ==,
                    PCI_CLASS_DISPLAY_VGA);
    g_assert_cmphex(qpci_config_readw(dev, PCI_SUBSYSTEM_VENDOR_ID), ==,
                    NV15_SUBSYS_VENDOR);
    g_assert_cmphex(qpci_config_readw(dev, PCI_SUBSYSTEM_ID), ==,
                    NV15_SUBSYS_ID);

    /* BAR0: non-prefetchable MMIO register aperture. */
    g_assert_cmphex(qpci_config_readl(dev, PCI_BASE_ADDRESS_0), ==,
                    (uint32_t)IA64_NV15_MMIO_BASE |
                    PCI_BASE_ADDRESS_SPACE_MEMORY);
    /* BAR1: prefetchable framebuffer aperture. */
    g_assert_cmphex(qpci_config_readl(dev, PCI_BASE_ADDRESS_1), ==,
                    (uint32_t)IA64_NV15_FB_BASE |
                    PCI_BASE_ADDRESS_SPACE_MEMORY |
                    PCI_BASE_ADDRESS_MEM_PREFETCH);
    /* Expansion ROM (the NV15GL video BIOS is read from the ROM BAR). */
    g_assert_cmphex(qpci_config_readl(dev, PCI_ROM_ADDRESS) &
                    PCI_ROM_ADDRESS_MASK, ==, (uint32_t)IA64_NV15_ROM_BASE);

    g_free(dev);
    qtest_quit(qts);
}

/* The MMIO register aperture is live and identifies the NV15 chip. */
static void nv15_pmc_boot0(void)
{
    QTestState *qts = nv15_start();

    g_assert_cmphex(qtest_readl(qts, IA64_NV15_MMIO_BASE + NV15_PMC_BOOT_0),
                    ==, NV15_PMC_BOOT_0_VALUE);
    qtest_quit(qts);
}

/* The framebuffer BAR maps VRAM: writes read back verbatim. */
static void nv15_framebuffer(void)
{
    QTestState *qts = nv15_start();
    const uint32_t magic = 0xa5c30f69U;

    qtest_writel(qts, IA64_NV15_FB_BASE, magic);
    qtest_writel(qts, IA64_NV15_FB_BASE + 0x1000, ~magic);
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE), ==, magic);
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + 0x1000), ==, ~magic);
    qtest_quit(qts);
}

/* ====================================================================== *
 * FIFO / PGRAPH 2D command-engine tests.
 *
 * The tests above only prove the card's PCI/BAR identity.  These drive the
 * 2D engine the way the guest driver does: build RAMHT and the graphics /
 * DMA objects in RAMIN, then submit methods through the PIO FIFO, exercising
 * the puller -> RAMHT lookup -> class dispatch -> 2D op path.
 *
 * Programming model, per the envytools "nVidia Hardware Documentation"
 * (docs/nVidia Quadro2 Pro/, chapter 2, "RAMHT and the FIFO objects" and the
 * PGRAPH object-class table):
 *   - RAMHT is a hash table mapping a 32-bit handle to an engine id and an
 *     object's RAMIN address; the stored selector is shifted left by 4.
 *   - method 0 ("SetObject") binds the looked-up object to a subchannel;
 *     the object's class (8-bit on NV4:NV25, which NV15 is) selects the op.
 *   - Object classes used here, straight from that table:
 *       0x003d DMA read/write   0x0062 NV10_SURF2D   0x005e NV4_RECT
 *       0x0066 NV5_SIFC         0x0061 NV4_IFC       0x0064 NV5_INDEX (IIFC)
 *
 * RAMIN is reachable through the BAR0 window at +0x700000; the PIO FIFO
 * "USER" submission area is the BAR0 window at +0x800000, where a method
 * write lands at (chid << 16) | (subchannel << 13) | (method << 2).  Method
 * numbers below are dword indices, matching hw/display/geforce.c.
 * ====================================================================== */

#define NV15_RAMIN_WINDOW   0x00700000U
#define NV15_USER_WINDOW    0x00800000U
#define NV15_PFIFO_RAMHT    0x00002210U   /* RAMHT base/size register */

#define NV_CLASS_DMA        0x3dU
#define NV_CLASS_SURF2D     0x62U
#define NV_CLASS_RECT       0x5eU
#define NV_CLASS_SIFC       0x66U
#define NV_CLASS_IFC        0x61U
#define NV_CLASS_IIFC       0x64U
#define NV_ENGINE_GRAPH     0x01U

/* RAMIN layout built by these tests (byte offsets into RAMIN). */
#define NV15_RAMIN_RAMHT    0x1000U        /* 512-entry hash table       */
#define NV15_RAMIN_SURF     0x2000U
#define NV15_RAMIN_DMA      0x2100U
#define NV15_RAMIN_RECT     0x2200U
#define NV15_RAMIN_SIFC     0x2300U
#define NV15_RAMIN_IFC      0x2400U
#define NV15_RAMIN_IIFC     0x2500U

/* fifo_ramht = 0x10: table at RAMIN 0x1000, 2^9 entries (size field 0). */
#define NV15_RAMHT_CFG      0x00000010U
#define NV15_RAMHT_BITS     9

/* Arbitrary distinct object handles. */
#define NV15_H_SURF         0xbeef0001U
#define NV15_H_DMA          0xbeef0002U
#define NV15_H_RECT         0xbeef0003U
#define NV15_H_SIFC         0xbeef0004U
#define NV15_H_IFC          0xbeef0005U
#define NV15_H_IIFC         0xbeef0006U

static void nv_ramin_w(QTestState *qts, uint32_t off, uint32_t val)
{
    qtest_writel(qts, IA64_NV15_MMIO_BASE + NV15_RAMIN_WINDOW + off, val);
}

static uint32_t nv_ramin_r(QTestState *qts, uint32_t off)
{
    return qtest_readl(qts, IA64_NV15_MMIO_BASE + NV15_RAMIN_WINDOW + off);
}

/* Submit one PIO method to (chid, subchannel). */
static void nv_method(QTestState *qts, uint32_t chid, uint32_t subc,
                      uint32_t method, uint32_t param)
{
    uint64_t addr = IA64_NV15_MMIO_BASE + NV15_USER_WINDOW +
                    ((uint64_t)chid << 16) + ((uint64_t)subc << 13) +
                    ((uint64_t)method << 2);
    qtest_writel(qts, addr, param);
}

/* Reproduces nv_ramht_lookup()'s hash: fold the handle in bits-sized
 * chunks, mix in the channel id, then scale to the 8-byte entry stride. */
static uint32_t nv_ramht_hash(uint32_t handle, uint32_t chid, uint32_t bits)
{
    uint32_t hash = 0;
    uint32_t x = handle;

    while (x) {
        hash ^= x & ((1U << bits) - 1);
        x >>= bits;
    }
    hash ^= (chid & 0xf) << (bits - 4);
    return hash << 3;
}

/* Insert a RAMHT entry, forward-probing for a free slot exactly like the
 * lookup does, so colliding handles still resolve. */
static void nv_ramht_insert(QTestState *qts, uint32_t handle, uint32_t chid,
                            uint32_t engine, uint32_t obj_off)
{
    uint32_t size = (1U << NV15_RAMHT_BITS) << 3;
    uint32_t it = nv_ramht_hash(handle, chid, NV15_RAMHT_BITS);
    uint32_t start = it;

    while (nv_ramin_r(qts, NV15_RAMIN_RAMHT + it) != 0) {
        it = (it + 8) % size;
        g_assert_cmpuint(it, !=, start);   /* table full: test bug */
    }
    nv_ramin_w(qts, NV15_RAMIN_RAMHT + it, handle);
    nv_ramin_w(qts, NV15_RAMIN_RAMHT + it + 4,
               (chid << 24) | (engine << 16) | (obj_off >> 4));
}

/* A graphics object is just its class byte in word0 (+ zeroed context). */
static void nv_make_gr_object(QTestState *qts, uint32_t off, uint8_t cls)
{
    nv_ramin_w(qts, off + 0x0, cls);
    nv_ramin_w(qts, off + 0x4, 0);
    nv_ramin_w(qts, off + 0x8, 0);
}

/* A linear VRAM DMA object with base 0 and adjust 0 (flag bit 0x2000). */
static void nv_make_dma_object(QTestState *qts, uint32_t off)
{
    nv_ramin_w(qts, off + 0x0, 0x00002000);
    nv_ramin_w(qts, off + 0x4, 0);
    nv_ramin_w(qts, off + 0x8, 0);
}

/* Clear the hash table and point PFIFO at it. */
static void nv_engine_reset_ramht(QTestState *qts)
{
    uint32_t i;

    for (i = 0; i < ((1U << NV15_RAMHT_BITS) << 3); i += 4) {
        nv_ramin_w(qts, NV15_RAMIN_RAMHT + i, 0);
    }
    qtest_writel(qts, IA64_NV15_MMIO_BASE + NV15_PFIFO_RAMHT, NV15_RAMHT_CFG);
}

/* Liveness check: a crash in the engine kills QEMU, so a good register read
 * after the pathological submission proves the guard held. */
static void nv_assert_alive(QTestState *qts)
{
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_MMIO_BASE + NV15_PMC_BOOT_0),
                    ==, NV15_PMC_BOOT_0_VALUE);
}

/*
 * Smoke: a NV4_RECT solid fill through a NV10_SURF2D destination surface
 * must land in VRAM and be visible through the framebuffer BAR.  This walks
 * the whole PIO -> RAMHT -> SetObject -> 2D dispatch -> DMA-object write path.
 */
static void nv15_fifo_solid_rect(void)
{
    QTestState *qts = nv15_start();
    const uint32_t color = 0xaabbccddU;
    const uint32_t dst_ofs = 0x00010000U;   /* surface origin in VRAM  */
    const uint32_t pitch = 0x0400U;
    const uint32_t width = 4, height = 2;
    uint32_t x, y;

    nv_engine_reset_ramht(qts);

    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_make_gr_object(qts, NV15_RAMIN_RECT, NV_CLASS_RECT);

    nv_ramht_insert(qts, NV15_H_SURF, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_DMA,  0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_RECT, 0, NV_ENGINE_GRAPH, NV15_RAMIN_RECT);

    /* Subchannel 0: SURFACE_2D -> A8R8G8B8, pitch, dst DMA object + offset. */
    nv_method(qts, 0, 0, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 0, 0x0c0, 0x0a);                  /* A8R8G8B8, 4 bpp  */
    nv_method(qts, 0, 0, 0x0c1, (pitch << 16) | pitch);
    nv_method(qts, 0, 0, 0x062, NV15_H_DMA);            /* SetContextDmaDst */
    nv_method(qts, 0, 0, 0x0c3, dst_ofs);               /* dst offset       */

    /* Subchannel 1: NV4_RECT -> copy op, colour, one filled rectangle. */
    nv_method(qts, 0, 1, 0x000, NV15_H_RECT);
    nv_method(qts, 0, 1, 0x0bf, 3);                     /* SRCCOPY -> copy  */
    nv_method(qts, 0, 1, 0x0c1, color);
    nv_method(qts, 0, 1, 0x100, 0);                     /* (y<<16 | x) = 0  */
    nv_method(qts, 0, 1, 0x101, (height << 16) | width);/* size -> renders  */

    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            uint32_t off = dst_ofs + y * pitch + x * 4;
            g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + off),
                            ==, color);
        }
    }
    /* The pixel one past the rectangle must be untouched. */
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs + width * 4),
                    ==, 0);
    qtest_quit(qts);
}

/*
 * Crash regression (hardening H1): SIFC with zero dxds/dydt scale factors.
 * The engine computes 2^40 / scale; a zero divisor must be rejected before
 * the divide, not fault the host.
 */
static void nv15_sifc_zero_scale(void)
{
    QTestState *qts = nv15_start();

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_gr_object(qts, NV15_RAMIN_SIFC, NV_CLASS_SIFC);
    nv_ramht_insert(qts, NV15_H_SURF, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_SIFC, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SIFC);

    /* A bound surface so the SIFC pixel size resolves non-zero. */
    nv_method(qts, 0, 0, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 0, 0x0c0, 0x0a);           /* A8R8G8B8 */

    /* SIFC: a 1x1 source with a colour format, but dxds/dydt left at 0. */
    nv_method(qts, 0, 1, 0x000, NV15_H_SIFC);
    nv_method(qts, 0, 1, 0x0bf, 3);              /* operation           */
    nv_method(qts, 0, 1, 0x0c0, 4);              /* A8R8G8B8 -> 4 bytes  */
    nv_method(qts, 0, 1, 0x0c1, 0x00010001);     /* source h<<16 | w     */
    /* 0x0c2 (dxds) and 0x0c3 (dydt) deliberately omitted -> both zero.  */
    nv_method(qts, 0, 1, 0x0c6, 0);              /* source point: alloc  */
    nv_method(qts, 0, 1, 0x100, 0);              /* data word -> runs op */

    nv_assert_alive(qts);
    qtest_quit(qts);
}

/*
 * Crash regression (hardening H1): an unknown IFC colour format leaves the
 * pixel size 0; the "4 / colour_bytes" pixels-per-word divide must be
 * guarded.
 */
static void nv15_ifc_unknown_format(void)
{
    QTestState *qts = nv15_start();

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_IFC, NV_CLASS_IFC);
    nv_ramht_insert(qts, NV15_H_IFC, 0, NV_ENGINE_GRAPH, NV15_RAMIN_IFC);

    nv_method(qts, 0, 0, 0x000, NV15_H_IFC);
    nv_method(qts, 0, 0, 0x0c0, 0x00ff);         /* SET_COLOR_FORMAT: bad */

    nv_assert_alive(qts);
    qtest_quit(qts);
}

/*
 * Crash regression (hardening H2): an image-data method arriving before any
 * SET_SIZE/allocation must not dereference the NULL word buffer.
 */
static void nv15_iifc_data_without_alloc(void)
{
    QTestState *qts = nv15_start();

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_IIFC, NV_CLASS_IIFC);
    nv_ramht_insert(qts, NV15_H_IIFC, 0, NV_ENGINE_GRAPH, NV15_RAMIN_IIFC);

    nv_method(qts, 0, 0, 0x000, NV15_H_IIFC);
    nv_method(qts, 0, 0, 0x100, 0xdeadbeef);     /* data before any size  */

    nv_assert_alive(qts);
    qtest_quit(qts);
}

/*
 * DMA channels and the RAMFC channel switch.
 *
 * NV10-family RAMFC is 0x20 bytes per channel: DMA_PUT, DMA_GET, REF_CNT,
 * then DMA_INSTANCE in the low half and DMA_DCOUNT in the high half of
 * +0x0C (Linux nvkm/engine/fifo/nv10.c, nv10_fifo_ramfc).  The 0x40-byte
 * RAMFC with a semaphore word at +0x2C starts with NV17 (nv17.c).
 */
#define NV15_PFIFO_RAMFC    0x00002214U
#define NV15_PFIFO_PUSH0    0x00003200U
#define NV15_PFIFO_PULL0    0x00003250U
#define NV15_PFIFO_MODE     0x00002504U

#define NV15_RAMIN_RAMFC    0x3000U
#define NV15_RAMFC_CFG      (NV15_RAMIN_RAMFC >> 8)
#define NV15_RAMFC_STRIDE   0x20U
#define NV15_RAMIN_PUSH1    0x2600U        /* push-buffer DMA objects */
#define NV15_RAMIN_PUSH2    0x2700U
#define NV15_VRAM_PUSH1     0x00100000U
#define NV15_VRAM_PUSH2     0x00101000U

/* Push-buffer method header: subchannel 0, method 0x014 (REF_CNT), 1 word. */
#define NV15_PUSH_REF_CNT   ((1U << 18) | (0x014U << 2))

static uint32_t nv_ramfc_off(uint32_t chid, uint32_t reg)
{
    return NV15_RAMIN_RAMFC + chid * NV15_RAMFC_STRIDE + reg;
}

static uint32_t nv_user_r(QTestState *qts, uint32_t chid, uint32_t reg)
{
    return qtest_readl(qts, IA64_NV15_MMIO_BASE + NV15_USER_WINDOW +
                       ((uint64_t)chid << 16) + reg);
}

static void nv_user_w(QTestState *qts, uint32_t chid, uint32_t reg,
                      uint32_t val)
{
    qtest_writel(qts, IA64_NV15_MMIO_BASE + NV15_USER_WINDOW +
                 ((uint64_t)chid << 16) + reg, val);
}

static void nv_make_lin_dma_object(QTestState *qts, uint32_t off,
                                   uint32_t vram_base)
{
    nv_ramin_w(qts, off + 0x0, 0x00002000);
    nv_ramin_w(qts, off + 0x4, 0);
    nv_ramin_w(qts, off + 0x8, vram_base);
}

/*
 * Channels 1 and 2 are adjacent, so channel 1's +0x2C is channel 2's
 * DMA_INSTANCE word, and a 0x40 stride would read channel 2's slot for
 * channel 1.  Channel 2's +0x0C carries a non-zero DCOUNT.  Channel 0 is
 * not used: it is the current channel after reset, and the first switch
 * saves its empty CACHE1 state.
 */
static void nv15_fifo_dma_channel_switch(void)
{
    QTestState *qts = nv15_start();
    const uint32_t sentinel = 0x5a5a1234U;

    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_VRAM_PUSH1 + 0x0,
                 NV15_PUSH_REF_CNT);
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_VRAM_PUSH1 + 0x4, 0x11111111);
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_VRAM_PUSH1 + 0x8,
                 NV15_PUSH_REF_CNT);
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_VRAM_PUSH1 + 0xc, 0x33333333);
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_VRAM_PUSH2 + 0x0,
                 NV15_PUSH_REF_CNT);
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_VRAM_PUSH2 + 0x4, 0x22222222);

    nv_make_lin_dma_object(qts, NV15_RAMIN_PUSH1, NV15_VRAM_PUSH1);
    nv_make_lin_dma_object(qts, NV15_RAMIN_PUSH2, NV15_VRAM_PUSH2);

    for (uint32_t chid = 0; chid < 4; chid++) {
        for (uint32_t reg = 0; reg < NV15_RAMFC_STRIDE; reg += 4) {
            nv_ramin_w(qts, nv_ramfc_off(chid, reg), 0);
        }
    }
    nv_ramin_w(qts, nv_ramfc_off(1, 0xc), NV15_RAMIN_PUSH1 >> 4);
    nv_ramin_w(qts, nv_ramfc_off(2, 0xc),
               (0x0005U << 16) | (NV15_RAMIN_PUSH2 >> 4));
    nv_ramin_w(qts, nv_ramfc_off(3, 0xc), sentinel);

    /* The PUSH0, PULL0 and MODE writes start the puller: set them last. */
    qtest_writel(qts, IA64_NV15_MMIO_BASE + NV15_PFIFO_RAMFC, NV15_RAMFC_CFG);
    qtest_writel(qts, IA64_NV15_MMIO_BASE + NV15_PFIFO_PUSH0, 1);
    qtest_writel(qts, IA64_NV15_MMIO_BASE + NV15_PFIFO_PULL0, 1);
    qtest_writel(qts, IA64_NV15_MMIO_BASE + NV15_PFIFO_MODE,
                 (1U << 1) | (1U << 2));

    /* Switch 0 -> 1: channel 1's context comes from chid * 0x20. */
    nv_user_w(qts, 1, 0x40, 0x8);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, 0x8);
    g_assert_cmphex(nv_user_r(qts, 1, 0x48), ==, 0x11111111);

    /* Switch 1 -> 2: the save of channel 1 leaves channel 2's slot intact. */
    nv_user_w(qts, 2, 0x40, 0x8);
    g_assert_cmphex(nv_user_r(qts, 2, 0x44), ==, 0x8);
    g_assert_cmphex(nv_user_r(qts, 2, 0x48), ==, 0x22222222);
    g_assert_cmphex(nv_ramin_r(qts, nv_ramfc_off(1, 0x4)), ==, 0x8);
    g_assert_cmphex(nv_ramin_r(qts, nv_ramfc_off(1, 0x8)), ==, 0x11111111);
    g_assert_cmphex(nv_ramin_r(qts, nv_ramfc_off(1, 0xc)), ==,
                    NV15_RAMIN_PUSH1 >> 4);

    /* Switch 2 -> 1: the save of channel 2 stays inside its 0x20 bytes. */
    nv_user_w(qts, 1, 0x40, 0x10);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, 0x10);
    g_assert_cmphex(nv_user_r(qts, 1, 0x48), ==, 0x33333333);
    g_assert_cmphex(nv_ramin_r(qts, nv_ramfc_off(2, 0x4)), ==, 0x8);
    g_assert_cmphex(nv_ramin_r(qts, nv_ramfc_off(2, 0x8)), ==, 0x22222222);
    g_assert_cmphex(nv_ramin_r(qts, nv_ramfc_off(2, 0xc)) & 0xffff, ==,
                    NV15_RAMIN_PUSH2 >> 4);
    g_assert_cmphex(nv_ramin_r(qts, nv_ramfc_off(3, 0xc)), ==, sentinel);

    qtest_quit(qts);
}

/*
 * A surface object gets its DMA objects on one subchannel and is then bound
 * on another, as the Windows IA-64 NV4 display driver does (subchannels 1
 * and 7).  The bind loads the DMA objects again from the object's options
 * in RAMIN.  If those still read 0, RAMIN 0 acts as a page-table DMA object
 * with empty entries, and every pixel goes to VRAM page 0.
 */
#define NV15_RAMIN_DMA2     0x2800U
#define NV15_H_DMA2         0xbeef0007U

static void nv15_surf2d_rebind_keeps_dma(void)
{
    QTestState *qts = nv15_start();
    const uint32_t color = 0xff336699U;
    const uint32_t dst_ofs = 0x00020000U;
    const uint32_t pitch = 0x0400U;

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_make_dma_object(qts, NV15_RAMIN_DMA2);
    nv_make_gr_object(qts, NV15_RAMIN_RECT, NV_CLASS_RECT);
    nv_ramht_insert(qts, NV15_H_SURF, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_DMA,  0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_DMA2, 0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA2);
    nv_ramht_insert(qts, NV15_H_RECT, 0, NV_ENGINE_GRAPH, NV15_RAMIN_RECT);

    nv_method(qts, 0, 1, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 1, 0x061, NV15_H_DMA2);           /* SetContextDmaSrc */
    nv_method(qts, 0, 1, 0x062, NV15_H_DMA);            /* SetContextDmaDst */
    g_assert_cmphex(nv_ramin_r(qts, NV15_RAMIN_SURF + 0x8), ==,
                    (NV15_RAMIN_DMA >> 4 << 16) | (NV15_RAMIN_DMA2 >> 4));

    nv_method(qts, 0, 7, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 7, 0x0c0, 0x0a);                  /* A8R8G8B8         */
    nv_method(qts, 0, 7, 0x0c1, (pitch << 16) | pitch);
    nv_method(qts, 0, 7, 0x0c3, dst_ofs);

    nv_method(qts, 0, 2, 0x000, NV15_H_RECT);
    nv_method(qts, 0, 2, 0x0bf, 3);
    nv_method(qts, 0, 2, 0x0c1, color);
    nv_method(qts, 0, 2, 0x100, 0);
    nv_method(qts, 0, 2, 0x101, (1U << 16) | 2);

    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs), ==, color);
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs + 4), ==,
                    color);
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE), ==, 0);
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + 4), ==, 0);
    qtest_quit(qts);
}

/*
 * Graph object options (operation, colour format) belong to the object in
 * RAMIN and are reloaded on every bind (envytools, PGRAPH, "Graph object
 * options").  The Windows NV4 display driver keeps two IIFC objects, a ROP
 * one on subchannel 0 and a BLEND_PREMULT one on subchannel 7; rebinding
 * subchannel 0 must not write the other object's options into the first.
 */
#define NV15_RAMIN_IIFC2    0x2900U
#define NV15_H_IIFC2        0xbeef0008U

static void nv15_iifc_options_stay_per_object(void)
{
    QTestState *qts = nv15_start();

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_IIFC, NV_CLASS_IIFC);
    nv_make_gr_object(qts, NV15_RAMIN_IIFC2, NV_CLASS_IIFC);
    nv_make_gr_object(qts, NV15_RAMIN_RECT, NV_CLASS_RECT);
    nv_ramht_insert(qts, NV15_H_IIFC, 0, NV_ENGINE_GRAPH, NV15_RAMIN_IIFC);
    nv_ramht_insert(qts, NV15_H_IIFC2, 0, NV_ENGINE_GRAPH, NV15_RAMIN_IIFC2);
    nv_ramht_insert(qts, NV15_H_RECT, 0, NV_ENGINE_GRAPH, NV15_RAMIN_RECT);

    nv_method(qts, 0, 0, 0x000, NV15_H_IIFC);
    nv_method(qts, 0, 0, 0x0f9, 1);                     /* ROP_AND        */
    nv_method(qts, 0, 0, 0x0fa, 5);                     /* X8R8G8B8       */
    nv_method(qts, 0, 7, 0x000, NV15_H_IIFC2);
    nv_method(qts, 0, 7, 0x0f9, 5);                     /* BLEND_PREMULT  */
    nv_method(qts, 0, 7, 0x0fa, 4);                     /* A8R8G8B8       */
    nv_method(qts, 0, 0, 0x000, NV15_H_RECT);
    nv_method(qts, 0, 0, 0x000, NV15_H_IIFC);

    g_assert_cmphex((nv_ramin_r(qts, NV15_RAMIN_IIFC) >> 15) & 7, ==, 1);
    g_assert_cmphex((nv_ramin_r(qts, NV15_RAMIN_IIFC + 4) >> 8) & 0xff, ==,
                    5 + 9);
    g_assert_cmphex((nv_ramin_r(qts, NV15_RAMIN_IIFC2) >> 15) & 7, ==, 5);
    g_assert_cmphex((nv_ramin_r(qts, NV15_RAMIN_IIFC2 + 4) >> 8) & 0xff, ==,
                    4 + 9);
    qtest_quit(qts);
}

/*
 * BLEND_PREMULT of an X8R8G8B8 source (IFC colour format 5): the format has
 * no alpha, so every pixel is opaque, black included.  The SIFM path did this
 * already; IFC took the zero top byte as alpha and dropped black pixels.
 */
#define NV15_RAMIN_BETA     0x2a00U
#define NV15_H_BETA         0xbeef0009U
#define NV_CLASS_BETA1      0x72U

static void nv15_ifc_x8_blend_is_opaque(void)
{
    QTestState *qts = nv15_start();
    const uint32_t dst_ofs = 0x00030000U;
    const uint32_t pitch = 0x0400U;
    const uint32_t red = 0xffff0000U;

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_make_gr_object(qts, NV15_RAMIN_IFC, NV_CLASS_IFC);
    nv_make_gr_object(qts, NV15_RAMIN_BETA, NV_CLASS_BETA1);
    nv_ramht_insert(qts, NV15_H_SURF, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_DMA,  0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_IFC,  0, NV_ENGINE_GRAPH, NV15_RAMIN_IFC);
    nv_ramht_insert(qts, NV15_H_BETA, 0, NV_ENGINE_GRAPH, NV15_RAMIN_BETA);

    qtest_writel(qts, IA64_NV15_FB_BASE + dst_ofs, red);
    qtest_writel(qts, IA64_NV15_FB_BASE + dst_ofs + 4, red);

    nv_method(qts, 0, 0, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 0, 0x0c0, 0x0a);                  /* A8R8G8B8         */
    nv_method(qts, 0, 0, 0x0c1, (pitch << 16) | pitch);
    nv_method(qts, 0, 0, 0x062, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x0c3, dst_ofs);

    nv_method(qts, 0, 2, 0x000, NV15_H_BETA);
    nv_method(qts, 0, 2, 0x0c0, 0xffffffffU);           /* SetBeta 1.0      */

    nv_method(qts, 0, 1, 0x000, NV15_H_IFC);
    nv_method(qts, 0, 1, 0x0bf, 5);                     /* BLEND_PREMULT    */
    nv_method(qts, 0, 1, 0x0c0, 5);                     /* X8R8G8B8         */
    nv_method(qts, 0, 1, 0x0c1, 0);                     /* point 0,0        */
    nv_method(qts, 0, 1, 0x0c2, (1U << 16) | 2);        /* size out 2x1     */
    nv_method(qts, 0, 1, 0x0c3, (1U << 16) | 2);        /* size in 2x1      */
    nv_method(qts, 0, 1, 0x100, 0x00000000U);           /* black            */
    nv_method(qts, 0, 1, 0x101, 0x00ffffffU);           /* white            */

    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs) & 0xffffff,
                    ==, 0x000000);
    g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs + 4) &
                    0xffffff, ==, 0xffffff);
    qtest_quit(qts);
}

/*
 * A BLIT with a color key.  The first pixel has the key's color and a value
 * in the unused top byte (Longhorn's window buttons, TransparentBlt); the
 * second pixel has another color, with the same top byte as the key.
 */
#define NV15_RAMIN_BLIT     0x2e00U
#define NV15_H_BLIT         0xbeef000dU
#define NV15_RAMIN_CHROMA   0x2f00U
#define NV15_H_CHROMA       0xbeef000eU
#define NV_CLASS_BLIT       0x5fU
#define NV_CLASS_CHROMA     0x57U

static void nv15_blit_color_key(void)
{
    static const struct {
        uint32_t surface, key, src, dst;
    } cases[] = {
        /* two X8R8G8B8 pixels, then two R5G6B5 and two X1R5G5B5 ones */
        { 0x07, 0xffff00ff, 0x00ff00ff, 0x11223344 },
        { 0x07, 0xffff00ff, 0xffff00ff, 0x11223344 },
        { 0x07, 0xffff00ff, 0xffff00fe, 0xffff00fe },
        { 0x07, 0x00ff00ff, 0x00ff00ff, 0x00ff00ff },
        { 0x04, 0xfffff81f, 0xf81ff81e, 0x1122f81e },
        { 0x04, 0xfffff81f, 0x781ff81f, 0x781f3344 },
        { 0x02, 0xffff7c1f, 0xfc1f7c1f, 0x11223344 },
    };
    const uint32_t src_ofs = 0x00030000U, dst_ofs = 0x00031000U;
    const uint32_t pitch = 0x0400U;
    QTestState *qts = nv15_start();

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_make_gr_object(qts, NV15_RAMIN_BLIT, NV_CLASS_BLIT);
    nv_make_gr_object(qts, NV15_RAMIN_CHROMA, NV_CLASS_CHROMA);
    nv_ramht_insert(qts, NV15_H_SURF, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_DMA,  0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_BLIT, 0, NV_ENGINE_GRAPH, NV15_RAMIN_BLIT);
    nv_ramht_insert(qts, NV15_H_CHROMA, 0, NV_ENGINE_GRAPH,
                    NV15_RAMIN_CHROMA);
    nv_method(qts, 0, 0, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 0, 0x061, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x062, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x0c1, (pitch << 16) | pitch);
    nv_method(qts, 0, 0, 0x0c2, src_ofs);
    nv_method(qts, 0, 0, 0x0c3, dst_ofs);
    nv_method(qts, 0, 1, 0x000, NV15_H_CHROMA);
    nv_method(qts, 0, 2, 0x000, NV15_H_BLIT);
    nv_method(qts, 0, 2, 0x061, NV15_H_CHROMA);
    nv_method(qts, 0, 2, 0x0bf, 3);                     /* SRCCOPY          */

    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        uint32_t width = cases[i].surface == 0x07 ? 1 : 2;

        qtest_writel(qts, IA64_NV15_FB_BASE + src_ofs, cases[i].src);
        qtest_writel(qts, IA64_NV15_FB_BASE + dst_ofs, 0x11223344);
        nv_method(qts, 0, 0, 0x0c0, cases[i].surface);
        nv_method(qts, 0, 1, 0x0c1, cases[i].key);
        nv_method(qts, 0, 2, 0x0c0, 0);
        nv_method(qts, 0, 2, 0x0c1, 0);
        nv_method(qts, 0, 2, 0x0c2, 1U << 16 | width);
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs), ==,
                        cases[i].dst);
    }
    qtest_quit(qts);
}

/* Subchannel 0 is the surface, 1 to 7 are an object of each class. */
#define NV15_2D_DST         0x00040000U
#define NV15_2D_SRC         0x00048000U
#define NV15_2D_PITCH       0x0100U
#define NV_CLASS_NULL       0x30U

static QTestState *nv15_2d_start(const uint8_t *classes, unsigned n)
{
    QTestState *qts = nv15_start();

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_SURF, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_DMA, 0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_method(qts, 0, 0, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 0, 0x062, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x0c0, 0x0a);                  /* A8R8G8B8         */
    nv_method(qts, 0, 0, 0x0c1, NV15_2D_PITCH << 16 | NV15_2D_PITCH);
    nv_method(qts, 0, 0, 0x0c3, NV15_2D_DST);
    for (unsigned i = 0; i < n; i++) {
        nv_make_gr_object(qts, 0x4000 + i * 0x100, classes[i]);
        nv_ramht_insert(qts, 0xbeef0100 + i, 0, NV_ENGINE_GRAPH,
                        0x4000 + i * 0x100);
        nv_method(qts, 0, i + 1, 0x000, 0xbeef0100 + i);
    }
    return qts;
}

static uint32_t nv15_2d_pixel(QTestState *qts, int x, int y)
{
    return qtest_readl(qts, IA64_NV15_FB_BASE + NV15_2D_DST +
                       y * NV15_2D_PITCH + x * 4);
}

static void nv15_2d_clear(QTestState *qts)
{
    for (int i = 0; i < 64; i++) {
        qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_DST +
                     i / 8 * NV15_2D_PITCH + i % 8 * 4, 0);
    }
}

static void nv15_2d_check(QTestState *qts, const char *const rows[8])
{
    for (int y = 0; y < 8; y++) {
        char line[9] = "";

        for (int x = 0; x < 8; x++) {
            line[x] = nv15_2d_pixel(qts, x, y) ? '#' : '.';
        }
        g_assert_cmpstr(line, ==, rows[y]);
    }
}

/*
 * The raster operation code is the truth table of its three operands: with
 * S = CC, D = AA and the pattern F0 the result is the code.
 */
static void nv15_raster_operations(void)
{
    static const uint8_t classes[] = { NV_CLASS_RECT, 0x43, 0x44 };
    QTestState *qts = nv15_2d_start(classes, ARRAY_SIZE(classes));

    nv_method(qts, 0, 3, 0x0c4, 0xf0f0f0f0);
    nv_method(qts, 0, 3, 0x0c5, 0xf0f0f0f0);
    nv_method(qts, 0, 1, 0x0bf, 1);                     /* ROP_AND          */
    nv_method(qts, 0, 1, 0x0c1, 0xcccccccc);
    for (uint32_t rop = 0; rop < 256; rop++) {
        qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_DST, 0xaaaaaaaa);
        nv_method(qts, 0, 2, 0x0c0, rop);
        nv_method(qts, 0, 1, 0x100, 0);
        nv_method(qts, 0, 1, 0x101, 1U << 16 | 1);
        g_assert_cmphex(nv15_2d_pixel(qts, 0, 0), ==, rop * 0x01010101);
    }
    qtest_quit(qts);
}

/*
 * The operation and the user clip belong to the object in RAMIN: X.Org's nv
 * driver sets them only there, and two objects of one class keep their own.
 * A method changes them in the object that is bound.
 */
static void nv15_object_options(void)
{
    static const uint8_t classes[] = { NV_CLASS_RECT, NV_CLASS_RECT, 0x43,
                                       0x19, NV_CLASS_NULL };
    static const uint32_t word0[] = {
        NV_CLASS_RECT | 1u << 15 | 1u << 13,            /* ROP_AND, clip    */
        NV_CLASS_RECT | 3u << 15,                       /* SRCCOPY          */
    };
    static const uint32_t expected[][2] = {     /* inside the clip, outside */
        { 0xf0f0f0f0, 0x0f0f0f0f }, { 0xffffffff, 0xffffffff },
        { 0x00000000, 0xffffffff }, { 0xffffffff, 0xffffffff },
    };
    QTestState *qts = nv15_2d_start(classes, ARRAY_SIZE(classes));

    nv_method(qts, 0, 3, 0x0c0, 0x66);                  /* XOR              */
    nv_method(qts, 0, 4, 0x0c0, 0);                     /* 2 x 8 at 0,0     */
    nv_method(qts, 0, 4, 0x0c1, 8U << 16 | 2);
    for (int i = 0; i < 2; i++) {
        nv_ramin_w(qts, 0x4000 + i * 0x100, word0[i]);
        nv_method(qts, 0, i + 1, 0x000, 0xbeef0100 + i);
        nv_method(qts, 0, i + 1, 0x0c1, 0xffffffff);
    }
    for (int x = 0; x < 4; x++) {
        qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_DST + x * 4, 0x0f0f0f0f);
    }
    for (int i = 0; i < ARRAY_SIZE(expected); i++) {
        nv_method(qts, 0, 1 + i % 2, 0x100, 0);
        nv_method(qts, 0, 1 + i % 2, 0x101, 1U << 16 | 4);
        g_assert_cmphex(nv15_2d_pixel(qts, 1, 0), ==, expected[i][0]);
        g_assert_cmphex(nv15_2d_pixel(qts, 2, 0), ==, expected[i][1]);
    }
    nv_method(qts, 0, 1, 0x0bf, 3);
    nv_method(qts, 0, 1, 0x061, 0xbeef0104);            /* no clip object   */
    g_assert_cmphex(nv_ramin_r(qts, 0x4000), ==, NV_CLASS_RECT | 3u << 15);
    g_assert_cmphex(nv_ramin_r(qts, 0x4100), ==, word0[1]);
    qtest_quit(qts);
}

/*
 * A bitmap pattern pixel with an alpha of 0 is not drawn, with a raster
 * operation that reads the pattern or without.  The shape is 8x8, 64x1 or
 * 1x64, and the bitmap format gives the order of the bits in a byte.
 */
static void nv15_pattern(void)
{
    static const struct {
        uint32_t rop, format, shape;
        const char *row0, *row1;
    } t[] = {
        { 0xf0, 2, 0, "##......", "#......." },
        { 0xf0, 1, 0, "......##", ".......#" },
        { 0x55, 2, 0, "##......", "#......." },
        { 0xff, 2, 0, "##......", "#......." },
        { 0xf0, 2, 1, "##......", "##......" },
        { 0xf0, 2, 2, "########", "########" },
    };
    static const uint8_t classes[] = { NV_CLASS_RECT, 0x43, 0x44 };
    QTestState *qts = nv15_2d_start(classes, ARRAY_SIZE(classes));

    nv_method(qts, 0, 1, 0x0bf, 1);                     /* ROP_AND          */
    nv_method(qts, 0, 3, 0x0c0, 3);                     /* A8R8G8B8         */
    nv_method(qts, 0, 3, 0x0c4, 0x00ffffff);
    nv_method(qts, 0, 3, 0x0c5, 0xff123456);
    for (int i = 0; i < ARRAY_SIZE(t); i++) {
        for (int y = 0; y < 2; y++) {
            for (int x = 0; x < 8; x++) {
                qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_DST +
                                  y * NV15_2D_PITCH + x * 4, 0x0055aa00);
            }
        }
        nv_method(qts, 0, 2, 0x0c0, t[i].rop);
        nv_method(qts, 0, 3, 0x0c1, t[i].format);
        nv_method(qts, 0, 3, 0x0c2, t[i].shape);
        nv_method(qts, 0, 3, 0x0c6, 0x00000103);
        nv_method(qts, 0, 3, 0x0c7, 0);
        nv_method(qts, 0, 1, 0x100, 0);
        nv_method(qts, 0, 1, 0x101, 2U << 16 | 8);
        for (int y = 0; y < 2; y++) {
            char line[9] = { };

            for (int x = 0; x < 8; x++) {
                line[x] = nv15_2d_pixel(qts, x, y) == 0x0055aa00 ? '.' : '#';
            }
            g_assert_cmpstr(line, ==, y ? t[i].row1 : t[i].row0);
        }
    }

    /* On a Y8 surface the alpha is above the luminance. */
    nv_method(qts, 0, 0, 0x0c0, 0x01);
    nv_method(qts, 0, 2, 0x0c0, 0xf0);
    nv_method(qts, 0, 3, 0x0c1, 2);
    nv_method(qts, 0, 3, 0x0c2, 0);
    nv_method(qts, 0, 3, 0x0c4, 0x00000044);
    nv_method(qts, 0, 3, 0x0c5, 0x0000ff05);
    nv_method(qts, 0, 3, 0x0c6, 0x00000005);
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_DST, 0x55555555);
    nv_method(qts, 0, 1, 0x100, 0);
    nv_method(qts, 0, 1, 0x101, 1U << 16 | 4);
    g_assert_cmphex(nv15_2d_pixel(qts, 0, 0), ==, 0x55055505);
    qtest_quit(qts);
}

/*
 * LIN leaves out its last pixel, a polyline goes on from the last vertex of
 * whichever method, and the CLIP object bounds both.
 */
static void nv15_lines(void)
{
    static const uint8_t classes[] = { 0x5c, 0x19, NV_CLASS_NULL,
                                       NV_CLASS_RECT };
    static const char *const poly[8] = {
        "........",
        ".#####..",
        "....##..",
        "....#...",
        "...##...",
        "........",
        "........",
        "........",
    };
    static const char *const clipped[8] = {
        "........",
        "..##....",
        "........",
        "........",
        "...#....",
        "........",
        "........",
        "........",
    };
    static const char *const filled[8] = {
        "........",
        "..##....",
        "..##....",
        "..##....",
        "..##....",
        "........",
        "........",
        "........",
    };
    QTestState *qts = nv15_2d_start(classes, ARRAY_SIZE(classes));

    nv_method(qts, 0, 2, 0x0c0, 1U << 16 | 2);          /* from 2,1         */
    nv_method(qts, 0, 2, 0x0c1, 4U << 16 | 2);          /* 2 x 4            */
    for (int i = 0; i < 3; i++) {
        nv15_2d_clear(qts);
        if (i) {                                        /* SetContextClip   */
            nv_method(qts, 0, 1, 0x061, 0xbeef0100 + i);
        }
        nv_method(qts, 0, 1, 0x0bf, 3);
        nv_method(qts, 0, 1, 0x0c1, 0xffffffff);
        nv_method(qts, 0, 1, 0x100, 1U << 16 | 1);      /* LINE 1,1 to 5,1  */
        nv_method(qts, 0, 1, 0x101, 1U << 16 | 5);
        nv_method(qts, 0, 1, 0x140, 2U << 16 | 5);      /* POLYLINE to 5,2  */
        nv_method(qts, 0, 1, 0x141, 2U << 16 | 4);      /* 4,2              */
        nv_method(qts, 0, 1, 0x140, 4U << 16 | 4);      /* 4,4              */
        nv_method(qts, 0, 1, 0x141, 4U << 16 | 2);      /* and 2,4          */
        nv15_2d_check(qts, i == 1 ? clipped : poly);
    }
    nv15_2d_clear(qts);
    nv_method(qts, 0, 4, 0x061, 0xbeef0101);
    nv_method(qts, 0, 4, 0x0bf, 3);
    nv_method(qts, 0, 4, 0x0c1, 0xffffffff);
    nv_method(qts, 0, 4, 0x100, 0);
    nv_method(qts, 0, 4, 0x101, 8U << 16 | 8);
    nv15_2d_check(qts, filled);
    qtest_quit(qts);
}

/* Two triangles with a common edge, drawn with XOR: each pixel once. */
static void nv15_triangles(void)
{
    static const uint8_t classes[] = { 0x5d, 0x43 };
    static const char *const first[8] = {
        "........", ".####...", ".###....", ".##.....", ".#......",
        "........", "........", "........",
    };
    static const char *const both[8] = {
        "........", ".####...", ".####...", ".####...", ".####...",
        "........", "........", "........",
    };
    QTestState *qts = nv15_2d_start(classes, ARRAY_SIZE(classes));

    nv15_2d_clear(qts);
    nv_method(qts, 0, 2, 0x0c0, 0x66);
    nv_method(qts, 0, 1, 0x0bf, 1);
    nv_method(qts, 0, 1, 0x0c1, 0x00ffffff);
    nv_method(qts, 0, 1, 0x0c4, 1U << 16 | 1);
    nv_method(qts, 0, 1, 0x0c5, 1U << 16 | 5);
    nv_method(qts, 0, 1, 0x0c6, 5U << 16 | 1);
    nv15_2d_check(qts, first);
    nv_method(qts, 0, 1, 0x100, 5U << 16 | 5);          /* TRIMESH          */
    nv15_2d_check(qts, both);
    qtest_quit(qts);
}

/* One line of a scaled image: source format, FORMAT, POINT, DU_DX, clip. */
static void nv15_scaled_image_class(uint8_t class)
{
    const uint8_t classes[] = { class };
    static const struct {
        uint32_t format, filter, point, du, clip_x, clip_w;
        uint32_t src[2], dst[4];
    } cases[] = {
        /* A8R8G8B8 to twice the size: nearest, then blended */
        { 3, 0x00020000, 0, 0x80000, 0, 8, { 0, 0x80808080 },
          { 0, 0, 0x80808080, 0x80808080 } },
        { 3, 0x01010000, 0xfffc, 0x80000, 0, 8, { 0, 0x80808080 },
          { 0, 0x20202020, 0x60606060, 0x80808080 } },
        { 3, 0x01020000, 0x0004, 0x80000, 0, 8, { 0, 0x80808080 },
          { 0, 0x20202020, 0x60606060, 0x80808080 } },
        /* the clip rectangle does not move the source */
        { 3, 0x01010000, 0xfffc, 0x80000, 1, 2, { 0, 0x80808080 },
          { 0x11111111, 0x20202020, 0x60606060, 0x11111111 } },
        /* X8R8G8B8 and R5G6B5 are opaque */
        { 4, 0x00020000, 0, 0x80000, 0, 8, { 0x123456, 0x80808080 },
          { 0xff123456, 0xff123456, 0xff808080, 0xff808080 } },
        { 7, 0x00020000, 0, 0x80000, 0, 8, { 0x001ff800, 0 },
          { 0xffff0000, 0xffff0000, 0xff0000ff, 0xff0000ff } },
        /* YUYV and UYVY: grey and red */
        { 5, 0x00020000, 0, 0x80000, 0, 8, { 0x80908090, 0 },
          { 0xff959595, 0xff959595, 0xff959595, 0xff959595 } },
        { 5, 0x00020000, 0, 0x80000, 0, 8, { 0xf0515a51, 0 },
          { 0xffff0000, 0xffff0000, 0xffff0000, 0xffff0000 } },
        { 6, 0x00020000, 0, 0x80000, 0, 8, { 0x51f0515a, 0 },
          { 0xffff0000, 0xffff0000, 0xffff0000, 0xffff0000 } },
    };
    QTestState *qts = nv15_2d_start(classes, ARRAY_SIZE(classes));

    nv_method(qts, 0, 1, 0x061, NV15_H_DMA);
    nv_method(qts, 0, 1, 0x066, NV15_H_SURF);
    nv_method(qts, 0, 1, 0x0c1, 3);                     /* SRCCOPY          */
    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        for (int x = 0; x < 4; x++) {
            qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_DST + x * 4,
                         0x11111111);
        }
        qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_SRC, cases[i].src[0]);
        qtest_writel(qts, IA64_NV15_FB_BASE + NV15_2D_SRC + 4,
                     cases[i].src[1]);
        nv_method(qts, 0, 1, 0x0c0, cases[i].format);
        nv_method(qts, 0, 1, 0x0c2, cases[i].clip_x);
        nv_method(qts, 0, 1, 0x0c3, 1U << 16 | cases[i].clip_w);
        nv_method(qts, 0, 1, 0x0c4, 0);
        nv_method(qts, 0, 1, 0x0c5, 1U << 16 | 4);
        nv_method(qts, 0, 1, 0x0c6, cases[i].du);
        nv_method(qts, 0, 1, 0x0c7, 0x100000);
        nv_method(qts, 0, 1, 0x100, 1U << 16 | 2);
        nv_method(qts, 0, 1, 0x101, cases[i].filter | 64);
        nv_method(qts, 0, 1, 0x102, NV15_2D_SRC);
        nv_method(qts, 0, 1, 0x103, cases[i].point);
        for (int x = 0; x < 4; x++) {
            g_assert_cmphex(nv15_2d_pixel(qts, x, 0), ==, cases[i].dst[x]);
        }
    }
    qtest_quit(qts);
}

static void nv15_scaled_image(void)
{
    nv15_scaled_image_class(0x77);
    nv15_scaled_image_class(0x89);
}

/* ====================================================================== *
 * Limits of the register file and the command engine.  Each value below is
 * one that a guest can write; the card must keep to its own memory, stay
 * alive and answer.
 *
 * Register widths: envytools rnndb/fifo/nv4_pfifo.xml and the hardware
 * tests hwtest/pgraph_class_m2mf.cc.
 * ====================================================================== */

#define NV_CLASS_M2MF       0x39U
#define NV_CLASS_CELSIUS    0x96U
#define NV_CLASS_TFC        0x7bU
#define NV_CLASS_GDI        0x4aU
#define NV_CLASS_NULL       0x30U

#define NV15_RAMIN_OBJ      0x2b00U
#define NV15_H_OBJ          0xbeef000aU
#define NV15_RAMIN_NULL     0x2c00U
#define NV15_H_NULL         0xbeef000bU
#define NV15_RAMIN_BAR0     0x2d00U
#define NV15_H_BAR0         0xbeef000cU

#define NV15_PBUS_CONFIG    0x00001800U   /* PCI configuration mirror */
#define NV15_CACHE1_PUT     0x00003210U
#define NV15_CACHE1_GET     0x00003270U
#define NV15_CACHE1_WINDOW  0x00003800U
#define NV15_PTIMER_NUM     0x00009200U
#define NV15_PGRAPH_STATUS  0x00400700U
#define NV15_PCRTC_START    0x00600800U
#define NV15_CRTC_INDEX     0x006013d4U
#define NV15_PRAMDAC_GENERAL 0x00680600U
#define NV15_PRMDIO_DAC     0x006813c6U   /* VGA ports 3C6h to 3C9h */

static uint32_t nv_reg_r(QTestState *qts, uint32_t reg)
{
    return qtest_readl(qts, IA64_NV15_MMIO_BASE + reg);
}

static void nv_reg_w(QTestState *qts, uint32_t reg, uint32_t val)
{
    qtest_writel(qts, IA64_NV15_MMIO_BASE + reg, val);
}

static uint32_t nv_float(float f)
{
    uint32_t v;

    memcpy(&v, &f, sizeof(v));
    return v;
}

/* Object handle on subchannel subc of channel 0, for a class of its own. */
static void nv_bind_class(QTestState *qts, uint32_t subc, uint8_t cls)
{
    nv_make_gr_object(qts, NV15_RAMIN_OBJ, cls);
    nv_ramht_insert(qts, NV15_H_OBJ, 0, NV_ENGINE_GRAPH, NV15_RAMIN_OBJ);
    nv_method(qts, 0, subc, 0x000, NV15_H_OBJ);
}

/* SURFACE_2D on subchannel 0: A8R8G8B8 in VRAM at dst_ofs. */
static void nv_bind_surface(QTestState *qts, uint32_t dst_ofs, uint32_t pitch)
{
    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_SURF, 0, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_DMA,  0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_method(qts, 0, 0, 0x000, NV15_H_SURF);
    nv_method(qts, 0, 0, 0x0c0, 0x0a);
    nv_method(qts, 0, 0, 0x0c1, (pitch << 16) | pitch);
    nv_method(qts, 0, 0, 0x062, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x0c3, dst_ofs);
}

/*
 * A method for the software engine (engine 0, the state after reset) goes to
 * the CACHE1 entry at PUT.  PUT holds only a CACHE1 index, and the upper half
 * of the 256-entry window is an alias of the lower one.
 */
static void nv15_cache1_index(void)
{
    QTestState *qts = nv15_start();
    const uint32_t bad_put[] = { 0x10c, 0x40000000, 0xfffffffc, 0xff, 0x3ff };

    nv_method(qts, 0, 0, 0x040, 0xcafe0001);
    g_assert_cmphex(nv_reg_r(qts, NV15_CACHE1_PUT), ==, 4);
    g_assert_cmphex(nv_reg_r(qts, NV15_CACHE1_WINDOW), ==, 0x040 << 2);
    g_assert_cmphex(nv_reg_r(qts, NV15_CACHE1_WINDOW + 4), ==, 0xcafe0001);
    g_assert_cmphex(nv_reg_r(qts, NV15_CACHE1_WINDOW + 0x400), ==, 0x040 << 2);
    g_assert_cmphex(nv_reg_r(qts, NV15_CACHE1_WINDOW + 0x404), ==, 0xcafe0001);

    for (int i = 0; i < ARRAY_SIZE(bad_put); i++) {
        uint32_t put;

        nv_reg_w(qts, NV15_CACHE1_PUT, bad_put[i]);
        put = nv_reg_r(qts, NV15_CACHE1_PUT);
        g_assert_cmphex(put & 3, ==, 0);
        g_assert_cmphex(put, <, 0x400);
        nv_method(qts, 0, 0, 0x040, 0xcafe0100 + i);
        nv_method(qts, 0, 0, 0x040, 0xcafe0200 + i);
        g_assert_cmphex(nv_reg_r(qts, NV15_CACHE1_WINDOW + put * 2 + 4), ==,
                        0xcafe0100 + i);
        g_assert_cmphex(nv_reg_r(qts, NV15_PTIMER_NUM), ==, 0);
    }
    nv_assert_alive(qts);
    qtest_quit(qts);
}

/*
 * The mirror of the PCI configuration space takes byte and word accesses up
 * to its last byte, and they change nothing beside them.
 */
static void nv15_config_mirror(void)
{
    QTestState *qts = nv15_start();
    const uint64_t cfg = IA64_NV15_MMIO_BASE + NV15_PBUS_CONFIG;

    g_assert_cmphex(qtest_readl(qts, cfg), ==,
                    (NV15_DEVICE_ID << 16) | NV15_VENDOR_ID);
    g_assert_cmphex(qtest_readw(qts, cfg + 2), ==, NV15_DEVICE_ID);
    g_assert_cmphex(qtest_readb(qts, cfg + 3), ==, NV15_DEVICE_ID >> 8);

    /* The mirrored subsystem ID at 40h is writable in all 32 bits. */
    qtest_writel(qts, cfg + 0x40, 0x11223344);
    qtest_writeb(qts, cfg + 0x41, 0x55);
    g_assert_cmphex(qtest_readl(qts, cfg + 0x40), ==, 0x11225544);
    qtest_writew(qts, cfg + 0x40, 0x6677);
    g_assert_cmphex(qtest_readl(qts, cfg + 0x40), ==, 0x11226677);
    qtest_writew(qts, cfg + 0x42, 0x8899);
    g_assert_cmphex(qtest_readl(qts, cfg + 0x40), ==, 0x88996677);

    /* The AGP command keeps its defined bits only (AGP 2.0, 6.1.10). */
    qtest_writel(qts, cfg + 0x4c, 0xffffffff);
    g_assert_cmphex(qtest_readl(qts, cfg + 0x4c), ==, 0xff000107);

    for (int i = 0xf8; i < 0x100; i++) {
        qtest_writeb(qts, cfg + i, 0xff);
        qtest_readb(qts, cfg + i);
    }
    qtest_writew(qts, cfg + 0xfe, 0xffff);
    qtest_readw(qts, cfg + 0xfe);
    qtest_writel(qts, cfg + 0xfc, 0xffffffff);
    qtest_readl(qts, cfg + 0xfc);

    nv_assert_alive(qts);
    qtest_quit(qts);
}

/*
 * LINE_COUNT keeps 11 bits and LINE_LENGTH_IN 22 (hwtest MthdM2mfLineCount,
 * MthdM2mfLineLength), so 801h lines are one line.
 */
static void nv15_m2mf_line_count(void)
{
    QTestState *qts = nv15_start();
    const uint32_t src = 0x00040000U, dst = 0x00050000U;
    const uint32_t counts[] = { 1, 0x801, 0x10001, 0xfffff801 };

    nv_engine_reset_ramht(qts);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_make_gr_object(qts, NV15_RAMIN_NULL, NV_CLASS_NULL);
    nv_ramht_insert(qts, NV15_H_DMA, 0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_NULL, 0, NV_ENGINE_GRAPH, NV15_RAMIN_NULL);
    nv_bind_class(qts, 0, NV_CLASS_M2MF);
    nv_method(qts, 0, 0, 0x060, NV15_H_NULL);           /* no notifier */
    nv_method(qts, 0, 0, 0x061, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x062, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x0c5, 0x100);                 /* pitch in    */
    nv_method(qts, 0, 0, 0x0c6, 0x100);                 /* pitch out   */
    nv_method(qts, 0, 0, 0x0c9, 0x101);
    qtest_writel(qts, IA64_NV15_FB_BASE + src, 0x11111111);
    qtest_writel(qts, IA64_NV15_FB_BASE + src + 4, 0x33333333);
    qtest_writel(qts, IA64_NV15_FB_BASE + src + 0x100, 0x22222222);

    for (int i = 0; i < ARRAY_SIZE(counts); i++) {
        qtest_writel(qts, IA64_NV15_FB_BASE + dst, 0);
        qtest_writel(qts, IA64_NV15_FB_BASE + dst + 4, 0);
        qtest_writel(qts, IA64_NV15_FB_BASE + dst + 0x100, 0);
        nv_method(qts, 0, 0, 0x0c3, src);
        nv_method(qts, 0, 0, 0x0c4, dst);
        nv_method(qts, 0, 0, 0x0c7, i ? 0x400004 : 4);  /* line length */
        nv_method(qts, 0, 0, 0x0c8, counts[i]);
        nv_method(qts, 0, 0, 0x0ca, 0);                 /* start       */
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst), ==,
                        0x11111111);
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst + 4), ==, 0);
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst + 0x100), ==,
                        0);
    }
    qtest_quit(qts);
}

/* The size field of RAMHT has two bits: every value gives a table of 4-32K. */
static void nv15_ramht_size(void)
{
    QTestState *qts = nv15_start();
    const uint32_t sizes[] = { 0x04, 0x14, 0x17, 0x1c, 0xff };

    for (int i = 0; i < ARRAY_SIZE(sizes); i++) {
        nv_reg_w(qts, NV15_PFIFO_RAMHT, NV15_RAMHT_CFG | sizes[i] << 16);
        nv_method(qts, 0, 0, 0x000, 0xdead0001);        /* not in RAMHT */
        nv_assert_alive(qts);
    }
    qtest_quit(qts);
}

/* A TFC image drawn with more bytes per pixel than it was sized for. */
static void nv15_tfc_format_after_size(void)
{
    QTestState *qts = nv15_start();
    const uint32_t dst_ofs = 0x00060000U;
    const uint32_t width = 1024, words = width / 2;

    nv_engine_reset_ramht(qts);
    nv_bind_surface(qts, dst_ofs, 0x1000);
    nv_bind_class(qts, 1, NV_CLASS_TFC);
    nv_method(qts, 0, 1, 0x0c0, 1);                     /* R5G6B5: 2 bytes  */
    nv_method(qts, 0, 1, 0x0c1, 0);
    nv_method(qts, 0, 1, 0x0c2, (1U << 16) | width);    /* sizes the image  */
    nv_method(qts, 0, 1, 0x0c3, width << 16);
    nv_method(qts, 0, 1, 0x0c4, 1U << 16);
    nv_method(qts, 0, 1, 0x0c0, 4);                     /* A8R8G8B8: 4      */
    for (uint32_t i = 0; i < words; i++) {
        nv_method(qts, 0, 1, 0x100, 0x11110000 + i);
    }
    for (uint32_t i = 0; i < width; i++) {
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs + i * 4),
                        ==, i < words ? 0x11110000 + i : 0);
    }
    qtest_quit(qts);
}

/* Address space of the QEMU process in MB, or 0 where /proc does not tell. */
static long nv_vm_size_mb(QTestState *qts)
{
    g_autofree char *name = g_strdup_printf("/proc/%d/statm",
                                            (int)qtest_pid(qts));
    g_autofree char *text = NULL;

    if (!g_file_get_contents(name, &text, NULL, NULL)) {
        return 0;
    }
    return atol(text) / 1024 * getpagesize() / 1024;
}

/*
 * The size of an image from the processor makes no memory by itself: the
 * memory grows with the data.
 */
static void nv15_image_memory(void)
{
    QTestState *qts = nv15_start();
    const uint32_t dst_ofs = 0x00060000U;
    const uint32_t huge = 0x8000U << 16 | 0x7fff;
    const struct {
        uint8_t cls;
        uint32_t format, size, start;       /* methods */
    } image[] = {
        { NV_CLASS_TFC, 0x0c0, 0x0c2, 0x0c3 },
        { NV_CLASS_SIFC, 0x0c0, 0x0c1, 0x0c6 },
        { NV_CLASS_IIFC, 0x0fa, 0x0ff, 0x0ff },
        { NV_CLASS_GDI, 0x0c0, 0x1fe, 0x1ff },
        { NV_CLASS_GDI, 0x0c0, 0x2fd, 0x2ff },
    };
    long before = nv_vm_size_mb(qts);

    nv_engine_reset_ramht(qts);
    nv_bind_surface(qts, dst_ofs, 0x100);
    for (int i = 0; i < ARRAY_SIZE(image); i++) {
        nv_bind_class(qts, 1, image[i].cls);
        nv_method(qts, 0, 1, image[i].format, 4);
        nv_method(qts, 0, 1, image[i].size, huge);
        if (image[i].start != image[i].size) {
            nv_method(qts, 0, 1, image[i].start, 0);
        }
        nv_method(qts, 0, 1, 0x200, 1);
        g_assert_cmpint(nv_vm_size_mb(qts) - before, <, 32);
    }

    nv_bind_class(qts, 1, NV_CLASS_TFC);
    nv_method(qts, 0, 1, 0x0c0, 4);
    nv_method(qts, 0, 1, 0x0c1, 0);
    nv_method(qts, 0, 1, 0x0c2, 64U << 16 | 64);
    nv_method(qts, 0, 1, 0x0c3, 64U << 16);
    nv_method(qts, 0, 1, 0x0c4, 64U << 16);
    for (uint32_t i = 0; i < 64 * 64; i++) {
        nv_method(qts, 0, 1, 0x100, 0x22220000 + i);
    }
    for (uint32_t i = 0; i < 64 * 64; i++) {
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + dst_ofs + i * 4),
                        ==, 0x22220000 + i);
    }
    qtest_quit(qts);
}

/*
 * The inline vertex array takes components only for an attribute that has a
 * size; the word buffer of the GDI class follows the vertices in the channel.
 */
static void nv15_inline_array_without_format(void)
{
    QTestState *qts = nv15_start();

    nv_engine_reset_ramht(qts);
    nv_bind_class(qts, 0, NV_CLASS_CELSIUS);
    nv_method(qts, 0, 0, 0x5ff, 5);                     /* begin triangles  */
    for (int i = 0; i < 0x2000; i++) {
        nv_method(qts, 0, 0, 0x600, 0x41414141);
    }
    /* A size of four components that becomes one in the middle. */
    nv_method(qts, 0, 0, 0x349, 0x42);
    for (int i = 0; i < 0x2000; i++) {
        nv_method(qts, 0, 0, 0x600, 0x41414141);
    }
    nv_method(qts, 0, 0, 0x600, 0x41414141);
    nv_method(qts, 0, 0, 0x600, 0x41414141);
    nv_method(qts, 0, 0, 0x349, 0x12);
    for (int i = 0; i < 0x2000; i++) {
        nv_method(qts, 0, 0, 0x600, 0x41414141);
    }
    nv_make_gr_object(qts, NV15_RAMIN_RECT, NV_CLASS_GDI);
    nv_ramht_insert(qts, NV15_H_RECT, 0, NV_ENGINE_GRAPH, NV15_RAMIN_RECT);
    nv_method(qts, 0, 1, 0x000, NV15_H_RECT);
    nv_method(qts, 0, 1, 0x200, 1);                     /* data, no image   */
    nv_assert_alive(qts);
    qtest_quit(qts);
}

typedef struct NVMethod {
    uint32_t method, param;
} NVMethod;

static void nv_methods(QTestState *qts, const NVMethod *m, int count)
{
    for (int i = 0; i < count; i++) {
        nv_method(qts, 0, 0, m[i].method, m[i].param);
    }
}

/* This triangle covers the surface; window coordinates start at -2048. */
static const float nv_triangle[3][2] = {
    { -2048, -2048 }, { -2016, -2048 }, { -2048, -2016 }
};

/* A 16x16 X8R8G8B8 surface; the combiner gives white. */
static void nv_celsius_setup(QTestState *qts, uint32_t color_ofs)
{
    const uint32_t one = nv_float(1.0f);
    const NVMethod setup[] = {
        { 0x061, NV15_H_DMA }, { 0x062, NV15_H_DMA },
        { 0x065, NV15_H_DMA }, { 0x066, NV15_H_DMA },
        { 0x067, NV15_H_DMA },
        { 0x080, 16 << 16 }, { 0x081, 16 << 16 },       /* clip 16x16       */
        { 0x082, 0x8 }, { 0x083, 0x00400040 },          /* format, pitch    */
        { 0x084, color_ofs }, { 0x085, 0x20000 },
        { 0x09a, 0x20200000 },                          /* 1 * 1            */
        { 0x0a0, 0xc00 }, { 0x0a2, 0xc }, { 0x0a3, 0 },
        { 0x0d6, 0x01010101 },
        { 0x0e5, 0 }, { 0x0e6, nv_float(1e9f) },
        { 0x0fa, 1 },
    };

    nv_engine_reset_ramht(qts);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_DMA, 0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_bind_class(qts, 0, NV_CLASS_CELSIUS);
    nv_methods(qts, setup, ARRAY_SIZE(setup));
    for (int i = 0; i < 16; i++) {
        nv_method(qts, 0, 0, 0x100 + i, i % 5 == 0 ? one : 0);
        nv_method(qts, 0, 0, 0x110 + i, i < 3 ? one : 0);
    }
    for (int i = 0; i < 4; i++) {
        nv_method(qts, 0, 0, 0x1ba + i, 0);
    }
}

/*
 * An attribute has at most four components; the chip refuses a larger size and
 * keeps the format (envytools hwtest, MthdCelsiusVtxbufFormat).
 */
static void nv15_vertex_format_limit(void)
{
    const uint32_t color_ofs = 0x00010000U, vtx_ofs = 0x00030000U;

    for (int inline_array = 0; inline_array <= 1; inline_array++) {
        QTestState *qts = nv15_start();

        nv_celsius_setup(qts, color_ofs);
        nv_method(qts, 0, 0, 0x340, vtx_ofs);
        nv_method(qts, 0, 0, 0x341, 12 << 8 | 0x32);    /* three floats     */
        nv_method(qts, 0, 0, 0x341, 12 << 8 | 0xf2);
        nv_method(qts, 0, 0, 0x5ff, 5);
        for (int i = 0; i < 3; i++) {
            const uint32_t v[3] = {
                nv_float(nv_triangle[i][0]), nv_float(nv_triangle[i][1]), 0
            };

            for (int c = 0; c < 3; c++) {
                if (inline_array) {
                    nv_method(qts, 0, 0, 0x600, v[c]);
                } else {
                    qtest_writel(qts, IA64_NV15_FB_BASE + vtx_ofs +
                                 i * 12 + c * 4, v[c]);
                }
            }
            if (!inline_array) {
                nv_method(qts, 0, 0, 0x440, i);
            }
        }
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + color_ofs) &
                        0xffffff, ==, 0xffffff);
        qtest_quit(qts);
    }
}

/* A linear texture whose IMAGE_RECT is still 0, sampled with WRAP and MIRROR. */
static void nv15_texture_without_size(void)
{
    const uint32_t color_ofs = 0x00010000U, tex_ofs = 0x00030000U;

    for (uint32_t wrap = 1; wrap <= 2; wrap++) {
        QTestState *qts = nv15_start();
        const uint32_t one = nv_float(1.0f);
        const NVMethod texture[] = {
            { 0x086, tex_ofs },
            /* X8R8G8B8 linear; WRAP or MIRROR in both directions. */
            { 0x088, 1 | 0x1e << 7 | 1 << 12 | wrap << 24 | wrap << 28 },
            { 0x08a, 1U << 30 },                        /* enable           */
            { 0x08c, 0x40 << 16 },                      /* pitch            */
            { 0x09a, 0x08200000 },                      /* texture 0 * 1    */
        };

        nv_celsius_setup(qts, color_ofs);
        nv_methods(qts, texture, ARRAY_SIZE(texture));
        qtest_writel(qts, IA64_NV15_FB_BASE + tex_ofs, 0x00c08040);
        nv_method(qts, 0, 0, 0x5ff, 5);
        for (int i = 0; i < 3; i++) {
            nv_method(qts, 0, 0, 0x306, nv_float(nv_triangle[i][0]));
            nv_method(qts, 0, 0, 0x307, nv_float(nv_triangle[i][1]));
            nv_method(qts, 0, 0, 0x308, 0);
            nv_method(qts, 0, 0, 0x309, one);
        }
        nv_assert_alive(qts);
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + color_ofs), ==,
                        0x00c08040);
        qtest_quit(qts);
    }
}

/*
 * TL_MODE bit 0 is for transformed and lit vertices: the texture matrix, the
 * lights and the eye coordinate of the fog have no effect (envytools,
 * nvhw/pgraph_celsius_xfrm.c).  NVIDIA's Direct3D driver leaves the matrix
 * enabled for such vertices and scales their coordinates itself.
 */
static void nv15_tl_mode_bypass(void)
{
    const uint32_t color_ofs = 0x00010000U, tex_ofs = 0x00030000U;
    const uint32_t one = nv_float(1.0f);
    static const struct {
        const char *input;
        uint32_t combiner, bypass, full;
    } cases[] = {
        { "texture 0",       0x08200000, 0x112233, 0x445566 },
        { "primary color",   0x04200000, 0x804020, 0x000000 },
        { "secondary color", 0x05200000, 0x204080, 0x000000 },
        { "fog factor",      0x13200000, 0x404040, 0x000000 },
    };
    const NVMethod setup[] = {
        { 0x086, tex_ofs },
        { 0x088, 1 | 0x1e << 7 | 1 << 12 | 3 << 24 | 3 << 28 },
        { 0x08a, 1U << 30 }, { 0x08c, 0x40 << 16 }, { 0x090, 2 << 16 | 1 },
        { 0x0f8, 1 },                                   /* texture matrix   */
        { 0x0c5, 1 },                                   /* lighting         */
        { 0x0a7, 0x2601 }, { 0x0a8, 1 }, { 0x0a9, 1 },  /* linear fog       */
        { 0x1a0, one }, { 0x1a1, one },
        { 0x341, 28 << 8 | 0x32 },                      /* three floats     */
        { 0x343, 28 << 8 | 0x40 },                      /* two colors       */
        { 0x345, 28 << 8 | 0x40 },
        { 0x347, 28 << 8 | 0x22 },                      /* two floats       */
    };

    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        for (uint32_t mode = 0; mode <= 1; mode++) {
            QTestState *qts = nv15_start();

            nv_celsius_setup(qts, color_ofs);
            nv_methods(qts, setup, ARRAY_SIZE(setup));
            for (int m = 0; m < 16; m++) {
                uint32_t v = m % 5 == 0 ? one : 0;

                nv_method(qts, 0, 0, 0x100 + m, 0);     /* model view 0     */
                nv_method(qts, 0, 0, 0x140 + m, v);     /* composite        */
                nv_method(qts, 0, 0, 0x150 + m, m == 3 ? one : v);
            }
            nv_method(qts, 0, 0, 0x09a, cases[i].combiner);
            nv_method(qts, 0, 0, 0x0fa, mode);
            qtest_writel(qts, IA64_NV15_FB_BASE + tex_ofs, 0x112233);
            qtest_writel(qts, IA64_NV15_FB_BASE + tex_ofs + 4, 0x445566);
            nv_method(qts, 0, 0, 0x5ff, 5);
            for (int v = 0; v < 3; v++) {
                const uint32_t vertex[] = {             /* attribute 0 last */
                    nv_float(0.5f), nv_float(0.5f), 0xff204080, 0xff804020,
                    nv_float(nv_triangle[v][0]), nv_float(nv_triangle[v][1]),
                    nv_float(0.25f)
                };

                for (int w = 0; w < ARRAY_SIZE(vertex); w++) {
                    nv_method(qts, 0, 0, 0x600, vertex[w]);
                }
            }
            g_test_message("%s, TL_MODE %u", cases[i].input, mode);
            g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + color_ofs) &
                            0xffffff, ==,
                            mode ? cases[i].bypass : cases[i].full);
            qtest_quit(qts);
        }
    }
}

/*
 * LIGHT_MODEL: without lighting, the secondary color of a vertex passes only
 * with VERTEX_SPECULAR (bit 0) and SEPARATE_SPECULAR (bit 1).  COLOR_MATERIAL:
 * the ambient bit scales the scene's color with the vertex color and adds the
 * material factor to it, which the emission bit adds to the scene's color
 * alone, and the diffuse bit takes the alpha of the vertex (envytools,
 * nvhw/pgraph_celsius_xfrm.c).
 */
static void nv15_light_model(void)
{
    const uint32_t color_ofs = 0x00010000U, one = nv_float(1.0f);
    static const struct {
        bool lighting, secondary;
        uint32_t model, material, color;
    } cases[] = {
        { false, true, 0, 0, 0 }, { false, true, 1, 0, 0 },
        { false, true, 2, 0, 0 }, { false, true, 3, 0, 0x204080 },
        { false, false, 3, 0, 0x804020 },
        { true, true, 3, 0, 0 }, { true, false, 2, 0, 0x404040 },
        { true, false, 2, 1, 0xc08060 }, { true, false, 2, 2, 0x605048 },
    };
    const NVMethod setup[] = {
        { 0x0fa, 0 },                                   /* TL_MODE          */
        { 0x341, 28 << 8 | 0x32 },                      /* three floats     */
        { 0x343, 28 << 8 | 0x40 },                      /* two colors       */
        { 0x345, 28 << 8 | 0x40 },
        { 0x347, 28 << 8 | 0x22 },                      /* two floats       */
    };

    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        QTestState *qts = nv15_start();

        nv_celsius_setup(qts, color_ofs);
        nv_methods(qts, setup, ARRAY_SIZE(setup));
        for (int m = 0; m < 16; m++) {
            nv_method(qts, 0, 0, 0x100 + m, m % 5 == 0 ? one : 0);
            nv_method(qts, 0, 0, 0x140 + m, m % 5 == 0 ? one : 0);
        }
        nv_method(qts, 0, 0, 0x0c5, cases[i].lighting);
        nv_method(qts, 0, 0, 0x0a5, cases[i].model);
        nv_method(qts, 0, 0, 0x0a6, cases[i].material);
        for (int c = 0; c < 3; c++) {
            nv_method(qts, 0, 0, 0x1b1 + c,
                      nv_float(0x40 / 255.0f));
            nv_method(qts, 0, 0, 0x0ea + c,
                      nv_float(0x40 / 255.0f));
        }
        nv_method(qts, 0, 0, 0x0ed, one);
        nv_method(qts, 0, 0, 0x09a,
                  cases[i].secondary ? 0x05200000 : 0x04200000);
        nv_method(qts, 0, 0, 0x5ff, 5);
        for (int v = 0; v < 3; v++) {
            const uint32_t vertex[] = {                 /* attribute 0 last */
                0, 0, 0xff204080, 0xff804020,
                nv_float(nv_triangle[v][0]), nv_float(nv_triangle[v][1]), 0
            };

            for (int w = 0; w < ARRAY_SIZE(vertex); w++) {
                nv_method(qts, 0, 0, 0x600, vertex[w]);
            }
        }
        g_test_message("case %d", i);
        g_assert_cmphex(qtest_readl(qts, IA64_NV15_FB_BASE + color_ofs) &
                        0xffffff, ==, cases[i].color);
        qtest_quit(qts);
    }
}

static void nv_crtc_w(QTestState *qts, uint8_t index, uint8_t val)
{
    qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_CRTC_INDEX, index);
    qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_CRTC_INDEX + 1, val);
}

/* 640x480 with a pitch of A00h; the CRTC's pixel format is in CR28. */
static void nv_mode(QTestState *qts, uint8_t format)
{
    const uint8_t mode[][2] = {
        { 0x28, format }, { 0x01, 79 }, { 0x12, 0xdf }, { 0x07, 0x02 },
        { 0x13, 0x40 }, { 0x19, 0x20 }
    };

    for (int i = 0; i < ARRAY_SIZE(mode); i++) {
        nv_crtc_w(qts, mode[i][0], mode[i][1]);
    }
}

/* The screen's pixels as RGB bytes. */
static uint8_t *nv_screen(QTestState *qts)
{
    g_autofree char *path = NULL;
    g_autofree char *ppm = NULL;
    const gsize size = 640 * 480 * 3;
    gsize len;
    int fd = g_file_open_tmp("nv15gl-XXXXXX.ppm", &path, NULL);

    g_assert_cmpint(fd, >=, 0);
    close(fd);
    qtest_qmp_assert_success(qts, "{ 'execute': 'screendump',"
                             "  'arguments': { 'filename': %s } }", path);
    g_assert_true(g_file_get_contents(path, &ppm, &len, NULL));
    unlink(path);
    g_assert_cmpuint(len, >, size);
    return g_memdup2(ppm + len - size, size);
}

static uint32_t nv_rgb(const uint8_t *screen, int x, int y)
{
    const uint8_t *p = screen + (y * 640 + x) * 3;

    return p[0] << 16 | p[1] << 8 | p[2];
}

/* The colour of the first and the last pixel. */
static void nv_screen_ends(QTestState *qts, uint32_t *first, uint32_t *last)
{
    g_autofree uint8_t *screen = nv_screen(qts);

    *first = nv_rgb(screen, 0, 0);
    *last = nv_rgb(screen, 639, 479);
}

/* A scanout that ends behind the VRAM is black; one that ends with it is not. */
static void nv15_scanout_in_vram(void)
{
    QTestState *qts = nv15_start();
    const uint32_t vram = 0x04000000U, frame = 0xa00 * 480;
    const uint32_t bad_start[] = {
        vram, vram - frame + 4, 0xfffff000U, 0x80000000U
    };
    uint32_t first, last;

    nv_mode(qts, 3);
    qtest_writel(qts, IA64_NV15_FB_BASE + vram - frame, 0x00123456);
    qtest_writel(qts, IA64_NV15_FB_BASE + vram - 4, 0x00654321);

    nv_reg_w(qts, NV15_PCRTC_START, vram - frame);
    nv_screen_ends(qts, &first, &last);
    g_assert_cmphex(first, ==, 0x123456);
    g_assert_cmphex(last, ==, 0x654321);
    for (int i = 0; i < ARRAY_SIZE(bad_start); i++) {
        nv_reg_w(qts, NV15_PCRTC_START, bad_start[i]);
        nv_screen_ends(qts, &first, &last);
        g_assert_cmphex(first, ==, 0);
        g_assert_cmphex(last, ==, 0);
        /* The picture comes back with the old start address. */
        nv_reg_w(qts, NV15_PCRTC_START, vram - frame);
        nv_screen_ends(qts, &first, &last);
        g_assert_cmphex(first, ==, 0x123456);
        g_assert_cmphex(last, ==, 0x654321);
    }
    qtest_quit(qts);
}

/*
 * PRAMDAC_GENERAL_CONTROL: bit 12 tells RGB 565 from 1555, and bit 20 gives
 * the palette 8 bits (xf86-video-nv, nv_hw.c).
 */
static void nv15_scanout_formats(void)
{
    static const struct {
        uint8_t crtc;
        uint32_t general, expected;
    } cases[] = {
        { 2, 0, 0xff00ff }, { 2, 1u << 12, 0x7b82ff },
        { 1, 1u << 20, 0x3f8120 }, { 1, 0, 0xff0482 },
    };
    QTestState *qts = nv15_start();

    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        g_autofree uint8_t *screen = NULL;

        nv_mode(qts, cases[i].crtc);
        nv_reg_w(qts, NV15_PRAMDAC_GENERAL, cases[i].general);
        qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 2, 0x1f);
        qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 3, 0x3f);
        qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 3, 0x81);
        qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 3, 0x20);
        qtest_writew(qts, IA64_NV15_FB_BASE, 0x7c1f);
        screen = nv_screen(qts);
        g_assert_cmphex(nv_rgb(screen, 0, 0), ==, cases[i].expected);
    }
    qtest_quit(qts);
}

static void nv_palette(QTestState *qts, uint8_t index,
                       uint8_t r, uint8_t g, uint8_t b)
{
    qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 2, index);
    qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 3, r);
    qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 3, g);
    qtest_writeb(qts, IA64_NV15_MMIO_BASE + NV15_PRMDIO_DAC + 3, b);
}

/*
 * PRAMDAC_GENERAL_CONTROL 5:4 (PIXMIX): with 3 the direct colours go through
 * the palette, a 5-bit or 6-bit one with its high bits repeated in the low
 * bits of the index (xf86-video-nv, NVDACLoadPalette).
 */
static void nv15_gamma(void)
{
    static const struct {
        uint8_t crtc;
        uint32_t general, pixel, direct, gamma;
    } cases[] = {
        { 3, 1u << 20, 0x00123456, 0x123456, 0xed612b },
        { 2, 1u << 20 | 1u << 12, 0x1234, 0x1045a5, 0xef1052 },
        { 2, 1u << 20, 0x1234, 0x218ca5, 0xded952 },
    };
    QTestState *qts = nv15_start();

    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        g_autofree uint8_t *direct = NULL, *gamma = NULL, *off = NULL;

        nv_mode(qts, cases[i].crtc);
        nv_reg_w(qts, NV15_PRAMDAC_GENERAL, cases[i].general);
        for (int n = 0; n < 256; n++) {
            nv_palette(qts, n, 255 - n, n ^ 0x55, n / 2);
        }
        qtest_writel(qts, IA64_NV15_FB_BASE, cases[i].pixel);
        direct = nv_screen(qts);
        g_assert_cmphex(nv_rgb(direct, 0, 0), ==, cases[i].direct);
        nv_reg_w(qts, NV15_PRAMDAC_GENERAL, cases[i].general | 3u << 4);
        gamma = nv_screen(qts);
        g_assert_cmphex(nv_rgb(gamma, 0, 0), ==, cases[i].gamma);
        nv_reg_w(qts, NV15_PRAMDAC_GENERAL, cases[i].general);
        off = nv_screen(qts);
        g_assert_cmphex(nv_rgb(off, 0, 0), ==, cases[i].direct);
    }
    qtest_quit(qts);
}

/* A new colour shows without a write to the frame buffer. */
static void nv15_palette_change(void)
{
    QTestState *qts = nv15_start();
    g_autofree uint8_t *before = NULL, *after = NULL, *ramp = NULL;

    nv_mode(qts, 1);
    nv_reg_w(qts, NV15_PRAMDAC_GENERAL, 1u << 20);
    qtest_writel(qts, IA64_NV15_FB_BASE, 0x02020202);
    nv_palette(qts, 2, 1, 2, 3);
    before = nv_screen(qts);
    g_assert_cmphex(nv_rgb(before, 0, 0), ==, 0x010203);
    nv_palette(qts, 2, 4, 5, 6);
    after = nv_screen(qts);
    g_assert_cmphex(nv_rgb(after, 0, 0), ==, 0x040506);

    nv_mode(qts, 3);
    nv_reg_w(qts, NV15_PRAMDAC_GENERAL, 1u << 20 | 3u << 4);
    g_free(nv_screen(qts));
    nv_palette(qts, 2, 7, 8, 9);
    ramp = nv_screen(qts);
    g_assert_cmphex(nv_rgb(ramp, 0, 0), ==, 0x070809);
    qtest_quit(qts);
}

/*
 * PVIDEO shows a 4x2 picture in YUY2 at (2, 1), where the graphics pixels have
 * the key colour, from the blank after PVIDEO_BUFFER gets it until STOP.
 */
static void nv15_overlay(void)
{
    static const struct {
        uint32_t reg, value;
    } setup[] = {
        { 0x8900, 0x200000 },           /* BASE */
        { 0x8908, 0x20ffff },           /* LIMIT */
        { 0x8910, 0x00001000 },         /* LUMINANCE, CHROMINANCE: 1.0 */
        { 0x8918, 0x00001000 },
        { 0x8920, 0x100 },              /* OFFSET_BUFF */
        { 0x8928, 2u << 16 | 4 },       /* SIZE_IN */
        { 0x8930, 0 },                  /* POINT_IN */
        { 0x8938, 1u << 20 },           /* DS_DX, DT_DY */
        { 0x8940, 1u << 20 },
        { 0x8948, 1u << 16 | 2 },       /* POINT_OUT */
        { 0x8950, 2u << 16 | 4 },       /* SIZE_OUT */
        { 0x8958, 1u << 20 | 1u << 16 | 64 },   /* key, YUY2, pitch */
        { 0x8b00, 0x112233 },           /* COLOR_KEY */
        { 0x8704, 0 },                  /* STOP */
        { 0x8700, 1 },                  /* BUFFER 0 */
    };
    static const uint32_t expected[] = {
        0x112233, 0x000000, 0xffffff, 0x112234, 0x000000, 0x112233,
    };
    QTestState *qts = nv15_start();

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    nv_mode(qts, 3);
    for (int x = 0; x < 8; x++) {
        qtest_writel(qts, IA64_NV15_FB_BASE + 0xa00 + x * 4,
                     x == 3 ? 0xff112233 : x == 4 ? 0x112234 : 0x112233);
        qtest_writel(qts, IA64_NV15_FB_BASE + 0x1400 + x * 4, 0x112233);
    }
    qtest_writel(qts, IA64_NV15_FB_BASE + 0x200100, 0x80eb8010);
    qtest_writel(qts, IA64_NV15_FB_BASE + 0x200104, 0x80108010);
    qtest_writel(qts, IA64_NV15_FB_BASE + 0x200140, 0xf0515a51);
    qtest_writel(qts, IA64_NV15_FB_BASE + 0x200144, 0xf0515a51);
    for (int i = 0; i < ARRAY_SIZE(setup); i++) {
        nv_reg_w(qts, setup[i].reg, setup[i].value);
    }
    for (int i = 0; i < 3; i++) {
        g_autofree uint8_t *screen = nv_screen(qts);

        for (int x = 0; x < 6; x++) {
            g_assert_cmphex(nv_rgb(screen, x + 1, 1), ==,
                            i == 1 ? expected[x] :
                            x == 3 ? 0x112234 : 0x112233);
        }
        g_assert_cmphex(nv_rgb(screen, 2, 2), ==, i == 1 ? 0xfe0000 : 0x112233);
        g_assert_cmphex(nv_reg_r(qts, 0x8700), ==, i == 0);
        if (i == 0) {
            qtest_clock_step(qts, 20 * 1000 * 1000);
        } else {
            nv_reg_w(qts, 0x8704, 1);
        }
    }
    qtest_quit(qts);
}

/* CR3F drives SCL with bit 5 and SDA with bit 4; CR3E has SDA in bit 3. */
static bool nv15_ddc(void *opaque, bool scl, bool sda)
{
    nv_crtc_w(opaque, 0x3f, (scl ? 0x20 : 0) | (sda ? 0x10 : 0));
    qtest_writeb(opaque, IA64_NV15_MMIO_BASE + NV15_CRTC_INDEX, 0x3e);
    return qtest_readb(opaque, IA64_NV15_MMIO_BASE + NV15_CRTC_INDEX + 1) & 8;
}

static void nv15_monitor_edid(void)
{
    QTestState *qts = nv15_start();

    ia64_ddc_check_analog(nv15_ddc, qts);
    qtest_quit(qts);
}

#define NV15_PUSH_JUMP(ofs) (0x20000000U | (ofs))
#define NV15_PUSH_NOP       0U              /* a method header with count 0 */

static void nv_push_w(QTestState *qts, uint32_t index, uint32_t word)
{
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_VRAM_PUSH1 + index * 4, word);
}

/*
 * Channel 1 takes its commands from a pushbuffer in VRAM.  The card's timers
 * use the virtual clock, which stands still until the machine runs.
 */
static void nv_start_pusher(QTestState *qts)
{
    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    nv_make_lin_dma_object(qts, NV15_RAMIN_PUSH1, NV15_VRAM_PUSH1);
    for (uint32_t reg = 0; reg < 2 * NV15_RAMFC_STRIDE; reg += 4) {
        nv_ramin_w(qts, NV15_RAMIN_RAMFC + reg, 0);
    }
    nv_ramin_w(qts, nv_ramfc_off(1, 0xc), NV15_RAMIN_PUSH1 >> 4);
    nv_reg_w(qts, NV15_PFIFO_RAMFC, NV15_RAMFC_CFG);
    nv_reg_w(qts, NV15_PFIFO_PUSH0, 1);
    nv_reg_w(qts, NV15_PFIFO_PULL0, 1);
    nv_reg_w(qts, NV15_PFIFO_MODE, 1U << 1);
}

/* The pusher runs next to the machine, also on a pushbuffer without an end. */
static void nv15_pusher_shares_time(void)
{
    QTestState *qts = nv15_start();
    const uint32_t words = 0x9000;

    nv_start_pusher(qts);

    /* A jump to itself, until the guest replaces it. */
    nv_push_w(qts, 0, NV15_PUSH_JUMP(0));
    nv_user_w(qts, 1, 0x40, 4);
    nv_assert_alive(qts);
    qtest_clock_step(qts, 10 * 1000 * 1000);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, 0);
    nv_push_w(qts, 0, NV15_PUSH_NOP);
    qtest_clock_step(qts, 10 * 1000 * 1000);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, 4);

    /* A long pushbuffer runs to its last command without another write. */
    for (uint32_t i = 1; i < words; i++) {
        nv_push_w(qts, i, NV15_PUSH_NOP);
    }
    nv_push_w(qts, words, NV15_PUSH_REF_CNT);
    nv_push_w(qts, words + 1, 0x77777777);
    nv_user_w(qts, 1, 0x40, (words + 2) * 4);
    qtest_clock_step(qts, 10 * 1000 * 1000);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, (words + 2) * 4);
    g_assert_cmphex(nv_user_r(qts, 1, 0x48), ==, 0x77777777);

    /* DMA_PUT and DMA_GET count whole words. */
    nv_push_w(qts, words + 2, NV15_PUSH_NOP);
    nv_push_w(qts, words + 3, NV15_PUSH_JUMP(0));
    nv_user_w(qts, 1, 0x40, (words + 3) * 4 + 1);
    qtest_clock_step(qts, 10 * 1000 * 1000);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, (words + 3) * 4);
    qtest_quit(qts);
}

/*
 * A transfer of the card to its own registers is refused, from a register
 * write and from the vblank timer, which retries a semaphore.
 */
static void nv15_no_dma_to_own_registers(void)
{
    QTestState *qts = nv15_start();
    const uint32_t sema = 0x00070000U;
    const uint32_t push[] = {
        (1U << 18) | (0x018U << 2), NV15_H_BAR0,        /* semaphore object */
        (1U << 18) | (0x019U << 2), NV15_PTIMER_NUM & 0xfff,
        (1U << 18) | (0x01bU << 2), 0x5555aaaa,         /* release          */
        (1U << 18) | (0x018U << 2), NV15_H_DMA,
        (1U << 18) | (0x019U << 2), 0,
        (1U << 18) | (0x01aU << 2), 1,                  /* acquire: waits   */
        (1U << 18) | (0x018U << 2), NV15_H_BAR0,
        (1U << 18) | (0x019U << 2), NV15_PTIMER_NUM & 0xfff,
        (1U << 18) | (0x01bU << 2), 0xaaaa5555,         /* release          */
        NV15_PUSH_REF_CNT, 0x99999999,
    };

    nv_engine_reset_ramht(qts);
    /* Bus master, for transfers outside the VRAM. */
    qtest_writew(qts, IA64_NV15_MMIO_BASE + NV15_PBUS_CONFIG + PCI_COMMAND,
                 PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
    nv_make_lin_dma_object(qts, NV15_RAMIN_DMA, sema);
    nv_ramin_w(qts, NV15_RAMIN_BAR0, 0x00022000);       /* linear, PCI      */
    nv_ramin_w(qts, NV15_RAMIN_BAR0 + 4, 0);
    nv_ramin_w(qts, NV15_RAMIN_BAR0 + 8,
               IA64_NV15_MMIO_BASE + (NV15_PTIMER_NUM & ~0xfffU));
    nv_ramht_insert(qts, NV15_H_DMA, 1, 0, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_BAR0, 1, 0, NV15_RAMIN_BAR0);
    qtest_writel(qts, IA64_NV15_FB_BASE + sema, 0);
    for (int i = 0; i < ARRAY_SIZE(push); i++) {
        nv_push_w(qts, i, push[i]);
    }
    nv_start_pusher(qts);
    nv_user_w(qts, 1, 0x40, sizeof(push));
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, 11 * 4);
    g_assert_cmphex(nv_reg_r(qts, NV15_PTIMER_NUM), ==, 0);

    qtest_writel(qts, IA64_NV15_FB_BASE + sema, 1);
    qtest_clock_step(qts, 40 * 1000 * 1000);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, sizeof(push));
    g_assert_cmphex(nv_user_r(qts, 1, 0x48), ==, 0x99999999);
    g_assert_cmphex(nv_reg_r(qts, NV15_PTIMER_NUM), ==, 0);
    qtest_quit(qts);
}

/*
 * A drawing takes time.  Until it is complete, PGRAPH STATUS bit 0 is set, the
 * command stays in the FIFO, and the commands after it wait.
 */
#define NV15_FREE_EMPTY     0xffffU
#define NV15_LONG_OFS       0x00200000U
#define NV15_LONG_SIDE      2048            /* pixels, in both directions */
#define NV15_LONG_LAST      (NV15_LONG_OFS + NV15_LONG_SIDE * NV15_LONG_SIDE * 4 - 4)

static bool nv_busy(QTestState *qts)
{
    return nv_reg_r(qts, NV15_PGRAPH_STATUS) & 1;
}

static void nv_wait_idle(QTestState *qts)
{
    for (int i = 0; nv_busy(qts); i++) {
        g_assert_cmpint(i, <, 1000);
        qtest_clock_step(qts, 100 * 1000);
    }
}

static uint32_t nv_vram_r(QTestState *qts, uint32_t ofs)
{
    return qtest_readl(qts, IA64_NV15_FB_BASE + ofs);
}

/* The processor writes the commands. */
static void nv15_long_drawing(void)
{
    QTestState *qts = nv15_start();

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    nv_engine_reset_ramht(qts);
    nv_bind_surface(qts, NV15_LONG_OFS, NV15_LONG_SIDE * 4);
    nv_bind_class(qts, 1, NV_CLASS_RECT);
    nv_method(qts, 0, 1, 0x0bf, 3);
    nv_method(qts, 0, 1, 0x0c1, 0x11111111);
    nv_method(qts, 0, 1, 0x100, 0);
    g_assert_false(nv_busy(qts));
    g_assert_cmphex(nv_user_r(qts, 0, 0x10), ==, NV15_FREE_EMPTY);

    nv_method(qts, 0, 1, 0x101, NV15_LONG_SIDE << 16 | NV15_LONG_SIDE);
    g_assert_true(nv_busy(qts));
    nv_method(qts, 0, 1, 0x0c1, 0x22222222);
    nv_method(qts, 0, 1, 0x101, 1 << 16 | 1);
    g_assert_cmphex(nv_user_r(qts, 0, 0x10), ==, NV15_FREE_EMPTY - 3 * 4);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_OFS), ==, 0x11111111);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_LAST), ==, 0);
    nv_wait_idle(qts);
    g_assert_cmphex(nv_user_r(qts, 0, 0x10), ==, NV15_FREE_EMPTY);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_OFS), ==, 0x22222222);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_OFS + 4), ==, 0x11111111);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_LAST), ==, 0x11111111);

    /* The largest rectangle, and more commands than the FIFO holds. */
    nv_method(qts, 0, 1, 0x101, 0xffffffff);
    for (int i = 0; i < 0x4010; i++) {
        nv_method(qts, 0, 1, 0x0c1, i);
    }
    g_assert_cmphex(nv_user_r(qts, 0, 0x10), ==, 3);
    qtest_clock_step(qts, 1000 * 1000);
    g_assert_true(nv_busy(qts));
    nv_assert_alive(qts);

    /* A reset ends it. */
    qtest_system_reset(qts);
    ia64_sdv_assign_bars(qts);
    g_assert_false(nv_busy(qts));
    g_assert_cmphex(nv_user_r(qts, 0, 0x10), ==, NV15_FREE_EMPTY);
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_LONG_OFS, 0x33333333);
    qtest_clock_step(qts, 1000 * 1000);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_OFS), ==, 0x33333333);
    qtest_quit(qts);
}

/* The commands come from a pushbuffer, and the guest stops the FIFO. */
static void nv15_long_drawing_pushbuffer(void)
{
    QTestState *qts = nv15_start();
    const uint32_t push[] = {
        (1U << 18) | (0x000U << 2), NV15_H_SURF,
        (2U << 18) | (0x0c0U << 2), 0x0a,
        (NV15_LONG_SIDE * 4) << 16 | NV15_LONG_SIDE * 4,
        (1U << 18) | (0x062U << 2), NV15_H_DMA,
        (1U << 18) | (0x0c3U << 2), NV15_LONG_OFS,
        (1U << 18) | (1U << 13) | (0x000U << 2), NV15_H_RECT,
        (1U << 18) | (1U << 13) | (0x0bfU << 2), 3,
        (1U << 18) | (1U << 13) | (0x0c1U << 2), 0x11111111,
        (2U << 18) | (1U << 13) | (0x100U << 2), 0,
        NV15_LONG_SIDE << 16 | NV15_LONG_SIDE,
        NV15_PUSH_REF_CNT, 0x77777777,
    };
    const uint32_t size_get = sizeof(push) - 3 * 4;

    nv_engine_reset_ramht(qts);
    nv_make_gr_object(qts, NV15_RAMIN_SURF, NV_CLASS_SURF2D);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_make_gr_object(qts, NV15_RAMIN_RECT, NV_CLASS_RECT);
    nv_ramht_insert(qts, NV15_H_SURF, 1, NV_ENGINE_GRAPH, NV15_RAMIN_SURF);
    nv_ramht_insert(qts, NV15_H_DMA, 1, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_RECT, 1, NV_ENGINE_GRAPH, NV15_RAMIN_RECT);
    for (int i = 0; i < ARRAY_SIZE(push); i++) {
        nv_push_w(qts, i, push[i]);
    }
    nv_start_pusher(qts);
    nv_user_w(qts, 1, 0x40, sizeof(push));
    g_assert_true(nv_busy(qts));
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, size_get);

    nv_reg_w(qts, NV15_PFIFO_PUSH0, 0);
    nv_wait_idle(qts);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_LAST), ==, 0x11111111);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, size_get);

    /* The rectangle is complete and is not drawn a second time. */
    qtest_writel(qts, IA64_NV15_FB_BASE + NV15_LONG_OFS, 0x44444444);
    nv_reg_w(qts, NV15_PFIFO_PUSH0, 1);
    nv_user_w(qts, 1, 0x40, sizeof(push));
    nv_wait_idle(qts);
    g_assert_cmphex(nv_user_r(qts, 1, 0x44), ==, sizeof(push));
    g_assert_cmphex(nv_user_r(qts, 1, 0x48), ==, 0x77777777);
    g_assert_cmphex(nv_vram_r(qts, NV15_LONG_OFS), ==, 0x44444444);
    qtest_quit(qts);
}

/* The notification of a transfer comes after its last byte. */
static void nv15_long_transfer(void)
{
    QTestState *qts = nv15_start();
    const uint32_t src = 0x00800000U, dst = 0x02000000U, notify = 0x00070000U;
    const uint32_t length = 0x3ffffc, pitch = 0x400000, lines = 4;

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    nv_engine_reset_ramht(qts);
    nv_make_dma_object(qts, NV15_RAMIN_DMA);
    nv_make_lin_dma_object(qts, NV15_RAMIN_DMA2, notify);
    nv_ramht_insert(qts, NV15_H_DMA, 0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA);
    nv_ramht_insert(qts, NV15_H_DMA2, 0, NV_ENGINE_GRAPH, NV15_RAMIN_DMA2);
    nv_bind_class(qts, 0, NV_CLASS_M2MF);
    for (uint32_t i = 0; i < lines; i++) {
        qtest_writel(qts, IA64_NV15_FB_BASE + src + i * pitch, 0x1000 + i);
        qtest_writel(qts, IA64_NV15_FB_BASE + src + i * pitch + length - 4,
                     0x2000 + i);
    }
    qtest_writel(qts, IA64_NV15_FB_BASE + notify + 0x18, 0xffffffff);
    nv_method(qts, 0, 0, 0x060, NV15_H_DMA2);
    nv_method(qts, 0, 0, 0x061, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x062, NV15_H_DMA);
    nv_method(qts, 0, 0, 0x0c3, src);
    nv_method(qts, 0, 0, 0x0c4, dst);
    nv_method(qts, 0, 0, 0x0c5, pitch);
    nv_method(qts, 0, 0, 0x0c6, pitch);
    nv_method(qts, 0, 0, 0x0c7, length);
    nv_method(qts, 0, 0, 0x0c8, lines);
    nv_method(qts, 0, 0, 0x0c9, 0x101);
    nv_method(qts, 0, 0, 0x0ca, 0);
    g_assert_true(nv_busy(qts));
    g_assert_cmphex(nv_vram_r(qts, notify + 0x18), ==, 0xffffffff);
    nv_wait_idle(qts);
    g_assert_cmphex(nv_vram_r(qts, notify + 0x18), ==, 0);
    for (uint32_t i = 0; i < lines; i++) {
        g_assert_cmphex(nv_vram_r(qts, dst + i * pitch), ==, 0x1000 + i);
        g_assert_cmphex(nv_vram_r(qts, dst + i * pitch + length - 4), ==,
                        0x2000 + i);
        g_assert_cmphex(nv_vram_r(qts, dst + i * pitch + length), ==, 0);
    }
    qtest_quit(qts);
}

/* One command clears two buffers, and the last vertex draws two triangles. */
static void nv15_long_drawing_3d(void)
{
    QTestState *qts = nv15_start();
    const uint32_t side = 512, pitch = side * 4;
    const uint32_t color_ofs = 0x00200000U, zeta_ofs = 0x00400000U;
    const uint32_t last = side * pitch - 4;
    const NVMethod clear[] = {
        { 0x080, side << 16 }, { 0x081, side << 16 },
        { 0x083, pitch << 16 | pitch },
        { 0x084, color_ofs }, { 0x085, zeta_ofs },
        { 0x763, 0x55667788 }, { 0x764, 0x00112233 },
        { 0x765, 0xf3 },
    };

    qtest_qmp_assert_success(qts, "{ 'execute': 'cont' }");
    nv_celsius_setup(qts, color_ofs);
    nv_methods(qts, clear, ARRAY_SIZE(clear));
    g_assert_true(nv_busy(qts));
    nv_wait_idle(qts);
    g_assert_cmphex(nv_vram_r(qts, color_ofs), ==, 0x00112233);
    g_assert_cmphex(nv_vram_r(qts, color_ofs + last), ==, 0x00112233);
    g_assert_cmphex(nv_vram_r(qts, color_ofs + last + 4), ==, 0);
    g_assert_cmphex(nv_vram_r(qts, zeta_ofs), ==, 0x55667788);
    g_assert_cmphex(nv_vram_r(qts, zeta_ofs + last), ==, 0x55667788);
    g_assert_cmphex(nv_vram_r(qts, zeta_ofs + last + 4), ==, 0);

    nv_method(qts, 0, 0, 0x5ff, 8);                     /* quads            */
    for (int i = 0; i < 4; i++) {
        float x = i == 1 || i == 2 ? side : 0, y = i >= 2 ? side : 0;

        nv_method(qts, 0, 0, 0x306, nv_float(x - 2048));
        nv_method(qts, 0, 0, 0x307, nv_float(y - 2048));
        nv_method(qts, 0, 0, 0x308, 0);
        g_assert_false(nv_busy(qts));
        nv_method(qts, 0, 0, 0x309, nv_float(1.0f));
    }
    g_assert_true(nv_busy(qts));
    nv_wait_idle(qts);
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x += 73) {
            g_assert_cmphex(nv_vram_r(qts, color_ofs + y * pitch + x * 4) &
                            0xffffff, ==, 0xffffff);
        }
    }
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    if (g_str_equal(qtest_get_arch(), "ia64") &&
        qtest_has_device("nv15gl-vga")) {
        qtest_add_func("/nv15gl/smoke", nv15_smoke);
        qtest_add_func("/nv15gl/pci-contract", nv15_pci_contract);
        qtest_add_func("/nv15gl/pmc-boot0", nv15_pmc_boot0);
        qtest_add_func("/nv15gl/framebuffer", nv15_framebuffer);
        qtest_add_func("/nv15gl/fifo-solid-rect", nv15_fifo_solid_rect);
        qtest_add_func("/nv15gl/sifc-zero-scale", nv15_sifc_zero_scale);
        qtest_add_func("/nv15gl/ifc-unknown-format", nv15_ifc_unknown_format);
        qtest_add_func("/nv15gl/iifc-data-without-alloc",
                       nv15_iifc_data_without_alloc);
        qtest_add_func("/nv15gl/fifo-dma-channel-switch",
                       nv15_fifo_dma_channel_switch);
        qtest_add_func("/nv15gl/surf2d-rebind-keeps-dma",
                       nv15_surf2d_rebind_keeps_dma);
        qtest_add_func("/nv15gl/iifc-options-stay-per-object",
                       nv15_iifc_options_stay_per_object);
        qtest_add_func("/nv15gl/ifc-x8-blend-is-opaque",
                       nv15_ifc_x8_blend_is_opaque);
        qtest_add_func("/nv15gl/blit-color-key", nv15_blit_color_key);
        qtest_add_func("/nv15gl/raster-operations", nv15_raster_operations);
        qtest_add_func("/nv15gl/object-options", nv15_object_options);
        qtest_add_func("/nv15gl/pattern", nv15_pattern);
        qtest_add_func("/nv15gl/lines", nv15_lines);
        qtest_add_func("/nv15gl/triangles", nv15_triangles);
        qtest_add_func("/nv15gl/scaled-image", nv15_scaled_image);
        qtest_add_func("/nv15gl/cache1-index", nv15_cache1_index);
        qtest_add_func("/nv15gl/config-mirror", nv15_config_mirror);
        qtest_add_func("/nv15gl/m2mf-line-count", nv15_m2mf_line_count);
        qtest_add_func("/nv15gl/ramht-size", nv15_ramht_size);
        qtest_add_func("/nv15gl/tfc-format-after-size",
                       nv15_tfc_format_after_size);
        qtest_add_func("/nv15gl/image-memory", nv15_image_memory);
        qtest_add_func("/nv15gl/inline-array-without-format",
                       nv15_inline_array_without_format);
        qtest_add_func("/nv15gl/vertex-format-limit",
                       nv15_vertex_format_limit);
        qtest_add_func("/nv15gl/texture-without-size",
                       nv15_texture_without_size);
        qtest_add_func("/nv15gl/scanout-in-vram", nv15_scanout_in_vram);
        qtest_add_func("/nv15gl/scanout-formats", nv15_scanout_formats);
        qtest_add_func("/nv15gl/gamma", nv15_gamma);
        qtest_add_func("/nv15gl/palette-change", nv15_palette_change);
        qtest_add_func("/nv15gl/overlay", nv15_overlay);
        qtest_add_func("/nv15gl/monitor-edid", nv15_monitor_edid);
        qtest_add_func("/nv15gl/pusher-shares-time", nv15_pusher_shares_time);
        qtest_add_func("/nv15gl/no-dma-to-own-registers",
                       nv15_no_dma_to_own_registers);
        qtest_add_func("/nv15gl/long-drawing", nv15_long_drawing);
        qtest_add_func("/nv15gl/long-drawing-pushbuffer",
                       nv15_long_drawing_pushbuffer);
        qtest_add_func("/nv15gl/long-transfer", nv15_long_transfer);
        qtest_add_func("/nv15gl/tl-mode-bypass", nv15_tl_mode_bypass);
        qtest_add_func("/nv15gl/light-model", nv15_light_model);
        qtest_add_func("/nv15gl/long-drawing-3d", nv15_long_drawing_3d);
    }

    return g_test_run();
}
