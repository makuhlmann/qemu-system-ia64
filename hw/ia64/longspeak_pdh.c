/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Longs Peak (HP zx1 board) PDH devices below the flash.
 *
 * The mio sends the firmware space FF00_0000-FFFF_FFFF to the "Dillon" ASIC
 * over the 4-bit PDH bus (mio ERS 2.1).  Dillon decodes the boot flash at
 * the top and, below it, the devices the HP firmware uses from its first
 * instructions.  There is no Dillon ERS; everything here comes from the
 * firmware's code (HP System Firmware 2.31, zx2000 flash dump):
 *
 *   FF40_0000  the battery-backed SRAM, 512 KB (zx6000/rx2600 Operations and
 *              Maintenance Guide, September 2002, p. 16).  The
 *              vendor firmware formats the first 256 KiB as its NVM and puts
 *              SAL_A's rendezvous record, SAL_B's first memory stack and RSE
 *              backing store in the rest.  "nvram=" stands in for the battery.
 *   FF48_0000  SRAM, 512 KiB, volatile.
 *   FF5B_0000  the BMC: an IPMI BT at FF5B_00E4 and three IPMI KCS, which
 *              the firmware calls KCS1 at FF5B_0CA2 (the standard SMS base),
 *              KCS2 at FF5B_0000 and KCS3 at FF5B_0062.  A port that does
 *              not answer is a "bmc port failure" (event 0x005) and leaves
 *              its SCRAM BMC record invalid; the vendor DSDT then has no
 *              IPI0001 at KCS2.
 *   FF5B_8000  the clock, a DS1501/1511-class part.
 *   FF5C_0000  processor presence, bits 3:0 active low (SAL_A FFFE0E60).
 *   FF5C_0018  POST byte (SAL_A writes (id << 4) | step).
 *   FF5C_0020  the Meson's revision; FF5F_2070 holds the Dillon's.
 *   FF5E_0000  two 16550 UARTs, FF5E_0000 and FF5E_2000 (EFI PDHUART,
 *              PNP0501 in the firmware's device table at FFF8E918).  UART0
 *              is the console and takes the first -serial chardev; UART1 is
 *              the debug port of the rx2600's DBGP and takes -debug-port,
 *              else the second -serial chardev.
 *   FF5F_0000  Dillon registers.  0x20 and 0x68 are scratch latches the
 *              processors share (0x68 bits 19:16: SAL_A's rendezvous check-in;
 *              0x20 bits 7:6: boot mode, FFFE0346); 0xB0 + 8 * id is one
 *              semaphore (below); 0x1010 reads 0xFF, and SAL_A uses 0 in
 *              its place.
 *
 * Only these blocks decode.  An offset in a block that is not modelled reads
 * as zero, ignores writes and is reported once per offset and direction under
 * "-d unimp" -- the access log that drives the vendor bring-up.  The firmware
 * polls some registers in long loops, so nothing here logs per access.
 */

#include "qemu/osdep.h"
#include "qemu/bitmap.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "hw/core/cpu.h"
#include "hw/core/irq.h"
#include "hw/block/block.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "hw/char/serial-mm.h"
#include "chardev/char-fe.h"
#include "system/system.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "hw/ipmi/ipmi.h"
#include "hw/ipmi/ipmi_bt.h"
#include "hw/ipmi/ipmi_kcs.h"
#include "migration/vmstate.h"
#include "system/runstate.h"
#include "longspeak_pdh.h"
#include "trace.h"

static const struct {
    hwaddr base;
    const char *name;
} longspeak_pdh_blocks[LONGSPEAK_PDH_BLOCKS] = {
    [LONGSPEAK_PDH_DEV5B] = { IA64_PDH_DEV5B_BASE, "longspeak-pdh.5b" },
    [LONGSPEAK_PDH_PRESENCE_BLOCK] = { IA64_PDH_PRESENCE_BASE,
                                       "longspeak-pdh.presence" },
    [LONGSPEAK_PDH_UART_BLOCK] = { IA64_PDH_UART_BASE, "longspeak-pdh.uart" },
    [LONGSPEAK_PDH_DILLON_BLOCK] = { IA64_PDH_DILLON_BASE,
                                     "longspeak-pdh.dillon" },
};

static int longspeak_pdh_cpu(void)
{
    return current_cpu ? current_cpu->cpu_index : -1;
}

/* An access inside the 8-byte register at reg, as a byte-lane field. */
static bool longspeak_pdh_in_reg(hwaddr addr, unsigned size, hwaddr reg)
{
    return addr >= reg && addr + size <= reg + 8;
}

static uint64_t longspeak_pdh_reg_read(uint64_t value, hwaddr addr,
                                       unsigned size, hwaddr reg)
{
    return extract64(value, (addr - reg) * 8, size * 8);
}

static void longspeak_pdh_reg_write(uint64_t *value, hwaddr addr,
                                    unsigned size, hwaddr reg, uint64_t data)
{
    *value = deposit64(*value, (addr - reg) * 8, size * 8, data);
}

static bool longspeak_pdh_semaphore_slot(hwaddr addr, unsigned size,
                                         unsigned *id)
{
    hwaddr off = addr - IA64_PDH_DILLON_SEMAPHORE;

    if (size != 1 || addr < IA64_PDH_DILLON_SEMAPHORE || (off & 7) ||
        off / 8 >= IA64_PDH_DILLON_SEMAPHORES) {
        return false;
    }
    *id = off / 8;
    return true;
}

/*
 * One semaphore, reached at FF5F_00B0 + 8 * id.  A read returns bit 0 set and
 * the holder in bits 7:1 while it is held; when it is free the read returns 0
 * and makes the reader's id the holder.  Writing 0 at the holder's slot frees
 * it.  SAL_A FFFE11D0 (acquire: bit 0 clear means "got it", a set bit with
 * its own id means "already held") and FFFE1250 (release: read, then write 0
 * at its own slot); SAL_B FFF3F9F0 frees a semaphore held by another id by
 * writing 0 at the holder's slot.
 */
static uint8_t longspeak_pdh_semaphore_read(LongspeakPDHState *s, unsigned id)
{
    if (s->semaphore & 1) {
        return s->semaphore;
    }
    s->semaphore = 1 | (id << 1);
    trace_longspeak_pdh_semaphore("claimed", id, longspeak_pdh_cpu());
    return 0;
}

static bool longspeak_pdh_semaphore_write(LongspeakPDHState *s, unsigned id,
                                          uint64_t data)
{
    if (data != 0) {
        return false;
    }
    if ((s->semaphore & 1) && (s->semaphore >> 1) == id) {
        s->semaphore = 0;
        trace_longspeak_pdh_semaphore("released", id, longspeak_pdh_cpu());
    }
    return true;
}

/*
 * FF5F_0000 to FF5F_0090 is a file of 8-byte registers: SAL_B walks it with a
 * 0x55 pattern ("found bad miscellaneous register" ends the boot), so every
 * offset stores what is written at any width.  Some carry meaning: 0x20 the
 * boot mode, 0x68 the check-in bits, 0x70 the monarch's LID, and 0x28 + 8n one
 * status byte per processor, indexed by cr.lid{28:24} (FFE79370), not by the
 * semaphore id.
 */
static bool longspeak_pdh_file_index(hwaddr addr, unsigned size, unsigned *idx)
{
    if (addr + size > IA64_PDH_DILLON_REGS * 8 || (addr & 7) + size > 8) {
        return false;
    }
    *idx = addr / 8;
    return true;
}

static const char *longspeak_pdh_reg_name(unsigned idx)
{
    switch (idx * 8) {
    case IA64_PDH_DILLON_SCRATCH0:
        return "scratch0";
    case IA64_PDH_DILLON_CHECKIN:
        return "checkin";
    case IA64_PDH_DILLON_MONARCH:
        return "monarch";
    default:
        return NULL;
    }
}

static uint8_t longspeak_pdh_presence(LongspeakPDHState *s)
{
    return (uint8_t)~MAKE_64BIT_MASK(0, MIN(s->sockets, 4));
}

static bool longspeak_pdh_do_read(LongspeakPDHBlock *b, hwaddr addr,
                                  unsigned size, uint64_t *data)
{
    LongspeakPDHState *s = b->pdh;
    unsigned id;

    switch (b->id) {
    case LONGSPEAK_PDH_PRESENCE_BLOCK:
        if (addr == IA64_PDH_PRESENCE && size == 1) {
            *data = longspeak_pdh_presence(s);
            return true;
        }
        if (addr == IA64_PDH_POST && size == 1) {
            *data = s->post;
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_MESON_REV)) {
            *data = longspeak_pdh_reg_read(IA64_PDH_MESON_REV_VALUE, addr,
                                           size, IA64_PDH_MESON_REV);
            return true;
        }
        return false;
    case LONGSPEAK_PDH_DILLON_BLOCK:
        if (longspeak_pdh_file_index(addr, size, &id)) {
            *data = longspeak_pdh_reg_read(s->reg[id], addr, size, id * 8);
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_REV)) {
            *data = longspeak_pdh_reg_read(IA64_PDH_DILLON_REV_VALUE, addr,
                                           size, IA64_PDH_DILLON_REV);
            return true;
        }
        if (longspeak_pdh_semaphore_slot(addr, size, &id)) {
            *data = longspeak_pdh_semaphore_read(s, id);
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_CONTROL)) {
            *data = longspeak_pdh_reg_read(s->control, addr, size,
                                           IA64_PDH_DILLON_CONTROL);
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_SCRATCH1)) {
            *data = longspeak_pdh_reg_read(s->scratch1, addr, size,
                                           IA64_PDH_DILLON_SCRATCH1);
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_MISC)) {
            *data = longspeak_pdh_reg_read(s->misc, addr, size,
                                           IA64_PDH_DILLON_MISC);
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_MODULE_LAYOUT)) {
            /*
             * The rx2600 reads 0xFF (capture 2026-10-03, PDH-5); SAL_A loads
             * it and then takes 0, one module per socket (FFFE0E96).
             */
            *data = longspeak_pdh_reg_read(0xff, addr, size,
                                           IA64_PDH_DILLON_MODULE_LAYOUT);
            return true;
        }
        return false;
    default:
        return false;
    }
}

