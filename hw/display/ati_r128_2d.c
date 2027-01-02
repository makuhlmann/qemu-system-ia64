/*
 * QEMU ATI RAGE 128 2D engine: the general pixel path
 *
 * ati_2d.c draws the operations that GDI drivers send most, a whole
 * rectangle at a time.  This file has the rest of the RAGE 128 datapath, one
 * pixel at a time: the write mask, the destination colour compare and the
 * flip, every brush type, the source scissor, surfaces in AGP memory,
 * Bresenham lines and trapezoids (RAGE 128 VR/GL Register Reference Manual
 * RRG-G04100-C chapter 7, "RRG" below; RAGE 128 Software Development Manual,
 * "SDK").
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "ati_int.h"
#include "ati_regs.h"

/* The card's address space: 32 MB of frame buffer, then 32 MB of AGP image. */
#define R128_CARD_SPACE         (2 * (int64_t)R128_AGP_OFFSET)

/* Bresenham terms are 20-bit signed (RRG DST_BRES_ERR). */
#define R128_BRES(v)            sextract32(v, 0, 20)

typedef struct R128Pipe {
    ATIVGAState *s;
    unsigned bypp;
    uint8_t rop;
    bool pattern;               /* the operation reads or masks by the brush */
    bool source;                /* ... and the source */
    uint32_t write_mask;
    unsigned cmp_src;
    unsigned cmp_dst;
    int sc_left, sc_top, sc_right, sc_bottom;
    bool aux_sc;                /* auxiliary scissors are on */
    uint32_t dst_offset;
    int dst_stride;
    unsigned brush;
    unsigned brush_x, brush_y;
    bool brush_msb;
    int line_pos;               /* position along a line's pattern, or -1 */
    bool brush_source;          /* the source data is the brush colour */
    uint8_t *agp_row;
} R128Pipe;

static unsigned r128_bypp(const ATIVGAState *s)
{
    switch (s->regs.dp_datatype & DP_DST_DATATYPE) {
    case 2:
    case 7:     /* RGB332, Y8, RGB8: of the 3D engine */
    case 8:
    case 9:
        return 1;
    case 3:
    case 4:
    case 11:    /* VYUY, YVYU, aRGB4444, the same */
    case 12:
    case 15:
        return 2;
    case 5:
        return 3;
    case 6:
    case 14:    /* aYUV444 */
        return 4;
    default:
        return 0;
    }
}

static uint32_t r128_pixel_mask(unsigned bypp)
{
    return bypp == 4 ? UINT32_MAX : (1u << (bypp * 8)) - 1;
}

/*
 * The pitch counts 8 pixels, but 8 bytes at 24 bpp, where drivers put the
 * three bytes into the pitch (xf86-video-r128 r128_accel.c, R128EngineInit).
 */
static int r128_stride(unsigned pitch, unsigned bypp)
{
    return pitch * 8 * (bypp == 3 ? 1 : bypp);
}

static uint32_t r128_ldpix(const uint8_t *p, unsigned bypp)
{
    switch (bypp) {
    case 1:
        return p[0];
    case 2:
        return lduw_le_p(p);
    case 3:
        return p[0] | p[1] << 8 | p[2] << 16;
    default:
        return ldl_le_p(p);
    }
}

static void r128_stpix(uint8_t *p, unsigned bypp, uint32_t v)
{
    switch (bypp) {
    case 1:
        p[0] = v;
        break;
    case 2:
        stw_le_p(p, v);
        break;
    case 3:
        p[0] = v;
        p[1] = v >> 8;
        p[2] = v >> 16;
        break;
    default:
        stl_le_p(p, v);
        break;
    }
}

/*
 * The compare functions that apply.  CLR_CMP_SRC (bits 25:24) selects the
 * destination compare, the source compare or both; with both, a pixel is
 * drawn when both decisions agree to (SDK Table F-25).
 */
unsigned ati_r128_cmp_src_fn(const ATIVGAState *s)
{
    unsigned sel = extract32(s->regs.clr_cmp_cntl, 24, 2);

    return sel == 1 || sel == 2 ? s->regs.clr_cmp_cntl & 7 : 0;
}

/*
 * The comparator sees the source pixel and decides if the combined pixel is
 * written (SDK p. 4-7), whatever the raster operation is.
 */
