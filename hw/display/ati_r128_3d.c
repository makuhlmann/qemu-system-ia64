/*
 * QEMU ATI RAGE 128 3D engine
 *
 * The CCE packets that draw flexible vertices, and the pipe behind them:
 * setup, two texture units with their combiners, lighting, specular colour,
 * fog, alpha test, stencil and depth test, and alpha blending.  The 2D
 * datapath (ati_r128_2d.c) writes the pixels, with its scissors, brush mask,
 * raster operation and write mask.
 *
 * Sources: RAGE 128 supplement "Registers for CCE 3D Packets" ("CCR" below),
 * RAGE 128 Software Development Manual SDK-G04000 chapter 6.6 and appendix F
 * ("SDK"), and RAGE 128 Pro Register Reference RRG-G04500-C ("RRG").
 *
 * The documents name the tiled surfaces (Z_TILE, DST_TILE, TEX_n_OFFSET
 * 31:30) but not the order of the bytes in a tile.  Here they are linear.
 * Only the engines reach them, and both engines do the same.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include <math.h>
#include "qemu/log.h"
#include "migration/vmstate.h"
#include "ati_int.h"
#include "ati_regs.h"

/* Limits for one packet: the guest waits while the model draws it. */
#define R128_MAX_DRAW_PIXELS    (16 * 1024 * 1024)
#define R128_ROW_COST           16

#define R128_TEX_LEVELS         11

/* Texels from AGP memory, in blocks that stay for one packet. */
#define R128_TEX_BLOCK          512
#define R128_TEX_BLOCKS         256

/* VC_FORMAT flag bits (SDK table F-43). */
#define VC_FRMT_RHW             BIT(0)
#define VC_FRMT_DIFFUSE_BGR     BIT(1)
#define VC_FRMT_DIFFUSE_A       BIT(2)
#define VC_FRMT_DIFFUSE_ARGB    BIT(3)
#define VC_FRMT_SPEC_BGR        BIT(4)
#define VC_FRMT_SPEC_F          BIT(5)
#define VC_FRMT_SPEC_FRGB       BIT(6)
#define VC_FRMT_S_T             BIT(7)
#define VC_FRMT_S2_T2           BIT(8)
#define VC_FRMT_RHW2            BIT(9)

/* The components of a colour, in the order of the attributes below. */
enum { CH_A, CH_R, CH_G, CH_B, CH_COUNT };

/* What the setup engine interpolates, besides Z. */
enum {
    AT_DIFFUSE,                                 /* A, R, G, B: 0 to 255 */
    AT_SPECULAR = AT_DIFFUSE + CH_COUNT,        /* fog factor, R, G, B */
    AT_TEX0 = AT_SPECULAR + CH_COUNT,           /* S * W, T * W, W */
    AT_TEX1 = AT_TEX0 + 3,
    AT_COUNT = AT_TEX1 + 3,
};

/* A vertex: where it is on the screen with 4 bits of fraction. */
typedef struct R128Vertex {
    int x, y;
    double z;
    float at[AT_COUNT];
} R128Vertex;

/* The value of each attribute at the centre of pixel (0, 0), and its steps. */
typedef struct R128Plane {
    double z, z_dx, z_dy;
    double at[AT_COUNT];
    float dx[AT_COUNT], dy[AT_COUNT];
} R128Plane;

/* A combiner, or the lighting stage. */
typedef struct R128Combine {
    unsigned fn, color, input;
    unsigned fn_alpha, alpha, input_alpha;
} R128Combine;

typedef struct R128Texture {
    ATITexelSrc src;
    R128Combine comb;
    int64_t offset[R128_TEX_LEVELS];    /* by level, the largest map first */
    unsigned log2_width, log2_height;
    int last;                           /* the smallest level */
    unsigned min, mag;
    unsigned clamp_s, clamp_t;
    bool wrap_s, wrap_t;
    bool need_lod;
    bool alpha_mask;
    float lod_bias;
    uint32_t border;
    bool second_st, second_w;
} R128Texture;

struct R128Draw {
    ATIVGAState *s;
    int64_t budget;
    unsigned dst_type, dst_bypp;
    int64_t dst_offset;
    int dst_stride;
    int clip_x0, clip_y0, clip_x1, clip_y1;
    bool masked;                /* scissors or brush can hide pixels inside */
    ATIReduce reduce;

    uint32_t fpu;
    unsigned sub_bits;
    float scale_x, scale_y;
    int win_x, win_y;
    bool rhw_done;              /* S and T come multiplied by W */
    bool perspective;
    unsigned attrs;

    uint32_t tex_cntl;
    bool textured;
    bool opaque_maps;           /* TEX_MAP_AEN is off */
    unsigned units;
    R128Texture tex[2];
    unsigned key_fn;
    uint32_t key_clr, key_msk;
    int constant[CH_COUNT];
    R128Combine light;

    bool fog_table;
    int fog_color[CH_COUNT];
    unsigned alpha_fn;
    int alpha_ref;
    bool blend;
    unsigned blend_src, blend_dst, blend_op;

    bool z_test, z_write, z_bias, stencil;
    unsigned z_fn, z_bypp;
    int64_t z_offset;
    int z_stride;
    double z_max;
    unsigned s_fn, s_fail, s_zfail, s_zpass;
    unsigned s_ref, s_mask, s_wmask;

    /* One row between the left and right scissors. */
    uint8_t *row, *fg, *back, *zs;

    uint8_t *tex_block;
    int64_t tex_tag[R128_TEX_BLOCKS];

    /* A row of the scaler, which then stands for the texture unit. */
    const uint32_t *scaled;
    uint32_t texel;
    R128Plane plane;
};

/* v * 255 and back to 8 bits, rounded. */
static int r128_mul(int a, int b)
{
    int t = a * b + 128;

    return (t + (t >> 8)) >> 8;
}

