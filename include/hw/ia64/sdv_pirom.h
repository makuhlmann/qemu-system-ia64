/*
 * Itanium (Merced) processor information ROM
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_IA64_SDV_PIROM_H
#define HW_IA64_SDV_PIROM_H

#include "hw/i2c/i2c.h"
#include "target/ia64/cpu-qom.h"

#define TYPE_SDV_PIROM "sdv-pirom"

/*
 * A cartridge's ROM answers at 1010_XX1b, XX being the socket's SMA1 and SMA0
 * straps: four cartridges fit one SMBus (249634-002 Table 6-3).
 */
#define SDV_PIROM_ADDR(socket)  (0x51 + 2 * (socket))
#define SDV_PIROM_SOCKETS       4

void sdv_pirom_create(I2CBus *bus, unsigned int socket, IA64CPUClass *icc);

#endif