static bool r128_cmp_takes_source(const ATIVGAState *s)
{
    return ati_r128_cmp_src_fn(s) && (s->regs.dp_mix & DP_SRC_SOURCE);
}

static unsigned r128_cmp_dst_fn(const ATIVGAState *s)
{
    unsigned sel = extract32(s->regs.clr_cmp_cntl, 24, 2);

    return sel == 0 || sel == 2 ? extract32(s->regs.clr_cmp_cntl, 8, 3) : 0;
}

/* The enable and mode bits of AUX_SC_CNTL for auxiliary scissors 1 to 3. */
#define R128_AUX_SC_ENB         0x15
#define R128_AUX_SC_SUBTRACT    0x2a

/*
 * The auxiliary scissors inside the main one.  The RRG combines additive ones
 * "with other destination scissors with OR" (AUX_SC_CNTL).  That is the OR
 * among them: Linux leaves the main scissor open and gives each clip
 * rectangle of a window an additive one (r128_state.c, r128_emit_clip_rects).
 */
static bool r128_aux_visible(const ATIVGAState *s, int x, int y)
{
    uint32_t cntl = s->r128.aux_sc[0];
    bool add = false, added = false;
    unsigned i;

    for (i = 0; i < 3; i++) {
        const uint32_t *r = &s->r128.aux_sc[1 + i * 4];
        bool inside;

        if (!(cntl & BIT(i * 2))) {
            continue;
        }
        inside = x >= ati_r128_sc_left(s, r[0]) &&
                 x <= ati_r128_sc_right(s, r[1]) &&
                 y >= ati_sext14(r[2]) && y <= ati_sext14(r[3]);
        if (cntl & BIT(i * 2 + 1)) {
            if (inside) {
                return false;
            }
        } else {
            add = true;
            added |= inside;
        }
    }
    return !add || added;
}

/*
 * Whether the operation in the registers needs this file.  The brush types 0,
 * 1 and solid, and a source compare that hides pixels, are ati_2d.c's.
 */
bool ati_r128_2d_general(const ATIVGAState *s, bool host_data)
{
    unsigned bypp = r128_bypp(s);
    unsigned brush = extract32(s->regs.dp_datatype, 8, 4);
    uint8_t rop = (s->regs.dp_mix & GMC_ROP3_MASK) >> 16;
    uint32_t dt = s->regs.dp_datatype & DP_SRC_DATATYPE;

    if (!bypp) {
        return false;
    }
    if (~s->regs.dp_write_mask & r128_pixel_mask(bypp)) {
        return true;
    }
    if (s->r128.aux_sc[0] & R128_AUX_SC_ENB) {
        return true;
    }
    if (r128_cmp_dst_fn(s) || ati_r128_cmp_src_fn(s) == 7) {
        return true;
    }
    if (r128_cmp_takes_source(s) && !ati_rop3_uses_src(rop)) {
        return true;
    }
    if (ati_rop3_uses_pattern(rop) ? brush >= 2 && brush <= 12 :
                                     ati_brush_masks(brush)) {
        return true;
    }
    if (s->regs.dst_offset & R128_AGP_OFFSET) {
        return true;
    }
    if (host_data) {
        /* A leave-alone source bit masks the pixel for every operation. */
        return dt == SRC_MONO_FRGD && !ati_rop3_uses_src(rop);
    }
    if (ati_rop3_uses_src(rop)) {
        int right = ati_sext14(s->regs.src_x);
        int bottom = ati_sext14(s->regs.src_y);

        if (s->regs.src_offset & R128_AGP_OFFSET) {
            return true;
        }
        if (s->regs.dp_cntl & DST_X_LEFT_TO_RIGHT) {
            right += (int)s->regs.dst_width - 1;
        }
        if (s->regs.dp_cntl & DST_Y_TOP_TO_BOTTOM) {
            bottom += (int)s->regs.dst_height - 1;
        }
        return right > ati_r128_sc_right(s, s->regs.src_sc_right) ||
               bottom > ati_sext14(s->regs.src_sc_bottom);
    }
    return false;
}

