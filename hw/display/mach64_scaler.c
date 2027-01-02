/*
 * QEMU ATI Mach64 "3D Rage" emulation - front-end scaler
 *
 * The draw source 5 of DP_SRC: a picture in VRAM that is scaled, filtered and
 * converted from YUV on its way into the pixel data path (264VT/3D RAGE RRG
 * chapter 6, RAGE PRO PRG sec 8.9).  The RAGE XL RRG leaves the chapter out.
 * The other two functions of the pipe are in mach64_3d.c.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "mach64_int.h"
#include "ati_yuv.h"
#include "qemu/log.h"

typedef struct {
    int c[4];                   /* R, G, B or Y, U, V, then alpha */
    uint32_t key;               /* what CLR_CMP_CLR is compared with */
} FesPix;

static uint32_t fes_le(const Mach64VGAState *s, uint32_t addr, int n)
{
    return addr <= s->vga.vram_size - n ? ldn_le_p(s->vga.vram_ptr + addr, n)
                                        : 0;
}

/* SCALE_PIX_EXPAND: zero extend, or repeat the high bits down. */
static int fes_expand(const Mach64Fes *f, uint32_t v, int pos, int bits)
{
    int c = extract32(v, pos, bits) << (8 - bits);

    if (f->cntl & FES_PIX_EXPAND) {
        c |= c >> bits;
        c |= c >> (2 * bits);
    }
    return c;
}

static FesPix fes_fetch(const Mach64VGAState *s, const Mach64Fes *f,
                        int x, int y)
{
    uint32_t line = f->off + (uint32_t)y * f->pitch * f->bypp;
    uint32_t v = fes_le(s, line + x * f->bypp, f->bypp);
    int sign = f->cntl & FES_APPLE_YUV ? 0x80 : 0;
    /*
     * No alpha in the source reads as 0: the scaled blit of Windows's ati2drad
     * ends with a draw of 1x1 pixels that blends with the source alpha over
     * the first pixel, from a later line, and has no effect.
     */
    FesPix p = { .key = v };

    switch (f->fmt) {
    case FES_RGB1555:
        p.c[0] = fes_expand(f, v, 10, 5);
        p.c[1] = fes_expand(f, v, 5, 5);
        p.c[2] = fes_expand(f, v, 0, 5);
        p.c[3] = v & 0x8000 ? 0xff : 0;
        break;
    case FES_RGB565:
        p.c[0] = fes_expand(f, v, 11, 5);
        p.c[1] = fes_expand(f, v, 5, 6);
        p.c[2] = fes_expand(f, v, 0, 5);
        break;
    case FES_RGB332:
        p.c[0] = fes_expand(f, v, 5, 3);
        p.c[1] = fes_expand(f, v, 2, 3);
        p.c[2] = fes_expand(f, v, 0, 2);
        break;
    case FES_RGB4444:
        p.c[0] = fes_expand(f, v, 8, 4);
        p.c[1] = fes_expand(f, v, 4, 4);
        p.c[2] = fes_expand(f, v, 0, 4);
        p.c[3] = fes_expand(f, v, 12, 4);
        break;
    case FES_CI8:
        if (f->dst_fmt == PIX_WIDTH_8BPP) {
            p.c[2] = v;             /* the index stays one */
        } else {
            p.c[0] = extract32(s->tex_palette[v], 16, 8);
            p.c[1] = extract32(s->tex_palette[v], 8, 8);
            p.c[2] = extract32(s->tex_palette[v], 0, 8);
        }
        break;
    case FES_RGB8:
        p.c[0] = p.c[1] = p.c[2] = v;
        break;
    case FES_Y8:
        p.c[0] = v;
        p.c[1] = p.c[2] = 0x80;
        break;
    case FES_VYUY422:           /* bytes Y0 U Y1 V */
    case FES_YVYU422: {         /* bytes U Y0 V Y1 */
        int luma = f->fmt == FES_VYUY422 ? 0 : 8;
        uint32_t uv = fes_le(s, line + (x & ~1) * 2, 4) >> (8 - luma);

        p.c[0] = extract32(v, luma, 8);
        p.c[1] = extract32(uv, 0, 8) ^ sign;
        p.c[2] = extract32(uv, 16, 8) ^ sign;
        /* U0, (U0+U1)/2 (RAGE PRO PRG sec 8.8.2) */
        if ((x & 1) && x + 1 < f->width) {
            uv = fes_le(s, line + (x + 1) * 2, 4) >> (8 - luma);
            p.c[1] = (p.c[1] + (extract32(uv, 0, 8) ^ sign)) >> 1;
            p.c[2] = (p.c[2] + (extract32(uv, 16, 8) ^ sign)) >> 1;
        }
        break;
    }
    default:                    /* aRGB 8888, aYUV 444 */
        p.c[0] = extract32(v, 16, 8);
        p.c[1] = extract32(v, 8, 8);
        p.c[2] = extract32(v, 0, 8);
        p.c[3] = v >> 24;
        if (f->yuv) {
            p.c[1] ^= sign;
            p.c[2] ^= sign;
        }
        break;
    }
    if (f->yuv) {
        p.key = (p.c[0] << 16) | (p.c[1] << 8) | p.c[2];
    }
    return p;
}

