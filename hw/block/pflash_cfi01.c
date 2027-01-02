/*
 *  CFI parallel flash with Intel command set emulation
 *
 *  Copyright (c) 2006 Thorsten Zitterell
 *  Copyright (c) 2005 Jocelyn Mayer
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 */

/*
 * For now, this code can emulate flashes of 1, 2 or 4 bytes width.
 * Supported commands/modes are:
 * - flash read
 * - flash write
 * - flash ID read
 * - sector erase
 * - CFI queries
 *
 * It does not support timings
 * It does not support flash interleaving
 * It does not implement software data protection as found in many real chips
 * It does not implement erase suspend/resume commands
 * It does not implement multiple sectors erase
 *
 * It does not implement much more ...
 */

#include "qemu/osdep.h"
#include "hw/block/block.h"
#include "hw/block/flash.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "system/block-backend.h"
#include "qapi/error.h"
#include "qemu/error-report.h"
#include "qemu/bitops.h"
#include "qemu/cutils.h"
#include "qemu/guest-random.h"
#include "qemu/host-utils.h"
#include "qemu/log.h"
#include "qemu/option.h"
#include "hw/core/sysbus.h"
#include "migration/vmstate.h"
#include "system/blockdev.h"
#include "system/runstate.h"
#include "qemu/timer.h"
#include "trace.h"

#define PFLASH_BE          0
/*
 * Register-based block locking, as the Intel 82802AB/AC Firmware Hub has it
 * (datasheet 290658, Table 5/6): one lock register per block holding a
 * write-lock bit, a lock-down bit and a read-lock bit, all write-locked out
 * of reset, and an erase or program aimed at a locked block aborts with the
 * Device Protect status bit set instead of touching the array.  Off by
 * default: parts that do not have it must keep taking programs unlocked.
 */
#define PFLASH_BLOCK_LOCK 2
#define PFLASH_SECURE      1
/*
 * The Intel StrataFlash J3 in x16 mode (data sheet 290667-020): one lock bit
 * per block, set and cleared by command (60h) and kept over a reset, a
 * 32-byte write buffer, and the VPEN input.  The protection register is not
 * modelled: C0h fails.
 */
#define PFLASH_STRATA      3

struct PFlashCFI01 {
    /*< private >*/
    SysBusDevice parent_obj;
    /*< public >*/

    BlockBackend *blk;
    uint32_t nb_blocs;
    uint64_t sector_len;
    uint8_t bank_width;
    uint8_t device_width; /* If 0, device width not specified. */
    uint8_t max_device_width;  /* max device width in bytes */
    uint32_t features;
    uint8_t wcycle; /* if 0, the flash is read normally */
    bool ro;
    uint8_t cmd;
    uint8_t status;
    uint16_t ident0;
    uint16_t ident1;
    uint16_t ident2;
    uint16_t ident3;
    uint8_t cfi_table[0x52];
    uint64_t counter;
    uint32_t writeblock_size;
    MemoryRegion mem;
    char *name;
    void *storage;
    uint8_t *block_lock;        /* one lock register per block, or NULL */
    bool vpen;                  /* the level of the J3's VPEN input */
    /* The register space of the 82802, the second MMIO region with them. */
    MemoryRegion regs;
    uint8_t rng_enabled;
    /* The bridge in front of the part passes writes on to it. */
    bool write_enable;
    VMChangeStateEntry *vmstate;
    /*
     * With x-flush-delay-ms > 0, backing-file writes the part owes are
     * merged into one range and written when the part returns to read-array
     * mode, that long after the last program or erase, or when the VM stops.
     * The array itself is always current; only the host file lags, so a
     * byte-at-a-time program sequence costs one host write, not one each.
     * The default 0 writes each change at once, as the part always did.
     */
    uint32_t flush_delay_ms;
    uint64_t dirty_start;
    uint64_t dirty_end;         /* 0 = nothing pending */
    QEMUTimer *flush_timer;
    VMChangeStateEntry *flush_vmstate;
    /*
     * The array's changes since the guest could last execute from it, which
     * it can only in read-array mode; code translated earlier must go then.
     */
    uint64_t changed_start;
    uint64_t changed_end;       /* 0 = no change */

    /* block update buffer */
    unsigned char *blk_bytes;
    uint32_t blk_offset;
};

static int pflash_post_load(void *opaque, int version_id);

static bool pflash_is_strata(const PFlashCFI01 *pfl)
{
    return pfl->features & (1 << PFLASH_STRATA);
}

static bool pflash_blk_write_state_needed(void *opaque)
{
    PFlashCFI01 *pfl = opaque;

    return (pfl->blk_offset != -1);
}

static const VMStateDescription vmstate_pflash_blk_write = {
    .name = "pflash_cfi01_blk_write",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = pflash_blk_write_state_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_VBUFFER_UINT32(blk_bytes, PFlashCFI01, 0, NULL, writeblock_size),
        VMSTATE_UINT32(blk_offset, PFlashCFI01),
        VMSTATE_END_OF_LIST()
    }
};

static bool pflash_registers_needed(void *opaque)
{
    PFlashCFI01 *pfl = opaque;

    if (pflash_is_strata(pfl)) {
        return !buffer_is_zero(pfl->block_lock, pfl->nb_blocs);
    }
    return pfl->block_lock != NULL;
}

static int pflash_pre_load(void *opaque)
{
    PFlashCFI01 *pfl = opaque;

    /* A J3 without a locked block sends no registers. */
    if (pflash_is_strata(pfl)) {
        memset(pfl->block_lock, 0, pfl->nb_blocs);
    }
    return 0;
}

static const VMStateDescription vmstate_pflash_registers = {
    .name = "pflash_cfi01_registers",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = pflash_registers_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_VBUFFER_UINT32(block_lock, PFlashCFI01, 0, NULL, nb_blocs),
        VMSTATE_UINT8(rng_enabled, PFlashCFI01),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_pflash = {
    .name = "pflash_cfi01",
    .version_id = 1,
    .minimum_version_id = 1,
    .pre_load = pflash_pre_load,
    .post_load = pflash_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(wcycle, PFlashCFI01),
        VMSTATE_UINT8(cmd, PFlashCFI01),
        VMSTATE_UINT8(status, PFlashCFI01),
        VMSTATE_UINT64(counter, PFlashCFI01),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_pflash_blk_write,
        &vmstate_pflash_registers,
        NULL
    }
};

/* Word 2 of each block, in the identifier and in the query space (Table 26). */
static bool pflash_strata_block_status(PFlashCFI01 *pfl, hwaddr offset,
                                       uint32_t *status)
{
    if (!pflash_is_strata(pfl) || (offset & 0x1fe) != 2 * pfl->bank_width) {
        return false;
    }
    *status = pfl->block_lock[offset / pfl->sector_len];
    return true;
}

/*
 * Perform a CFI query based on the bank width of the flash.
 * If this code is called we know we have a device_width set for
 * this flash.
 */