/* The bus address of a card address in the AGP half of card space. */
static bool r128_agp_bus(ATIVGAState *s, uint32_t vm, dma_addr_t *bus)
{
    uint32_t gart = ati_r128_gart(s);
    uint32_t agp_base = ati_init_aux(s, 0x0170);        /* AGP_BASE */
    uint32_t off = vm - R128_AGP_OFFSET;
    uint32_t ent;

    if (gart) {
        if (pci_dma_read(&s->dev, gart + ((off >> 12) & 0x1fff) * 4, &ent,
                         sizeof(ent)) != MEMTX_OK) {
            return false;
        }
        *bus = (le32_to_cpu(ent) & ~0xfffu) | (off & 0xfff);
        return true;
    }
    *bus = (dma_addr_t)agp_base + off;
    return agp_base != 0;
}

/* Copy between buf and the card's address space; false outside of it. */
bool ati_r128_vm_rw(ATIVGAState *s, int64_t vm, void *buf, uint32_t len,
                    bool write)
{
    uint8_t *p = buf;

    if (vm < 0 || vm + len > R128_CARD_SPACE) {
        return false;
    }
    if (vm < R128_AGP_OFFSET) {
        if (vm + len > s->vga.vram_size) {
            return false;
        }
        if (write) {
            memcpy(s->vga.vram_ptr + vm, p, len);
            memory_region_set_dirty(&s->vga.vram, vm, len);
        } else {
            memcpy(p, s->vga.vram_ptr + vm, len);
        }
        return true;
    }
    while (len) {
        uint32_t n = MIN(len, 0x1000 - (vm & 0xfff));
        dma_addr_t bus;

        if (!r128_agp_bus(s, vm, &bus) ||
            (write ? pci_dma_write(&s->dev, bus, p, n) :
                     pci_dma_read(&s->dev, bus, p, n)) != MEMTX_OK) {
            return false;
        }
        p += n;
        vm += n;
        len -= n;
    }
    return true;
}

/* As above, but what cannot be read is zero, for a source that overhangs. */
void ati_r128_vm_read_row(ATIVGAState *s, int64_t vm, uint8_t *buf,
                          uint32_t len)
{
    int64_t end = vm < R128_AGP_OFFSET ? s->vga.vram_size : R128_CARD_SPACE;
    uint32_t n = vm < end ? MIN(len, end - vm) : 0;

    if (!ati_r128_vm_rw(s, vm, buf, n, false)) {
        n = 0;
    }
    memset(buf + n, 0, len - n);
}

static bool r128_pipe_init(ATIVGAState *s, R128Pipe *p)
{
    unsigned bypp = r128_bypp(s);

    if (!bypp || !s->regs.dst_pitch) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "ati-vga: 2D draw with datatype %x, pitch %u\n",
                      s->regs.dp_datatype & DP_DST_DATATYPE,
                      s->regs.dst_pitch);
        return false;
    }
    *p = (R128Pipe) {
        .s = s,
        .bypp = bypp,
        .rop = (s->regs.dp_mix & GMC_ROP3_MASK) >> 16,
        .write_mask = s->regs.dp_write_mask & r128_pixel_mask(bypp),
        .cmp_src = ati_r128_cmp_src_fn(s),
        .cmp_dst = r128_cmp_dst_fn(s),
        .sc_left = ati_r128_sc_left(s, s->regs.sc_left),
        .sc_top = ati_sext14(s->regs.sc_top),
        .sc_right = ati_r128_sc_right(s, s->regs.sc_right),
        .sc_bottom = ati_sext14(s->regs.sc_bottom),
        .aux_sc = s->r128.aux_sc[0] & R128_AUX_SC_ENB,
        .dst_offset = s->regs.dst_offset,
        .dst_stride = r128_stride(s->regs.dst_pitch, bypp),
        .brush = extract32(s->regs.dp_datatype, 8, 4),
        .brush_x = extract32(s->regs.brush_y_x, 0, 5),
        .brush_y = extract32(s->regs.brush_y_x, 8, 5),
        .brush_msb = !(s->regs.dp_datatype & DP_BYTE_PIX_ORDER),
        .line_pos = -1,
    };
    p->pattern = ati_rop3_uses_pattern(p->rop) || ati_brush_masks(p->brush);
    p->source = ati_rop3_uses_src(p->rop);
    return true;
}

/*
 * The brush pixel for (x, y); false where a leave-alone brush keeps the
 * destination.  DP_BRUSH_DATATYPE gives the types and BRUSH_DATA0-63 the
 * place of their bits and pixels; the pixels of a colour brush are not packed
 * at 24 bpp (RRG BRUSH_DATA).  A pattern of one row or column runs along a
 * line whatever the line's direction (RRG BRUSH_X_START).
 */
