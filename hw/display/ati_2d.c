/*
 * QEMU ATI SVGA emulation
 * 2D engine functions
 *
 * Copyright (c) 2019 BALATON Zoltan
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#include "qemu/osdep.h"
#include "ati_int.h"
#include "ati_regs.h"
#include "qemu/log.h"
#include "ui/pixel_ops.h"
#include "ui/console.h"
#include "ui/rect.h"

/*
 * NOTE:
 * This is 2D _acceleration_ and supposed to be fast. Therefore, don't try to
 * reinvent the wheel (unlikely to get better with a naive implementation than
 * existing libraries) and avoid (poorly) reimplementing gfx primitives.
 * That is unnecessary and would become a performance problem. Instead, try to
 * map to and reuse existing optimised facilities (e.g. pixman) wherever
 * possible.
 */

static int ati_bpp_from_datatype(const ATIVGAState *s)
{
    switch (s->regs.dp_datatype & 0xf) {
    case 2:
    case 7:     /* RGB332, Y8, RGB8 */
    case 8:
    case 9:
        return 8;
    case 3:
    case 4:
    case 11:    /* VYUY, YVYU, aRGB4444: texture uploads */
    case 12:
    case 15:
        return 16;
    case 5:
        return 24;
    case 6:
    case 14:    /* aYUV444 */
        return 32;
    default:
        qemu_log_mask(LOG_UNIMP, "Unknown dst datatype %d\n",
                      s->regs.dp_datatype & 0xf);
        return 0;
    }
}

typedef struct {
    VGACommonState *vga;
    int bpp;
    uint32_t rop3;
    bool host_data_active;
    bool left_to_right;
    bool top_to_bottom;
    bool need_swap;
    uint32_t frgd_clr;
    uint32_t bkgd_clr;
    /*
     * Source colour-key compare (CLR_CMP_*).  Function 5 draws only where
     * the masked source colour differs from the key, which is how the
     * Windows driver blits masked icons and other transparent bitmaps
     * (RRG 3-178: 0 = always draw, 1 = never, 4 = draw on equal,
     * 5 = draw on not-equal).
     */
    unsigned cmp_fn;
    uint32_t cmp_clr;
    uint32_t cmp_msk;
    /*
     * Radeon: the rest of the datapath, for ati_2d_pixel().  general is set
     * when a rectangle needs one of these.
     */
    bool general;
    unsigned cmp_dst_fn;
    uint32_t cmp_dst_clr;
    uint32_t flip_clr;
    uint32_t write_mask;
    unsigned brush_type;
    const ATIVGAState *brush_state;     /* for ati_brush_dword() */
    unsigned brush_x;
    unsigned brush_y;
    bool brush_msb_first;
    int line_pos;               /* position along a line's pen, or -1 */
    QemuRect scissor;

    QemuRect dst;
    int dst_stride;
    uint8_t *dst_bits;
    uint32_t dst_offset;
    unsigned dst_tile;
    /* Radeon: the surface lies outside VRAM, at this card address. */
    bool dst_gart;
    uint32_t dst_mc;

    QemuRect src;
    int src_stride;
    const uint8_t *src_bits;
    unsigned src_tile;
    bool src_gart;
    uint32_t src_mc;
    /* Radeon: a source in card memory has 8 bpp and goes through this CLUT. */
    const uint32_t *src_clut;
    /* The raster operation or the source compare takes the source. */
    bool src_used;

    /* The memory dst_bits and src_bits may address: VRAM, or a tile copy. */
    const uint8_t *dst_lo, *dst_hi;
    const uint8_t *src_lo, *src_hi;

    /*
     * Transparent (foreground-only) source mask. When non-NULL, SRCCOPY blits
     * copy a source pixel only where the mask byte is non-zero; background
     * pixels leave the destination untouched. Used for SRC_MONO_FRGD
     * (MONO_FG_LA) host-data colour expansion. The mask is one byte per source
     * pixel with the same row stride, in pixels, as the source (src_stride /
     * bytes-per-pixel).
     */
    const uint8_t *src_fg_mask;
} ATI2DCtx;

static void ati_set_dirty(const ATI2DCtx *ctx)
{
    VGACommonState *vga = ctx->vga;
    DisplaySurface *ds = qemu_console_surface(vga->con);
    unsigned int bypp = ctx->bpp / 8;
    QemuRect dirty;
    hwaddr dirty_start;
    hwaddr dirty_end;
    hwaddr visible_start = vga->vbe_start_addr * 4;
    hwaddr visible_end = visible_start +
                         vga->vbe_regs[VBE_DISPI_INDEX_YRES] *
                         vga->vbe_line_offset;
    hwaddr start;
    hwaddr end;

    qemu_rect_intersect(&ctx->dst, &ctx->scissor, &dirty);
    if (!dirty.width || !dirty.height) {
        return;
    }
    dirty_start = ctx->dst_offset + dirty.x * bypp +
                  dirty.y * ctx->dst_stride;
    dirty_end = dirty_start + dirty.width * bypp +
                (dirty.height - 1) * ctx->dst_stride;
    start = MAX(visible_start, dirty_start);
    end = MIN(visible_end, dirty_end);

    (void)ds;
    DPRINTF("%p %u ds: %p %d %d rop: %x\n", vga->vram_ptr, vga->vbe_start_addr,
            surface_data(ds), surface_stride(ds), surface_bits_per_pixel(ds),
            ctx->rop3 >> 16);
    if (start < end) {
        memory_region_set_dirty(&vga->vram, start, end - start);
    }
}

/*
 * What the Radeon has besides the source, brush and raster operation (AMD
 * R5xx Acceleration guide v1.5, 6.2.2).  CMP_ENABLE, CLR_CMP_CNTL bits 25:24,
 * selects the destination compare, the source compare or both.  Destination
 * function 4 preserves the pixels that equal the reference and 5 the others:
 * as with the source, the inverse of the codes that ati_cmp_pass() takes.
 */
static void ati_2d_radeon_ctx(ATIVGAState *s, ATI2DCtx *ctx)
{
    unsigned sel = extract32(s->regs.clr_cmp_cntl, 24, 2);
    uint8_t rop = ctx->rop3 >> 16;
    uint32_t pixel = ctx->bpp ? MAKE_64BIT_MASK(0, ctx->bpp) : 0;

    if (sel != 1 && sel != 2) {
        ctx->cmp_fn = 0;
    }
    if (sel == 0 || sel == 2) {
        ctx->cmp_dst_fn = extract32(s->regs.clr_cmp_cntl, 8, 3);
        if (ctx->cmp_dst_fn == 4 || ctx->cmp_dst_fn == 5) {
            ctx->cmp_dst_fn ^= 1;
        }
    }
    if (!ctx->host_data_active &&
        (s->regs.dp_datatype & DP_SRC_DATATYPE_R100) == SRC_CLUT8) {
        ctx->src_clut = s->r100_clut;
    }
    ctx->write_mask = s->regs.dp_write_mask;
    /*
     * The comparator sees the source pixel and decides if the combined pixel
     * is written (RAGE 128 SDK, p. 4-7), whatever the raster operation is.
     * X.Org's XAA fills a cached stipple this way with GXclear and GXinvert.
     */
    ctx->src_used |= ctx->cmp_fn && (s->regs.dp_mix & DP_SRC_SOURCE);
    ctx->general = (~ctx->write_mask & pixel) || ctx->cmp_dst_fn ||
                   ctx->cmp_fn == 7 ||
                   (ctx->src_used && !ati_rop3_uses_src(rop)) ||
                   (ati_brush_masks(ctx->brush_type) &&
                    !ati_rop3_uses_pattern(rop)) ||
                   (ati_rop3_uses_pattern(rop) &&
                    (ctx->brush_type == 6 || ctx->brush_type == 7 ||
                     ctx->brush_type == 10));
}

/* The Radeon's scissor registers hold a sign and a magnitude. */
static int ati_r100_scissor(uint16_t v)
{
    return v & ATI_R100_SC_SIGN ? -(v & 0x3fff) : v & 0x3fff;
}