static FesPix fes_blend(FesPix a, const FesPix *b, int k)
{
    for (int i = 0; i < 4; i++) {
        a.c[i] = (a.c[i] * (16 - k) + b->c[i] * k) >> 4;
    }
    return a;
}

/*
 * True keeps the destination pixel.  "The key is compared against the expanded
 * (24 bit) source" (RAGE XL RRG sec 5.2.5), but Windows's ati2drad gives the
 * key of an RGB 565 source as it is in the source, with all the mask bits set.
 * So an RGB source is compared before its expansion.
 */
static bool fes_keyed(const Mach64VGAState *s, const Mach64Fes *f,
                      const FesPix *p)
{
    uint32_t m = s->regs[CLR_CMP_MSK] & 0xffffff;
    bool equal = (p->key & m) == (s->regs[CLR_CMP_CLR] & m);

    switch (f->key_fn) {
    case CLR_CMP_FN_TRUE:
        return true;
    case CLR_CMP_FN_NOT_EQUAL:
        return !equal;
    case CLR_CMP_FN_EQUAL:
        return equal;
    default:
        return false;
    }
}

/* The whole source pixel an accumulator is at, and the 4-bit coefficient. */
static int fes_pos(int64_t acc, int size, int *k)
{
    int p = acc >> 16;

    *k = extract64(acc, 12, 4);
    if (acc < 0 || p >= size - 1) {
        *k = 0;
        return acc < 0 ? 0 : size - 1;
    }
    return p;
}

/* A blend factor of SCALE_3D_CNTL; o is the other operand's component. */
static int fes_factor(unsigned code, int o, int alpha)
{
    switch (code) {
    case 0:  return 0;
    case 2:  return o;
    case 3:  return 0xff - o;
    case 4:  return alpha;
    case 5:  return 0xff - alpha;
    default: return 0xff;
    }
}

static int fes_mul(int c, int factor)
{
    return (c * (factor + (factor >> 7))) >> 8;
}

static uint32_t fes_pack(const Mach64Fes *f, const FesPix *p)
{
    FesPix q = *p;
    uint32_t v;

    if (f->cntl & FES_ROUND_EN && !(f->cntl & FES_DITHER_EN)) {
        for (int i = 0; i < 3; i++) {
            int bits = f->dst_fmt == PIX_WIDTH_15BPP ||
                       (f->dst_fmt == PIX_WIDTH_16BPP && i != 1) ? 5 :
                       f->dst_fmt == PIX_WIDTH_16BPP ? 6 :
                       f->dst_fmt == FES_RGB4444 ? 4 : 8;

            q.c[i] = MIN(q.c[i] + ((1 << (8 - bits)) >> 1), 0xff);
        }
    }
    v = (q.c[0] << 16) | (q.c[1] << 8) | q.c[2];
    switch (f->dst_fmt) {
    case FES_RGB332:
        return ((v >> 16) & 0xe0) | ((v >> 11) & 0x1c) | ((v >> 6) & 3);
    case FES_RGB8:              /* "Green channel is used on writes" */
        return q.c[1];
    case PIX_WIDTH_15BPP:
        return ((v >> 9) & 0x7c00) | ((v >> 6) & 0x3e0) | ((v >> 3) & 0x1f) |
               ((q.c[3] >> 7) << 15);
    case PIX_WIDTH_16BPP:
        return ((v >> 8) & 0xf800) | ((v >> 5) & 0x7e0) | ((v >> 3) & 0x1f);
    case FES_RGB4444:
        return ((v >> 12) & 0xf00) | ((v >> 8) & 0xf0) | ((v >> 4) & 0xf) |
               ((q.c[3] >> 4) << 12);
    case PIX_WIDTH_8BPP:
        return v & 0xff;
    default:
        return v | ((uint32_t)q.c[3] << 24);
    }
}