static uint32_t pflash_cfi_query(PFlashCFI01 *pfl, hwaddr offset)
{
    int i;
    uint32_t resp = 0;
    hwaddr boff;

    /*
     * Adjust incoming offset to match expected device-width
     * addressing. CFI query addresses are always specified in terms of
     * the maximum supported width of the device.  This means that x8
     * devices and x8/x16 devices in x8 mode behave differently.  For
     * devices that are not used at their max width, we will be
     * provided with addresses that use higher address bits than
     * expected (based on the max width), so we will shift them lower
     * so that they will match the addresses used when
     * device_width==max_device_width.
     */
    boff = offset >> (ctz32(pfl->bank_width) +
                      ctz32(pfl->max_device_width) - ctz32(pfl->device_width));

    if (pflash_strata_block_status(pfl, offset, &resp)) {
        return resp;
    }
    if (boff >= sizeof(pfl->cfi_table)) {
        return 0;
    }
    /*
     * Now we will construct the CFI response generated by a single
     * device, then replicate that for all devices that make up the
     * bus.  For wide parts used in x8 mode, CFI query responses
     * are different than native byte-wide parts.
     */
    resp = pfl->cfi_table[boff];
    if (pfl->device_width != pfl->max_device_width) {
        /* The only case currently supported is x8 mode for a
         * wider part.
         */
        if (pfl->device_width != 1 || pfl->bank_width > 4) {
            trace_pflash_unsupported_device_configuration(pfl->name,
                                    pfl->device_width, pfl->max_device_width);
            return 0;
        }
        /* CFI query data is repeated, rather than zero padded for
         * wide devices used in x8 mode.
         */
        for (i = 1; i < pfl->max_device_width; i++) {
            resp = deposit32(resp, 8 * i, 8, pfl->cfi_table[boff]);
        }
    }
    /* Replicate responses for each device in bank. */
    if (pfl->device_width < pfl->bank_width) {
        for (i = pfl->device_width;
             i < pfl->bank_width; i += pfl->device_width) {
            resp = deposit32(resp, 8 * i, 8 * pfl->device_width, resp);
        }
    }

    return resp;
}



/* Perform a device id query based on the bank width of the flash. */
static uint32_t pflash_devid_query(PFlashCFI01 *pfl, hwaddr offset)
{
    int i;
    uint32_t resp;
    hwaddr boff;

    /*
     * Adjust incoming offset to match expected device-width
     * addressing. Device ID read addresses are always specified in
     * terms of the maximum supported width of the device.  This means
     * that x8 devices and x8/x16 devices in x8 mode behave
     * differently. For devices that are not used at their max width,
     * we will be provided with addresses that use higher address bits
     * than expected (based on the max width), so we will shift them
     * lower so that they will match the addresses used when
     * device_width==max_device_width.
     */
    boff = offset >> (ctz32(pfl->bank_width) +
                      ctz32(pfl->max_device_width) - ctz32(pfl->device_width));

    /*
     * Mask off upper bits which may be used in to query block
     * or sector lock status at other addresses.
     * Offsets 2/3 are block lock status, emulated for the J3 only.
     */
    if (pflash_strata_block_status(pfl, offset, &resp)) {
        return resp;
    }
    switch (boff & 0xFF) {
    case 0:
        resp = pfl->ident0;
        trace_pflash_manufacturer_id(pfl->name, resp);
        break;
    case 1:
        resp = pfl->ident1;
        trace_pflash_device_id(pfl->name, resp);
        break;
    default:
        trace_pflash_device_info(pfl->name, offset);
        return 0;
    }
    /* Replicate responses for each device in bank. */
    if (pfl->device_width < pfl->bank_width) {
        for (i = pfl->device_width;
              i < pfl->bank_width; i += pfl->device_width) {
            resp = deposit32(resp, 8 * i, 8 * pfl->device_width, resp);
        }
    }

    return resp;
}

static uint32_t pflash_data_read(PFlashCFI01 *pfl, hwaddr offset,
                                 int width, int be)
{
    uint8_t *p;
    uint32_t ret;

    p = pfl->storage;
    if (be) {
        ret = ldn_be_p(p + offset, width);
    } else {
        ret = ldn_le_p(p + offset, width);
    }
    trace_pflash_data_read(pfl->name, offset, width, ret);
    return ret;
}

/* 82802-style block locking (datasheet 290658 §4.9); see PFLASH_BLOCK_LOCK. */
#define PFLASH_LOCK_WRITE   0x01
#define PFLASH_LOCK_DOWN    0x02
#define PFLASH_LOCK_READ    0x04
#define PFLASH_LOCK_REG_OFF 0x02    /* register offset within the block */
/*
 * The other registers of each 1 MiB part, by their offset in it (Table 5;
 * 4.9.3.2 prints 016Fh for the data status register).
 */
#define FWH_PART_SIZE       0x100000
#define FWH_RNG_HW_STATUS   0xc015f
#define FWH_RNG_DATA_STATUS 0xc0160
#define FWH_RNG_DATA        0xc0161
#define FWH_RNG_PRESENT     0x40
#define FWH_RNG_ENABLED     0x01

static uint8_t *pflash_lock_reg(PFlashCFI01 *pfl, hwaddr offset)
{
    hwaddr block = offset / pfl->sector_len;

    if (pfl->block_lock == NULL || block >= pfl->nb_blocs) {
        return NULL;
    }
    return &pfl->block_lock[block];
}

/* With VPEN low nothing alters the J3; SR.3 tells why (11.1, 12.1, 13.2). */
static bool pflash_vpen_low(PFlashCFI01 *pfl, uint8_t err)
{
    if (!pflash_is_strata(pfl) || pfl->vpen) {
        return false;
    }
    trace_pflash_write(pfl->name, "blocked: VPEN is low");
    pfl->status |= 0x08 | err;
    return true;
}

/*
 * An erase or program aimed at a write-locked block is abandoned and reports
 * Device Protect (SR.1) together with the erase or program error bit, which
 * is how the part tells firmware to unlock the block first.
 */
static bool pflash_write_locked(PFlashCFI01 *pfl, hwaddr offset, uint8_t err)
{
    uint8_t *reg = pflash_lock_reg(pfl, offset);

    if (pflash_vpen_low(pfl, err)) {
        return true;
    }
    if (reg == NULL || !(*reg & PFLASH_LOCK_WRITE)) {
        return false;
    }
    trace_pflash_write(pfl->name, "blocked: block is write-locked");
    pfl->status |= 0x02 | err;
    return true;
}

static bool pflash_read_locked(PFlashCFI01 *pfl, hwaddr offset)
{
    uint8_t *reg = pflash_lock_reg(pfl, offset);

    return reg != NULL && (*reg & PFLASH_LOCK_READ);
}

static void pflash_set_direct(PFlashCFI01 *pfl)
{
    memory_region_rom_device_set_romd(&pfl->mem, true);
    if (pfl->changed_end != 0) {
        memory_region_flush_rom_device(&pfl->mem, pfl->changed_start,
                                       pfl->changed_end - pfl->changed_start);
        pfl->changed_end = 0;
    }
}