static void setup_2d_blt_ctx(ATIVGAState *s, ATI2DCtx *ctx)
{
    ctx->vga = &s->vga;
    ctx->bpp = ati_bpp_from_datatype(s);
    ctx->rop3 = s->regs.dp_mix & GMC_ROP3_MASK;
    ctx->src_fg_mask = NULL;
    ctx->src_clut = NULL;
    ctx->src_used = ati_rop3_uses_src(ctx->rop3 >> 16);
    ctx->host_data_active = s->host_data.active;
    ctx->left_to_right = s->regs.dp_cntl & DST_X_LEFT_TO_RIGHT;
    ctx->top_to_bottom = s->regs.dp_cntl & DST_Y_TOP_TO_BOTTOM;
    ctx->need_swap = (HOST_BIG_ENDIAN != s->vga.big_endian_fb);
    ctx->frgd_clr = s->regs.dp_brush_frgd_clr;
    ctx->bkgd_clr = s->regs.dp_brush_bkgd_clr;
    ctx->cmp_fn = ati_is_rage128(s) ? ati_r128_cmp_src_fn(s) :
                                      s->regs.clr_cmp_cntl & 7;
    /*
     * The Radeon's source compare is the inverse of the Rage 128's: its
     * drivers hide the key colour with CMP_EQ_COLOR (4), where r128 uses
     * CMP_NEQ_COLOR (5) for the same effect (XFree86 4.3
     * radeon_accelfuncs.c RADEONSetTransparency, r128_accel.c
     * R128SetupForScreenToScreenCopy), and ati2dvag keys its icon and bitmap
     * blits with CLR_CMP_CNTL 01000004h and key FF00FFh.  The RAGE 128 PRO
     * RRG (p. 3-178) and AMD's R5xx guide (TRANS_BITBLT) give the Rage 128
     * sense for both.  ati_cmp_pass() takes the Rage 128 codes.
     */
    if (!ati_is_rage128(s) && (ctx->cmp_fn == 4 || ctx->cmp_fn == 5)) {
        ctx->cmp_fn ^= 1;
    }
    ctx->cmp_clr = s->regs.clr_cmp_clr_src;
    ctx->cmp_msk = s->regs.clr_cmp_msk &
                   (ctx->bpp ? MAKE_64BIT_MASK(0, ctx->bpp) : 0);
    ctx->cmp_dst_fn = 0;
    ctx->cmp_dst_clr = s->regs.clr_cmp_clr_dst;
    ctx->flip_clr = s->regs.dp_src_frgd_clr;
    ctx->write_mask = UINT32_MAX;
    ctx->general = false;
    ctx->brush_type = (s->regs.dp_datatype & DP_BRUSH_DATATYPE) >> 8;
    ctx->brush_state = s;
    ctx->line_pos = -1;
    ctx->brush_x = s->regs.brush_y_x & 31;
    ctx->brush_y = (s->regs.brush_y_x >> 8) & 7;
    /*
     * The Rage 128 takes a mono pattern's pixels from the MSB unless
     * BYTE_PIX_ORDER is set (RRG, DP_GUI_MASTER_CNTL bit 14); r128_accel.c
     * sets it for its LSB-first 8x8 patterns.  The R100 takes them from the
     * LSB with the bit clear: radeon_accelfuncs.c declares LSB-first below
     * RV200 and writes GMC_BYTE_MSB_TO_LSB.  It also declares its pens
     * LSB-first, with the bit set.
     */
    ctx->brush_msb_first = ati_is_rage128(s) &&
                           !(s->regs.dp_datatype & DP_BYTE_PIX_ORDER);
    ctx->dst_offset = ati_mc_vram_offset(s, s->regs.dst_offset);
    ctx->dst_mc = s->regs.dst_offset;
    ctx->dst_gart = ctx->dst_offset == UINT32_MAX && !ati_is_rage128(s);
    ctx->dst_tile = s->r100_tiling && !ati_is_rage128(s) ?
                    s->regs.dst_tile & ATI_R100_TILE_BOTH : 0;
    ctx->src_tile = s->r100_tiling && !ati_is_rage128(s) ?
                    s->regs.src_tile & ATI_R100_TILE_BOTH : 0;
    ctx->dst_lo = ctx->src_lo = s->vga.vram_ptr;
    ctx->dst_hi = ctx->src_hi = s->vga.vram_ptr + s->vga.vram_size;

    /*
     * The Radeon's scissor corner SC_BOTTOM_RIGHT is exclusive, and a negative
     * edge is its magnitude with a sign bit: its X driver adds 1 to the last
     * pixel and sets RADEON_SC_SIGN_MASK (xf86-video-ati radeon_accelfuncs.c
     * RADEONSetClippingRectangle); the Rage 128's is inclusive (r128_accel.c
     * writes the last pixel) and signed, as its coordinates are (r128_accel.c
     * writes 1FFFh for "no limit", R128_DEFAULT_SC_RIGHT_MAX).
     */
    if (ati_is_rage128(s)) {
        ctx->scissor.x = ati_r128_sc_left(s, s->regs.sc_left);
        ctx->scissor.y = ati_sext14(s->regs.sc_top);
        ctx->scissor.width = MAX(ati_r128_sc_right(s, s->regs.sc_right) -
                                 ctx->scissor.x + 1, 0);
        ctx->scissor.height = MAX(ati_sext14(s->regs.sc_bottom) -
                                  ctx->scissor.y + 1, 0);
    } else {
        ctx->scissor.x = ati_r100_scissor(s->regs.sc_left);
        ctx->scissor.y = ati_r100_scissor(s->regs.sc_top);
        ctx->scissor.width = MAX(ati_r100_scissor(s->regs.sc_right) -
                                 ctx->scissor.x, 0);
        ctx->scissor.height = MAX(ati_r100_scissor(s->regs.sc_bottom) -
                                  ctx->scissor.y, 0);
        ati_2d_radeon_ctx(s, ctx);
    }

    ctx->dst.width = s->regs.dst_width;
    ctx->dst.height = s->regs.dst_height;
    ctx->dst.x = (ctx->left_to_right ?
                 ati_sext14(s->regs.dst_x) :
                 ati_sext14(s->regs.dst_x) + 1 - ctx->dst.width);
    ctx->dst.y = (ctx->top_to_bottom ?
                 ati_sext14(s->regs.dst_y) :
                 ati_sext14(s->regs.dst_y) + 1 - ctx->dst.height);
    ctx->dst_stride = s->regs.dst_pitch;
    ctx->dst_bits = s->vga.vram_ptr + ctx->dst_offset;
    if (ati_is_rage128(s)) {
        /*
         * DST_PITCH is in units of 8 pixels, so the byte stride is
         * pitch * 8 * bytes_per_pixel == pitch * bpp -- except at 24bpp, where
         * the driver folds the *3 into the register itself (the RAGE 128 2D
         * engine treats a 24bpp surface as byte-wide, see r128 XAA
         * R128AccelInit: pitch = (width/8) * (cpp==3 ? 3 : 1)).  Multiplying by
         * bpp there would triple-count it, so use *8.
         */
        ctx->dst_stride *= (ctx->bpp == 24) ? 8 : ctx->bpp;
    }

    ctx->src.x = (ctx->left_to_right ?
                 ati_sext14(s->regs.src_x) :
                 ati_sext14(s->regs.src_x) + 1 - ctx->dst.width);
    ctx->src.y = (ctx->top_to_bottom ?
                 ati_sext14(s->regs.src_y) :
                 ati_sext14(s->regs.src_y) + 1 - ctx->dst.height);
    ctx->src_stride = s->regs.src_pitch;
    ctx->src_bits = s->vga.vram_ptr +
                    ati_mc_vram_offset(s, s->regs.src_offset);
    ctx->src_mc = s->regs.src_offset;
    ctx->src_gart = ati_mc_vram_offset(s, s->regs.src_offset) == UINT32_MAX &&
                    !ati_is_rage128(s);
    if (ati_is_rage128(s)) {
        ctx->src_stride *= (ctx->bpp == 24) ? 8 : ctx->bpp;
    }
    DPRINTF("%d %d %d, %d %d %d, (%d,%d) -> (%d,%d) %dx%d %c %c\n",
            s->regs.src_offset, s->regs.dst_offset, s->regs.default_offset,
            ctx->src_stride, ctx->dst_stride, s->regs.default_pitch,
            ctx->src.x, ctx->src.y, ctx->dst.x, ctx->dst.y,
            ctx->dst.width, ctx->dst.height,
            (ctx->left_to_right ? '>' : '<'),
            (ctx->top_to_bottom ? 'v' : '^'));
}

static uint32_t make_filler(int bpp, uint32_t color)
{
    if (bpp < 24) {
        color |= color << 16;
        if (bpp < 15) {
            color |= color << 8;
        }
    }
    return color;
}

