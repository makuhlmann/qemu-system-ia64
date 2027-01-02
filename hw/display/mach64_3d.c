/*
 * QEMU ATI Mach64 "3D Rage" emulation - shading and texture mapping
 *
 * Two of the three functions that stand behind draw source 5 of DP_SRC (the
 * third is the scaler, mach64_scaler.c): colour, depth and texture coordinates
 * from interpolators, one texture and on the RAGE PRO and RAGE XL a second one
 * over it, lighting, fog or alpha blending, and the alpha and depth tests.
 * The 2D data path (mach64_2d.c) walks the area and writes the pixels.
 *
 * The guest loads the interpolators itself for a rectangle, line or trapezoid.
 * The RAGE PRO and RAGE XL also have a setup engine that derives them from the
 * three vertices of a triangle.
 *
 * Sources: 264VT/3D RAGE Register Reference RRG-G02700 chapter 6, RAGE XL
 * Register Reference RRG-C04300-C chapter 5, and 3D RAGE SDK-C02700 chapter 4
 * for what the texture functions compute.  The RAGE XL manual leaves out the
 * chapter of the scaler, texture and setup registers.  Where only the X.Org,
 * Mesa and DirectFB drivers show a field or a number format, a comment says
 * so.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include <math.h>
#include "mach64_int.h"
#include "ati_yuv.h"
#include "qemu/log.h"

/* No area without overlap has more pixels than the frame buffer has bytes. */
#define MAX_DRAW_PIXELS         (16 * 1024 * 1024)

/* Against errors of the floats where the setup engine has a whole number. */
#define COLOR_BIAS              (1.0 / 512.0)

/* ---- colour arithmetic ---- */

enum { CH_A, CH_R, CH_G, CH_B, CH_COUNT };

static int mul8(int a, int b)
{
    int t = a * b + 128;

    return (t + (t >> 8)) >> 8;
}

static int sat8(double v)
{
    return v > 0.0 ? MIN(v, 255.0) : 0;
}

static void unpack_argb(uint32_t v, int out[CH_COUNT])
{
    out[CH_A] = v >> 24;
    out[CH_R] = extract32(v, 16, 8);
    out[CH_G] = extract32(v, 8, 8);
    out[CH_B] = extract32(v, 0, 8);
}

static uint32_t pack_argb(const int c[CH_COUNT])
{
    return (uint32_t)c[CH_A] << 24 | c[CH_R] << 16 | c[CH_G] << 8 | c[CH_B];
}

/* The functions of the depth and alpha tests (RAGE XL RRG Z_CNTL). */
static bool compare(unsigned fn, int a, int b)
{
    switch (fn) {
    case 0:  return false;
    case 1:  return a < b;
    case 2:  return a <= b;
    case 3:  return a == b;
    case 4:  return a >= b;
    case 5:  return a > b;
    case 6:  return a != b;
    default: return true;
    }
}

/* SCALE_PIX_EXPAND: zero extend, or repeat the high bits down. */
static uint32_t expand(const Mach64Draw3D *d, uint32_t v, int pos, int bits)
{
    uint32_t c = extract32(v, pos, bits) << (8 - bits);

    if (d->cntl & FES_PIX_EXPAND) {
        c |= c >> bits;
        c |= c >> (2 * bits);
    }
    return c;
}

/* ---- textures ---- */

static uint32_t tex_le(const Mach64Draw3D *d, int64_t addr, int n)
{
    return addr <= (int64_t)d->vram_size - n ? ldn_le_p(d->vram + addr, n) : 0;
}

/* A pixel of a format without YUV as aRGB; an alpha it does not have is 0. */
static uint32_t rgb_pixel(const Mach64Draw3D *d, unsigned fmt, uint32_t raw)
{
    switch (fmt) {
    case FES_CI8:
        /* The same width as the destination: the index stays an index. */
        return d->dst_fmt == FES_CI8 ? raw * 0x010101 :
               d->s->tex_palette[raw] | 0xff000000;
    case FES_RGB1555:
        return (raw & 0x8000 ? 0xff000000 : 0) | expand(d, raw, 10, 5) << 16 |
               expand(d, raw, 5, 5) << 8 | expand(d, raw, 0, 5);
    case FES_RGB565:
        return expand(d, raw, 11, 5) << 16 | expand(d, raw, 5, 6) << 8 |
               expand(d, raw, 0, 5);
    case FES_RGB332:
        return expand(d, raw, 5, 3) << 16 | expand(d, raw, 2, 3) << 8 |
               expand(d, raw, 0, 2);
    case FES_RGB4444:
        return expand(d, raw, 12, 4) << 24 | expand(d, raw, 8, 4) << 16 |
               expand(d, raw, 4, 4) << 8 | expand(d, raw, 0, 4);
    case FES_RGB8:
        return raw * 0x010101;
    default:
        return raw;
    }
}

/*
 * The texel (u, v) of a map as aRGB.  *key gets what the colour compare sees:
 * the texel before its expansion, as in the scaler (fes_keyed()).  A format
 * without alpha has an alpha of 0 there as well.
 */