static bool longspeak_pdh_do_write(LongspeakPDHBlock *b, hwaddr addr,
                                   unsigned size, uint64_t data)
{
    LongspeakPDHState *s = b->pdh;
    unsigned id;

    switch (b->id) {
    case LONGSPEAK_PDH_PRESENCE_BLOCK:
        if (addr == IA64_PDH_POST && size == 1) {
            if (s->post != (uint8_t)data) {
                s->post = data;
                trace_longspeak_pdh_post(s->post, longspeak_pdh_cpu());
            }
            return true;
        }
        return false;
    case LONGSPEAK_PDH_DILLON_BLOCK:
        if (longspeak_pdh_file_index(addr, size, &id)) {
            uint64_t old = s->reg[id];
            const char *name;

            longspeak_pdh_reg_write(&s->reg[id], addr, size, id * 8, data);
            if (s->reg[id] == old) {
                return true;
            }
            name = longspeak_pdh_reg_name(id);
            if (name != NULL) {
                trace_longspeak_pdh_register(name, s->reg[id],
                                             longspeak_pdh_cpu());
            } else if (addr >= IA64_PDH_DILLON_STATUS &&
                       addr < IA64_PDH_DILLON_STATUS +
                              8 * IA64_PDH_DILLON_STATUSES) {
                trace_longspeak_pdh_status(
                    (id * 8 - IA64_PDH_DILLON_STATUS) / 8,
                    s->reg[id] & 0xff, longspeak_pdh_cpu());
            }
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_CONTROL)) {
            longspeak_pdh_reg_write(&s->control, addr, size,
                                    IA64_PDH_DILLON_CONTROL, data);
            trace_longspeak_pdh_register("control", s->control,
                                         longspeak_pdh_cpu());
            /*
             * The whole command field decides, not the two bits in it: the
             * firmware asks for the reset with (old & 0x16) | 6 (FFE7AEC0),
             * which leaves bit 3 clear, and SAL_B tests this register with
             * the rest of the file (POST 0x10B) by writing 0x0e, which has
             * both of those bits and must reboot nothing.
             */
            if ((s->control & IA64_PDH_DILLON_COMMAND) ==
                IA64_PDH_DILLON_RESET) {
                s->reset_requested = true;
                qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
            }
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_SCRATCH1)) {
            uint64_t old = s->scratch1;

            longspeak_pdh_reg_write(&s->scratch1, addr, size,
                                    IA64_PDH_DILLON_SCRATCH1, data);
            if (s->scratch1 != old) {
                trace_longspeak_pdh_register("scratch1", s->scratch1,
                                             longspeak_pdh_cpu());
            }
            return true;
        }
        if (longspeak_pdh_in_reg(addr, size, IA64_PDH_DILLON_MISC)) {
            longspeak_pdh_reg_write(&s->misc, addr, size,
                                    IA64_PDH_DILLON_MISC, data);
            return true;
        }
        if (longspeak_pdh_semaphore_slot(addr, size, &id)) {
            return longspeak_pdh_semaphore_write(s, id, data);
        }
        return false;
    default:
        return false;
    }
}