static bool r128_brush(const R128Pipe *p, int x, int y, uint32_t *color)
{
    const ATIVGAState *s = p->s;
    unsigned px = x + p->brush_x, py = y + p->brush_y;
    unsigned n;

    *color = s->regs.dp_brush_frgd_clr;
    switch (p->brush) {
    case 0:             /* 8x8 mono */
    case 1:
    case 10:            /* 8x8 colour */
        n = (py & 7) * 8 + (px & 7);
        break;
    case 2:             /* 8x1 mono */
    case 3:
    case 11:            /* 8x1 colour */
        n = (p->line_pos >= 0 ? p->line_pos : px) & 7;
        break;
    case 4:             /* 1x8 mono */
    case 5:
    case 12:            /* 1x8 colour */
        n = (p->line_pos >= 0 ? p->line_pos : py) & 7;
        break;
    case 6:             /* 32x1 mono */
    case 7:
        n = (p->line_pos >= 0 ? p->line_pos : px) & 31;
        break;
    case 8:             /* 32x32 mono */
    case 9:
        n = (py & 31) * 32 + (px & 31);
        break;
    default:            /* solid */
        return true;
    }
    if (p->brush >= 10) {
        switch (p->bypp) {
        case 1:
            *color = ati_brush_dword(s, n / 4) >> (n % 4 * 8);
            break;
        case 2:
            *color = ati_brush_dword(s, n / 2) >> (n % 2 * 16);
            break;
        default:
            *color = ati_brush_dword(s, n);
            break;
        }
        return true;
    }
    if (p->brush_msb) {
        n ^= 7;
    }
    if (ati_brush_dword(s, n / 32) & BIT(n % 32)) {
        return true;
    }
    *color = s->regs.dp_brush_bkgd_clr;
    return !(p->brush & 1);
}

/*
 * n pixels to the right from (x, y).  src holds the source pixels, if the
 * raster operation reads them, and fg, when not NULL, a byte per pixel that is
 * 0 where a mono source leaves the destination alone.  Lines and trapezoids
 * have no source of their own: theirs is the brush colour (SDK 4.3.2 draws
 * solid lines with SRCCOPY).
 */
static void r128_span(R128Pipe *p, int x, int y, int n, const uint8_t *src,
                      const uint8_t *fg)
{
    ATIVGAState *s = p->s;
    unsigned bypp = p->bypp;
    uint32_t cmp_msk = s->regs.clr_cmp_msk & r128_pixel_mask(bypp);
    int skip = MAX(p->sc_left - x, 0);
    int64_t off;
    uint8_t *d;
    int i;

    if (y < p->sc_top || y > p->sc_bottom) {
        return;
    }
    n = MIN(n, p->sc_right - x + 1);
    if (n <= skip) {
        return;
    }
    off = (int64_t)p->dst_offset + (int64_t)y * p->dst_stride +
          (int64_t)(x + skip) * bypp;
    if (off >= 0 && off < R128_AGP_OFFSET) {
        if (off + (int64_t)(n - skip) * bypp > s->vga.vram_size) {
            return;
        }
        d = s->vga.vram_ptr + off;
        memory_region_set_dirty(&s->vga.vram, off, (n - skip) * bypp);
    } else {
        if (!p->agp_row) {
            p->agp_row = g_malloc(0x4000 * 4);
        }
        d = p->agp_row;
        if (!ati_r128_vm_rw(s, off, d, (n - skip) * bypp, false)) {
            return;
        }
    }
    for (i = skip; i < n; i++, d += bypp) {
        uint32_t pv = 0, sv = 0, dv, v;

        if ((fg && !fg[i]) ||
            (p->aux_sc && !r128_aux_visible(s, x + i, y))) {
            continue;
        }
        if ((p->pattern || p->brush_source) && !r128_brush(p, x + i, y, &pv)) {
            continue;
        }
        if (p->brush_source) {
            sv = pv;
        } else if (p->source) {
            sv = r128_ldpix(src + i * bypp, bypp);
        }
        dv = r128_ldpix(d, bypp);
        if (p->cmp_dst &&
            !ati_cmp_draws(p->cmp_dst,
                            !((dv ^ s->regs.clr_cmp_clr_dst) & cmp_msk))) {
            continue;
        }
        if (p->cmp_src && p->source) {
            bool equal = !((sv ^ s->regs.clr_cmp_clr_src) & cmp_msk);

            if (!ati_cmp_draws(p->cmp_src, equal)) {
                continue;
            }
            /* "destPixel = srcPixel XOR foregrndColor" (SDK Table F-25). */
            if (p->cmp_src == 7 && equal) {
                sv ^= s->regs.dp_src_frgd_clr;
            }
        }
        v = ati_rop3(p->rop, pv, sv, dv);
        r128_stpix(d, bypp, (v & p->write_mask) | (dv & ~p->write_mask));
    }
    if (off >= R128_AGP_OFFSET) {
        ati_r128_vm_rw(s, off, p->agp_row, (n - skip) * bypp, true);
    }
}