/* The array is read directly, unless a block of it is read-locked. */
static void pflash_set_read_array(PFlashCFI01 *pfl)
{
    bool direct = true;
    uint32_t i;

    for (i = 0; pfl->block_lock != NULL && i < pfl->nb_blocs; i++) {
        direct &= !(pfl->block_lock[i] & PFLASH_LOCK_READ);
    }
    if (direct) {
        pflash_set_direct(pfl);
    } else {
        memory_region_rom_device_set_romd(&pfl->mem, false);
    }
}

/* Lock-Down can be set but never cleared, only by reset. */
static void pflash_lock_write(PFlashCFI01 *pfl, uint8_t *reg, uint8_t value)
{
    if (!(*reg & PFLASH_LOCK_DOWN)) {
        *reg = value & (PFLASH_LOCK_WRITE | PFLASH_LOCK_DOWN |
                        PFLASH_LOCK_READ);
        trace_pflash_write(pfl->name, "block lock register written");
    }
}

static uint32_t pflash_read(PFlashCFI01 *pfl, hwaddr offset,
                            int width, int be)
{
    hwaddr boff;
    uint32_t ret;

    ret = -1;
    switch (pfl->cmd) {
    default:
        /* This should never happen : reset state & treat it as a read */
        trace_pflash_read_unknown_state(pfl->name, pfl->cmd);
        pfl->wcycle = 0;
        /*
         * The command 0x00 is not assigned by the CFI open standard,
         * but QEMU historically uses it for the READ_ARRAY command (0xff).
         */
        pfl->cmd = 0x00;
        /* fall through to read code */
    case 0x00: /* This model reset value for READ_ARRAY (not CFI compliant) */
        /* Flash area read; a read-locked block reads 00h (4.9.1.2). */
        ret = pflash_read_locked(pfl, offset) ? 0 :
              pflash_data_read(pfl, offset, width, be);
        break;
    case 0x10: /* Single byte program */
    case 0x20: /* Block erase */
    case 0x28: /* Block erase */
    case 0x40: /* single byte program */
    case 0x50: /* Clear status register */
    case 0x60: /* Block /un)lock */
    case 0x70: /* Status Register */
    case 0xe8: /* Write block */
        /*
         * Status register read.  Return status from each device in
         * bank.
         */
        ret = pfl->status;
        if (pfl->device_width && width > pfl->device_width) {
            int shift = pfl->device_width * 8;
            while (shift + pfl->device_width * 8 <= width * 8) {
                ret |= pfl->status << shift;
                shift += pfl->device_width * 8;
            }
        } else if (!pfl->device_width && width > 2) {
            /*
             * Handle 32 bit flash cases where device width is not
             * set. (Existing behavior before device width added.)
             */
            ret |= pfl->status << 16;
        }
        trace_pflash_read_status(pfl->name, ret);
        break;
    case 0x90:
        if (!pfl->device_width) {
            /* Preserve old behavior if device width not specified */
            boff = offset & 0xFF;
            if (pfl->bank_width == 2) {
                boff = boff >> 1;
            } else if (pfl->bank_width == 4) {
                boff = boff >> 2;
            }

            switch (boff) {
            case 0:
                ret = pfl->ident0 << 8 | pfl->ident1;
                trace_pflash_manufacturer_id(pfl->name, ret);
                break;
            case 1:
                ret = pfl->ident2 << 8 | pfl->ident3;
                trace_pflash_device_id(pfl->name, ret);
                break;
            default:
                trace_pflash_device_info(pfl->name, boff);
                ret = 0;
                break;
            }
        } else {
            /*
             * If we have a read larger than the bank_width, combine multiple
             * manufacturer/device ID queries into a single response.
             */
            int i;
            for (i = 0; i < width; i += pfl->bank_width) {
                ret = deposit32(ret, i * 8, pfl->bank_width * 8,
                                pflash_devid_query(pfl,
                                                 offset + i * pfl->bank_width));
            }
        }
        break;
    case 0x91: {
        uint8_t *reg = pflash_lock_reg(pfl, offset);

        ret = (reg != NULL &&
               (offset & (pfl->sector_len - 1)) == PFLASH_LOCK_REG_OFF)
              ? *reg : 0;
        break;
    }
    case 0x98: /* Query mode */
        if (!pfl->device_width) {
            /* Preserve old behavior if device width not specified */
            boff = offset & 0xFF;
            if (pfl->bank_width == 2) {
                boff = boff >> 1;
            } else if (pfl->bank_width == 4) {
                boff = boff >> 2;
            }

            if (boff < sizeof(pfl->cfi_table)) {
                ret = pfl->cfi_table[boff];
            } else {
                ret = 0;
            }
        } else {
            /*
             * If we have a read larger than the bank_width, combine multiple
             * CFI queries into a single response.
             */
            int i;
            for (i = 0; i < width; i += pfl->bank_width) {
                ret = deposit32(ret, i * 8, pfl->bank_width * 8,
                                pflash_cfi_query(pfl,
                                                 offset + i * pfl->bank_width));
            }
        }

        break;
    }
    trace_pflash_io_read(pfl->name, offset, width, ret, pfl->cmd, pfl->wcycle);

    return ret;
}

/* write the changed flash content to disk */
static void pflash_flush(PFlashCFI01 *pfl)
{
    uint64_t offset, offset_end;
    int ret;

    if (pfl->blk == NULL || pfl->dirty_end == 0) {
        return;
    }
    /* widen to sector boundaries */
    offset = QEMU_ALIGN_DOWN(pfl->dirty_start, BDRV_SECTOR_SIZE);
    offset_end = QEMU_ALIGN_UP(pfl->dirty_end, BDRV_SECTOR_SIZE);
    pfl->dirty_start = 0;
    pfl->dirty_end = 0;
    ret = blk_pwrite(pfl->blk, offset, offset_end - offset,
                     pfl->storage + offset, 0);
    if (ret < 0) {
        /* TODO set error bit in status */
        error_report("Could not update PFLASH: %s", strerror(-ret));
    }
}

static void pflash_flush_timer_cb(void *opaque)
{
    pflash_flush(opaque);
}

static void pflash_flush_vm_state_cb(void *opaque, bool running,
                                     RunState state)
{
    if (!running) {
        pflash_flush(opaque);
    }
}

/* record a change of the array */
static void pflash_update(PFlashCFI01 *pfl, int offset,
                          int size)
{
    uint64_t end = (uint64_t)offset + size;

    if (size <= 0) {
        return;
    }
    pfl->changed_start = pfl->changed_end == 0 ? (uint64_t)offset :
                         MIN(pfl->changed_start, (uint64_t)offset);
    pfl->changed_end = MAX(pfl->changed_end, end);
    if (pfl->blk == NULL) {
        return;
    }
    if (pfl->dirty_end == 0) {
        pfl->dirty_start = offset;
        pfl->dirty_end = end;
    } else {
        pfl->dirty_start = MIN(pfl->dirty_start, (uint64_t)offset);
        pfl->dirty_end = MAX(pfl->dirty_end, end);
    }
    if (pfl->flush_timer != NULL) {
        timer_mod(pfl->flush_timer,
                  qemu_clock_get_ms(QEMU_CLOCK_REALTIME) +
                  pfl->flush_delay_ms);
    } else {
        pflash_flush(pfl);
    }
}