static int r128_sat(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

static void r128_unpack(uint32_t argb, int out[CH_COUNT])
{
    out[CH_A] = argb >> 24;
    out[CH_R] = (argb >> 16) & 0xff;
    out[CH_G] = (argb >> 8) & 0xff;
    out[CH_B] = argb & 0xff;
}

/* The compare functions of the alpha, depth and stencil tests. */
static bool r128_compare(unsigned fn, uint32_t a, uint32_t b)
{
    switch (fn) {
    case 0:
        return false;
    case 1:
        return a < b;
    case 2:
        return a <= b;
    case 3:
        return a == b;
    case 4:
        return a >= b;
    case 5:
        return a > b;
    case 6:
        return a != b;
    default:
        return true;
    }
}

/* ------------------------------------------------------------------------ */
/* Textures                                                                  */
/* ------------------------------------------------------------------------ */

/* len bytes (1, 2 or 4) of a texture; what the card cannot read is 0. */
static const uint8_t *r128_tex_ptr(R128Draw *d, int64_t off, unsigned len)
{
    static const uint8_t none[4];
    int64_t block;
    unsigned slot;

    off &= ~(int64_t)(len - 1);
    if (off < R128_AGP_OFFSET) {
        return off >= 0 && off + len <= d->s->vga.vram_size ?
               d->s->vga.vram_ptr + off : none;
    }
    if (!d->tex_block) {
        d->tex_block = g_malloc(R128_TEX_BLOCK * R128_TEX_BLOCKS);
        memset(d->tex_tag, 0xff, sizeof(d->tex_tag));
    }
    block = off / R128_TEX_BLOCK;
    slot = block % R128_TEX_BLOCKS;
    if (d->tex_tag[slot] != block) {
        ati_r128_vm_read_row(d->s, block * R128_TEX_BLOCK,
                             d->tex_block + slot * R128_TEX_BLOCK,
                             R128_TEX_BLOCK);
        d->tex_tag[slot] = block;
    }
    return d->tex_block + slot * R128_TEX_BLOCK + off % R128_TEX_BLOCK;
}

/*
 * A texture coordinate in 1/256 of a texel.  A map has 1024 texels at most;
 * the limit keeps the sums with it in an int, and also takes a NaN.
 */
static int r128_tex_fixed(float v)
{
    const float limit = 4194304.0f;
    int i;

    if (!(v > -limit)) {
        return (int)-limit * 256;
    }
    if (v >= limit) {
        return (int)limit * 256;
    }
    v *= 256.0f;
    i = (int)v;
    return i - (v < i);
}

/* The texel that a coordinate selects, or -1 for the border colour. */
static int r128_tex_address(unsigned mode, int i, int size)
{
    switch (mode) {
    case 0:
        return i & (size - 1);
    case 1:
        i &= 2 * size - 1;
        return i < size ? i : 2 * size - 1 - i;
    case 2:
        return MIN(MAX(i, 0), size - 1);
    default:
        return i >= 0 && i < size ? i : -1;
    }
}

/*
 * A level is half as wide and high as the one before it, and has no padding:
 * the Linux driver uploads the levels below 8 texels as one run.
 */
static uint32_t r128_texel(R128Draw *d, const R128Texture *t, int level,
                           int u, int v)
{
    int width = MAX(1 << t->log2_width >> level, 1);
    int height = MAX(1 << t->log2_height >> level, 1);
    unsigned bypp = t->src.bypp;
    uint32_t argb;
    int64_t off;

    u = r128_tex_address(t->clamp_s, u, width);
    v = r128_tex_address(t->clamp_t, v, height);
    if (u < 0 || v < 0) {
        return t->border;
    }
    off = t->offset[level] + (int64_t)v * width * bypp;
    if (t->src.type == 11 || t->src.type == 12) {       /* pairs of pixels */
        argb = ati_texel(d->s, &t->src,
                         r128_tex_ptr(d, off + (u & ~1) * 2, 4), u & 1);
    } else {
        argb = ati_texel(d->s, &t->src,
                         r128_tex_ptr(d, off + (int64_t)u * bypp, bypp), 0);
    }
    if (d->opaque_maps) {
        argb |= 0xff000000u;
    } else if (t->alpha_mask) {
        argb = (argb & 0xffffff) | (argb & BIT(24) ? 0xff000000u : 0);
    }
    return argb;
}

static uint32_t r128_lerp_argb(uint32_t a, uint32_t b, unsigned f)
{
    uint32_t out = 0;
    int sh;

    for (sh = 0; sh < 32; sh += 8) {
        out |= (((a >> sh) & 0xff) * (256 - f) +
                ((b >> sh) & 0xff) * f) >> 8 << sh;
    }
    return out;
}

static uint32_t r128_tex_level(R128Draw *d, const R128Texture *t, int level,
                               bool bilinear, float s, float v)
{
    int u0 = r128_tex_fixed(s * MAX(1 << t->log2_width >> level, 1));
    int v0 = r128_tex_fixed(v * MAX(1 << t->log2_height >> level, 1));
    int u, w;

    if (!bilinear) {
        return r128_texel(d, t, level, u0 >> 8, v0 >> 8);
    }
    u0 -= 128;
    v0 -= 128;
    u = u0 >> 8;
    w = v0 >> 8;
    return ati_bilinear(r128_texel(d, t, level, u, w),
                        r128_texel(d, t, level, u + 1, w),
                        r128_texel(d, t, level, u, w + 1),
                        r128_texel(d, t, level, u + 1, w + 1),
                        u0 & 0xff, v0 & 0xff);
}

/*
 * The texel for (s, t).  stride is the largest step in texels of the largest
 * map between two pixels.  The engine changes from one map to the next when
 * the stride, corrected by LOD_BIAS, becomes greater than 1 (CCR TEX_CNTL_C).
 * Values 2 to 5 of the minification need mipmapping.
 */
static uint32_t r128_tex_sample(R128Draw *d, const R128Texture *t, float s,
                                float v, float stride, int *key_level)
{
    float lod = 0.0f;
    unsigned fn = t->mag;
    int level = 0;

    if (t->need_lod && stride > 0.0f) {
        lod = log2f(stride) - t->lod_bias;
        if (lod > 0.0f) {
            fn = t->min;
        } else {
            lod = 0.0f;
        }
    }
    if (fn < 2 || lod == 0.0f) {
        *key_level = 0;
        return r128_tex_level(d, t, 0, fn & 1, s, v);
    }
    lod = MIN(lod, (float)t->last);
    if (fn < 4) {
        level = (int)ceilf(lod);
        *key_level = level;
        return r128_tex_level(d, t, level, fn & 1, s, v);
    }
    level = MIN((int)lod, MAX(t->last - 1, 0));
    *key_level = level;
    return r128_lerp_argb(r128_tex_level(d, t, level, fn & 1, s, v),
                          r128_tex_level(d, t, MIN(level + 1, t->last),
                                         fn & 1, s, v),
                          (unsigned)((lod - level) * 256.0f));
}

/* The texel of a unit for the pixel whose attributes are at; false: keyed. */
static bool r128_tex_fetch(R128Draw *d, unsigned unit, const R128Plane *p,
                           const float *at, int out[CH_COUNT])
{
    const R128Texture *t = &d->tex[unit];
    const float *c = at + AT_TEX0 + unit * 3;
    const float *dx = p->dx + AT_TEX0 + unit * 3;
    const float *dy = p->dy + AT_TEX0 + unit * 3;
    float w = d->perspective && c[2] != 0.0f ? 1.0f / c[2] : 1.0f;
    float s = c[0] * w, v = c[1] * w, stride = 0.0f;
    uint32_t argb;
    int level;

    if (d->scaled) {
        r128_unpack(d->texel, out);
        return true;
    }
    if (t->need_lod) {
        float wide = w * (1 << t->log2_width);
        float high = w * (1 << t->log2_height);

        stride = MAX(MAX(fabsf((dx[0] - s * dx[2]) * wide),
                         fabsf((dy[0] - s * dy[2]) * wide)),
                     MAX(fabsf((dx[1] - v * dx[2]) * high),
                         fabsf((dy[1] - v * dy[2]) * high)));
    }
    argb = r128_tex_sample(d, t, s, v, stride, &level);
    if (d->key_fn && !unit) {
        /*
         * The functions name the texels that are not drawn (SDK table F-18).
         * A filter would blend the key with its neighbours: compare the
         * nearest texel.
         */
        uint32_t texel = r128_tex_level(d, t, level, false, s, v);
        bool equal = !((texel ^ d->key_clr) & d->key_msk);

        if (d->key_fn == 1 || equal == (d->key_fn == 3)) {
            return false;
        }
    }
    r128_unpack(argb, out);
    return true;
}

/* ------------------------------------------------------------------------ */
/* Colour                                                                    */
/* ------------------------------------------------------------------------ */

/*
 * The functions of the combiners and of the lighting (CCR tables of
 * PRIM_TEXTURE_COMBINE_CNTL_C and TEX_CNTL_C): c is the texture's side, in the
 * interpolator's, f the factor of a blend, ta the alpha of the texel.
 */
static int r128_combine_op(unsigned fn, int c, int in, int f, int ta)
{
    switch (fn) {
    case 2:             /* copy input */
        return in;
    case 3:             /* modulate */
        return r128_mul(c, in);
    case 4:
        return r128_sat((c * in * 2 + 127) / 255);
    case 5:
        return r128_sat((c * in * 4 + 127) / 255);
    case 6:             /* add */
        return r128_sat(c + in);
    case 7:             /* add signed */
        return r128_sat(c + in - 128);
    case 8:             /* blend by the interpolator's alpha */
    case 9:             /* ... by the texel's */
    case 10:            /* ... by the constant's */
    case 12:            /* ... by the alpha of the stage before */
    case 15:            /* ... by the constant colour */
        return r128_sat(r128_mul(c, f) + r128_mul(in, 255 - f));
    case 11:            /* blend, premultiplied */
        return r128_sat(c + r128_mul(in, 255 - ta));
    case 13:            /* ... and inverse */
        return r128_sat(c + r128_mul(in, ta));
    case 14:            /* add signed, twice */
        return r128_sat((c + in - 128) * 2);
    default:            /* disabled, copy */
        return c;
    }
}

static int r128_blend_factor(const R128Draw *d, unsigned fn, int ch,
                             const int diffuse[CH_COUNT], int texel_alpha,
                             int previous_alpha)
{
    switch (fn) {
    case 8:
        return diffuse[CH_A];
    case 9:
        return texel_alpha;
    case 10:
        return d->constant[CH_A];
    case 12:
        return previous_alpha;
    case 15:
        return d->constant[ch];
    default:
        return 0;
    }
}

/*
 * One combiner.  The documents name the colour factors 4 to 7; the X.Org
 * driver's Render code also uses 0 and 1 for the constant colour and 8 for the
 * colour of the stage before.  The first unit has the diffuse colour before
 * it, but blends by "previous" with its own texel's alpha (SDK table F-22).
 */
static void r128_combine(const R128Draw *d, const R128Combine *c,
                         const int texel[CH_COUNT],
                         const int diffuse[CH_COUNT],
                         const int previous[CH_COUNT], int previous_alpha,
                         int out[CH_COUNT])
{
    int ch, tex, in, result[CH_COUNT];

    for (ch = CH_R; ch <= CH_B; ch++) {
        switch (c->color) {
        case 0:
            tex = d->constant[ch];
            break;
        case 1:
            tex = 255 - d->constant[ch];
            break;
        case 5:
            tex = 255 - texel[ch];
            break;
        case 6:
            tex = texel[CH_A];
            break;
        case 7:
            tex = 255 - texel[CH_A];
            break;
        case 8:
            tex = previous[ch];
            break;
        default:
            tex = texel[ch];
            break;
        }
        switch (c->input) {
        case 2:
            in = d->constant[ch];
            break;
        case 3:
            in = d->constant[CH_A];
            break;
        case 5:
            in = diffuse[CH_A];
            break;
        case 8:
            in = previous[ch];
            break;
        case 9:
            in = previous[CH_A];
            break;
        default:
            in = diffuse[ch];
            break;
        }
        result[ch] = c->fn ?
            r128_combine_op(c->fn, tex, in,
                            r128_blend_factor(d, c->fn, ch, diffuse,
                                              texel[CH_A], previous_alpha),
                            texel[CH_A]) : texel[ch];
    }
    tex = c->alpha == 7 ? 255 - texel[CH_A] : texel[CH_A];
    in = c->input_alpha == 1 ? d->constant[CH_A] :
         c->input_alpha == 4 ? previous[CH_A] : diffuse[CH_A];
    result[CH_A] = c->fn_alpha ?
        r128_combine_op(c->fn_alpha, tex, in, 0, texel[CH_A]) : texel[CH_A];
    memcpy(out, result, sizeof(result));
}

/* The colour of a pixel before the alpha test; false if the key hides it. */
static bool r128_shade(R128Draw *d, const R128Plane *p, const float *at,
                       uint32_t z, int out[CH_COUNT])
{
    int diffuse[CH_COUNT], ch;
    unsigned u;

    for (ch = 0; ch < CH_COUNT; ch++) {
        diffuse[ch] = r128_sat((int)at[AT_DIFFUSE + ch]);
    }
    memcpy(out, diffuse, sizeof(diffuse));
    if (d->textured) {
        for (u = 0; u < d->units; u++) {
            int texel[CH_COUNT];

            if (!r128_tex_fetch(d, u, p, at, texel)) {
                return false;
            }
            r128_combine(d, &d->tex[u].comb, texel, diffuse, out,
                         u ? out[CH_A] : texel[CH_A], out);
        }
        if (d->light.fn || d->light.fn_alpha) {
            int alpha = out[CH_A];

            for (ch = CH_R; ch <= CH_B; ch++) {
                out[ch] = r128_combine_op(d->light.fn, out[ch], diffuse[ch],
                                          r128_blend_factor(d, d->light.fn, ch,
                                                            diffuse, alpha,
                                                            alpha), alpha);
            }
            out[CH_A] = r128_combine_op(d->light.fn_alpha, alpha,
                                        diffuse[CH_A], 0, alpha);
        }
    }
    if (d->tex_cntl & TEX_CNTL_SPEC_LIGHT_EN) {
        for (ch = CH_R; ch <= CH_B; ch++) {
            out[ch] = r128_sat(out[ch] + (int)at[AT_SPECULAR + ch]);
        }
    }
    if (d->tex_cntl & TEX_CNTL_FOG_EN) {
        int f;

        if (d->fog_table) {
            /* 256 entries over the range of Z. */
            f = d->s->r128_3d.fog_table[z >> 24];
        } else {
            f = r128_sat((int)at[AT_SPECULAR + CH_A]);
        }
        for (ch = CH_R; ch <= CH_B; ch++) {
            out[ch] = r128_sat(r128_mul(out[ch], f) +
                               r128_mul(d->fog_color[ch], 255 - f));
        }
    }
    return true;
}

/* A weight of the blending (CCR MISC_3D_STATE_CNTL_REG). */
static int r128_blend_weight(unsigned code, const int src[CH_COUNT],
                             const int dst[CH_COUNT], int ch)
{
    switch (code) {
    case 0:
        return 0;
    case 2:
        return src[ch];
    case 3:
        return 255 - src[ch];
    case 4:
        return src[CH_A];
    case 5:
        return 255 - src[CH_A];
    case 6:
        return dst[CH_A];
    case 7:
        return 255 - dst[CH_A];
    case 8:
        return dst[ch];
    case 9:
        return 255 - dst[ch];
    case 10:
        return ch == CH_A ? 255 : MIN(src[CH_A], 255 - dst[CH_A]);
    default:
        return 255;
    }
}

static void r128_blend(const R128Draw *d, int c[CH_COUNT],
                       const int dst[CH_COUNT])
{
    int src[CH_COUNT], ch;

    memcpy(src, c, sizeof(src));
    for (ch = 0; ch < CH_COUNT; ch++) {
        int a = r128_mul(src[ch], r128_blend_weight(d->blend_src, src, dst,
                                                    ch));
        int b = r128_mul(dst[ch], r128_blend_weight(d->blend_dst, src, dst,
                                                    ch));

        a = d->blend_op & 2 ? a - b : a + b;
        c[ch] = d->blend_op & 1 ? a & 0xff : r128_sat(a);
    }
}

/* ------------------------------------------------------------------------ */
/* Pixels                                                                    */
/* ------------------------------------------------------------------------ */

static unsigned r128_stencil_op(const R128Draw *d, unsigned op, unsigned v)
{
    unsigned n;

    switch (op) {
    case 1:
        n = 0;
        break;
    case 2:
        n = d->s_ref;
        break;
    case 3:
        n = MIN(v + 1, 255);
        break;
    case 4:
        n = v ? v - 1 : 0;
        break;
    case 5:
        n = ~v;
        break;
    default:
        return v;
    }
    return ((n & d->s_wmask) | (v & ~d->s_wmask)) & 0xff;
}

/*
 * The pixel at place i of the row, with depth z: false if it is not drawn.
 * *touched says if it changed the depth and stencil buffer.
 */
static bool r128_pixel(R128Draw *d, const R128Plane *p, const float *at,
                       double depth, int x, int y, int i, bool *touched)
{
    uint8_t *zs = d->zs + i * d->z_bypp;
    uint32_t z = 0, old = 0, zold = 0;
    unsigned sten = 0, op;
    bool pass = true;
    int c[CH_COUNT];

    if (d->z_test || d->stencil) {
        z = depth * d->z_max + 0.5;
        if (d->z_bypp == 2) {
            zold = old = lduw_le_p(zs);
        } else {
            zold = old = ldl_le_p(zs);
            if (d->stencil || d->z_max < UINT32_MAX) {
                sten = old >> 24;
                zold &= 0xffffff;
            }
        }
    }
    if (d->z_test) {
        pass = r128_compare(d->z_fn, z, zold);
        if (!pass && !d->stencil) {
            return false;
        }
    }
    if (!r128_shade(d, p, at, depth * UINT32_MAX, c)) {
        return false;
    }
    if ((d->tex_cntl & TEX_CNTL_ALPHA_TST_EN) &&
        !r128_compare(d->alpha_fn, c[CH_A], d->alpha_ref)) {
        return false;
    }
    if (d->stencil) {
        bool s_pass = r128_compare(d->s_fn, d->s_ref & d->s_mask,
                                   sten & d->s_mask);

        op = !s_pass ? d->s_fail : pass ? d->s_zpass : d->s_zfail;
        pass = pass && s_pass;
        sten = r128_stencil_op(d, op, sten);
    }
    if (d->z_test || d->stencil) {
        if (pass && d->z_write) {
            zold = z;
        }
        if (d->z_bypp == 2) {
            *touched |= zold != old;
            stw_le_p(zs, zold);
        } else {
            if (d->z_max < UINT32_MAX) {
                zold |= sten << 24;
            }
            *touched |= zold != old;
            stl_le_p(zs, zold);
        }
    }
    if (!pass) {
        return false;
    }
    if (d->blend) {
        ATITexelSrc type = {
            .type = d->dst_type, .bypp = d->dst_bypp, .index = true,
        };
        int dst[CH_COUNT];

        r128_unpack(ati_texel(d->s, &type, d->back + i * d->dst_bypp, 0),
                    dst);
        r128_blend(d, c, dst);
    }
    ati_argb_to_pixel(d->dst_type, d->row + i * d->dst_bypp,
                      ati_reduce(&d->reduce, d->dst_type,
                                 (uint32_t)c[CH_A] << 24 | c[CH_R] << 16 |
                                 c[CH_G] << 8 | c[CH_B], x, y));
    return true;
}

/* n pixels to the right from (x, y), all inside the left and right scissors. */
static void r128_row(R128Draw *d, const R128Plane *p, int x, int y, int n)
{
    int64_t dst = d->dst_offset + (int64_t)y * d->dst_stride +
                  (int64_t)x * d->dst_bypp;
    int64_t zs = d->z_offset + (int64_t)y * d->z_stride +
                 (int64_t)x * d->z_bypp;
    bool depth = d->z_test || d->stencil, touched = false, any = false;
    float start[AT_COUNT], at[AT_COUNT];
    double z = p->z + p->z_dx * x + p->z_dy * y;
    unsigned k;
    int i;

    d->budget -= n + R128_ROW_COST;
    if (d->budget < 0) {
        return;
    }
    memset(d->fg, 1, n);
    if (d->masked) {
        ati_r128_span_visible(d->s, x, y, n, d->fg);
    }
    if (depth && !ati_r128_vm_rw(d->s, zs, d->zs, n * d->z_bypp, false)) {
        return;
    }
    if (d->blend &&
        !ati_r128_vm_rw(d->s, dst, d->back, n * d->dst_bypp, false)) {
        return;
    }
    for (k = 0; k < d->attrs; k++) {
        start[k] = p->at[k] + (double)p->dx[k] * x + (double)p->dy[k] * y;
    }
    for (i = 0; i < n; i++) {
        if (!d->fg[i]) {
            continue;
        }
        for (k = 0; k < d->attrs; k++) {
            at[k] = start[k] + p->dx[k] * i;
        }
        if (d->scaled) {
            d->texel = d->scaled[i];
        }
        d->fg[i] = r128_pixel(d, p, at,
                              MIN(MAX(z + p->z_dx * i, 0.0), 1.0),
                              x + i, y, i, &touched);
        any |= d->fg[i];
    }
    if (touched) {
        ati_r128_vm_rw(d->s, zs, d->zs, n * d->z_bypp, true);
    }
    if (any) {
        ati_r128_span(d->s, x, y, n, d->row, d->fg);
    }
}

/* ------------------------------------------------------------------------ */
/* Setup                                                                     */
/* ------------------------------------------------------------------------ */

static bool r128_clipped(const R128Draw *d, int x, int y)
{
    return x < d->clip_x0 || x > d->clip_x1 ||
           y < d->clip_y0 || y > d->clip_y1;
}

/* Half a step in the last place that counts, against errors of the floats. */
#define R128_COLOR_BIAS         (1.0f / 512.0f)

/*
 * The vertex of one primitive: flat is the one whose diffuse colour the
 * primitive has when it is flat shaded.  Cylindrical wrapping takes the short
 * way around from the coordinates of first.
 */
static void r128_setup_vertex(const R128Draw *d, const R128Vertex *in,
                              const R128Vertex *flat, const R128Vertex *first,
                              R128Vertex *out)
{
    unsigned k, u;

    *out = *in;
    switch (extract32(d->fpu, 5, 2)) {
    case 0:
        for (k = 0; k < CH_COUNT; k++) {
            out->at[AT_DIFFUSE + k] = d->constant[k];
        }
        break;
    case 1:
        memcpy(out->at + AT_DIFFUSE, flat->at + AT_DIFFUSE,
               CH_COUNT * sizeof(float));
        break;
    }
    for (k = AT_DIFFUSE; k < AT_TEX0; k++) {
        out->at[k] += R128_COLOR_BIAS;
    }
    for (u = 0; u < d->units; u++) {
        const R128Texture *t = &d->tex[u];
        const float *st = in->at + (t->second_st ? AT_TEX1 : AT_TEX0);
        const float *st0 = first->at + (t->second_st ? AT_TEX1 : AT_TEX0);
        float w = in->at[(t->second_w ? AT_TEX1 : AT_TEX0) + 2];
        float *to = out->at + AT_TEX0 + u * 3;
        float s = st[0], v = st[1];

        if (!d->perspective) {
            w = 1.0f;
        } else if (!d->rhw_done) {
            if (t->wrap_s) {
                s += s - st0[0] > 0.5f ? -1.0f : s - st0[0] < -0.5f ? 1.0f : 0;
            }
            if (t->wrap_t) {
                v += v - st0[1] > 0.5f ? -1.0f : v - st0[1] < -0.5f ? 1.0f : 0;
            }
            s *= w;
            v *= w;
        }
        to[0] = s;
        to[1] = v;
        to[2] = w;
    }
}

static void r128_draw_point(R128Draw *d, const R128Vertex *in,
                            const R128Vertex *flat)
{
    R128Plane p = { 0 };
    R128Vertex v;
    unsigned k;

    if (r128_clipped(d, in->x >> 4, in->y >> 4)) {
        return;
    }
    r128_setup_vertex(d, in, flat, in, &v);
    p.z = v.z;
    for (k = 0; k < d->attrs; k++) {
        p.at[k] = v.at[k];
    }
    r128_row(d, &p, v.x >> 4, v.y >> 4, 1);
}

/*
 * A line between two vertices without its last pixel, which the next line of
 * a polyline draws (DP_CNTL DST_LAST_PEL disabled).
 */
static void r128_draw_line(R128Draw *d, const R128Vertex *from,
                           const R128Vertex *to, const R128Vertex *flat)
{
    int x0 = from->x >> 4, y0 = from->y >> 4;
    int x1 = to->x >> 4, y1 = to->y >> 4;
    int dx = abs(x1 - x0), dy = abs(y1 - y0), len = MAX(dx, dy);
    int sx = x1 >= x0 ? 1 : -1, sy = y1 >= y0 ? 1 : -1;
    int err = -len, small = MIN(dx, dy), i;
    R128Plane p = { 0 };
    R128Vertex a, b;
    unsigned k;

    if (!len) {
        return;
    }
    r128_setup_vertex(d, from, flat, from, &a);
    r128_setup_vertex(d, to, flat, from, &b);
    for (k = 0; k < d->attrs; k++) {
        p.dx[k] = (b.at[k] - a.at[k]) / len;
    }
    p.z_dx = (b.z - a.z) / len;
    for (i = 0; i < len && d->budget >= 0; i++) {
        if (!r128_clipped(d, x0, y0)) {
            /* The steps are along the line: move the origin to this pixel. */
            p.z = a.z + p.z_dx * (i - x0);
            for (k = 0; k < d->attrs; k++) {
                p.at[k] = a.at[k] + (double)p.dx[k] * (i - x0);
            }
            r128_row(d, &p, x0, y0, 1);
        } else {
            d->budget--;
        }
        err += 2 * small;
        if (dy > dx) {
            y0 += sy;
            x0 += err > 0 ? sx : 0;
        } else {
            x0 += sx;
            y0 += err > 0 ? sy : 0;
        }
        err -= err > 0 ? 2 * len : 0;
    }
}

/* The edge from a to b: 0 or more inside, and its steps per pixel. */
typedef struct R128Edge {
    int64_t w, dx, dy;
} R128Edge;

/*
 * A pixel belongs to a triangle when its centre is inside, or on a top or left
 * edge, so that triangles which share an edge meet without a gap and without
 * drawing a pixel twice.
 */
static void r128_edge_init(R128Edge *e, const R128Vertex *a,
                           const R128Vertex *b, int x, int y)
{
    int ex = b->x - a->x, ey = b->y - a->y;
    bool top_left = ey < 0 || (ey == 0 && ex > 0);

    e->w = (int64_t)ex * (y * 16 + 8 - a->y) -
           (int64_t)ey * (x * 16 + 8 - a->x) - (top_left ? 0 : 1);
    e->dx = -(int64_t)ey * 16;
    e->dy = (int64_t)ex * 16;
}

/* Cut the pixels lo to hi of a row down to those inside an edge. */
static void r128_edge_cut(const R128Edge *e, int64_t *lo, int64_t *hi)
{
    if (e->dx > 0) {
        if (e->w < 0) {
            *lo = MAX(*lo, (-e->w + e->dx - 1) / e->dx);
        }
    } else if (e->w < 0) {
        *hi = -1;
    } else if (e->dx < 0) {
        *hi = MIN(*hi, e->w / -e->dx);
    }
}

/* The attributes over a triangle, whose area is that of its parallelogram. */
static void r128_setup_plane(const R128Draw *d, R128Plane *p,
                             const R128Vertex v[3], int64_t area)
{
    double n = 16.0 / area;
    double x1 = v[1].x - v[0].x, y1 = v[1].y - v[0].y;
    double x2 = v[2].x - v[0].x, y2 = v[2].y - v[0].y;
    double ox = (8 - v[0].x) / 16.0, oy = (8 - v[0].y) / 16.0;
    double a, b;
    unsigned k;

    a = v[1].z - v[0].z;
    b = v[2].z - v[0].z;
    p->z_dx = (a * y2 - b * y1) * n;
    p->z_dy = (b * x1 - a * x2) * n;
    p->z = v[0].z + p->z_dx * ox + p->z_dy * oy;
    if (d->z_bias) {
        p->z += MAX(fabs(p->z_dx), fabs(p->z_dy));
    }
    for (k = 0; k < d->attrs; k++) {
        a = (double)v[1].at[k] - v[0].at[k];
        b = (double)v[2].at[k] - v[0].at[k];
        p->dx[k] = (a * y2 - b * y1) * n;
        p->dy[k] = (b * x1 - a * x2) * n;
        p->at[k] = v[0].at[k] + p->dx[k] * ox + p->dy[k] * oy;
    }
}

static void r128_draw_triangle(R128Draw *d, const R128Vertex *v0,
                               const R128Vertex *v1, const R128Vertex *v2,
                               const R128Vertex *flat)
{
    int64_t area = (int64_t)(v1->x - v0->x) * (v2->y - v0->y) -
                   (int64_t)(v2->x - v0->x) * (v1->y - v0->y);
    /* Y grows downwards: a positive area is clockwise on the screen. */
    bool front = (area > 0) != (bool)(d->fpu & VC_FPU_FRONT_CCW);
    int x0, y0, x1, y1, y, i;
    R128Vertex v[3];
    R128Plane p;
    R128Edge e[3];

    if (area == 0) {
        return;
    }
    switch (extract32(d->fpu, front ? 3 : 1, 2)) {
    case 0:
        return;
    case 1:
        r128_draw_point(d, v0, flat);
        r128_draw_point(d, v1, flat);
        r128_draw_point(d, v2, flat);
        return;
    case 2:
        r128_draw_line(d, v0, v1, flat);
        r128_draw_line(d, v1, v2, flat);
        r128_draw_line(d, v2, v0, flat);
        return;
    }
    if (area < 0) {
        const R128Vertex *t = v1;

        v1 = v2;
        v2 = t;
        area = -area;
    }
    x0 = MAX(MIN(v0->x, MIN(v1->x, v2->x)) >> 4, d->clip_x0);
    y0 = MAX(MIN(v0->y, MIN(v1->y, v2->y)) >> 4, d->clip_y0);
    x1 = MIN(MAX(v0->x, MAX(v1->x, v2->x)) >> 4, d->clip_x1);
    y1 = MIN(MAX(v0->y, MAX(v1->y, v2->y)) >> 4, d->clip_y1);
    if (x0 > x1 || y0 > y1) {
        d->budget--;
        return;
    }
    r128_setup_vertex(d, v0, flat, v0, &v[0]);
    r128_setup_vertex(d, v1, flat, v0, &v[1]);
    r128_setup_vertex(d, v2, flat, v0, &v[2]);
    r128_setup_plane(d, &p, v, area);
    r128_edge_init(&e[0], v0, v1, x0, y0);
    r128_edge_init(&e[1], v1, v2, x0, y0);
    r128_edge_init(&e[2], v2, v0, x0, y0);

    for (y = y0; y <= y1 && d->budget >= 0; y++) {
        int64_t lo = 0, hi = x1 - x0;

        for (i = 0; i < 3; i++) {
            r128_edge_cut(&e[i], &lo, &hi);
            e[i].w += e[i].dy;
        }
        if (lo <= hi) {
            r128_row(d, &p, x0 + lo, y, hi - lo + 1);
        } else {
            d->budget--;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Registers                                                                 */
/* ------------------------------------------------------------------------ */

static uint32_t r128_ctx(const ATIVGAState *s, hwaddr reg)
{
    return s->r128_3d.ctx[(reg - R128_CTX_FIRST) / 4];
}

static R128Combine r128_combine_regs(uint32_t comb)
{
    return (R128Combine) {
        .fn = extract32(comb, 0, 4),
        .color = extract32(comb, 4, 4),
        .input = extract32(comb, 10, 4),
        .fn_alpha = extract32(comb, 14, 4),
        .alpha = extract32(comb, 18, 4),
        .input_alpha = extract32(comb, 25, 3),
    };
}

static void r128_setup_texture(R128Draw *d, unsigned unit)
{
    ATIVGAState *s = d->s;
    R128Texture *t = &d->tex[unit];
    uint32_t cntl = r128_ctx(s, unit ? SEC_TEX_CNTL_C : PRIM_TEX_CNTL_C);
    uint32_t comb = r128_ctx(s, unit ? SEC_TEX_COMBINE_CNTL_C :
                                       PRIM_TEXTURE_COMBINE_CNTL_C);
    uint32_t size = r128_ctx(s, TEX_SIZE_PITCH_C) >> (unit * 16);
    hwaddr offsets = unit ? SEC_TEX_0_OFFSET_C : PRIM_TEX_0_OFFSET_C;
    unsigned largest = extract32(size, 4, 4);
    unsigned smallest = extract32(size, 12, 4);
    bool mipmap = !(cntl & BIT(7));
    int i;

    t->src = (ATITexelSrc) {
        .type = extract32(cntl, 16, 4),
        .palette = extract32(cntl, 20, 4),
        .red9300 = s->regs.dp_datatype & DP_CONVERSION_TEMP,
    };
    t->src.bypp = ati_datatype_bypp(t->src.type);
    if (!t->src.bypp || t->src.type == 5) {
        qemu_log_mask(LOG_GUEST_ERROR, "ati-vga: texture datatype %u\n",
                      t->src.type);
        t->src.type = 8;
        t->src.bypp = 1;
    }
    t->log2_width = extract32(size, 0, 4);
    t->log2_height = extract32(size, 8, 4);
    t->min = extract32(cntl, 1, 3);
    t->mag = extract32(cntl, 4, 3);
    /*
     * The tables of the two units differ for a magnification of 2: nearest
     * for the primary, bilinear for the secondary.
     */
    t->mag = unit ? t->mag != 0 : t->mag & 1;
    t->clamp_s = extract32(cntl, 8, 2);
    t->clamp_t = extract32(cntl, 11, 2);
    t->wrap_s = cntl & BIT(10);
    t->wrap_t = cntl & BIT(13);
    t->alpha_mask = d->tex_cntl & TEX_CNTL_TEX_AMASK_EN;
    t->border = r128_ctx(s, unit ? SEC_TEXTURE_BORDER_COLOR_C :
                                   PRIM_TEXTURE_BORDER_COLOR_C);
    t->second_st = unit && (cntl & BIT(0));
    t->second_w = unit && (cntl & BIT(15));
    t->comb = r128_combine_regs(comb);

    /*
     * TEX_0_OFFSET is the smallest of the maps, and the only one without
     * mipmapping.
     */
    if (!mipmap || t->min < 2 || largest < smallest) {
        t->last = 0;
        t->min &= 1;
    } else {
        t->last = MIN(largest - smallest, R128_TEX_LEVELS - 1);
        t->lod_bias = sextract32(d->tex_cntl, 24, 8) / 128.0f;
    }
    for (i = 0; i <= t->last; i++) {
        int n = mipmap && largest >= smallest ?
                MIN(largest - smallest, R128_TEX_LEVELS - 1) - i : 0;

        t->offset[i] = r128_ctx(s, offsets + n * 4) & 0x3ffffff;
    }
    t->need_lod = t->min != t->mag;
}

static void r128_setup_depth(R128Draw *d)
{
    ATIVGAState *s = d->s;
    uint32_t cntl = r128_ctx(s, Z_STEN_CNTL_C);
    uint32_t ref = r128_ctx(s, STEN_REF_MSK_C);
    unsigned width = extract32(cntl, 1, 2);

    d->z_test = d->tex_cntl & TEX_CNTL_Z_EN;
    d->z_write = d->z_test && (d->tex_cntl & TEX_CNTL_Z_MASK);
    d->z_bias = s->regs.setup_cntl & SETUP_CNTL_Z_BIAS;
    d->z_fn = extract32(cntl, 4, 3);
    d->z_bypp = width ? 4 : 2;
    d->z_max = width == 0 ? 0xffff : width == 1 ? 0xffffff : UINT32_MAX;
    d->z_offset = r128_ctx(s, Z_OFFSET_C) & 0x3ffffff;
    d->z_stride = (r128_ctx(s, Z_PITCH_C) & 0x3ff) * 8 * d->z_bypp;
    /* The stencil is the upper byte of a 24 bit Z. */
    d->stencil = (d->tex_cntl & TEX_CNTL_STENCIL_EN) && width == 1;
    d->s_fn = extract32(cntl, 12, 3);
    d->s_fail = extract32(cntl, 16, 3);
    d->s_zpass = extract32(cntl, 20, 3);
    d->s_zfail = extract32(cntl, 24, 3);
    d->s_ref = extract32(ref, 0, 8);
    d->s_mask = extract32(ref, 16, 8);
    d->s_wmask = extract32(ref, 24, 8);
}

/*
 * Take the state for a packet of SCALE_3D_FN fn from the registers; false:
 * nothing to draw.
 */
static bool r128_draw_begin(ATIVGAState *s, R128Draw *d, unsigned fn)
{
    uint32_t scale = s->regs.scale_3d_cntl;
    uint32_t misc = r128_ctx(s, MISC_3D_STATE_CNTL_REG);
    uint32_t tex_cntl = s->regs.tex_cntl;
    uint32_t xy = s->r128_3d.window_xy_offset;
    unsigned width;

    d->s = s;
    d->dst_type = s->regs.dp_datatype & DP_DST_DATATYPE;
    d->dst_bypp = ati_datatype_bypp(d->dst_type);
    if (!d->dst_bypp || d->dst_type == 1 || !s->regs.dst_pitch) {
        qemu_log_mask(LOG_GUEST_ERROR, "ati-vga: 3D draw with datatype %u, "
                      "pitch %u\n", d->dst_type, s->regs.dst_pitch);
        return false;
    }
    if (extract32(scale, 6, 2) != fn) {
        qemu_log_mask(LOG_GUEST_ERROR, "ati-vga: 3D draw with SCALE_3D_FN "
                      "%u\n", extract32(scale, 6, 2));
        return false;
    }
    d->budget = R128_MAX_DRAW_PIXELS;
    d->dst_offset = s->regs.dst_offset;
    d->dst_stride = s->regs.dst_pitch * 8 *
                    (d->dst_bypp == 3 ? 1 : d->dst_bypp);
    d->clip_x0 = ati_r128_sc_left(s, s->regs.sc_left);
    d->clip_y0 = ati_sext14(s->regs.sc_top);
    d->clip_x1 = ati_r128_sc_right(s, s->regs.sc_right);
    d->clip_y1 = ati_sext14(s->regs.sc_bottom);
    if (d->clip_x0 > d->clip_x1 || d->clip_y0 > d->clip_y1) {
        return false;
    }
    d->masked = ati_r128_span_masked(s);
    ati_r128_reduce_init(s, &d->reduce);

    d->fpu = s->r128_3d.vc_fpu_setup;
    d->sub_bits = d->fpu & VC_FPU_SUB_PIX_4BITS ? 4 : 2;
    d->scale_x = d->scale_y = 1.0f;
    if (d->fpu & VC_FPU_SUPERSAMPLE) {
        d->scale_x = d->fpu & VC_FPU_XFACTOR_4 ? 4.0f : 2.0f;
        d->scale_y = d->fpu & VC_FPU_YFACTOR_4 ? 4.0f : 2.0f;
    }
    d->win_x = sextract32(xy, 16, 16) << (4 - d->sub_bits);
    d->win_y = sextract32(xy, 0, 16) << (4 - d->sub_bits);
    d->rhw_done = s->regs.setup_cntl & SETUP_CNTL_ST_HAS_W;

    d->tex_cntl = tex_cntl;
    if (fn == SCALE_3D_FN_SCALE) {
        d->textured = true;
        d->units = 1;
        d->attrs = AT_TEX0;
        d->tex[0].comb =
            r128_combine_regs(r128_ctx(s, PRIM_TEXTURE_COMBINE_CNTL_C));
    } else {
        d->textured = tex_cntl & TEX_CNTL_TEX_EN;
        d->units = !d->textured ? 0 : tex_cntl & TEX_CNTL_SEC_TEX_EN ? 2 : 1;
        d->attrs = d->units == 2 ? AT_COUNT : d->units ? AT_TEX1 : AT_TEX0;
        d->opaque_maps = !(scale & SCALE_3D_TEX_MAP_AEN);
        d->perspective = !(r128_ctx(s, PRIM_TEX_CNTL_C) & BIT(14));
        for (unsigned i = 0; i < d->units; i++) {
            r128_setup_texture(d, i);
        }
        if (d->textured && (tex_cntl & TEX_CNTL_CHROMA_KEY_EN)) {
            d->key_fn = misc >> 30;
            d->key_clr = r128_ctx(s, TEXTURE_CLR_CMP_CLR_C);
            d->key_msk = r128_ctx(s, TEXTURE_CLR_CMP_MSK_C);
        }
        r128_setup_depth(d);
    }
    r128_unpack(r128_ctx(s, CONSTANT_COLOR_C), d->constant);
    d->light.fn = extract32(tex_cntl, 14, 4);
    d->light.fn_alpha = extract32(tex_cntl, 18, 3);

    d->fog_table = scale & BIT(14);
    r128_unpack(r128_ctx(s, FOG_COLOR_C), d->fog_color);
    d->alpha_fn = extract32(scale, 24, 3);
    d->alpha_ref = misc & 0xff;
    d->blend = tex_cntl & TEX_CNTL_ALPHA_EN;
    d->blend_op = extract32(scale, 12, 2);
    d->blend_src = extract32(scale, 16, 4);
    d->blend_dst = extract32(scale, 20, 4);
    if (d->blend_src == 11) {
        d->blend_src = 4;
        d->blend_dst = 5;
    } else if (d->blend_src == 12) {
        d->blend_src = 5;
        d->blend_dst = 4;
    }
    if (d->blend_src == 1 && d->blend_dst == 0) {
        d->blend = false;
    }
    if (d->fpu & VC_FPU_EDGE_ANTIALIAS) {
        /* The documents do not say what coverage an edge gives a pixel. */
        qemu_log_mask(LOG_UNIMP, "ati-vga: 3D edge antialiasing\n");
    }

    width = d->clip_x1 - d->clip_x0 + 1;
    d->row = g_malloc((size_t)width * (d->dst_bypp * 2 + 1 + d->z_bypp));
    d->back = d->row + (size_t)width * d->dst_bypp;
    d->zs = d->back + (size_t)width * d->dst_bypp;
    d->fg = d->zs + (size_t)width * d->z_bypp;
    return true;
}

static void r128_draw_end(R128Draw *d)
{
    if (d->budget < 0) {
        qemu_log_mask(LOG_GUEST_ERROR, "ati-vga: 3D packet draws too much\n");
    }
    g_free(d->row);
    g_free(d->tex_block);
    /* "Cleared automatically once the next primitive is issued." */
    d->s->regs.tex_cntl &= ~TEX_CNTL_TEX_CACHE_FLUSH;
}

/* ------------------------------------------------------------------------ */
/* Scaler                                                                    */
/* ------------------------------------------------------------------------ */

/*
 * The pixels of the scaler for a rectangle from (x0, y0) on take the way of a
 * texture through the combiner, lighting, alpha test and blending.  The
 * colour that they meet there comes from the setup engine's interpolators,
 * and its alpha is how the Windows driver passes the constant alpha of
 * AlphaBlend(): TEX_CNTL then copies it, and the combiner is off.  Nothing
 * says what fog the scaler has; it gets none.
 *
 * NULL: the settings leave the pixels as they are.
 */
R128Draw *ati_r128_scale_begin(ATIVGAState *s, int x0, int y0)
{
    uint32_t comb = r128_ctx(s, PRIM_TEXTURE_COMBINE_CNTL_C);
    R128Draw *d;
    float step;
    int i;

    if (!(s->regs.tex_cntl & (TEX_CNTL_ALPHA_EN | TEX_CNTL_ALPHA_TST_EN |
                              TEX_CNTL_LIGHT_FCN | TEX_CNTL_ALPHA_LIGHT_FCN)) &&
        !extract32(comb, 0, 4) && !extract32(comb, 14, 4)) {
        return NULL;
    }
    d = g_new0(R128Draw, 1);
    if (!r128_draw_begin(s, d, SCALE_3D_FN_SCALE)) {
        g_free(d);
        return NULL;
    }
    step = (d->dst_bypp == 3 ? 3 : 1) / 65536.0f;   /* as a Gouraud fill */
    for (i = CH_A; i < CH_COUNT; i++) {
        int32_t dx = i ? s->regs.su_color_dx[i - CH_R] : s->regs.su_alpha[0];
        int32_t dy = i ? s->regs.su_color_dy[i - CH_R] : s->regs.su_alpha[1];
        int32_t at = i ? s->regs.su_color_val[i - CH_R] : s->regs.su_alpha[2];
        R128Plane *p = &d->plane;
        int k = AT_DIFFUSE + i;

        p->dx[k] = dx * step;
        p->dy[k] = dy * step;
        p->at[k] = at / 65536.0 - (double)p->dx[k] * x0 -
                   (double)p->dy[k] * y0;
    }
    d->tex_cntl &= ~(TEX_CNTL_FOG_EN | TEX_CNTL_SPEC_LIGHT_EN);
    return d;
}

/* n pixels from (x, y) on. */
void ati_r128_scale_row(R128Draw *d, const uint32_t *argb, int x, int y, int n)
{
    d->scaled = argb;
    r128_row(d, &d->plane, x, y, n);
}

void ati_r128_scale_end(R128Draw *d)
{
    r128_draw_end(d);
    g_free(d);
}

/* ------------------------------------------------------------------------ */
/* Vertices                                                                  */
/* ------------------------------------------------------------------------ */

static float r128_float(uint32_t v)
{
    union { uint32_t u; float f; } c = { .u = v };

    return c.f;
}

/* A colour or fog component of 0.0 to 1.0. */
static float r128_unorm(uint32_t v)
{
    float f = r128_float(v);

    return !(f > 0.0f) ? 0.0f : f > 1.0f ? 255.0f : f * 255.0f;
}

/* A screen coordinate with the 2 or 4 bits of fraction that the setup keeps. */
static int r128_coordinate(const R128Draw *d, uint32_t v, float scale,
                           int window)
{
    float f = r128_float(v) * scale;
    int i;

    /* Beyond the coordinates that the engine can hold; also catches NaN. */
    if (!(f > -16384.0f)) {
        f = -16384.0f;
    } else if (f > 16384.0f) {
        f = 16384.0f;
    }
    i = (int)floorf(ldexpf(f, d->sub_bits) +
                    (d->fpu & VC_FPU_ROUND_EN ? 0.5f : 0.0f));
    return i * (1 << (4 - d->sub_bits)) + window;
}

/* The number of dwords of a vertex. */
static unsigned r128_vertex_dwords(uint32_t fmt)
{
    return 3 + !!(fmt & VC_FRMT_RHW) + 3 * !!(fmt & VC_FRMT_DIFFUSE_BGR) +
           !!(fmt & VC_FRMT_DIFFUSE_A) + !!(fmt & VC_FRMT_DIFFUSE_ARGB) +
           3 * !!(fmt & VC_FRMT_SPEC_BGR) + !!(fmt & VC_FRMT_SPEC_F) +
           !!(fmt & VC_FRMT_SPEC_FRGB) + 2 * !!(fmt & VC_FRMT_S_T) +
           2 * !!(fmt & VC_FRMT_S2_T2) + !!(fmt & VC_FRMT_RHW2);
}

#define R128_MAX_VERTEX_DWORDS  19

static void r128_set_argb(float *at, uint32_t argb)
{
    at[CH_A] = argb >> 24;
    at[CH_R] = (argb >> 16) & 0xff;
    at[CH_G] = (argb >> 8) & 0xff;
    at[CH_B] = argb & 0xff;
}

/* The fields of a vertex are in the order of their flags in VC_FORMAT. */
static void r128_parse_vertex(const R128Draw *d, uint32_t fmt,
                              const uint32_t *w, R128Vertex *v)
{
    float *c = v->at + AT_DIFFUSE, *f = v->at + AT_SPECULAR;
    float *t0 = v->at + AT_TEX0, *t1 = v->at + AT_TEX1;
    float z = r128_float(w[2]);

    v->x = r128_coordinate(d, w[0], d->scale_x, d->win_x);
    v->y = r128_coordinate(d, w[1], d->scale_y, d->win_y);
    v->z = !(z > 0.0f) ? 0.0 : z > 1.0f ? 1.0 : z;
    w += 3;
    r128_set_argb(c, 0xffffffff);
    r128_set_argb(f, 0xff000000);
    t0[0] = t0[1] = t1[0] = t1[1] = 0.0f;
    t0[2] = 1.0f;

    if (fmt & VC_FRMT_RHW) {
        t0[2] = r128_float(*w++);
    }
    if (fmt & VC_FRMT_DIFFUSE_BGR) {
        c[CH_B] = r128_unorm(*w++);
        c[CH_G] = r128_unorm(*w++);
        c[CH_R] = r128_unorm(*w++);
    }
    if (fmt & VC_FRMT_DIFFUSE_A) {
        c[CH_A] = r128_unorm(*w++);
    }
    if (fmt & VC_FRMT_DIFFUSE_ARGB) {
        r128_set_argb(c, *w++);
    }
    if (fmt & VC_FRMT_SPEC_BGR) {
        f[CH_B] = r128_unorm(*w++);
        f[CH_G] = r128_unorm(*w++);
        f[CH_R] = r128_unorm(*w++);
    }
    if (fmt & VC_FRMT_SPEC_F) {
        f[CH_A] = r128_unorm(*w++);
    }
    if (fmt & VC_FRMT_SPEC_FRGB) {
        r128_set_argb(f, *w++);
    }
    if (fmt & VC_FRMT_S_T) {
        t0[0] = r128_float(*w++);
        t0[1] = r128_float(*w++);
    }
    if (fmt & VC_FRMT_S2_T2) {
        t1[0] = r128_float(*w++);
        t1[1] = r128_float(*w++);
    }
    t1[2] = fmt & VC_FRMT_RHW2 ? r128_float(*w) : t0[2];
}

/* The vertices of the primitive in progress. */
typedef struct R128Prim {
    unsigned type;
    unsigned count;
    R128Vertex v[3];
} R128Prim;

/*
 * Take the next vertex of a primitive list, and draw what it completes.  A
 * strip turns every second triangle around to keep the direction of the first.
 * A flat primitive has the colour of its first or last vertex.
 */
static void r128_prim_vertex(R128Draw *d, R128Prim *p, const R128Vertex *v)
{
    bool last = d->fpu & VC_FPU_FLAT_LAST;
    unsigned i = p->count++;

    switch (p->type) {
    case 1: /* points */
        r128_draw_point(d, v, v);
        break;
    case 2: /* independent lines */
        if (i & 1) {
            r128_draw_line(d, &p->v[0], v, last ? v : &p->v[0]);
        }
        p->v[0] = *v;
        break;
    case 3: /* polyline */
        if (i) {
            r128_draw_line(d, &p->v[0], v, last ? v : &p->v[0]);
        }
        p->v[0] = *v;
        break;
    case 4: /* independent triangles */
    case 7:
        p->v[i % 3] = *v;
        if (i % 3 == 2) {
            r128_draw_triangle(d, &p->v[0], &p->v[1], &p->v[2],
                               last ? &p->v[2] : &p->v[0]);
        }
        break;
    case 5: /* triangle fan: all share the first vertex */
        if (i >= 2) {
            r128_draw_triangle(d, &p->v[0], &p->v[1], v,
                               last ? v : &p->v[0]);
        }
        p->v[i ? 1 : 0] = *v;
        break;
    case 6: /* triangle strip */
        if (i >= 2) {
            r128_draw_triangle(d, &p->v[0], &p->v[1], v,
                               last ? v : &p->v[i & 1]);
        }
        p->v[i & 1] = *v;
        break;
    default:
        break;
    }
}

/* Vertex n of the buffer that a vertex walk reads. */
static void r128_walk_vertex(R128Draw *d, uint32_t vloff, uint32_t fmt,
                             unsigned n, R128Vertex *v)
{
    uint32_t w[R128_MAX_VERTEX_DWORDS];
    unsigned len = r128_vertex_dwords(fmt);

    ati_cce_vm_read(d->s, vloff + n * len * 4, w, len);
    r128_parse_vertex(d, fmt, w, v);
}

/*
 * 3D_RNDR_GEN_PRIM (25h), 3D_RNDR_GEN_INDX_PRIM (23h) and NEXT_VERTEX_BUNDLE
 * (2Eh), SDK F.24 to F.27.
 *
 *   25h: [VC_FORMAT] [VC_CNTL] [vertices...]
 *   23h: [PM4_VC_VLOFF] [PM4_VC_VSIZE] [VC_FORMAT] [VC_CNTL] [indices...]
 *   2Eh: [indices...], with the rest from the 23h before it
 *
 * VC_CNTL: [3:0] primitive type, [5:4] walk mode, [31:16] vertex count.
 * Walk 1 takes the vertices that the 16-bit indices select, two to a dword
 * and the first in the low half, walk 2 all of the buffer, and walk 3 those
 * in the packet.  An indexed packet without indices also draws the whole
 * buffer (SDK F.26).
 */
bool ati_r128_3d_packet(ATIVGAState *s, ATICCEReader *rd, unsigned op)
{
    uint32_t *vc = s->r128_3d.vc;       /* VLOFF, VSIZE, VC_FORMAT, VC_CNTL */
    uint32_t fmt, pair = 0;
    unsigned walk, nvert, i, word = 0;
    R128Prim prim = { 0 };
    R128Draw d = { 0 };

    switch (op) {
    case 0x23:
        if (!ati_cce_has(rd, 4)) {
            return false;
        }
        for (i = 0; i < 4; i++) {
            vc[i] = ati_cce_next(rd);
        }
        fmt = vc[2];
        prim.type = vc[3] & 0xf;
        walk = extract32(vc[3], 4, 2);
        nvert = vc[3] >> 16;
        if (walk == 1 && !ati_cce_has(rd, 1)) {
            walk = 2;
            nvert = vc[1] & 0xffff;
        }
        break;
    case 0x2e:
        fmt = vc[2];
        prim.type = vc[3] & 0xf;
        walk = 1;
        nvert = UINT_MAX;
        break;
    default:
        if (!ati_cce_has(rd, 2)) {
            return false;
        }
        fmt = ati_cce_next(rd);
        prim.type = ati_cce_next(rd);
        nvert = prim.type >> 16;
        prim.type &= 0xf;
        walk = 3;
        break;
    }
    if (!r128_draw_begin(s, &d, SCALE_3D_FN_3D)) {
        return true;
    }

    for (i = 0; i < nvert && d.budget >= 0; i++) {
        R128Vertex v;

        if (walk == 1) {
            /*
             * Type-2 triangles have a word of flags after each three indices,
             * which the engine skips (AMD R5xx Acceleration guide,
             * VAP_VF_CNTL PRIM_TYPE 7).
             */
            if (prim.type == 7 && word % 4 == 3) {
                word++;
            }
            if (!(word & 1)) {
                if (!ati_cce_has(rd, 1)) {
                    break;
                }
                pair = ati_cce_next(rd);
            }
            r128_walk_vertex(&d, vc[0], fmt,
                             word & 1 ? pair >> 16 : pair & 0xffff, &v);
            word++;
        } else if (walk == 2) {
            r128_walk_vertex(&d, vc[0], fmt, i, &v);
        } else {
            uint32_t w[R128_MAX_VERTEX_DWORDS];
            unsigned len = r128_vertex_dwords(fmt), n;

            if (walk != 3 || op != 0x25 || !ati_cce_has(rd, len)) {
                break;
            }
            for (n = 0; n < len; n++) {
                w[n] = ati_cce_next(rd);
            }
            r128_parse_vertex(&d, fmt, w, &v);
        }
        r128_prim_vertex(&d, &prim, &v);
    }
    r128_draw_end(&d);
    return true;
}

/*
 * The registers of the 3D engine.  Most have an address in the 3D context
 * block at 1C90h, and some a second one at 1A00h; MISC_3D_STATE_CNTL_REG holds
 * fields of SCALE_3D_CNTL, whose function is two bits lower there.
 */
static hwaddr r128_ctx_alias(hwaddr addr)
{
    switch (addr) {
    case FOG_COLOR:
        return FOG_COLOR_C;
    case CLR_CMP_CLR_3D:
        return TEXTURE_CLR_CMP_CLR_C;
    case CLR_CMP_MASK_3D:
        return TEXTURE_CLR_CMP_MSK_C;
    case CONSTANT_COLOR:
        return CONSTANT_COLOR_C;
    default:
        return addr;
    }
}

#define MISC_3D_OWN             0xc00000ffu     /* REF_ALPHA, CLR_CMP_FCN_3D */
#define MISC_3D_SCALE           0x07fff000u     /* as in SCALE_3D_CNTL */

bool ati_r128_3d_read(ATIVGAState *s, hwaddr addr, uint32_t *val)
{
    switch (addr) {
    case PM4_VC_FPU_SETUP:
        *val = s->r128_3d.vc_fpu_setup;
        return true;
    case WINDOW_XY_OFFSET:
        *val = s->r128_3d.window_xy_offset;
        return true;
    case FOG_TABLE_INDEX:
        *val = s->r128_3d.fog_index;
        return true;
    case FOG_TABLE_DATA:
        *val = s->r128_3d.fog_table[s->r128_3d.fog_index++];
        return true;
    case PLANE_3D_MASK_C:
        *val = s->regs.dp_write_mask;
        return true;
    case MISC_3D_STATE_CNTL_REG:
        *val = r128_ctx(s, addr) | (s->regs.scale_3d_cntl & MISC_3D_SCALE) |
               (s->regs.scale_3d_cntl & 0x1c0) << 2;
        return true;
    }
    addr = r128_ctx_alias(addr);
    if (addr < R128_CTX_FIRST || addr > R128_CTX_LAST || (addr & 3)) {
        return false;
    }
    *val = r128_ctx(s, addr);
    return true;
}

bool ati_r128_3d_write(ATIVGAState *s, hwaddr addr, uint32_t data)
{
    switch (addr) {
    case PM4_VC_FPU_SETUP:
        s->r128_3d.vc_fpu_setup = data;
        return true;
    case WINDOW_XY_OFFSET:
        s->r128_3d.window_xy_offset = data;
        return true;
    case FOG_TABLE_INDEX:
        s->r128_3d.fog_index = data;
        return true;
    case FOG_TABLE_DATA:
        s->r128_3d.fog_table[s->r128_3d.fog_index++] = data;
        return true;
    case PLANE_3D_MASK_C:
        s->regs.dp_write_mask = data;
        return true;
    case MISC_3D_STATE_CNTL_REG:
        s->regs.scale_3d_cntl = (s->regs.scale_3d_cntl &
                                 ~(MISC_3D_SCALE | 0x1c0)) |
                                (data & MISC_3D_SCALE) |
                                ((data >> 2) & 0x1c0);
        data &= MISC_3D_OWN;
        break;
    }
    addr = r128_ctx_alias(addr);
    if (addr < R128_CTX_FIRST || addr > R128_CTX_LAST || (addr & 3)) {
        return false;
    }
    s->r128_3d.ctx[(addr - R128_CTX_FIRST) / 4] = data;
    return true;
}

const VMStateDescription vmstate_ati_r128_3d = {
    .name = "ati-vga/r128-3d-regs",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(ctx, ATIR1283DState, R128_CTX_REGS),
        VMSTATE_UINT32_ARRAY(vc, ATIR1283DState, 4),
        VMSTATE_UINT32(vc_fpu_setup, ATIR1283DState),
        VMSTATE_UINT32(window_xy_offset, ATIR1283DState),
        VMSTATE_UINT8_ARRAY(fog_table, ATIR1283DState, 256),
        VMSTATE_UINT8(fog_index, ATIR1283DState),
        VMSTATE_END_OF_LIST()
    },
};