static void r128_pipe_end(R128Pipe *p)
{
    g_free(p->agp_row);
}

/* The rectangle in the registers, its source in card memory. */
void ati_r128_rect(ATIVGAState *s)
{
    R128Pipe p;
    int w = s->regs.dst_width, h = s->regs.dst_height;
    int x = ati_sext14(s->regs.dst_x), y = ati_sext14(s->regs.dst_y);
    int sx = ati_sext14(s->regs.src_x), sy = ati_sext14(s->regs.src_y);
    int src_stride, src_w, j;
    bool top_down = s->regs.dp_cntl & DST_Y_TOP_TO_BOTTOM;
    g_autofree uint8_t *src = NULL;

    if (!r128_pipe_init(s, &p)) {
        return;
    }
    if (!(s->regs.dp_cntl & DST_X_LEFT_TO_RIGHT)) {
        x -= w - 1;
        sx -= w - 1;
    }
    if (!top_down) {
        y -= h - 1;
        sy -= h - 1;
    }
    src_stride = r128_stride(s->regs.src_pitch, p.bypp);
    src_w = w;
    p.source |= r128_cmp_takes_source(s);
    if (p.source) {
        if (!src_stride) {
            qemu_log_mask(LOG_GUEST_ERROR, "Zero source pitch\n");
            return;
        }
        src_w = MIN(w, ati_r128_sc_right(s, s->regs.src_sc_right) - sx + 1);
        if (src_w <= 0) {
            return;
        }
        src = g_malloc((size_t)w * p.bypp);
        /*
         * The CCE's copies carry no direction, and its rows must not be
         * overwritten before they are read (ati_2d_do_blt() does the same).
         */
        if (s->regs.src_offset == s->regs.dst_offset &&
            s->regs.src_pitch == s->regs.dst_pitch) {
            top_down = y <= sy;
        }
    }
    for (j = 0; j < h; j++) {
        int row = top_down ? j : h - 1 - j;

        if (y + row < p.sc_top || y + row > p.sc_bottom) {
            continue;
        }
        if (p.source) {
            /* Only the part inside the scissor must be readable. */
            int first = MAX(p.sc_left - x, 0);
            int last = MIN(src_w, p.sc_right - x + 1);
            int64_t off = (int64_t)s->regs.src_offset +
                          (int64_t)(sy + row) * src_stride +
                          (int64_t)(sx + first) * p.bypp;

            if (sy + row > ati_sext14(s->regs.src_sc_bottom) ||
                first >= last ||
                !ati_r128_vm_rw(s, off, src + first * p.bypp,
                                (last - first) * p.bypp, false)) {
                continue;
            }
        }
        r128_span(&p, x, y + row, src_w, src, NULL);
    }
    r128_pipe_end(&p);
}

/*
 * Part of a line whose source, already in destination pixels, comes from the
 * host or from the 3D/scaler pipeline.
 */
void ati_r128_span(ATIVGAState *s, int x, int y, int n,
                        const uint8_t *src, const uint8_t *fg)
{
    R128Pipe p;

    if (r128_pipe_init(s, &p)) {
        p.source = true;
        r128_span(&p, x, y, n, src, fg);
        r128_pipe_end(&p);
    }
}

/* Whether scissors or a brush hide pixels inside of the main scissor. */
bool ati_r128_span_masked(const ATIVGAState *s)
{
    return (s->r128.aux_sc[0] & R128_AUX_SC_ENB) ||
           ati_brush_masks(extract32(s->regs.dp_datatype, 8, 4));
}