static uint32_t texel(const Mach64Draw3D *d, const Mach64Texture *t, int level,
                      int u, int v, uint32_t *key)
{
    int lw = MAX(t->log2_width - level, 0);
    int lh = MAX(t->log2_height - level, 0);
    int width = 1 << lw, height = 1 << lh;
    int sign = d->cntl & FES_APPLE_YUV ? 0x80 : 0;
    int64_t line;
    uint32_t raw, uv;

    u = t->clamp_s ? MIN(MAX(u, 0), width - 1) : u & (width - 1);
    v = t->clamp_t ? MIN(MAX(v, 0), height - 1) : v & (height - 1);
    line = t->offset[level] + ((int64_t)v << lw) * t->bypp;
    raw = tex_le(d, line + u * t->bypp, t->bypp);
    *key = raw;

    switch (t->fmt) {
    case FES_CI8:
        if (t->ci4_shift >= 0) {
            raw = t->ci4_index << 4 | extract32(raw, t->ci4_shift, 4);
        }
        return rgb_pixel(d, FES_CI8, raw);
    case FES_Y8:
        *key = raw << 16 | 0x8080;
        break;
    case FES_VYUY422:                           /* bytes Y0 U Y1 V */
        uv = tex_le(d, line + (u & ~1) * 2, 4);
        *key = extract32(raw, 0, 8) << 16 | extract32(uv, 8, 8) << 8 |
               extract32(uv, 24, 8);
        break;
    case FES_YVYU422:                           /* bytes U Y0 V Y1 */
        uv = tex_le(d, line + (u & ~1) * 2, 4);
        *key = extract32(raw, 8, 8) << 16 | extract32(uv, 0, 8) << 8 |
               extract32(uv, 16, 8);
        break;
    case FES_AYUV444:
        *key = raw & 0xffffff;
        break;
    default:
        return rgb_pixel(d, t->fmt, raw);
    }
    *key ^= t->fmt == FES_Y8 ? 0 : sign << 8 | sign;
    return (t->fmt == FES_AYUV444 ? raw & 0xff000000 : 0) |
           ati_yuv_to_rgb(extract32(*key, 16, 8), extract32(*key, 8, 8),
                          extract32(*key, 0, 8),
                          d->s->regs[DP_PIX_WIDTH] & DP_CONVERSION_TEMP);
}

/*
 * A coordinate in 1/256 of a texel; the limit also takes a NaN.  The small
 * addition keeps a sum on the edge of a texel which the rounding of the
 * gradients puts just below it.
 */
static int tex_fixed(double v)
{
    return v > -4194304.0 ? floor(MIN(v, 4194304.0) * 256.0 + 0.001) : 0;
}

static bool keyed(const Mach64Draw3D *d, uint32_t key)
{
    bool equal = !((key ^ d->key_clr) & d->key_msk & 0xffffff);

    return d->key_fn == CLR_CMP_FN_TRUE ||
           (d->key_fn == CLR_CMP_FN_EQUAL && equal) ||
           (d->key_fn == CLR_CMP_FN_NOT_EQUAL && !equal);
}

/*
 * One map at the coordinates (s, v), where 1.0 is the whole map.  False hides
 * the pixel: the colour key looks at the nearest texel with NEAREST_TEX_VIS
 * and at all that take part without it, and the alpha mask at the nearest.
 */
static bool tex_level(const Mach64Draw3D *d, const Mach64Texture *t, int level,
                      bool bilinear, double s, double v, int out[CH_COUNT])
{
    int u0 = tex_fixed(s * (1 << MAX(t->log2_width - level, 0)));
    int v0 = tex_fixed(v * (1 << MAX(t->log2_height - level, 0)));
    int nearest, x, y, fx, fy, c[4][CH_COUNT];
    uint32_t key[4];

    if (!bilinear) {
        unpack_argb(texel(d, t, level, u0 >> 8, v0 >> 8, &key[0]), out);
        return t->secondary || !d->key_fn || !keyed(d, key[0]);
    }
    u0 -= 128;
    v0 -= 128;
    x = u0 >> 8;
    y = v0 >> 8;
    fx = u0 & 0xff;
    fy = v0 & 0xff;
    nearest = (fx >= 128) + 2 * (fy >= 128);
    for (int i = 0; i < 4; i++) {
        unpack_argb(texel(d, t, level, x + (i & 1), y + (i >> 1), &key[i]),
                    c[i]);
    }
    if (d->key_fn && !t->secondary) {
        for (int i = 0; i < 4; i++) {
            bool used = (i & 1 ? fx : 1) && (i & 2 ? fy : 1);

            if ((d->cntl & FES_NEAREST_TEX_VIS ? i == nearest : used) &&
                keyed(d, key[i])) {
                return false;
            }
        }
    }
    for (int i = 0; i < CH_COUNT; i++) {
        int top = c[0][i] * (256 - fx) + c[1][i] * fx;
        int bottom = c[2][i] * (256 - fx) + c[3][i] * fx;

        out[i] = (top * (256 - fy) + bottom * fy + 0x8000) >> 16;
    }
    if (d->amask && !t->secondary) {
        out[CH_A] = c[nearest][CH_A];
    }
    return true;
}

/*
 * The colour of a texture.  stride is the step in texels of the largest map
 * between two pixels: a larger one than 1 + LOD_BIAS / 16 changes to the next
 * smaller map (SDK-C02700 p. 4-3).  *blend gets the distance to the nearest
 * map when the function asks for it, or stays.
 */
static bool tex_sample(const Mach64Draw3D *d, const Mach64Texture *t, double s,
                       double v, double stride, int out[CH_COUNT], int *blend)
{
    double lod = stride > t->threshold ? log2(stride / t->threshold) : 0.0;
    int level, next[CH_COUNT];

    if (lod <= 0.0) {
        /*
         * "If the minification mode is either of the 2x2 blending modes, then
         * NO pixels will be drawn during magnification" without
         * BILINEAR_TEX_EN (3D RAGE RRG p. 6-6).  Mesa draws with this pair of
         * modes on the RAGE PRO.
         */
        if (!t->mag_2x2 && (t->min & 2) && !d->xl) {
            return false;
        }
        return tex_level(d, t, 0, t->mag_2x2, s, v, out);
    }
    if (!t->mipmap) {
        return tex_level(d, t, 0, t->min & 2, s, v, out);
    }
    lod = MIN(lod, t->log2_size);
    level = ceil(lod);
    switch (t->min) {
    case 1:                     /* between the two closest maps */
        if (!tex_level(d, t, level, false, s, v, next) ||
            !tex_level(d, t, level - 1, false, s, v, out)) {
            return false;
        }
        for (int i = 0; i < CH_COUNT; i++) {
            out[i] += lrint((next[i] - out[i]) * (lod - (level - 1)));
        }
        return true;
    case 3:                     /* in the next to nearest map */
        *blend = (level - lod) * 255.0;
        level--;
        break;
    }
    return tex_level(d, t, level, t->min & 2, s, v, out);
}