static uint64_t longspeak_pdh_read(void *opaque, hwaddr addr, unsigned size)
{
    LongspeakPDHBlock *b = opaque;
    uint64_t data = 0;

    if (!longspeak_pdh_do_read(b, addr, size, &data) &&
        !test_and_set_bit(addr, b->unimp_read)) {
        qemu_log_mask(LOG_UNIMP, "longspeak-pdh: unimplemented read at 0x%"
                      HWADDR_PRIx " (size %u)\n", b->base + addr, size);
    }
    return data;
}

static void longspeak_pdh_write(void *opaque, hwaddr addr, uint64_t data,
                                unsigned size)
{
    LongspeakPDHBlock *b = opaque;

    if (!longspeak_pdh_do_write(b, addr, size, data) &&
        !test_and_set_bit(addr, b->unimp_write)) {
        qemu_log_mask(LOG_UNIMP, "longspeak-pdh: unimplemented write at 0x%"
                      HWADDR_PRIx " (size %u) value 0x%" PRIx64 "\n",
                      b->base + addr, size, data);
    }
}

static const MemoryRegionOps longspeak_pdh_ops = {
    .read = longspeak_pdh_read,
    .write = longspeak_pdh_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
    .impl = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
};

static bool longspeak_pdh_bmc_create(LongspeakPDHState *s, Error **errp)
{
    DeviceState *bmc = qdev_new(TYPE_LONGSPEAK_BMC);

    s->bmc = IPMI_BMC(bmc);
    s->bmc->intf = IPMI_INTERFACE(bmc);
    object_property_add_child(OBJECT(s), "bmc", OBJECT(bmc));
    return qdev_realize_and_unref(bmc, NULL, errp);
}

