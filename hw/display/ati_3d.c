/*
 * QEMU ATI RAGE 128 scale engine
 *
 * Implements the parts of the RAGE 128 (Pro) 3D pipeline that work on
 * rectangles, and what the 3D engine (ati_r128_3d.c) shares with them:
 *
 *   - the SCALE / TRANS_SCALE packets (opcodes 0x96 / 0x97), a filtered
 *     stretch-blit of a source bitmap.  ati2draa's accelerated
 *     DrvGradientFill renders a window-caption gradient by stretching a
 *     tiny two-colour texture across the caption, so getting this right is
 *     what makes title-bar gradients (and DirectDraw stretches) appear;
 *
 *   - the Gouraud fill of the 2D setup engine.
 *
 * Field layouts follow the RAGE 128 Software Development Manual, appendix F
 * (F.13 SCALE) and the RAGE 128 Pro Register
 * Reference.  This is a clean-room model; no Windows source is used.
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#include "qemu/osdep.h"
#include <math.h>
#include "qemu/log.h"
#include "ati_int.h"
#include "ati_regs.h"
#include "ati_yuv.h"

/* Part of a row of the destination that the scissor leaves visible. */
static void ati_3d_clip(const ATIVGAState *s, int *x0, int *y0, int *x1,
                        int *y1)
{
    *x0 = MAX(*x0, ati_sext14(s->regs.sc_left));
    *y0 = MAX(*y0, ati_sext14(s->regs.sc_top));
    *x1 = MIN(*x1, ati_sext14(s->regs.sc_right));
    *y1 = MIN(*y1, ati_sext14(s->regs.sc_bottom));
}

static uint32_t ati_expand(uint32_t v, unsigned bits)
{
    v <<= 8 - bits;
    return v | v >> bits | v >> (2 * bits);
}

static uint32_t ati_grey(uint32_t alpha, uint32_t v)
{
    return alpha << 24 | v << 16 | v << 8 | v;
}

/* The bytes of a pixel of a 3D/scaler datatype (SDK Table F-20), 0 for none. */
unsigned ati_datatype_bypp(unsigned dt)
{
    switch (dt) {
    case 1:                 /* 4 bpp pseudocolour, one pixel in a byte */
    case 2:                 /* 8 bpp pseudocolour */
    case 7:                 /* RGB332 */
    case 8:                 /* Y8 */
    case 9:                 /* RGB8 greyscale */
        return 1;
    case 3:                 /* aRGB1555 */
    case 4:                 /* RGB565 */
    case 10:                /* alpha and pseudocolour */
    case 11:                /* VYUY */
    case 12:                /* YVYU */
    case 13:                /* alpha and RGB8 greyscale */
    case 15:                /* aRGB4444 */
        return 2;
    case 5:                 /* RGB888, of the 2D engine */
        return 3;
    case 6:                 /* aRGB8888 */
    case 14:                /* aYUV444 */
        return 4;
    default:
        return 0;
    }
}

/*
 * An engine rounds, dithers with a table or with an error that goes from
 * pixel to pixel along the line, or truncates.  DITHER_INIT clears that error
 * at the start of a line, and stops the table while the engine blends (RAGE
 * 128 supplement, Registers for CCE 3D Packets, SCALE_3D_CNTL; SDK-G04000 p.
 * 6-53).
 */
void ati_reduce_init(ATIReduce *red, bool round, bool dither, bool table,
                     bool init, bool blend)
{
    memset(red, 0, sizeof(*red));
    red->line_init = init;
    if (round) {
        red->mode = ATI_REDUCE_ROUND;
    } else if (dither && !table) {
        red->mode = ATI_REDUCE_ERROR;
    } else if (dither && !(init && blend)) {
        red->mode = ATI_REDUCE_TABLE;
    }
}