static bool tex_fetch(const Mach64Draw3D *d, const Mach64Texture *t,
                      const double *at, int out[CH_COUNT], int *blend)
{
    const double *c = at + t->attr, *dx = d->dx + t->attr;
    const double *dy = d->dy + t->attr;
    double w = c[2] != 0.0 ? 1.0 / c[2] : 1.0;
    double s = c[0] * w, v = c[1] * w, stride = 0.0;

    if (t->need_lod) {
        double wide = w * (1 << t->log2_width);
        double high = w * (1 << t->log2_height);

        stride = MAX(MAX(fabs((dx[0] - s * dx[2]) * wide),
                         fabs((dy[0] - s * dy[2]) * wide)),
                     MAX(fabs((dx[1] - v * dx[2]) * high),
                         fabs((dy[1] - v * dy[2]) * high)));
    }
    return tex_sample(d, t, s, v, stride, out, blend);
}

/* ---- pixels ---- */

/*
 * SRC_3D_SEL: the source pixel comes from the host "rather than" from the
 * interpolators or the texture.  It is at bit 0 of its doubleword and has the
 * width of DP_SCALE_PIX_WIDTH (RAGE XL RRG HOST_DATA).  False: keyed out.
 */
static bool host_texel(const Mach64Draw3D *d, uint32_t host,
                       int out[CH_COUNT])
{
    uint32_t raw = extract32(host, 0, d->host_fmt == FES_RGB8888 ? 32 :
                             d->host_fmt == FES_CI8 ||
                             d->host_fmt == FES_RGB332 ||
                             d->host_fmt == FES_RGB8 ? 8 : 16);

    if (d->textured && keyed(d, raw)) {
        return false;
    }
    unpack_argb(rgb_pixel(d, d->host_fmt, raw), out);
    return true;
}

/*
 * The second texture over the first, "compositing" (SDK-C02700 p. 4-2).  The
 * alpha stays that of the first.
 */
static void composite(const Mach64Draw3D *d, const int second[CH_COUNT],
                      int c[CH_COUNT])
{
    for (int i = CH_R; i <= CH_B; i++) {
        switch (d->comp_fn) {
        case 0:
            if (d->tex_cntl & TEX_COMP_ALPHA) {
                c[i] = mul8(c[i], 255 - second[CH_A]) +
                       mul8(second[i], second[CH_A]);
            } else {
                int f = extract32(d->tex_cntl, TEX_COMP_FACTOR_SHIFT, 4);

                c[i] = (c[i] * (16 - f) + second[i] * f) >> 4;
            }
            break;
        case 1:
            c[i] = mul8(c[i], second[i]);
            break;
        }
    }
}

/*
 * COMPOSITE_SHADOW: the specular colour where the second map has the number of
 * the primitive, and 0 elsewhere (RAGE XL RRG p. 5-20).
 */
static void shadow(const Mach64Draw3D *d, const double *at,
                   const int specular[CH_COUNT], int out[CH_COUNT])
{
    const Mach64Texture *t = &d->tex[1];
    double w = at[t->attr + 2] != 0.0 ? 1.0 / at[t->attr + 2] : 1.0;
    uint32_t mask = MAKE_64BIT_MASK(0, t->bypp * 8), raw;

    texel(d, t, 0,
          tex_fixed(at[t->attr] * w * (1 << t->log2_width)) >> 8,
          tex_fixed(at[t->attr + 1] * w * (1 << t->log2_height)) >> 8, &raw);
    memset(out, 0, CH_COUNT * sizeof(*out));
    if (!((raw ^ d->s->regs[COMPOSITE_SHADOW_ID]) & mask)) {
        memcpy(out, specular, CH_COUNT * sizeof(*out));
    }
}

static int blend_factor(const Mach64Draw3D *d, unsigned code, int other,
                        int alpha, int dst_alpha)
{
    switch (code) {
    case 0:  return 0;
    case 2:  return other;
    case 3:  return 255 - other;
    case 4:  return alpha;
    case 5:  return 255 - alpha;
    case 6:  return d->xl ? dst_alpha : 255;    /* only in Mesa and X.Org */
    case 7:  return d->xl ? 255 - dst_alpha : 255;
    default: return 255;
    }
}

static void unpack_dst(const Mach64Draw3D *d, uint32_t v, int out[CH_COUNT])
{
    switch (d->dst_fmt) {
    case PIX_WIDTH_15BPP:
        out[CH_A] = v & 0x8000 ? 255 : 0;
        out[CH_R] = expand(d, v, 10, 5);
        out[CH_G] = expand(d, v, 5, 5);
        out[CH_B] = expand(d, v, 0, 5);
        break;
    case PIX_WIDTH_16BPP:
        out[CH_A] = 255;
        out[CH_R] = expand(d, v, 11, 5);
        out[CH_G] = expand(d, v, 5, 6);
        out[CH_B] = expand(d, v, 0, 5);
        break;
    case FES_RGB4444:
        out[CH_A] = expand(d, v, 12, 4);
        out[CH_R] = expand(d, v, 8, 4);
        out[CH_G] = expand(d, v, 4, 4);
        out[CH_B] = expand(d, v, 0, 4);
        break;
    case FES_RGB332:
        out[CH_A] = 255;
        out[CH_R] = expand(d, v, 5, 3);
        out[CH_G] = expand(d, v, 2, 3);
        out[CH_B] = expand(d, v, 0, 2);
        break;
    case PIX_WIDTH_8BPP:
    case FES_RGB8:
        out[CH_A] = 255;
        out[CH_R] = out[CH_G] = out[CH_B] = v;
        break;
    default:
        unpack_argb(v, out);
        break;
    }
}

static uint32_t pack_dst(Mach64Draw3D *d, const int c[CH_COUNT], int x, int y)
{
    uint32_t v = ati_reduce(&d->reduce, d->dst_fmt, pack_argb(c), x, y);

    switch (d->dst_fmt) {
    case PIX_WIDTH_15BPP:
        return (v >> 16 & 0x8000) | (v >> 9 & 0x7c00) | (v >> 6 & 0x3e0) |
               (v >> 3 & 0x1f);
    case PIX_WIDTH_16BPP:
        return (v >> 8 & 0xf800) | (v >> 5 & 0x7e0) | (v >> 3 & 0x1f);
    case FES_RGB4444:
        return (v >> 16 & 0xf000) | (v >> 12 & 0xf00) | (v >> 8 & 0xf0) |
               (v >> 4 & 0xf);
    case FES_RGB332:
        return (v >> 16 & 0xe0) | (v >> 11 & 0x1c) | (v >> 6 & 3);
    case PIX_WIDTH_8BPP:
    case FES_RGB8:              /* "Green channel is used on writes" */
        return v >> 8 & 0xff;
    default:
        return v;
    }
}