static DeviceState *longspeak_pdh_bmc_port(LongspeakPDHState *s,
                                           unsigned int index,
                                           const char *type, const char *name,
                                           hwaddr offset, Error **errp)
{
    DeviceState *bmc = qdev_new(TYPE_LONGSPEAK_BMC_PORT);
    DeviceState *port = qdev_new(type);
    g_autofree char *bmc_name = g_strdup_printf("%s-bmc", name);

    /*
     * The firmware will not put a real command on a BT whose capabilities
     * report no retries, and it sizes a request from the buffer size it is
     * told: at 255 it asks for more than it can take back and reports
     * "BT_RECEIVE_NEXT: data overflow!".
     */
    if (object_dynamic_cast(OBJECT(port), TYPE_IPMI_BT_MM)) {
        qdev_prop_set_uint8(port, "input-size", IA64_PDH_BMC_BT_BUFFER);
        qdev_prop_set_uint8(port, "output-size", IA64_PDH_BMC_BT_BUFFER);
        qdev_prop_set_uint8(port, "response-time", IA64_PDH_BMC_BT_TIME);
        qdev_prop_set_uint8(port, "retries", IA64_PDH_BMC_BT_RETRIES);
    }
    s->bmc_port[index] = IPMI_BMC(bmc);
    object_property_add_child(OBJECT(s), bmc_name, OBJECT(bmc));
    object_property_add_child(OBJECT(s), name, OBJECT(port));
    if (!qdev_realize_and_unref(bmc, NULL, errp)) {
        return NULL;
    }
    object_property_set_link(OBJECT(port), "bmc", OBJECT(bmc), &error_abort);
    if (!sysbus_realize_and_unref(SYS_BUS_DEVICE(port), errp)) {
        return NULL;
    }
    memory_region_add_subregion_overlap(
        &s->block[LONGSPEAK_PDH_DEV5B].container, offset,
        sysbus_mmio_get_region(SYS_BUS_DEVICE(port), 0), 1);
    return port;
}