/* Prepare a colour for a format that keeps only its upper bits. */
uint32_t ati_reduce(ATIReduce *red, unsigned int format, uint32_t argb,
                    int x, int y)
{
    /* The low bits of red, green and blue that each format drops. */
    static const uint8_t drops[16][3] = {
        [3] = { 3, 3, 3 }, [4] = { 3, 2, 3 }, [7] = { 5, 5, 6 },
        [15] = { 4, 4, 4 },
    };
    /* No document has the table: this is the common 4 x 4 one. */
    static const uint8_t table[4][4] = {
        {  0,  8,  2, 10 },
        { 12,  4, 14,  6 },
        {  3, 11,  1,  9 },
        { 15,  7, 13,  5 },
    };
    uint32_t out = argb & 0xff000000;
    unsigned int c;

    if (red->mode == ATI_REDUCE_TRUNCATE || !drops[format & 15][0]) {
        return argb;
    }
    if (red->line_init && y != red->line) {
        memset(red->error, 0, sizeof(red->error));
    }
    red->line = y;
    for (c = 0; c < 3; c++) {
        unsigned int shift = 16 - c * 8, drop = drops[format & 15][c];
        uint32_t v = (argb >> shift) & 0xff;

        switch (red->mode) {
        case ATI_REDUCE_ROUND:
            v += 1U << (drop - 1);
            break;
        case ATI_REDUCE_TABLE:
            v += (uint32_t)table[y & 3][x & 3] << drop >> 4;
            break;
        default:
            v = MIN(v + red->error[c], 255);
            red->error[c] = v & ((1U << drop) - 1);
            break;
        }
        out |= MIN(v, 255) << shift;
    }
    return out;
}

void ati_r128_reduce_init(ATIVGAState *s, ATIReduce *red)
{
    ati_reduce_init(red, s->regs.scale_3d_cntl & SCALE_3D_ROUND_EN,
                    s->regs.tex_cntl & TEX_CNTL_DITHER_EN,
                    s->regs.scale_3d_cntl & SCALE_3D_SCALE_DITHER,
                    s->regs.scale_3d_cntl & SCALE_3D_DITHER_INIT,
                    s->regs.tex_cntl & TEX_CNTL_ALPHA_EN);
}

/* Encode 0xAARRGGBB into a stored pixel of a destination datatype. */
void ati_argb_to_pixel(unsigned dt, uint8_t *p, uint32_t argb)
{
    uint32_t a = argb >> 24;
    uint32_t r = (argb >> 16) & 0xff, g = (argb >> 8) & 0xff, b = argb & 0xff;

    switch (dt) {
    case 2:
    case 8:
        p[0] = (r * 77 + g * 150 + b * 29) >> 8; /* luma */
        break;
    case 3:
        stw_le_p(p, a >> 7 << 15 | r >> 3 << 10 | g >> 3 << 5 | b >> 3);
        break;
    case 4:
        stw_le_p(p, r >> 3 << 11 | g >> 2 << 5 | b >> 3);
        break;
    case 5:
        p[0] = b;
        p[1] = g;
        p[2] = r;
        break;
    case 6:
        stl_le_p(p, argb);
        break;
    case 7:
        p[0] = r >> 5 << 5 | g >> 5 << 2 | b >> 6;
        break;
    case 9:                 /* "Green channel is used on writes" */
        p[0] = g;
        break;
    case 15:
        stw_le_p(p, a >> 4 << 12 | r >> 4 << 8 | g >> 4 << 4 | b >> 4);
        break;
    }
}

/* Texel n of a row, the first of which is even for the packed YUV types. */
uint32_t ati_texel(ATIVGAState *s, const ATITexelSrc *src,
                   const uint8_t *row, int n)
{
    const uint8_t *p = row + (size_t)n * src->bypp, *pair;
    uint32_t v = src->bypp == 2 ? lduw_le_p(p) : p[0];

    switch (src->type) {
    case 1:
        return s->r128.scale_clut[src->palette << 4 | (v & 0xf)];
    case 2:
        return src->index ? ati_grey(0xff, v) : s->r128.scale_clut[v];
    case 3:
        return (v & 0x8000 ? 0xff000000u : 0) |
               ati_expand((v >> 10) & 0x1f, 5) << 16 |
               ati_expand((v >> 5) & 0x1f, 5) << 8 | ati_expand(v & 0x1f, 5);
    case 4:
        return 0xff000000u | ati_expand(v >> 11, 5) << 16 |
               ati_expand((v >> 5) & 0x3f, 6) << 8 | ati_expand(v & 0x1f, 5);
    case 5:
        return 0xff000000u | p[2] << 16 | p[1] << 8 | p[0];
    case 6:
        return ldl_le_p(p);
    case 7:
        return 0xff000000u | ati_expand(v >> 5, 3) << 16 |
               ati_expand((v >> 2) & 7, 3) << 8 | (v & 3) * 0x55;
    case 8:
    case 9:
        return ati_grey(0xff, v);
    case 10:
        return (v >> 8) << 24 | (s->r128.scale_clut[v & 0xff] & 0xffffff);
    case 11:                /* bytes Y0 U Y1 V */
        pair = row + (n & ~1) * 2;
        return 0xff000000u | ati_yuv_to_rgb(p[0], pair[1], pair[3],
                                            src->red9300);
    case 12:                /* bytes U Y0 V Y1 */
        pair = row + (n & ~1) * 2;
        return 0xff000000u | ati_yuv_to_rgb(p[1], pair[0], pair[2],
                                            src->red9300);
    case 13:
        return ati_grey(v >> 8, v & 0xff);
    case 14:
        return p[3] << 24 | ati_yuv_to_rgb(p[2], p[1], p[0], src->red9300);
    case 15:
        return (v >> 12) * 0x11 << 24 | ((v >> 8) & 0xf) * 0x11 << 16 |
               ((v >> 4) & 0xf) * 0x11 << 8 | (v & 0xf) * 0x11;
    default:
        return 0;
    }
}