/* Clear fg for the pixels from (x, y) on that ati_r128_span() would skip. */
void ati_r128_span_visible(ATIVGAState *s, int x, int y, int n, uint8_t *fg)
{
    R128Pipe p;
    uint32_t color;
    int i;

    if (!r128_pipe_init(s, &p)) {
        return;
    }
    for (i = 0; i < n; i++) {
        if (x + i < p.sc_left || x + i > p.sc_right ||
            y < p.sc_top || y > p.sc_bottom ||
            (p.aux_sc && !r128_aux_visible(s, x + i, y)) ||
            (p.pattern && !r128_brush(&p, x + i, y, &color))) {
            fg[i] = 0;
        }
    }
    r128_pipe_end(&p);
}

/*
 * A line of len pixels (DST_BRES_LNTH), and one more with DST_LAST_PEL.  The
 * manuals do not say what the count holds, so this is what drivers write for
 * a line from end to end: SDK 4.3.2 the longer side + 1 and X.Org's r128
 * driver the number of pixels, both with the bit clear, and the Rage 128
 * driver of AIX 5L V5.1 the longer side with the bit set.  The error term
 * takes the increment after each pixel, and the decrement as well when it then
 * calls for a step on the minor axis.
 *
 * BRES_SIGN makes a zero error term positive only for X major lines that go
 * up and Y major lines that go left (RRG DP_CNTL).  BRUSH_X_START, where the
 * pattern starts, comes from BRUSH_X after a line, or runs on when POLY_LINE
 * is set.
 */
static void r128_line(ATIVGAState *s, int x, int y, unsigned len, int err,
                      int inc, int dec)
{
    R128Pipe p;
    uint32_t cntl = s->regs.dp_cntl;
    int dx = cntl & DST_X_LEFT_TO_RIGHT ? 1 : -1;
    int dy = cntl & DST_Y_TOP_TO_BOTTOM ? 1 : -1;
    bool y_major = cntl & DST_Y_MAJOR;
    bool zero_steps = !(cntl & DST_BRES_SIGN) ||
                      (y_major ? dx < 0 : dy < 0);
    unsigned start = extract32(s->regs.brush_y_x, 16, 5);
    unsigned n = cntl & DST_LAST_PEL ? len + 1 : len;
    unsigned i;

    ati_host_data_finish(s);
    if (!r128_pipe_init(s, &p)) {
        return;
    }
    p.brush_source = true;
    for (i = 0; i < n; i++) {
        bool step;

        p.line_pos = start + i;
        r128_span(&p, x, y, 1, NULL, NULL);
        err = R128_BRES(err + inc);
        step = err > 0 || (err == 0 && zero_steps);
        if (step) {
            err = R128_BRES(err + dec);
        }
        if (y_major) {
            y += dy;
            x += step ? dx : 0;
        } else {
            x += dx;
            y += step ? dy : 0;
        }
    }
    r128_pipe_end(&p);
    start = cntl & DST_POLYLINE_NONLAST ? start + len : s->regs.brush_y_x;
    s->regs.brush_y_x = deposit32(s->regs.brush_y_x, 16, 5, start);
}

/* A line between two points as the setup engine draws it, without the last. */
void ati_r128_line_to(ATIVGAState *s, uint32_t start_yx, uint32_t end_yx)
{
    int x0 = ati_sext14(start_yx), y0 = ati_sext14(start_yx >> 16);
    int x1 = ati_sext14(end_yx), y1 = ati_sext14(end_yx >> 16);
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int large = MAX(dx, dy), small = MIN(dx, dy);

    s->regs.dp_cntl &= ~(DST_X_LEFT_TO_RIGHT | DST_Y_TOP_TO_BOTTOM |
                         DST_Y_MAJOR | DST_LAST_PEL);
    s->regs.dp_cntl |= DST_BRES_SIGN |
                       (x1 >= x0 ? DST_X_LEFT_TO_RIGHT : 0) |
                       (y1 >= y0 ? DST_Y_TOP_TO_BOTTOM : 0) |
                       (dy > dx ? DST_Y_MAJOR : 0);
    r128_line(s, x0, y0, large, -large, 2 * small, -2 * large);
}

/*
 * Move a trapezoid edge to the next line, in sixteenths of a pixel.  Unlike a
 * line, an edge may step more than one pixel.
 */