/*
 * Host-endian pixel load/store that also handle the 3-byte (24bpp) case, which
 * ldn_he_p/stn_he_p do not (they assert on any size other than 1/2/4/8).  For
 * 24bpp the low three bytes of the value are the pixel, in the same order a
 * 4-byte host-endian access would place them, so copies, fills and scanout
 * (VGA draw_line24) all agree.  Byte-swapped framebuffers are handled by the
 * callers bailing out before reaching here (see ati_2d_do_blt et al.).
 */
static inline uint32_t ati_ldpix(const uint8_t *p, unsigned bypp)
{
    if (bypp == 3) {
#if HOST_BIG_ENDIAN
        return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
#else
        return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
#endif
    }
    return ldn_he_p(p, bypp);
}

static inline void ati_stpix(uint8_t *p, unsigned bypp, uint32_t v)
{
    if (bypp == 3) {
#if HOST_BIG_ENDIAN
        p[0] = v >> 16;
        p[1] = v >> 8;
        p[2] = v;
#else
        p[0] = v;
        p[1] = v >> 8;
        p[2] = v >> 16;
#endif
        return;
    }
    stn_he_p(p, bypp, v);
}

/*
 * CLR_CMP_FN_SRC and _DST as the Rage 128 has them: 4 draws on equal, 5 on
 * not equal (RRG-G04100-C 7-53).
 */
bool ati_cmp_draws(unsigned fn, bool equal)
{
    switch (fn) {
    case 1:
        return false;
    case 4:
        return equal;
    case 5:
        return !equal;
    default:
        return true;
    }
}

/* True when this source pixel passes the colour-key test and may be drawn. */
static bool ati_cmp_pass(const ATI2DCtx *ctx, uint32_t src)
{
    return ati_cmp_draws(ctx->cmp_fn, !((src ^ ctx->cmp_clr) & ctx->cmp_msk));
}

/*
 * ROP3 codes that combine only source and destination (the pattern bits of
 * the code are dont-care).  Bitwise, so they work on raw pixel bytes at any
 * depth.
 */
static bool ati_rop_is_src_dst(uint32_t rop3)
{
    switch (rop3 >> 16) {
    case 0x11: case 0x22: case 0x33: case 0x44: case 0x55:
    case 0x66: case 0x77: case 0x88: case 0x99: case 0xaa:
    case 0xbb: case 0xdd: case 0xee:
        return true;
    }
    return false;
}

static uint32_t ati_rop_src_dst(uint32_t rop3, uint32_t src, uint32_t dst)
{
    switch (rop3 >> 16) {
    case 0x11: return ~(src | dst);         /* NOTSRCERASE */
    case 0x22: return dst & ~src;
    case 0x33: return ~src;                 /* NOTSRCCOPY */
    case 0x44: return src & ~dst;           /* SRCERASE */
    case 0x55: return ~dst;                 /* DSTINVERT */
    case 0x66: return src ^ dst;            /* SRCINVERT */
    case 0x77: return ~(src & dst);
    case 0x88: return src & dst;            /* SRCAND */
    case 0x99: return ~(src ^ dst);
    case 0xaa: return dst;
    case 0xbb: return dst | ~src;           /* MERGEPAINT */
    case 0xdd: return src | ~dst;
    case 0xee: return src | dst;            /* SRCPAINT */
    }
    return src;
}

/*
 * Brush pixel at destination coordinates (x,y).  Returns false when the
 * pixel is transparent (FG_LA brushes leave the destination untouched on
 * background bits).  Besides the solid colour the Radeon has 8x8 patterns, in
 * two colours or in the destination's format, and a 32x1 pen, whose pixels
 * count along a line whatever its direction; the other types are the Rage
 * 128's (ati_r128_2d.c).
 */
static bool ati_brush_pixel(const ATI2DCtx *ctx, unsigned x, unsigned y,
                            uint32_t *color)
{
    unsigned n = ((y + ctx->brush_y) & 7) * 8 + ((x + ctx->brush_x) & 7);

    *color = ctx->frgd_clr;
    switch (ctx->brush_type) {
    case 0: /* 8x8 mono, fg/bg */
    case 1: /* 8x8 mono, fg/leave-alone */
        if (ctx->brush_msb_first) {
            n ^= 7;
        }
        break;
    case 6: /* 32x1 mono, fg/bg */
    case 7: /* 32x1 mono, fg/leave-alone */
        n = (ctx->line_pos >= 0 ? ctx->line_pos : x + ctx->brush_x) & 31;
        break;
    case 10: /* 8x8 colour */
        switch (ctx->bpp) {
        case 8:
            *color = ati_brush_dword(ctx->brush_state, n / 4) >> (n % 4 * 8);
            break;
        case 16:
            *color = ati_brush_dword(ctx->brush_state, n / 2) >> (n % 2 * 16);
            break;
        default:
            *color = ati_brush_dword(ctx->brush_state, n);
            break;
        }
        return true;
    default:
        return true;
    }
    if (ati_brush_dword(ctx->brush_state, n / 32) & BIT(n % 32)) {
        return true;
    }
    *color = ctx->bkgd_clr;
    return !(ctx->brush_type & 1);
}

/*
 * A ROP3 by its definition: bit (P << 2 | S << 1 | D) of the code is the
 * result (the Win32 ternary raster operations, which DP_MIX takes: PATCOPY
 * F0h, SRCCOPY CCh, DSTINVERT 55h).
 */
uint32_t ati_rop3(uint8_t rop, uint32_t p, uint32_t s, uint32_t d)
{
    uint32_t r = 0;
    unsigned i;

    for (i = 0; i < 8; i++) {
        if (rop & BIT(i)) {
            r |= (i & 4 ? p : ~p) & (i & 2 ? s : ~s) & (i & 1 ? d : ~d);
        }
    }
    return r;
}

/* Whether a ROP3 code reads the source: its S = 1 and S = 0 halves differ. */
bool ati_rop3_uses_src(uint8_t rop)
{
    return ((rop >> 2) ^ rop) & 0x33;
}

/* The same for the pattern. */
bool ati_rop3_uses_pattern(uint8_t rop)
{
    return ((rop >> 4) ^ rop) & 0x0f;
}

/*
 * The leave-alone mono brushes mask the pixel for every operation: the X
 * drivers fill transparent patterns with them for GXclear, GXinvert and GXset
 * too, whose ROP3 codes do not read the pattern (xf86-video-ati
 * radeon_accelfuncs.c, RADEONSetupForMono8x8PatternFill).
 */
bool ati_brush_masks(unsigned type)
{
    return type < 10 && (type & 1);
}

/*
 * Whether rectangle r of the surface at bits lies in VRAM.  The engine's
 * coordinates are 14-bit signed (RRG DST_X/DST_Y): a glyph that starts left
 * of its surface, as XP 3790's text does at the edge of its glyph cache,
 * draws only its part inside the scissor.  Callers pass the clipped
 * rectangle, and the offsets are signed so a negative coordinate does not
 * wrap into a huge one.
 */
static bool ati_2d_rect_in_vram(const uint8_t *lo, const uint8_t *hi,
                                const uint8_t *bits, const QemuRect *r,
                                int stride, unsigned bypp)
{
    ptrdiff_t first = (bits - lo) + (ptrdiff_t)r->y * stride +
                      (ptrdiff_t)r->x * (ptrdiff_t)bypp;
    ptrdiff_t end = first + (ptrdiff_t)(r->height - 1) * stride +
                    (ptrdiff_t)r->width * (ptrdiff_t)bypp;

    return first >= 0 && end <= hi - lo;
}

/* The address of a pixel, signed for the same reason. */
static ptrdiff_t ati_2d_offs(int stride, unsigned bypp, int x, int y)
{
    return (ptrdiff_t)y * stride + (ptrdiff_t)x * (ptrdiff_t)bypp;
}

static bool ati_2d_src_in(const ATI2DCtx *ctx, const QemuRect *r,
                          unsigned bypp)
{
    return ati_2d_rect_in_vram(ctx->src_lo, ctx->src_hi, ctx->src_bits, r,
                               ctx->src_stride, bypp);
}

/* A framebuffer pixel as a value, for whatever compares or combines it. */
static uint32_t ati_2d_ld(const ATI2DCtx *ctx, const uint8_t *p, unsigned bypp)
{
    uint32_t v = ati_ldpix(p, bypp);

    return !ctx->need_swap ? v : bypp == 4 ? bswap32(v) :
           bypp == 2 ? bswap16(v) : v;
}