/* n texels from x on of row y of the source. */
static void ati_scale_row(ATIVGAState *s, const ATITexelSrc *src, int x, int y,
                          int n, uint32_t *argb)
{
    int lead = x & 1;
    size_t len = (size_t)ROUND_UP(lead + n, 2) * src->bypp;
    g_autofree uint8_t *raw = g_malloc(len);
    int i;

    ati_r128_vm_read_row(s, src->offset + (int64_t)y * src->stride +
                            (int64_t)(x - lead) * src->bypp, raw, len);
    for (i = 0; i < n; i++) {
        argb[i] = ati_texel(s, src, raw, lead + i);
    }
}

/* Blend four texels by the fractions tx and ty, in 1/256. */
uint32_t ati_bilinear(uint32_t c00, uint32_t c10, uint32_t c01, uint32_t c11,
                      uint32_t tx, uint32_t ty)
{
    uint32_t out = 0;
    int sh;

    for (sh = 0; sh < 32; sh += 8) {
        uint32_t a = (c00 >> sh) & 0xff, b = (c10 >> sh) & 0xff;
        uint32_t c = (c01 >> sh) & 0xff, d = (c11 >> sh) & 0xff;
        uint32_t top = a * (256 - tx) + b * tx;
        uint32_t bot = c * (256 - tx) + d * tx;
        uint32_t v = (top * (256 - ty) + bot * ty) >> 16;

        out |= (v & 0xff) << sh;
    }
    return out;
}

/*
 * SCALE and the scaler part of TRANS_SCALE (opcodes 0x96 / 0x97).
 *
 * db[] is the 11-dword DATA_BLOCK that follows the settings (RAGE 128 SDM
 * table F-17):
 *
 *   0 MISC_3D_STATE   4 SCALE_OFFSET     8 SCALE_Y_INC
 *   1 TEX_CNTL        5 SCALE_PITCH      9 DST_X<<16 | DST_Y
 *   2 TEX_COMB_CTL    6 (reserved=0)    10 DST_H<<16 | DST_W
 *   3 SCALE_DATATYPE  7 SCALE_X_INC
 *
 * SCALE_X_INC / SCALE_Y_INC are the source-to-destination ratio SRC/DST in
 * a fixed-point form with a 4-bit integer part at [19:16] and a 12-bit
 * fraction at [15:4]; i.e. the step in source pixels per destination pixel.
 * MISC_3D_STATE bit 10 is SCALE_PIX_REP of SCALE_3D_CNTL, whose bits it
 * aliases; the packet table calls it reserved.
 *
 * The scaled pixels are the source of the 2D datapath, which clips them and
 * applies the raster operation, the write mask and the colour compares.
 * Alpha test, alpha blend, fog and the texture combine functions are not
 * modelled.
 */