/* The values of the interpolators at a pixel. */
static void interpolate(Mach64Draw3D *d, int x, int y, double at[AT_COUNT])
{
    int i = x - d->x0, j = y - d->y0;

    if (j != d->row || !d->row_valid) {
        for (int k = 0; k < d->attrs; k++) {
            d->at_row[k] = d->at[k] + d->dy[k] * j;
        }
        d->row = j;
        d->row_valid = true;
    }
    for (int k = 0; k < d->attrs; k++) {
        at[k] = d->at_row[k] + d->dx[k] * i;
    }
    if (d->quadratic) {
        for (int k = 0; k < 2; k++) {
            at[AT_TEX0 + k] += d->dxx[k] * (i * (i - 1.0) / 2) +
                               d->dyy[k] * (j * (j - 1.0) / 2) +
                               d->dxy[k] * ((double)i * j);
        }
    }
}

/* False when the depth buffer hides the pixel. */
static bool depth_test(Mach64Draw3D *d, int x, int y, double z)
{
    int64_t addr = d->z_offset + ((int64_t)y * d->z_pitch + x) * 2;

    if (addr < 0 || addr > (int64_t)d->vram_size - 2) {
        return false;
    }
    d->z_addr = addr;
    d->z_new = z > 0.0 ? MIN(z, 65535.0) : 0;
    return compare(extract32(d->z_cntl, 4, 3), d->z_new,
                   lduw_le_p(d->vram + addr));
}

/*
 * The source pixel for (x, y) in the format of the destination, whose pixel is
 * dst; false when a test keeps that.  host is the pixel from the host data and
 * src_2d that of the blit source, for the settings that use them.
 */
bool mach64_3d_pixel(Mach64Draw3D *d, int x, int y, uint32_t dst,
                     uint32_t host, uint32_t src_2d, uint32_t *src)
{
    int color[CH_COUNT], specular[CH_COUNT], c[CH_COUNT], old[CH_COUNT];
    int texel_alpha = 255, alpha, trilinear = -1;
    double at[AT_COUNT];

    if (--d->budget < 0) {
        return false;
    }
    interpolate(d, x, y, at);
    if (d->z_from_2d) {     /* "2D source + Z interpolator" (RAGE XL RRG) */
        at[AT_Z] += src_2d & 0xffff;
    }
    if ((d->z_cntl & Z_EN) && !depth_test(d, x, y, at[AT_Z])) {
        return false;
    }
    for (int i = 0; i < CH_COUNT; i++) {
        color[i] = sat8(at[AT_COLOR + i]);
        specular[i] = i == CH_A ? 0 : sat8(at[AT_SPECULAR + i - CH_R]);
    }
    memcpy(c, color, sizeof(c));
    alpha = color[CH_A];
    if (d->from_host && !host_texel(d, host, c)) {
        return false;
    }

    if (d->textured) {
        bool decal = d->light == 2;
        int second[CH_COUNT] = { 0 };

        if (!d->from_host && !tex_fetch(d, &d->tex[0], at, c, &trilinear)) {
            return false;
        }
        if (d->textures > 1) {
            int unused;

            if (d->shadow) {
                shadow(d, at, specular, second);
            } else if (!tex_fetch(d, &d->tex[1], at, second, &unused)) {
                return false;
            }
            composite(d, second, c);
        }
        if (d->map_alpha) {
            texel_alpha = c[CH_A];
            if (d->amask) {
                bool set = texel_alpha & 1;

                if (!(d->cntl & FES_TEX_AMASK_MODE)) {
                    if (!set) {
                        return false;
                    }
                    texel_alpha = alpha;
                } else {
                    texel_alpha = set ? 255 : alpha;
                }
            }
            if (!decal) {
                alpha = d->alpha_cntl & ALPHA_MOD_MSB ?
                        mul8(alpha, texel_alpha) : texel_alpha;
            }
        }
        for (int i = CH_R; i <= CH_B; i++) {
            int in = d->override ? color[i] : c[i];

            switch (d->light) {
            case 1:
                in = mul8(in, color[i]);
                break;
            case 2:
                in = mul8(in, texel_alpha) + mul8(color[i], 255 - texel_alpha);
                break;
            }
            if (d->textures > 1 && d->comp_fn == 2) {
                in += second[i];
            }
            if (d->alpha_cntl & SPECULAR_LIGHT_EN) {
                in += specular[i];
            }
            c[i] = MIN(in, 255);
        }
    }

    if ((d->alpha_cntl & ALPHA_TST_EN) &&
        !compare(extract32(d->alpha_cntl, 4, 3),
                 d->alpha_cntl & ALPHA_TST_SRC_SEL ? alpha : texel_alpha,
                 extract32(d->alpha_cntl, 16, 8))) {
        return false;
    }

    unpack_dst(d, dst, old);
    if (d->blend) {
        int fs, fd, other[CH_COUNT];

        if (trilinear >= 0 && d->blend == FES_ALPHA_EN) {
            alpha = trilinear;
        }
        memcpy(other, old, sizeof(other));
        if (d->blend == FES_FOG_EN) {
            unpack_argb(d->s->regs[DP_FRGD_CLR], other);
        }
        for (int i = CH_R; i <= CH_B; i++) {
            fs = blend_factor(d, extract32(d->cntl, 16, 3), other[i], alpha,
                              old[CH_A]);
            fd = blend_factor(d, extract32(d->cntl, 19, 3), c[i], alpha,
                              old[CH_A]);
            if (d->saturate) {
                fs = MIN(alpha, 255 - old[CH_A]);
            }
            if (d->signed_dst) {
                int v = (int8_t)other[i];

                v = mul8(c[i], fs) + (v < 0 ? -mul8(-v, fd) : mul8(v, fd));
                c[i] = MIN(MAX(v, 0), 255);
            } else {
                c[i] = MIN(mul8(c[i], fs) + mul8(other[i], fd), 255);
            }
        }
    }

    switch (extract32(d->alpha_cntl, 8, 3)) {   /* ALPHA_DST_SEL */
    case 1:
        c[CH_A] = 255;
        break;
    case 4:
        c[CH_A] = alpha;
        break;
    case 5:
        c[CH_A] = 255 - alpha;
        break;
    case 6:
        c[CH_A] = old[CH_A];
        break;
    case 7:
        c[CH_A] = 255 - old[CH_A];
        break;
    default:
        c[CH_A] = 0;
        break;
    }
    *src = pack_dst(d, c, x, y);
    return true;
}

