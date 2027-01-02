/*
 * What the POST does to the BARs and the command registers of the 460gx's PCI
 * functions, for the qtests, which run no firmware: the board leaves them at
 * their reset values, so a qtest that needs them calls ia64_sdv_assign_bars()
 * after every start or reset of the machine.
 *
 * Each device gets the address that the tests name, inside its root's DSDT
 * window; the order of the real POST is the firmware's
 * (roms/ia64-firmware/platform.c fw_platform_pci_plan) and the functional
 * tests check it.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef IA64_SDV_CFG_H
#define IA64_SDV_CFG_H

#include "hw/ia64/ia64_vpc_abi.h"
#include "hw/pci/pci_ids.h"
#include "hw/pci/pci_regs.h"
#include "libqtest.h"

#define IA64_SDV_CBN_DEVICE 0x10
#define IA64_SDV_CBN_REG    0x40
#define IA64_SDV_BUSNO_REG  0x48
#define IA64_SDV_ID(vendor, device) ((uint32_t)(device) << 16 | (vendor))

/* CF8/CFC in the I/O block's sparse view (SSDM 2.3.1, SDM vol 2 10.7). */
static inline uint64_t ia64_sdv_port(uint32_t port)
{
    return IA64_PCI_IO_BASE +
           (((uint64_t)(port >> 2) << 12) | (port & 0xfff));
}

static inline uint64_t ia64_sdv_cfg_select(QTestState *qts, uint8_t bus,
                                           uint8_t dev, uint8_t fn,
                                           uint8_t reg)
{
    qtest_writel(qts, ia64_sdv_port(0xcf8),
                 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
                 ((uint32_t)fn << 8) | (reg & 0xfcU));
    return ia64_sdv_port(0xcfc + (reg & 3U));
}

static inline uint32_t ia64_sdv_cfg_readl(QTestState *qts, uint8_t bus,
                                          uint8_t dev, uint8_t fn, uint8_t reg)
{
    return qtest_readl(qts, ia64_sdv_cfg_select(qts, bus, dev, fn, reg));
}

static inline void ia64_sdv_cfg_writel(QTestState *qts, uint8_t bus,
                                       uint8_t dev, uint8_t fn, uint8_t reg,
                                       uint32_t value)
{
    qtest_writel(qts, ia64_sdv_cfg_select(qts, bus, dev, fn, reg), value);
}

/* Give each BAR of a card a naturally aligned slice from @mem and @io on. */
static inline void ia64_sdv_assign_slice(QTestState *qts, uint8_t bus,
                                         uint8_t dev, uint8_t fn,
                                         uint32_t mem, uint32_t io)
{
    unsigned bar;

    for (bar = 0; bar < 6; bar++) {
        uint8_t reg = PCI_BASE_ADDRESS_0 + bar * 4;
        uint32_t probe, mask, *next;

        ia64_sdv_cfg_writel(qts, bus, dev, fn, reg, 0xffffffffU);
        probe = ia64_sdv_cfg_readl(qts, bus, dev, fn, reg);
        if (probe == 0) {
            continue;
        }
        if (probe & PCI_BASE_ADDRESS_SPACE_IO) {
            next = &io;
            mask = probe & ~3U;
            if ((mask >> 16) == 0) {
                mask |= 0xffff0000U;    /* PCI 2.2 6.2.5.1 */
            }
        } else {
            next = &mem;
            mask = probe & ~0xfU;
        }
        *next = ROUND_UP(*next, ~mask + 1);
        ia64_sdv_cfg_writel(qts, bus, dev, fn, reg, *next);
        *next += ~mask + 1;
        if ((probe & (PCI_BASE_ADDRESS_SPACE_IO |
                      PCI_BASE_ADDRESS_MEM_TYPE_MASK)) ==
            PCI_BASE_ADDRESS_MEM_TYPE_64) {
            ia64_sdv_cfg_writel(qts, bus, dev, fn, reg + 4, 0);
            bar++;
        }
    }
}

