/*
 * QEMU ATI SVGA emulation
 *
 * Copyright (c) 2019 BALATON Zoltan
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

/*
 * WARNING:
 * This is very incomplete and only enough for Linux console and some
 * unaccelerated X output at the moment.
 * Currently it's little more than a frame buffer with minimal functions,
 * other more advanced features of the hardware are yet to be implemented.
 * We only aim for Rage 128 Pro (and some RV100) and 2D only at first,
 * No 3D at all yet (maybe after 2D works, but feel free to improve it)
 */

#include "qemu/osdep.h"
#include "ati_int.h"
#include "ati_regs.h"
#include "vga-access.h"
#include "hw/core/qdev-properties.h"
#include "vga_regs.h"
#include "qemu/bswap.h"
#include "qemu/cutils.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/error-report.h"
#include "qapi/error.h"
#include "migration/vmstate.h"
#include "ui/console.h"
#include "trace.h"

#define ATI_DEBUG_HW_CURSOR 0

#ifdef CONFIG_PIXMAN
#define DEFAULT_X_PIXMAN 3
#else
#define DEFAULT_X_PIXMAN 0
#endif

static const struct {
    const char *name;
    uint16_t dev_id;
} ati_model_aliases[] = {
    { "rage128p", PCI_DEVICE_ID_ATI_RAGE128_PF },
    { "rage128gl", PCI_DEVICE_ID_ATI_RAGE128_RF },
    { "rage128glpci", PCI_DEVICE_ID_ATI_RAGE128_RE },
    { "rv100", PCI_DEVICE_ID_ATI_RADEON_QY },
};

static void ati_vga_set_offset(VGACommonState *vga, uint32_t offs)
{
    int bypp = DIV_ROUND_UP(vga->vbe_regs[VBE_DISPI_INDEX_BPP], BITS_PER_BYTE);
    int lines = vga->vbe_regs[VBE_DISPI_INDEX_YRES];

    if (vga->cr[VGA_CRTC_MAX_SCAN] & 0x80) {
        lines = DIV_ROUND_UP(lines, 2);
    }
    if (!bypp ||
        lines * vga->vbe_regs[VBE_DISPI_INDEX_VIRT_WIDTH] * bypp + offs >
        vga->vbe_size) {
        return;
    }
    vga->vbe_start_addr = offs / 4;
}

/*
 * The accelerator CRTC registers are not the VGA CRTC registers, and
 * CRTC_EXT_DISP_EN only selects which of the two drives the display (RAGE 128
 * PRO RRG 2.1.3-2.1.4 p. 2-2, and CRTC_GEN_CNTL p. 3-62).  vbe_update_vgaregs()
 * in vga.c rewrites these VGA registers while the VBE path drives the extended
 * display, so keep the guest's values aside and put them back when the VGA
 * display returns.
 */
static const uint8_t ati_held_gr[] = { VGA_GFX_MODE, VGA_GFX_MISC };
static const uint8_t ati_held_cr[] = {
    VGA_CRTC_H_DISP, VGA_CRTC_OVERFLOW, VGA_CRTC_MAX_SCAN, VGA_CRTC_V_DISP_END,
    VGA_CRTC_OFFSET, VGA_CRTC_MODE, VGA_CRTC_LINE_COMPARE,
};
QEMU_BUILD_BUG_ON(ARRAY_SIZE(ati_held_gr) !=
                  ARRAY_SIZE(((ATIVGAState *)0)->vga_gr));
QEMU_BUILD_BUG_ON(ARRAY_SIZE(ati_held_cr) !=
                  ARRAY_SIZE(((ATIVGAState *)0)->vga_cr));

static uint8_t *ati_held_reg(ATIVGAState *s, uint32_t port)
{
    VGACommonState *vga = &s->vga;
    int i;

    if (!s->vga_held || vga_ioport_invalid(vga, port)) {
        return NULL;
    }
    if (port == VGA_GFX_D) {
        for (i = 0; i < ARRAY_SIZE(ati_held_gr); i++) {
            if (ati_held_gr[i] == vga->gr_index) {
                return &s->vga_gr[i];
            }
        }
    } else if (port == VGA_CRT_DC || port == VGA_CRT_DM) {
        for (i = 0; i < ARRAY_SIZE(ati_held_cr); i++) {
            if (ati_held_cr[i] == vga->cr_index) {
                return &s->vga_cr[i];
            }
        }
    }
    return NULL;
}

static void ati_vga_hold(ATIVGAState *s)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(ati_held_gr); i++) {
        s->vga_gr[i] = s->vga.gr[ati_held_gr[i]];
    }
    for (i = 0; i < ARRAY_SIZE(ati_held_cr); i++) {
        s->vga_cr[i] = s->vga.cr[ati_held_cr[i]];
    }
    s->vga_held = true;
}

static void ati_vga_release(ATIVGAState *s)
{
    VGACommonState *vga = &s->vga;
    uint8_t gr_index = vga->gr_index;
    int i;

    s->vga_held = false;
    for (i = 0; i < ARRAY_SIZE(ati_held_cr); i++) {
        vga->cr[ati_held_cr[i]] = s->vga_cr[i];
    }
    /* Through the port, so that vga.c remaps the legacy window for GR6. */
    for (i = 0; i < ARRAY_SIZE(ati_held_gr); i++) {
        vga->gr_index = ati_held_gr[i];
        vga_ioport_write(vga, VGA_GFX_D, s->vga_gr[i]);
    }
    vga->gr_index = gr_index;
}

static uint32_t ati_rgb_to_30(uint32_t rgb)
{
    return extract32(rgb, 16, 8) << 22 | extract32(rgb, 8, 8) << 12 |
           extract32(rgb, 0, 8) << 2;
}

static uint32_t ati_rgb_from_30(uint32_t v)
{
    return extract32(v, 22, 8) << 16 | extract32(v, 12, 8) << 8 |
           extract32(v, 2, 8);
}

/* The primary palette holds 8 bits; the low bits are in regs.palette. */
static uint32_t ati_palette30(const ATIVGAState *s, uint8_t i)
{
    const uint8_t *entry = &s->vga.palette[i * 3];
    uint32_t rgb = entry[0] << 16 | entry[1] << 8 | entry[2];

    return ati_rgb_from_30(s->regs.palette[i]) == rgb ?
           s->regs.palette[i] : ati_rgb_to_30(rgb);
}

/* After a write to the primary palette: DAC_PALETTE2_SNOOP_EN. */
static void ati_palette_snoop(ATIVGAState *s)
{
    uint8_t i = s->vga.dac_write_index - 1;

    if (!ati_is_rage128(s) && (s->regs.dac_cntl & DAC_PALETTE2_SNOOP_EN)) {
        s->palette2[i] = ati_palette30(s, i);
    }
}

static uint32_t ati_vga_ioport_read(void *opaque, uint32_t addr)
{
    ATIVGAState *s = container_of(opaque, ATIVGAState, vga);
    uint8_t *held = ati_held_reg(s, addr);

    return held ? *held : vga_ioport_read(opaque, addr);
}

static void ati_vga_ioport_write(void *opaque, uint32_t addr, uint32_t val)
{
    ATIVGAState *s = container_of(opaque, ATIVGAState, vga);
    VGACommonState *vga = &s->vga;
    uint8_t *held = ati_held_reg(s, addr);

    if (held) {
        if (addr == VGA_GFX_D) {
            *held = val & gr_mask[vga->gr_index];
        } else if (!(vga->cr[VGA_CRTC_V_SYNC_END] & VGA_CR11_LOCK_CR0_CR7) ||
                   vga->cr_index > VGA_CRTC_OVERFLOW) {
            *held = val;
        } else if (vga->cr_index == VGA_CRTC_OVERFLOW) {
            *held = (*held & ~0x10) | (val & 0x10);
        }
    }
    /* Only CRTC_EXT_DISP_EN leaves the extended display. */
    vga->vbe_legacy_mode_switch = s->mode != EXT_MODE;
    vga_ioport_write(opaque, addr, val);
    if (addr == VGA_PEL_D && !vga->dac_sub_index) {
        ati_palette_snoop(s);
    }
}

static const MemoryRegionPortio ati_vga_portio_list[] = {
    { 0x04,  2, 1, .read = ati_vga_ioport_read,
                   .write = ati_vga_ioport_write }, /* 3b4 */
    { 0x0a,  1, 1, .read = ati_vga_ioport_read,
                   .write = ati_vga_ioport_write }, /* 3ba */
    { 0x10, 16, 1, .read = ati_vga_ioport_read,
                   .write = ati_vga_ioport_write }, /* 3c0 */
    { 0x24,  2, 1, .read = ati_vga_ioport_read,
                   .write = ati_vga_ioport_write }, /* 3d4 */
    { 0x2a,  1, 1, .read = ati_vga_ioport_read,
                   .write = ati_vga_ioport_write }, /* 3da */
    PORTIO_END_OF_LIST(),
};

/* The pixel clock in Hz with PPLL_DIV_n, or 0. */
static uint32_t ati_pixel_clock(ATIVGAState *s, unsigned n)
{
    static const uint8_t post[] = { 1, 2, 4, 8, 3, 16, 6, 12 };
    const uint32_t *pll = s->regs.pll_regs;
    uint32_t div = pll[PPLL_DIV_0 + n];
    uint32_t ref = pll[PPLL_REF_DIV] & PPLL_REF_DIV_MASK;
    uint64_t xtal = ati_is_rage128(s) ? 29500000 : 27000000;

    if (!ref ||
        (pll[VCLK_ECP_CNTL] & VCLK_SRC_SEL_MASK) != VCLK_SRC_SEL_PPLLCLK) {
        return 0;
    }
    return MIN(xtal * (div & PPLL_FB3_DIV_MASK) /
               (ref * post[extract32(div, 16, 3)]), UINT32_MAX);
}

/*
 * "PPLL clock select is VGA_CKSEL@GENMO in VGA modes or
 * PPLL_DIV_SEL@CLOCK_CNTL_INDEX in non-VGA modes" (RAGE 128 PRO RRG p. 3-91);
 * ati_crtc_retime() has the second.
 */
static void ati_get_crtc_ext(VGACommonState *vga, VGACrtcExt *ext)
{
    ATIVGAState *s = container_of(vga, ATIVGAState, vga);

    if (!(s->regs.crtc_gen_cntl & CRTC2_EXT_DISP_EN)) {
        ext->pixel_clock = ati_pixel_clock(s, extract32(vga->msr, 2, 2));
    }
}

static void ati_vga_switch_mode(ATIVGAState *s)
{
    DPRINTF("%d -> %d\n",
            s->mode, !!(s->regs.crtc_gen_cntl & CRTC2_EXT_DISP_EN));
    if (s->regs.crtc_gen_cntl & CRTC2_EXT_DISP_EN) {
        /* Extended mode enabled */
        s->mode = EXT_MODE;
        s->vga.direct_palette = true;
        if (s->regs.crtc_gen_cntl & CRTC2_EN) {
            /* CRT controller enabled, use CRTC values */
            /* FIXME Should these be the same as VGA CRTC regs? */
            uint32_t offs = s->regs.crtc_offset & 0x07ffffff;
            int stride = (s->regs.crtc_pitch & 0x7ff) * 8;
            int bpp = 0;
            int h, v;

            if (s->regs.crtc_h_total_disp == 0) {
                s->regs.crtc_h_total_disp = ((640 / 8) - 1) << 16;
            }
            if (s->regs.crtc_v_total_disp == 0) {
                s->regs.crtc_v_total_disp = (480 - 1) << 16;
            }
            h = ((s->regs.crtc_h_total_disp >> 16) + 1) * 8;
            v = (s->regs.crtc_v_total_disp >> 16) + 1;
            switch (s->regs.crtc_gen_cntl & CRTC_PIX_WIDTH_MASK) {
            case CRTC_PIX_WIDTH_4BPP:
                bpp = 4;
                break;
            case CRTC_PIX_WIDTH_8BPP:
                bpp = 8;
                break;
            case CRTC_PIX_WIDTH_15BPP:
                bpp = 15;
                break;
            case CRTC_PIX_WIDTH_16BPP:
                bpp = 16;
                break;
            case CRTC_PIX_WIDTH_24BPP:
                bpp = 24;
                break;
            case CRTC_PIX_WIDTH_32BPP:
                bpp = 32;
                break;
            default:
                qemu_log_mask(LOG_UNIMP, "Unsupported bpp value\n");
                return;
            }
            DPRINTF("Switching to %dx%d %d %d @ %x\n", h, v, stride, bpp, offs);
            if (!s->vga_held && !(s->vga.vbe_regs[VBE_DISPI_INDEX_ENABLE] &
                                  VBE_DISPI_ENABLED)) {
                ati_vga_hold(s);
            }
            vbe_ioport_write_index(&s->vga, 0, VBE_DISPI_INDEX_ENABLE);
            vbe_ioport_write_data(&s->vga, 0, VBE_DISPI_DISABLED);
            /* The Rage 128 swaps the host's accesses, not the frame buffer. */
            s->vga.big_endian_fb = !ati_is_rage128(s) &&
                (s->regs.config_cntl & (APER_0_ENDIAN | APER_1_ENDIAN));
            /* reset VBE regs then set up mode */
            s->vga.vbe_regs[VBE_DISPI_INDEX_XRES] = h;
            s->vga.vbe_regs[VBE_DISPI_INDEX_YRES] = v;
            s->vga.vbe_regs[VBE_DISPI_INDEX_BPP] = bpp;
            /* enable mode via ioport so it updates vga regs */
            vbe_ioport_write_index(&s->vga, 0, VBE_DISPI_INDEX_ENABLE);
            vbe_ioport_write_data(&s->vga, 0, VBE_DISPI_ENABLED |
                VBE_DISPI_LFB_ENABLED | VBE_DISPI_NOCLEARMEM |
                (s->regs.dac_cntl & DAC_8BIT_EN ? VBE_DISPI_8BIT_DAC : 0));
            /* now set offset and stride because enable resets these */
            if (stride) {
                vbe_ioport_write_index(&s->vga, 0, VBE_DISPI_INDEX_VIRT_WIDTH);
                vbe_ioport_write_data(&s->vga, 0, stride);
            }
            if (s->regs.crtc_gen_cntl & CRTC2_DBL_SCAN_EN) {
                s->vga.cr[VGA_CRTC_MAX_SCAN] |= 0x80;
            }
            ati_vga_set_offset(&s->vga, offs);
        }
    } else {
        /* VGA mode enabled */
        s->mode = VGA_MODE;
        s->vga.direct_palette = false;
        vbe_ioport_write_index(&s->vga, 0, VBE_DISPI_INDEX_ENABLE);
        vbe_ioport_write_data(&s->vga, 0, VBE_DISPI_DISABLED);
        s->vga.dac_8bit = !!(s->regs.dac_cntl & DAC_8BIT_EN);
        if (s->vga_held) {
            ati_vga_release(s);
        }
        s->vga.update_retrace_info(&s->vga);
    }
}

/*
 * The Radeon's cursor modes (CRTC_GEN_CNTL CRTC_CUR_MODE): 0 is the Rage 128's
 * AND/XOR image, 16 bytes a row; 2 is A8R8G8B8 with premultiplied alpha,
 * 256 bytes a row.  XFree86 4.3 loads every cursor in mode 2, a monochrome
 * one too (radeon_cursor.c, RADEONLoadCursorImage and mono_cursor_color),
 * and so does Linux KMS (radeon_cursor.c).
 */
static bool ati_cursor_argb(const ATIVGAState *s)
{
    return !ati_is_rage128(s) &&
           ((s->regs.crtc_gen_cntl & CRTC_CUR_MODE_MASK) >>
            CRTC_CUR_MODE_SHIFT) == CRTC_CUR_MODE_24BPP;
}

/*
 * With double scan "the cursor pitch is only added at the end of odd scan
 * lines"; the height and the position stay physical lines (RRG,
 * CRTC_GEN_CNTL).
 */
static unsigned ati_cursor_line(const ATIVGAState *s, unsigned row)
{
    return s->regs.crtc_gen_cntl & CRTC2_DBL_SCAN_EN ? row / 2 : row;
}

static unsigned ati_cursor_stride(const ATIVGAState *s)
{
    return ati_cursor_argb(s) ? 64 * 4 : 16;
}

/* QEMUCursor takes straight alpha. */
static uint32_t ati_cursor_unpremultiply(uint32_t argb)
{
    unsigned a = argb >> 24;
    uint32_t out = argb & 0xff000000;
    int sh;

    if (!a) {
        return 0;
    }
    for (sh = 0; sh < 24; sh += 8) {
        unsigned c = (argb >> sh) & 0xff;

        out |= MIN(255u, (c * 255 + a / 2) / a) << sh;
    }
    return out;
}

static void ati_cursor_define_argb(ATIVGAState *s, uint32_t srcoff,
                                   unsigned hoff, unsigned voff)
{
    unsigned x, y;

    for (y = 0; y < 64; y++) {
        for (x = 0; x < 64; x++) {
            uint32_t px = 0;

            if (y + voff < 64 && x + hoff < 64) {
                px = ldl_le_p(&s->vga.vram_ptr[srcoff +
                                               ati_cursor_line(s, y) * 256 +
                                               (x + hoff) * 4]);
            }
            s->cursor->data[y * 64 + x] = ati_cursor_unpremultiply(px);
        }
    }
}

/* Used by host side hardware cursor */
static void ati_cursor_define(ATIVGAState *s)
{
    uint64_t data[128];
    uint32_t srcoff;
    unsigned hoff, voff;

    if ((s->regs.cur_offset & BIT(31)) || s->cursor_guest_mode) {
        return; /* Do not update cursor if locked or rendered by guest */
    }
    /*
     * CUR_HORZ_VERT_OFF crops the 64x64 image down to the pointer the guest
     * actually wants to show: the high half skips that many leading columns
     * and the low half shortens it to 64 - v lines.  Measured against the XP
     * driver, which stores a 32x32 pointer in the top-right quadrant and
     * programs (32, 32): its unused left half is AND=0 XOR=0, i.e. *opaque
     * black*, so failing to crop paints a black square over the screen.  The
     * cropped-away part is padded transparent (AND=1, XOR=0).
     */
    hoff = (s->regs.cur_hv_offs >> 16) & 0x3f;
    voff = s->regs.cur_hv_offs & 0x3f;
    srcoff = s->regs.cur_offset & 0x07fffff0;
    if (srcoff > s->vga.vram_size - 64 * ati_cursor_stride(s)) {
        return;
    }
    if (!s->cursor) {
        s->cursor = cursor_alloc(64, 64);
    }
    if (ati_cursor_argb(s)) {
        ati_cursor_define_argb(s, srcoff, hoff, voff);
        qemu_console_set_cursor(s->vga.con, s->cursor);
        return;
    }
    for (unsigned i = 0; i < 64; i++) {
        uint64_t and_row = ~0ULL, xor_row = 0;

        if (i + voff < 64) {
            const uint8_t *src =
                &s->vga.vram_ptr[srcoff + ati_cursor_line(s, i) * 16];

            /* Bit 7 of byte 0 is the leftmost pixel: shift big-endian. */
            and_row = ldq_be_p(src);
            xor_row = ldq_be_p(src + 8);
            if (hoff) {
                and_row = (and_row << hoff) | ((1ULL << hoff) - 1);
                xor_row <<= hoff;
            }
        }
        stq_be_p(&data[i], and_row);
        stq_be_p(&data[i + 64], xor_row);
    }
    cursor_set_mono(s->cursor, s->regs.cur_color1, s->regs.cur_color0,
                    (uint8_t *)&data[64], 1, (uint8_t *)&data[0]);
    qemu_console_set_cursor(s->vga.con, s->cursor);
}

/* Alternatively support guest rendered hardware cursor */
static void ati_cursor_invalidate(VGACommonState *vga)
{
    ATIVGAState *s = container_of(vga, ATIVGAState, vga);
    int size = (s->regs.crtc_gen_cntl & CRTC2_CUR_EN) ? 64 : 0;

    if (s->regs.cur_offset & BIT(31)) {
        return; /* Do not update cursor if locked */
    }
    if (s->cursor_size != size ||
        vga->hw_cursor_x != s->regs.cur_hv_pos >> 16 ||
        vga->hw_cursor_y != (s->regs.cur_hv_pos & 0xffff) ||
        s->cursor_offset != (s->regs.cur_offset & 0x07fffff0) -
        (s->regs.cur_hv_offs >> 16) -
        (s->regs.cur_hv_offs & 0xffff) * ati_cursor_stride(s)) {
        /* Remove old cursor then update and show new one if needed */
        vga_invalidate_scanlines(vga, vga->hw_cursor_y, vga->hw_cursor_y + 64);
        vga->hw_cursor_x = s->regs.cur_hv_pos >> 16;
        vga->hw_cursor_y = s->regs.cur_hv_pos & 0xffff;
        s->cursor_offset = (s->regs.cur_offset & 0x07fffff0) -
                           (s->regs.cur_hv_offs >> 16) -
                           (s->regs.cur_hv_offs & 0xffff) *
                           ati_cursor_stride(s);
        s->cursor_size = size;
        if (size) {
            vga_invalidate_scanlines(vga,
                                     vga->hw_cursor_y, vga->hw_cursor_y + 64);
        }
    }
}

static void ati_cursor_draw_line(VGACommonState *vga, uint8_t *d, int scr_y)
{
    ATIVGAState *s = container_of(vga, ATIVGAState, vga);
    uint32_t srcoff, color;
    /* With the CRTC off, the VGA core shows its own, maybe smaller, mode. */
    uint32_t h = surface_width(qemu_console_surface(vga->con));
    uint64_t abits, xbits, mask;
    uint32_t *dp = (uint32_t *)d;
    unsigned hoff = (s->regs.cur_hv_offs >> 16) & 0x3f;
    unsigned voff = s->regs.cur_hv_offs & 0x3f;
    int row = scr_y - vga->hw_cursor_y;

    if (!(s->regs.crtc_gen_cntl & CRTC2_CUR_EN) ||
        row < 0 || row >= 64 ||
        scr_y > s->regs.crtc_v_total_disp >> 16) {
        return;
    }
    /*
     * CUR_HORZ_VERT_OFF crops the 64x64 image down to the pointer, exactly as
     * ati_cursor_define() does for the host-overlay path: the high half skips
     * that many leading columns (shift the row left, padding transparent) and
     * the low half shortens the image to 64 - voff lines.  Without this the
     * opaque-black padding quadrant (AND=0, XOR=0) is drawn as a black box
     * beside the pointer.
     */
    if ((unsigned)row + voff >= 64) {
        return; /* padding row past the cropped image: fully transparent */
    }
    srcoff = (s->regs.cur_offset & 0x07fffff0) +
             ati_cursor_line(s, row) * ati_cursor_stride(s);
    if (srcoff > s->vga.vram_size - ati_cursor_stride(s)) {
        return;
    }
    dp = &dp[vga->hw_cursor_x];
    if (ati_cursor_argb(s)) {
        /* Premultiplied: dst = src + dst * (1 - alpha). */
        for (unsigned i = 0; i + hoff < 64; i++) {
            uint32_t px, out = 0xff000000;
            unsigned a;

            if (vga->hw_cursor_x + i >= h) {
                return;
            }
            px = ldl_le_p(&vga->vram_ptr[srcoff + (i + hoff) * 4]);
            a = px >> 24;
            for (int sh = 0; sh < 24; sh += 8) {
                unsigned c = ((px >> sh) & 0xff) +
                             (((dp[i] >> sh) & 0xff) * (255 - a) + 127) / 255;

                out |= MIN(255u, c) << sh;
            }
            dp[i] = out;
        }
        return;
    }
    abits = ldq_be_p(&vga->vram_ptr[srcoff]);
    xbits = ldq_be_p(&vga->vram_ptr[srcoff + 8]);
    if (hoff) {
        abits = (abits << hoff) | ((1ULL << hoff) - 1);
        xbits <<= hoff;
    }
    mask = BIT_ULL(63);
    for (int i = 0; i < 64; i++, mask >>= 1) {
        if (vga->hw_cursor_x + i >= h) {
            return; /* end of screen, don't span to next line */
        }
        if (abits & mask) {
            if (xbits & mask) {
                color = dp[i] ^ 0xffffffff; /* complement */
            } else {
                continue; /* transparent, no change */
            }
        } else {
            color = (xbits & mask ? s->regs.cur_color1 :
                                    s->regs.cur_color0) | 0xff000000;
        }
        dp[i] = color;
    }
}

static void ati_display_invalidate(VGACommonState *vga)
{
    ATIVGAState *s = container_of(vga, ATIVGAState, vga);

    ati_ovl_invalidate(s);
    if (s->cursor_guest_mode) {
        ati_cursor_invalidate(vga);
    }
}

static void ati_display_draw_line(VGACommonState *vga, uint8_t *d, int scr_y)
{
    ATIVGAState *s = container_of(vga, ATIVGAState, vga);

    ati_ovl_draw_line(s, d, scr_y);
    if (s->cursor_guest_mode) {
        ati_cursor_draw_line(vga, d, scr_y);
    }
}

/* The cursor and the overlay are drawn over a copy of the frame buffer. */
void ati_update_shadow(ATIVGAState *s)
{
    bool shadow = (s->cursor_guest_mode &&
                   (s->regs.crtc_gen_cntl & CRTC2_CUR_EN)) ||
                  ati_ovl_active(s);

    if (s->vga.force_shadow != shadow) {
        s->vga.force_shadow = shadow;
        qemu_console_hw_invalidate(s->vga.con);
    }
}

/*
 * CRTC_OFFSET_CNTL.CRTC_TILE_EN: the CRTC reads a macro-tiled front buffer
 * (Linux radeon_reg.h bit 15).  xf86-video-ati 6.14 legacy_crtc.c points
 * CRTC_OFFSET into the macro tile of the first pixel, at its byte and line
 * there, and puts y % 16 in TILE_LINE (3:0), whose bits the reorder inside a
 * tile uses.  The parity of the first pixel's tile column enters the reorder
 * as well; it comes from the address, for a surface that starts on 4 KiB as
 * the drivers allocate it.
 */
#define ATI_CRTC_TILE_EN    BIT(15)

static const GraphicHwOps *ati_vga_ops;

static bool ati_crtc_tiled(ATIVGAState *s)
{
    return s->r100_tiling && !ati_is_rage128(s) && s->mode == EXT_MODE &&
           (s->regs.crtc_gen_cntl & CRTC2_EN) &&
           (s->regs.crtc_offset_cntl & ATI_CRTC_TILE_EN);
}