void ati_scale_blt(ATIVGAState *s, const uint32_t db[11])
{
    static const uint8_t pitch_adj[4] = { 1, 2, 4, 1 };
    unsigned dst_type = s->regs.dp_datatype & DP_DST_DATATYPE;
    unsigned dst_bypp = ati_datatype_bypp(dst_type);
    int dst_x = ati_sext14(db[9] >> 16);
    int dst_y = ati_sext14(db[9]);
    int x0 = dst_x, x1 = dst_x + (int)(db[10] & 0x3fff) - 1;
    int y0 = dst_y, y1 = dst_y + (int)((db[10] >> 16) & 0x3fff) - 1;
    /* step in source pixels per dest pixel, as 16.16 fixed-point */
    int64_t xinc = db[7] & 0xffff0, yinc = db[8] & 0xffff0;
    bool replicate = db[0] & BIT(10);
    g_autofree uint32_t *buf = NULL;
    g_autofree uint8_t *out = NULL;
    uint32_t *line[2];
    int have[2] = { -1, -1 };
    int sx, sn, x, y;
    ATIReduce red;
    ATITexelSrc src = {
        .offset = db[4] & 0x3ffffff,
        .type = db[3] & 0xf,
        .palette = (db[3] >> 4) & 0xf,
        .red9300 = s->regs.dp_datatype & DP_CONVERSION_TEMP,
    };

    s->regs.tex_cntl = db[1];
    ati_r128_reduce_init(s, &red);
    if (!src.type) {
        src.type = dst_type;
    }
    src.bypp = ati_datatype_bypp(src.type);
    /* SCALE_PITCH counts 8 pixels, and SCALE_PITCH_ADJ multiplies it. */
    src.stride = (db[5] & 0x1ff) * 8 * src.bypp * pitch_adj[db[5] >> 30];
    /*
     * An index has no colour to blend; at 8 bpp the palette of the display
     * gives it one.
     */
    src.index = src.type == 2 && dst_type == 2;
    replicate |= src.index;
    if (!src.bypp || !dst_bypp || dst_type == 1) {
        qemu_log_mask(LOG_GUEST_ERROR, "ati-vga: scale from datatype %u to "
                      "%u\n", src.type, dst_type);
        return;
    }
    if (db[4] >> 30) {
        qemu_log_mask(LOG_UNIMP, "ati-vga: scale from a tiled surface\n");
    }

    ati_3d_clip(s, &x0, &y0, &x1, &y1);
    if (x0 > x1 || y0 > y1) {
        return;
    }
    sx = ((x0 - dst_x) * xinc) >> 16;
    sn = (int)(((x1 - dst_x) * xinc) >> 16) - sx + 2;
    buf = g_new(uint32_t, (size_t)sn * 2);
    line[0] = buf;
    line[1] = buf + sn;
    out = g_malloc((size_t)(x1 - x0 + 1) * dst_bypp);

    for (y = y0; y <= y1; y++) {
        int64_t fy = (y - dst_y) * yinc;
        int row = fy >> 16;
        uint32_t ty = replicate ? 0 : (fy >> 8) & 0xff;

        if (have[0] != row) {
            if (have[1] == row) {
                uint32_t *t = line[0];

                line[0] = line[1];
                line[1] = t;
                have[1] = -1;
            } else {
                ati_scale_row(s, &src, sx, row, sn, line[0]);
            }
            have[0] = row;
        }
        if (ty && have[1] != row + 1) {
            ati_scale_row(s, &src, sx, row + 1, sn, line[1]);
            have[1] = row + 1;
        }
        for (x = x0; x <= x1; x++) {
            int64_t fx = (x - dst_x) * xinc;
            int n = (int)(fx >> 16) - sx;
            uint32_t tx = replicate ? 0 : (fx >> 8) & 0xff;
            uint32_t argb = line[0][n];

            if (tx || ty) {
                const uint32_t *next = ty ? line[1] : line[0];

                argb = ati_bilinear(argb, line[0][n + 1], next[n],
                                    next[n + 1], tx, ty);
            }
            argb = ati_reduce(&red, dst_type, argb, x, y);
            ati_argb_to_pixel(dst_type, out + (x - x0) * dst_bypp, argb);
        }
        ati_r128_span(s, x0, y, x1 - x0 + 1, out, NULL);
    }
}

/*
 * 2D setup-engine Gouraud rectangle fill (SETUP_CNTL COLOR_FCN = Gouraud).
 *
 * The Windows ati2draa driver draws window-caption gradients not through the
 * CCE 3D packets above but through the 2D setup engine: it programs a
 * per-channel colour DDA (0x1a40-0x1a60) and then issues an ordinary solid
 * rectangle paint (DST_X_Y + DST_HEIGHT_WIDTH).  With SCALE_3D_CNTL enabled
 * and SETUP_CNTL COLOR_FCN = Gouraud, the engine replaces the solid brush with
 * the interpolated colour, giving the classic dark->light caption ramp.
 *
 * Colour plane per channel c (16.16, signed):
 *   colour_c(x,y) = val_c + dx_c*(x - dst_x) + dy_c*(y - dst_y)
 * val_c is the colour at the primitive origin (the rectangle's top-left, which
 * is the gradient's dark endpoint); for a horizontal gradient dy_c = 0.
 *
 * Returns true if it consumed the paint (so the caller skips the solid fill),
 * false if this is not an armed Gouraud fill and normal 2D handling applies.
 */