/* The pixel that the last test let through goes to the frame buffer. */
void mach64_3d_written(Mach64Draw3D *d)
{
    if ((d->z_cntl & Z_EN) && (d->z_cntl & Z_MASK)) {
        stw_le_p(d->vram + d->z_addr, d->z_new);
        d->z_first = MIN(d->z_first, d->z_addr);
        d->z_last = MAX(d->z_last, d->z_addr);
    }
}

void mach64_3d_done(Mach64Draw3D *d)
{
    if (d->z_first <= d->z_last) {
        memory_region_set_dirty(&d->s->vga.vram, d->z_first,
                                d->z_last + 2 - d->z_first);
        d->z_first = d->vram_size;
        d->z_last = -1;
    }
}

/* ---- the state of a draw ---- */

static bool tex_format(Mach64Texture *t, unsigned fmt)
{
    t->fmt = fmt;
    switch (fmt) {
    case FES_CI8:
    case FES_RGB332:
    case FES_Y8:
    case FES_RGB8:
        t->bypp = 1;
        return true;
    case FES_RGB1555:
    case FES_RGB565:
    case FES_VYUY422:
    case FES_YVYU422:
    case FES_RGB4444:
        t->bypp = 2;
        return true;
    case FES_RGB8888:
    case FES_AYUV444:
        t->bypp = 4;
        return true;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mach64: texture pixel width %x\n",
                      fmt);
        return false;
    }
}

static int ci4_shift(bool low, bool high)
{
    return high ? 4 : low ? 0 : -1;
}

/*
 * TEX_n_OFFSET points at the map of 2^n texels, so TEX_SIZE selects the
 * largest one, and the others follow it down (3D RAGE RRG p. 6-8).  A map has
 * no padding: TEX_PITCH is its width.
 */
static bool tex_init(const Mach64VGAState *s, Mach64Draw3D *d)
{
    Mach64Texture *t = &d->tex[0];
    uint32_t size = s->regs[TEX_SIZE_PITCH], dp = s->regs[DP_PIX_WIDTH];

    if (!tex_format(t, dp >> 28)) {
        return false;
    }
    t->attr = AT_TEX0;
    t->log2_width = MIN(extract32(size, 0, 4), TEX_MAX_LOG2);
    t->log2_size = MIN(extract32(size, 4, 4), TEX_MAX_LOG2);
    t->log2_height = MIN(extract32(size, 8, 4), TEX_MAX_LOG2);
    for (int i = 0; i <= t->log2_size; i++) {
        t->offset[i] = s->regs[TEX_0_OFFSET + t->log2_size - i] & 0xffffff;
    }
    t->mipmap = !(d->cntl & FES_MIP_MAP_DISABLE);
    t->mag_2x2 = d->cntl & FES_BILINEAR_TEX_EN;
    t->min = extract32(d->cntl, 26, 2);
    t->clamp_s = d->tex_cntl & TEX_CLAMP_S;
    t->clamp_t = d->tex_cntl & TEX_CLAMP_T;
    t->threshold = 1.0 + extract32(d->tex_cntl, 0, 4) / 16.0;
    t->ci4_shift = d->xl ? ci4_shift(dp & DP_CI4_RGB_LOW, dp & DP_CI4_RGB_HIGH)
                         : -1;
    t->ci4_index = extract32(dp, 20, 4);
    d->textures = 1;

    if (d->tex_cntl & TEX_COMPOSITE) {
        t = &d->tex[1];
        if (!tex_format(t, extract32(dp, 4, 4))) {
            return false;
        }
        t->secondary = true;
        t->attr = AT_TEX1;
        t->log2_width = MIN(extract32(size, 16, 4), TEX_MAX_LOG2);
        t->log2_size = MIN(extract32(size, 20, 4), TEX_MAX_LOG2);
        t->log2_height = MIN(extract32(size, 24, 4), TEX_MAX_LOG2);
        t->offset[0] = s->regs[SECONDARY_TEX_OFFSET] & 0xffffff;
        t->mag_2x2 = d->tex_cntl & TEX_COMP_MAG_2X2;
        t->min = d->tex_cntl & TEX_COMP_MIN_2X2 ? 2 : 0;
        t->clamp_s = d->tex_cntl & TEX_SEC_CLAMP_S;
        t->clamp_t = d->tex_cntl & TEX_SEC_CLAMP_T;
        t->threshold = 1.0;
        t->ci4_shift = ci4_shift(d->alpha_cntl & COMPOSITE_CI4_RGB_LOW,
                                 d->alpha_cntl & COMPOSITE_CI4_RGB_HIGH);
        t->ci4_index = extract32(d->alpha_cntl, 24, 4);
        d->comp_fn = extract32(d->tex_cntl, 9, 2);
        d->shadow = d->comp_fn == 2 && (d->alpha_cntl & COMPOSITE_SHADOW);
        d->textures = 2;
    }
    for (int i = 0; i < d->textures; i++) {
        t = &d->tex[i];
        t->need_lod = t->mipmap || (bool)(t->min & 2) != t->mag_2x2;
    }
    if (d->tex_cntl & TEX_SRC_AGP) {
        /* 1002:4752 is a PCI part. */
        qemu_log_mask(LOG_GUEST_ERROR, "mach64: texture in AGP memory\n");
        return false;
    }
    if (d->tex_cntl & (TEX_VQ | TEX_COMP_VQ)) {
        /* No document says where the code book is. */
        qemu_log_mask(LOG_UNIMP, "mach64: VQ texture\n");
        return false;
    }
    if (d->tex_cntl & (TEX_TILING | TEX_COMP_TILING)) {
        qemu_log_mask(LOG_UNIMP, "mach64: tiled texture\n");
    }
    return true;
}

