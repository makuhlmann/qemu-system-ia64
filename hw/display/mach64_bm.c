/*
 * QEMU ATI Mach64 "3D Rage" emulation - bus mastering
 *
 * Two kinds of transfers between system memory and the chip, each described
 * by a table of descriptors in system memory (RAGE XL RRG sec 6.2, RAGE PRO
 * PRG sec 8.10):
 *  - a system transfer copies between system memory and the frame buffer.  The
 *    write of BM_SYSTEM_TABLE starts it, an interrupt reports its end.
 *  - a GUI transfer takes the place of a draw, and mostly is a list of register
 *    writes in system memory, a "virtual FIFO".
 *
 * Both are complete when the register write that starts them returns.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "mach64_int.h"

typedef struct BMDesc {
    uint32_t frame, addr, command, reserved;
} BMDesc;

/* The entries of the largest circular table. */
#define BM_MAX_DESC             (128 * KiB / sizeof(BMDesc))
#define BM_MAX_BYTES            (4 * KiB)

static uint32_t *bm_reg(Mach64VGAState *s, unsigned reg)
{
    return &s->regs1[reg - MACH64_BLOCK1];
}

/* Load the descriptor at addr; BM_FRAME_BUF_OFFSET to BM_COMMAND show it. */
static bool bm_load(Mach64VGAState *s, uint32_t addr, BMDesc *d)
{
    if (pci_dma_read(&s->dev, addr, d, sizeof(*d)) != MEMTX_OK) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mach64: no bus master descriptor at %08x\n", addr);
        return false;
    }
    d->frame = le32_to_cpu(d->frame) & 0xffffff;
    d->addr = le32_to_cpu(d->addr);
    d->command = le32_to_cpu(d->command);
    *bm_reg(s, BM_FRAME_BUF_OFFSET) = d->frame;
    *bm_reg(s, BM_SYSTEM_MEM_ADDR) = d->addr;
    *bm_reg(s, BM_COMMAND) = d->command;
    return true;
}

static unsigned bm_bytes(const BMDesc *d)
{
    return MIN(d->command & BM_BYTE_COUNT, BM_MAX_BYTES);
}

/*
 * Copy between the frame buffer and system memory, or store the foreground
 * colour there.  Bits 1:0 of the source are also those of the destination
 * (PRG table 8-3).
 */
static bool bm_copy(Mach64VGAState *s, const BMDesc *d, unsigned op)
{
    unsigned n = bm_bytes(d);
    uint32_t frame = d->frame, addr = d->addr, buf[BM_MAX_BYTES / 4];
    MemTxResult res;

    if (op == BM_OP_FRGD_TO_SYSTEM) {
        for (int i = 0; i < ARRAY_SIZE(buf); i++) {
            buf[i] = cpu_to_le32(s->regs[DP_FRGD_CLR]);
        }
        res = pci_dma_write(&s->dev, addr, buf, n);
    } else {
        if (op == BM_OP_SYSTEM_TO_FRAME) {
            frame = (frame & ~3u) | (addr & 3);
        } else {
            addr = (addr & ~3u) | (frame & 3);
        }
        if (frame > s->vga.vram_size || n > s->vga.vram_size - frame) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "mach64: bus master at frame buffer offset %06x\n",
                          frame);
            return false;
        }
        /* The system address can be in the aperture: not straight to VRAM. */
        if (op == BM_OP_FRAME_TO_SYSTEM) {
            memcpy(buf, s->vga.vram_ptr + frame, n);
            res = pci_dma_write(&s->dev, addr, buf, n);
        } else {
            res = pci_dma_read(&s->dev, addr, buf, n);
            if (res == MEMTX_OK) {
                memcpy(s->vga.vram_ptr + frame, buf, n);
                memory_region_set_dirty(&s->vga.vram, frame, n);
            }
        }
    }
    if (res != MEMTX_OK) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mach64: bus master at system address %08x\n", addr);
    }
    return res == MEMTX_OK;
}

/*
 * System memory to registers.  The frame buffer offset is the place of the
 * register in the aperture; it advances unless FRAME_OFFSET_HOLD is set, as it
 * is for BM_ADDR and BM_HOSTDATA.
 */
static bool bm_to_regs(Mach64VGAState *s, const BMDesc *d)
{
    unsigned n = bm_bytes(d) / 4, off = d->frame - MACH64_APER_REGS;
    uint32_t buf[BM_MAX_BYTES / 4];

    if (off >= MACH64_REG_BLOCK0_BASE * 2) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mach64: bus master to register offset %06x\n", d->frame);
        return false;
    }
    if (pci_dma_read(&s->dev, d->addr & ~3u, buf, n * 4) != MEMTX_OK) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mach64: bus master at system address %08x\n", d->addr);
        return false;
    }
    for (unsigned i = 0; i < n; i++) {
        unsigned reg = MACH64_OFF_TO_REG(off);

        mach64_gui_reg_write(s, reg, le32_to_cpu(buf[i]));
        if (!(d->command & BM_FRAME_OFFSET_HOLD)) {
            off = (off + 4) % (MACH64_REG_BLOCK0_BASE * 2);
        }
    }
    return true;
}

