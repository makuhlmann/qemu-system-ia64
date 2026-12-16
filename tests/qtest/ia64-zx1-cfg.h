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
#include "libqtest.h"

#define IA64_ZX1_IOA_CONFIG_ADDRESS 0x40U
#define IA64_ZX1_IOA_CONFIG_DATA    0x48U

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
    qtest_writeq(qts, IA64_SBA_CSR_BASE + IA64_SBA_ROPE_CONFIG_BASE_REG,
                 IA64_ZX1_ROPE_WINDOW_BASE | 1);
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

#endif