static void r128_edge_step(int *x, bool right, bool sign, int *err, int inc,
                           int dec)
{
    int first = sign && right;      /* the smallest error term that steps */
    int n = 0;

    *err = R128_BRES(*err + inc);
    if (*err >= first) {
        n = dec < 0 ? (*err - first) / -dec + 1 : 1;
        *err = R128_BRES(*err + n * dec);
    }
    *x = sextract32(*x + (right ? n : -n) * 16, 0, 18);
}

/*
 * A trapezoid of height lines between the leading edge from DST_X and the
 * trailing edge from TRAIL_X, with 4 bits of sub-pixel position; a pixel
 * belongs to it when its centre does, a centre on the left edge included
 * ("to include pixels on the top/left", RRG BRES_SIGN).
 */
static void r128_trapezoid(ATIVGAState *s, unsigned height)
{
    R128Pipe p;
    uint32_t cntl = s->regs.dp_cntl;
    int lead = ati_sext14(s->regs.dst_x) * 16 + s->r128.dst_x_fract;
    int trail = sextract32(s->r128.trail_x, 0, 18);
    int lead_err = R128_BRES(s->r128.bres_err);
    int trail_err = R128_BRES(s->r128.trail_err);
    int y = ati_sext14(s->regs.dst_y);
    unsigned i;

    ati_host_data_finish(s);
    if (!r128_pipe_init(s, &p)) {
        return;
    }
    p.brush_source = true;
    for (i = 0; i < height; i++) {
        int left = cntl & DST_TRAP_FILL_LEFT_TO_RIGHT ? lead : trail;
        int right = cntl & DST_TRAP_FILL_LEFT_TO_RIGHT ? trail : lead;
        int x0 = (left + 7) >> 4, x1 = (right + 7) >> 4;

        if (x1 > x0) {
            r128_span(&p, x0, y, x1 - x0, NULL, NULL);
        }
        r128_edge_step(&lead, cntl & DST_X_LEFT_TO_RIGHT,
                       cntl & DST_BRES_SIGN, &lead_err,
                       R128_BRES(s->r128.bres_inc),
                       R128_BRES(s->r128.bres_dec));
        r128_edge_step(&trail, cntl & DST_TRAIL_X_LEFT_TO_RIGHT,
                       cntl & DST_BRES_SIGN, &trail_err,
                       R128_BRES(s->r128.trail_inc),
                       R128_BRES(s->r128.trail_dec));
        y += cntl & DST_Y_TOP_TO_BOTTOM ? 1 : -1;
    }
    r128_pipe_end(&p);
}

static void r128_draw_height_width(ATIVGAState *s, uint32_t width,
                                   uint32_t height)
{
    s->regs.dst_width = width & 0x3fff;
    s->regs.dst_height = height & 0x3fff;
    ati_2d_blt(s);
}

/* The 2D registers that only the RAGE 128 has (RRG chapter 7). */
bool ati_r128_2d_read(ATIVGAState *s, hwaddr addr, uint32_t *val)
{
    switch (addr) {
    case DST_X_SUB:
        *val = s->regs.dst_x << 4 | s->r128.dst_x_fract;
        break;
    case DST_Y_SUB:
        *val = s->regs.dst_y << 4 | s->r128.dst_y_fract;
        break;
    case TRAIL_BRES_ERR:
        *val = s->r128.trail_err;
        break;
    case TRAIL_BRES_INC:
        *val = s->r128.trail_inc;
        break;
    case TRAIL_BRES_DEC:
        *val = s->r128.trail_dec;
        break;
    case TRAIL_X:
        *val = s->r128.trail_x >> 4;
        break;
    case TRAIL_X_SUB:
        *val = s->r128.trail_x;
        break;
    case DST_BRES_ERR:
        *val = s->r128.bres_err;
        break;
    case DST_BRES_INC:
        *val = s->r128.bres_inc;
        break;
    case DST_BRES_DEC:
        *val = s->r128.bres_dec;
        break;
    case LEAD_BRES_LNTH_SUB:
    case DST_BRES_LNTH_SUB:
        *val = s->regs.dst_width << 4;
        break;
    case SCALE_3D_CNTL:
        *val = s->regs.scale_3d_cntl;
        break;
    case TEX_CNTL:
    case TEX_CNTL_C:
        *val = s->regs.tex_cntl;
        break;
    case SETUP_CNTL:
        *val = s->regs.setup_cntl;
        break;
    case AUX_SC_CNTL ... AUX3_SC_BOTTOM:
        *val = s->r128.aux_sc[(addr - AUX_SC_CNTL) / 4];
        break;
    default:
        return ati_r128_3d_read(s, addr, val);
    }
    return true;
}