/*
 * The part is plain memory and SAL_B runs its stack in it, so the writes
 * cannot be trapped the way a flash device traps them.  Compare it with what
 * the file already holds instead, and write back only the blocks that differ:
 * once a second while the machine runs, and again whenever it stops.  A
 * machine that never runs therefore never writes the file, which is why the
 * qtest for this starts one.  The BMC's tokens and logs follow the part in the
 * file and go the same way.
 */
#define LONGSPEAK_PDH_STORE_BLOCK   4096
#define LONGSPEAK_PDH_STORE_PERIOD  1000

static void longspeak_pdh_store_flush(LongspeakPDHState *s)
{
    const uint8_t *ram = memory_region_get_ram_ptr(&s->bbsram);
    g_autofree uint8_t *bmc = g_malloc(LONGSPEAK_PDH_STORE_SIZE -
                                       IA64_PDH_BBSRAM_SIZE);
    uint64_t offset;

    QEMU_BUILD_BUG_ON(LONGSPEAK_PDH_STORE_SIZE % LONGSPEAK_PDH_STORE_BLOCK);
    longspeak_bmc_tokens_save(s->bmc_tokens, bmc);
    longspeak_bmc_logs_save(s, bmc + LONGSPEAK_PDH_STORE_BMC);
    for (offset = 0; offset < LONGSPEAK_PDH_STORE_SIZE;
         offset += LONGSPEAK_PDH_STORE_BLOCK) {
        const uint8_t *now = offset < IA64_PDH_BBSRAM_SIZE
                             ? ram + offset
                             : bmc + (offset - IA64_PDH_BBSRAM_SIZE);
        uint8_t *kept = s->store_shadow + offset;

        if (memcmp(now, kept, LONGSPEAK_PDH_STORE_BLOCK) == 0) {
            continue;
        }
        memcpy(kept, now, LONGSPEAK_PDH_STORE_BLOCK);
        if (blk_pwrite(s->store, offset, LONGSPEAK_PDH_STORE_BLOCK, kept,
                       0) < 0) {
            qemu_log_mask(LOG_GUEST_ERROR, "longspeak-pdh: cannot write the "
                          "store at 0x%" PRIx64 "\n", offset);
            return;
        }
    }
}

/*
 * What the machine itself puts in the part before the firmware runs -- its
 * options record -- is not a change the battery should keep, so take it as
 * already written.  A firmware that commits its store writes the record back
 * with it, exactly as it does on a board that keeps the store in flash.
 */
void longspeak_pdh_store_seeded(DeviceState *dev)
{
    LongspeakPDHState *s = LONGSPEAK_PDH(dev);

    if (s->store_shadow != NULL) {
        memcpy(s->store_shadow, memory_region_get_ram_ptr(&s->bbsram),
               IA64_PDH_BBSRAM_SIZE);
    }
}

static void longspeak_pdh_store_timer(void *opaque)
{
    LongspeakPDHState *s = opaque;

    longspeak_pdh_store_flush(s);
    timer_mod(s->store_timer, qemu_clock_get_ms(QEMU_CLOCK_REALTIME) +
              LONGSPEAK_PDH_STORE_PERIOD);
}

/* Run the timer only while the machine does, and flush whenever it stops. */
static void longspeak_pdh_store_vm_state(void *opaque, bool running,
                                         RunState state)
{
    LongspeakPDHState *s = opaque;

    if (running) {
        timer_mod(s->store_timer, qemu_clock_get_ms(QEMU_CLOCK_REALTIME) +
                  LONGSPEAK_PDH_STORE_PERIOD);
    } else {
        timer_del(s->store_timer);
        longspeak_pdh_store_flush(s);
    }
}