void ati_scanout(ATIVGAState *s, ATIScanout *o)
{
    o->depth = s->regs.crtc_gen_cntl & CRTC_PIX_WIDTH_MASK;
    o->cpp = o->depth == CRTC_PIX_WIDTH_32BPP ? 4 :
             o->depth == CRTC_PIX_WIDTH_24BPP ? 3 :
             o->depth == CRTC_PIX_WIDTH_8BPP ? 1 : 2;
    o->dbl = s->regs.crtc_gen_cntl & CRTC2_DBL_SCAN_EN;
    o->pitch = (s->regs.crtc_pitch & 0x7ff) * 8 * o->cpp;
    o->base = s->regs.crtc_offset & 0x07ffffff;
    o->tiled = ati_crtc_tiled(s);
    o->line = o->tiled ? s->regs.crtc_offset_cntl & 0xf : 0;
    o->col = ((o->base >> 11) ^ ((o->line >> 3) & (o->pitch >> 8))) & 1;
    o->origin = (int64_t)(o->base & ~0x7ffU) - o->col * 0x800 -
                (int64_t)(o->line >> 3) * o->pitch * 8;
}

/* A displayed pixel as it is in the frame buffer. */
uint32_t ati_scanout_pixel(ATIVGAState *s, const ATIScanout *o, int x, int y)
{
    const uint8_t *p;
    int64_t address;

    if (o->dbl) {
        y /= 2;
    }
    if (o->tiled) {
        uint64_t offset;

        if (!ati_r100_tile_offset(ATI_R100_TILE_MACRO, o->cpp, o->pitch,
                                  o->col * 256 + (o->base & 255) + x * o->cpp,
                                  o->line + y, &offset)) {
            return 0;
        }
        address = o->origin + offset;
    } else {
        address = o->base + (int64_t)y * o->pitch + x * o->cpp;
    }
    if (address < 0 || address + o->cpp > s->vga.vram_size) {
        return 0;
    }
    p = s->vga.vram_ptr + address;
    switch (o->cpp) {
    case 1:
        return *p;
    case 2:
        return lduw_le_p(p);
    case 3:
        return lduw_le_p(p) | p[2] << 16;
    default:
        return ldl_le_p(p);
    }
}

/* A direct colour with its components in the high bits of bytes. */
uint32_t ati_scanout_rgb(const ATIScanout *o, uint32_t pixel)
{
    switch (o->depth) {
    case CRTC_PIX_WIDTH_15BPP:
        return (pixel & 0x7c00) << 9 | (pixel & 0x03e0) << 6 |
               (pixel & 0x001f) << 3;
    case CRTC_PIX_WIDTH_16BPP:
        return (pixel & 0xf800) << 8 | (pixel & 0x07e0) << 5 |
               (pixel & 0x001f) << 3;
    default:
        return pixel & 0xffffff;
    }
}

static void ati_tiled_update(ATIVGAState *s)
{
    VGACommonState *vga = &s->vga;
    DisplaySurface *surface = qemu_console_surface(vga->con);
    DirtyBitmapSnapshot *snap;
    ATIScanout o;
    unsigned int w, h, x, y, rows;
    uint32_t band;
    int64_t start, end;
    bool full = s->tiled_full;
    int ymin = -1, ymax = -1;

    ati_scanout(s, &o);
    switch (o.depth) {
    case CRTC_PIX_WIDTH_8BPP:
    case CRTC_PIX_WIDTH_15BPP:
    case CRTC_PIX_WIDTH_16BPP:
    case CRTC_PIX_WIDTH_32BPP:
        break;
    default:
        if (!s->tiled_full) {
            return;
        }
        qemu_log_mask(LOG_UNIMP, "ati-vga: tiled scanout at depth %x\n",
                      o.depth);
        s->tiled_full = false;
        return;
    }
    w = ((s->regs.crtc_h_total_disp >> 16) + 1) * 8;
    h = (s->regs.crtc_v_total_disp >> 16) + 1;
    if (!o.pitch || w * o.cpp > o.pitch || h > 4096) {
        return;
    }
    band = o.pitch * 8;

    if (!surface || surface != s->tiled_surface ||
        surface_width(surface) != w || surface_height(surface) != h) {
        surface = qemu_create_displaysurface(w, h);
        qemu_console_set_surface(vga->con, surface);
        s->tiled_surface = surface;
        full = true;
    }
    full |= vga_update_palette256(vga);
    if (vga->cursor_invalidate) {
        vga->cursor_invalidate(vga);
    }

    rows = (o.line + h + 7) / 8;
    start = MAX(o.origin, 0);
    end = MIN(o.origin + (int64_t)rows * band, (int64_t)vga->vram_size);
    if (end <= start) {
        return;
    }
    snap = memory_region_snapshot_and_clear_dirty(&vga->vram, start,
                                                  end - start,
                                                  DIRTY_MEMORY_VGA);
    for (y = 0; y < h; y++) {
        unsigned int line = o.line + (o.dbl ? y / 2 : y);
        int64_t row = o.origin + (int64_t)(line >> 3) * band;
        uint32_t *d;

        if (!full && !(vga->invalidated_y_table[y >> 5] & (1U << (y & 31))) &&
            !(row + band > start && row < end &&
              memory_region_snapshot_get_dirty(&vga->vram, snap,
                                               MAX(row, start),
                                               MIN(row + band, end) -
                                               MAX(row, start)))) {
            continue;
        }
        d = (uint32_t *)(surface_data(surface) + y * surface_stride(surface));
        for (x = 0; x < w; x++) {
            uint32_t pixel = ati_scanout_pixel(s, &o, x, y);

            d[x] = o.cpp == 1 ? vga->last_palette[pixel] :
                   vga_direct_color(vga, ati_scanout_rgb(&o, pixel));
        }
        if (vga->cursor_draw_line) {
            vga->cursor_draw_line(vga, (uint8_t *)d, y);
        }
        if (ymin < 0) {
            ymin = y;
        }
        ymax = y;
    }
    g_free(snap);
    memset(vga->invalidated_y_table, 0, sizeof(vga->invalidated_y_table));
    s->tiled_full = false;
    if (ymin >= 0) {
        qemu_console_update(vga->con, 0, ymin, w, ymax - ymin + 1);
    }
}

static void ati_gfx_invalidate(void *opaque)
{
    ATIVGAState *s = container_of(opaque, ATIVGAState, vga);

    s->tiled_full = true;
    ati_vga_ops->invalidate(opaque);
}

static bool ati_gfx_update(void *opaque)
{
    ATIVGAState *s = container_of(opaque, ATIVGAState, vga);
    bool tiled = ati_crtc_tiled(s);

    if (tiled != s->tiled_active) {
        s->tiled_active = tiled;
        s->tiled_full = true;
        ati_vga_ops->invalidate(opaque);
    }
    if (!tiled) {
        return ati_vga_ops->gfx_update(opaque);
    }
    ati_tiled_update(s);
    return true;
}

static void ati_gfx_text_update(void *opaque, uint32_t *chardata)
{
    ati_vga_ops->text_update(opaque, chardata);
}

static const GraphicHwOps ati_gfx_ops = {
    .invalidate  = ati_gfx_invalidate,
    .gfx_update  = ati_gfx_update,
    .text_update = ati_gfx_text_update,
};

static uint64_t ati_i2c(bitbang_i2c_interface *i2c, uint64_t data, int base)
{
    bool c = (data & BIT(base + 17) ? !!(data & BIT(base + 1)) : 1);
    bool d = (data & BIT(base + 16) ? !!(data & BIT(base)) : 1);

    bitbang_i2c_set(i2c, BITBANG_I2C_SCL, c);
    d = bitbang_i2c_set(i2c, BITBANG_I2C_SDA, d);

    data &= ~0xf00ULL;
    if (c) {
        data |= BIT(base + 9);
    }
    if (d) {
        data |= BIT(base + 8);
    }
    return data;
}

static void ati_vga_update_irq(ATIVGAState *s)
{
    pci_set_irq(&s->dev, !!(s->regs.gen_int_status & s->regs.gen_int_cntl));
}

/*
 * Synthetic CRTC raster timing, derived from virtual time: a frame with the
 * lines of CRTC_V_TOTAL_DISP, in vertical blank after the displayed ones;
 * before an extended mode is set, a VGA-ish 525-line frame with 480 visible
 * at 60 Hz.  Drivers poll these instead of taking the vblank
 * interrupt: XP's ati2draa spins on CRTC_STATUS (0x5C) waiting for the
 * vblank bits to change, and a constant readback becomes bugcheck 0xEA;
 * ati2mtag after a mode set polls CRTC_VLINE_CRNT_VLINE for a line past the
 * displayed ones, and at 1024x768 a 525-line frame never gets there.
 */
#define ATI_FRAME_LINES 525
#define ATI_VISIBLE_LINES 480
#define ATI_VSYNC_LINE 490

static uint64_t ati_crtc_frame_count(ATIVGAState *s)
{
    return ati_raster_passes(&s->raster, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
                             0, 1, NULL) - 1;
}

/* False: no extended mode is set. */
static bool ati_crtc_raster(ATIVGAState *s, uint32_t *total, uint32_t *disp)
{
    *total = (s->regs.crtc_v_total_disp & 0xfff) + 1;
    *disp = ((s->regs.crtc_v_total_disp >> 16) & 0xfff) + 1;
    if (!(s->regs.crtc_gen_cntl & CRTC2_EXT_DISP_EN) || *disp >= *total) {
        *total = ATI_FRAME_LINES;
        *disp = ATI_VISIBLE_LINES;
        return false;
    }
    return true;
}

static uint32_t ati_crtc_current_line(ATIVGAState *s)
{
    uint32_t total, disp;

    ati_crtc_raster(s, &total, &disp);
    return ati_raster_line(&s->raster, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
                           total);
}

/* The vertical blanks that began up to now. */
uint64_t ati_crtc_vblank_count(ATIVGAState *s)
{
    uint32_t total, disp;

    ati_crtc_raster(s, &total, &disp);
    return ati_raster_passes(&s->raster, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
                             disp, total, NULL);
}

/*
 * The scan line at which the interrupt event of GEN_INT_STATUS bit @bit
 * happens: vertical blank, CRTC_VLINE and vertical sync (RRG-G04100-C p. 8-2).
 * Only the first is known for the Radeon.
 */
static bool ati_crtc_int_line(ATIVGAState *s, int bit, uint32_t *total,
                              uint32_t *line)
{
    uint32_t disp;

    ati_crtc_raster(s, total, &disp);
    switch (BIT(bit)) {
    case CRTC_VBLANK_INT:
        *line = disp;
        return true;
    case CRTC_VLINE_INT:
        *line = ati_init_aux(s, CRTC_VLINE_CRNT_VLINE) & 0x7ff;
        break;
    case CRTC_VSYNC_INT:
        *line = s->regs.crtc_gen_cntl & CRTC2_EXT_DISP_EN ?
                (s->regs.crtc_v_sync_strt_wid & 0x7ff) + 1 : ATI_VSYNC_LINE;
        break;
    }
    return ati_is_rage128(s) && *line < *total;
}

/*
 * Set the GEN_INT_STATUS bits of the events since the last call, enabled or
 * not: "each field may be used for polling, even if not enabled to generate
 * an interrupt" (RRG-G04100-C p. 8-4).  The timer runs only for the events
 * that raise the interrupt.
 */
static void ati_crtc_int_update(ATIVGAState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t next = INT64_MAX;

    for (int bit = 0; bit < 3; bit++) {
        uint32_t total, line;
        int64_t at;

        if (!ati_crtc_int_line(s, bit, &total, &line)) {
            continue;
        }
        if (ati_raster_passes(&s->raster, now, line, total, &at) !=
            ati_raster_passes(&s->raster, s->crtc_int_ns, line, total, NULL)) {
            s->regs.gen_int_status |= BIT(bit);
            if (BIT(bit) == CRTC_VBLANK_INT) {
                s->regs.crtc_vblank_save = 1;
            }
        }
        if (s->regs.gen_int_cntl & ~s->regs.gen_int_status & BIT(bit)) {
            next = MIN(next, at);
        }
    }
    s->crtc_int_ns = now;
    if (next != INT64_MAX) {
        timer_mod(&s->vblank_timer, next);
    } else {
        timer_del(&s->vblank_timer);
    }
    ati_vga_update_irq(s);
}

static void ati_crtc_int_timer(void *opaque)
{
    ati_crtc_int_update(opaque);
}

/*
 * After a write to a register that sets the rate of the raster.  One that also
 * moves its lines needs an ati_crtc_int_update() before the write as well: the
 * events up to there belong to the old raster.
 */
static void ati_crtc_retime(ATIVGAState *s)
{
    int64_t ns = ATI_RASTER_DEFAULT_NS;
    uint32_t total, disp;

    ati_crtc_int_update(s);
    if (ati_crtc_raster(s, &total, &disp)) {
        ns = ati_raster_frame_ns(
            ati_pixel_clock(s, extract32(s->regs.clock_cntl_index, 8, 2)),
            (extract32(s->regs.crtc_h_total_disp, 0, 10) + 1) * 8, total);
    }
    if (ns != s->raster.frame_ns) {
        ati_raster_set_rate(&s->raster, s->crtc_int_ns, ns);
        ati_crtc_int_update(s);
    }
}

static uint32_t ati_crtc_status(ATIVGAState *s)
{
    uint32_t line = ati_crtc_current_line(s);
    uint32_t val = 0;
    uint32_t total, disp;

    ati_crtc_int_update(s);
    /* bit 0: currently inside vertical blank */
    ati_crtc_raster(s, &total, &disp);
    if (line >= disp) {
        val |= 1;
    }
    /* bit 1: a vblank happened since it was last acknowledged (W1C) */
    if (s->regs.crtc_vblank_save) {
        val |= 2;
    }
    if (ati_is_rage128(s)) {
        /* CRTC_VLINE_SYNC and CRTC_FRAME: an odd line, an odd frame */
        val |= (line & 1) << 2 | (ati_crtc_frame_count(s) & 1) << 3;
    }
    return val;
}

static inline uint32_t ati_reg_read_offs(uint32_t reg, int offs,
                                         unsigned int size)
{
    if (offs == 0 && size == 4) {
        return reg;
    } else {
        return extract32(reg, offs * BITS_PER_BYTE, size * BITS_PER_BYTE);
    }
}

/*
 * Registers the XP inbox Rage 128 miniport programs during HwFindAdapter /
 * HwInitialize that carry no device-visible behaviour we model yet.  They
 * must store writes and read them back (the driver programs the memory
 * controller and PLL and verifies by readback); silently dropping the
 * writes made the init fail.  Offsets and reset values follow the RAGE 128
 * PRO Register Reference Guide.
 */
static const uint16_t ati_init_aux_offs[] = {
    0x0030, /* BUS_CNTL          */
    0x0034, /* BUS_CNTL1         */
    0x00f0, /* GEN_RESET_CNTL    */
    0x0120, 0x0124, 0x0128,
    0x0130, /* HOST_PATH_CNTL    */
    0x0140, /* MEM_CNTL          */
    0x0144, /* EXT_MEM_CNTL      */
    0x0148, /* MEM_ADDR_CONFIG   */
    0x014c, /* MEM_INTF_CNTL     */
    0x0150, /* MEM_STR_CNTL      */
    0x0154, /* MEM_INIT_LAT_TIMER */
    0x0158, /* MEM_SDRAM_MODE_REG */
    0x0168, /* PAD_CTLR_STRENGTH */
    0x0170, /* AGP_BASE          */
    0x0174, /* AGP_CNTL          */
    0x0180, /* PC_NGUI_MODE      */
    0x0184, /* PC_NGUI_CTLSTAT   */
    0x017c, /* PCI_GART_PAGE     */
    0x02e0, 0x02e4, 0x02e8, 0x02ec, /* BIOS header scratch group */
    0x0700, /* PM4_BUFFER_OFFSET  */
    0x0704, /* PM4_BUFFER_CNTL    */
    0x0708, /* PM4_BUFFER_WM_CTL  */
    0x070c, /* PM4_BUFFER_DL_RPTR_ADDR */
    0x07d4, /* PM4_MICRO_CNTL     */
    0x07dc, /* PM4_MICROCODE_ADDR */
    0x07e0, /* PM4_MICRODE_DATAH/L group */
    0x0b00,
    0x0a18, /* BM_CHUNK_0_VAL (bits 21-23 force bus mastering to PCI) */
    CRTC_VLINE_CRNT_VLINE,
    CRTC_GUI_TRIG_VLINE,
    0x016c, /* PAD_CTLR_UPDATE */
};

static int ati_init_aux_slot(hwaddr addr);

/*
 * The Radeon's engines address the card's memory map, in which
 * MC_FB_LOCATION (148h) places VRAM: start and top in 64 KiB units (Linux
 * radeon_reg.h).  XFree86 4.3 counts its 2D offsets from 0 and keeps the
 * BIOS's map; ati2mtag moves VRAM to its BAR address (F000_0000h on zx1),
 * KMS to its own (r100_mc_program).  An address outside VRAM goes to AGP or
 * the PCI GART, which the model does not have (RV100 plan M4b): UINT32_MAX,
 * which the engines' range checks refuse.  The Rage 128 has no such map.
 */
uint32_t ati_mc_vram_offset(ATIVGAState *s, uint32_t mc)
{
    uint32_t loc, start, top;

    if (ati_is_rage128(s)) {
        return mc;
    }
    loc = s->regs.init_aux[ati_init_aux_slot(0x0148)];
    start = loc << 16;
    top = (loc & 0xffff0000) | 0xffff;
    return mc >= start && mc <= top ? mc - start : UINT32_MAX;
}

/*
 * Slot + 1 of each stored register by dword offset, 0 for none: the 3D
 * engine reads MC_FB_LOCATION and the AIC registers for every pixel.
 */
static uint8_t ati_init_aux_index[0x4000 / 4];
static uint8_t ati_r100_aux_index[0x4000 / 4];

static int ati_init_aux_slot(hwaddr addr)
{
    hwaddr i = addr >> 2;

    return i < ARRAY_SIZE(ati_init_aux_index) ? ati_init_aux_index[i] - 1 : -1;
}

/* A register of ati_init_aux_offs. */
uint32_t ati_init_aux(ATIVGAState *s, hwaddr addr)
{
    return s->regs.init_aux[ati_init_aux_slot(addr)];
}

/* DP_GUI_MASTER_CNTL aliases fields of DP_MIX and DP_DATATYPE. */
static uint32_t ati_gmc_value(const ATIVGAState *s)
{
    return s->regs.dp_gui_master_cntl |
           ((s->regs.dp_datatype & DP_BRUSH_DATATYPE) >> 4) |
           ((s->regs.dp_datatype & DP_DST_DATATYPE) << 8) |
           ((s->regs.dp_datatype & DP_SRC_DATATYPE) >> 4) |
           ((s->regs.dp_datatype & (DP_BYTE_PIX_ORDER |
                                    DP_CONVERSION_TEMP)) >> 16) |
           (s->regs.dp_mix & DP_ROP3) |
           ((s->regs.dp_mix & DP_SRC_SOURCE) << 16);
}

/*
 * CLOCK_CNTL_INDEX (0x08) / CLOCK_CNTL_DATA (0x0c) indirect PLL file.
 * Index layout on Rage 128: PLL_ADDR in the low bits (drivers mask 0x1f or
 * 0x3f), PLL_WR_EN at bit 7, PPLL_DIV_SEL at bits 9:8.  The only handshake
 * on this chip is PPLL_ATOMIC_UPDATE: bit 15 of PPLL_REF_DIV (0x03) and of
 * PPLL_DIV_0..3 (0x04..0x07) reads as "update pending" and hardware clears
 * it when the divider update lands; we complete updates instantly, so those
 * reads mask bit 15.  The Radeon's P2PLL_REF_DIV works in the same way: the
 * X.Org radeon driver waits for it without a limit when it leaves its VT.
 */
/* The Rage 128's PLL file ends at 1Fh; the Radeon's runs to 3Fh (P2PLL). */
static unsigned ati_pll_count(const ATIVGAState *s)
{
    return ati_is_rage128(s) ? 32 : ARRAY_SIZE(s->regs.pll_regs);
}

static uint32_t ati_pll_read(ATIVGAState *s)
{
    unsigned idx = s->regs.clock_cntl_index & 0x3f;
    uint32_t val;

    if (idx >= ati_pll_count(s)) {
        return 0;
    }
    val = s->regs.pll_regs[idx];
    if ((idx >= 0x03 && idx <= 0x07) || idx == P2PLL_REF_DIV) {
        val &= ~PPLL_ATOMIC_UPDATE_R;
    }
    return val;
}

/* PLL_TEST_CNTL (PLL:0x13): TEST_COUNT occupies bits 31:24. */
#define ATI_PLL_TEST_CNTL 0x13

/*
 * PLL_TEST_CNTL.TEST_COUNT (bits 31:24) is a free-running counter clocked by
 * whatever TEST_DEBUG_MUX.TEST_DEBUG_CLK muxes in -- the vendor vgabios points
 * it at Xtalin and builds every hardware-timed delay by clearing TEST_COUNT and
 * spinning until it crosses a threshold (RRG PLL_TEST_CNTL; delay library at
 * vgabios 0x6118).  The byte therefore has to advance each time it is sampled
 * or those loops never terminate and firmware init grinds through the full
 * software timeout on every microsecond delay.  Advance it by a coarse step per
 * sample: the guest only observes the count crossing its threshold (0x1d/0x91),
 * and a large step keeps the loops -- real-time on hardware -- short here.
 */
static void ati_pll_tick_test_count(ATIVGAState *s)
{
    uint32_t v = s->regs.pll_regs[ATI_PLL_TEST_CNTL];
    uint32_t cnt = ((v >> 24) + 0x40) & 0xff;

    s->regs.pll_regs[ATI_PLL_TEST_CNTL] = (v & 0x00ffffffu) | (cnt << 24);
}

static void ati_mm_write(void *opaque, hwaddr addr, uint64_t data,
                         unsigned int size);

#define R128_PM4_BUFFER_DL_DONE  (1u << 31)

/*
 * Concurrent Command Engine ring buffer.
 *
 * The XP inbox display driver (ati2draa) and the r128 DRM submit most 2D
 * work as PM4 packets through a ring buffer in bus-addressable memory:
 * PM4_BUFFER_OFFSET holds the ring base, PM4_BUFFER_CNTL carries the mode
 * bits plus log2(ring size in qwords), and PM4_BUFFER_DL_WPTR (a dword
 * index, bit 31 = "list done" flag) advances the tail.  Type-0/1 packets
 * are register writes and replay through the ordinary MMIO path, driving
 * the same blitter the PIO path uses.  Unknown type-3 opcodes are skipped
 * by their length field.  Packet encodings follow the RAGE 128 PM4
 * specification as used by XFree86 4.x r128_reg.h and the Linux r128 DRM.
 */
/*
 * PM4 addresses are card "VM space" addresses, not bus addresses.  Three
 * translation regimes, in priority order:
 *
 * 1. The r128 PCI pseudo-GART (PCI_GART_PAGE, 0x017c): a page table of
 *    little-endian physical page addresses.  The XP inbox driver runs the ring
 *    at VM offset 0 with the bus-master force-to-PCI bits set (BM_CHUNK_0_VAL
 *    bits 21-23); the r128 DRM in PCI (scatter-gather) mode uses this too.
 *    This GART is 32-bit and cannot reach DRAM above 4 GiB.
 *
 * 2. AGP mode: the r128 DRM, when agpgart is present, places its ring and
 *    buffers in AGP memory and points AGP_BASE (0x0170) at the chipset AGP
 *    aperture bus base (the i460 gart_bus_addr).  Two kinds of card address
 *    reach here in this mode, and the DRM addresses them differently:
 *      - the *ring* is imaged in the card's MC space at a fixed offset
 *        R128_AGP_OFFSET (0x02000000; the "AGP system memory image" of
 *        RRG-G04500-C sec 2.2.1, at AGP_APER_OFFSET), so PM4_BUFFER_OFFSET is
 *        AGP_BASE-relative: a vm in [R128_AGP_OFFSET, AGP_BASE) maps to AGP bus
 *        AGP_BASE + (vm - R128_AGP_OFFSET);
 *      - an *indirect buffer* is referenced by PM4_IW_INDOFF = buf->bus_address
 *        (Linux drm r128_cce_dispatch_indirect), which is already the absolute
 *        AGP bus address (dev->agp->base + offset), i.e. vm >= AGP_BASE, and is
 *        used as-is.
 *    Either way the resulting AGP bus address is issued through the 460GX GXB
 *    IOMMU, whose GART relocates the 4 KiB aperture page to 36-bit DRAM --
 *    reaching above 4 GiB.
 *
 * 3. Otherwise low addresses are local video memory, and anything past it is a
 *    raw bus address.
 */
#define ATI_R100_CP_CSQ_CNTL    0x0740
#define ATI_R100_SCRATCH_UMSK   0x0770
#define ATI_R100_SCRATCH_ADDR   0x0774

/*
 * The Radeon's memory map as its engines see it (D11): VRAM where
 * MC_FB_LOCATION puts it, the AIC PCI GART, and the PCI bus for the rest
 * (the 2.4 DRM writes a bus address to CP_RB_RPTR_ADDR, radeon_cp.c
 * radeon_cp_init_ring_buffer); ati_r100_gpu_read/write() decode it.
 */
static uint32_t ati_r100_mc_ldl(ATIVGAState *s, uint32_t mc)
{
    uint32_t le;

    if (!ati_r100_gpu_read(s, mc, &le, sizeof(le))) {
        return 0;
    }
    return le32_to_cpu(le);
}

static void ati_r100_mc_stl(ATIVGAState *s, uint32_t mc, uint32_t val)
{
    uint32_t le = cpu_to_le32(val);

    ati_r100_gpu_write(s, mc, &le, sizeof(le), true);
}

/*
 * CP_CSQ_CNTL's mode (bits 31:28) is the Rage 128's PM4 mode field: Linux
 * radeon_reg.h names 0-4 and 15 as r128_reg.h does (0 off, 2 ring by bus
 * master, 4 ring and indirect buffers by bus master), and ati2mtag uses 8,
 * the Rage 128's 64BM_64VCBM_64INDBM.  The ring is fetched by bus master in
 * the even modes 2-8, indirect buffers in 3-8; odd modes and 15 feed the
 * ring through CP_CSQ_APER by PIO, which no driver here does.
 */
static unsigned ati_r100_csq_mode(ATIVGAState *s)
{
    return ati_r100_reg(s, ATI_R100_CP_CSQ_CNTL) >> 28;
}

static bool ati_r100_csq_ring_bm(ATIVGAState *s)
{
    unsigned mode = ati_r100_csq_mode(s);

    return mode >= 2 && mode <= 8 && !(mode & 1);
}

static bool ati_r100_csq_ind_bm(ATIVGAState *s)
{
    unsigned mode = ati_r100_csq_mode(s);

    return mode >= 3 && mode <= 8;
}

