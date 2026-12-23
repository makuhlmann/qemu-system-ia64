/*
 * Itanium (Merced) processor information ROM
 *
 * Each cartridge carries a 128-byte, permanently write-protected ROM on the
 * SMBus (Itanium datasheet 249634-002 6.3.1).  bios130.BIN takes the speed the
 * processors are rated for from it (run-time 0x3FEB72D0, 0x3FEB7AC0) and
 * compares that with PAL_FREQ_RATIOS; without a ROM it assumes the lowest
 * ratio, finds a difference and resets the system through port CF9h on every
 * boot (0x3FEB8D90).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"

#include "hw/i2c/smbus_slave.h"
#include "hw/ia64/sdv_pirom.h"
#include "migration/vmstate.h"
#include "qapi/error.h"
#include "qemu/bswap.h"
#include "qemu/module.h"
#include "target/ia64/cpu.h"

/* 249634-002 Table 6-4. */
#define PIROM_SIZE              128
#define PIROM_EEPROM_SIZE       0x01
#define PIROM_CORE_POINTER      0x04
#define PIROM_HEADER_SUM        0x0d
#define PIROM_CORE              0x16
#define PIROM_CORE_REVISION     0x16
#define PIROM_CORE_FAMILY       0x17
#define PIROM_CORE_MODEL        0x18
#define PIROM_CORE_STEPPING     0x19
#define PIROM_CORE_MHZ          0x1d
#define PIROM_BUS_MHZ           0x1f
#define PIROM_CORE_SUM          0x25

struct SDVPiromState {
    SMBusDevice parent_obj;

    uint8_t rom[PIROM_SIZE];
    uint8_t pointer;
};

OBJECT_DECLARE_SIMPLE_TYPE(SDVPiromState, SDV_PIROM)

static uint8_t sdv_pirom_sum(const uint8_t *p, unsigned int len)
{
    uint8_t sum = 0;

    while (len-- > 0) {
        sum += *p++;
    }
    return sum;
}

/* The nominal clock: 133,333,333 Hz times 12/2 is the 800 MHz part. */
static uint16_t sdv_pirom_mhz(const IA64PalProfile *pal, uint32_t num,
                              uint32_t den)
{
    return (pal->freq_base_hz * num / den + 500000) / 1000000;
}

/*
 * The clocks are the ones PAL reports, in binary MHz.  The sections whose
 * contents are not known (S-spec, L3, cartridge, part number, thermal and
 * feature data) have the table's "not present" pointer, 00h.  A checksum is
 * the sum of the bytes before it: bios130.BIN adds up 00h-0Ch and wants 0Dh.
 */
static void sdv_pirom_fill(uint8_t *rom, IA64CPUClass *icc)
{
    const IA64PalProfile *pal = icc->pal;
    uint8_t sum;

    stw_le_p(rom + PIROM_EEPROM_SIZE, PIROM_SIZE);
    rom[PIROM_CORE_POINTER] = PIROM_CORE;
    rom[PIROM_HEADER_SUM] = sdv_pirom_sum(rom, PIROM_HEADER_SUM);

    rom[PIROM_CORE_REVISION] = icc->cpuid_version >> 32;
    rom[PIROM_CORE_FAMILY] = icc->cpuid_version >> 24;
    rom[PIROM_CORE_MODEL] = icc->cpuid_version >> 16;
    rom[PIROM_CORE_STEPPING] = icc->cpuid_version >> 8;
    stw_le_p(rom + PIROM_CORE_MHZ,
             sdv_pirom_mhz(pal, pal->proc_ratio_num, pal->proc_ratio_den));
    /* Twelve bits; the core voltage begins in the upper half of 20h. */
    stw_le_p(rom + PIROM_BUS_MHZ,
             sdv_pirom_mhz(pal, pal->bus_ratio_num, pal->bus_ratio_den) &
             0xfff);
    /* The section ends half-way through 26h, and so does its checksum. */
    sum = sdv_pirom_sum(rom + PIROM_CORE, PIROM_CORE_SUM - PIROM_CORE);
    stw_le_p(rom + PIROM_CORE_SUM, sum << 4);
}

static int sdv_pirom_write_data(SMBusDevice *dev, uint8_t *buf, uint8_t len)
{
    SDVPiromState *s = SDV_PIROM(dev);

    /* The address byte; its top bit is a don't-care, and data is ignored. */
    if (len > 0) {
        s->pointer = buf[0] % PIROM_SIZE;
    }
    return 0;
}

static uint8_t sdv_pirom_receive_byte(SMBusDevice *dev)
{
    SDVPiromState *s = SDV_PIROM(dev);
    uint8_t value = s->rom[s->pointer];

    s->pointer = (s->pointer + 1) % PIROM_SIZE;
    return value;
}

/* The ROM is rebuilt from the CPU model; only the address counter moves. */
static const VMStateDescription vmstate_sdv_pirom = {
    .name = TYPE_SDV_PIROM,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_SMBUS_DEVICE(parent_obj, SDVPiromState),
        VMSTATE_UINT8(pointer, SDVPiromState),
        VMSTATE_END_OF_LIST()
    },
};

static void sdv_pirom_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    SMBusDeviceClass *sc = SMBUS_DEVICE_CLASS(klass);

    dc->desc = "Itanium processor information ROM";
    dc->vmsd = &vmstate_sdv_pirom;
    sc->write_data = sdv_pirom_write_data;
    sc->receive_byte = sdv_pirom_receive_byte;
    /* Part of the processor cartridge: created by the machine. */
    dc->user_creatable = false;
}

void sdv_pirom_create(I2CBus *bus, unsigned int socket, IA64CPUClass *icc)
{
    I2CSlave *dev = i2c_slave_new(TYPE_SDV_PIROM, SDV_PIROM_ADDR(socket));

    assert(socket < SDV_PIROM_SOCKETS);
    sdv_pirom_fill(SDV_PIROM(dev)->rom, icc);
    i2c_slave_realize_and_unref(dev, bus, &error_abort);
}

static const TypeInfo sdv_pirom_types[] = {
    {
        .name = TYPE_SDV_PIROM,
        .parent = TYPE_SMBUS_DEVICE,
        .instance_size = sizeof(SDVPiromState),
        .class_init = sdv_pirom_class_init,
    },
};

DEFINE_TYPES(sdv_pirom_types)