static void longspeak_pdh_realize(DeviceState *dev, Error **errp)
{
    LongspeakPDHState *s = LONGSPEAK_PDH(dev);
    SysBusDevice *sbd = SYS_BUS_DEVICE(dev);
    int i;

    if (s->sockets == 0) {
        error_setg(errp, "longspeak-pdh: sockets must be at least 1");
        return;
    }
    qdev_init_gpio_out_named(dev, &s->rom_unlock,
                             LONGSPEAK_PDH_GPIO_ROM_UNLOCK, 1);
    if (!memory_region_init_ram(&s->bbsram, OBJECT(dev), "longspeak-pdh.bbsram",
                                IA64_PDH_BBSRAM_SIZE, errp) ||
        !memory_region_init_ram(&s->sram, OBJECT(dev), "longspeak-pdh.sram",
                                IA64_PDH_SRAM_SIZE, errp)) {
        return;
    }
    sysbus_init_mmio(sbd, &s->bbsram);
    sysbus_init_mmio(sbd, &s->sram);
    longspeak_bmc_tokens_reset(s->bmc_tokens);
    /* The log's last addition when it never had one (IPMI v2.0 31.2). */
    s->bmc_sel_last_add = UINT32_MAX;
    if (s->store != NULL) {
        g_autofree uint8_t *file = g_malloc(LONGSPEAK_PDH_STORE_SIZE);

        if (blk_set_perm(s->store, BLK_PERM_CONSISTENT_READ | BLK_PERM_WRITE,
                         BLK_PERM_ALL, errp) < 0 ||
            !blk_check_size_and_read_all(s->store, dev, file,
                                         LONGSPEAK_PDH_STORE_SIZE, errp)) {
            return;
        }
        memcpy(memory_region_get_ram_ptr(&s->bbsram), file,
               IA64_PDH_BBSRAM_SIZE);
        longspeak_bmc_tokens_load(s->bmc_tokens, file + IA64_PDH_BBSRAM_SIZE);
        longspeak_bmc_logs_load(s, file + IA64_PDH_BBSRAM_SIZE +
                                   LONGSPEAK_PDH_STORE_BMC);
        s->store_shadow = g_steal_pointer(&file);
        s->store_timer = timer_new_ms(QEMU_CLOCK_REALTIME,
                                      longspeak_pdh_store_timer, s);
        s->store_vmstate =
            qemu_add_vm_change_state_handler(longspeak_pdh_store_vm_state, s);
    }
    longspeak_bmc_tokens_init(s->bmc_tokens);
    for (i = 0; i < LONGSPEAK_PDH_BLOCKS; i++) {
        LongspeakPDHBlock *b = &s->block[i];

        b->pdh = s;
        b->id = i;
        b->base = longspeak_pdh_blocks[i].base;
        b->unimp_read = bitmap_new(IA64_PDH_BLOCK_SIZE);
        b->unimp_write = bitmap_new(IA64_PDH_BLOCK_SIZE);
        memory_region_init(&b->container, OBJECT(dev),
                           longspeak_pdh_blocks[i].name,
                           IA64_PDH_BLOCK_SIZE);
        memory_region_init_io(&b->mr, OBJECT(dev), &longspeak_pdh_ops, b,
                              longspeak_pdh_blocks[i].name,
                              IA64_PDH_BLOCK_SIZE);
        memory_region_add_subregion(&b->container, 0, &b->mr);
        sysbus_init_mmio(sbd, &b->container);
    }

    /*
     * The UARTs and the BT overlay the log-only background, so an undecoded
     * offset is still reported.  The board wires the UARTs' interrupts to
     * rope 1's ioa (longspeak.c).
     */
    for (i = 0; i < IA64_PDH_UARTS; i++) {
        LongspeakPDHBlock *b = &s->block[LONGSPEAK_PDH_UART_BLOCK];
        DeviceState *uart = qdev_new(TYPE_SERIAL_MM);

        qdev_prop_set_uint8(uart, "regshift", 0);
        qdev_prop_set_uint32(uart, "baudbase", 115200);
        qdev_prop_set_chr(uart, "chardev",
                          i == 1 && debug_port_get_chardev() ?
                          debug_port_get_chardev() : serial_hd(i));
        qdev_prop_set_uint8(uart, "endianness", DEVICE_LITTLE_ENDIAN);
        /*
         * The rx2600's UART1, which no firmware touches, reads MCR 0 and
         * SCR 0xFF (rx2600 capture 2026-10-03, PDH-7).
         */
        qdev_prop_set_uint8(uart, "reset-mcr", 0);
        qdev_prop_set_uint8(uart, "reset-scr", 0xff);
        if (!sysbus_realize_and_unref(SYS_BUS_DEVICE(uart), errp)) {
            return;
        }
        s->uart[i] = uart;
        memory_region_add_subregion_overlap(
            &b->container, i * IA64_PDH_UART_STRIDE,
            sysbus_mmio_get_region(SYS_BUS_DEVICE(uart), 0), 1);
    }

    if (!longspeak_pdh_bmc_create(s, errp)) {
        return;
    }
    s->bt = longspeak_pdh_bmc_port(s, 0, TYPE_IPMI_BT_MM, "bt",
                                   IA64_PDH_BMC_BT, errp);
    if (s->bt == NULL) {
        return;
    }
    for (i = 0; i < ARRAY_SIZE(s->kcs); i++) {
        static const struct {
            const char *name;
            hwaddr offset;
        } kcs[] = {
            { "kcs", IA64_PDH_BMC_KCS },
            { "kcs2", IA64_PDH_BMC_KCS2 },
            { "kcs3", IA64_PDH_BMC_KCS3 },
        };

        QEMU_BUILD_BUG_ON(ARRAY_SIZE(kcs) != ARRAY_SIZE(s->kcs));
        s->kcs[i] = longspeak_pdh_bmc_port(s, 1 + i, TYPE_IPMI_KCS_MM,
                                           kcs[i].name, kcs[i].offset, errp);
        if (s->kcs[i] == NULL) {
            return;
        }
    }

    s->rtc = qdev_new(TYPE_LONGSPEAK_RTC);
    object_property_add_child(OBJECT(dev), "rtc", OBJECT(s->rtc));
    if (!sysbus_realize_and_unref(SYS_BUS_DEVICE(s->rtc), errp)) {
        return;
    }
    memory_region_add_subregion_overlap(
        &s->block[LONGSPEAK_PDH_DEV5B].container, IA64_PDH_RTC,
        sysbus_mmio_get_region(SYS_BUS_DEVICE(s->rtc), 0), 1);
}