/* copy current flash content to block update buffer */
static void pflash_blk_write_start(PFlashCFI01 *pfl, hwaddr offset)
{
    hwaddr mask = ~(pfl->writeblock_size - 1);

    trace_pflash_write_block_start(pfl->name, pfl->counter);
    pfl->blk_offset = offset & mask;
    if (pflash_is_strata(pfl)) {
        /* The buffer's 32 bytes start at any address (11.2). */
        pfl->blk_offset = MIN(offset & ~(hwaddr)31,
                              pfl->sector_len * pfl->nb_blocs -
                              pfl->writeblock_size);
    }
    memcpy(pfl->blk_bytes, pfl->storage + pfl->blk_offset,
           pfl->writeblock_size);
}

/* commit block update buffer changes */
static void pflash_blk_write_flush(PFlashCFI01 *pfl)
{
    g_assert(pfl->blk_offset != -1);
    trace_pflash_write_block_flush(pfl->name);
    memcpy(pfl->storage + pfl->blk_offset, pfl->blk_bytes,
           pfl->writeblock_size);
    pflash_update(pfl, pfl->blk_offset, pfl->writeblock_size);
    pfl->blk_offset = -1;
}

/* discard block update buffer changes */
static void pflash_blk_write_abort(PFlashCFI01 *pfl)
{
    trace_pflash_write_block_abort(pfl->name);
    pfl->blk_offset = -1;
}

static inline void pflash_data_write(PFlashCFI01 *pfl, hwaddr offset,
                                     uint32_t value, int width, int be)
{
    uint8_t *p;

    if (pfl->blk_offset != -1) {
        /* block write: redirect writes to block update buffer */
        if (pflash_is_strata(pfl) &&
            (offset ^ pfl->blk_offset) >= pfl->sector_len) {
            pfl->status |= 0x30; /* past the end of the block (11.2) */
            return;
        }
        if ((offset < pfl->blk_offset) ||
            (offset + width > pfl->blk_offset + pfl->writeblock_size)) {
            pfl->status |= 0x10; /* Programming error */
            return;
        }
        trace_pflash_data_write_block(pfl->name, offset, width, value,
                                      pfl->counter);
        p = pfl->blk_bytes + (offset - pfl->blk_offset);
    } else {
        /* write directly to storage */
        trace_pflash_data_write(pfl->name, offset, width, value);
        p = pfl->storage + offset;
    }

    /*
     * Programming can only clear bits: a cell holds a 1 after erase and a
     * program pulse moves it to 0, never back (82802AB/AC datasheet 4.4, and
     * every flash part this model stands for).  Firmware that keeps state
     * machines in flash relies on it -- the SDV firmware advances a marker
     * byte through 3F, 2F, 23, F5, F1 and expects to read back 21; a model
     * that overwrote would leave F1, an invalid state that stops the next
     * boot at QuickBoot.
     */
    if (be) {
        stn_be_p(p, width, ldn_be_p(p, width) & value);
    } else {
        stn_le_p(p, width, ldn_le_p(p, width) & value);
    }
}