/*
 * SCRATCH_REG0-5 written while their SCRATCH_UMSK bit is set are copied to
 * SCRATCH_ADDR + 4n (address in bits 31:5, r100d.h); the DRMs read their
 * buffers' ages there, and the 2.4 DRM tests it with 0xdeadbeef
 * (radeon_cp_init_ring_buffer).
 */
static void ati_r100_scratch_wb(ATIVGAState *s, unsigned i)
{
    if (ati_r100_reg(s, ATI_R100_SCRATCH_UMSK) & BIT(i)) {
        ati_r100_mc_stl(s, (ati_r100_reg(s, ATI_R100_SCRATCH_ADDR) &
                            ~0x1fu) + i * 4, s->regs.gui_scratch[i]);
    }
}

/*
 * The table of the PCI GART, or 0 without one: PCI_GART_PAGE bit 0 is
 * PCI_GART_DIS, "required if AGP is used" (RRG-G04100-C p. 4-12).
 */
uint32_t ati_r128_gart(ATIVGAState *s)
{
    uint32_t page = ati_init_aux(s, 0x017c);

    return page & 1 ? 0 : page & ~0xfffu;
}

/* n dwords for the CCE of the Rage 128: packets and vertex lists. */
void ati_cce_vm_read(ATIVGAState *s, uint32_t vm, uint32_t *w, unsigned n)
{
    uint32_t gart = ati_r128_gart(s);
    uint32_t agp_base = ati_init_aux(s, 0x0170);        /* AGP_BASE */

    for (vm &= ~3u; n; ) {
        unsigned run = MIN(n, (0x1000 - (vm & 0xfff)) / 4), i;

        if (gart) {
            uint32_t off = vm >= R128_AGP_OFFSET ? vm - R128_AGP_OFFSET : vm;
            uint32_t ent;

            pci_dma_read(&s->dev, gart + ((off >> 12) & 0x1fff) * 4,
                         &ent, sizeof(ent));
            ent = le32_to_cpu(ent);
            pci_dma_read(&s->dev, (ent & ~0xfffu) | (off & 0xfff), w,
                         run * 4);
        } else if (agp_base && vm >= R128_AGP_OFFSET) {
            hwaddr bus = vm >= agp_base ?
                         vm :                       /* INDOFF: absolute */
                         (hwaddr)agp_base + (vm - R128_AGP_OFFSET);  /* ring */

            pci_dma_read(&s->dev, bus, w, run * 4);
        } else if ((uint64_t)vm + run * 4 <= s->vga.vram_size) {
            memcpy(w, s->vga.vram_ptr + vm, run * 4);
        } else {
            pci_dma_read(&s->dev, vm, w, run * 4);
        }
        for (i = 0; i < run; i++) {
            le32_to_cpus(&w[i]);
        }
        w += run;
        vm += run * 4;
        n -= run;
    }
}

static uint32_t ati_cce_vm_dword(ATIVGAState *s, uint32_t vm)
{
    uint32_t v;

    if (!ati_is_rage128(s)) {
        return ati_r100_mc_ldl(s, vm);
    }
    ati_cce_vm_read(s, vm, &v, 1);
    return v;
}

static uint32_t ati_cce_ring_dword(ATIVGAState *s, uint32_t base,
                                   uint32_t mask, uint32_t idx)
{
    return ati_cce_vm_dword(s, base + ((idx & mask) << 2));
}

/*
 * Type-3 engine-command packets, as emitted by the XP inbox ati2draa
 * display driver (measured from a live ring) and the r128 DRM
 * (Linux 2.4.18 drivers/char/drm/r128_state.c).  Payload dwords are the
 * values of documented GUI registers, so each packet decomposes into the
 * same ati_mm_write() sequence a PIO client would issue; the write to the
 * width/height register fires the blit.
 *
 * Layout common to the CNTL ops: DP_GUI_MASTER_CNTL first, and its low
 * bits announce which state dwords follow: bit 0 = SRC_PITCH_OFFSET,
 * bit 1 = DST_PITCH_OFFSET, bit 3 = SC_TOP_LEFT + SC_BOTTOM_RIGHT.
 * The brush field then decides brush colour dwords (solid = one
 * DP_BRUSH_FRGD_CLR; none = nothing), and the trailing dwords are
 * per-rectangle coordinates.  NEXT_CHAR carries no GMC at all - it draws
 * one glyph with the state a preceding HOSTDATA_BLT packet loaded.
 */
uint32_t ati_cce_next(ATICCEReader *r)
{
    if (r->pos >= r->count) {
        return 0;
    }
    return ati_cce_ring_dword(r->s, r->base, r->mask, r->rptr + r->pos++);
}

bool ati_cce_has(const ATICCEReader *r, unsigned n)
{
    return r->pos + n <= r->count;
}

/*
 * The Radeon's SETTINGS end with the brush, by its type in GUI_CONTROL bits
 * 7:4, and BRUSH_Y_X only when bit 31 (BRUSH_FLAG) is set (AMD R5xx
 * Acceleration v1.5, SETTINGS.SETUP_BODY and BRUSH_PACKET).  ati2mtag sends
 * its patterns with bit 31 clear.
 */
static bool ati_r100_cce_brush(ATIVGAState *s, ATICCEReader *rd, uint32_t gmc)
{
    unsigned n, i;

    switch ((gmc >> 4) & 0xf) {
    case 0: /* 8x8 mono pattern, background and foreground */
        ati_mm_write(s, DP_BRUSH_BKGD_CLR, ati_cce_next(rd), 4);
        /* fall through */
    case 1: /* 8x8 mono pattern, foreground only */
        ati_mm_write(s, DP_BRUSH_FRGD_CLR, ati_cce_next(rd), 4);
        ati_mm_write(s, BRUSH_DATA0, ati_cce_next(rd), 4);
        ati_mm_write(s, BRUSH_DATA1, ati_cce_next(rd), 4);
        break;
    case 6: /* 32x1 mono pen, background and foreground */
        ati_mm_write(s, DP_BRUSH_BKGD_CLR, ati_cce_next(rd), 4);
        /* fall through */
    case 7: /* 32x1 mono pen, foreground only */
        ati_mm_write(s, DP_BRUSH_FRGD_CLR, ati_cce_next(rd), 4);
        ati_mm_write(s, BRUSH_DATA0, ati_cce_next(rd), 4);
        break;
    case 10: /* 8x8 colour pattern, 16 dwords per byte of a pixel */
        switch ((gmc >> 8) & 0xf) {
        case 2:
            n = 16;
            break;
        case 3:
        case 4:
            n = 32;
            break;
        case 6:
            n = 64;
            break;
        default:
            return false;
        }
        for (i = 0; i < n; i++) {
            ati_mm_write(s, BRUSH_DATA0 + i * 4, ati_cce_next(rd), 4);
        }
        break;
    case 13: /* solid colour */
    case 14:
        ati_mm_write(s, DP_BRUSH_FRGD_CLR, ati_cce_next(rd), 4);
        break;
    case 15: /* none */
        break;
    default:
        return false;
    }
    if (gmc & BIT(31)) {
        ati_mm_write(s, BRUSH_Y_X, ati_cce_next(rd), 4);
    }
    return true;
}

/*
 * The brush packet of the Rage 128's SETTINGS, by its type in GUI_CONTROL
 * bits 7:4 (SDK Table F-2), and BRUSH_Y_X when bit 31 is set (Table 4-16).
 */
static bool ati_r128_cce_brush(ATIVGAState *s, ATICCEReader *rd, uint32_t gmc)
{
    static const uint8_t mono_dwords[10] = { 2, 2, 1, 1, 1, 1, 1, 1, 32, 32 };
    unsigned type = extract32(gmc, 4, 4);
    unsigned n = 0, i;

    switch (type) {
    case 0 ... 9:   /* mono; an odd type leaves the background alone */
        if (!(type & 1)) {
            ati_mm_write(s, DP_BRUSH_BKGD_CLR, ati_cce_next(rd), 4);
        }
        ati_mm_write(s, DP_BRUSH_FRGD_CLR, ati_cce_next(rd), 4);
        n = mono_dwords[type];
        break;
    case 10:        /* 8x8 colour */
    case 11:        /* 8x1 colour */
    case 12:        /* 1x8 colour */
        switch (extract32(gmc, 8, 4)) {
        case 2:
            n = 2;
            break;
        case 3:
        case 4:
            n = 4;
            break;
        case 5:
        case 6:
            n = 8;
            break;
        default:
            return false;
        }
        n *= type == 10 ? 8 : 1;
        break;
    case 13:        /* solid colour */
        ati_mm_write(s, DP_BRUSH_FRGD_CLR, ati_cce_next(rd), 4);
        break;
    case 15:        /* none */
        break;
    default:
        return false;
    }
    for (i = 0; i < n; i++) {
        ati_mm_write(s, BRUSH_DATA0 + i * 4, ati_cce_next(rd), 4);
    }
    if (gmc & GMC_LD_BRUSH_Y_X) {
        ati_mm_write(s, BRUSH_Y_X, ati_cce_next(rd), 4);
    }
    return true;
}

/*
 * A corner of a scissor in a packet.  After SET_MODE_24BPP the microcode turns
 * the X coordinate of a pixel into that of its first or last byte (words BFh
 * and A0h of the microcode of ati2draa, with the subroutines at A8h and A9h).
 */
static void ati_cce_scissor(ATIVGAState *s, hwaddr reg, uint32_t corner,
                            bool right)
{
    if (ati_is_rage128(s) && s->r128.mode_24bpp) {
        corner = deposit32(corner, 0, 16, corner * 3 + (right ? 2 : 0));
    }
    ati_mm_write(s, reg, corner, 4);
}

static bool ati_cce_gmc_prefix(ATIVGAState *s, ATICCEReader *rd)
{
    uint32_t gmc = ati_cce_next(rd);

    ati_mm_write(s, DP_GUI_MASTER_CNTL, gmc, 4);
    if (gmc & GMC_SRC_PITCH_OFFSET_CNTL) {
        ati_mm_write(s, SRC_PITCH_OFFSET, ati_cce_next(rd), 4);
    }
    if (gmc & GMC_DST_PITCH_OFFSET_CNTL) {
        ati_mm_write(s, DST_PITCH_OFFSET, ati_cce_next(rd), 4);
    }
    if (gmc & GMC_SRC_CLIPPING) {
        ati_cce_scissor(s, SRC_SC_BOTTOM_RIGHT, ati_cce_next(rd), true);
    }
    if (gmc & GMC_DST_CLIPPING) {
        ati_cce_scissor(s, SC_TOP_LEFT, ati_cce_next(rd), false);
        ati_cce_scissor(s, SC_BOTTOM_RIGHT, ati_cce_next(rd), true);
    }
    return ati_is_rage128(s) ? ati_r128_cce_brush(s, rd, gmc) :
                               ati_r100_cce_brush(s, rd, gmc);
}

static void ati_cce_host_data(ATIVGAState *s, ATICCEReader *rd, uint32_t n)
{
    while (n-- && ati_cce_has(rd, 1)) {
        ati_mm_write(s, HOST_DATA0, ati_cce_next(rd), 4);
    }
    ati_host_data_finish(s);
}

/*
 * The spans of a polyscanline: the thickness and top, then n segments of
 * (end << 16) | start, x-coordinates "ranging from -8192 to 8191" (SDK Tables
 * F-28 and F-38).
 */
static void ati_cce_scanline(ATIVGAState *s, ATICCEReader *rd, uint32_t n)
{
    uint32_t height_top = ati_cce_next(rd);
    uint32_t h = (height_top >> 16) & 0x3fff;

    while (n-- && ati_cce_has(rd, 1)) {
        uint32_t seg = ati_cce_next(rd);
        int x0 = ati_sext14(seg);
        int x1 = ati_sext14(seg >> 16);

        if (x1 > x0 && h) {
            ati_mm_write(s, DST_Y_X, (height_top << 16) | (seg & 0xffff), 4);
            ati_mm_write(s, DST_HEIGHT_WIDTH, h << 16 | (x1 - x0), 4);
        }
    }
}

/*
 * A 2D drawing packet's opcode bit 7 (the "CNTL_" 0x9x form) selects whether
 * the packet carries a leading SETTINGS block (SDK Table 4-14/4-15): the GUI
 * control word (DP_GUI_MASTER_CNTL) and its optional SETUP_BODY (pitch/offset,
 * scissor, brush).  The plain 0x1x form omits SETTINGS and the engine draws
 * with the already-programmed registers.  The ATI-private glyph-cache blit
 * 0x28 also carries a SETTINGS block despite bit 7 being clear.
 */
static bool ati_cce_has_settings(uint32_t op)
{
    return (op & 0x80) || op == 0x28;
}

static bool ati_cce_settings(ATIVGAState *s, ATICCEReader *rd, uint32_t op)
{
    return !ati_cce_has_settings(op) || ati_cce_gmc_prefix(s, rd);
}

/* Hand a 3D packet's payload to the 3D engine. */
static bool ati_r100_cce_3d(ATIVGAState *s, ATICCEReader *rd, uint32_t op)
{
    g_autofree uint32_t *payload = NULL;
    unsigned int i;

    if (rd->count > (1U << 14)) {
        return false;
    }
    payload = g_new(uint32_t, rd->count ? rd->count : 1);
    for (i = 0; i < rd->count; i++) {
        payload[i] = ati_cce_next(rd);
    }
    return ati_r100_3d_packet3(s, op, payload, rd->count);
}

static bool ati_cce_execute_type3(ATIVGAState *s, uint32_t base,
                                  uint32_t mask, uint32_t rptr,
                                  uint32_t count, uint32_t op)
{
    ATICCEReader rd = { s, base, mask, rptr, count, 0 };
    uint32_t n;

    if (!ati_is_rage128(s)) {
        switch (op) {
        case 0x24: /* LOAD_MICROCODE */
        case 0x26: /* WAIT_FOR_IDLE: each packet completes before the next */
            return true;
        case 0x16: /* the Rage 128's scaler */
        case 0x17:
        case 0x96:
        case 0x97:
            return false;
        case 0x23: /* the R100's 3D packets (radeon_reg.h), ati_r100_3d.c */
        case 0x25:
        case 0x28:
        case 0x29:
        case 0x2a:
        case 0x2f:
        case 0x32:
        case 0x34:
        case 0x35:
        case 0x36:
            return ati_r100_cce_3d(s, &rd, op);
        }
    }
    switch (op) {
    case 0x10: /* NOP: no payload, no effect.  The ring padder and DRM sync
                * paths emit type-3 NOPs; handle it explicitly so it is not
                * counted (and logged once) as an unhandled packet. */
        return true;
    case 0x1f: /* SET_MODE_24BPP (SDK F.23): see ati_cce_scissor() */
        s->r128.mode_24bpp = ati_cce_next(&rd) & 1;
        return true;
    case 0x19: /* NEXT_CHAR: (y,x), (h,w), inline monochrome bits */
    case 0x99: /* CNTL_NEXT_CHAR: as NEXT_CHAR with a leading SETTINGS block */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        if (!ati_cce_has(&rd, 2)) {
            return false;
        }
        ati_mm_write(s, DST_Y_X, ati_cce_next(&rd), 4);
        ati_mm_write(s, DST_HEIGHT_WIDTH, ati_cce_next(&rd), 4);
        ati_cce_host_data(s, &rd, UINT32_MAX);
        return true;
    case 0x1e: /* SET_SCISSORS */
        if (!ati_cce_has(&rd, 2)) {
            return false;
        }
        ati_cce_scissor(s, SC_TOP_LEFT, ati_cce_next(&rd), false);
        ati_cce_scissor(s, SC_BOTTOM_RIGHT, ati_cce_next(&rd), true);
        return true;
    case 0x18: /* POLYSCANLINES: plain form, no SETTINGS */
    case 0x98: /* CNTL_POLYSCANLINES: fill a polygon as horizontal spans.  The
                * Windows driver draws 3D window borders (e.g. Internet
                * Explorer's client edge) this way, with only the setup here
                * and the spans in the PLY_NEXTSCAN (0x1d) packets that
                * follow. */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        /* SCAN_COUNT, then {segments, thickness and top, segment...} */
        for (n = ati_cce_next(&rd); n && ati_cce_has(&rd, 2); n--) {
            uint32_t segments = ati_cce_next(&rd);

            ati_cce_scanline(s, &rd, segments);
        }
        return true;
    case 0x1d: /* PLY_NEXTSCAN: one more polyscanline with the same setup */
        if (!ati_cce_has(&rd, 2)) {
            return false;
        }
        ati_cce_scanline(s, &rd, UINT32_MAX);
        return true;
    case 0x11: /* PAINT: plain form, no SETTINGS */
    case 0x91: /* CNTL_PAINT: one rect given as two corners (like SET_SCISSORS),
                * top-left then bottom-right, each packed (y << 16) | x.  The
                * Windows DirectDraw colour-fill (DdBlt DDBLT_COLORFILL) uses
                * this packet; PAINT_MULTI below instead carries (x,y)+(w,h),
                * so the two must be decoded differently. */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        while (ati_cce_has(&rd, 2)) {
            uint32_t tl = ati_cce_next(&rd);
            uint32_t br = ati_cce_next(&rd);
            int w = ati_sext14(br) - ati_sext14(tl);
            int h = ati_sext14(br >> 16) - ati_sext14(tl >> 16);

            if (w <= 0 || h <= 0) {
                continue;
            }
            ati_mm_write(s, DST_Y_X, tl, 4);
            ati_mm_write(s, DST_HEIGHT_WIDTH,
                         ((uint32_t)h << 16) | (uint32_t)w, 4);
        }
        return true;
    case 0x1a: /* PAINT_MULTI: plain form, no SETTINGS */
    case 0x9a: /* CNTL_PAINT_MULTI: rects as (x<<16|y), (w<<16|h) */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        while (ati_cce_has(&rd, 2)) {
            ati_mm_write(s, DST_X_Y, ati_cce_next(&rd), 4);
            ati_mm_write(s, DST_WIDTH_HEIGHT, ati_cce_next(&rd), 4);
        }
        return true;
    case 0x15: /* POLYLINE: plain form, no SETTINGS */
    case 0x95: /* CNTL_POLYLINE: brush colour, then points as (y<<16|x) */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        if (!ati_cce_has(&rd, 2)) {
            return false;
        }
        if (ati_is_rage128(s)) {
            uint32_t from = ati_cce_next(&rd);

            /* The pattern of a styled line runs on over the joints. */
            s->regs.dp_cntl |= DST_POLYLINE_NONLAST;
            while (ati_cce_has(&rd, 1)) {
                uint32_t to = ati_cce_next(&rd);

                if (!ati_cce_has(&rd, 1)) {
                    s->regs.dp_cntl &= ~DST_POLYLINE_NONLAST;
                }
                ati_r128_line_to(s, from, to);
                from = to;
            }
            return true;
        }
        ati_mm_write(s, DST_LINE_START, ati_cce_next(&rd), 4);
        s->regs.dp_cntl |= DST_POLYLINE_NONLAST;    /* as on the Rage 128 */
        while (ati_cce_has(&rd, 1)) {
            uint32_t to = ati_cce_next(&rd);

            if (!ati_cce_has(&rd, 1)) {
                s->regs.dp_cntl &= ~DST_POLYLINE_NONLAST;
            }
            ati_mm_write(s, DST_LINE_END, to, 4);
        }
        return true;
    case 0x9c: /* CNTL_TRANS_BITBLT: colour-keyed copy (masked icons) */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        if (!ati_cce_has(&rd, 6)) {
            return false;
        }
        ati_mm_write(s, CLR_CMP_CNTL, ati_cce_next(&rd), 4);
        ati_mm_write(s, CLR_CMP_CLR_SRC, ati_cce_next(&rd), 4);
        ati_mm_write(s, CLR_CMP_CLR_DST, ati_cce_next(&rd), 4);
        ati_mm_write(s, SRC_X_Y, ati_cce_next(&rd), 4);
        ati_mm_write(s, DST_X_Y, ati_cce_next(&rd), 4);
        ati_mm_write(s, DST_WIDTH_HEIGHT, ati_cce_next(&rd), 4);
        /*
         * The compare stays programmed in the register file, so clear it
         * again: ordinary blits that follow must not be colour-keyed.
         */
        ati_mm_write(s, CLR_CMP_CNTL, 0, 4);
        return true;
    case 0x12: /* BITBLT: plain form, no SETTINGS */
    case 0x1b: /* BITBLT_MULTI: plain form, no SETTINGS */
    case 0x28: /* CNTL_BITBLT as used by ati2draa's glyph cache (carries
                * SETTINGS despite bit 7 being clear) */
    case 0x92: /* CNTL_BITBLT */
    case 0x9b: /* CNTL_BITBLT_MULTI */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        while (ati_cce_has(&rd, 3)) {
            ati_mm_write(s, SRC_X_Y, ati_cce_next(&rd), 4);
            ati_mm_write(s, DST_X_Y, ati_cce_next(&rd), 4);
            ati_mm_write(s, DST_WIDTH_HEIGHT, ati_cce_next(&rd), 4);
        }
        return true;
    case 0x14: /* HOSTDATA_BLT: plain form, no SETTINGS */
    case 0x94: /* CNTL_HOSTDATA_BLT: colours, then optional rect + data */
        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        if (!ati_cce_has(&rd, 2)) {
            return false;
        }
        ati_mm_write(s, DP_SRC_FRGD_CLR, ati_cce_next(&rd), 4);
        ati_mm_write(s, DP_SRC_BKGD_CLR, ati_cce_next(&rd), 4);
        /*
         * Then any number of characters: (y,x), (h,w), a dword count and the
         * data (SDK Tables F-12 and F-13).  ati2draa sends none, to load the
         * text state that subsequent NEXT_CHAR packets use.
         */
        while (ati_cce_has(&rd, 3)) {
            ati_mm_write(s, DST_Y_X, ati_cce_next(&rd), 4);
            ati_mm_write(s, DST_HEIGHT_WIDTH, ati_cce_next(&rd), 4);
            n = ati_cce_next(&rd);
            ati_cce_host_data(s, &rd, n);
        }
        return true;
    case 0x16: /* SCALING: plain form, no SETTINGS */
    case 0x17: /* TRANS_SCALING: plain form, no SETTINGS */
    case 0x96: /* SCALE: stretch a source bitmap into a destination rect */
    case 0x97: { /* TRANS_SCALE: as SCALE, behind the three compare dwords */
        bool trans = (op & 0x7f) == 0x17;
        uint32_t db[11];
        unsigned i;

        if (!ati_cce_settings(s, &rd, op)) {
            return false;
        }
        if (!ati_cce_has(&rd, trans ? 14 : 11)) {
            return false;
        }
        if (trans) {
            ati_mm_write(s, CLR_CMP_CNTL, ati_cce_next(&rd), 4);
            ati_mm_write(s, CLR_CMP_CLR_SRC, ati_cce_next(&rd), 4);
            ati_mm_write(s, CLR_CMP_CLR_DST, ati_cce_next(&rd), 4);
        }
        for (i = 0; i < 11; i++) {
            db[i] = ati_cce_next(&rd);
        }
        ati_scale_blt(s, db);
        if (trans) {
            ati_mm_write(s, CLR_CMP_CNTL, 0, 4);    /* as TRANS_BITBLT */
        }
        return true;
    }
    case 0x23: /* 3D_RNDR_GEN_INDX_PRIM: vertices in a buffer */
    case 0x25: /* 3D_RNDR_GEN_PRIM: vertices inline in the ring */
    case 0x2e: /* NEXT_VERTEX_BUNDLE: more indices for the last 23h */
        return ati_r128_3d_packet(s, &rd, op);
    case 0x2c: /* LOAD_PALETTE: a datatype word (1 = 16 entries, else 256),
                * then the colours (B[7:0] G[15:8] R[23:16] A[31:24]) */
    {
        /*
         * The Rage 128's is the palette of the scaler (SDK F.21), the
         * Radeon's that of the 2D engine's 8bpp source translation, in
         * destination format (R5xx guide 6.2.2.12); ati2dvag sends one before
         * its palettized bitmaps.  Neither is the display's.
         */
        uint32_t *clut = ati_is_rage128(s) ? s->r128.scale_clut :
                                             s->r100_clut;
        unsigned i;

        if (!ati_cce_has(&rd, 1)) {
            return false;
        }
        n = ati_cce_next(&rd) == 1 ? 16 : 256;
        for (i = 0; i < n && ati_cce_has(&rd, 1); i++) {
            clut[i] = ati_cce_next(&rd);
        }
        return true;
    }
    case 0x2d: /* PURGE: purge the pixel cache (SDK opcode summary).  This
                * model executes each packet synchronously and has no pixel
                * cache, so there is nothing to flush -- treat it as a no-op
                * rather than an unhandled packet. */
        return true;
    default:
        return false;
    }
}

/*
 * Process a stream of PM4 packets from [rptr, wptr) within a dword-addressed
 * window (base is a card VM byte address, mask the power-of-two index mask).
 * Shared by the ring-buffer engine and the indirect-buffer launcher: the ring
 * is a circular window sized by PM4_BUFFER_CNTL, an indirect buffer a linear
 * span [0, INDSIZE).  `guard` bounds the packet count at the window size so a
 * malformed length field (a type-3 count that skips the tail pointer) cannot
 * spin forever -- the circular `rptr != wptr` test alone does not bound this.
 */
static void ati_cce_run(ATIVGAState *s, uint32_t base, uint32_t mask,
                        uint32_t rptr, uint32_t wptr)
{
    uint32_t guard = mask + 2;

    while (rptr != wptr && guard--) {
        uint32_t hdr = ati_cce_ring_dword(s, base, mask, rptr++);
        uint32_t count = ((hdr >> 16) & 0x3fff) + 1;
        unsigned i;

        switch (hdr >> 30) {
        case 0: /* type 0: write count registers starting at bits 12:0 */
        {
            uint32_t reg = (hdr & 0x1fff) << 2;
            bool one_reg = hdr & 0x8000; /* all data to the same register */

            for (i = 0; i < count && rptr != wptr; i++) {
                uint32_t data = ati_cce_ring_dword(s, base, mask, rptr++);

                ati_mm_write(s, reg + (one_reg ? 0 : i * 4), data, 4);
            }
            break;
        }
        case 1: /* type 1: two scattered register writes */
        {
            uint32_t reg0 = (hdr & 0x7ff) << 2;
            uint32_t reg1 = ((hdr >> 11) & 0x7ff) << 2;

            if (rptr != wptr) {
                ati_mm_write(s, reg0, ati_cce_ring_dword(s, base, mask,
                                                         rptr++), 4);
            }
            if (rptr != wptr) {
                ati_mm_write(s, reg1, ati_cce_ring_dword(s, base, mask,
                                                         rptr++), 4);
            }
            break;
        }
        case 2: /* type 2: filler */
            break;
        case 3: /* type 3: engine command */
        {
            uint32_t op = (hdr >> 8) & 0xff;

            if (trace_event_get_state_backends(TRACE_ATI_CCE_PACKET3)) {
                trace_ati_cce_packet3(op, count,
                                      ati_cce_ring_dword(s, base, mask, rptr),
                                      ati_cce_ring_dword(s, base, mask,
                                                         (rptr + 1) & mask));
            }
            if (!ati_cce_execute_type3(s, base, mask, rptr, count, op)) {
                static uint32_t warned[8];

                if (!(warned[op >> 5] & (1u << (op & 31)))) {
                    warned[op >> 5] |= 1u << (op & 31);
                    qemu_log_mask(LOG_UNIMP,
                                  "ati: unhandled CCE type-3 packet 0x%02x\n",
                                  op);
                }
            }
            rptr = (rptr + count) & mask;
            break;
        }
        }
        rptr &= mask;
    }
}