static void ati_2d_st(const ATI2DCtx *ctx, uint8_t *p, unsigned bypp,
                      uint32_t v)
{
    ati_stpix(p, bypp, !ctx->need_swap ? v : bypp == 4 ? bswap32(v) :
              bypp == 2 ? bswap16(v) : v);
}

/*
 * One pixel through the whole datapath: brush, source colour and compare,
 * destination compare, raster operation and write mask.  sp is the source
 * pixel; NULL takes the brush for it, as lines do.
 */
static void ati_2d_pixel(const ATI2DCtx *ctx, uint8_t *dp, const uint8_t *sp,
                         unsigned bypp, int x, int y)
{
    uint8_t rop = ctx->rop3 >> 16;
    bool src = ati_rop3_uses_src(rop) || sp;
    uint32_t pv = 0, sv = 0, dv, v;

    if ((ati_rop3_uses_pattern(rop) || ati_brush_masks(ctx->brush_type) ||
         (src && !sp)) &&
        !ati_brush_pixel(ctx, x, y, &pv)) {
        return;
    }
    if (src) {
        sv = sp ? ati_2d_ld(ctx, sp, bypp) : pv;
        if (ctx->cmp_fn) {
            if (!ati_cmp_pass(ctx, sv)) {
                return;
            }
            /* "destPixel = srcPixel XOR foregrndColor" (R5xx guide). */
            if (ctx->cmp_fn == 7 && !((sv ^ ctx->cmp_clr) & ctx->cmp_msk)) {
                sv ^= ctx->flip_clr;
            }
        }
    }
    dv = ati_2d_ld(ctx, dp, bypp);
    if (ctx->cmp_dst_fn &&
        !ati_cmp_draws(ctx->cmp_dst_fn,
                       !((dv ^ ctx->cmp_dst_clr) & ctx->cmp_msk))) {
        return;
    }
    v = ati_rop3(rop, pv, sv, dv);
    ati_2d_st(ctx, dp, bypp, (v & ctx->write_mask) | (dv & ~ctx->write_mask));
}

/*
 * Whatever the cases of ati_2d_do_blt() do not cover, pixel by pixel: the
 * other ROP3 codes and the operations with ctx->general set.  XP 3790's
 * ati2dvag uses B8h (PSDPxax: pattern where the source is 0) for its masked
 * drawing.
 */
static bool ati_2d_pixel_blt(const ATI2DCtx *ctx, const QemuRect *vis_src,
                             const QemuRect *vis_dst, unsigned bypp)
{
    bool need_src = ctx->src_used;
    unsigned mask_stride = ctx->src_stride / bypp;
    bool top_down = ctx->top_to_bottom, left_right = ctx->left_to_right;
    unsigned x, y;

    if (need_src) {
        if (!ctx->host_data_active &&
            !ati_2d_src_in(ctx, vis_src, bypp)) {
            qemu_log_mask(LOG_UNIMP, "blt outside vram not implemented\n");
            return false;
        }
        if (ctx->src_bits == ctx->dst_bits) {
            /* From the geometry, as ati_2d_do_blt() moves such copies. */
            top_down = vis_dst->y <= vis_src->y;
            left_right = vis_dst->x <= vis_src->x;
        }
    }
    for (y = 0; y < vis_dst->height; y++) {
        unsigned row = top_down ? y : vis_dst->height - 1 - y;
        unsigned dst_row = vis_dst->y + row, src_row = vis_src->y + row;

        for (x = 0; x < vis_dst->width; x++) {
            unsigned col = left_right ? x : vis_dst->width - 1 - x;

            /* A leave-alone source bit masks the pixel for every operation. */
            if (ctx->src_fg_mask &&
                !ctx->src_fg_mask[src_row * mask_stride + vis_src->x + col]) {
                continue;
            }
            ati_2d_pixel(ctx,
                         ctx->dst_bits + ati_2d_offs(ctx->dst_stride, bypp,
                                                     vis_dst->x + col, dst_row),
                         need_src ?
                         ctx->src_bits + ati_2d_offs(ctx->src_stride, bypp,
                                                     vis_src->x + col, src_row)
                         : NULL,
                         bypp, vis_dst->x + col, dst_row);
        }
    }
    return true;
}