static FesPix fes_unpack(const Mach64Fes *f, uint32_t dst)
{
    FesPix p;

    switch (f->dst_fmt) {
    case PIX_WIDTH_15BPP:
        p = (FesPix){ { extract32(dst, 10, 5) << 3, extract32(dst, 5, 5) << 3,
                        extract32(dst, 0, 5) << 3, dst & 0x8000 ? 0xff : 0 } };
        break;
    case PIX_WIDTH_16BPP:
        p = (FesPix){ { extract32(dst, 11, 5) << 3, extract32(dst, 5, 6) << 2,
                        extract32(dst, 0, 5) << 3, 0xff } };
        break;
    case FES_RGB4444:
        p = (FesPix){ { extract32(dst, 8, 4) << 4, extract32(dst, 4, 4) << 4,
                        extract32(dst, 0, 4) << 4,
                        extract32(dst, 12, 4) * 0x11 } };
        break;
    default:
        p = (FesPix){ { extract32(dst, 16, 8), extract32(dst, 8, 8),
                        extract32(dst, 0, 8), dst >> 24 } };
        break;
    }
    return p;
}

bool mach64_fes_init(const Mach64VGAState *s, Mach64Fes *f)
{
    f->cntl = s->regs[SCALE_3D_CNTL];
    if (extract32(f->cntl, 6, 2) != FES_FCN_SCALE) {
        qemu_log_mask(LOG_GUEST_ERROR, "mach64: draw source is off\n");
        return false;
    }
    f->fmt = s->regs[DP_PIX_WIDTH] >> 28;
    f->dst_fmt = s->regs[DP_PIX_WIDTH] & DP_DST_PIX_WIDTH;
    f->yuv = false;
    if (f->dst_fmt == FES_Y8 || f->dst_fmt == FES_AYUV444 ||
        f->dst_fmt == FES_VYUY422 || f->dst_fmt == FES_YVYU422) {
        qemu_log_mask(LOG_UNIMP, "mach64: scaler YUV destination\n");
        return false;
    }
    switch (f->fmt) {
    case FES_CI8:
        /*
         * "Pseudocolor-to-RGB conversion is done via a read of the texture
         * palette" (RAGE XL RRG, DP_PIX_WIDTH), which the 3D RAGE has not.
         */
        if (f->dst_fmt != PIX_WIDTH_8BPP && !mach64_is_xl(s)) {
            qemu_log_mask(LOG_UNIMP, "mach64: scaler palette\n");
            return false;
        }
        f->bypp = 1;
        break;
    case FES_Y8:
        f->yuv = true;
        /* fall through */
    case FES_RGB332:
    case FES_RGB8:
        f->bypp = 1;
        break;
    case FES_VYUY422:
    case FES_YVYU422:
        f->yuv = true;
        /* fall through */
    case FES_RGB1555:
    case FES_RGB565:
    case FES_RGB4444:
        f->bypp = 2;
        break;
    case FES_AYUV444:
        f->yuv = true;
        /* fall through */
    case FES_RGB8888:
        f->bypp = 4;
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mach64: scaler pixel width %x\n",
                      f->fmt);
        return false;
    }
    f->off = s->regs[SCALE_OFF] & 0x00fffff8;
    f->pitch = s->regs[SCALE_PITCH] & 0x1fff;
    f->width = s->regs[SCALE_WIDTH] & 0xfff;
    f->height = s->regs[SCALE_HEIGHT] & 0xfff;
    /*
     * 12 fractional bits above four unused ones; the integer part is 4 bits on
     * the 3D RAGE, 8 on the RAGE PRO (RAGE PRO PRG sec 8.9.2).
     */
    f->x_inc = s->regs[SCALE_X_INC] & 0x00fffff0;
    f->y_inc = s->regs[SCALE_Y_INC] & 0x00fffff0;
    f->x_acc = sextract32(s->regs[SCALE_HACC] & ~0xf, 0, 25);
    f->y_acc = sextract32(s->regs[SCALE_VACC] & ~0xf, 0, 25);
    f->key_fn = (s->regs[CLR_CMP_CNTL] & CLR_CMP_SRC) >> 24 ==
                CLR_CMP_SRC_SCALER ? s->regs[CLR_CMP_CNTL] & CLR_CMP_FN : 0;
    return f->width > 0 && f->height > 0;
}