static void pflash_write(PFlashCFI01 *pfl, hwaddr offset,
                         uint32_t value, int width, int be)
{
    uint8_t cmd;

    if (!pfl->write_enable) {
        return;
    }
    cmd = value;

    trace_pflash_io_write(pfl->name, offset, width, value, pfl->wcycle);
    if (!pfl->wcycle) {
        /* Set the device in I/O access mode */
        memory_region_rom_device_set_romd(&pfl->mem, false);
    }

    switch (pfl->wcycle) {
    case 0:
        /* read mode */
        switch (cmd) {
        case 0x00: /* This model reset value for READ_ARRAY (not CFI) */
            goto mode_read_array;
        case 0x10: /* Single Byte Program */
        case 0x40: /* Single Byte Program */
            trace_pflash_write(pfl->name, "single byte program (0)");
            break;
        case 0x20: /* Block erase */
            trace_pflash_write(pfl->name, "block erase (0)");
            pfl->status |= 0x80; /* Ready! */
            break;
        case 0x50: /* Clear status bits */
            trace_pflash_write(pfl->name, "clear status bits");
            /*
             * Clear Status Register clears only the error bits SR.5/4/3/1
             * (program/erase/sequence/protect errors); the WSM-ready bit
             * SR.7 reflects the state machine and stays set while idle.
             * Wiping the whole register would report "not ready" to a guest
             * that probes the part by issuing Clear-Status then Read-Status
             * (e.g. IA-64 SDV firmware), which then treats the flash as dead.
             */
            pfl->status &= ~0x3a;
            goto mode_read_array;
        case 0x60: /* Block (un)lock */
            trace_pflash_write(pfl->name, "block unlock");
            break;
        case 0x91: /* Block lock register access */
            if (!(pfl->features & (1 << PFLASH_BLOCK_LOCK))) {
                goto error_flash;
            }
            /*
             * Directs the access that follows to the addressed block's lock
             * register rather than to the array, which is how firmware
             * reaches the registers that the datasheet maps into the FWH's
             * own register space (pfl->regs).
             */
            trace_pflash_write(pfl->name, "block lock register access");
            pfl->cmd = cmd;
            pfl->wcycle++;
            return;
        case 0x70: /* Status Register */
            trace_pflash_write(pfl->name, "read status register");
            pfl->cmd = cmd;
            return;
        case 0x90: /* Read Device ID */
            trace_pflash_write(pfl->name, "read device information");
            pfl->cmd = cmd;
            return;
        case 0x98: /* CFI query */
            trace_pflash_write(pfl->name, "CFI query");
            pfl->cmd = cmd;
            return;
        case 0xb0: /* Suspend */
        case 0xd0: /* Resume */
            if (!pflash_is_strata(pfl)) {
                goto error_flash;
            }
            /* Nothing is in progress; the part gives its status (Table 14). */
            pfl->cmd = 0x70;
            return;
        case 0xc0: /* Protection program */
            if (!pflash_is_strata(pfl)) {
                goto error_flash;
            }
            break;
        case 0xe8: /* Write to buffer */
            trace_pflash_write(pfl->name, "write to buffer");
            pfl->status |= 0x80; /* Ready! */
            break;
        case 0xf0: /* Probe for AMD flash */
            trace_pflash_write(pfl->name, "probe for AMD flash");
            goto mode_read_array;
        case 0xff: /* Read Array */
            trace_pflash_write(pfl->name, "read array mode");
            goto mode_read_array;
        default:
            goto error_flash;
        }
        pfl->wcycle++;
        pfl->cmd = cmd;
        break;
    case 1:
        switch (pfl->cmd) {
        case 0x10: /* Single Byte Program */
        case 0x40: /* Single Byte Program */
            trace_pflash_write(pfl->name, "single byte program (1)");
            if (pflash_write_locked(pfl, offset, 0x10)) {
                /* Aborted: the array is untouched. */
            } else if (!pfl->ro) {
                pflash_data_write(pfl, offset, value, width, be);
                pflash_update(pfl, offset, width);
            } else {
                pfl->status |= 0x10; /* Programming error */
            }
            pfl->status |= 0x80; /* Ready! */
            pfl->wcycle = 0;
        break;
        case 0x20: /* Block erase */
            offset &= ~(pfl->sector_len - 1);
            if (cmd != 0xd0) {
                /*
                 * "If both SR.5 and SR.4 are 1s after a block erase attempt,
                 * an improper command sequence was entered" (82802AB/AC data
                 * sheet, Table 3).
                 */
                trace_pflash_write(pfl->name, "block erase not confirmed");
                pfl->status |= 0x30;
            } else if (pflash_write_locked(pfl, offset, 0x20)) {
                /* Aborted: the array is untouched. */
            } else if (!pfl->ro) {
                trace_pflash_write_block_erase(pfl->name, offset,
                                               pfl->sector_len);
                memset((uint8_t *)pfl->storage + offset, 0xff,
                       pfl->sector_len);
                pflash_update(pfl, offset, pfl->sector_len);
            } else {
                pfl->status |= 0x20; /* Block erase error */
            }
            pfl->wcycle = 0;
            pfl->status |= 0x80;
            break;
        case 0xe8:
            /*
             * Mask writeblock size based on device width, or bank width if
             * device width not specified.
             */
            /* FIXME check @offset, @width */
            if (pfl->device_width) {
                value = extract32(value, 0, pfl->device_width * 8);
            } else {
                value = extract32(value, 0, pfl->bank_width * 8);
            }
            if (pflash_is_strata(pfl) && value > 15) {
                /* The count is 0 to 15 words (Table 14, note 10). */
                pfl->status |= 0x30;
                pfl->wcycle = 0;
                break;
            }
            pfl->counter = value;
            pfl->wcycle++;
            break;
        case 0x91: { /* Block lock register write */
            uint8_t *reg = pflash_lock_reg(pfl, offset);

            if (reg != NULL && (offset & (pfl->sector_len - 1)) ==
                PFLASH_LOCK_REG_OFF) {
                pflash_lock_write(pfl, reg, value);
            }
            goto mode_read_array;
        }
        case 0x60:
            if (pflash_is_strata(pfl)) {
                switch (cmd) {
                case 0x01: /* Set the block's lock bit */
                    if (!pflash_vpen_low(pfl, 0x10)) {
                        *pflash_lock_reg(pfl, offset) = PFLASH_LOCK_WRITE;
                    }
                    break;
                case 0xd0: /* Clear all the lock bits */
                    if (!pflash_vpen_low(pfl, 0x20)) {
                        memset(pfl->block_lock, 0, pfl->nb_blocs);
                    }
                    break;
                case 0x04: /* Set the enhanced configuration register */
                    goto mode_read_array;
                default: /* 03h too: a J3C has no read configuration (14.1) */
                    pfl->status |= 0x30;
                    break;
                }
                pfl->wcycle = 0;
                pfl->status |= 0x80;
            } else if (cmd == 0xd0) {
                pfl->wcycle = 0;
                pfl->status |= 0x80;
            } else if (cmd == 0x01) {
                pfl->wcycle = 0;
                pfl->status |= 0x80;
            } else if (cmd == 0xff) { /* Read Array */
                goto mode_read_array;
            } else {
                trace_pflash_write(pfl->name, "unknown (un)locking command");
                goto mode_read_array;
            }
            break;
        case 0xc0:
            qemu_log_mask(LOG_UNIMP, "%s: protection register program (offset "
                          HWADDR_FMT_plx ")\n", __func__, offset);
            pfl->status |= 0x90;
            pfl->wcycle = 0;
            break;
        default:
            goto error_flash;
        }
        break;
    case 2:
        switch (pfl->cmd) {
        case 0xe8: /* Block write */
            /* FIXME check @offset, @width */
            if (pfl->blk_offset == -1) {
                pflash_blk_write_start(pfl, offset);
            }
            if (!pfl->ro && (pfl->blk_offset != -1)) {
                pflash_data_write(pfl, offset, value, width, be);
            } else {
                pfl->status |= 0x10; /* Programming error */
            }

            pfl->status |= 0x80;

            if (!pfl->counter) {
                trace_pflash_write(pfl->name, "block write finished");
                pfl->wcycle++;
                break;
            }

            pfl->counter--;
            break;
        default:
            goto error_flash;
        }
        break;
    case 3: /* Confirm mode */
        switch (pfl->cmd) {
        case 0xe8: /* Block write */
            if (pflash_is_strata(pfl)) {
                if (cmd != 0xd0) {
                    pfl->status |= 0x30;
                }
                /* No buffer is written while SR.4 or SR.5 is set (11.2). */
                if ((pfl->status & 0x30) ||
                    pflash_write_locked(pfl, pfl->blk_offset, 0x10)) {
                    pflash_blk_write_abort(pfl);
                } else {
                    pflash_blk_write_flush(pfl);
                }
                pfl->wcycle = 0;
                pfl->status |= 0x80;
            } else if (cmd == 0xd0 && !(pfl->status & 0x10) &&
                !pflash_write_locked(pfl, pfl->blk_offset, 0x10)) {
                pflash_blk_write_flush(pfl);
                pfl->wcycle = 0;
                pfl->status |= 0x80;
            } else {
                pflash_blk_write_abort(pfl);
                goto mode_read_array;
            }
            break;
        default:
            pflash_blk_write_abort(pfl);
            goto error_flash;
        }
        break;
    default:
        /* Should never happen */
        trace_pflash_write(pfl->name, "invalid write state");
        goto mode_read_array;
    }
    return;

 error_flash:
    qemu_log_mask(LOG_UNIMP, "%s: Unimplemented flash cmd sequence "
                  "(offset " HWADDR_FMT_plx ", wcycle 0x%x cmd 0x%x value 0x%x)"
                  "\n", __func__, offset, pfl->wcycle, pfl->cmd, value);

 mode_read_array:
    trace_pflash_mode_read_array(pfl->name);
    pflash_set_read_array(pfl);
    /* A program or erase sequence ends here: bring the host file up to date. */
    pflash_flush(pfl);
    pfl->wcycle = 0;
    pfl->cmd = 0x00; /* This model reset value for READ_ARRAY (not CFI) */
}


static MemTxResult pflash_mem_read_with_attrs(void *opaque, hwaddr addr, uint64_t *value,
                                              unsigned len, MemTxAttrs attrs)
{
    PFlashCFI01 *pfl = opaque;
    bool be = !!(pfl->features & (1 << PFLASH_BE));

    if ((pfl->features & (1 << PFLASH_SECURE)) && !attrs.secure) {
        *value = pflash_data_read(opaque, addr, len, be);
    } else {
        *value = pflash_read(opaque, addr, len, be);
    }
    return MEMTX_OK;
}