static bool ati_2d_do_blt(const ATI2DCtx *ctx, uint8_t use_pixman)
{
    QemuRect vis_src, vis_dst;
    unsigned int x, y, bypp = ctx->bpp / 8;

    if (!ctx->bpp) {
        qemu_log_mask(LOG_GUEST_ERROR, "Invalid bpp\n");
        return false;
    }
    /*
     * 24bpp pixels are three bytes and are read/written through ati_ldpix/
     * ati_stpix.  The one case those cannot serve is a byte-swapped
     * framebuffer, where the callers' 32-bit filler bswap does not reduce to a
     * 3-byte store; no IA-64 guest uses a big-endian framebuffer.
     */
    if (bypp == 3 && ctx->need_swap) {
        qemu_log_mask(LOG_UNIMP, "24bpp blt on a byte-swapped framebuffer\n");
        return false;
    }
    if (!ctx->dst_stride) {
        qemu_log_mask(LOG_GUEST_ERROR, "Zero dest pitch\n");
        return false;
    }
    qemu_rect_intersect(&ctx->dst, &ctx->scissor, &vis_dst);
    if (!vis_dst.height || !vis_dst.width) {
        /* Nothing is visible, completely clipped */
        return false;
    }
    if (!ati_2d_rect_in_vram(ctx->dst_lo, ctx->dst_hi, ctx->dst_bits,
                             &vis_dst, ctx->dst_stride, bypp)) {
        qemu_log_mask(LOG_UNIMP, "blt outside vram not implemented\n");
        return false;
    }
    /*
     * The src must be offset if clipping is applied to the dst.
     * This is so that when the source is blit to a dst clipped
     * on the top or left the src image is not shifted into the
     * clipped region but actually clipped.
     */
    vis_src.x = ctx->src.x + (vis_dst.x - ctx->dst.x);
    vis_src.y = ctx->src.y + (vis_dst.y - ctx->dst.y);
    vis_src.width = vis_dst.width;
    vis_src.height = vis_dst.height;

    DPRINTF("dst: (%d,%d) %dx%d -> vis_dst: (%d,%d) %dx%d\n",
            ctx->dst.x, ctx->dst.y, ctx->dst.width, ctx->dst.height,
            vis_dst.x, vis_dst.y, vis_dst.width, vis_dst.height);
    DPRINTF("src: (%d,%d) %dx%d -> vis_src: (%d,%d) %dx%d\n",
            ctx->src.x, ctx->src.y, ctx->dst.width, ctx->dst.height,
            vis_src.x, vis_src.y, vis_src.width, vis_src.height);

    if (ctx->general) {
        return ati_2d_pixel_blt(ctx, &vis_src, &vis_dst, bypp);
    }
    switch (ctx->rop3) {
    case ROP3_SRCCOPY:
    {
        bool fallback = false;
        if (!ctx->host_data_active &&
            !ati_2d_src_in(ctx, &vis_src, bypp)) {
            qemu_log_mask(LOG_UNIMP, "blt outside vram not implemented\n");
            return false;
        }

        DPRINTF("pixman_blt(%p, %p, %ld, %ld, %d, %d, %d, %d, %d, %d, %d, %d)\n",
                ctx->src_bits, ctx->dst_bits,
                ctx->src_stride / sizeof(uint32_t),
                ctx->dst_stride / sizeof(uint32_t),
                ctx->bpp, ctx->bpp, vis_src.x, vis_src.y, vis_dst.x, vis_dst.y,
                vis_dst.width, vis_dst.height);
        /*
         * A same-surface copy whose source and destination rectangles overlap
         * is a screen-to-screen window move or scroll.  The hardware buffers a
         * scanline at a time, so horizontal overlap is always safe regardless
         * of DST_X_LEFT_TO_RIGHT; only the vertical walk direction matters, and
         * the Windows driver leaves the horizontal direction bit fixed.
         * pixman_blt() is undefined for overlapping regions (it shears such
         * copies), so handle this case directly: memmove each row (overlap-safe
         * within a row) walking rows away from the destination, a direction
         * derived from geometry rather than trusted from DP_CNTL.
         */
        if (ctx->src_bits == ctx->dst_bits && !ctx->src_fg_mask &&
            !ctx->cmp_fn &&
            vis_src.x < vis_dst.x + (int)vis_dst.width &&
            vis_dst.x < vis_src.x + (int)vis_dst.width &&
            vis_src.y < vis_dst.y + (int)vis_dst.height &&
            vis_dst.y < vis_src.y + (int)vis_dst.height) {
            bool top_down = vis_dst.y <= vis_src.y;

            for (y = 0; y < vis_dst.height; y++) {
                unsigned r = top_down ? y : vis_dst.height - 1 - y;

                memmove(ctx->dst_bits + ati_2d_offs(ctx->dst_stride, bypp,
                                                    vis_dst.x, vis_dst.y + r),
                        ctx->src_bits + ati_2d_offs(ctx->src_stride, bypp,
                                                    vis_src.x, vis_src.y + r),
                        vis_dst.width * bypp);
            }
            break;
        }
#ifdef CONFIG_PIXMAN
        int src_stride_words = ctx->src_stride / sizeof(uint32_t);
        int dst_stride_words = ctx->dst_stride / sizeof(uint32_t);
        if ((use_pixman & BIT(1)) && !ctx->src_fg_mask && !ctx->cmp_fn &&
            ctx->left_to_right && ctx->top_to_bottom) {
            fallback = !pixman_blt((uint32_t *)ctx->src_bits,
                                   (uint32_t *)ctx->dst_bits, src_stride_words,
                                   dst_stride_words, ctx->bpp, ctx->bpp,
                                   vis_src.x, vis_src.y, vis_dst.x, vis_dst.y,
                                   vis_dst.width, vis_dst.height);
        } else
#endif
        {
            fallback = true;
        }
        if (fallback) {
            unsigned mask_stride = ctx->src_stride / bypp;
            for (y = 0; y < vis_dst.height; y++) {
                unsigned row = ctx->top_to_bottom ? y : vis_dst.height - 1 - y;
                unsigned src_row = vis_src.y + row;
                uint8_t *dp = ctx->dst_bits +
                              ati_2d_offs(ctx->dst_stride, bypp, vis_dst.x,
                                          vis_dst.y + row);
                const uint8_t *sp = ctx->src_bits +
                                    ati_2d_offs(ctx->src_stride, bypp,
                                                vis_src.x, src_row);

                if (ctx->src_fg_mask || ctx->cmp_fn) {
                    /*
                     * Transparent: copy only pixels that are foreground in
                     * the mono-expansion mask and pass the colour key.
                     */
                    const uint8_t *mrow = ctx->src_fg_mask ?
                                          ctx->src_fg_mask +
                                          src_row * mask_stride + vis_src.x :
                                          NULL;
                    for (x = 0; x < vis_dst.width;
                         x++, sp += bypp, dp += bypp) {
                        if (mrow && !mrow[x]) {
                            continue;
                        }
                        if (ctx->cmp_fn &&
                            !ati_cmp_pass(ctx, ati_ldpix(sp, bypp))) {
                            continue;
                        }
                        memcpy(dp, sp, bypp);
                    }
                } else {
                    memmove(dp, sp, vis_dst.width * bypp);
                }
            }
        }
        break;
    }
    case ROP3_PATCOPY:
    case ROP3_BLACKNESS:
    case ROP3_WHITENESS:
    {
        uint32_t filler = 0;

        if (ctx->rop3 == ROP3_PATCOPY &&
            (ctx->brush_type == 0 || ctx->brush_type == 1)) {
            /* 8x8 monochrome pattern fill */
            uint32_t fg = make_filler(ctx->bpp, ctx->frgd_clr);
            uint32_t bg = make_filler(ctx->bpp, ctx->bkgd_clr);

            if (ctx->need_swap) {
                bswap32s(&fg);
                bswap32s(&bg);
            }
            for (y = 0; y < vis_dst.height; y++) {
                unsigned dy = vis_dst.y + y;
                uint8_t *dp = ctx->dst_bits +
                              ati_2d_offs(ctx->dst_stride, bypp, vis_dst.x, dy);

                for (x = 0; x < vis_dst.width; x++, dp += bypp) {
                    uint32_t c;

                    if (ati_brush_pixel(ctx, vis_dst.x + x, dy, &c)) {
                        ati_stpix(dp, bypp, c == ctx->frgd_clr ? fg : bg);
                    }
                }
            }
            break;
        }
        switch (ctx->rop3) {
        case ROP3_PATCOPY:
            filler = make_filler(ctx->bpp, ctx->frgd_clr);
            break;
        /*
         * ROP3 00h and FFh write every bit of the pixel 0 or 1, the alpha
         * byte at 32 bpp too: XP's icon code clears a 32 bpp bitmap with
         * BLACKNESS and treats any non-zero alpha as per-pixel alpha.
         */
        case ROP3_BLACKNESS:
            filler = 0;
            break;
        case ROP3_WHITENESS:
            filler = 0xffffffff;
            break;
        }
        DPRINTF("pixman_fill(%p, %ld, %d, %d, %d, %d, %d, %x)\n",
                ctx->dst_bits, ctx->dst_stride / sizeof(uint32_t), ctx->bpp,
                vis_dst.x, vis_dst.y, vis_dst.width, vis_dst.height, filler);
        if (ctx->need_swap) {
            bswap32s(&filler);
        }
#ifdef CONFIG_PIXMAN
        if (!(use_pixman & BIT(0)) || ctx->bpp == 24 ||
            !pixman_fill((uint32_t *)ctx->dst_bits,
                         ctx->dst_stride / sizeof(uint32_t), ctx->bpp,
                         vis_dst.x, vis_dst.y, vis_dst.width, vis_dst.height,
                         filler))
#endif
        {
            /* fallback when pixman failed or we don't want to call it */
            for (y = 0; y < vis_dst.height; y++) {
                uint8_t *dp = ctx->dst_bits +
                              ati_2d_offs(ctx->dst_stride, bypp, vis_dst.x,
                                          vis_dst.y + y);

                for (x = 0; x < vis_dst.width; x++, dp += bypp) {
                    ati_stpix(dp, bypp, filler);
                }
            }
        }
        break;
    }
    default:
        if (ctx->rop3 >> 16 == 0xaa) {
            /* destination no-op */
            break;
        }
        if (ati_rop_is_src_dst(ctx->rop3)) {
            bool need_src = ctx->rop3 >> 16 != 0x55;
            unsigned mask_stride = ctx->src_stride / bypp;

            if (need_src) {
                if (!ctx->host_data_active &&
                    !ati_2d_src_in(ctx, &vis_src, bypp)) {
                    qemu_log_mask(LOG_UNIMP,
                                  "blt outside vram not implemented\n");
                    return false;
                }
            }
            for (y = 0; y < vis_dst.height; y++) {
                unsigned dst_row, src_row;

                if (ctx->top_to_bottom) {
                    dst_row = vis_dst.y + y;
                    src_row = vis_src.y + y;
                } else {
                    dst_row = vis_dst.y + vis_dst.height - 1 - y;
                    src_row = vis_src.y + vis_dst.height - 1 - y;
                }
                for (x = 0; x < vis_dst.width; x++) {
                    unsigned dst_col = ctx->left_to_right ?
                                       x : vis_dst.width - 1 - x;
                    uint8_t *dp = ctx->dst_bits +
                                  ati_2d_offs(ctx->dst_stride, bypp,
                                              vis_dst.x + dst_col, dst_row);
                    uint32_t sv = 0, dv;

                    if (need_src) {
                        if (ctx->src_fg_mask &&
                            !ctx->src_fg_mask[src_row * mask_stride +
                                              vis_src.x + dst_col]) {
                            continue;
                        }
                        sv = ati_ldpix(ctx->src_bits +
                                       ati_2d_offs(ctx->src_stride, bypp,
                                                   vis_src.x + dst_col,
                                                   src_row), bypp);
                        if (ctx->cmp_fn && !ati_cmp_pass(ctx, sv)) {
                            continue;
                        }
                    }
                    dv = ati_ldpix(dp, bypp);
                    ati_stpix(dp, bypp, ati_rop_src_dst(ctx->rop3, sv, dv));
                }
            }
            break;
        }
        if (ctx->rop3 >> 16 == 0x5a) {
            /* PATINVERT: dst ^= pattern */
            uint32_t fg = make_filler(ctx->bpp, ctx->frgd_clr);
            uint32_t bg = make_filler(ctx->bpp, ctx->bkgd_clr);

            if (ctx->need_swap) {
                bswap32s(&fg);
                bswap32s(&bg);
            }
            for (y = 0; y < vis_dst.height; y++) {
                unsigned dy = vis_dst.y + y;
                uint8_t *dp = ctx->dst_bits +
                              ati_2d_offs(ctx->dst_stride, bypp, vis_dst.x, dy);

                for (x = 0; x < vis_dst.width; x++, dp += bypp) {
                    uint32_t c;

                    if (ati_brush_pixel(ctx, vis_dst.x + x, dy, &c)) {
                        ati_stpix(dp, bypp, ati_ldpix(dp, bypp) ^
                                            (c == ctx->frgd_clr ? fg : bg));
                    }
                }
            }
            break;
        }
        return ati_2d_pixel_blt(ctx, &vis_src, &vis_dst, bypp);
    }

    return true;
}