/*
 * Launch an indirect buffer (PM4_IW_INDOFF / PM4_IW_INDSIZE).  The r128 DRM
 * (unlike the XP inbox driver, which inlines type-3 packets in the ring)
 * batches all 2D work into DMA buffers and only writes the buffer's card VM
 * byte offset and dword length into the ring; writing INDSIZE makes the CCE
 * fetch and run that buffer as an ordinary packet stream.  Without this every
 * drawing command the DRM issues -- the whole X server render path -- is
 * silently discarded.  Guard against a buffer that itself writes INDSIZE so a
 * recursive launch cannot run away.
 */
static void ati_cce_execute_indirect(ATIVGAState *s)
{
    /* IB_BUFSZ, bits 22:0 (R5xx guide, CP_IB_BUFSZ) */
    uint32_t size = extract32(s->cce_indsize, 0, 23);
    uint32_t mask;

    if (s->cce_in_indirect || !size) {
        return;
    }
    /* The window is longer than the buffer: its index must reach the end. */
    mask = (uint32_t)pow2ceil(size + 1) - 1;
    s->cce_in_indirect = true;
    ati_cce_run(s, s->cce_indoff, mask, 0, size);
    s->cce_in_indirect = false;
}

static void ati_cce_execute(ATIVGAState *s, uint32_t rptr, uint32_t wptr)
{
    int off_slot = ati_init_aux_slot(0x0700);
    int cntl_slot = ati_init_aux_slot(0x0704);
    uint32_t base, mask;
    unsigned l2qw;

    if (off_slot < 0 || cntl_slot < 0) {
        return;
    }
    base = s->regs.init_aux[off_slot] & ~0x03u;
    l2qw = s->regs.init_aux[cntl_slot] & 0x3f;
    /*
     * Mode 0 in PM4_BUFFER_CNTL bits 31:28 is PM4_NONPM4 - no command
     * engine.  A base of 0 is valid: the XP driver runs its ring at card
     * VM address 0 (translated through the PCI GART).
     */
    if (!((s->regs.init_aux[cntl_slot] >> 28) & 0xf) || l2qw > 17) {
        return;
    }
    mask = (2u << l2qw) - 1;    /* ring size in dwords, power of two */
    rptr &= mask;
    wptr &= mask;

    ati_cce_run(s, base, mask, rptr, wptr);
}

/*
 * The Radeon's ring: CP_RB_BASE (700h) a card address, CP_RB_CNTL (704h)
 * with RB_BUFSZ in bits 5:0 for 2 << RB_BUFSZ dwords and RB_NO_UPDATE in bit
 * 27, CP_RB_RPTR_ADDR (70Ch) for the read pointer's copy in memory
 * (radeon_reg.h, r100d.h; r100.c r100_cp_init).  It runs when the write
 * pointer moves, to the end, in the packet engine the Rage 128 uses.
 */
static void ati_r100_cp_run(ATIVGAState *s)
{
    uint32_t cntl = s->regs.init_aux[ati_init_aux_slot(0x0704)];
    uint32_t base = s->regs.init_aux[ati_init_aux_slot(0x0700)] & ~3u;
    uint32_t wb = s->regs.init_aux[ati_init_aux_slot(0x070c)] & ~3u;
    unsigned bufsz = cntl & 0x3f;
    uint32_t mask;

    if (!ati_r100_csq_ring_bm(s) || bufsz > 20 || s->r100_cp_active) {
        return;
    }
    mask = (2u << bufsz) - 1;
    s->r100_cp_active = true;
    ati_cce_run(s, base, mask, s->regs.pm4_dl_rptr & mask,
                s->regs.pm4_dl_wptr & mask);
    s->r100_cp_active = false;
    s->regs.pm4_dl_rptr = s->regs.pm4_dl_wptr & mask;
    if (!(cntl & BIT(27))) {
        ati_r100_mc_stl(s, wb, s->regs.pm4_dl_rptr);
    }
}

/*
 * PLL_WR_EN gates CLOCK_CNTL_DATA writes on the Rage 128 (RRG-G04500-C,
 * CLOCK_CNTL_INDEX).  The RV100 takes them without it: HP-UX 11.22's XFree86
 * radeon, which picks its PLL index mask by the RV100's device ID, clears
 * PLL_WR_EN when it selects a register to read, then writes that register and
 * reads it back until it matches.  Inferred from that driver, not measured.
 */
static void ati_pll_write(ATIVGAState *s, uint32_t data)
{
    unsigned idx = s->regs.clock_cntl_index & 0x3f;

    if ((!ati_is_rage128(s) || (s->regs.clock_cntl_index & PLL_WR_EN)) &&
        idx < ati_pll_count(s)) {
        s->regs.pll_regs[idx] = data;
        s->pll_written |= BIT_ULL(idx);
        if (idx >= PPLL_REF_DIV && idx <= VCLK_ECP_CNTL) {
            s->vga.update_retrace_info(&s->vga);
            ati_crtc_retime(s);
        }
    }
}

/*
 * A PLL register read that only the reset value answers, and that value is
 * 0: the model has no state behind it.  Report each index once, as
 * ati_unimp() does for the register file.
 */
static void ati_pll_unimp(ATIVGAState *s, uint32_t val)
{
    unsigned idx = s->regs.clock_cntl_index & 0x3f;

    if (val || (s->pll_written & BIT_ULL(idx)) ||
        (s->pll_unimp_seen & BIT_ULL(idx))) {
        return;
    }
    s->pll_unimp_seen |= BIT_ULL(idx);
    qemu_log_mask(LOG_UNIMP, "ati-vga: PLL register 0x%02x read before any "
                  "write: 0\n", idx);
}

static uint32_t ati_mm_aper_offset(const ATIVGAState *s, hwaddr addr)
{
    uint32_t offset = (s->regs.mm_index & ~BIT(31)) + addr - MM_DATA;

    /* MM_APER (bit 31) selects Linear Aperture 0; physical VRAM aliases. */
    return offset & (s->vga.vram_size - 1);
}

/*
 * A register the model does not implement: reads give 0 and writes are
 * dropped.  Report each offset once, so a guest run lists what it needs.
 */
static void ati_unimp(ATIVGAState *s, hwaddr addr, bool write, uint64_t data)
{
    unsigned slot = addr / 4;
    unsigned reg = addr & ~3ULL;

    if (slot >= ATI_R100_MMIO_SIZE / 4 || test_and_set_bit(slot, s->unimp_seen)) {
        return;
    }
    if (write) {
        qemu_log_mask(LOG_UNIMP, "ati-vga: unimplemented register 0x%04x %s"
                      " (first access: write 0x%" PRIx64 ")\n",
                      reg, ati_reg_name(reg), data);
    } else {
        qemu_log_mask(LOG_UNIMP, "ati-vga: unimplemented register 0x%04x %s"
                      " (first access: read)\n", reg, ati_reg_name(reg));
    }
}

/*
 * Radeon registers that drivers program and read back, and whose effect the
 * model needs no state for: XP 3790's ati2mtag, XFree86 4.3, radeonfb and
 * Linux KMS use them (RV100 plan, M3).  Offsets: Linux include/video/radeon.h
 * and radeon_reg.h.  DISPLAY_BASE_ADDR is the frame buffer's start in the
 * card's address space, against which CRTC_OFFSET counts.  ati2mtag and KMS
 * set it to the start of MC_FB_LOCATION (ati2mtag: both F000_0000h on zx1;
 * KMS r100_mc_program, r100_mc_resume); XFree86 4.3 and radeonfb write it
 * only for the RS IGPs and leave both at their POST value, 0.  So CRTC_OFFSET
 * alone gives the scan-out offset in VRAM.
 */
static const uint16_t ati_r100_aux_offs[] = {
    DAC_CNTL2,
    0x0094, /* I2C_CNTL_1 */
    0x0188, /* MC_DEBUG */
    0x018c, /* MEM_IO_OE_CNTL */
    0x01c0, /* MPP_TB_CONFIG */
    0x01d0, /* AIC_CNTL */
    0x01d8, /* AIC_PT_BASE */
    0x01dc, /* AIC_LO_ADDR */
    0x01e0, /* AIC_HI_ADDR */
    0x0718, /* CP_RB_WPTR_DELAY */
    0x0740, /* CP_CSQ_CNTL */
    0x0744, /* CP_CSQ_MODE */
    0x0770, /* SCRATCH_UMSK */
    0x0774, /* SCRATCH_ADDR */
    0x07d0, /* CP_ME_CNTL */
    0x1724, /* ISYNC_CNTL */
    0x023c, /* DISPLAY_BASE_ADDR */
    0x027c, /* CRTC_MORE_CNTL */
    0x02f0, /* GRPH_BUFFER_CNTL */
    0x033c, /* CRTC2_DISPLAY_BASE_ADDR */
    0x03f0, /* GRPH2_BUFFER_CNTL */
    0x0d04, /* DAC_MACRO_CNTL */
    0x0d08, /* DISP_PWR_MAN */
    0x0d60, /* DISP_MERGE_CNTL */
    0x1720, /* WAIT_UNTIL */
    0x3250, /* RB3D_ZCACHE_MODE */
    0x3258, /* RB3D_DSTCACHE_MODE */
    0x3428, /* RB2D_DSTCACHE_MODE */
};
QEMU_BUILD_BUG_ON(ARRAY_SIZE(ati_r100_aux_offs) >
                  ARRAY_SIZE(((ATIVGARegs *)0)->r100_aux));

#define ATI_R100_CP_RB_RPTR_WR  0x071c
#define ATI_R100_DC_CTLSTAT     0x1714
#define ATI_R100_SURFACE_CNTL   0x0b00
#define ATI_R100_AP0_SWP_16BPP  BIT(20)
#define ATI_R100_AP0_SWP_32BPP  BIT(21)
#define ATI_R100_RB3D_DC_CTLSTAT 0x325c
#define ATI_R100_RB2D_DC_CTLSTAT 0x342c
#define ATI_R100_SW_INT_TEST    BIT(25)
#define ATI_R100_SW_INT_FIRE    BIT(26)

static int ati_r100_aux_slot(hwaddr addr)
{
    hwaddr i = addr >> 2;

    return i < ARRAY_SIZE(ati_r100_aux_index) ? ati_r100_aux_index[i] - 1 : -1;
}

static void ati_aux_index_init(void)
{
    unsigned i;

    QEMU_BUILD_BUG_ON(ARRAY_SIZE(ati_init_aux_offs) >= UINT8_MAX);
    QEMU_BUILD_BUG_ON(ARRAY_SIZE(ati_r100_aux_offs) >= UINT8_MAX);
    for (i = 0; i < ARRAY_SIZE(ati_init_aux_offs); i++) {
        assert(ati_init_aux_offs[i] / 4 < ARRAY_SIZE(ati_init_aux_index));
        ati_init_aux_index[ati_init_aux_offs[i] / 4] = i + 1;
    }
    for (i = 0; i < ARRAY_SIZE(ati_r100_aux_offs); i++) {
        assert(ati_r100_aux_offs[i] / 4 < ARRAY_SIZE(ati_r100_aux_index));
        ati_r100_aux_index[ati_r100_aux_offs[i] / 4] = i + 1;
    }
}

/* A Radeon register the model only stores (r100_aux or init_aux), by offset. */
uint32_t ati_r100_reg(ATIVGAState *s, hwaddr addr)
{
    int slot = ati_r100_aux_slot(addr);

    if (slot >= 0) {
        return s->regs.r100_aux[slot];
    }
    slot = ati_init_aux_slot(addr);
    return slot >= 0 ? s->regs.init_aux[slot] : 0;
}

/*
 * SURFACEn_LOWER_BOUND, _UPPER_BOUND and _INFO at B04h + 10h * n (Linux
 * radeon_reg.h).  Tiled access through them follows x-tiling
 * (ati_surfaces_update()).
 */
static uint32_t *ati_r100_surface_reg(ATIVGAState *s, hwaddr addr)
{
    unsigned field = (addr & 0xf) / 4;

    if (addr < 0x0b04 || addr > 0x0b7f || field == 0) {
        return NULL;
    }
    return &s->regs.surface[(addr - 0x0b00) / 0x10][field - 1];
}

static void ati_r100_surface_unimp(ATIVGAState *s, hwaddr addr, uint32_t val)
{
    if (s->surface_unimp_seen) {
        return;
    }
    s->surface_unimp_seen = true;
    qemu_log_mask(LOG_UNIMP, "ati-vga: surface tiling without "
                  "x-tiling is not modelled (0x%04x = 0x%08x)\n",
                  (unsigned)addr, val);
}

/*
 * x-tiling: host accesses through the framebuffer aperture between a
 * surface's LOWER_BOUND and UPPER_BOUND (inclusive VRAM offsets) see the tiled
 * buffer there as a linear image with the pitch in INFO (bytes / 16, 0 for no
 * tiling), in the layout of INFO 17:16: colour macro, colour macro and micro,
 * 32-bit or 16-bit depth (Linux r100.c r100_set_surface_reg, radeon_reg.h).
 * SURFACE_CNTL.SURF_TRANSLATION_DIS (bit 8) turns them off.  Aligned
 * accesses of up to 8 bytes stay inside one 16-byte run of every layout.
 *
 * INFO also has the byte swap of the surface, and SURFACE_CNTL that of the
 * rest of the aperture (SURF_AP0_SWP_*, NONSURF_AP0_SWP_*, radeon_reg.h), for
 * a big-endian CPU: HP-UX's X server writes the pointer image through the
 * 32-bit swap.
 */
#define ATI_R100_SURF_TRANSLATION_DIS   BIT(8)

static uint64_t ati_surface_offset(const ATIR100Surface *f, hwaddr rel)
{
    uint32_t y, xbyte;
    uint64_t off = 0;

    if (!f->pitch) {
        return f->lower + rel;
    }
    y = rel / f->pitch;
    xbyte = rel % f->pitch;
    switch (f->mode) {
    case 0:
        ati_r100_tile_offset(ATI_R100_TILE_MACRO, 4, f->pitch, xbyte, y,
                             &off);
        break;
    case 1:
        ati_r100_tile_offset(ATI_R100_TILE_BOTH, 4, f->pitch, xbyte, y, &off);
        break;
    case 2:
        off = ati_r100_depth_offset(4, f->pitch / 4, xbyte / 4, y) +
              (xbyte & 3);
        break;
    default:
        off = ati_r100_depth_offset(2, f->pitch / 2, xbyte / 2, y) +
              (xbyte & 1);
        break;
    }
    return f->lower + off;
}

static uint64_t ati_surface_read(void *opaque, hwaddr addr, unsigned size)
{
    ATIR100Surface *f = opaque;
    uint64_t a = ati_surface_offset(f, addr);

    if (f->lanes && size > 1) {
        uint64_t val = 0;

        for (unsigned i = 0; i < size; i++) {
            val |= ati_surface_read(f, addr + i, 1) << (i * 8);
        }
        return val;
    }
    a ^= f->lanes;
    if (a + size > f->s->vga.vram_size) {
        return 0;
    }
    return ldn_le_p(f->s->vga.vram_ptr + a, size);
}

static void ati_surface_write(void *opaque, hwaddr addr, uint64_t data,
                              unsigned size)
{
    ATIR100Surface *f = opaque;
    uint64_t a = ati_surface_offset(f, addr);

    if (f->lanes && size > 1) {
        for (unsigned i = 0; i < size; i++) {
            ati_surface_write(f, addr + i, (data >> (i * 8)) & 0xff, 1);
        }
        return;
    }
    a ^= f->lanes;
    if (a + size > f->s->vga.vram_size) {
        return;
    }
    stn_le_p(f->s->vga.vram_ptr + a, size, data);
    memory_region_set_dirty(&f->s->vga.vram, a, size);
}

static const MemoryRegionOps ati_surface_ops = {
    .read = ati_surface_read,
    .write = ati_surface_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 1,
    .valid.max_access_size = 8,
    .impl.min_access_size = 1,
    .impl.max_access_size = 8,
};

/*
 * "Both the first and second linear apertures function the same", and each
 * "can have its bi-endian swapping set independently" (RRG-G04100-C,
 * CONFIG_APER_1_BASE).
 */
static uint64_t ati_aper_swap_read(void *opaque, hwaddr addr, unsigned size)
{
    ATIApertureSwap *w = opaque;

    return w->s->vga.vram_ptr[addr ^ w->lanes];
}

static void ati_aper_swap_write(void *opaque, hwaddr addr, uint64_t data,
                                unsigned size)
{
    ATIApertureSwap *w = opaque;

    w->s->vga.vram_ptr[addr ^ w->lanes] = data;
    memory_region_set_dirty(&w->s->vga.vram, addr ^ w->lanes, 1);
}

static const MemoryRegionOps ati_aper_swap_ops = {
    .read = ati_aper_swap_read,
    .write = ati_aper_swap_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 1,
    .valid.max_access_size = 8,
    .impl.min_access_size = 1,
    .impl.max_access_size = 1,
};

/* CONFIG_CNTL APER_n_ENDIAN: 1 swaps 16-bit pixels and 2 32-bit pixels. */
static void ati_r128_config_update(ATIVGAState *s)
{
    unsigned n;

    if (!ati_is_rage128(s)) {
        return;
    }
    memory_region_transaction_begin();
    for (n = 0; n < ARRAY_SIZE(s->aper_swap); n++) {
        unsigned mode = (s->regs.config_cntl >> (n * 2)) & 3;

        s->aper_swap[n].lanes = mode == 1 ? 1 : 3;
        memory_region_set_enabled(&s->aper_swap[n].mr,
                                  mode == 1 || mode == 2);
    }
    portio_list_set_enabled(&s->vga_port_list,
                            !(s->regs.config_cntl & CFG_VGA_IO_DIS));
    memory_region_transaction_commit();
}

static void ati_init_aper_swap(ATIVGAState *s, unsigned n, hwaddr base,
                               uint64_t size)
{
    s->aper_swap[n].s = s;
    memory_region_init_io(&s->aper_swap[n].mr, OBJECT(s), &ati_aper_swap_ops,
                          &s->aper_swap[n], "ati-aperture-swap", size);
    memory_region_set_enabled(&s->aper_swap[n].mr, false);
    memory_region_add_subregion_overlap(&s->linear_aper, base,
                                        &s->aper_swap[n].mr, 2);
}

static void ati_r128_init_apertures(ATIVGAState *s)
{
    uint64_t half = s->linear_aper_sz / 2;
    uint64_t size = MIN(half, s->vga.vram_size);
    unsigned n;

    memory_region_init_alias(&s->linear_aper1, OBJECT(s),
                             "ati-linear-aperture1", &s->vga.vram, 0, size);
    memory_region_add_subregion_overlap(&s->linear_aper, half,
                                        &s->linear_aper1, 1);
    for (n = 0; n < ARRAY_SIZE(s->aper_swap); n++) {
        ati_init_aper_swap(s, n, n * half, size);
    }
}

/* The Radeon's aperture 1 is not modelled: its CONFIG_APER_1_BASE is 0's. */
static void ati_r100_init_apertures(ATIVGAState *s)
{
    unsigned n;

    ati_init_aper_swap(s, 0, 0, MIN(s->linear_aper_sz, s->vga.vram_size));
    for (n = 0; n < ARRAY_SIZE(s->surf); n++) {
        s->surf[n].s = s;
        memory_region_init_io(&s->surf[n].mr, OBJECT(s), &ati_surface_ops,
                              &s->surf[n], "ati-surface", 4 * KiB);
        memory_region_set_enabled(&s->surf[n].mr, false);
        /* above the swap of the rest of the aperture */
        memory_region_add_subregion_overlap(&s->linear_aper, 0,
                                            &s->surf[n].mr, 10 - n);
    }
}

/* SURFACE_CNTL and SURFACEn_INFO bits 21:20, for the first aperture. */
static unsigned ati_r100_swap_lanes(uint32_t val)
{
    return val & ATI_R100_AP0_SWP_32BPP ? 3 :
           val & ATI_R100_AP0_SWP_16BPP ? 1 : 0;
}

static void ati_surfaces_update(ATIVGAState *s)
{
    uint32_t cntl = ati_r100_reg(s, ATI_R100_SURFACE_CNTL);
    unsigned swap = ati_r100_swap_lanes(cntl);
    unsigned n;

    if (ati_is_rage128(s)) {
        return;
    }
    memory_region_transaction_begin();
    s->aper_swap[0].lanes = swap;
    memory_region_set_enabled(&s->aper_swap[0].mr, swap);
    for (n = 0; n < ARRAY_SIZE(s->surf); n++) {
        ATIR100Surface *f = &s->surf[n];
        uint32_t lower = s->regs.surface[n][0];
        uint32_t upper = s->regs.surface[n][1];
        uint32_t info = s->regs.surface[n][2];
        uint32_t pitch = s->r100_tiling ? (info & 0xffff) * 16 : 0;
        unsigned lanes = ati_r100_swap_lanes(info);
        bool enable = !(cntl & ATI_R100_SURF_TRANSLATION_DIS) && info &&
                      (pitch || lanes != swap) && upper >= lower &&
                      lower < s->linear_aper_sz;

        if (enable) {
            f->lower = lower;
            f->pitch = pitch;
            f->lanes = lanes;
            f->mode = (info >> 16) & 3;
            memory_region_set_size(&f->mr, MIN((uint64_t)upper + 1,
                                               s->linear_aper_sz) - lower);
            memory_region_set_address(&f->mr, lower);
        }
        memory_region_set_enabled(&f->mr, enable);
    }
    memory_region_transaction_commit();
}

/*
 * The VGA registers in the Radeon's register aperture at 3B0h-3DFh (Linux
 * radeon_reg.h RADEON_ATTRX, RADEON_GENMO_WT, RADEON_CRTC8_IDX ...): the
 * same registers as the I/O ports, one byte lane each.
 */
static uint32_t ati_r100_vga_read(ATIVGAState *s, hwaddr addr, unsigned size)
{
    uint32_t val = 0;
    unsigned i;

    for (i = 0; i < size; i++) {
        val |= ati_vga_ioport_read(&s->vga, addr + i) << (i * 8);
    }
    return val;
}

static void ati_r100_vga_write(ATIVGAState *s, hwaddr addr, uint64_t data,
                               unsigned size)
{
    unsigned i;

    for (i = 0; i < size; i++) {
        ati_vga_ioport_write(&s->vga, addr + i, (data >> (i * 8)) & 0xff);
    }
}

/* The Radeon's registers beyond the Rage 128 set; false if not one. */
static bool ati_r100_mm_read(ATIVGAState *s, hwaddr addr, unsigned size,
                             uint32_t *val)
{
    uint32_t *reg = ati_r100_surface_reg(s, addr);
    int aux = ati_r100_aux_slot(addr);

    if (aux >= 0) {
        *val = ati_reg_read_offs(s->regs.r100_aux[aux], addr & 3, size);
    } else if (reg) {
        *val = ati_reg_read_offs(*reg, addr & 3, size);
    } else if (addr >= 0x3b0 && addr + size <= 0x3e0) {
        *val = ati_r100_vga_read(s, addr, size);
    } else if ((addr & ~3ULL) == GPIO_CRT2_DDC) {
        *val = ati_reg_read_offs(s->regs.gpio_crt2_ddc, addr & 3, size);
    } else if ((addr & ~3ULL) == ATI_R100_RB2D_DC_CTLSTAT ||
               (addr & ~3ULL) == ATI_R100_RB3D_DC_CTLSTAT ||
               (addr & ~3ULL) == ATI_R100_DC_CTLSTAT) {
        /*
         * The destination caches: a flush or free request completes at once,
         * since the 2D engine writes VRAM directly, so the busy bit (31)
         * reads 0 as soon as a driver polls it.
         */
        *val = 0;
    } else {
        return false;
    }
    return true;
}

static bool ati_r100_mm_write(ATIVGAState *s, hwaddr addr, uint64_t data,
                              unsigned size);

/*
 * The Rage 128 register behind an address.  Register Aperture 1, the upper
 * half of BAR2, mirrors the register file (RRG 2.2.1; CONFIG_REG_APER_SIZE
 * reports 8 KB, the BAR covers 16), and four 2D registers have a second
 * address among the 3D context registers (RRG-G04100-C 7-10, 7-41).
 */
static hwaddr ati_r128_reg(hwaddr addr)
{
    if (addr >= 0x2000 && addr < 0x4000) {
        addr -= 0x2000;
    }
    switch (addr) {
    case DST_PITCH_OFFSET_C:
        return DST_PITCH_OFFSET;
    case DP_GUI_MASTER_CNTL_C:
        return DP_GUI_MASTER_CNTL;
    case SC_TOP_LEFT_C:
        return SC_TOP_LEFT;
    case SC_BOTTOM_RIGHT_C:
        return SC_BOTTOM_RIGHT;
    default:
        return addr;
    }
}

/* The palette registers reach the one of the Radeon's second display. */
static bool ati_second_palette(ATIVGAState *s)
{
    return !ati_is_rage128(s) &&
           (ati_r100_reg(s, DAC_CNTL2) & DAC2_PALETTE_ACC_CTL);
}

/* Write the entry of the write index in the format of PALETTE_30_DATA. */
static void ati_palette_write(ATIVGAState *s, uint32_t val)
{
    uint8_t i = s->vga.dac_write_index;

    s->vga.dac_sub_index = 0;
    if (ati_second_palette(s)) {
        s->palette2[i] = val;
        s->vga.dac_write_index++;
        return;
    }
    s->regs.palette[i] = val;
    vga_ioport_write(&s->vga, VGA_PEL_D, extract32(val, 22, 8));
    vga_ioport_write(&s->vga, VGA_PEL_D, extract32(val, 12, 8));
    vga_ioport_write(&s->vga, VGA_PEL_D, extract32(val, 2, 8));
    ati_palette_snoop(s);
}