/*
 * A draw with BUS_MASTER_EN set starts the descriptors at BM_GUI_TABLE in its
 * place.  BM_GUI_TABLE advances over each and stays behind the last, where the
 * next transfer continues.
 */
bool mach64_bm_gui(Mach64VGAState *s)
{
    uint32_t *table = bm_reg(s, BM_GUI_TABLE);
    uint32_t cntl = s->regs[SRC_CNTL];
    unsigned op = extract32(cntl, SRC_BUS_MASTER_OP_SHIFT, 2);
    BMDesc d = { 0 };

    if (s->bm_running || !(cntl & SRC_BUS_MASTER_EN) ||
        (s->regs[BUS_CNTL] & BUS_MASTER_DIS)) {
        return false;
    }
    s->bm_running = true;
    for (int n = 0; !(d.command & BM_END_OF_LIST); n++) {
        uint32_t size = 16 * KiB << extract32(*table, 0, 2);
        uint32_t at = *table & ~0xfu;

        if (n == BM_MAX_DESC) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "mach64: bus master table without an end\n");
            break;
        }
        if (!bm_load(s, at, &d)) {
            break;
        }
        *table = (at & ~(size - 1)) | ((at + sizeof(d)) & (size - 1)) |
                 (*table & 3);
        if (!(op == BM_OP_SYSTEM_TO_REGS ? bm_to_regs(s, &d) :
                                           bm_copy(s, &d, op))) {
            break;
        }
    }
    s->bm_running = false;
    return true;
}

/*
 * SYSTEM_TRIGGER (RAGE XL RRG p. 6-12): 2 to 4 wait for the end of a capture,
 * which never comes on a board without a video input; 5 is for a chip on the
 * MPP port.
 */
static void bm_system(Mach64VGAState *s, uint32_t table)
{
    unsigned trigger = table & 7;
    uint32_t at = table & ~0xfu;
    BMDesc d;

    if (s->regs[BUS_CNTL] & BUS_MASTER_DIS) {
        return;
    }
    if (trigger > 1) {
        if (trigger > 4) {
            qemu_log_mask(LOG_UNIMP, "mach64: BM_SYSTEM_TABLE trigger %u\n",
                          trigger);
        }
        return;
    }
    for (int n = 0; n < BM_MAX_DESC; n++, at += sizeof(d)) {
        if (!bm_load(s, at, &d) ||
            !bm_copy(s, &d, trigger ? BM_OP_FRAME_TO_SYSTEM :
                                      BM_OP_SYSTEM_TO_FRAME)) {
            return;
        }
        if (d.command & BM_END_OF_LIST) {
            s->regs[CRTC_INT_CNTL] |= BUSMASTER_EOL_INT;
            mach64_update_irq(s);
            return;
        }
    }
    qemu_log_mask(LOG_GUEST_ERROR,
                  "mach64: bus master table without an end\n");
}

/*
 * BM_ADDR and BM_DATA are one register: a write gives the number of a register
 * and how many to write from there, the writes after it are their values.  The
 * number has 8 bits in the RRG, for "only GUI registers in block zero"; the
 * Linux mach64 DRM driver reaches the vertex registers in block 1 with bit 8.
 */
void mach64_bm_addr_write(Mach64VGAState *s, uint32_t val)
{
    unsigned reg = s->bm_addr, left = s->bm_left;

    if (left == 0) {
        s->bm_addr = val & 0x1ff;
        s->bm_left = extract32(val, 16, 13) + 1;
        s->bm_idct = val & BM_ADDR_IDCT;
        if (s->bm_idct) {
            qemu_log_mask(LOG_UNIMP, "mach64: BM_ADDR %08x for the IDCT\n",
                          val);
            if (!extract32(val, 29, 2)) {
                s->bm_left = 0;
            }
        }
        return;
    }
    if (!s->bm_idct && reg != BM_ADDR) {
        mach64_gui_reg_write(s, reg, val);
    }
    /* The write of another register ends the data, but not the write here. */
    s->bm_addr = (reg + 1) & 0x1ff;
    s->bm_left = left - 1;
}

bool mach64_bm_read(const Mach64VGAState *s, unsigned reg, uint32_t *val)
{
    switch (reg) {
    case BM_FRAME_BUF_OFFSET:
    case BM_SYSTEM_MEM_ADDR:
    case BM_COMMAND:
    case BM_GUI_TABLE:
    case BM_SYSTEM_TABLE:
        *val = s->regs1[reg - MACH64_BLOCK1];
        return true;
    default:
        return false;           /* BM_STATUS: 0, no transfer runs */
    }
}

bool mach64_bm_write(Mach64VGAState *s, unsigned reg, unsigned byte,
                     unsigned size, uint32_t data)
{
    uint32_t *r;

    if (reg != BM_GUI_TABLE && reg != BM_SYSTEM_TABLE) {
        return reg >= BM_FRAME_BUF_OFFSET && reg <= BM_STATUS;
    }
    r = bm_reg(s, reg);
    *r = deposit32(*r, byte * 8, size * 8, data);
    if (reg == BM_SYSTEM_TABLE && byte + size == 4) {
        bm_system(s, *r);
    }
    return true;
}