bool ati_setup_gouraud_fill(ATIVGAState *s)
{
    unsigned dst_type = s->regs.dp_datatype & DP_DST_DATATYPE;
    unsigned bypp = ati_datatype_bypp(dst_type);
    g_autofree uint8_t *row = NULL;
    int x0, y0, w, h, cx0, cy0, cx1, cy1, x, y, xstep;
    ATIReduce red;

    if (!s->regs.su_gouraud_armed) {
        return false;
    }

    /*
     * The gate must still be Gouraud (SCALE_3D_CNTL[7:6] setup-block enable and
     * SETUP_CNTL[5:3] COLOR_FCN == 4); if not, the burst is over -- release the
     * plane and let the blit run normally.
     */
    if (((s->regs.scale_3d_cntl >> 6) & 3) == 0 ||
        ((s->regs.setup_cntl >> 3) & 7) != 4) {
        s->regs.su_gouraud_armed = false;
        s->regs.su_gouraud_rect_valid = false;
        return false;
    }

    x0 = ati_sext14(s->regs.dst_x);
    y0 = ati_sext14(s->regs.dst_y);
    w = s->regs.dst_width;
    h = s->regs.dst_height;
    /*
     * GDI emits one gradient as several scissored blits that share the colour
     * plane and destination rectangle but tile different clip rectangles.  The
     * driver arms the plane only once, so keep it armed for every blit whose
     * destination rectangle matches; the first blit records it.  A blit with a
     * different rectangle ends the burst -- release the plane and run it
     * normally (this is what stops the following window-content blits, which
     * would otherwise copy garbage into the caption).
     */
    if (!s->regs.su_gouraud_rect_valid) {
        s->regs.su_gouraud_rect[0] = x0;
        s->regs.su_gouraud_rect[1] = y0;
        s->regs.su_gouraud_rect[2] = w;
        s->regs.su_gouraud_rect[3] = h;
        s->regs.su_gouraud_rect_valid = true;
    } else if (s->regs.su_gouraud_rect[0] != x0 ||
               s->regs.su_gouraud_rect[1] != y0 ||
               s->regs.su_gouraud_rect[2] != w ||
               s->regs.su_gouraud_rect[3] != h) {
        s->regs.su_gouraud_armed = false;
        s->regs.su_gouraud_rect_valid = false;
        return false;
    }

    /*
     * At 24bpp the setup engine advances its colour DDA once per byte (three
     * steps per pixel), so the driver programs dC/dx at a third of the
     * per-pixel slope (measured: the 24bpp dx is exactly 1/3 of the 32bpp dx
     * for the same caption).  Scale the per-pixel x displacement by the byte
     * count to recover the intended slope; 16/32bpp step once per pixel.
     */
    xstep = bypp == 3 ? 3 : 1;

    cx0 = x0;
    cy0 = y0;
    cx1 = x0 + w - 1;
    cy1 = y0 + h - 1;
    ati_3d_clip(s, &cx0, &cy0, &cx1, &cy1);
    if (!bypp || !s->regs.dst_pitch || cx0 > cx1) {
        return true;    /* armed but undrawable: still count as consumed */
    }
    row = g_malloc((size_t)(cx1 - cx0 + 1) * bypp);
    ati_r128_reduce_init(s, &red);
    for (y = cy0; y <= cy1; y++) {
        for (x = cx0; x <= cx1; x++) {
            uint32_t argb = 0xff000000u;
            int c;

            for (c = 0; c < 3; c++) {
                int64_t v = (int64_t)s->regs.su_color_val[c] +
                            (int64_t)s->regs.su_color_dx[c] * (x - x0) * xstep +
                            (int64_t)s->regs.su_color_dy[c] * (y - y0);

                v = MIN(MAX(v >> 16, 0), 255);
                argb |= (uint32_t)v << (16 - c * 8); /* c: 0=R,1=G,2=B */
            }
            argb = ati_reduce(&red, dst_type, argb, x, y);
            ati_argb_to_pixel(dst_type, row + (x - cx0) * bypp, argb);
        }
        ati_r128_span(s, cx0, y, cx1 - cx0 + 1, row, NULL);
    }
    return true;
}