static uint64_t ati_mm_read(void *opaque, hwaddr addr, unsigned int size)
{
    ATIVGAState *s = opaque;
    uint32_t val = 0;

    if (ati_is_rage128(s)) {
        addr = ati_r128_reg(addr);
    }

    switch (addr) {
    case MM_INDEX:
        val = s->regs.mm_index;
        break;
    case CLOCK_CNTL_INDEX ... CLOCK_CNTL_INDEX + 3:
        val = ati_reg_read_offs(s->regs.clock_cntl_index,
                                addr - CLOCK_CNTL_INDEX, size);
        break;
    case CLOCK_CNTL_DATA ... CLOCK_CNTL_DATA + 3:
        if ((s->regs.clock_cntl_index & 0x3f) == ATI_PLL_TEST_CNTL) {
            ati_pll_tick_test_count(s);
        }
        val = ati_pll_read(s);
        ati_pll_unimp(s, val);
        val = ati_reg_read_offs(val, addr - CLOCK_CNTL_DATA, size);
        break;
    case OV0_Y_X_START ... 0x04ff:
    case OV0_LIN_TRANS_A ... OV0_GAMMA_3C0_3FF + 3:
        val = ati_reg_read_offs(ati_ovl_read(s, addr & ~3), addr & 3, size);
        break;
    case 0x710 ... 0x713: /* PM4_BUFFER_DL_RPTR */
        val = ati_reg_read_offs(s->regs.pm4_dl_rptr, addr - 0x710, size);
        break;
    case 0x714 ... 0x717: /* PM4_BUFFER_DL_WPTR */
        val = ati_reg_read_offs(s->regs.pm4_dl_wptr, addr - 0x714, size);
        break;
    case 0x05c ... 0x05f: /* CRTC_STATUS */
        val = ati_reg_read_offs(ati_crtc_status(s), addr - 0x05c, size);
        break;
    case CRTC_VLINE_CRNT_VLINE ... CRTC_VLINE_CRNT_VLINE + 3:
        val = ati_reg_read_offs(ati_crtc_current_line(s) << 16 |
                                ati_init_aux(s, CRTC_VLINE_CRNT_VLINE),
                                addr - CRTC_VLINE_CRNT_VLINE, size);
        break;
    case CRTC_GUI_TRIG_VLINE ... CRTC_GUI_TRIG_VLINE + 3:
    {
        uint32_t v = ati_init_aux(s, CRTC_GUI_TRIG_VLINE);
        uint32_t line = ati_crtc_current_line(s);

        if (ati_is_rage128(s)) {
            v &= 0x07ff07ff;
            if (line >= (v & 0x7ff) && line <= v >> 16) {
                v |= BIT(31);
            }
        }
        val = ati_reg_read_offs(v, addr - CRTC_GUI_TRIG_VLINE, size);
        break;
    }
    case 0x214 ... 0x217: /* CRTC_CRNT_FRAME */
        val = ati_reg_read_offs(ati_crtc_frame_count(s) & 0x1fffff,
                                addr - 0x214, size);
        break;
    case MM_DATA ... MM_DATA + 3:
        /* indexed access to regs or memory */
        if (s->regs.mm_index & BIT(31)) {
            uint32_t idx = ati_mm_aper_offset(s, addr);

            val = ldn_le_p(s->vga.vram_ptr + idx, size);
        } else if (s->regs.mm_index > MM_DATA + 3) {
            val = ati_mm_read(s, s->regs.mm_index + addr - MM_DATA, size);
        } else {
            qemu_log_mask(LOG_GUEST_ERROR,
                "ati_mm_read: mm_index too small: %u\n", s->regs.mm_index);
        }
        break;
    case BIOS_0_SCRATCH ... BUS_CNTL - 1:
    {
        int i = (addr - BIOS_0_SCRATCH) / 4;
        if (ati_is_rage128(s) && i > 3) {
            break;
        }
        val = ati_reg_read_offs(s->regs.bios_scratch[i],
                                addr - (BIOS_0_SCRATCH + i * 4), size);
        break;
    }
    case GEN_INT_CNTL ... GEN_INT_CNTL + 3:
        val = ati_reg_read_offs(s->regs.gen_int_cntl,
                                addr - GEN_INT_CNTL, size);
        break;
    case GEN_INT_STATUS ... GEN_INT_STATUS + 3:
        ati_crtc_int_update(s);
        /*
         * GUI_IDLE_INT_STAT (bit 19) is a level-ish engine-idle status:
         * it powers up set - the only GEN_INT_STATUS bit that does - and
         * reasserts whenever the engine is idle (RAGE 128 PRO Register
         * Reference Guide; the Radeon's GUI_IDLE_STAT, Linux radeon_reg.h).
         * Every operation in this model completes synchronously, so the
         * engine is always idle; a driver that acknowledges the bit and waits
         * for it to come back (the XP display driver's engine-liveness test)
         * must see it set again.
         */
        val = ati_reg_read_offs(s->regs.gen_int_status | BIT(19),
                                addr - GEN_INT_STATUS, size);
        break;
    case CRTC_GEN_CNTL ... CRTC_GEN_CNTL + 3:
        val = ati_reg_read_offs(s->regs.crtc_gen_cntl,
                                addr - CRTC_GEN_CNTL, size);
        break;
    case CRTC_EXT_CNTL ... CRTC_EXT_CNTL + 3:
        val = ati_reg_read_offs(s->regs.crtc_ext_cntl,
                                addr - CRTC_EXT_CNTL, size);
        break;
    case DAC_CNTL ... DAC_CNTL + 3:
        val = s->regs.dac_cntl;
        /*
         * DAC load-sense: with the comparator enabled, DAC_CMP_OUTPUT (bit 7)
         * reads 1 when the RGB DAC outputs are terminated, i.e. a CRT is
         * connected (RRG DAC_CNTL, and radeon/r128 CRT detection treat
         * DAC_CMP_OUTPUT set as "connected").  This model always presents a
         * connected CRT so the driver's monitor-detection succeeds.
         */
        if (val & DAC_CMP_EN) {
            val |= DAC_CMP_OUTPUT;
        }
        val = ati_reg_read_offs(val, addr - DAC_CNTL, size);
        break;
    case GPIO_VGA_DDC ... GPIO_VGA_DDC + 3:
        val = ati_reg_read_offs(s->regs.gpio_vga_ddc,
                                addr - GPIO_VGA_DDC, size);
        break;
    case GPIO_DVI_DDC ... GPIO_DVI_DDC + 3:
        val = ati_reg_read_offs(s->regs.gpio_dvi_ddc,
                                addr - GPIO_DVI_DDC, size);
        break;
    case GPIO_MONID ... GPIO_MONID + 3:
        val = ati_reg_read_offs(s->regs.gpio_monid,
                                addr - GPIO_MONID, size);
        break;
    /*
     * PALETTE_R_INDEX (23:16) "auto-increments on each read from
     * PALETTE_DATA", which returns the whole entry: R 23:16, G 15:8, B 7:0
     * (RAGE 128 VR/GL RRG 6-39, 6-40).  The 3C7h port reads back the DAC
     * state, not the index.
     */
    case PALETTE_INDEX ... PALETTE_INDEX + 3:
        val = ati_reg_read_offs(s->vga.dac_read_index << 16 |
                                s->vga.dac_write_index,
                                addr - PALETTE_INDEX, size);
        break;
    case PALETTE_DATA ... PALETTE_DATA + 3:
    {
        uint8_t i = s->vga.dac_read_index++;

        val = ati_second_palette(s) ? s->palette2[i] : ati_palette30(s, i);
        val = ati_reg_read_offs(ati_rgb_from_30(val), addr - PALETTE_DATA,
                                size);
        s->vga.dac_sub_index = 0;
        break;
    }
    case PALETTE_30_DATA:
    {
        uint8_t i = s->vga.dac_read_index++;

        val = ati_second_palette(s) ? s->palette2[i] : ati_palette30(s, i);
        s->vga.dac_sub_index = 0;
        break;
    }
    case CNFG_CNTL ... CNFG_CNTL + 3:
        val = ati_reg_read_offs(s->regs.config_cntl, addr - CNFG_CNTL, size);
        break;
    case CONFIG_XSTRAP ... CONFIG_XSTRAP + 3:
        /*
         * BUS_CLK_SEL and BUSTYPE latch the bus type straps (RRG-G04100-C
         * CONFIG_XSTRAP).  The PCI GL reads mode 2, reference clock and PCI
         * 3.3 V signalling, the slots of both boards; mode 4, AGP, is all
         * zeros (GCS-C04100 Table 4-8).
         */
        val = ati_reg_read_offs(s->dev_id == PCI_DEVICE_ID_ATI_RAGE128_RE ?
                                0x12 : 0, addr - CONFIG_XSTRAP, size);
        break;
    case CNFG_MEMSIZE:
        /* On the Radeon the BIOS writes it, and drivers may (r100.c). */
        val = ati_is_rage128(s) ? s->vga.vram_size : s->regs.config_memsize;
        break;
    case CONFIG_APER_0_BASE:
    case CONFIG_APER_1_BASE:
        val = pci_default_read_config(&s->dev,
                                      PCI_BASE_ADDRESS_0, size) & 0xfffffff0;
        if (addr == CONFIG_APER_1_BASE && ati_is_rage128(s)) {
            val += memory_region_size(&s->linear_aper) / 2;
        }
        break;
    case CONFIG_APER_SIZE:
        val = memory_region_size(&s->linear_aper) / 2;
        break;
    case CONFIG_REG_1_BASE:
        val = pci_default_read_config(&s->dev,
                                      PCI_BASE_ADDRESS_2, size) & 0xfffffff0;
        if (ati_is_rage128(s)) {
            val += memory_region_size(&s->mm) / 2;
        }
        break;
    case CONFIG_REG_APER_SIZE:
        val = memory_region_size(&s->mm) / 2;
        break;
    /*
     * The Rage 128's HOST_PATH_CNTL, MEM_STR_CNTL and MEM_SDRAM_MODE_REG
     * store what is written (RRG-G04100-C 3-5, 6-32, 6-34); the Radeon has
     * HDP_APER_CNTL, MC_STATUS and MEM_SDRAM_MODE_REG there.
     */
    case HOST_PATH_CNTL:
        val = ati_is_rage128(s) ?
              ati_reg_read_offs(ati_init_aux(s, addr), 0, size) : BIT(23);
        break;
    case MC_STATUS:
        /*
         * The controller is idle (bit 2) and the memory has come up: Linux
         * waits for bits 1:0 of a chip before the R300
         * (RADEON_MEM_PWRUP_COMPLETE, radeon_combios.c).
         */
        val = ati_is_rage128(s) ?
              ati_reg_read_offs(ati_init_aux(s, addr), 0, size) : 7;
        break;
    case MEM_SDRAM_MODE_REG:
        /*
         * Bit 30 is RADEON_MEM_CFG_TYPE_DDR (Linux radeon_reg.h), which
         * radeonfb, X and the DRM test; the rx2600's RV100 reports DDR.
         */
        val = ati_is_rage128(s) ?
              ati_reg_read_offs(ati_init_aux(s, addr), 0, size) :
              BIT(30) | BIT(28) | BIT(20);
        break;
    case RBBM_STATUS:
    case GUI_STAT:
        val = 64; /* free CMDFIFO entries */
        break;
    case PM4_STAT:
        /*
         * Every GUI operation in this model completes synchronously, so
         * the CCE never has queued work: report the PM4 command FIFO as
         * fully free (PM4_FIFOCNT, bits 11:0) with PM4_BUSY (bit 16) and
         * PM4_GUI_ACTIVE (bit 31) clear.  Linux's r128 DRM requires
         * FIFOCNT >= its configured FIFO size (up to 192 depending on the
         * CCE mode) with both busy bits clear before r128_do_cce_idle()
         * succeeds; a constant 0 here made every such ioctl spin for its
         * full 10 ms usec_timeout and XFree86 4.x with the DRI module
         * loaded crawled at minutes per screen repaint.
         */
        val = 0xfff;
        break;
    case BM_QUEUE_FREE_STATUS:
        /*
         * All queues free, none active: the default of RRG-G04500-C p. 3-223.
         * ati2mpaa of build 2462 polls for this value (RVA 4daa0).
         */
        val = ati_is_rage128(s) ? 0x00802222 : 0;
        break;
    case CRTC_H_TOTAL_DISP ... CRTC_H_TOTAL_DISP + 3:
        val = ati_reg_read_offs(s->regs.crtc_h_total_disp,
                                addr - CRTC_H_TOTAL_DISP, size);
        break;
    case CRTC_H_SYNC_STRT_WID ... CRTC_H_SYNC_STRT_WID + 3:
        val = ati_reg_read_offs(s->regs.crtc_h_sync_strt_wid,
                                addr - CRTC_H_SYNC_STRT_WID, size);
        break;
    case CRTC_V_TOTAL_DISP ... CRTC_V_TOTAL_DISP + 3:
        val = ati_reg_read_offs(s->regs.crtc_v_total_disp,
                                addr - CRTC_V_TOTAL_DISP, size);
        break;
    case CRTC_V_SYNC_STRT_WID ... CRTC_V_SYNC_STRT_WID + 3:
        val = ati_reg_read_offs(s->regs.crtc_v_sync_strt_wid,
                                addr - CRTC_V_SYNC_STRT_WID, size);
        break;
    case CRTC_OFFSET ... CRTC_OFFSET + 3:
        val = ati_reg_read_offs(s->regs.crtc_offset,
                                addr - CRTC_OFFSET, size);
        break;
    case CRTC_OFFSET_CNTL:
        val = s->regs.crtc_offset_cntl;
        break;
    case CRTC_PITCH:
        val = s->regs.crtc_pitch;
        break;
    case 0xf00 ... 0xfff:
        val = pci_default_read_config(&s->dev, addr - 0xf00, size);
        break;
    case GUI_SCRATCH_REG0 ... GUI_SCRATCH_REG5 + 3:
    {
        int i = (addr - GUI_SCRATCH_REG0) / 4;

        val = ati_reg_read_offs(s->regs.gui_scratch[i],
                                addr - (GUI_SCRATCH_REG0 + i * 4), size);
        break;
    }
    case CUR_OFFSET ... CUR_OFFSET + 3:
        val = ati_reg_read_offs(s->regs.cur_offset, addr - CUR_OFFSET, size);
        break;
    case CUR_HORZ_VERT_POSN ... CUR_HORZ_VERT_POSN + 3:
        val = ati_reg_read_offs(s->regs.cur_hv_pos,
                                addr - CUR_HORZ_VERT_POSN, size);
        if (addr + size > CUR_HORZ_VERT_POSN + 3) {
            val |= (s->regs.cur_offset & BIT(31)) >> (4 - size);
        }
        break;
    case CUR_HORZ_VERT_OFF ... CUR_HORZ_VERT_OFF + 3:
        val = ati_reg_read_offs(s->regs.cur_hv_offs,
                                addr - CUR_HORZ_VERT_OFF, size);
        if (addr + size > CUR_HORZ_VERT_OFF + 3) {
            val |= (s->regs.cur_offset & BIT(31)) >> (4 - size);
        }
        break;
    case CUR_CLR0 ... CUR_CLR0 + 3:
        val = ati_reg_read_offs(s->regs.cur_color0, addr - CUR_CLR0, size);
        break;
    case CUR_CLR1 ... CUR_CLR1 + 3:
        val = ati_reg_read_offs(s->regs.cur_color1, addr - CUR_CLR1, size);
        break;
    case DST_OFFSET:
        val = s->regs.dst_offset;
        break;
    case DST_PITCH:
        val = s->regs.dst_pitch;
        if (ati_is_rage128(s)) {
            val |= s->regs.dst_tile << 16;
        }
        break;
    case DST_WIDTH:
        val = s->regs.dst_width;
        break;
    case DST_HEIGHT:
        val = s->regs.dst_height;
        break;
    case SRC_X:
        val = s->regs.src_x;
        break;
    case SRC_Y:
        val = s->regs.src_y;
        break;
    case DST_X:
        val = s->regs.dst_x;
        break;
    case DST_Y:
        val = s->regs.dst_y;
        break;
    case DP_GUI_MASTER_CNTL:
        val = ati_gmc_value(s);
        break;
    case SRC_OFFSET:
        val = s->regs.src_offset;
        break;
    case SRC_PITCH:
        val = s->regs.src_pitch;
        if (ati_is_rage128(s)) {
            val |= s->regs.src_tile << 16;
        }
        break;
    case DP_BRUSH_BKGD_CLR:
        val = s->regs.dp_brush_bkgd_clr;
        break;
    case DP_BRUSH_FRGD_CLR:
        val = s->regs.dp_brush_frgd_clr;
        break;
    case DP_SRC_FRGD_CLR:
        val = s->regs.dp_src_frgd_clr;
        break;
    case DP_SRC_BKGD_CLR:
        val = s->regs.dp_src_bkgd_clr;
        break;
    case DP_CNTL:
        val = s->regs.dp_cntl;
        break;
    case DP_DATATYPE:
        val = s->regs.dp_datatype;
        break;
    case DP_MIX:
        val = s->regs.dp_mix;
        break;
    case DP_WRITE_MASK:
        val = s->regs.dp_write_mask;
        break;
    case BRUSH_Y_X:
        val = s->regs.brush_y_x;
        break;
    case BRUSH_DATA0 ... BRUSH_DATA63:
        val = ati_brush_dword(s, (addr - BRUSH_DATA0) / 4);
        break;
    case CLR_CMP_CNTL:
        val = s->regs.clr_cmp_cntl;
        break;
    case CLR_CMP_CLR_SRC:
        val = s->regs.clr_cmp_clr_src;
        break;
    case CLR_CMP_CLR_DST:
        val = s->regs.clr_cmp_clr_dst;
        break;
    case CLR_CMP_MASK:
        val = s->regs.clr_cmp_msk;
        break;
    case DEFAULT_OFFSET:
        val = s->regs.default_offset;
        if (!ati_is_rage128(s)) {
            val >>= 10;
            val |= s->regs.default_pitch << 16;
            val |= s->regs.default_tile << 30;
        }
        break;
    case DEFAULT_PITCH:
        val = s->regs.default_pitch;
        val |= s->regs.default_tile << 16;
        break;
    case DEFAULT_SC_BOTTOM_RIGHT:
        val = s->regs.default_sc_right;
        val |= s->regs.default_sc_bottom << 16;
        break;
    case SC_TOP:
        val = s->regs.sc_top;
        break;
    case SC_LEFT:
        val = s->regs.sc_left;
        break;
    case SC_BOTTOM:
        val = s->regs.sc_bottom;
        break;
    case SC_RIGHT:
        val = s->regs.sc_right;
        break;
    case SRC_SC_BOTTOM:
        val = s->regs.src_sc_bottom;
        break;
    case SRC_SC_RIGHT:
        val = s->regs.src_sc_right;
        break;
    case SC_TOP_LEFT:
    case SC_BOTTOM_RIGHT:
    case SRC_SC_BOTTOM_RIGHT:
        qemu_log_mask(LOG_GUEST_ERROR,
                      "Read from write-only register 0x%x\n", (unsigned)addr);
        break;
    default:
    {
        int aux = ati_init_aux_slot(addr);

        if (ati_is_rage128(s) ?
            ati_r128_2d_read(s, addr, &val) :
            ati_r100_3d_read(s, addr, size, &val) ||
            ati_r100_mm_read(s, addr, size, &val)) {
            break;
        }
        if (aux >= 0) {
            uint32_t v = s->regs.init_aux[aux];

            if ((addr & ~3ULL) == 0x0140) {
                /*
                 * MEM_CNTL bits 22:20 are read-only status
                 * (MEM_CTLR_STATUS / MEM_SEQNCR_STATUS / MEM_ARBITER_STATUS),
                 * 0 = idle.  The memory controller in this model is never
                 * busy, and a driver that wrote those bits and then polled
                 * for them to clear would otherwise wait forever.
                 */
                v &= ~(7u << 20);
            }
            val = ati_reg_read_offs(v, addr & 3, size);
        } else {
            ati_unimp(s, addr, false, 0);
        }
        break;
    }
    }
    if (addr < CUR_OFFSET || addr > CUR_CLR1 || ATI_DEBUG_HW_CURSOR) {
        trace_ati_mm_read(size, addr, ati_reg_name(addr & ~3ULL), val);
    }
    return val;
}

static inline void ati_reg_write_offs(uint32_t *reg, int offs,
                                      uint64_t data, unsigned int size)
{
    if (offs == 0 && size == 4) {
        *reg = data;
    } else {
        *reg = deposit32(*reg, offs * BITS_PER_BYTE, size * BITS_PER_BYTE,
                         data);
    }
}

/*
 * A Radeon DDC GPIO (GPIO_VGA_DDC, GPIO_DVI_DDC): bits 1:0 the outputs,
 * 9:8 the line levels, 17:16 the output enables.  The monitor's EDID hangs on
 * one of them (ddc-vga); the other line has nothing on it, so it reads what
 * the pull-ups and its own drivers make of it.
 */
static void ati_gpio_ddc_write(ATIVGAState *s, uint32_t *reg, int offs,
                               uint64_t data, unsigned int size, bool monitor)
{
    ati_reg_write_offs(reg, offs, data, size);
    if (monitor) {
        if ((offs <= 2 && offs + size > 2) || (offs == 0 && (*reg & 0x30000))) {
            *reg = ati_i2c(&s->bbi2c, *reg, 0);
        }
        return;
    }
    *reg &= ~0xf00u;
    if (!(*reg & BIT(17)) || (*reg & BIT(1))) {
        *reg |= BIT(9);
    }
    if (!(*reg & BIT(16)) || (*reg & BIT(0))) {
        *reg |= BIT(8);
    }
}

/*
 * A CRTC timing register.  The events before the write belong to the old
 * raster, and the displayed size takes effect at once.
 */
static void ati_crtc_timing_write(ATIVGAState *s, uint32_t *reg, uint32_t mask,
                                  int offs, uint64_t data, unsigned int size)
{
    bool shown = reg == &s->regs.crtc_h_total_disp ||
                 reg == &s->regs.crtc_v_total_disp;
    uint32_t old = *reg;

    ati_crtc_int_update(s);
    ati_reg_write_offs(reg, offs, data, size);
    *reg &= mask;
    ati_crtc_retime(s);
    if (shown && ((*reg ^ old) >> 16) &&
        !(~s->regs.crtc_gen_cntl & (CRTC2_EXT_DISP_EN | CRTC2_EN))) {
        ati_vga_switch_mode(s);
    }
}