static MemTxResult pflash_mem_write_with_attrs(void *opaque, hwaddr addr, uint64_t value,
                                               unsigned len, MemTxAttrs attrs)
{
    PFlashCFI01 *pfl = opaque;
    bool be = !!(pfl->features & (1 << PFLASH_BE));

    if ((pfl->features & (1 << PFLASH_SECURE)) && !attrs.secure) {
        return MEMTX_ERROR;
    } else {
        pflash_write(opaque, addr, value, len, be);
        return MEMTX_OK;
    }
}

static const MemoryRegionOps pflash_cfi01_ops = {
    .read_with_attrs = pflash_mem_read_with_attrs,
    .write_with_attrs = pflash_mem_write_with_attrs,
    .endianness = DEVICE_NATIVE_ENDIAN,
};

/* In x16 mode the part drives a word; a byte read takes its half. */
static MemTxResult pflash_strata_read(void *opaque, hwaddr addr,
                                      uint64_t *value, unsigned len,
                                      MemTxAttrs attrs)
{
    MemTxResult result = pflash_mem_read_with_attrs(opaque, addr & ~1ULL,
                                                    value, 2, attrs);

    *value = extract64(*value, (addr & 1) * 8, len * 8);
    return result;
}

/* The bus bridge splits a wide access into the part's 16-bit cycles. */
static const MemoryRegionOps pflash_strata_ops = {
    .read_with_attrs = pflash_strata_read,
    .write_with_attrs = pflash_mem_write_with_attrs,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = { .min_access_size = 1, .max_access_size = 2 },
};

static uint64_t pflash_regs_read(void *opaque, hwaddr addr, unsigned size)
{
    PFlashCFI01 *pfl = opaque;
    uint8_t value = 0;

    if ((addr & (pfl->sector_len - 1)) == PFLASH_LOCK_REG_OFF) {
        return *pflash_lock_reg(pfl, addr);
    }
    /* The general-purpose inputs, not listed here, read as low. */
    switch (addr & (FWH_PART_SIZE - 1)) {
    case FWH_RNG_HW_STATUS:
        return FWH_RNG_PRESENT | pfl->rng_enabled;
    case FWH_RNG_DATA_STATUS:
        return pfl->rng_enabled;
    case FWH_RNG_DATA:
        if (pfl->rng_enabled) {
            qemu_guest_getrandom_nofail(&value, sizeof(value));
        }
        return value;
    default:
        return 0;
    }
}

static void pflash_regs_write(void *opaque, hwaddr addr, uint64_t value,
                              unsigned size)
{
    PFlashCFI01 *pfl = opaque;

    if ((addr & (pfl->sector_len - 1)) == PFLASH_LOCK_REG_OFF) {
        pflash_lock_write(pfl, pflash_lock_reg(pfl, addr), value);
        if (pfl->wcycle == 0 && pfl->cmd == 0) {
            pflash_set_read_array(pfl);
        }
    } else if ((addr & (FWH_PART_SIZE - 1)) == FWH_RNG_HW_STATUS) {
        pfl->rng_enabled = value & FWH_RNG_ENABLED;
    }
}

static const MemoryRegionOps pflash_regs_ops = {
    .read = pflash_regs_read,
    .write = pflash_regs_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
    .impl = { .min_access_size = 1, .max_access_size = 1 },
};

static void pflash_set_write_enable(void *opaque, int n, int level)
{
    PFlashCFI01 *pfl = opaque;

    pfl->write_enable = level;
}

static void pflash_set_vpen(void *opaque, int n, int level)
{
    PFlashCFI01 *pfl = opaque;

    pfl->vpen = level;
}

/*
 * Where the J3 differs from the generic table (data sheet Tables 28 to 32).
 * The code printed for 36h, 0Ah, lacks bits 2, 6 and 7 of the features that
 * the same row lists.
 */
static void pflash_strata_fill_cfi_table(PFlashCFI01 *pfl)
{
    static const uint8_t table[][2] = {
        { 0x1b, 0x27 }, { 0x1c, 0x36 }, { 0x1f, 0x08 }, { 0x20, 0x08 },
        { 0x2a, 0x05 }, { 0x35, 0x31 }, { 0x36, 0xce }, { 0x3a, 0x01 },
        { 0x3b, 0x01 }, { 0x3d, 0x33 }, { 0x40, 0x80 }, { 0x42, 0x03 },
        { 0x43, 0x03 }, { 0x44, 0x03 },
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(table); i++) {
        pfl->cfi_table[table[i][0]] = table[i][1];
    }
    /* A window that holds 32 bytes from any start address. */
    pfl->writeblock_size = 64;
}

static void pflash_cfi01_fill_cfi_table(PFlashCFI01 *pfl)
{
    uint64_t blocks_per_device, sector_len_per_device, device_len;
    int num_devices;

    /*
     * These are only used to expose the parameters of each device
     * in the cfi_table[].
     */
    num_devices = pfl->device_width ? (pfl->bank_width / pfl->device_width) : 1;
    blocks_per_device = pfl->nb_blocs;
    sector_len_per_device = pfl->sector_len / num_devices;
    device_len = sector_len_per_device * blocks_per_device;

    /* Hardcoded CFI table */
    /* Standard "QRY" string */
    pfl->cfi_table[0x10] = 'Q';
    pfl->cfi_table[0x11] = 'R';
    pfl->cfi_table[0x12] = 'Y';
    /* Command set (Intel) */
    pfl->cfi_table[0x13] = 0x01;
    pfl->cfi_table[0x14] = 0x00;
    /* Primary extended table address (none) */
    pfl->cfi_table[0x15] = 0x31;
    pfl->cfi_table[0x16] = 0x00;
    /* Alternate command set (none) */
    pfl->cfi_table[0x17] = 0x00;
    pfl->cfi_table[0x18] = 0x00;
    /* Alternate extended table (none) */
    pfl->cfi_table[0x19] = 0x00;
    pfl->cfi_table[0x1A] = 0x00;
    /* Vcc min */
    pfl->cfi_table[0x1B] = 0x45;
    /* Vcc max */
    pfl->cfi_table[0x1C] = 0x55;
    /* Vpp min (no Vpp pin) */
    pfl->cfi_table[0x1D] = 0x00;
    /* Vpp max (no Vpp pin) */
    pfl->cfi_table[0x1E] = 0x00;
    /* Reserved */
    pfl->cfi_table[0x1F] = 0x07;
    /* Timeout for min size buffer write */
    pfl->cfi_table[0x20] = 0x07;
    /* Typical timeout for block erase */
    pfl->cfi_table[0x21] = 0x0a;
    /* Typical timeout for full chip erase (4096 ms) */
    pfl->cfi_table[0x22] = 0x00;
    /* Reserved */
    pfl->cfi_table[0x23] = 0x04;
    /* Max timeout for buffer write */
    pfl->cfi_table[0x24] = 0x04;
    /* Max timeout for block erase */
    pfl->cfi_table[0x25] = 0x04;
    /* Max timeout for chip erase */
    pfl->cfi_table[0x26] = 0x00;
    /* Device size */
    pfl->cfi_table[0x27] = ctz32(device_len); /* + 1; */
    /* Flash device interface (8 & 16 bits) */
    pfl->cfi_table[0x28] = 0x02;
    pfl->cfi_table[0x29] = 0x00;
    /* Max number of bytes in multi-bytes write */
    if (pfl->bank_width == 1) {
        pfl->cfi_table[0x2A] = 0x08;
    } else {
        pfl->cfi_table[0x2A] = 0x0B;
    }
    pfl->writeblock_size = 1 << pfl->cfi_table[0x2A];
    if (num_devices > 1) {
        pfl->writeblock_size *= num_devices;
    }

    pfl->cfi_table[0x2B] = 0x00;
    /* Number of erase block regions (uniform) */
    pfl->cfi_table[0x2C] = 0x01;
    /* Erase block region 1 */
    pfl->cfi_table[0x2D] = blocks_per_device - 1;
    pfl->cfi_table[0x2E] = (blocks_per_device - 1) >> 8;
    pfl->cfi_table[0x2F] = sector_len_per_device >> 8;
    pfl->cfi_table[0x30] = sector_len_per_device >> 16;

    /* Extended */
    pfl->cfi_table[0x31] = 'P';
    pfl->cfi_table[0x32] = 'R';
    pfl->cfi_table[0x33] = 'I';

    pfl->cfi_table[0x34] = '1';
    pfl->cfi_table[0x35] = '0';

    pfl->cfi_table[0x36] = 0x00;
    pfl->cfi_table[0x37] = 0x00;
    pfl->cfi_table[0x38] = 0x00;
    pfl->cfi_table[0x39] = 0x00;

    pfl->cfi_table[0x3a] = 0x00;

    pfl->cfi_table[0x3b] = 0x00;
    pfl->cfi_table[0x3c] = 0x00;

    pfl->cfi_table[0x3f] = 0x01; /* Number of protection fields */
}