static void longspeak_pdh_unrealize(DeviceState *dev)
{
    LongspeakPDHState *s = LONGSPEAK_PDH(dev);
    int i;

    if (s->store_shadow != NULL) {
        timer_free(s->store_timer);
        qemu_del_vm_change_state_handler(s->store_vmstate);
        longspeak_pdh_store_flush(s);
        g_free(s->store_shadow);
        s->store_shadow = NULL;
    }
    for (i = 0; i < LONGSPEAK_PDH_BLOCKS; i++) {
        g_free(s->block[i].unimp_read);
        g_free(s->block[i].unimp_write);
    }
}

/*
 * The rendezvous state is cleared, the chipset registers are not: SAL_B
 * leaves its boot mode in the scratch byte (FFE79060) before it resets the
 * box, and SAL_A reads that byte in its first instructions (FFFE0346).  The
 * NVM, the SRAM, the BMC's tokens and its ROM lock keep their contents.
 *
 * Only the reset asked for here keeps the scratch byte; any other reset
 * returns it to its power-on 0.  Bits 5:0 are SAL's progress flags, and with
 * bit 1 set SAL calls the PAL copy it left in RAM (FFE63270), before memory
 * is configured.
 */
static void longspeak_pdh_reset(DeviceState *dev)
{
    LongspeakPDHState *s = LONGSPEAK_PDH(dev);

    if (!s->reset_requested) {
        s->reg[IA64_PDH_DILLON_SCRATCH0 / 8] = 0;
    }
    s->reset_requested = false;
    qemu_set_irq(s->rom_unlock, s->bmc_rom_unlocked);
    s->post = 0;
    s->semaphore = 0;
    s->reg[IA64_PDH_DILLON_CHECKIN / 8] = 0;
    s->reg[IA64_PDH_DILLON_MONARCH / 8] = 0;
    memset(&s->reg[IA64_PDH_DILLON_STATUS / 8], 0,
           IA64_PDH_DILLON_STATUSES * sizeof(s->reg[0]));
}