static void ati_mm_write(void *opaque, hwaddr addr,
                           uint64_t data, unsigned int size)
{
    ATIVGAState *s = opaque;
    const uint32_t sc_mask = ati_is_rage128(s) ? 0x3fff :
                                                 ATI_R100_SC_SIGN | 0x3fff;

    if (ati_is_rage128(s)) {
        addr = ati_r128_reg(addr);
    } else {
        /* The 3D engine's cached draw state follows the registers. */
        s->r100.generation++;
    }

    if (addr < CUR_OFFSET || addr > CUR_CLR1 || ATI_DEBUG_HW_CURSOR) {
        trace_ati_mm_write(size, addr, ati_reg_name(addr & ~3ULL), data);
    }
    if (ati_is_rage128(s) && ati_r128_2d_write(s, addr, data)) {
        return;
    }
    switch (addr) {
    case CLOCK_CNTL_INDEX ... CLOCK_CNTL_INDEX + 3:
        ati_reg_write_offs(&s->regs.clock_cntl_index,
                           addr - CLOCK_CNTL_INDEX, data, size);
        ati_crtc_retime(s);     /* PPLL_DIV_SEL */
        break;
    case CLOCK_CNTL_DATA ... CLOCK_CNTL_DATA + 3:
    {
        uint32_t cur = ati_pll_read(s);

        ati_reg_write_offs(&cur, addr - CLOCK_CNTL_DATA, data, size);
        ati_pll_write(s, cur);
        break;
    }
    case OV0_Y_X_START ... 0x04ff:
    case OV0_LIN_TRANS_A ... OV0_GAMMA_3C0_3FF + 3:
    {
        uint32_t reg = size == 4 ? 0 : ati_ovl_read(s, addr & ~3);

        ati_reg_write_offs(&reg, addr & 3, data, size);
        ati_ovl_write(s, addr & ~3, reg);
        break;
    }
    case 0x710 ... 0x713: /* PM4_BUFFER_DL_RPTR; the Radeon's is read-only */
        if (ati_is_rage128(s)) {
            ati_reg_write_offs(&s->regs.pm4_dl_rptr, addr - 0x710, data, size);
        }
        break;
    case PM4_IW_INDOFF ... PM4_IW_INDOFF + 3:
        /* Indirect-buffer card VM byte offset; INDSIZE below launches it. */
        ati_reg_write_offs(&s->cce_indoff, addr - PM4_IW_INDOFF, data, size);
        break;
    case PM4_IW_INDSIZE ... PM4_IW_INDSIZE + 3:
        ati_reg_write_offs(&s->cce_indsize, addr - PM4_IW_INDSIZE, data, size);
        /* The Radeon's CP_IB_BASE/CP_IB_BUFSZ, in CP_CSQ_CNTL modes 3-8. */
        if (ati_is_rage128(s) || ati_r100_csq_ind_bm(s)) {
            ati_cce_execute_indirect(s);
        }
        break;
    case 0x05c: /* CRTC_STATUS: bit 1 is write-1-to-clear */
        if (data & 2) {
            ati_crtc_int_update(s);
            s->regs.crtc_vblank_save = 0;
        }
        break;
    case 0x714 ... 0x717: /* PM4_BUFFER_DL_WPTR */
        if (!ati_is_rage128(s)) {   /* CP_RB_WPTR */
            ati_reg_write_offs(&s->regs.pm4_dl_wptr, addr - 0x714, data, size);
            ati_r100_cp_run(s);
            break;
        }
        /*
         * CCE ring-buffer submission.  This model executes nothing from the
         * ring yet; consume it instantly so a driver polling the read
         * pointer (XP's ati2draa spins on PM4_BUFFER_DL_RPTR until it
         * catches up with its write pointer, and the kernel watchdog turns
         * a stall into bugcheck 0xEA) sees the engine keep up.  Mirror the
         * new read pointer through the ring read-pointer writeback address
         * if the driver configured one (PM4_BUFFER_DL_RPTR_ADDR).
         */
        ati_reg_write_offs(&s->regs.pm4_dl_wptr, addr - 0x714, data, size);
        ati_cce_execute(s, s->regs.pm4_dl_rptr,
                        s->regs.pm4_dl_wptr & ~R128_PM4_BUFFER_DL_DONE);
        s->regs.pm4_dl_rptr = s->regs.pm4_dl_wptr & ~R128_PM4_BUFFER_DL_DONE;
        {
            int slot = ati_init_aux_slot(0x070c);
            uint32_t wb = slot >= 0 ? s->regs.init_aux[slot] : 0;

            if (wb & ~3u) {
                uint32_t le = cpu_to_le32(s->regs.pm4_dl_rptr);

                pci_dma_write(&s->dev, wb & ~3u, &le, sizeof(le));
            }
        }
        break;
    case MM_INDEX:
        s->regs.mm_index = data & ~3;
        break;
    case MM_DATA ... MM_DATA + 3:
        /* indexed access to regs or memory */
        if (s->regs.mm_index & BIT(31)) {
            uint32_t idx = ati_mm_aper_offset(s, addr);

            stn_le_p(s->vga.vram_ptr + idx, size, data);
            memory_region_set_dirty(&s->vga.vram, idx, size);
        } else if (s->regs.mm_index > MM_DATA + 3) {
            ati_mm_write(s, s->regs.mm_index + addr - MM_DATA, data, size);
        } else {
            qemu_log_mask(LOG_GUEST_ERROR,
                "ati_mm_write: mm_index too small: %u\n", s->regs.mm_index);
        }
        break;
    case BIOS_0_SCRATCH ... BUS_CNTL - 1:
    {
        int i = (addr - BIOS_0_SCRATCH) / 4;
        if (ati_is_rage128(s) && i > 3) {
            break;
        }
        ati_reg_write_offs(&s->regs.bios_scratch[i],
                           addr - (BIOS_0_SCRATCH + i * 4), data, size);
        break;
    }
    /*
     * Six scratch registers written through the command FIFO (RAGE 128 PRO
     * RRG, GUI_SCRATCH_REG0-5).  The r128 DRM has the CCE write each DMA
     * buffer's age to REG1 after the buffer and frees buffers by reading it
     * back; without them no buffer came back once all had been used.
     */
    case GUI_SCRATCH_REG0 ... GUI_SCRATCH_REG5 + 3:
    {
        int i = (addr - GUI_SCRATCH_REG0) / 4;

        ati_reg_write_offs(&s->regs.gui_scratch[i],
                           addr - (GUI_SCRATCH_REG0 + i * 4), data, size);
        if (!ati_is_rage128(s)) {
            ati_r100_scratch_wb(s, i);
        }
        break;
    }
    case GEN_INT_CNTL ... GEN_INT_CNTL + 3:
        ati_reg_write_offs(&s->regs.gen_int_cntl, addr - GEN_INT_CNTL,
                           data, size);
        ati_crtc_int_update(s);
        break;
    case GEN_INT_STATUS ... GEN_INT_STATUS + 3:
        data <<= (addr - GEN_INT_STATUS) * BITS_PER_BYTE;
        ati_crtc_int_update(s);
        if (ati_is_rage128(s)) {
            s->regs.gen_int_status &= ~(data & 0x000f040fUL);
        } else {
            /*
             * Write 1 acknowledges; SW_INT_FIRE raises SW_INT_TEST, the
             * DRM's fence interrupt (Linux radeon_reg.h, r100.c
             * r100_fence_ring_emit).
             */
            s->regs.gen_int_status &= ~(data & ((0xfc080effUL |
                                                 ATI_R100_SW_INT_TEST) &
                                                ~ATI_R100_SW_INT_FIRE));
            if (data & ATI_R100_SW_INT_FIRE) {
                s->regs.gen_int_status |= ATI_R100_SW_INT_TEST;
            }
        }
        ati_crtc_int_update(s);
        break;
    case CRTC_GEN_CNTL ... CRTC_GEN_CNTL + 3:
    {
        uint32_t val = s->regs.crtc_gen_cntl;

        ati_crtc_int_update(s);
        ati_reg_write_offs(&s->regs.crtc_gen_cntl,
                           addr - CRTC_GEN_CNTL, data, size);
        if ((val & CRTC2_CUR_EN) != (s->regs.crtc_gen_cntl & CRTC2_CUR_EN)) {
            ati_vga_switch_mode(s);
            if (!s->cursor_guest_mode) {
                if (s->regs.crtc_gen_cntl & CRTC2_CUR_EN) {
                    ati_cursor_define(s);
                }
                qemu_console_set_mouse(s->vga.con, s->regs.cur_hv_pos >> 16,
                                       s->regs.cur_hv_pos & 0xffff,
                                       (s->regs.crtc_gen_cntl & CRTC2_CUR_EN) != 0);
            }
        }
        /* A new cursor mode reinterprets the image the host shows. */
        if (!s->cursor_guest_mode &&
            !((val ^ s->regs.crtc_gen_cntl) & CRTC2_CUR_EN) &&
            ((val ^ s->regs.crtc_gen_cntl) &
             (CRTC2_DBL_SCAN_EN |
              (ati_is_rage128(s) ? 0 : CRTC_CUR_MODE_MASK))) &&
            (s->regs.crtc_gen_cntl & CRTC2_CUR_EN)) {
            ati_cursor_define(s);
        }
        if ((val ^ s->regs.crtc_gen_cntl) &
            (CRTC2_EXT_DISP_EN | CRTC2_EN | CRTC2_DBL_SCAN_EN |
             CRTC_PIX_WIDTH_MASK)) {
            ati_vga_switch_mode(s);
        }
        ati_update_shadow(s);
        ati_crtc_retime(s);
        break;
    }
    case CRTC_EXT_CNTL ... CRTC_EXT_CNTL + 3:
    {
        uint32_t val = s->regs.crtc_ext_cntl;
        ati_reg_write_offs(&s->regs.crtc_ext_cntl,
                           addr - CRTC_EXT_CNTL, data, size);
        if (s->regs.crtc_ext_cntl & CRT_CRTC_DISPLAY_DIS) {
            DPRINTF("Display disabled\n");
            s->vga.ar_index &= ~BIT(5);
        } else {
            DPRINTF("Display enabled\n");
            s->vga.ar_index |= BIT(5);
            ati_vga_switch_mode(s);
        }
        if ((val & CRT_CRTC_DISPLAY_DIS) !=
            (s->regs.crtc_ext_cntl & CRT_CRTC_DISPLAY_DIS)) {
            ati_vga_switch_mode(s);
        }
        break;
    }
    case DAC_CNTL ... DAC_CNTL + 3:
        ati_reg_write_offs(&s->regs.dac_cntl, addr - DAC_CNTL, data, size);
        s->regs.dac_cntl &= 0xffffe3ff & ~DAC_CMP_OUTPUT;
        vga_set_dac_width(&s->vga, s->regs.dac_cntl & DAC_8BIT_EN);
        break;
    /*
     * GPIO regs for DDC access. Because some drivers access these via
     * multiple byte writes we have to be careful when we send bits to
     * avoid spurious changes in bitbang_i2c state. Only do it when either
     * the enable bits are changed or output bits changed while enabled.
     */
    case GPIO_VGA_DDC ... GPIO_VGA_DDC + 3:
        if (!ati_is_rage128(s)) {
            ati_gpio_ddc_write(s, &s->regs.gpio_vga_ddc, addr - GPIO_VGA_DDC,
                               data, size, s->ddc_vga);
        }
        break;
    case GPIO_DVI_DDC ... GPIO_DVI_DDC + 3:
        if (!ati_is_rage128(s)) {
            ati_gpio_ddc_write(s, &s->regs.gpio_dvi_ddc, addr - GPIO_DVI_DDC,
                               data, size, !s->ddc_vga);
        }
        break;
    case GPIO_MONID ... GPIO_MONID + 3:
        /* FIXME What does Radeon have here? */
        if (ati_is_rage128(s)) {
            /* Rage128p accesses DDC via MONID(1-2) with additional mask bit */
            ati_reg_write_offs(&s->regs.gpio_monid,
                               addr - GPIO_MONID, data, size);
            if ((s->regs.gpio_monid & BIT(25)) &&
                ((addr <= GPIO_MONID + 2 && addr + size > GPIO_MONID + 2) ||
                 (addr == GPIO_MONID && (s->regs.gpio_monid & 0x60000)))) {
                s->regs.gpio_monid = ati_i2c(&s->bbi2c, s->regs.gpio_monid, 1);
            }
        }
        break;
    case PALETTE_INDEX ... PALETTE_INDEX + 3:
        /* PALETTE_W_INDEX 7:0, PALETTE_R_INDEX 23:16 */
        if (addr <= PALETTE_INDEX + 2 && addr + size > PALETTE_INDEX + 2) {
            vga_ioport_write(&s->vga, VGA_PEL_IR,
                             data >> ((PALETTE_INDEX + 2 - addr) * 8) & 0xff);
        }
        if (addr == PALETTE_INDEX) {
            vga_ioport_write(&s->vga, VGA_PEL_IW, data & 0xff);
        }
        break;
    /*
     * R 23:16, G 15:8, B 7:0.  The index "auto-increments on each write" of
     * any size (RRG-G04100-C 6-39); the colours a narrow write leaves out
     * keep their value.
     */
    case PALETTE_DATA ... PALETTE_DATA + 3:
    {
        uint8_t i = s->vga.dac_write_index;
        uint32_t rgb = ati_rgb_from_30(ati_second_palette(s) ?
                                       s->palette2[i] : ati_palette30(s, i));

        ati_reg_write_offs(&rgb, addr - PALETTE_DATA, data, size);
        ati_palette_write(s, ati_rgb_to_30(rgb));
        break;
    }
    case PALETTE_30_DATA:
        ati_palette_write(s, data & 0x3fffffff);
        break;
    case CNFG_CNTL ... CNFG_CNTL + 3:
        ati_reg_write_offs(&s->regs.config_cntl, addr - CNFG_CNTL,
                           data, size);
        if (ati_is_rage128(s)) {
            /* The rest is reserved or CFG_ATI_REV_ID, read only and 0. */
            s->regs.config_cntl &= CFG_VGA_IO_DIS | CFG_VGA_RAM_EN |
                                   APER_REG_ENDIAN | APER_1_ENDIAN |
                                   APER_0_ENDIAN;
            ati_r128_config_update(s);
        }
        break;
    case CNFG_MEMSIZE:
        if (!ati_is_rage128(s)) {
            /* CNFG_MEMSIZE_MASK, Linux include/video/radeon.h */
            s->regs.config_memsize = data & 0x1f000000;
        }
        break;
    case CRTC_H_TOTAL_DISP ... CRTC_H_TOTAL_DISP + 3:
        ati_crtc_timing_write(s, &s->regs.crtc_h_total_disp, 0x07ff07ff,
                              addr - CRTC_H_TOTAL_DISP, data, size);
        break;
    case CRTC_H_SYNC_STRT_WID ... CRTC_H_SYNC_STRT_WID + 3:
        ati_reg_write_offs(&s->regs.crtc_h_sync_strt_wid,
                           addr - CRTC_H_SYNC_STRT_WID, data, size);
        s->regs.crtc_h_sync_strt_wid &= 0x17bf1fff;
        break;
    case CRTC_V_TOTAL_DISP ... CRTC_V_TOTAL_DISP + 3:
        ati_crtc_timing_write(s, &s->regs.crtc_v_total_disp, 0x0fff0fff,
                              addr - CRTC_V_TOTAL_DISP, data, size);
        break;
    case CRTC_V_SYNC_STRT_WID ... CRTC_V_SYNC_STRT_WID + 3:
        ati_crtc_timing_write(s, &s->regs.crtc_v_sync_strt_wid, 0x009f0fff,
                              addr - CRTC_V_SYNC_STRT_WID, data, size);
        break;
    case CRTC_VLINE_CRNT_VLINE ... CRTC_VLINE_CRNT_VLINE + 3:
        ati_crtc_timing_write(s, &s->regs.init_aux[
                                  ati_init_aux_slot(CRTC_VLINE_CRNT_VLINE)],
                              ati_is_rage128(s) ? 0x7ff : 0xfff,
                              addr - CRTC_VLINE_CRNT_VLINE, data, size);
        break;
    /*
     * CRTC_OFFSET_LOCK (bit 31) keeps the displayed address until a write
     * without it, and CRTC_GUI_TRIG_OFFSET (bit 30, read only) is set while a
     * written address is not on the screen (RRG-G04100-C pp. 6-9, 6-10).
     * Linux waits for it before it unlocks a flip (r100.c r100_page_flip).
     */
    case CRTC_OFFSET ... CRTC_OFFSET + 3:
        ati_reg_write_offs(&s->regs.crtc_offset, addr - CRTC_OFFSET,
                           data, size);
        s->regs.crtc_offset &= ati_is_rage128(s) ? 0x81fffff8 : 0x87fffff8;
        if (s->regs.crtc_offset & BIT(31)) {
            s->regs.crtc_offset |= BIT(30);
        } else {
            ati_vga_set_offset(&s->vga, s->regs.crtc_offset);
        }
        break;
    case CRTC_OFFSET_CNTL:
        s->regs.crtc_offset_cntl = data; /* FIXME */
        break;
    case CRTC_PITCH:
        data &= 0x07ff07ff;
        if (s->regs.crtc_pitch != data) {
            s->regs.crtc_pitch = data;
            ati_vga_switch_mode(s);
        }
        break;
    case 0xf00 ... 0xfff:
        /* read-only copy of PCI config space so ignore writes */
        break;
    case CUR_OFFSET ... CUR_OFFSET + 3:
    {
        uint32_t t = s->regs.cur_offset;

        ati_reg_write_offs(&t, addr - CUR_OFFSET, data, size);
        t &= 0x87fffff0;
        if (s->regs.cur_offset != t) {
            s->regs.cur_offset = t;
            ati_cursor_define(s);
        }
        break;
    }
    case CUR_HORZ_VERT_POSN ... CUR_HORZ_VERT_POSN + 3:
    {
        uint32_t t = s->regs.cur_hv_pos | (s->regs.cur_offset & BIT(31));

        ati_reg_write_offs(&t, addr - CUR_HORZ_VERT_POSN, data, size);
        s->regs.cur_hv_pos = t & 0x3fff0fff;
        if (t & BIT(31)) {
            s->regs.cur_offset |= t & BIT(31);
        } else if (s->regs.cur_offset & BIT(31)) {
            s->regs.cur_offset &= ~BIT(31);
            ati_cursor_define(s);
        }
        /*
         * Push the new position to the display even when CUR_LOCK (BIT 31) is
         * set. The lock only exists to make a CUR_HORZ_VERT_OFF / _POSN /
         * _OFFSET update atomic on real hardware; there is no tearing to guard
         * against in this model. XFree86's r128 driver sets CUR_LOCK on *every*
         * R128SetCursorPosition write (r128_cursor.c), so gating on !lock left
         * the overlay cursor frozen at its last enable-time position while the
         * pointer moved -- it looked like the hardware cursor was not rendering
         * at all. Only the shape reload (ati_cursor_define) needs to respect
         * the lock, which it still does above.
         */
        if (!s->cursor_guest_mode &&
            (s->regs.crtc_gen_cntl & CRTC2_CUR_EN)) {
            qemu_console_set_mouse(s->vga.con, s->regs.cur_hv_pos >> 16,
                                   s->regs.cur_hv_pos & 0xffff, true);
        }
        break;
    }
    case CUR_HORZ_VERT_OFF ... CUR_HORZ_VERT_OFF + 3:
    {
        uint32_t t = s->regs.cur_hv_offs | (s->regs.cur_offset & BIT(31));
        uint32_t old = t;

        ati_reg_write_offs(&t, addr - CUR_HORZ_VERT_OFF, data, size);
        t &= 0x803f003f;
        s->regs.cur_hv_offs = t & 0x3f003f;
        s->regs.cur_offset = (s->regs.cur_offset & ~BIT(31)) | (t & BIT(31));
        if (t != old) {
            ati_cursor_define(s);
        }
        break;
    }
    case CUR_CLR0 ... CUR_CLR0 + 3:
    {
        uint32_t t = s->regs.cur_color0;

        ati_reg_write_offs(&t, addr - CUR_CLR0, data, size);
        t &= 0xffffff;
        if (s->regs.cur_color0 != t) {
            s->regs.cur_color0 = t;
            ati_cursor_define(s);
        }
        break;
    }
    case CUR_CLR1 ... CUR_CLR1 + 3:
        /*
         * Update cursor unconditionally here because some clients set up
         * other registers before actually writing cursor data to memory at
         * offset so we would miss cursor change unless always updating here
         */
        ati_reg_write_offs(&s->regs.cur_color1, addr - CUR_CLR1, data, size);
        s->regs.cur_color1 &= 0xffffff;
        ati_cursor_define(s);
        break;
    case DST_OFFSET:
            s->regs.dst_offset = data & 0xfffffff0;
        break;
    case DST_PITCH:
            s->regs.dst_pitch = data & 0x3fff;
        if (ati_is_rage128(s)) {
            s->regs.dst_tile = (data >> 16) & 1;
        }
        break;
    case DST_TILE:
        if (s->dev_id == PCI_DEVICE_ID_ATI_RADEON_QY) {
            s->regs.dst_tile = data & 3;
        }
        break;
    case DST_WIDTH:
        s->regs.dst_width = data & 0x3fff;
        ati_2d_blt(s);
        break;
    case DST_HEIGHT:
        s->regs.dst_height = data & 0x3fff;
        break;
    case SRC_X:
        s->regs.src_x = data & 0x3fff;
        break;
    case SRC_Y:
        s->regs.src_y = data & 0x3fff;
        break;
    case DST_X:
        s->regs.dst_x = data & 0x3fff;
        break;
    case DST_Y:
        s->regs.dst_y = data & 0x3fff;
        break;
    case SRC_PITCH_OFFSET:
        if (ati_is_rage128(s)) {
            s->regs.src_offset = (data & 0x1fffff) << 5;
            s->regs.src_pitch = (data & 0x7fe00000) >> 21;
            s->regs.src_tile = data >> 31;
        } else {
            s->regs.src_offset = (data & 0x3fffff) << 10;
            s->regs.src_pitch = (data & 0x3fc00000) >> 16;
            s->regs.src_tile = data >> 30;
        }
        break;
    case DST_PITCH_OFFSET:
        if (ati_is_rage128(s)) {
            s->regs.dst_offset = (data & 0x1fffff) << 5;
            s->regs.dst_pitch = (data & 0x7fe00000) >> 21;
            s->regs.dst_tile = data >> 31;
        } else {
            s->regs.dst_offset = (data & 0x3fffff) << 10;
            s->regs.dst_pitch = (data & 0x3fc00000) >> 16;
            s->regs.dst_tile = data >> 30;
        }
        break;
    case SRC_Y_X:
        s->regs.src_x = data & 0x3fff;
        s->regs.src_y = (data >> 16) & 0x3fff;
        break;
    case DST_Y_X:
        s->regs.dst_x = data & 0x3fff;
        s->regs.dst_y = (data >> 16) & 0x3fff;
        break;
    case DST_HEIGHT_WIDTH:
        s->regs.dst_width = data & 0x3fff;
        s->regs.dst_height = (data >> 16) & 0x3fff;
        ati_2d_blt(s);
        break;
    case DP_GUI_MASTER_CNTL:
        s->regs.dp_gui_master_cntl = data & 0xf800000f;
        /* DP_DATATYPE bit 29, HOST_BIG_ENDIAN_EN, has no field here. */
        s->regs.dp_datatype = (s->regs.dp_datatype & BIT(29)) |
                              (data & 0x0f00) >> 8 | (data & 0x30f0) << 4 |
                              (data & 0xc000) << 16;
        /*
         * On the Radeon, bit 27 is the third bit of SRC_TYPE (AMD R5xx
         * Acceleration guide v1.5, SETTINGS.GUI_CONTROL), where the Rage 128
         * has GMC_3D_FCN_EN; the model keeps it as bit 18 of DP_DATATYPE's
         * source type, which DP_DATATYPE writes already carry.
         */
        if (!ati_is_rage128(s) && (data & GMC_SRC_DATATYPE_HI)) {
            s->regs.dp_datatype |= 0x00040000;
        }
        s->regs.dp_mix = (data & GMC_ROP3_MASK) | (data & 0x7000000) >> 16;
        /*
         * GMC_CLR_CMP_CNTL_DIS (bit 28): "1 = clear CLR_CMP_FN_DST,
         * CLR_CMP_FN_SRC" (RRG, DP_GUI_MASTER_CNTL).  The XFree86 r128 driver
         * sets this bit in the base GUI control word of every operation, so a
         * colour-key left enabled by a transparent blit is cleared by the next
         * op's control write.  Without honouring it a stale key (e.g. from a
         * KDE window-decoration blit) leaks into the following text and fill
         * operations, dropping keyed pixels and corrupting them.
         */
        if (data & GMC_DST_CLR_CMP_FCN_CLEAR) {
            s->regs.clr_cmp_cntl &= ~0x00000707u; /* clear FN_SRC[2:0],FN_DST[10:8] */
        }

        if (!(data & GMC_SRC_PITCH_OFFSET_CNTL)) {
            s->regs.src_offset = s->regs.default_offset;
            s->regs.src_pitch = s->regs.default_pitch;
            s->regs.src_tile = s->regs.default_tile;
        }
        if (!(data & GMC_DST_PITCH_OFFSET_CNTL)) {
            s->regs.dst_offset = s->regs.default_offset;
            s->regs.dst_pitch = s->regs.default_pitch;
            s->regs.dst_tile = s->regs.default_tile;
        }
        if (!(data & GMC_SRC_CLIPPING)) {
            s->regs.src_sc_right = s->regs.default_sc_right;
            s->regs.src_sc_bottom = s->regs.default_sc_bottom;
        }
        if (!(data & GMC_DST_CLIPPING)) {
            s->regs.sc_top = 0;
            s->regs.sc_left = 0;
            s->regs.sc_right = s->regs.default_sc_right;
            s->regs.sc_bottom = s->regs.default_sc_bottom;
        }
        /*
         * What else the write does (RRG-G04100-C 7-33, 7-34 and 7-40):
         * DST_X_DIR, DST_Y_DIR and POLY_LINE become 1, bit 30 opens the masks
         * and, on the Rage 128, bit 27 = 0 turns the scaler and 3D pipe off.
         * The Radeon's bit 30 is the same (R5xx guide, GMC_WR_MSK_DIS), and
         * ati2dvag relies on it.  Its X driver relies on the directions: it
         * sets none for its pattern fills, whatever copy came before
         * (radeon_accelfuncs.c, RADEONSetupForMono8x8PatternFill).
         */
        s->regs.dp_cntl |= DST_X_LEFT_TO_RIGHT | DST_Y_TOP_TO_BOTTOM |
                           DST_POLYLINE_NONLAST;
        if (data & GMC_WRITE_MASK_SET) {
            s->regs.dp_write_mask = 0xffffffff;
            s->regs.clr_cmp_msk = 0xffffffff;
        }
        if (ati_is_rage128(s)) {
            s->regs.dp_datatype |= (data & 0x8000) << 16;
            if (!(data & GMC_3D_FCN_EN)) {
                s->regs.scale_3d_cntl &= ~SCALE_3D_FCN_MASK;
            }
            if (data & GMC_AUX_CLIP_CLEAR) {
                s->r128.aux_sc[0] &= ~0x15;     /* AUXn_SC_ENB */
            }
        }
        break;
    case DST_WIDTH_X:
        s->regs.dst_x = data & 0x3fff;
        s->regs.dst_width = (data >> 16) & 0x3fff;
        ati_2d_blt(s);
        break;
    case SRC_X_Y:
        s->regs.src_y = data & 0x3fff;
        s->regs.src_x = (data >> 16) & 0x3fff;
        break;
    case DST_X_Y:
        s->regs.dst_y = data & 0x3fff;
        s->regs.dst_x = (data >> 16) & 0x3fff;
        break;
    case DST_WIDTH_HEIGHT:
        s->regs.dst_height = data & 0x3fff;
        s->regs.dst_width = (data >> 16) & 0x3fff;
        ati_2d_blt(s);
        break;
    case DST_HEIGHT_Y:
        s->regs.dst_y = data & 0x3fff;
        s->regs.dst_height = (data >> 16) & 0x3fff;
        break;
    case SRC_OFFSET:
            s->regs.src_offset = data & 0xfffffff0;
        break;
    case SRC_PITCH:
            s->regs.src_pitch = data & 0x3fff;
        if (ati_is_rage128(s)) {
            s->regs.src_tile = (data >> 16) & 1;
        }
        break;
    case DP_BRUSH_BKGD_CLR:
        s->regs.dp_brush_bkgd_clr = data;
        break;
    case DP_BRUSH_FRGD_CLR:
        s->regs.dp_brush_frgd_clr = data;
        break;
    case BRUSH_Y_X:
        /*
         * X alignment in 4:0, Y alignment in 12:8, the line pattern's start
         * in 20:16 (AMD R5xx guide, SETTINGS BRUSH_Y_X); the r128 and radeon
         * X drivers write (patterny << 8) | patternx for pattern fills.
         */
        s->regs.brush_y_x = data & 0x1f1f1f;
        break;
    case BRUSH_DATA0:
        s->regs.brush_data0 = data;
        break;
    case BRUSH_DATA1:
        s->regs.brush_data1 = data;
        break;
    case BRUSH_DATA1 + 4 ... BRUSH_DATA63:
        s->r128.brush_data[(addr - BRUSH_DATA0) / 4] = data;
        break;
    case CLR_CMP_CNTL:
        s->regs.clr_cmp_cntl = data;
        break;
    case CLR_CMP_CLR_SRC:
        s->regs.clr_cmp_clr_src = data;
        break;
    case CLR_CMP_CLR_DST:
        s->regs.clr_cmp_clr_dst = data;
        break;
    case CLR_CMP_MASK:
        s->regs.clr_cmp_msk = data;
        break;
    case DST_LINE_START:
        s->regs.dst_line_start = data;
        break;
    case DST_LINE_END:
        ati_2d_line(s, s->regs.dst_line_start, data);
        s->regs.dst_line_start = data;
        break;
    case DST_LINE_PATCOUNT:
        /*
         * Where the pen's pattern starts, for the next line: the X driver
         * writes the phase of its dashes here (xf86-video-ati
         * radeon_accelfuncs.c, RADEONSubsequentDashedTwoPointLine).
         */
        s->regs.brush_y_x = deposit32(s->regs.brush_y_x, 16, 5, data);
        break;
    case DP_CNTL:
        s->regs.dp_cntl = data;
        break;
    case DP_SRC_FRGD_CLR:
        s->regs.dp_src_frgd_clr = data;
        break;
    case DP_SRC_BKGD_CLR:
        s->regs.dp_src_bkgd_clr = data;
        break;
    case DP_DATATYPE:
        s->regs.dp_datatype = data & 0xe0070f0f;
        break;
    case DP_MIX:
        s->regs.dp_mix = data & 0x00ff0700;
        break;
    case DP_WRITE_MASK:
        s->regs.dp_write_mask = data;
        break;
    case DEFAULT_OFFSET:
        if (ati_is_rage128(s)) {
            s->regs.default_offset = data & 0xfffffff0;
        } else {
            /* Radeon has DEFAULT_PITCH_OFFSET here like DST_PITCH_OFFSET */
            s->regs.default_offset = (data & 0x3fffff) << 10;
            s->regs.default_pitch = (data & 0x3fc00000) >> 16;
            s->regs.default_tile = data >> 30;
        }
        break;
    case DEFAULT_PITCH:
        if (ati_is_rage128(s)) {
            s->regs.default_pitch = data & 0x3fff;
            s->regs.default_tile = (data >> 16) & 1;
        }
        break;
    case DEFAULT_SC_BOTTOM_RIGHT:
        s->regs.default_sc_right = data & 0x3fff;
        s->regs.default_sc_bottom = (data >> 16) & 0x3fff;
        break;
    case SC_TOP_LEFT:
        s->regs.sc_left = data & sc_mask;
        s->regs.sc_top = (data >> 16) & sc_mask;
        break;
    case SC_LEFT:
        s->regs.sc_left = data & sc_mask;
        break;
    case SC_TOP:
        s->regs.sc_top = data & sc_mask;
        break;
    case SC_BOTTOM_RIGHT:
        s->regs.sc_right = data & sc_mask;
        s->regs.sc_bottom = (data >> 16) & sc_mask;
        break;
    case SC_RIGHT:
        s->regs.sc_right = data & sc_mask;
        break;
    case SC_BOTTOM:
        s->regs.sc_bottom = data & sc_mask;
        break;
    case SRC_SC_BOTTOM_RIGHT:
        s->regs.src_sc_right = data & 0x3fff;
        s->regs.src_sc_bottom = (data >> 16) & 0x3fff;
        break;
    case SRC_SC_RIGHT:
        s->regs.src_sc_right = data & 0x3fff;
        break;
    case SRC_SC_BOTTOM:
        s->regs.src_sc_bottom = data & 0x3fff;
        break;
    case HOST_DATA0:
    case HOST_DATA1:
    case HOST_DATA2:
    case HOST_DATA3:
    case HOST_DATA4:
    case HOST_DATA5:
    case HOST_DATA6:
    case HOST_DATA7:
    case HOST_DATA_LAST:
        if (!s->host_data.active) {
            break;
        }
        /*
         * HOST_DATA_LAST sends what is in hand to the engine; it does not cut
         * the rectangle short.  The X driver writes the last dword of every
         * line of a small image there (xf86-video-ati radeon_accelfuncs.c,
         * scanline_direct).
         */
        s->host_data.acc[s->host_data.next++] = data;
        if (addr == HOST_DATA_LAST || ati_host_data_complete(s) ||
            s->host_data.next == ARRAY_SIZE(s->host_data.acc)) {
            ati_host_data_flush(s);
        }
        break;
    case SCALE_3D_CNTL ... SCALE_3D_CNTL + 3:
        ati_reg_write_offs(&s->regs.scale_3d_cntl,
                           addr - SCALE_3D_CNTL, data, size);
        break;
    case SETUP_CNTL ... SETUP_CNTL + 3:
        ati_reg_write_offs(&s->regs.setup_cntl,
                           addr - SETUP_CNTL, data, size);
        break;
    case 0x1a88 ... 0x1a93:
        /* The alpha of the same interpolator, for the scaler's pixels. */
        ati_reg_write_offs((uint32_t *)&s->regs.su_alpha[(addr - 0x1a88) / 4],
                           addr & 3, data, size);
        break;
    case 0x1a40 ... 0x1a63:
    {
        /*
         * Setup-engine per-channel colour DDA.  Three channels (R,G,B) on a
         * 12-byte stride, each {dx, dy, value} at +0/+4/+8 (signed 16.16).
         * A write arms a Gouraud fill; it stays armed across the clip-rect
         * blits of one gradient (a fresh plane starts a new burst).
         */
        unsigned off = addr - 0x1a40;
        unsigned ch = off / 0xc;
        unsigned field = off % 0xc;
        int32_t *reg = field < 4 ? &s->regs.su_color_dx[ch] :
                       field < 8 ? &s->regs.su_color_dy[ch] :
                                   &s->regs.su_color_val[ch];

        ati_reg_write_offs((uint32_t *)reg, addr & 3, data, size);
        s->regs.su_gouraud_armed = true;
        s->regs.su_gouraud_rect_valid = false;
        break;
    }
    default:
    {
        int aux = ati_init_aux_slot(addr);

        if (!ati_is_rage128(s) && (ati_r100_3d_write(s, addr, data, size) ||
                                   ati_r100_mm_write(s, addr, data, size))) {
            break;
        }
        if (aux >= 0) {
            ati_reg_write_offs(&s->regs.init_aux[aux], addr & 3, data, size);
            /*
             * The microcode address advances after each DATAH/DATAL pair,
             * high word first (RAGE 128 SDK manual 5.2.2; the Radeon's
             * CP_ME_RAM_* at the same offsets, Linux r100.c:1131-1137).
             */
            if ((addr & ~3ULL) == 0x07e0) {
                s->regs.init_aux[ati_init_aux_slot(0x07d4)]++;
                /* The flag is a word of the microcode, 0 in the file. */
                s->r128.mode_24bpp = false;
            }
            if ((addr & ~3ULL) == ATI_R100_SURFACE_CNTL &&
                !ati_is_rage128(s)) {
                ati_surfaces_update(s);
            }
        } else {
            ati_unimp(s, addr, true, data);
        }
        break;
    }
    }
}