/*
 * The source of pixel n in row r along the trajectory, in the format of the
 * destination; false when the key keeps the destination pixel dst.  "Two lines
 * of source data are read, and then color expanded to 24 bpp for vertical
 * blending.  The resultant data is then blended horizontally, converted to RGB
 * if necessary and then packed", with 4-bit coefficients (RAGE PRO PRG sec
 * 8.9.1).
 *
 * Without NEAREST_TEX_VIS the key tests "all 4 source pixels" of the blend; a
 * single hit drops the pixel, or the key colour would bleed into the edges.
 * The dither algorithms are not documented: the result is truncated instead.
 */
bool mach64_fes_pixel(const Mach64VGAState *s, const Mach64Fes *f,
                      int n, int r, uint32_t dst, uint32_t *src)
{
    int kx, ky, alpha;
    int x = fes_pos(f->x_acc + n * (int64_t)f->x_inc, f->width, &kx);
    int y = fes_pos(f->y_acc + r * (int64_t)f->y_inc, f->height, &ky);
    FesPix t[4], p, d;

    if ((f->fmt == FES_CI8 && f->dst_fmt == PIX_WIDTH_8BPP) ||
        (f->cntl & FES_PIX_REP)) {
        kx = ky = 0;
    }
    t[0] = fes_fetch(s, f, x, y);
    t[1] = kx ? fes_fetch(s, f, x + 1, y) : t[0];
    t[2] = ky ? fes_fetch(s, f, x, y + 1) : t[0];
    t[3] = !ky ? t[1] : kx ? fes_fetch(s, f, x + 1, y + 1) : t[2];
    if (f->key_fn) {
        if (f->cntl & FES_NEAREST_TEX_VIS) {
            if (fes_keyed(s, f, &t[(kx >= 8) + 2 * (ky >= 8)])) {
                return false;
            }
        } else if (fes_keyed(s, f, &t[0]) || fes_keyed(s, f, &t[1]) ||
                   fes_keyed(s, f, &t[2]) || fes_keyed(s, f, &t[3])) {
            return false;
        }
    }
    t[0] = fes_blend(t[0], &t[2], ky);
    t[1] = fes_blend(t[1], &t[3], ky);
    p = fes_blend(t[0], &t[1], kx);
    if (f->yuv) {
        uint32_t rgb = ati_yuv_to_rgb(p.c[0], p.c[1], p.c[2],
                                      s->regs[DP_PIX_WIDTH] &
                                      DP_CONVERSION_TEMP);

        p.c[0] = extract32(rgb, 16, 8);
        p.c[1] = extract32(rgb, 8, 8);
        p.c[2] = extract32(rgb, 0, 8);
    }

    alpha = f->cntl & FES_TEX_MAP_AEN ? p.c[3] : 0xff;
    d = fes_unpack(f, dst);
    if (extract32(f->cntl, 11, 2) == FES_ALPHA_EN) {
        for (int i = 0; i < 3; i++) {
            int fs = fes_factor(extract32(f->cntl, 16, 3), d.c[i], alpha);
            int fd = fes_factor(extract32(f->cntl, 19, 3), p.c[i], alpha);

            p.c[i] = MIN(fes_mul(p.c[i], fs) + fes_mul(d.c[i], fd), 0xff);
        }
    }
    switch (extract32(s->regs[ALPHA_TST_CNTL], 8, 3)) {     /* ALPHA_DST_SEL */
    case 1:
        p.c[3] = 0xff;
        break;
    case 4:
        p.c[3] = alpha;
        break;
    case 5:
        p.c[3] = 0xff - alpha;
        break;
    case 6:
        p.c[3] = d.c[3];
        break;
    case 7:
        p.c[3] = 0xff - d.c[3];
        break;
    default:
        p.c[3] = 0;
        break;
    }
    *src = fes_pack(f, &p);
    return true;
}

/* SCALE_VACC "is incremented during the scale operation" (RRG p. 6-3). */
void mach64_fes_done(Mach64VGAState *s, const Mach64Fes *f, int rows)
{
    s->regs[SCALE_VACC] = (f->y_acc + rows * (int64_t)f->y_inc) & 0x01fffff0;
}