/*
 * Staging: a surface the operation cannot address in place is copied into a
 * linear buffer of whole lines covering the visible rectangle, the operation
 * runs there unchanged, and the destination lines go back.  Lines shift up by
 * the rectangle's top; the brush phase moves with them.  The source is a
 * snapshot taken before anything is written, so an overlapping copy between
 * staged surfaces reads what was there before.
 *
 * A rectangle may reach past the pitch: Mesa 7.0's r100 driver packs the small
 * mipmap levels of a texture one after the other, at X 16 and 24 of a surface
 * 16 pixels wide.  It copies them line by line from a source whose pitch of 32
 * bytes is 0 in the register; with a pitch of 0 all lines are the first one.
 *
 * x-tiling: a tiled destination or source (PITCH_OFFSET bits 31:30 on the
 * Radeon) goes through the tile layout.  A surface in the PCI GART aperture
 * goes through the memory controller: with 32 MB of VRAM or less, X.Org's KMS
 * driver keeps its pixmaps there (xf86-video-ati 6.14.6 radeon_kms.c:784-793)
 * and blits them to the screen, and Mesa 7.0's r100 driver keeps textures
 * there, tiled as in VRAM.
 */
typedef struct ATI2DStage {
    uint8_t *dst;
    uint8_t *src;
    int dst_pitch;
    QemuRect vis;
} ATI2DStage;

/* Rows of rectangle r of a surface in the PCI GART aperture. */
static bool ati_2d_gart_rows(ATIVGAState *s, uint32_t mc, unsigned tile,
                             unsigned bypp, int pitch, const QemuRect *r,
                             uint8_t *lin, int stride, bool to_card)
{
    int64_t end = ((int64_t)r->x + r->width) * bypp;

    for (int y = 0; y < r->height; y++) {
        int64_t x = (int64_t)MAX(r->x, 0) * bypp;

        if (r->y + y < 0) {
            continue;
        }
        while (x < end) {
            uint32_t n = MIN(end - x, ati_r100_tile_run(tile, x));
            uint8_t *p = lin + (ptrdiff_t)y * stride + x;
            uint64_t addr;

            if (!ati_r100_tile_offset(tile, bypp, pitch, x, r->y + y,
                                      &addr)) {
                return false;
            }
            addr += mc;
            if (!ati_r100_gart_contains(s, addr, n) ||
                !(to_card ? ati_r100_gpu_write(s, addr, p, n, true) :
                            ati_r100_gpu_read(s, addr, p, n))) {
                return false;
            }
            x += n;
        }
    }
    return true;
}

/* The line length of a staged copy: the pitch, or more for what is past it. */
static int ati_2d_stage_stride(int pitch, const QemuRect *r, unsigned bypp)
{
    return MAX(pitch, ROUND_UP(MAX(r->x + r->width, 0) * bypp, 4));
}

/* Replace the staged 8 bpp source by its CLUT entries. */
static void ati_2d_clut_rows(ATI2DCtx *ctx, ATI2DStage *t, QemuRect *vis_src,
                             unsigned bypp)
{
    int stride = vis_src->width * bypp;
    uint8_t *px = g_malloc((size_t)vis_src->height * stride);

    for (int y = 0; y < vis_src->height; y++) {
        for (int x = 0; x < vis_src->width; x++) {
            int sx = vis_src->x + x;
            uint8_t ci = sx < 0 ? 0 : t->src[y * ctx->src_stride + sx];

            ati_2d_st(ctx, px + y * stride + x * bypp, bypp,
                      ctx->src_clut[ci]);
        }
    }
    g_free(t->src);
    t->src = px;
    ctx->src_stride = stride;
    ctx->src.x -= vis_src->x;
}

/* False when the operation draws nothing. */
static bool ati_2d_stage_begin(ATIVGAState *s, ATI2DCtx *ctx, ATI2DStage *t)
{
    unsigned bypp = ctx->bpp / 8;
    unsigned src_bypp = ctx->src_clut ? 1 : bypp;
    bool src_used = !ctx->host_data_active && ctx->src_used;
    bool stage_src = (ctx->src_tile && !ctx->host_data_active) ||
                     ((ctx->src_gart || ctx->src_clut ||
                       ctx->src_stride == 0) && src_used);
    QemuRect vis_src;

    t->dst = t->src = NULL;
    if (!ctx->dst_tile && !ctx->dst_gart && !stage_src) {
        return true;
    }
    qemu_rect_intersect(&ctx->dst, &ctx->scissor, &t->vis);
    if (!t->vis.width || !t->vis.height || bypp == 3) {
        return false;
    }
    vis_src.x = ctx->src.x + (t->vis.x - ctx->dst.x);
    vis_src.y = ctx->src.y + (t->vis.y - ctx->dst.y);
    vis_src.width = t->vis.width;
    vis_src.height = t->vis.height;

    if (ctx->dst_tile || ctx->dst_gart) {
        if (ctx->dst_stride <= 0) {
            return false;
        }
        t->dst_pitch = ctx->dst_stride;
        ctx->dst_stride = ati_2d_stage_stride(t->dst_pitch, &t->vis, bypp);
        t->dst = g_malloc0((size_t)t->vis.height * ctx->dst_stride);
        if (ctx->dst_gart) {
            if (!ati_2d_gart_rows(s, ctx->dst_mc, ctx->dst_tile, bypp,
                                  t->dst_pitch, &t->vis, t->dst,
                                  ctx->dst_stride, false)) {
                qemu_log_mask(LOG_UNIMP, "blt outside vram not implemented\n");
                g_free(t->dst);
                t->dst = NULL;
                return false;
            }
        } else {
            ati_r100_tile_copy(ctx->vga->vram_ptr, ctx->vga->vram_size,
                               ctx->dst_offset, ctx->dst_tile, bypp,
                               t->dst_pitch, &t->vis, t->dst, ctx->dst_stride,
                               false, NULL, NULL);
        }
        ctx->dst_bits = t->dst;
        ctx->dst_lo = t->dst;
        ctx->dst_hi = t->dst + (size_t)t->vis.height * ctx->dst_stride;
        ctx->dst.y -= t->vis.y;
        ctx->scissor.y -= t->vis.y;
        ctx->brush_y = (ctx->brush_y + t->vis.y) & 7;
    }

    if (stage_src && ctx->src_stride >= 0) {
        int src_pitch = ctx->src_stride;

        ctx->src_stride = ati_2d_stage_stride(src_pitch, &vis_src, src_bypp);
        t->src = g_malloc0((size_t)vis_src.height * ctx->src_stride);
        if (ctx->src_gart) {
            if (!ati_2d_gart_rows(s, ctx->src_mc, ctx->src_tile, src_bypp,
                                  src_pitch, &vis_src, t->src,
                                  ctx->src_stride, false)) {
                qemu_log_mask(LOG_UNIMP, "blt outside vram not implemented\n");
                g_free(t->dst);
                g_free(t->src);
                t->dst = t->src = NULL;
                return false;
            }
        } else {
            ati_r100_tile_copy(ctx->vga->vram_ptr, ctx->vga->vram_size,
                               ctx->src_bits - ctx->vga->vram_ptr,
                               ctx->src_tile, src_bypp, src_pitch, &vis_src,
                               t->src, ctx->src_stride, false, NULL, NULL);
        }
        if (ctx->src_clut) {
            ati_2d_clut_rows(ctx, t, &vis_src, bypp);
        }
        ctx->src_bits = t->src;
        ctx->src_lo = t->src;
        ctx->src_hi = t->src + (size_t)vis_src.height * ctx->src_stride;
        ctx->src.y -= vis_src.y;
    } else if (ctx->src_clut && src_used) {
        g_free(t->dst);
        t->dst = NULL;
        return false;
    }
    return true;
}