bool ati_r128_2d_write(ATIVGAState *s, hwaddr addr, uint32_t data)
{
    const uint32_t dir = DST_X_LEFT_TO_RIGHT | DST_Y_TOP_TO_BOTTOM |
                         DST_Y_MAJOR;

    switch (addr) {
    /* A whole coordinate stands for the pixel's centre (RRG TRAIL_X_SUB). */
    case DST_X:
    case DST_Y_X:
    case DST_X_Y:
    case DST_WIDTH_X:
        s->r128.dst_x_fract = 8;
        return false;
    case DST_X_SUB:
        s->regs.dst_x = (data >> 4) & 0x3fff;
        s->r128.dst_x_fract = data & 0xf;
        break;
    case DST_Y_SUB:
        s->regs.dst_y = (data >> 4) & 0x3fff;
        s->r128.dst_y_fract = data & 0xf;
        break;
    case LEAD_BRES_ERR:
    case DST_BRES_ERR:
        s->r128.bres_err = data & 0xfffff;
        break;
    case TEX_CNTL:
    case TEX_CNTL_C:
        s->regs.tex_cntl = data;
        break;
    case LEAD_BRES_INC:
    case DST_BRES_INC:
        s->r128.bres_inc = data & 0xfffff;
        break;
    case LEAD_BRES_DEC:
    case DST_BRES_DEC:
        s->r128.bres_dec = data & 0xfffff;
        break;
    case TRAIL_BRES_ERR:
        s->r128.trail_err = data & 0xfffff;
        break;
    case TRAIL_BRES_INC:
        s->r128.trail_inc = data & 0xfffff;
        break;
    case TRAIL_BRES_DEC:
        s->r128.trail_dec = data & 0xfffff;
        break;
    case TRAIL_X:
        s->r128.trail_x = (data & 0x3fff) << 4 | 8;
        break;
    case TRAIL_X_SUB:
        s->r128.trail_x = data & 0x3ffff;
        break;
    case DST_BRES_LNTH_SUB:
        data >>= 4;
        /* fall through */
    case DST_BRES_LNTH:
        s->regs.dst_width = data & 0x3fff;
        r128_line(s, ati_sext14(s->regs.dst_x), ati_sext14(s->regs.dst_y),
                  s->regs.dst_width, R128_BRES(s->r128.bres_err),
                  R128_BRES(s->r128.bres_inc), R128_BRES(s->r128.bres_dec));
        break;
    case LEAD_BRES_LNTH_SUB:
        data >>= 4;
        /* fall through */
    case LEAD_BRES_LNTH:
        s->regs.dst_width = data & 0x3fff;
        r128_trapezoid(s, s->regs.dst_width);
        break;
    case DP_CNTL_XDIR_YDIR_YMAJOR:
        s->regs.dp_cntl &= ~dir;
        s->regs.dp_cntl |= (data & BIT(31) ? DST_X_LEFT_TO_RIGHT : 0) |
                           (data & BIT(15) ? DST_Y_TOP_TO_BOTTOM : 0) |
                           (data & BIT(2) ? DST_Y_MAJOR : 0);
        break;
    case DST_HEIGHT_WIDTH_8:
        r128_draw_height_width(s, extract32(data, 16, 8),
                               extract32(data, 24, 8));
        break;
    case DST_HEIGHT_WIDTH_BW:
        r128_draw_height_width(s, data, data >> 16);
        break;
    case DST_WIDTH_X_INCY:
        s->regs.dst_x = data & 0x3fff;
        s->r128.dst_x_fract = 8;
        r128_draw_height_width(s, data >> 16, s->regs.dst_height);
        s->regs.dst_y = (s->regs.dst_y + s->regs.dst_height) & 0x3fff;
        break;
    case AUX_SC_CNTL ... AUX3_SC_BOTTOM:
        s->r128.aux_sc[(addr - AUX_SC_CNTL) / 4] = data & 0x3fff;
        break;
    default:
        return ati_r128_3d_write(s, addr, data);
    }
    return true;
}