static const VMStateDescription vmstate_longspeak_pdh_bmc_tokens = {
    .name = TYPE_LONGSPEAK_PDH "/bmc-tokens",
    .version_id = 2,
    .minimum_version_id = 2,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_ARRAY(bmc_tokens, LongspeakPDHState,
                            LONGSPEAK_BMC_TOKEN_BYTES),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_longspeak_pdh_bmc_sel = {
    .name = TYPE_LONGSPEAK_PDH "/bmc-sel",
    .version_id = 2,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_2DARRAY(bmc_sel, LongspeakPDHState,
                              LONGSPEAK_BMC_SEL_RECORDS,
                              LONGSPEAK_BMC_SEL_RECORD),
        VMSTATE_UINT16(bmc_sel_count, LongspeakPDHState),
        VMSTATE_UINT16(bmc_sel_reservation, LongspeakPDHState),
        VMSTATE_UINT32(bmc_sel_last_add, LongspeakPDHState),
        VMSTATE_UINT32(bmc_sel_last_erase, LongspeakPDHState),
        VMSTATE_INT64(bmc_sel_time_offset, LongspeakPDHState),
        VMSTATE_BOOL_V(bmc_sel_overflow, LongspeakPDHState, 2),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_longspeak_pdh_bmc_fpl = {
    .name = TYPE_LONGSPEAK_PDH "/bmc-fpl",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_2DARRAY(bmc_fpl, LongspeakPDHState,
                              LONGSPEAK_BMC_FPL_RECORDS,
                              LONGSPEAK_BMC_SEL_RECORD),
        VMSTATE_UINT32(bmc_fpl_last, LongspeakPDHState),
        VMSTATE_UINT32(bmc_fpl_start, LongspeakPDHState),
        VMSTATE_END_OF_LIST()
    },
};

static bool longspeak_pdh_bmc_session_needed(void *opaque)
{
    LongspeakPDHState *s = opaque;

    return s->bmc_rom_unlocked || s->bmc_session_level != 0;
}

static const VMStateDescription vmstate_longspeak_pdh_bmc_session = {
    .name = TYPE_LONGSPEAK_PDH "/bmc-session",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = longspeak_pdh_bmc_session_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(bmc_session_level, LongspeakPDHState),
        VMSTATE_BOOL(bmc_rom_unlocked, LongspeakPDHState),
        VMSTATE_END_OF_LIST()
    },
};

static int longspeak_pdh_pre_load(void *opaque)
{
    LongspeakPDHState *s = opaque;

    s->bmc_session_level = 0;
    s->bmc_rom_unlocked = false;
    return 0;
}

static int longspeak_pdh_post_load(void *opaque, int version_id)
{
    LongspeakPDHState *s = opaque;

    qemu_set_irq(s->rom_unlock, s->bmc_rom_unlocked);
    return 0;
}

static const VMStateDescription vmstate_longspeak_pdh = {
    .name = TYPE_LONGSPEAK_PDH,
    .version_id = 2,
    .minimum_version_id = 2,
    .pre_load = longspeak_pdh_pre_load,
    .post_load = longspeak_pdh_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(post, LongspeakPDHState),
        VMSTATE_UINT8(semaphore, LongspeakPDHState),
        VMSTATE_UINT64_ARRAY(reg, LongspeakPDHState, IA64_PDH_DILLON_REGS),
        VMSTATE_UINT64(control, LongspeakPDHState),
        VMSTATE_UINT64(scratch1, LongspeakPDHState),
        VMSTATE_UINT64(misc, LongspeakPDHState),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_longspeak_pdh_bmc_tokens,
        &vmstate_longspeak_pdh_bmc_sel,
        &vmstate_longspeak_pdh_bmc_fpl,
        &vmstate_longspeak_pdh_bmc_session,
        NULL
    },
};

static const Property longspeak_pdh_properties[] = {
    DEFINE_PROP_UINT32("sockets", LongspeakPDHState, sockets, 1),
    DEFINE_PROP_DRIVE("store", LongspeakPDHState, store),
};

static void longspeak_pdh_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    (void)data;
    dc->realize = longspeak_pdh_realize;
    dc->unrealize = longspeak_pdh_unrealize;
    dc->desc = "HP Longs Peak PDH devices (Dillon)";
    dc->vmsd = &vmstate_longspeak_pdh;
    device_class_set_legacy_reset(dc, longspeak_pdh_reset);
    device_class_set_props(dc, longspeak_pdh_properties);
    dc->user_creatable = false;
}

static const TypeInfo longspeak_pdh_info = {
    .name          = TYPE_LONGSPEAK_PDH,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(LongspeakPDHState),
    .class_init    = longspeak_pdh_class_init,
};

static void longspeak_pdh_register_types(void)
{
    type_register_static(&longspeak_pdh_info);
}

type_init(longspeak_pdh_register_types)