static void ati_2d_stage_end(ATIVGAState *s, ATI2DCtx *ctx, ATI2DStage *t,
                             bool drawn)
{
    hwaddr lo = HWADDR_MAX, hi = 0;

    if (drawn && !t->dst) {
        ati_set_dirty(ctx);
    } else if (drawn && ctx->dst_gart) {
        ati_2d_gart_rows(s, ctx->dst_mc, ctx->dst_tile, ctx->bpp / 8,
                         t->dst_pitch, &t->vis, t->dst, ctx->dst_stride, true);
    } else if (drawn) {
        ati_r100_tile_copy(ctx->vga->vram_ptr, ctx->vga->vram_size,
                           ctx->dst_offset, ctx->dst_tile, ctx->bpp / 8,
                           t->dst_pitch, &t->vis, t->dst, ctx->dst_stride,
                           true, &lo, &hi);
        if (lo < hi) {
            memory_region_set_dirty(&ctx->vga->vram, lo, hi - lo);
        }
    }
    g_free(t->dst);
    g_free(t->src);
}

/*
 * One operation on the context, through staging where needed.  Staging
 * rewrites a context (pointers, lines, scissor, brush phase), so it gets its
 * own: a host-data blit reuses its context for the next span.
 */
static void ati_2d_run(ATIVGAState *s, const ATI2DCtx *ctx)
{
    ATI2DCtx c = *ctx;
    ATI2DStage t;

    if (ati_2d_stage_begin(s, &c, &t)) {
        ati_2d_stage_end(s, &c, &t, ati_2d_do_blt(&c, s->use_pixman));
    }
}

void ati_2d_blt(ATIVGAState *s)
{
    ATI2DCtx ctx;
    uint32_t src_source = s->regs.dp_mix & DP_SRC_SOURCE;

    /* Finish any active HOST_DATA blits before starting a new blit */
    ati_host_data_finish(s);

    if (src_source == DP_SRC_HOST || src_source == DP_SRC_HOST_BYTEALIGN) {
        /* Begin a HOST_DATA blit */
        s->host_data.active = true;
        s->host_data.next = 0;
        s->host_data.col = 0;
        s->host_data.row = 0;
        return;
    }
    /*
     * A rectangle paint immediately following a setup-engine Gouraud colour
     * plane is a caption gradient: fill it with the interpolated colour
     * instead of a solid brush.  ati_setup_gouraud_fill() consumes the paint
     * only when the plane is armed and the engine is in Gouraud mode.
     */
    if (ati_setup_gouraud_fill(s)) {
        return;
    }
    if (ati_is_rage128(s) && ati_r128_2d_general(s, false)) {
        ati_r128_rect(s);
        return;
    }
    setup_2d_blt_ctx(s, &ctx);
    if (!ati_is_rage128(s) && ctx.src_used) {
        /*
         * The source's own right and bottom edge (R5xx guide, SRC_SC_BOT_RITE)
         * seen from the destination.  It is exclusive as the destination's is:
         * DEFAULT_SC_BOTTOM_RIGHT stands for both.
         */
        int right = s->regs.src_sc_right - ctx.src.x + ctx.dst.x;
        int bottom = s->regs.src_sc_bottom - ctx.src.y + ctx.dst.y;

        ctx.scissor.width = MIN(ctx.scissor.width,
                                MAX(right - ctx.scissor.x, 0));
        ctx.scissor.height = MIN(ctx.scissor.height,
                                 MAX(bottom - ctx.scissor.y, 0));
    }
    ati_2d_run(s, &ctx);
}

/* Draw the dwords in hand; true when the rectangle needs more. */
bool ati_host_data_flush(ATIVGAState *s)
{
    ATI2DCtx ctx, chunk;
    unsigned bypp, pix_count, row, col, idx;
    uint8_t pix_buf[ATI_HOST_DATA_ACC_BITS * sizeof(uint32_t)];
    uint8_t fg_mask[ATI_HOST_DATA_ACC_BITS];
    unsigned dwords = s->host_data.next;
    uint32_t src_source = s->regs.dp_mix & DP_SRC_SOURCE;
    uint32_t src_datatype = s->regs.dp_datatype &
                            (ati_is_rage128(s) ? DP_SRC_DATATYPE :
                                                 DP_SRC_DATATYPE_R100);
    bool transparent = (src_datatype == SRC_MONO_FRGD);
    bool general = ati_is_rage128(s) && ati_r128_2d_general(s, true);
    /*
     * Byte-aligned host data (SRC_LOAD 4: "linear trajectory & byte-aligned",
     * AMD R5xx Acceleration guide v1.5 section 6.2.2, GUI_CONTROL, p. 36)
     * starts every source line on a byte, so a mono line skips the rest of
     * its last byte; packed host data runs on in the next bit.
     */
    bool bytealign = src_source == DP_SRC_HOST_BYTEALIGN &&
                     src_datatype != SRC_COLOR && src_datatype != SRC_CLUT8;

    s->host_data.next = 0;
    if (!s->host_data.active) {
        return false;
    }
    if (src_source != DP_SRC_HOST && src_source != DP_SRC_HOST_BYTEALIGN) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "host_data_blt: unsupported src_source %x\n", src_source);
        return false;
    }
    if (src_datatype != SRC_MONO_FRGD_BKGD && src_datatype != SRC_MONO_FRGD &&
        src_datatype != SRC_COLOR && src_datatype != SRC_CLUT8) {
        qemu_log_mask(src_datatype > SRC_COLOR ? LOG_UNIMP : LOG_GUEST_ERROR,
                      "host_data_blt: unsupported src_datatype %x\n",
                      src_datatype);
        return false;
    }

    setup_2d_blt_ctx(s, &ctx);

    if (!ctx.bpp) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "host_data_blt: invalid bpp from datatype\n");
        return false;
    }
    if (ctx.bpp == 24 && ctx.need_swap) {
        qemu_log_mask(LOG_UNIMP,
                      "host_data_blt: 24bpp on a byte-swapped framebuffer\n");
        return false;
    }
    if (!ctx.left_to_right || !ctx.top_to_bottom) {
        qemu_log_mask(LOG_UNIMP,
                      "host_data_blt: unsupported blit direction %c%c\n",
                      ctx.left_to_right ? '>' : '<',
                      ctx.top_to_bottom ? 'v' : '^');
        return false;
    }

    bypp = ctx.bpp / 8;
    pix_count = dwords * 32;
    if (src_datatype == SRC_COLOR) {
        pix_count /= ctx.bpp;
        memcpy(pix_buf, s->host_data.acc, sizeof(s->host_data.acc));
        /* HOST_BIG_ENDIAN_EN for 15, 16 and 32 bpp (RRG-G04100-C p. 7-36) */
        if (ati_is_rage128(s) && (s->regs.dp_datatype & BIT(29)) &&
            (bypp == 2 || bypp == 4)) {
            for (idx = 0; idx < sizeof(s->host_data.acc); idx++) {
                pix_buf[idx] = ((uint8_t *)s->host_data.acc)[idx ^ (bypp - 1)];
            }
        }
    } else if (src_datatype == SRC_CLUT8) {
        /*
         * "8bpp source clut translation" (R5xx guide, SRC_TYPE 5): a byte per
         * pixel, in memory order, indexes the CLUT that LOAD_PALETTE filled.
         */
        pix_count /= 8;
        for (idx = 0; idx < pix_count; idx++) {
            uint8_t ci = s->host_data.acc[idx / 4] >> (idx % 4 * 8);
            uint32_t c = make_filler(ctx.bpp, s->r100_clut[ci]);

            if (ctx.need_swap) {
                bswap32s(&c);
            }
            ati_stpix(&pix_buf[idx * bypp], bypp, c);
        }
    } else {
        /* Expand monochrome bits to color pixels */
        uint32_t byte_pix_order = s->regs.dp_datatype & DP_BYTE_PIX_ORDER;
        uint32_t fg = make_filler(ctx.bpp, s->regs.dp_src_frgd_clr);
        uint32_t bg = make_filler(ctx.bpp, s->regs.dp_src_bkgd_clr);

        if (ctx.need_swap) {
            bswap32s(&fg);
            bswap32s(&bg);
        }
        idx = 0;
        for (int word = 0; word < 4; word++) {
            for (int byte = 0; byte < 4; byte++) {
                uint8_t byte_val = s->host_data.acc[word] >> (byte * 8);
                for (int i = 0; i < 8; i++) {
                    bool is_fg = byte_val & BIT(byte_pix_order ? i : 7 - i);
                    fg_mask[idx / bypp] = is_fg;
                    ati_stpix(&pix_buf[idx], bypp, is_fg ? fg : bg);
                    idx += bypp;
                }
            }
        }
    }

    /* Copy and then modify blit ctx for use in a chunked blit */
    chunk = ctx;
    chunk.src_bits = pix_buf;
    chunk.src_tile = 0;
    chunk.src_lo = pix_buf;
    chunk.src_hi = pix_buf + sizeof(pix_buf);
    chunk.src.y = 0;
    chunk.src_stride = ATI_HOST_DATA_ACC_BITS * bypp;
    /*
     * MONO_FG_LA expansion has a transparent background: only foreground bits
     * are drawn, background bits leave the destination untouched. Drive that
     * through the per-pixel mask; SRC_MONO_FRGD_BKGD and SRC_COLOR stay opaque.
     */
    chunk.src_fg_mask = transparent ? fg_mask : NULL;
    chunk.general |= transparent && !ati_rop3_uses_src(ctx.rop3 >> 16);

    /* Blit one scanline chunk at a time */
    row = s->host_data.row;
    col = s->host_data.col;
    idx = 0;
    DPRINTF("blt %dpx @ row: %d, col: %d\n", pix_count, row, col);
    while (idx < pix_count && row < ctx.dst.height) {
        unsigned pix_in_scanline = MIN(pix_count - idx,
                                       ctx.dst.width - col);
        chunk.src.x = idx;
        /* Build a rect for this scanline chunk */
        chunk.dst.x = ctx.dst.x + col;
        chunk.dst.y = ctx.dst.y + row;
        chunk.dst.width = pix_in_scanline;
        chunk.dst.height = 1;
        DPRINTF("blt %dpx span @ row: %d, col: %d to dst (%d,%d)\n",
                pix_in_scanline, row, col, chunk.dst.x, chunk.dst.y);
        if (general) {
            ati_r128_span(s, chunk.dst.x, chunk.dst.y, pix_in_scanline,
                               pix_buf + idx * bypp,
                               transparent ? fg_mask + idx : NULL);
        } else {
            ati_2d_run(s, &chunk);
        }
        idx += pix_in_scanline;
        col += pix_in_scanline;
        if (col >= ctx.dst.width) {
            col = 0;
            row += 1;
            if (bytealign) {
                idx = ROUND_UP(idx, 8);
            }
        }
    }

    /* Track state of the overall blit for use by the next flush */
    s->host_data.row = row;
    s->host_data.col = col;
    if (s->host_data.row >= ctx.dst.height) {
        s->host_data.active = false;
    }

    return s->host_data.active;
}