/* False leaves the engine without a source: it draws nothing. */
bool mach64_3d_init(Mach64VGAState *s, Mach64Draw3D *d)
{
    memset(d, 0, sizeof(*d));
    d->s = s;
    d->xl = mach64_is_xl(s);
    d->vram = s->vga.vram_ptr;
    d->vram_size = s->vga.vram_size;
    d->budget = MAX_DRAW_PIXELS;
    d->cntl = s->regs[SCALE_3D_CNTL];
    d->dst_fmt = s->regs[DP_PIX_WIDTH] & DP_DST_PIX_WIDTH;
    if (d->dst_fmt == FES_Y8 || d->dst_fmt == FES_AYUV444 ||
        d->dst_fmt == FES_VYUY422 || d->dst_fmt == FES_YVYU422 ||
        d->dst_fmt == PIX_WIDTH_1BPP || d->dst_fmt == PIX_WIDTH_24BPP) {
        qemu_log_mask(LOG_UNIMP, "mach64: 3D to pixel width %x\n", d->dst_fmt);
        return false;
    }
    /* The 3D RAGE has none of the three registers. */
    if (d->xl) {
        d->tex_cntl = s->regs[TEX_CNTL];
        d->alpha_cntl = s->regs[ALPHA_TST_CNTL];
    }
    d->host_fmt = s->regs[DP_PIX_WIDTH] >> 28;
    d->from_host = d->cntl & FES_SRC_3D_SEL;
    if (d->from_host &&
        (d->host_fmt == FES_Y8 || d->host_fmt == FES_AYUV444 ||
         d->host_fmt == FES_VYUY422 || d->host_fmt == FES_YVYU422)) {
        qemu_log_mask(LOG_UNIMP, "mach64: 3D source from host data of pixel "
                      "width %x\n", d->host_fmt);
        return false;
    }

    d->attrs = AT_TEX0;
    d->textured = extract32(d->cntl, 6, 2) == FES_FCN_TEXTURE;
    if (d->textured) {
        d->key_fn = (s->regs[CLR_CMP_CNTL] & CLR_CMP_SRC) >> 24 ==
                    CLR_CMP_SRC_SCALER ? s->regs[CLR_CMP_CNTL] & CLR_CMP_FN : 0;
        d->key_clr = s->regs[CLR_CMP_CLR];
        d->key_msk = s->regs[CLR_CMP_MSK];
        d->map_alpha = d->cntl & FES_TEX_MAP_AEN;
        d->amask = d->map_alpha && (d->cntl & FES_TEX_AMASK_AEN);
        d->light = extract32(d->cntl, 22, 2);
        if (!tex_init(s, d)) {
            return false;
        }
        d->attrs = d->textures > 1 ? AT_COUNT : AT_TEX1;
    }

    d->z_cntl = s->regs[Z_CNTL];
    d->z_offset = extract32(s->regs[Z_OFF_PITCH], 0, 20) * 8;
    d->z_pitch = extract32(s->regs[Z_OFF_PITCH], 22, 10) * 8;
    d->z_first = d->vram_size;
    d->z_last = -1;
    d->z_from_2d = (d->z_cntl & Z_EN) && (d->z_cntl & Z_SRC_2D);

    d->blend = extract32(d->cntl, 11, 2);
    /*
     * Bit 13 is COLOR_OVERRIDE on the 3D RAGE.  Mesa uses it on the RAGE PRO
     * for the source factor min(As, 1 - Ad).
     */
    if (d->cntl & FES_COLOR_OVERRIDE) {
        d->override = !d->xl && d->map_alpha;
        d->saturate = d->xl;
    }
    /*
     * "When alpha blending, assume that the destination is a signed value and
     * clamp the results accordingly.  This mode is used for MPEG motion
     * compensation" (3D RAGE RRG SCALE_3D_CNTL).  There the destination holds
     * the differences to the predicted picture, which is the source, and the
     * sum is a picture: the result is taken to be without a sign.
     */
    d->signed_dst = d->blend == FES_ALPHA_EN &&
                    (d->cntl & FES_SIGNED_DST_CLAMP);
    if (d->blend == FES_FOG_EN && (d->alpha_cntl & FOG_TABLE_EN)) {
        /* No document names the registers that load the table. */
        qemu_log_mask(LOG_UNIMP, "mach64: fog table\n");
    }
    /* That DITHER_INIT also stops the table is a rule of the RAGE 128. */
    ati_reduce_init(&d->reduce, d->cntl & FES_ROUND_EN &&
                    !(d->cntl & FES_DITHER_EN),
                    d->cntl & FES_DITHER_EN, d->cntl & FES_DITHER_TABLE,
                    d->cntl & FES_DITHER_INIT, false);
    return true;
}

/* ---- interpolators that the guest loads ---- */

/* S.8.12 and S.16.12, above four and three unused bits. */
static double reg_color(const Mach64VGAState *s, unsigned reg)
{
    return sextract32(s->regs[mach64_reg_canonical(reg)] & ~0xfu, 0, 25) /
           65536.0;
}

static double reg_depth(const Mach64VGAState *s, unsigned reg)
{
    return (int32_t)(s->regs[reg] & ~7u) / 32768.0;
}

/* S.11.16 and S.10.16 texels of a map that is 1024 wide (3D RAGE RRG p. 6-8) */
static double reg_texel(const Mach64VGAState *s, unsigned reg, int bits)
{
    return sextract32(s->regs[mach64_reg_canonical(reg)], 0, bits) /
           67108864.0;
}

/*
 * S, T and W of the RAGE PRO: 1.0 is 2^24 before the exponent, of which
 * STW_EXP holds one byte each.  This is from the DirectFB driver, which has no
 * use for other exponents than 0 and, for W, 1.
 */
static double reg_stw(const Mach64VGAState *s, unsigned reg, uint32_t exp,
                      int which)
{
    return ldexp((int32_t)s->regs[mach64_reg_canonical(reg)],
                 sextract32(exp, which * 8, 8) - 24);
}