static void pflash_cfi01_realize(DeviceState *dev, Error **errp)
{
    ERRP_GUARD();
    PFlashCFI01 *pfl = PFLASH_CFI01(dev);
    uint64_t total_len;
    int ret;

    if (pfl->sector_len == 0) {
        error_setg(errp, "attribute \"sector-length\" not specified or zero.");
        return;
    }
    if (pfl->nb_blocs == 0) {
        error_setg(errp, "attribute \"num-blocks\" not specified or zero.");
        return;
    }
    if (pfl->name == NULL) {
        error_setg(errp, "attribute \"name\" not specified.");
        return;
    }
    if (pflash_is_strata(pfl) &&
        (pfl->bank_width != 2 || pfl->device_width != 2 ||
         (pfl->features & (1 << PFLASH_BE | 1 << PFLASH_BLOCK_LOCK)))) {
        error_setg(errp, "attribute \"strataflash\" needs one little-endian "
                   "16-bit device without \"block-locking\".");
        return;
    }

    total_len = pfl->sector_len * pfl->nb_blocs;

    memory_region_init_rom_device(
        &pfl->mem, OBJECT(dev),
        pflash_is_strata(pfl) ? &pflash_strata_ops : &pflash_cfi01_ops,
        pfl,
        pfl->name, total_len, errp);
    if (*errp) {
        return;
    }

    pfl->storage = memory_region_get_ram_ptr(&pfl->mem);
    if (pfl->features & (1 << PFLASH_BLOCK_LOCK)) {
        pfl->block_lock = g_malloc(pfl->nb_blocs);
        memory_region_init_io(&pfl->regs, OBJECT(dev), &pflash_regs_ops, pfl,
                              "pflash-registers", total_len);
    } else if (pflash_is_strata(pfl)) {
        pfl->block_lock = g_malloc0(pfl->nb_blocs);
    }
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &pfl->mem);
    if (pfl->features & (1 << PFLASH_BLOCK_LOCK)) {
        sysbus_init_mmio(SYS_BUS_DEVICE(dev), &pfl->regs);
    }
    pfl->write_enable = true;
    qdev_init_gpio_in_named(dev, pflash_set_write_enable,
                            PFLASH_CFI01_GPIO_WRITE_ENABLE, 1);
    pfl->vpen = true;
    qdev_init_gpio_in_named(dev, pflash_set_vpen, PFLASH_CFI01_GPIO_VPEN, 1);

    if (pfl->blk) {
        uint64_t perm;
        pfl->ro = !blk_supports_write_perm(pfl->blk);
        perm = BLK_PERM_CONSISTENT_READ | (pfl->ro ? 0 : BLK_PERM_WRITE);
        ret = blk_set_perm(pfl->blk, perm, BLK_PERM_ALL, errp);
        if (ret < 0) {
            return;
        }
    } else {
        pfl->ro = false;
    }

    if (pfl->blk) {
        if (!blk_check_size_and_read_all(pfl->blk, dev, pfl->storage,
                                         total_len, errp)) {
            vmstate_unregister_ram(&pfl->mem, DEVICE(pfl));
            return;
        }
    }

    /*
     * Default to devices being used at their maximum device width. This was
     * assumed before the device_width support was added.
     */
    if (!pfl->max_device_width) {
        pfl->max_device_width = pfl->device_width;
    }

    pfl->wcycle = 0;
    /*
     * The command 0x00 is not assigned by the CFI open standard,
     * but QEMU historically uses it for the READ_ARRAY command (0xff).
     */
    pfl->cmd = 0x00;
    pfl->status = 0x80; /* WSM ready */
    pflash_cfi01_fill_cfi_table(pfl);
    if (pflash_is_strata(pfl)) {
        pflash_strata_fill_cfi_table(pfl);
    }

    pfl->blk_bytes = g_malloc(pfl->writeblock_size);
    pfl->blk_offset = -1;

    if (pfl->blk && !pfl->ro && pfl->flush_delay_ms > 0) {
        pfl->flush_timer = timer_new_ms(QEMU_CLOCK_REALTIME,
                                        pflash_flush_timer_cb, pfl);
        pfl->flush_vmstate =
            qemu_add_vm_change_state_handler(pflash_flush_vm_state_cb, pfl);
    }
}

static void pflash_cfi01_system_reset(DeviceState *dev)
{
    PFlashCFI01 *pfl = PFLASH_CFI01(dev);

    trace_pflash_reset(pfl->name);
    if (pfl->features & (1 << PFLASH_BLOCK_LOCK)) {
        /* Every block comes out of reset write-locked (datasheet Table 5). */
        memset(pfl->block_lock, PFLASH_LOCK_WRITE, pfl->nb_blocs);
    }
    pfl->rng_enabled = 0;
    /*
     * The command 0x00 is not assigned by the CFI open standard,
     * but QEMU historically uses it for the READ_ARRAY command (0xff).
     */
    pfl->cmd = 0x00;
    pfl->wcycle = 0;
    pflash_set_direct(pfl);
    /*
     * The WSM ready timer occurs at most 150ns after system reset.
     * This model deliberately ignores this delay.
     */
    pfl->status = 0x80;

    pfl->blk_offset = -1;
}