static inline void ia64_sdv_assign_function(QTestState *qts, uint8_t bus,
                                            uint8_t dev, uint8_t fn,
                                            unsigned *nics, unsigned *cards)
{
    static const struct {
        uint32_t id;
        uint32_t bars[7];       /* BAR0-5 and the ROM; 0 = none */
    } fixed[] = {
        { IA64_SDV_ID(PCI_VENDOR_ID_INTEL, 0x2922),         /* AHCI */
          { [4] = 0xc100, [5] = 0xee020000 } },
        { IA64_SDV_ID(PCI_VENDOR_ID_APPLE, 0x003f),         /* OHCI */
          { [0] = 0xee010000 } },
        { IA64_SDV_ID(PCI_VENDOR_ID_INTEL, 0x7601), { [4] = 0xc000 } },
        { IA64_SDV_ID(PCI_VENDOR_ID_INTEL, 0x7602), { [4] = 0xc120 } },
        { IA64_SDV_ID(PCI_VENDOR_ID_INTEL, 0x7603), { [4] = 0xfff0 } },
        { IA64_SDV_ID(PCI_VENDOR_ID_CIRRUS, 0x6005),        /* CS4281 */
          { [0] = 0xef800000, [1] = 0xef810000 } },
        { IA64_SDV_ID(PCI_VENDOR_ID_INTEL, 0x123f),         /* hot plug */
          { [0] = 0xfbffff00 } },
    };
    uint32_t id = ia64_sdv_cfg_readl(qts, bus, dev, fn, 0);
    uint32_t class = ia64_sdv_cfg_readl(qts, bus, dev, fn, 8) >> 16;
    uint32_t root = bus == IA64_460GX_WXB0_BUS ? 0xfa000000U : 0xfc000000U;
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(fixed); i++) {
        unsigned bar;

        for (bar = 0; fixed[i].id == id && bar < 7; bar++) {
            if (fixed[i].bars[bar] != 0) {
                ia64_sdv_cfg_writel(qts, bus, dev, fn,
                                    PCI_BASE_ADDRESS_0 + bar * 4,
                                    fixed[i].bars[bar] +
                                    (bus == IA64_460GX_WXB1_BUS ?
                                     0x02000000U : 0));
            }
        }
    }
    if (bus == IA64_460GX_GXB_BUS) {
        bool nv = (uint16_t)id == PCI_VENDOR_ID_NVIDIA;

        ia64_sdv_cfg_writel(qts, bus, dev, fn, PCI_BASE_ADDRESS_0,
                            nv ? 0xf8000000U : 0xf0000000U);
        ia64_sdv_cfg_writel(qts, bus, dev, fn, PCI_BASE_ADDRESS_1,
                            nv ? 0xf0000000U : 0xd800);
        ia64_sdv_cfg_writel(qts, bus, dev, fn, PCI_BASE_ADDRESS_2,
                            nv ? 0 : 0xf5000000U);
        ia64_sdv_cfg_writel(qts, bus, dev, fn, PCI_ROM_ADDRESS,
                            nv ? 0xf9000000U : 0xf6000000U);
    } else if (class == PCI_CLASS_STORAGE_SCSI &&
               bus == IA64_460GX_WXB0_BUS && dev == IA64_460GX_WXB0_SCSI_SLOT) {
        ia64_sdv_assign_slice(qts, bus, dev, fn, root, 0xb000);
    } else if (class == PCI_CLASS_STORAGE_SCSI) {
        unsigned slice = cards[bus]++;

        ia64_sdv_assign_slice(qts, bus, dev, fn,
                              (bus == 0 ? 0xef900000U :
                               bus == IA64_460GX_WXB0_BUS ? root + 0x100000U :
                               root) + slice * 0x40000,
                              (bus == 0 ? 0xa000 :
                               bus == IA64_460GX_WXB0_BUS ? 0xb100 : 0xe000) +
                              slice * 0x100);
    } else if (class == PCI_CLASS_NETWORK_ETHERNET && bus == 0) {
        ia64_sdv_assign_slice(qts, bus, dev, fn,
                              0xee040000U + *nics * 0x200000,
                              0xc400 + *nics * 0x100);
        (*nics)++;
    }
    qtest_writew(qts, ia64_sdv_cfg_select(qts, bus, dev, fn, PCI_COMMAND),
                 PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);
}

/*
 * Out of reset the expander ports carry no bus number, so no bus behind them
 * answers a configuration cycle (SSDM 2.3.1).  Give them the numbers our
 * firmware gives them (fw_platform_init_expander_ports).
 */
static inline void ia64_sdv_number_buses(QTestState *qts)
{
    static const uint8_t ports[][2] = {
        { 0x12, IA64_460GX_WXB0_BUS },
        { 0x13, IA64_460GX_WXB1_BUS },
        { 0x14, IA64_460GX_GXB_BUS },
    };
    uint8_t cbn = ia64_sdv_cfg_readl(qts, 0, IA64_SDV_CBN_DEVICE, 0,
                                     IA64_SDV_CBN_REG);
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(ports); i++) {
        qtest_writew(qts, ia64_sdv_cfg_select(qts, cbn, ports[i][0], 0,
                                              IA64_SDV_BUSNO_REG),
                     ports[i][1] * 0x0101);
    }
}

/* Number the buses and assign every function of the four roots. */
static inline void ia64_sdv_assign_bars(QTestState *qts)
{
    unsigned nics = 0, cards[4] = { 0 };
    uint8_t bus, dev, fn;

    ia64_sdv_number_buses(qts);
    for (bus = 0; bus < 4; bus++) {
        for (dev = 0; dev < 32; dev++) {
            for (fn = 0; fn < 8; fn++) {
                if (ia64_sdv_cfg_readl(qts, bus, dev, fn, 0) == 0xffffffffU) {
                    if (fn == 0) {
                        break;
                    }
                    continue;
                }
                ia64_sdv_assign_function(qts, bus, dev, fn, &nics, cards);
                if (fn == 0 &&
                    !(ia64_sdv_cfg_readl(qts, bus, dev, 0, 0x0c) & 0x800000)) {
                    break;
                }
            }
        }
    }
    /* HST_EN: the SMBus controller runs commands (SSDM 14.2.12). */
    qtest_writeb(qts, ia64_sdv_cfg_select(qts, 0, IA64_460GX_IFB_SLOT,
                                          IA64_460GX_IFB_SMBUS_FUNCTION, 0x40),
                 1);
}

/* Start a 460gx machine and set its PCI functions up. */
static inline QTestState *G_GNUC_PRINTF(1, 2)
ia64_sdv_start(const char *fmt, ...)
{
    g_autofree char *args = NULL;
    QTestState *qts;
    va_list ap;

    va_start(ap, fmt);
    args = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    qts = qtest_init(args);
    ia64_sdv_assign_bars(qts);
    return qts;
}

#endif /* IA64_SDV_CFG_H */