static void load_stw(const Mach64VGAState *s, Mach64Draw3D *d, int attr,
                     unsigned s_x, unsigned w_x, unsigned t_x, uint32_t exp)
{
    const unsigned first[3] = { s_x, t_x, w_x };

    for (int i = 0; i < 3; i++) {
        d->dx[attr + i] = reg_stw(s, first[i], exp, i);
        d->dy[attr + i] = reg_stw(s, first[i] + 1, exp, i);
        d->at[attr + i] = reg_stw(s, first[i] + 2, exp, i);
    }
}

/*
 * Start a rectangle, line or trapezoid at (x, y).  The increments are for
 * steps in the direction of DST_X_DIR and DST_Y_DIR, xs and ys.
 */
void mach64_3d_start(Mach64Draw3D *d, int x, int y, int xs, int ys)
{
    static const uint8_t color[CH_COUNT] = {
        ALPHA_X_INC, RED_X_INC, GREEN_X_INC, BLUE_X_INC,
    };
    const Mach64VGAState *s = d->s;

    d->x0 = x;
    d->y0 = y;
    d->row_valid = false;
    for (int i = 0; i < CH_COUNT; i++) {
        d->dx[AT_COLOR + i] = reg_color(s, color[i]);
        d->dy[AT_COLOR + i] = reg_color(s, color[i] + 1);
        d->at[AT_COLOR + i] = reg_color(s, color[i] + 2);
    }
    d->dx[AT_Z] = reg_depth(s, Z_X_INC);
    d->dy[AT_Z] = reg_depth(s, Z_X_INC + 1);
    d->at[AT_Z] = reg_depth(s, Z_X_INC + 2);

    if (!d->xl) {
        for (int i = 0; d->textured && i < 2; i++) {
            unsigned reg = i ? T_X_INC2 : S_X_INC2;

            d->dxx[i] = reg_texel(s, reg, 27);
            d->dyy[i] = reg_texel(s, reg + 1, 27);
            d->dxy[i] = reg_texel(s, reg + 2, 27) * xs * ys;
            d->dx[AT_TEX0 + i] = reg_texel(s, reg + 3, 28);
            d->dy[AT_TEX0 + i] = reg_texel(s, reg + 4, 28);
            d->at[AT_TEX0 + i] = extract32(s->regs[reg + 5], 5, 21) /
                                 2097152.0;
            /* The sums below count from the first pixel whatever the way. */
            if (xs < 0) {
                d->dx[AT_TEX0 + i] -= d->dxx[i];
            }
            if (ys < 0) {
                d->dy[AT_TEX0 + i] -= d->dyy[i];
            }
        }
        d->quadratic = d->textured;
        d->at[AT_TEX0 + 2] = 1.0;
    } else {
        for (int i = 0; i < 3; i++) {
            d->dx[AT_SPECULAR + i] = reg_color(s, SPECULAR_RED_X_INC + i * 3);
            d->dy[AT_SPECULAR + i] = reg_color(s, SPECULAR_RED_X_INC + i * 3 +
                                               1);
            d->at[AT_SPECULAR + i] = reg_color(s, SPECULAR_RED_X_INC + i * 3 +
                                               2);
        }
        load_stw(s, d, AT_TEX0, S_X_INC, W_X_INC, T_X_INC, s->regs[STW_EXP]);
        if (d->tex_cntl & TEX_SECONDARY_STW) {
            load_stw(s, d, AT_TEX1, SECONDARY_S_X_INC, SECONDARY_S_X_INC + 3,
                     SECONDARY_S_X_INC + 6, s->regs[SECONDARY_STW_EXP]);
        } else {
            for (int i = 0; i < 3; i++) {
                d->dx[AT_TEX1 + i] = d->dx[AT_TEX0 + i];
                d->dy[AT_TEX1 + i] = d->dy[AT_TEX0 + i];
                d->at[AT_TEX1 + i] = d->at[AT_TEX0 + i];
            }
        }
    }
    for (int i = 0; i < AT_COUNT; i++) {
        d->dx[i] *= xs;
        d->dy[i] *= ys;
    }
}

/* ---- the setup engine ---- */

/* The vertex registers from VERTEX_n_S, and where the next vertex starts. */
enum { VTX_S, VTX_T, VTX_W, VTX_SPEC_ARGB, VTX_Z, VTX_ARGB, VTX_X_Y };
#define VTX_STRIDE              8

static uint32_t vtx_reg(const Mach64VGAState *s, int n, int what)
{
    return s->setup[n * VTX_STRIDE + what];
}

static double vtx_float(uint32_t v)
{
    float f;

    QEMU_BUILD_BUG_ON(sizeof(f) != sizeof(v));
    memcpy(&f, &v, sizeof(f));
    return isfinite(f) ? f : 0.0;
}

void mach64_3d_vertex(const Mach64VGAState *s, int n, int *x, int *y)
{
    uint32_t xy = vtx_reg(s, n, VTX_X_Y);

    *x = (int16_t)(xy >> 16);
    *y = (int16_t)xy;
}

/*
 * S, T and W of one vertex.  Without TEX_ST_DIRECT the setup engine multiplies
 * S and T by W.  TEX_WRAP takes the short way around a cylinder, from the
 * coordinates of the first vertex.
 */
static void vtx_stw(const Mach64Draw3D *d, const uint32_t *stw,
                    const uint32_t *first, double *at)
{
    double c[2] = { vtx_float(stw[0]), vtx_float(stw[1]) };
    double w = vtx_float(stw[2]);

    for (int i = 0; i < 2; i++) {
        if (!(d->tex_cntl & TEX_ST_DIRECT)) {
            double dist = c[i] - vtx_float(first[i]);

            if (d->tex_cntl & (i ? TEX_WRAP_T : TEX_WRAP_S)) {
                c[i] += dist > 0.5 ? -1.0 : dist < -0.5 ? 1.0 : 0.0;
            }
            c[i] *= w;
        }
        at[i] = c[i];
    }
    at[2] = w;
}