/*
 * Whether the dwords in hand end the rectangle.  It does not wait for
 * HOST_DATA_LAST then: the X server of HP-UX 11.31 writes that register after
 * mono data only, and the next DP_GUI_MASTER_CNTL right after colour data.
 */
bool ati_host_data_complete(const ATIVGAState *s)
{
    uint32_t type = s->regs.dp_datatype & (ati_is_rage128(s) ?
                                           DP_SRC_DATATYPE :
                                           DP_SRC_DATATYPE_R100);
    unsigned bits = type == SRC_COLOR ? ati_bpp_from_datatype(s) :
                    type == SRC_CLUT8 ? 8 : 1;
    unsigned width = s->regs.dst_width;
    uint64_t left = width - s->host_data.col;

    if (bits == 1 &&
        (s->regs.dp_mix & DP_SRC_SOURCE) == DP_SRC_HOST_BYTEALIGN) {
        width = ROUND_UP(width, 8);
        left = ROUND_UP(left, 8);
    }
    left += (uint64_t)(s->regs.dst_height - s->host_data.row - 1) * width;
    return bits && s->host_data.next * 32 / bits >= left;
}

void ati_host_data_finish(ATIVGAState *s)
{
    if (ati_host_data_flush(s)) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "HOST_DATA blit ended before all data was written\n");
    }
    s->host_data.active = false;
}

/* A line's pixel; the surface may be linear, tiled or in the PCI GART. */
static void ati_2d_line_pixel(ATIVGAState *s, const ATI2DCtx *ctx,
                              unsigned bypp, int x, int y)
{
    uint8_t *vram = ctx->vga->vram_ptr;
    uint64_t off;

    if (x < ctx->scissor.x || x >= ctx->scissor.x + ctx->scissor.width ||
        y < ctx->scissor.y || y >= ctx->scissor.y + ctx->scissor.height) {
        return;
    }
    if (ctx->dst_gart) {
        uint64_t addr;
        uint8_t px[4];

        if (x < 0 || y < 0 ||
            !ati_r100_tile_offset(ctx->dst_tile, bypp, ctx->dst_stride,
                                  x * bypp, y, &addr)) {
            return;
        }
        addr += ctx->dst_mc;
        if (ati_r100_gart_contains(s, addr, bypp) &&
            ati_r100_gpu_read(s, addr, px, bypp)) {
            ati_2d_pixel(ctx, px, NULL, bypp, x, y);
            ati_r100_gpu_write(s, addr, px, bypp, true);
        }
        return;
    }
    if (ctx->dst_tile) {
        if (x < 0 || y < 0 ||
            !ati_r100_tile_offset(ctx->dst_tile, bypp, ctx->dst_stride,
                                  x * bypp, y, &off)) {
            return;
        }
        off += ctx->dst_offset;
    } else {
        off = ctx->dst_offset + (int64_t)y * ctx->dst_stride +
              (int64_t)x * bypp;
    }
    if (off > ctx->vga->vram_size - bypp) {
        return;
    }
    ati_2d_pixel(ctx, vram + off, NULL, bypp, x, y);
    if (ctx->dst_tile) {
        memory_region_set_dirty(&ctx->vga->vram, off, bypp);
    }
}

/*
 * The Radeon's DST_LINE_START and DST_LINE_END: a line from start to end (both
 * packed (y << 16) | x) without its last pixel, which the X driver draws
 * separately (xf86-video-ati radeon_accelfuncs.c,
 * RADEONSubsequentSolidTwoPointLine).  Where the line passes midway between
 * two pixels, one that goes up steps and one that goes down does not: the
 * driver tells the software renderer so with miSetZeroLineBias(OCTANT5 |
 * OCTANT6 | OCTANT7 | OCTANT8).  It is not GDI's rule.  BRES_CNTL, which makes
 * it a choice (DST_LINE_PATCOUNT bits 15:8), starts with the RV200: X.Org's
 * and the Windows driver write it only from there on.
 *
 * BRUSH_Y_X bits 20:16 hold where the pen's pattern starts: "When POLY_LINE is
 * off, it is reloaded from BRUSH_X at the end of the line.  When POLY_LINE is
 * on, it is reloaded from the current Brush pointer" (R5xx guide).
 */
void ati_2d_line(ATIVGAState *s, uint32_t start_yx, uint32_t end_yx)
{
    ATI2DCtx ctx;
    int x0 = ati_sext14(start_yx), y0 = ati_sext14(start_yx >> 16);
    int x1 = ati_sext14(end_yx), y1 = ati_sext14(end_yx >> 16);
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int len = MAX(dx, dy), err = -len;
    unsigned start = extract32(s->regs.brush_y_x, 16, 5);
    int x = x0, y = y0, i;

    ati_host_data_finish(s);
    setup_2d_blt_ctx(s, &ctx);
    if (!ctx.bpp || (ctx.bpp == 24 && ctx.need_swap) || !ctx.dst_stride) {
        qemu_log_mask(LOG_UNIMP, "line: unsupported state\n");
        return;
    }
    for (i = 0; i < len; i++) {
        bool step;

        ctx.line_pos = start + i;
        ati_2d_line_pixel(s, &ctx, ctx.bpp / 8, x, y);
        err += 2 * MIN(dx, dy);
        step = err > 0 || (err == 0 && y1 < y0);
        if (step) {
            err -= 2 * len;
        }
        x += dx >= dy || step ? sx : 0;
        y += dx < dy || step ? sy : 0;
    }
    start = s->regs.dp_cntl & DST_POLYLINE_NONLAST ? start + len :
                                                     s->regs.brush_y_x;
    s->regs.brush_y_x = deposit32(s->regs.brush_y_x, 16, 5, start);

    if (!ctx.dst_tile && !ctx.dst_gart) {
        ctx.dst = (QemuRect) {
            MIN(x0, x1), MIN(y0, y1), dx + 1, dy + 1
        };
        ati_set_dirty(&ctx);
    }
}