static bool ati_r100_mm_write(ATIVGAState *s, hwaddr addr, uint64_t data,
                              unsigned size)
{
    uint32_t *reg = ati_r100_surface_reg(s, addr);
    int aux = ati_r100_aux_slot(addr);

    if (aux >= 0) {
        ati_reg_write_offs(&s->regs.r100_aux[aux], addr & 3, data, size);
        /* A CP turned on fetches what the ring already holds. */
        if ((addr & ~3ULL) == ATI_R100_CP_CSQ_CNTL) {
            ati_r100_cp_run(s);
        }
    } else if (reg) {
        ati_reg_write_offs(reg, addr & 3, data, size);
        if ((addr & 0xf) / 4 == 3 && !s->r100_tiling && (*reg & 0xffff)) {
            ati_r100_surface_unimp(s, addr & ~3ULL, *reg);
        }
        ati_surfaces_update(s);
    } else if (addr >= 0x3b0 && addr + size <= 0x3e0) {
        ati_r100_vga_write(s, addr, data, size);
    } else if ((addr & ~3ULL) == GPIO_CRT2_DDC) {
        ati_gpio_ddc_write(s, &s->regs.gpio_crt2_ddc, addr - GPIO_CRT2_DDC,
                           data, size, false);
    } else if ((addr & ~3ULL) == ATI_R100_RB2D_DC_CTLSTAT ||
               (addr & ~3ULL) == ATI_R100_RB3D_DC_CTLSTAT ||
               (addr & ~3ULL) == ATI_R100_DC_CTLSTAT) {
        /* completes at once, see ati_r100_mm_read() */
    } else if ((addr & ~3ULL) == ATI_R100_CP_RB_RPTR_WR) {
        /*
         * CP_RB_CNTL.RB_RPTR_WR_ENA (bit 31) lets a driver set the read
         * pointer here (r100.c r100_cp_init).
         */
        if (s->regs.init_aux[ati_init_aux_slot(0x0704)] & BIT(31)) {
            ati_reg_write_offs(&s->regs.pm4_dl_rptr, addr & 3, data, size);
        }
    } else {
        return false;   /* SURFACE_CNTL itself is an init_aux slot */
    }
    return true;
}

/*
 * CONFIG_CNTL APER_REG_ENDIAN, "Big endian: 32 bpp swapping" of the memory
 * mapped register apertures (RAGE 128 PRO RRG-G04500-C, CONFIG_CNTL, p. 3-9):
 * the byte lanes of each dword reverse, so a big-endian CPU reads registers in
 * its own byte order.  HP-UX's X server sets it before its first register
 * read.  The I/O aperture keeps little-endian lanes.
 */
static uint64_t ati_mm_aper_read(void *opaque, hwaddr addr, unsigned int size)
{
    ATIVGAState *s = opaque;
    uint64_t val;

    if (!(s->regs.config_cntl & APER_REG_ENDIAN)) {
        return ati_mm_read(s, addr, size);
    }
    val = ati_mm_read(s, addr ^ (4 - size), size);
    return size == 4 ? bswap32(val) : size == 2 ? bswap16(val) : val;
}

static void ati_mm_aper_write(void *opaque, hwaddr addr, uint64_t data,
                              unsigned int size)
{
    ATIVGAState *s = opaque;

    if (s->regs.config_cntl & APER_REG_ENDIAN) {
        addr ^= 4 - size;
        data = size == 4 ? bswap32(data) : size == 2 ? bswap16(data) : data;
    }
    ati_mm_write(s, addr, data, size);
}

static const MemoryRegionOps ati_mm_ops = {
    .read = ati_mm_aper_read,
    .write = ati_mm_aper_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static const MemoryRegionOps ati_io_ops = {
    .read = ati_mm_read,
    .write = ati_mm_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static bool ati_init_regs_needed(void *opaque)
{
    ATIVGARegs *r = opaque;
    unsigned i;

    if (r->clock_cntl_index) {
        return true;
    }
    for (i = 0; i < ARRAY_SIZE(r->pll_regs); i++) {
        if (r->pll_regs[i]) {
            return true;
        }
    }
    for (i = 0; i < ARRAY_SIZE(r->init_aux); i++) {
        if (r->init_aux[i]) {
            return true;
        }
    }
    return r->pm4_dl_rptr || r->pm4_dl_wptr;
}

static const VMStateDescription vmstate_ati_vga_init_regs = {
    .name = "ati-vga/regs/init",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_init_regs_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(clock_cntl_index, ATIVGARegs),
        VMSTATE_UINT32_SUB_ARRAY(pll_regs, ATIVGARegs, 0, 32),
        VMSTATE_UINT32_ARRAY(init_aux, ATIVGARegs, 40),
        VMSTATE_UINT32(pm4_dl_rptr, ATIVGARegs),
        VMSTATE_UINT32(pm4_dl_wptr, ATIVGARegs),
        VMSTATE_UINT32(crtc_vblank_save, ATIVGARegs),
        VMSTATE_END_OF_LIST()
    }
};

static bool ati_pll_hi_needed(void *opaque)
{
    ATIVGARegs *r = opaque;
    unsigned i;

    for (i = 32; i < ARRAY_SIZE(r->pll_regs); i++) {
        if (r->pll_regs[i]) {
            return true;
        }
    }
    return false;
}

static const VMStateDescription vmstate_ati_vga_pll_hi = {
    .name = "ati-vga/regs/pll-hi",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_pll_hi_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_SUB_ARRAY(pll_regs, ATIVGARegs, 32, 32),
        VMSTATE_END_OF_LIST()
    }
};

static bool ati_brush_regs_needed(void *opaque)
{
    ATIVGARegs *r = opaque;

    return r->brush_y_x || r->brush_data0 || r->brush_data1 ||
           r->dst_line_start || r->clr_cmp_cntl || r->clr_cmp_clr_src ||
           r->clr_cmp_clr_dst || r->clr_cmp_msk;
}

static const VMStateDescription vmstate_ati_vga_brush_regs = {
    .name = "ati-vga/regs/brush",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_brush_regs_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(brush_y_x, ATIVGARegs),
        VMSTATE_UINT32(brush_data0, ATIVGARegs),
        VMSTATE_UINT32(brush_data1, ATIVGARegs),
        VMSTATE_UINT32(dst_line_start, ATIVGARegs),
        VMSTATE_UINT32(clr_cmp_cntl, ATIVGARegs),
        VMSTATE_UINT32(clr_cmp_clr_src, ATIVGARegs),
        VMSTATE_UINT32(clr_cmp_clr_dst, ATIVGARegs),
        VMSTATE_UINT32(clr_cmp_msk, ATIVGARegs),
        VMSTATE_END_OF_LIST()
    }
};

static bool ati_setup_regs_needed(void *opaque)
{
    ATIVGARegs *r = opaque;
    unsigned i;

    if (r->scale_3d_cntl || r->tex_cntl || r->setup_cntl ||
        r->su_gouraud_armed) {
        return true;
    }
    for (i = 0; i < 3; i++) {
        if (r->su_color_dx[i] || r->su_color_dy[i] || r->su_color_val[i] ||
            r->su_alpha[i]) {
            return true;
        }
    }
    return false;
}

static const VMStateDescription vmstate_ati_vga_setup_regs = {
    .name = "ati-vga/regs/setup",
    .version_id = 3,
    .minimum_version_id = 1,
    .needed = ati_setup_regs_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(scale_3d_cntl, ATIVGARegs),
        VMSTATE_UINT32(setup_cntl, ATIVGARegs),
        VMSTATE_INT32_ARRAY(su_color_dx, ATIVGARegs, 3),
        VMSTATE_INT32_ARRAY(su_color_dy, ATIVGARegs, 3),
        VMSTATE_INT32_ARRAY(su_color_val, ATIVGARegs, 3),
        VMSTATE_BOOL(su_gouraud_armed, ATIVGARegs),
        VMSTATE_UINT32_V(tex_cntl, ATIVGARegs, 2),
        VMSTATE_INT32_ARRAY_V(su_alpha, ATIVGARegs, 3, 3),
        VMSTATE_END_OF_LIST()
    }
};

static bool ati_gui_scratch_needed(void *opaque)
{
    ATIVGARegs *r = opaque;
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(r->gui_scratch); i++) {
        if (r->gui_scratch[i]) {
            return true;
        }
    }
    return false;
}

static const VMStateDescription vmstate_ati_vga_gui_scratch = {
    .name = "ati-vga/regs/gui-scratch",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_gui_scratch_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(gui_scratch, ATIVGARegs, 6),
        VMSTATE_END_OF_LIST()
    }
};

static bool ati_r100_regs_needed(void *opaque)
{
    ATIVGARegs *r = opaque;

    return r->config_memsize || r->gpio_crt2_ddc ||
           !buffer_is_zero(r->r100_aux, sizeof(r->r100_aux)) ||
           !buffer_is_zero(r->surface, sizeof(r->surface));
}

static const VMStateDescription vmstate_ati_vga_r100_regs = {
    .name = "ati-vga/regs/r100",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_r100_regs_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(r100_aux, ATIVGARegs, 40),
        VMSTATE_UINT32_2DARRAY(surface, ATIVGARegs, 8, 3),
        VMSTATE_UINT32(config_memsize, ATIVGARegs),
        VMSTATE_UINT32(gpio_crt2_ddc, ATIVGARegs),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_ati_vga_regs = {
    .name = "ati-vga/regs",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(mm_index, ATIVGARegs),
        VMSTATE_UINT32_ARRAY(bios_scratch, ATIVGARegs, 8),
        VMSTATE_UINT32(gen_int_cntl, ATIVGARegs),
        VMSTATE_UINT32(gen_int_status, ATIVGARegs),
        VMSTATE_UINT32(crtc_gen_cntl, ATIVGARegs),
        VMSTATE_UINT32(crtc_ext_cntl, ATIVGARegs),
        VMSTATE_UINT32(dac_cntl, ATIVGARegs),
        VMSTATE_UINT32(gpio_vga_ddc, ATIVGARegs),
        VMSTATE_UINT32(gpio_dvi_ddc, ATIVGARegs),
        VMSTATE_UINT32(gpio_monid, ATIVGARegs),
        VMSTATE_UINT32(config_cntl, ATIVGARegs),
        VMSTATE_UINT32_ARRAY(palette, ATIVGARegs, 256),
        VMSTATE_UINT32(crtc_h_total_disp, ATIVGARegs),
        VMSTATE_UINT32(crtc_h_sync_strt_wid, ATIVGARegs),
        VMSTATE_UINT32(crtc_v_total_disp, ATIVGARegs),
        VMSTATE_UINT32(crtc_v_sync_strt_wid, ATIVGARegs),
        VMSTATE_UINT32(crtc_offset, ATIVGARegs),
        VMSTATE_UINT32(crtc_offset_cntl, ATIVGARegs),
        VMSTATE_UINT32(crtc_pitch, ATIVGARegs),
        VMSTATE_UINT32(cur_offset, ATIVGARegs),
        VMSTATE_UINT32(cur_hv_pos, ATIVGARegs),
        VMSTATE_UINT32(cur_hv_offs, ATIVGARegs),
        VMSTATE_UINT32(cur_color0, ATIVGARegs),
        VMSTATE_UINT32(cur_color1, ATIVGARegs),
        VMSTATE_UINT32(dst_offset, ATIVGARegs),
        VMSTATE_UINT32(dst_pitch, ATIVGARegs),
        VMSTATE_UINT32(dst_tile, ATIVGARegs),
        VMSTATE_UINT32(dst_width, ATIVGARegs),
        VMSTATE_UINT32(dst_height, ATIVGARegs),
        VMSTATE_UINT32(src_offset, ATIVGARegs),
        VMSTATE_UINT32(src_pitch, ATIVGARegs),
        VMSTATE_UINT32(src_tile, ATIVGARegs),
        VMSTATE_UINT32(src_x, ATIVGARegs),
        VMSTATE_UINT32(src_y, ATIVGARegs),
        VMSTATE_UINT32(dst_x, ATIVGARegs),
        VMSTATE_UINT32(dst_y, ATIVGARegs),
        VMSTATE_UINT32(dp_gui_master_cntl, ATIVGARegs),
        VMSTATE_UINT32(dp_brush_bkgd_clr, ATIVGARegs),
        VMSTATE_UINT32(dp_brush_frgd_clr, ATIVGARegs),
        VMSTATE_UINT32(dp_src_frgd_clr, ATIVGARegs),
        VMSTATE_UINT32(dp_src_bkgd_clr, ATIVGARegs),
        VMSTATE_UINT16(sc_top, ATIVGARegs),
        VMSTATE_UINT16(sc_left, ATIVGARegs),
        VMSTATE_UINT16(sc_bottom, ATIVGARegs),
        VMSTATE_UINT16(sc_right, ATIVGARegs),
        VMSTATE_UINT16(src_sc_bottom, ATIVGARegs),
        VMSTATE_UINT16(src_sc_right, ATIVGARegs),
        VMSTATE_UINT32(dp_cntl, ATIVGARegs),
        VMSTATE_UINT32(dp_datatype, ATIVGARegs),
        VMSTATE_UINT32(dp_mix, ATIVGARegs),
        VMSTATE_UINT32(dp_write_mask, ATIVGARegs),
        VMSTATE_UINT32(default_offset, ATIVGARegs),
        VMSTATE_UINT32(default_pitch, ATIVGARegs),
        VMSTATE_UINT16(default_sc_bottom, ATIVGARegs),
        VMSTATE_UINT16(default_sc_right, ATIVGARegs),
        VMSTATE_UINT32(default_tile, ATIVGARegs),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_ati_vga_init_regs,
        &vmstate_ati_vga_pll_hi,
        &vmstate_ati_vga_brush_regs,
        &vmstate_ati_vga_setup_regs,
        &vmstate_ati_vga_gui_scratch,
        &vmstate_ati_vga_r100_regs,
        NULL
    }
};

static const VMStateDescription vmstate_ati_host_data = {
    .name = "ati-vga/host-data",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(active, ATIHostDataState),
        VMSTATE_UINT32(row, ATIHostDataState),
        VMSTATE_UINT32(col, ATIHostDataState),
        VMSTATE_UINT32(next, ATIHostDataState),
        VMSTATE_UINT32_ARRAY(acc, ATIHostDataState, 4),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_ati_bitbang_i2c = {
    .name = "ati-vga/bitbang-i2c",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_SINGLE(state, bitbang_i2c_interface, 0,
                       vmstate_info_int32, bitbang_i2c_state),
        VMSTATE_INT32(last_data, bitbang_i2c_interface),
        VMSTATE_INT32(last_clock, bitbang_i2c_interface),
        VMSTATE_INT32(device_out, bitbang_i2c_interface),
        VMSTATE_UINT8(buffer, bitbang_i2c_interface),
        VMSTATE_INT32(current_addr, bitbang_i2c_interface),
        VMSTATE_END_OF_LIST()
    },
};

static int ati_vga_post_load(void *opaque, int version_id)
{
    ATIVGAState *s = opaque;
    bool cursor_enabled = s->regs.crtc_gen_cntl & CRTC2_CUR_EN;

    if (s->host_data.next >= ARRAY_SIZE(s->host_data.acc) ||
        s->bbi2c.state < STOPPED || s->bbi2c.state > SENT_NACK) {
        return -EINVAL;
    }
    s->crtc_int_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (!ati_raster_valid(&s->raster, s->crtc_int_ns)) {
        return -EINVAL;
    }

    s->mode = s->regs.crtc_gen_cntl & CRTC2_EXT_DISP_EN ?
              EXT_MODE : VGA_MODE;
    s->vga.direct_palette = s->mode == EXT_MODE;
    s->vga.dac_8bit = !!(s->regs.dac_cntl & DAC_8BIT_EN);
    s->vga.graphic_mode = -1;
    s->vga.update_retrace_info(&s->vga);
    ati_update_shadow(s);
    if (s->cursor_guest_mode) {
        s->cursor_size = UINT16_MAX;
    } else {
        if (cursor_enabled) {
            ati_cursor_define(s);
        }
        qemu_console_set_mouse(s->vga.con, s->regs.cur_hv_pos >> 16,
                               s->regs.cur_hv_pos & 0xffff, cursor_enabled);
    }
    ati_crtc_retime(s);
    ati_surfaces_update(s);
    ati_r128_config_update(s);
    qemu_console_hw_invalidate(s->vga.con);
    return ati_is_rage128(s) ? 0 : ati_r100_3d_post_load(s);
}

static bool ati_vga_held_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return s->vga_held;
}

static const VMStateDescription vmstate_ati_vga_held = {
    .name = "ati-vga/vga-held",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_held_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(vga_held, ATIVGAState),
        VMSTATE_UINT8_ARRAY(vga_gr, ATIVGAState, 2),
        VMSTATE_UINT8_ARRAY(vga_cr, ATIVGAState, 7),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_vga_palette2_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return !buffer_is_zero(s->palette2, sizeof(s->palette2));
}

static const VMStateDescription vmstate_ati_vga_palette2 = {
    .name = "ati-vga/palette2",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_palette2_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(palette2, ATIVGAState, 256),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_vga_raster_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return s->raster.base;
}

static const VMStateDescription vmstate_ati_vga_raster = {
    .name = "ati-vga/raster",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_raster_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_INT64(raster.frame_ns, ATIVGAState),
        VMSTATE_INT64(raster.base, ATIVGAState),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_vga_r100_clut_load_only(void *opaque)
{
    return false;
}

/*
 * States saved before 79fe598c have the CLUT behind "ati-vga/r100".  There
 * the loader takes it for a subsection of that one, whose name is a prefix.
 */
static const VMStateDescription vmstate_ati_vga_r100_clut_old = {
    .name = "ati-vga/r100-clut",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_r100_clut_load_only,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(r100_clut, ATIVGAState, 256),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_vga_r100_3d_needed(void *opaque)
{
    return !ati_is_rage128(opaque);
}

static const VMStateDescription vmstate_ati_vga_r100_3d = {
    .name = "ati-vga/r100",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_r100_3d_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT(r100, ATIVGAState, 1, vmstate_ati_r100_3d,
                       ATIR100State),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_ati_vga_r100_clut_old,
        NULL
    },
};

static bool ati_vga_r100_clut_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return !ati_is_rage128(s) &&
           !buffer_is_zero(s->r100_clut, sizeof(s->r100_clut));
}

static const VMStateDescription vmstate_ati_vga_r100_clut = {
    .name = "ati-vga/r100-clut",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_r100_clut_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(r100_clut, ATIVGAState, 256),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_ati_r128 = {
    .name = "ati-vga/r128-2d",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(brush_data, ATIR128State, 64),
        VMSTATE_UINT32(bres_err, ATIR128State),
        VMSTATE_UINT32(bres_inc, ATIR128State),
        VMSTATE_UINT32(bres_dec, ATIR128State),
        VMSTATE_UINT32(trail_err, ATIR128State),
        VMSTATE_UINT32(trail_inc, ATIR128State),
        VMSTATE_UINT32(trail_dec, ATIR128State),
        VMSTATE_UINT32(trail_x, ATIR128State),
        VMSTATE_UINT32(dst_x_fract, ATIR128State),
        VMSTATE_UINT32(dst_y_fract, ATIR128State),
        VMSTATE_UINT32_ARRAY(scale_clut, ATIR128State, 256),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_vga_r128_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return ati_is_rage128(s) && !buffer_is_zero(&s->r128, sizeof(s->r128));
}

static const VMStateDescription vmstate_ati_vga_r128 = {
    .name = "ati-vga/r128",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_r128_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT(r128, ATIVGAState, 1, vmstate_ati_r128, ATIR128State),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_vga_r128_3d_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return ati_is_rage128(s) &&
           (!buffer_is_zero(&s->r128_3d, sizeof(s->r128_3d)) ||
            !buffer_is_zero(s->r128.aux_sc, sizeof(s->r128.aux_sc)) ||
            s->r128.mode_24bpp);
}

static const VMStateDescription vmstate_ati_vga_r128_3d = {
    .name = "ati-vga/r128-3d",
    .version_id = 2,
    .minimum_version_id = 1,
    .needed = ati_vga_r128_3d_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT(r128_3d, ATIVGAState, 1, vmstate_ati_r128_3d,
                       ATIR1283DState),
        VMSTATE_UINT32_ARRAY(r128.aux_sc, ATIVGAState, 13),
        VMSTATE_BOOL_V(r128.mode_24bpp, ATIVGAState, 2),
        VMSTATE_END_OF_LIST()
    },
};

/* BRUSH_DATA2-63 of the Radeon; the Rage 128's are in ati-vga/r128. */
static bool ati_vga_r100_brush_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return !ati_is_rage128(s) &&
           !buffer_is_zero(s->r128.brush_data, sizeof(s->r128.brush_data));
}

static const VMStateDescription vmstate_ati_vga_r100_brush = {
    .name = "ati-vga/r100-brush",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_vga_r100_brush_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(r128.brush_data, ATIVGAState, 64),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_ati_vga = {
    .name = "ati-vga",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = ati_vga_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(dev, ATIVGAState),
        VMSTATE_STRUCT(vga, ATIVGAState, 0,
                       vmstate_vga_common, VGACommonState),
        VMSTATE_STRUCT(regs, ATIVGAState, 0,
                       vmstate_ati_vga_regs, ATIVGARegs),
        VMSTATE_STRUCT(host_data, ATIVGAState, 0,
                       vmstate_ati_host_data, ATIHostDataState),
        VMSTATE_STRUCT(bbi2c, ATIVGAState, 0,
                       vmstate_ati_bitbang_i2c, bitbang_i2c_interface),
        VMSTATE_TIMER(vblank_timer, ATIVGAState),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_ati_vga_held,
        /* In front of r100 and r128, whose names are prefixes of these. */
        &vmstate_ati_vga_r100_clut,
        &vmstate_ati_vga_palette2,
        &vmstate_ati_vga_raster,
        &vmstate_ati_vga_r100_brush,
        &vmstate_ati_vga_r128_3d,
        &vmstate_ati_vga_r100_3d,
        &vmstate_ati_vga_r128,
        &vmstate_ati_overlay,
        NULL
    },
};