/*
 * Start a triangle whose doubled area in quarter pixels is area: the values of
 * the interpolators over it, from its vertices.  With fog the alpha
 * interpolator carries the factor of the fog, which is the alpha of
 * VERTEX_n_SPEC_ARGB in Mesa.
 *
 * ONE_OVER_AREA is what the gradients are multiplied by.  Here they come from
 * the area itself: the drivers compute the one from the other.
 */
void mach64_3d_triangle(Mach64Draw3D *d, int64_t area)
{
    static const uint8_t own_stw[3] = {
        VERTEX_1_SECONDARY_S - SETUP_FIRST, VERTEX_2_SECONDARY_S - SETUP_FIRST,
        VERTEX_3_SECONDARY_S - SETUP_FIRST,
    };
    const Mach64VGAState *s = d->s;
    unsigned cntl = s->setup[SETUP_CNTL - SETUP_FIRST];
    unsigned flat = extract32(cntl, 3, 2);
    double v[3][AT_COUNT] = { 0 }, n = 4.0 / area;
    double x1, y1, x2, y2, ox, oy;
    int x[3], y[3];

    if (cntl & (SETUP_SOLID_MODE | SETUP_CONTINUE)) {
        qemu_log_mask(LOG_UNIMP, "mach64: SETUP_CNTL %08x\n", cntl);
    }
    for (int i = 0; i < 3; i++) {
        int from = flat ? flat - 1 : i, c[CH_COUNT], spec[CH_COUNT];
        bool own = d->tex_cntl & TEX_SECONDARY_STW;

        mach64_3d_vertex(s, i, &x[i], &y[i]);
        unpack_argb(vtx_reg(s, from, VTX_ARGB), c);
        unpack_argb(vtx_reg(s, from, VTX_SPEC_ARGB), spec);
        if (d->blend == FES_FOG_EN) {
            c[CH_A] = vtx_reg(s, i, VTX_SPEC_ARGB) >> 24;
        }
        for (int k = 0; k < CH_COUNT; k++) {
            v[i][AT_COLOR + k] = c[k];
        }
        for (int k = 0; k < 3; k++) {
            v[i][AT_SPECULAR + k] = spec[CH_R + k];
        }
        /* 16.1, in bits 31:15: in Mesa, and no document has the format */
        v[i][AT_Z] = vtx_reg(s, i, VTX_Z) / 65536.0;
        vtx_stw(d, &s->setup[i * VTX_STRIDE], &s->setup[0], &v[i][AT_TEX0]);
        vtx_stw(d, &s->setup[own ? own_stw[i] : i * VTX_STRIDE],
                &s->setup[own ? own_stw[0] : 0], &v[i][AT_TEX1]);
    }
    x1 = x[1] - x[0];
    y1 = y[1] - y[0];
    x2 = x[2] - x[0];
    y2 = y[2] - y[0];
    d->x0 = x[0] >> 2;
    d->y0 = y[0] >> 2;
    d->row_valid = false;
    ox = (d->x0 * 4 + 2 - x[0]) / 4.0;
    oy = (d->y0 * 4 + 2 - y[0]) / 4.0;
    for (int k = 0; k < AT_COUNT; k++) {
        double a = v[1][k] - v[0][k], b = v[2][k] - v[0][k];

        d->dx[k] = (a * y2 - b * y1) * n;
        d->dy[k] = (b * x1 - a * x2) * n;
        d->at[k] = v[0][k] + d->dx[k] * ox + d->dy[k] * oy;
    }
    for (int k = AT_COLOR; k < AT_Z; k++) {
        d->at[k] += COLOR_BIAS;
    }
}

/*
 * The registers of the vertices are there twice: one vertex after the other,
 * and again one kind of value after the other (1_AB to 1_BF).
 */
static unsigned setup_index(unsigned reg)
{
    if (reg >= VERTEX_1_S_ALIAS && reg <= VERTEX_3_X_Y_ALIAS) {
        unsigned n = reg - VERTEX_1_S_ALIAS;

        return n < 9 ? n / 3 * VTX_STRIDE + n % 3 :
                       n % 3 * VTX_STRIDE + n / 3;
    }
    return reg - SETUP_FIRST;
}

bool mach64_3d_setup_read(const Mach64VGAState *s, unsigned reg, uint32_t *val)
{
    if (!mach64_is_xl(s) || reg < SETUP_FIRST || reg > SETUP_LAST) {
        return false;
    }
    *val = s->setup[setup_index(reg)];
    return true;
}

/*
 * A write of ONE_OVER_AREA draws the triangle, unless SETUP_CNTL forbids it;
 * ONE_OVER_AREA_UC draws it anyway.  The names of the bits are from Mesa.
 */
bool mach64_3d_setup_write(Mach64VGAState *s, unsigned reg, unsigned byte,
                           unsigned size, uint32_t data)
{
    uint32_t *r;
    bool held;

    if (!mach64_is_xl(s) || reg < SETUP_FIRST || reg > SETUP_LAST) {
        return false;
    }
    r = &s->setup[setup_index(reg)];
    *r = deposit32(*r, byte * 8, size * 8, data);
    held = s->setup[SETUP_CNTL - SETUP_FIRST] &
           (SETUP_DONT_START_TRI | SETUP_DONT_START_ANY);
    if (reg == ONE_OVER_AREA_UC ||
        (!held && (reg == ONE_OVER_AREA_1 || reg == ONE_OVER_AREA_2 ||
                   reg == ONE_OVER_AREA_3))) {
        mach64_2d_triangle(s);
        s->regs[COMPOSITE_SHADOW_ID]++;
    }
    return true;
}

/*
 * The 256 colours of the indexed textures.  Only the two registers are known,
 * TEX_PALETTE_INDEX and TEX_PALETTE.  The index is taken to advance, as that
 * of the DAC does, and an entry to be an RGB 888 colour.
 */
uint32_t mach64_3d_palette_read(Mach64VGAState *s)
{
    return s->tex_palette[s->regs[TEX_PALETTE_INDEX]++ & 0xff];
}

void mach64_3d_palette_write(Mach64VGAState *s, uint32_t val)
{
    s->tex_palette[s->regs[TEX_PALETTE_INDEX]++ & 0xff] = val;
}