static const Property pflash_cfi01_properties[] = {
    DEFINE_PROP_DRIVE("drive", PFlashCFI01, blk),
    DEFINE_PROP_UINT32("x-flush-delay-ms", PFlashCFI01, flush_delay_ms, 0),
    /* num-blocks is the number of blocks actually visible to the guest,
     * ie the total size of the device divided by the sector length.
     * If we're emulating flash devices wired in parallel the actual
     * number of blocks per individual device will differ.
     */
    DEFINE_PROP_UINT32("num-blocks", PFlashCFI01, nb_blocs, 0),
    DEFINE_PROP_UINT64("sector-length", PFlashCFI01, sector_len, 0),
    /* width here is the overall width of this QEMU device in bytes.
     * The QEMU device may be emulating a number of flash devices
     * wired up in parallel; the width of each individual flash
     * device should be specified via device-width. If the individual
     * devices have a maximum width which is greater than the width
     * they are being used for, this maximum width should be set via
     * max-device-width (which otherwise defaults to device-width).
     * So for instance a 32-bit wide QEMU flash device made from four
     * 16-bit flash devices used in 8-bit wide mode would be configured
     * with width = 4, device-width = 1, max-device-width = 2.
     *
     * If device-width is not specified we default to backwards
     * compatible behaviour which is a bad emulation of two
     * 16 bit devices making up a 32 bit wide QEMU device. This
     * is deprecated for new uses of this device.
     */
    DEFINE_PROP_UINT8("width", PFlashCFI01, bank_width, 0),
    DEFINE_PROP_UINT8("device-width", PFlashCFI01, device_width, 0),
    DEFINE_PROP_UINT8("max-device-width", PFlashCFI01, max_device_width, 0),
    DEFINE_PROP_BIT("big-endian", PFlashCFI01, features, PFLASH_BE, 0),
    DEFINE_PROP_BIT("secure", PFlashCFI01, features, PFLASH_SECURE, 0),
    DEFINE_PROP_UINT16("id0", PFlashCFI01, ident0, 0),
    DEFINE_PROP_UINT16("id1", PFlashCFI01, ident1, 0),
    DEFINE_PROP_UINT16("id2", PFlashCFI01, ident2, 0),
    DEFINE_PROP_UINT16("id3", PFlashCFI01, ident3, 0),
    DEFINE_PROP_STRING("name", PFlashCFI01, name),
    DEFINE_PROP_BIT("block-locking", PFlashCFI01, features, PFLASH_BLOCK_LOCK,
                    0),
    DEFINE_PROP_BIT("strataflash", PFlashCFI01, features, PFLASH_STRATA, 0),
};

static void pflash_cfi01_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, pflash_cfi01_system_reset);
    dc->realize = pflash_cfi01_realize;
    device_class_set_props(dc, pflash_cfi01_properties);
    dc->vmsd = &vmstate_pflash;
    set_bit(DEVICE_CATEGORY_STORAGE, dc->categories);
}

static const TypeInfo pflash_cfi01_types[] = {
    {
        .name           = TYPE_PFLASH_CFI01,
        .parent         = TYPE_SYS_BUS_DEVICE,
        .instance_size  = sizeof(PFlashCFI01),
        .class_init     = pflash_cfi01_class_init,
    },
};

DEFINE_TYPES(pflash_cfi01_types)

PFlashCFI01 *pflash_cfi01_register(hwaddr base,
                                   const char *name,
                                   hwaddr size,
                                   BlockBackend *blk,
                                   uint32_t sector_len,
                                   int bank_width,
                                   uint16_t id0, uint16_t id1,
                                   uint16_t id2, uint16_t id3,
                                   int be)
{
    DeviceState *dev = qdev_new(TYPE_PFLASH_CFI01);

    if (blk) {
        qdev_prop_set_drive(dev, "drive", blk);
    }
    assert(QEMU_IS_ALIGNED(size, sector_len));
    qdev_prop_set_uint32(dev, "num-blocks", size / sector_len);
    qdev_prop_set_uint64(dev, "sector-length", sector_len);
    qdev_prop_set_uint8(dev, "width", bank_width);
    qdev_prop_set_bit(dev, "big-endian", !!be);
    qdev_prop_set_uint16(dev, "id0", id0);
    qdev_prop_set_uint16(dev, "id1", id1);
    qdev_prop_set_uint16(dev, "id2", id2);
    qdev_prop_set_uint16(dev, "id3", id3);
    qdev_prop_set_string(dev, "name", name);
    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

    sysbus_mmio_map(SYS_BUS_DEVICE(dev), 0, base);
    return PFLASH_CFI01(dev);
}

BlockBackend *pflash_cfi01_get_blk(PFlashCFI01 *fl)
{
    return fl->blk;
}

MemoryRegion *pflash_cfi01_get_memory(PFlashCFI01 *fl)
{
    return &fl->mem;
}

/*
 * Handle -drive if=pflash for machines that use properties.
 * If @dinfo is null, do nothing.
 * Else if @fl's property "drive" is already set, fatal error.
 * Else set it to the BlockBackend with @dinfo.
 */
void pflash_cfi01_legacy_drive(PFlashCFI01 *fl, DriveInfo *dinfo)
{
    Location loc;

    if (!dinfo) {
        return;
    }

    loc_push_none(&loc);
    qemu_opts_loc_restore(dinfo->opts);
    if (fl->blk) {
        error_report("clashes with -machine");
        exit(1);
    }
    qdev_prop_set_drive_err(DEVICE(fl), "drive", blk_by_legacy_dinfo(dinfo),
                            &error_fatal);
    loc_pop(&loc);
}

static void postload_update_cb(void *opaque, bool running, RunState state)
{
    PFlashCFI01 *pfl = opaque;

    /* This is called after bdrv_activate_all.  */
    qemu_del_vm_change_state_handler(pfl->vmstate);
    pfl->vmstate = NULL;

    trace_pflash_postload_cb(pfl->name);
    pflash_update(pfl, 0, pfl->sector_len * pfl->nb_blocs);
    pflash_flush(pfl);
}

static int pflash_post_load(void *opaque, int version_id)
{
    PFlashCFI01 *pfl = opaque;
    uint64_t size = pfl->sector_len * pfl->nb_blocs;

    if (pfl->blk_offset != -1
        && (pfl->blk_offset >= size
            || size - pfl->blk_offset < pfl->writeblock_size)) {
        return -EINVAL;
    }

    /*
     * ROMD mode is not in the VMState; derive it from the migrated
     * cmd and wcycle.  Only (wcycle == 0, cmd == 0x00) is read-array.
     */
    if (pfl->wcycle == 0 && pfl->cmd == 0x00) {
        pflash_set_direct(pfl);
    } else {
        memory_region_rom_device_set_romd(&pfl->mem, false);
    }

    /* A second load before the VM resumes must not add a duplicate entry */
    if (!pfl->ro && !pfl->vmstate) {
        pfl->vmstate = qemu_add_vm_change_state_handler(postload_update_cb,
                                                        pfl);
    }
    if (pfl->block_lock != NULL) {
        if (pfl->wcycle == 0 && pfl->cmd == 0) {
            pflash_set_read_array(pfl);
        } else {
            memory_region_rom_device_set_romd(&pfl->mem, false);
        }
    }
    return 0;
}