static void ati_vga_realize(PCIDevice *dev, Error **errp)
{
    ATIVGAState *s = ATI_VGA(dev);
    VGACommonState *vga = &s->vga;
    I2CBus *i2cbus;

#ifndef CONFIG_PIXMAN
    if (s->use_pixman != 0) {
        warn_report("x-pixman != 0, not effective without PIXMAN");
    }
#endif

    if (s->model) {
        int i;
        for (i = 0; i < ARRAY_SIZE(ati_model_aliases); i++) {
            if (!strcmp(s->model, ati_model_aliases[i].name)) {
                s->dev_id = ati_model_aliases[i].dev_id;
                break;
            }
        }
        if (i >= ARRAY_SIZE(ati_model_aliases)) {
            warn_report("Unknown ATI VGA model name, "
                        "using default rage128p");
        }
    }
    if (!ati_is_rage128(s) &&
        s->dev_id != PCI_DEVICE_ID_ATI_RADEON_QY) {
        error_setg(errp, "Unknown ATI VGA device id, "
                   "only 0x5046, 0x5245, 0x5246 and 0x5159 are supported");
        return;
    }
    pci_set_word(dev->config + PCI_DEVICE_ID, s->dev_id);

    if (s->dev_id == PCI_DEVICE_ID_ATI_RADEON_QY &&
        s->vga.vram_size_mb < 16) {
        warn_report("Too small video memory for device id");
        s->vga.vram_size_mb = 16;
    }

    /* init vga bits */
    if (!vga_common_init(vga, OBJECT(s), errp)) {
        return;
    }
    vga->get_crtc_ext = ati_get_crtc_ext;
    ati_raster_init(&s->raster);
    pci_init_vga_space(dev, &s->vga_space);
    vga_init(vga, OBJECT(s), &s->vga_space.mem, &s->vga_space.io, false);
    portio_list_init(&s->vga_port_list, OBJECT(s), ati_vga_portio_list,
                     vga, "vga");
    portio_list_set_flush_coalesced(&s->vga_port_list);
    portio_list_add(&s->vga_port_list, &s->vga_space.io, 0x3b0);
    ati_vga_ops = s->vga.hw_ops;
    vga->con = qemu_graphic_console_create(DEVICE(s), 0, &ati_gfx_ops, vga);
    vga->cursor_invalidate = ati_display_invalidate;
    vga->cursor_draw_line = ati_display_draw_line;

    /* ddc, edid */
    i2cbus = i2c_init_bus(DEVICE(s), "ati-vga.ddc");
    bitbang_i2c_init(&s->bbi2c, i2cbus);
    i2c_slave_set_address(I2C_SLAVE(&s->i2cddc), 0x50);
    /* A monitor on the VGA connector takes analog RGB. */
    s->i2cddc.edid_info.analog = s->ddc_vga || ati_is_rage128(s);
    qdev_realize(DEVICE(&s->i2cddc), BUS(i2cbus), &error_abort);

    /* mmio register space */
    memory_region_init_io(&s->mm, OBJECT(s), &ati_mm_ops, s, "ati.mmregs",
                          ati_is_rage128(s) ? ATI_RAGE128_MMIO_SIZE :
                                              ATI_R100_MMIO_SIZE);
    /* io space: the first 256 bytes of the registers */
    memory_region_init_io(&s->io, OBJECT(s), &ati_io_ops, s, "ati.io", 0x100);

    /*
     * The framebuffer is at the beginning of the linear aperture.  The Rage
     * 128 has two such apertures; the AGP memory that follows the framebuffer
     * in each of them is not modelled.
     */
    if (!s->linear_aper_sz) {
        if (ati_is_rage128(s)) {
            s->linear_aper_sz = ATI_RAGE128_LINEAR_APER_SIZE;
        } else {
            s->linear_aper_sz = ATI_R100_LINEAR_APER_SIZE;
        }
    }
    if (s->linear_aper_sz > 256 * MiB) {
        error_setg(errp, "x-linear-aper-size is too large (maximum 256 MiB)");
        return;
    }
    if (s->linear_aper_sz < 16 * MiB) {
        error_setg(errp, "x-linear-aper-size is too small (minimum 16 MiB)");
        return;
    }
    memory_region_init(&s->linear_aper, OBJECT(dev), "ati-linear-aperture0",
                       s->linear_aper_sz);
    memory_region_add_subregion(&s->linear_aper, 0, &vga->vram);
    if (ati_is_rage128(s)) {
        ati_r128_init_apertures(s);
    } else {
        ati_r100_init_apertures(s);
    }

    pci_register_bar(dev, 0, PCI_BASE_ADDRESS_MEM_PREFETCH, &s->linear_aper);
    pci_register_bar(dev, 1, PCI_BASE_ADDRESS_SPACE_IO, &s->io);
    pci_register_bar(dev, 2, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->mm);

    /* most interrupts are not yet emulated but MacOS needs at least VBlank */
    dev->config[PCI_INTERRUPT_PIN] = 1;
    timer_init_ns(&s->vblank_timer, QEMU_CLOCK_VIRTUAL, ati_crtc_int_timer, s);

    if (ati_is_rage128(s)) {
        /*
         * RRG-G04100-C pp. 4-2 to 4-8: 66 MHz and fast back-to-back capable,
         * address stepping, palette snooping and fast back-to-back as
         * options, MIN_GNT 8.  No SERR# and no parity error response.
         */
        pci_init_pci22_config(dev, PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                              PCI_COMMAND_MASTER | PCI_COMMAND_VGA_PALETTE |
                              PCI_COMMAND_FAST_BACK, 0xff);
        pci_set_word(dev->config + PCI_COMMAND, PCI_COMMAND_WAIT);
        pci_set_word(dev->config + PCI_STATUS, PCI_STATUS_66MHZ |
                     PCI_STATUS_FAST_BACK | PCI_STATUS_DEVSEL_MEDIUM);
        dev->config[PCI_MIN_GNT] = 8;
        /*
         * The power management block at 5Ch ends the capability list: D1 but
         * no D2, no PME#, and only POWER_STATE writable (p. 4-8); PMI 1.0 on
         * the GL (PMI_PMC_REG, p. 3-44) and 1.1 on the Pro (RRG-G04500-C
         * p. 3-189).
         */
        if (pci_pm_init(dev, 0x5c, errp) < 0) {
            return;
        }
        pci_set_word(dev->config + 0x5c + PCI_PM_PMC,
                     PCI_PM_CAP_D1 | (ati_is_rage128_gl(s) ? 1 : 2));
        pci_set_word(dev->wmask + 0x5c + PCI_PM_CTRL, PCI_PM_CTRL_STATE_MASK);
    }

    /*
     * Optional PCI AGP capability, at the Rage 128's real offset 0x50.  Two
     * guests key on it: Linux sba_iommu scans every PCI device for an AGP
     * capability and, finding one, reserves half its IOVA space as the AGP GART
     * (and writes the handshake cookie hp-agp looks for); and the r128 DRM will
     * negotiate AGP mode against it.  Off by default -- on the zx1 machine the
     * Rage 128 reaches memory through the SBA in PCI-GART mode, which needs no
     * AGP capability; the ia64 machines set this when their agp option is on.
     * The GL is AGP 1.0 with 1x and 2x (RRG-G04100-C p.4-8, 4-22), the Pro
     * AGP 2.0 with 4x and a read-only SBA_EN (RRG-G04500-C CAPABILITIES_ID,
     * AGP_STATUS, AGP_COMMAND); both have sideband and 32 requests.
     */
    if (s->dev_id == PCI_DEVICE_ID_ATI_RADEON_QY) {
        /*
         * The rx2600's RV100 (run 4, iLO MP card): fast back-to-back capable,
         * medium DEVSEL, MIN_GNT 8, and power management at 50h (PMC 0602h:
         * PM 1.1 with D1 and D2) as the only capability in the list.  Its AGP
         * registers at 58h-63h (ID 2, version 2.0) stay outside the list, as
         * on that PCI card.
         */
        static const uint8_t agp_block[12] = {
            0x02, 0x50, 0x20, 0x00, 0x00, 0x02, 0x00, 0x2f,
            0x00, 0x02, 0x00, 0x00,
        };

        /*
         * Its command register read 0187h, its latency timer what the
         * firmware wrote, and 40h-FFh 0 but for the registers below (EFI
         * capture of 2026-10-10).
         */
        pci_init_pci22_config(dev, PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                              PCI_COMMAND_MASTER | PCI_COMMAND_VGA_PALETTE |
                              PCI_COMMAND_SERR, 0xff);
        pci_set_word(dev->config + PCI_COMMAND, PCI_COMMAND_WAIT);
        pci_set_word(dev->config + PCI_STATUS,
                     PCI_STATUS_FAST_BACK | PCI_STATUS_DEVSEL_MEDIUM);
        dev->config[PCI_MIN_GNT] = 8;
        if (pci_pm_init(dev, 0x50, errp) < 0) {
            return;
        }
        pci_set_word(dev->config + 0x50 + PCI_PM_PMC,
                     PCI_PM_CAP_D2 | PCI_PM_CAP_D1 | 2);
        pci_set_word(dev->wmask + 0x50 + PCI_PM_CTRL, PCI_PM_CTRL_STATE_MASK);
        memcpy(dev->config + 0x58, agp_block, sizeof(agp_block));
        /*
         * As in an AGP capability, only the command register is writable, but
         * AGP_ENABLE (bit 8) is not: the MP card sits on PCI.  XFree86 4.3
         * sets it and reads it back to tell AGP from PCI, and logged "PCI
         * card detected" on the rx2600 (run 4, video-XFree86.0.log).
         */
        pci_set_long(dev->wmask + 0x60,
                     PCI_AGP_COMMAND_RQ_MASK | PCI_AGP_COMMAND_SBA |
                     PCI_AGP_COMMAND_RATE4 | PCI_AGP_COMMAND_RATE2 |
                     PCI_AGP_COMMAND_RATE1);
    }

    /* The GL strapped for PCI has no AGP port (RRG-G04100-C DEVICE_ID). */
    if (s->agp && ati_is_rage128(s) &&
        s->dev_id != PCI_DEVICE_ID_ATI_RAGE128_RE) {
        bool gl = s->dev_id == PCI_DEVICE_ID_ATI_RAGE128_RF;
        int agp = pci_add_capability(dev, PCI_CAP_ID_AGP, 0x50,
                                     PCI_AGP_SIZEOF, errp);

        if (agp < 0) {
            return;
        }
        dev->config[agp + PCI_AGP_VERSION] = gl ? 0x10 : 0x20;
        pci_set_long(dev->config + agp + PCI_AGP_STATUS,
                     (0x1fu << 24) | PCI_AGP_STATUS_SBA |
                     (gl ? 0 : PCI_AGP_STATUS_RATE4) |
                     PCI_AGP_STATUS_RATE2 | PCI_AGP_STATUS_RATE1);
        pci_set_long(dev->config + agp + PCI_AGP_COMMAND, PCI_AGP_COMMAND_SBA);
        pci_set_long(dev->wmask + agp + PCI_AGP_COMMAND,
                     PCI_AGP_COMMAND_RQ_MASK | PCI_AGP_COMMAND_AGP |
                     PCI_AGP_COMMAND_RATE2 | PCI_AGP_COMMAND_RATE1 |
                     (gl ? PCI_AGP_COMMAND_SBA : PCI_AGP_COMMAND_RATE4));
    }
}

/*
 * ADAPTER_ID_W, the write port of the subsystem IDs (RRG-G04100-C p. 4-8).
 * The RV100 also reads them there (EFI capture of 2026-10-10).
 */
#define ATI_ADAPTER_ID_W    0x4c

static void ati_vga_config_write(PCIDevice *dev, uint32_t addr, uint32_t val,
                                 int len)
{
    ATIVGAState *s = ATI_VGA(dev);

    pci_default_write_config(dev, addr, val, len);
    for (int i = 0; i < len; i++, val >>= 8) {
        unsigned byte = addr + i - ATI_ADAPTER_ID_W;

        if (byte < 4) {
            dev->config[PCI_SUBSYSTEM_VENDOR_ID + byte] = val;
            if (!ati_is_rage128(s)) {
                dev->config[ATI_ADAPTER_ID_W + byte] = val;
            }
        }
    }
}

static void ati_vga_reset_hold(Object *obj, ResetType type)
{
    ATIVGAState *s = ATI_VGA(obj);

    timer_del(&s->vblank_timer);
    ati_raster_init(&s->raster);
    s->crtc_int_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    /*
     * Every register goes back to its power-up value.  That includes
     * CRTC_GEN_CNTL, whose enables were surviving a reset and kept the last
     * frame on screen until the BIOS re-initialised the card; a reset turns
     * the display off until then, as it does on the real part.
     */
    memset(&s->regs, 0, sizeof(s->regs));
    memset(s->palette2, 0, sizeof(s->palette2));
    memset(&s->r128, 0, sizeof(s->r128));
    memset(&s->r128_3d, 0, sizeof(s->r128_3d));
    ati_ovl_reset(s);
    ati_vga_update_irq(s);
    /*
     * CRTC2_CUR_EN is gone with the registers, so the sprite the console
     * still shows for the host-side cursor must go too; a guest-rendered
     * cursor lives in VRAM and needs nothing here.
     */
    if (!s->cursor_guest_mode && s->vga.con != NULL) {
        qemu_console_set_mouse(s->vga.con, 0, 0, false);
    }
    if (!ati_is_rage128(s)) {
        /* Nothing drives the DDC lines out of reset: the pull-ups hold them. */
        s->regs.gpio_vga_ddc = 0x300;
        s->regs.gpio_dvi_ddc = 0x300;
        s->regs.gpio_crt2_ddc = 0x300;
        /* As the BIOS's POST leaves it. */
        s->regs.config_memsize = s->vga.vram_size;
        /*
         * The POST records the displays it found in BIOS_4_SCRATCH: a colour
         * CRT on the primary DAC is CRT1_ATTACHED_COLOR (Linux radeon_reg.h),
         * the value ati2mtag also writes there after its own CRT detection.
         * The DAC comparator always sees a monitor here.  HP-UX's XFree86
         * radeon driver takes its display type from this register alone.
         */
        s->regs.bios_scratch[4] = 2;
        ati_r100_3d_reset(s);
        ati_surfaces_update(s);
    }
    ati_r128_config_update(s);

    s->regs.clock_cntl_index = 0;
    memset(s->regs.pll_regs, 0, sizeof(s->regs.pll_regs));
    s->pll_written = 0;
    if (ati_is_rage128(s)) {
        /*
         * The PLL file as the card's BIOS leaves it after POST, since no BIOS
         * POSTs it here.  RRG-G04500-C powers PPLL_CNTL, XPLL_CNTL, MPLL_CNTL
         * and XDLL_CNTL up in reset and asleep; the Rage 128 GL BIOS
         * (113-53008) clears both bits and selects the PLLs as clock sources.
         * ati2mpaa of build 2462 gives up in HwInitialize (RVA 7b20) while
         * PPLL_CNTL or XPLL_CNTL still has one of them set.
         *
         * The dividers follow the clocks of the BIOS PLL block, from a
         * 29.50 MHz crystal: XPLL and MPLL at 2 * 29.50 * 240 / 59 = 240 MHz
         * with XCLK and MCLK at half of that, and the two VGA dot clocks
         * (25.18 and 28.32 MHz) at 29.50 * N / 65 / 8 in PPLL_DIV_0 and _1.
         */
        s->regs.pll_regs[0x01] = 0x000000f7;    /* CLK_PIN_CNTL */
        s->regs.pll_regs[0x02] = 0x0000cc00;    /* PPLL_CNTL */
        s->regs.pll_regs[0x03] = 65;            /* PPLL_REF_DIV */
        s->regs.pll_regs[0x04] = (3 << 16) | 444;   /* PPLL_DIV_0 */
        s->regs.pll_regs[0x05] = (3 << 16) | 499;   /* PPLL_DIV_1 */
        s->regs.pll_regs[0x08] = 0x00000003;    /* VCLK_ECP_CNTL: PPLLCLK */
        s->regs.pll_regs[0x0a] = (240 << 16) | (240 << 8) | 59;
        s->regs.pll_regs[0x0b] = 0x0000cc00;    /* XPLL_CNTL */
        s->regs.pll_regs[0x0c] = 0x000c000c;    /* XDLL_CNTL: 110-150 MHz */
        s->regs.pll_regs[0x0d] = 0x00000012;    /* XCLK_CNTL */
        s->regs.pll_regs[0x0e] = 0x0000cc00;    /* MPLL_CNTL */
        s->regs.pll_regs[0x0f] = 0x00000002;    /* MCLK_CNTL */
        /* AGP_PLL_CNTL, FCP_CNTL and PLL_TEST_CNTL at their defaults. */
        s->regs.pll_regs[0x10] = 0x7a770000;
        s->regs.pll_regs[0x12] = 0x00000404;
        s->regs.pll_regs[ATI_PLL_TEST_CNTL] = 0x00000200;
    } else {
        /*
         * The RV100 as its BIOS leaves it after POST, since no BIOS POSTs it
         * here: the pixel PLL's reference divider from the BIOS PLL block
         * (60, as XFree86 4.3 printed it on the rx2600), the display clock
         * from the pixel PLL (VCLK_ECP_CNTL), and the engine and memory
         * clocks at the BIOS table's 166 MHz from 27.00 MHz: reference
         * divider 27 and feedback 166 for both in M_SPLL_REF_FB_DIV, post /2
         * in SCLK_CNTL and MCLK_CNTL.  Linux reads 2 * fb * ref / M / post
         * (radeon_clocks.c radeon_legacy_get_engine_clock), radeonfb
         * fb * ref / M (radeon_base.c radeon_probe_pll_params); post /2 makes
         * both 166 MHz.  The other indices read 0: PLLs running, not in
         * reset or asleep.  Provisional, the MP card's values were not read.
         */
        s->regs.pll_regs[0x03] = 60;            /* PPLL_REF_DIV */
        s->regs.pll_regs[0x08] = 0x00000003;    /* VCLK_ECP_CNTL: PPLLCLK */
        s->regs.pll_regs[0x0a] = (166u << 16) | (166u << 8) | 27;
        s->regs.pll_regs[0x0d] = 2;             /* SCLK_CNTL */
        s->regs.pll_regs[0x12] = 2;             /* MCLK_CNTL */
    }
    memset(s->regs.init_aux, 0, sizeof(s->regs.init_aux));
    s->regs.init_aux[ati_init_aux_slot(0x0034)] = 0x0000001f; /* BUS_CNTL1 */
    if (ati_is_rage128(s)) {
        bool gl = ati_is_rage128_gl(s);
        /* The defaults of RRG-G04100-C (GL) and RRG-G04500-C (Pro). */
        const struct {
            uint16_t reg;
            uint32_t val;
        } defaults[] = {
            { 0x0030, 0x880f4f41 },                     /* BUS_CNTL */
            { 0x0130, 0x0000207f },                     /* HOST_PATH_CNTL */
            { 0x0140, gl ? 0x08000000 : 0x08000300 },   /* MEM_CNTL */
            { 0x0144, 0x0000d67f },                     /* EXT_MEM_CNTL */
            { 0x0154, gl ? 0 : 0x3fffffff },          /* MEM_INIT_LAT_TIMER */
            { 0x0158, 0x00300000 },                   /* MEM_SDRAM_MODE_REG */
            { 0x0168, gl ? 0 : 0x00010000 },          /* PAD_CTLR_STRENGTH */
            { 0x016c, gl ? 0 : 0x08180616 },            /* PAD_CTLR_UPDATE */
            { 0x0174, gl ? 0x00f00000 : 0x00700000 },   /* AGP_CNTL */
            { 0x017c, 0x00000001 },                     /* PCI_GART_PAGE */
            { 0x0b00, gl ? 0x00000153 : 0x00000131 },   /* SURFACE_DELAY */
        };

        for (int i = 0; i < ARRAY_SIZE(defaults); i++) {
            s->regs.init_aux[ati_init_aux_slot(defaults[i].reg)] =
                defaults[i].val;
        }
        /*
         * MEM_ADDR_CONFIG after POST: a 128-bit bus with the row, column and
         * bank layout that the GL BIOS (113-53008) selects for this memory
         * size.  While the PLLs run, ati2mpaa keeps the BIOS's layout and
         * gives up on one that is not in its table (build 2600, RVA 7e42).
         */
        s->regs.init_aux[ati_init_aux_slot(0x0148)] =
            s->vga.vram_size_mb < 32 ? 0x00020102 : 0x0003012c;
        s->regs.crtc_gen_cntl = 0x04000000;     /* CRTC_DISP_REQ_EN_B */
        s->regs.crtc_ext_cntl = 0x00200000;     /* DFIFO_EXTSENSE */
        s->regs.dac_cntl = gl ? 0xff000000 : 0xff00000a;
    } else {
        s->regs.init_aux[ati_init_aux_slot(0x0030)] = 0x880f0f41; /* BUS_CNTL */
        /* MEM_CNTL: MEM_LATENCY = 3, MEM_REFRESH_DIS set out of reset. */
        s->regs.init_aux[ati_init_aux_slot(0x0140)] = 0x08000300;
        /*
         * MC_FB_LOCATION after POST: VRAM from card address 0, where
         * XFree86 4.3's 2D offsets count from (radeonfb's resume path,
         * radeon_base.c, also puts it at 0).  Provisional.
         */
        s->regs.init_aux[ati_init_aux_slot(0x0148)] =
            (s->vga.vram_size - 1) & 0xffff0000;
    }

    /* 2D setup engine (caption-gradient colour interpolator). */
    s->regs.scale_3d_cntl = 0;
    s->regs.tex_cntl = 0;
    s->regs.setup_cntl = 0;
    s->regs.su_gouraud_armed = false;
    s->regs.su_gouraud_rect_valid = false;
    memset(s->regs.su_color_dx, 0, sizeof(s->regs.su_color_dx));
    memset(s->regs.su_color_dy, 0, sizeof(s->regs.su_color_dy));
    memset(s->regs.su_color_val, 0, sizeof(s->regs.su_color_val));
    memset(s->regs.su_alpha, 0, sizeof(s->regs.su_alpha));

    /* reset vga */
    vga_common_reset(&s->vga);
    s->mode = VGA_MODE;
    s->vga_held = false;

    s->host_data.active = false;
    s->host_data.next = 0;
    s->host_data.row = 0;
    s->host_data.col = 0;
}

/* After the PCI core, which clears the register (RRG-G04100-C 4-7). */
static void ati_vga_reset_exit(Object *obj, ResetType type)
{
    if (ati_is_rage128(ATI_VGA(obj))) {
        PCI_DEVICE(obj)->config[PCI_INTERRUPT_LINE] = 0xff;
    }
}

static void ati_vga_exit(PCIDevice *dev)
{
    ATIVGAState *s = ATI_VGA(dev);

    timer_del(&s->vblank_timer);
    qemu_graphic_console_close(s->vga.con);
}

static const Property ati_vga_properties[] = {
    DEFINE_PROP_UINT32("vgamem_mb", ATIVGAState, vga.vram_size_mb, 16),
    DEFINE_PROP_STRING("model", ATIVGAState, model),
    DEFINE_PROP_UINT16("x-device-id", ATIVGAState, dev_id,
                       PCI_DEVICE_ID_ATI_RAGE128_PF),
    DEFINE_PROP_BOOL("guest_hwcursor", ATIVGAState, cursor_guest_mode, false),
    DEFINE_PROP_BOOL("agp", ATIVGAState, agp, false),
    /* Radeon: the monitor's DDC on GPIO_VGA_DDC instead of GPIO_DVI_DDC. */
    DEFINE_PROP_BOOL("ddc-vga", ATIVGAState, ddc_vga, false),
    /* Radeon: the 3D engine draws; off keeps its registers but drops draws. */
    DEFINE_PROP_BOOL("x-r100-3d", ATIVGAState, r100_3d, true),
    /*
     * The CRTC, the 2D engine, the surfaces and the 3D engine use the tiled
     * layouts the guest selects; off keeps every Radeon buffer linear.
     */
    DEFINE_PROP_BOOL("x-tiling", ATIVGAState, r100_tiling, true),
    /* this is a debug option, prefer PROP_UINT over PROP_BIT for simplicity */
    DEFINE_PROP_UINT8("x-pixman", ATIVGAState, use_pixman, DEFAULT_X_PIXMAN),
    DEFINE_PROP_UINT64("x-linear-aper-size", ATIVGAState, linear_aper_sz, 0),
    DEFINE_EDID_PROPERTIES(ATIVGAState, i2cddc.edid_info),
};

static void ati_vga_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    ati_aux_index_init();
    rc->phases.hold = ati_vga_reset_hold;
    rc->phases.exit = ati_vga_reset_exit;
    device_class_set_props(dc, ati_vga_properties);
    dc->vmsd = &vmstate_ati_vga;
    dc->hotpluggable = false;
    set_bit(DEVICE_CATEGORY_DISPLAY, dc->categories);

    k->class_id = PCI_CLASS_DISPLAY_VGA;
    k->vendor_id = PCI_VENDOR_ID_ATI;
    k->device_id = PCI_DEVICE_ID_ATI_RAGE128_PF;
    k->romfile = "vgabios-ati.bin";
    k->realize = ati_vga_realize;
    k->exit = ati_vga_exit;
    k->config_write = ati_vga_config_write;
}

static void ati_vga_init(Object *o)
{
    ATIVGAState *s = ATI_VGA(o);

    object_initialize_child(o, "edid", &s->i2cddc, TYPE_I2CDDC);
    object_property_set_description(o, "x-pixman", "Use pixman for: "
                                    "1: fill, 2: blit");
}

static const TypeInfo ati_vga_info = {
    .name = TYPE_ATI_VGA,
    .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(ATIVGAState),
    .class_init = ati_vga_class_init,
    .instance_init = ati_vga_init,
    .interfaces = (const InterfaceInfo[]) {
          { INTERFACE_CONVENTIONAL_PCI_DEVICE },
          { },
    },
};

static void ati_vga_register_types(void)
{
    type_register_static(&ati_vga_info);
}

type_init(ati_vga_register_types)
