/*
 * NVIDIA GeForce2 (NV15) 2D acceleration engine.
 *
 * Ported to QEMU from the Bochs Project's bx_geforce_c SVGA device
 * (Copyright (C) 2025-2026 The Bochs Project, LGPL v2+).  Only the NV15
 * (card_type 0x15) code path is retained.  Contains the blit/raster
 * primitives and the 2D-class FIFO method executors.  The forward and
 * ternary raster-op helpers, originally in Bochs' bitblt.h, are
 * reconstructed here.
 *
 * This library is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "geforce.h"
#include "geforce_pxextract.h"

/* ---- raster-op helpers (reconstructed from Bochs bitblt.h) ------------- */

#define ROP_FWD(name, expr)                                                   \
static void bitblt_rop_fwd_##name(uint8_t *dst, uint8_t *src,                 \
                                  int dstpitch, int srcpitch,                 \
                                  int width, int height)                      \
{                                                                             \
    for (int y = 0; y < height; y++) {                                        \
        for (int x = 0; x < width; x++) {                                     \
            uint8_t s = src[x], d = dst[x];                                   \
            (void)s; (void)d;                                                 \
            dst[x] = (uint8_t)(expr);                                         \
        }                                                                     \
        dst += dstpitch; src += srcpitch;                                     \
    }                                                                         \
}

ROP_FWD(nop,               d)
ROP_FWD(0,                 0)
ROP_FWD(1,                 0xff)
ROP_FWD(src,               s)
ROP_FWD(notsrc,            ~s)
ROP_FWD(notdst,            ~d)
ROP_FWD(src_and_dst,       s & d)
ROP_FWD(src_and_notdst,    s & ~d)
ROP_FWD(notsrc_and_dst,    ~s & d)
ROP_FWD(notsrc_and_notdst, ~s & ~d)
ROP_FWD(src_or_dst,        s | d)
ROP_FWD(src_or_notdst,     s | ~d)
ROP_FWD(notsrc_or_dst,     ~s | d)
ROP_FWD(notsrc_or_notdst,  ~s | ~d)
ROP_FWD(src_xor_dst,       s ^ d)
ROP_FWD(src_notxor_dst,    ~(s ^ d))

#undef ROP_FWD

/*
 * Ternary raster-op: for each bit position, the 3-input truth table indexed by
 * (P<<2)|(S<<1)|D selects output bit (rop >> index) & 1.
 */
static void bx_ternary_rop(uint8_t rop, uint8_t *dst, const uint8_t *src,
                           const uint8_t *patt, unsigned cb)
{
    for (unsigned i = 0; i < cb; i++) {
        uint8_t P = patt[i], S = src[i], D = dst[i], r = 0;
        for (int b = 0; b < 8; b++) {
            int idx = (((P >> b) & 1) << 2) | (((S >> b) & 1) << 1) |
                      ((D >> b) & 1);
            r |= (uint8_t)(((rop >> idx) & 1) << b);
        }
        dst[i] = r;
    }
}

#define SETUP_BITBLT(num, name, fl)                                           \
    do {                                                                      \
        s->rop_handler[num] = bitblt_rop_fwd_##name;                          \
        s->rop_flags[num] = fl;                                               \
    } while (0)

void nv2d_bitblt_init(NV15State *s)
{
    /* Every operation with the pattern goes through bx_ternary_rop(). */
    for (int i = 0; i < 0x100; i++) {
        SETUP_BITBLT(i, nop, BX_ROP_PATTERN);
    }
    SETUP_BITBLT(0x00, 0, 0);                               /* 0 */
    SETUP_BITBLT(0x11, notsrc_and_notdst, 0);              /* DSon */
    SETUP_BITBLT(0x22, notsrc_and_dst, 0);                 /* DSna */
    SETUP_BITBLT(0x33, notsrc, 0);                         /* Sn */
    SETUP_BITBLT(0x44, src_and_notdst, 0);                 /* SDna */
    SETUP_BITBLT(0x55, notdst, 0);                         /* Dn */
    SETUP_BITBLT(0x66, src_xor_dst, 0);                    /* DSx */
    SETUP_BITBLT(0x77, notsrc_or_notdst, 0);               /* DSan */
    SETUP_BITBLT(0x88, src_and_dst, 0);                    /* DSa */
    SETUP_BITBLT(0x99, src_notxor_dst, 0);                 /* DSxn */
    SETUP_BITBLT(0xaa, nop, 0);                            /* D */
    SETUP_BITBLT(0xbb, notsrc_or_dst, 0);                  /* DSno */
    SETUP_BITBLT(0xcc, src, 0);                            /* S */
    SETUP_BITBLT(0xdd, src_or_notdst, 0);                  /* SDno */
    SETUP_BITBLT(0xee, src_or_dst, 0);                     /* DSo */
    SETUP_BITBLT(0xff, 1, 0);                              /* 1 */
}

#undef SETUP_BITBLT

/* ---- colour-format helpers -------------------------------------------- */

static uint32_t color_565_to_888(uint16_t value)
{
    uint8_t r, g, b;
    EXTRACT_565_TO_888(value, r, g, b);
    return r << 16 | g << 8 | b;
}

static uint16_t color_888_to_565(uint32_t value)
{
    return (((value >> 19) & 0x1F) << 11) | (((value >> 10) & 0x3F) << 5) |
           ((value >> 3) & 0x1F);
}

uint32_t nv_swizzle(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    bool xleft = true;
    bool yleft = height != 1;
    uint32_t xbit = 1;
    uint32_t ybit = 1;
    uint32_t rbit = 1;
    uint32_t r = 0;
    do {
        if (xleft) {
            if ((x & xbit) != 0) {
                r |= rbit;
            }
            rbit <<= 1;
            xbit <<= 1;
            xleft = xbit < width;
        }
        if (yleft) {
            if ((y & ybit) != 0) {
                r |= rbit;
            }
            rbit <<= 1;
            ybit <<= 1;
            yleft = ybit < height;
        }
    } while (xleft || yleft);
    return r;
}

/* ---- pixel access + raster-op ----------------------------------------- */

uint32_t nv_get_pixel(NV15State *s, uint32_t obj, uint32_t ofs,
                      uint32_t x, uint32_t cb)
{
    uint32_t result;
    if (cb == 1) {
        result = nv_dma_read8(s, obj, ofs + x);
    } else if (cb == 2) {
        result = nv_dma_read16(s, obj, ofs + x * 2);
    } else {
        result = nv_dma_read32(s, obj, ofs + x * 4);
    }
    return result;
}

void nv_put_pixel(NV15State *s, gf_channel *ch, uint32_t ofs,
                  uint32_t x, uint32_t value)
{
    if (ch->s2d_color_bytes == 1) {
        nv_dma_write8(s, ch->s2d_img_dst, ofs + x, value);
    } else if (ch->s2d_color_bytes == 2) {
        nv_dma_write16(s, ch->s2d_img_dst, ofs + x * 2, value);
    } else if (ch->s2d_color_fmt == 6) {
        nv_dma_write32(s, ch->s2d_img_dst, ofs + x * 4, value & 0x00FFFFFF);
    } else {
        nv_dma_write32(s, ch->s2d_img_dst, ofs + x * 4, value);
    }
}

void nv_put_pixel_swzs(NV15State *s, gf_channel *ch, uint32_t ofs,
                       uint32_t value)
{
    if (ch->swzs_color_bytes == 1) {
        nv_dma_write8(s, ch->swzs_img_obj, ofs, value);
    } else if (ch->swzs_color_bytes == 2) {
        nv_dma_write16(s, ch->swzs_img_obj, ofs, value);
    } else {
        nv_dma_write32(s, ch->swzs_img_obj, ofs, value);
    }
}

/*
 * A source in X8R8G8B8 has no alpha: the pre-multiplied blend takes it as
 * opaque, as the SIFM path does for its X8R8G8B8 (format 4).  Format 5 is
 * X8R8G8B8 for IFC, SIFC and the IIFC palette; without this an opaque black
 * pixel reads as fully transparent and the blend drops it.
 */
static uint32_t nv_premult_source(uint32_t op, uint32_t color_fmt,
                                  uint32_t color_bytes, uint32_t srccolor)
{
    if (op == 5 && color_fmt == 5 && color_bytes == 4) {
        return srccolor | 0xFF000000;
    }
    return srccolor;
}

/*
 * A bitmap pattern colour with an alpha of 0 leaves the destination alone,
 * whatever the raster operation is (envytools hwtest, nv03_pgraph_rop()):
 * X's nv driver draws its transparent stipples with GXclear and GXinvert in
 * this way, and sets an opaque pattern before it draws without one.  A
 * colour pattern has no alpha.
 */
static bool nv_pattern_pixel(const gf_channel *ch, uint32_t cb,
                             uint32_t px, uint32_t py, uint32_t *color)
{
    uint32_t i;
    uint32_t c;

    if (ch->patt_type_color) {
        *color = ch->patt_data_color[py % 8 * 8 + px % 8];
        return true;
    }
    switch (ch->patt_shape) {
    case 1:
        i = px % 64;
        break;
    case 2:
        i = py % 64;
        break;
    default:
        i = py % 8 * 8 + px % 8;
        break;
    }
    c = ch->patt_data_mono[i] ? ch->patt_fg_color : ch->patt_bg_color;
    *color = c;
    if (cb == 1 && ch->patt_color_fmt) {
        /* A8Y8 in every format: NVIDIA's 50.08 sets format 3 and FFxxh. */
        return c & 0xff00;
    }
    switch (ch->patt_color_fmt) {
    case 1:
        /* A16R5G6B5 in class 44h, X16A8Y8 in class 18h. */
        return ch->patt_nv1_format ? c >> 8 & 0xff : c >> 16;
    case 2:
        return c & 0x8000;
    case 3:
        return c >> 24;
    default:
        return true;
    }
}

void nv_pixel_operation(NV15State *s, gf_channel *ch, uint32_t op,
                        uint32_t *dstcolor, const uint32_t *srccolor,
                        uint32_t cb, uint32_t px, uint32_t py)
{
    if (op == 1) {
        uint8_t rop = ch->rop;
        uint32_t patt_color;

        if (!nv_pattern_pixel(ch, cb, px, py, &patt_color)) {
            return;
        }
        if (s->rop_flags[rop]) {
            bx_ternary_rop(rop, (uint8_t *)dstcolor, (uint8_t *)srccolor,
                           (uint8_t *)&patt_color, cb);
        } else {
            s->rop_handler[rop]((uint8_t *)dstcolor, (uint8_t *)srccolor,
                                0, 0, cb, 1);
        }
    } else if (op == 5) {
        if (cb == 4) {
            if (*srccolor) {
                uint8_t sb = *srccolor;
                uint8_t sg = *srccolor >> 8;
                uint8_t sr = *srccolor >> 16;
                uint8_t sa = *srccolor >> 24;
                uint32_t beta = ch->beta;
                if (beta != 0xFFFFFFFF) {
                    uint8_t bb = beta;
                    uint8_t bg = beta >> 8;
                    uint8_t br = beta >> 16;
                    uint8_t ba = beta >> 24;
                    sb = sb * bb / 0xFF;
                    sg = sg * bg / 0xFF;
                    sr = sr * br / 0xFF;
                    sa = sa * ba / 0xFF;
                }
                uint8_t db = *dstcolor;
                uint8_t dg = *dstcolor >> 8;
                uint8_t dr = *dstcolor >> 16;
                uint8_t da = *dstcolor >> 24;
                uint8_t isa = 0xFF - sa;
                uint8_t b = alpha_wrap(db * isa / 0xFF + sb);
                uint8_t g = alpha_wrap(dg * isa / 0xFF + sg);
                uint8_t r = alpha_wrap(dr * isa / 0xFF + sr);
                uint8_t a = alpha_wrap(da * isa / 0xFF + sa);
                *dstcolor = b << 0 | g << 8 | r << 16 | a << 24;
            }
        } else {
            uint32_t beta = ch->beta;
            uint8_t bb = beta;
            uint8_t bg = beta >> 8;
            uint8_t br = beta >> 16;
            uint8_t iba = 0xFF - (beta >> 24);
            uint8_t sb = *srccolor & 0x1F;
            uint8_t sg = (*srccolor >> 5) & 0x3F;
            uint8_t sr = (*srccolor >> 11) & 0x1F;
            uint8_t db = *dstcolor & 0x1F;
            uint8_t dg = (*dstcolor >> 5) & 0x3F;
            uint8_t dr = (*dstcolor >> 11) & 0x1F;
            uint8_t b = (db * iba + sb * bb) / 0xFF;
            uint8_t g = (dg * iba + sg * bg) / 0xFF;
            uint8_t r = (dr * iba + sr * br) / 0xFF;
            *dstcolor = b << 0 | g << 5 | r << 11;
        }
    } else {
        *dstcolor = *srccolor;
    }
}

/* ---- colour-byte width bookkeeping ------------------------------------ */

static void update_color_bytes(NV15State *s, uint32_t s2d_color_fmt,
                               uint32_t color_fmt, uint32_t *color_bytes)
{
    if (s2d_color_fmt == 1) {          /* Y8 */
        *color_bytes = 1;              /* hack */
    } else if (color_fmt == 1 ||       /* R5G6B5 */
               color_fmt == 2 ||       /* A1R5G5B5 */
               color_fmt == 3) {       /* X1R5G5B5 */
        *color_bytes = 2;
    } else if (color_fmt == 4 ||       /* A8R8G8B8 */
               color_fmt == 5) {       /* X8R8G8B8 */
        *color_bytes = 4;
    } else {
        qemu_log_mask(LOG_GUEST_ERROR, "nv15: unknown color format 0x%02x\n",
                      color_fmt);
    }
}

void nv2d_update_color_bytes_s2d(NV15State *s, gf_channel *ch)
{
    if (ch->s2d_color_fmt == 0x1) {          /* Y8 */
        ch->s2d_color_bytes = 1;
    } else if (ch->s2d_color_fmt == 0x2 ||   /* X1R5G5B5_Z1R5G5B5 */
               ch->s2d_color_fmt == 0x4 ||   /* R5G6B5 */
               ch->s2d_color_fmt == 0x5) {   /* Y16 */
        ch->s2d_color_bytes = 2;
    } else if (ch->s2d_color_fmt == 0x6 ||   /* X8R8G8B8_Z8R8G8B8 */
               ch->s2d_color_fmt == 0x7 ||   /* X8R8G8B8_O8R8G8B8 */
               ch->s2d_color_fmt == 0xA ||   /* A8R8G8B8 */
               ch->s2d_color_fmt == 0xB) {   /* Y32 */
        ch->s2d_color_bytes = 4;
    } else {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "nv15: unknown 2d surface color format 0x%02x\n",
                      ch->s2d_color_fmt);
    }
}

static void update_color_bytes_ifc(NV15State *s, gf_channel *ch)
{
    update_color_bytes(s, ch->s2d_color_fmt, ch->ifc_color_fmt,
                       &ch->ifc_color_bytes);
}

static void update_color_bytes_sifc(NV15State *s, gf_channel *ch)
{
    update_color_bytes(s, ch->s2d_color_fmt, ch->sifc_color_fmt,
                       &ch->sifc_color_bytes);
}

static void update_color_bytes_tfc(NV15State *s, gf_channel *ch)
{
    update_color_bytes(s, ch->s2d_color_fmt, ch->tfc_color_fmt,
                       &ch->tfc_color_bytes);
}

void nv2d_update_color_bytes_iifc(NV15State *s, gf_channel *ch)
{
    update_color_bytes(s, 0, ch->iifc_color_fmt, &ch->iifc_color_bytes);
}

/* ---- images from the processor ---------------------------------------- */

/*
 * The chip draws the words of an image as they arrive; the model keeps them
 * until the image is complete.  The guest gives the size first, so the memory
 * grows with the words, and all images together stay below the video memory.
 */
#define NV_UPLOAD_MIN_WORDS 0x400
#define NV_UPLOAD_MAX_WORDS (GEFORCE_VRAM_SIZE / 4)

void nv2d_upload_end(NV15State *s, gf_upload *up)
{
    s->upload_words -= up->alloc;
    g_free(up->words);
    *up = (gf_upload) { 0 };
}

/* size holds the height in its high half and the width in its low half. */
static void upload_begin(NV15State *s, gf_upload *up, uint32_t size,
                         uint32_t bits_per_pixel)
{
    uint64_t pixels = (uint64_t)(size >> 16) * (size & 0xFFFF);
    uint64_t words = DIV_ROUND_UP(pixels * bits_per_pixel, 32);

    nv2d_upload_end(s, up);
    if (words > NV_UPLOAD_MAX_WORDS) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "nv15: an image of %" PRIu64 " words is too large\n",
                      words);
        return;
    }
    up->count = words;
}

/* Returns true with the last word of the image. */
static bool upload_word(NV15State *s, gf_upload *up, uint32_t word)
{
    if (up->have == up->count) {
        return false;
    }
    if (up->have == up->alloc) {
        uint32_t alloc = MIN(up->count,
                             MAX(up->alloc * 2, NV_UPLOAD_MIN_WORDS));

        if (alloc - up->alloc > NV_UPLOAD_MAX_WORDS - s->upload_words) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "nv15: no memory for an image of %u words\n",
                          up->count);
            nv2d_upload_end(s, up);
            return false;
        }
        up->words = g_renew(uint32_t, up->words, alloc);
        s->upload_words += alloc - up->alloc;
        up->alloc = alloc;
    }
    up->words[up->have++] = word;
    return up->have == up->count;
}

/* ---- blit primitives -------------------------------------------------- */

static void gdi_fillrect(NV15State *s, gf_channel *ch)
{
    bool clipped = ch->draw.arg;
    int16_t clipx0 = 0, clipy0 = 0, clipx1 = 0, clipy1 = 0;
    if (clipped) {
        clipx0 = ch->gdi_clip_yx0 & 0xFFFF;
        clipy0 = ch->gdi_clip_yx0 >> 16;
        clipx1 = ch->gdi_clip_yx1 & 0xFFFF;
        clipy1 = ch->gdi_clip_yx1 >> 16;
    }
    int16_t dx, dy;
    if (clipped) {
        dx = ch->gdi_rect_yx0 & 0xFFFF;
        dy = ch->gdi_rect_yx0 >> 16;
        clipx0 -= dx;
        clipy0 -= dy;
        clipx1 -= dx;
        clipy1 -= dy;
    } else {
        dx = ch->gdi_rect_xy >> 16;
        dy = ch->gdi_rect_xy & 0xFFFF;
    }
    uint16_t width, height;
    if (clipped) {
        width = (ch->gdi_rect_yx1 & 0xFFFF) - dx;
        height = (ch->gdi_rect_yx1 >> 16) - dy;
    } else {
        width = ch->gdi_rect_wh >> 16;
        height = ch->gdi_rect_wh & 0xFFFF;
    }
    uint32_t pitch = ch->s2d_pitch_dst;
    uint32_t srccolor = ch->gdi_rect_color;
    uint32_t draw_offset = ch->s2d_ofs_dst + dy * pitch +
                           dx * ch->s2d_color_bytes;
    uint32_t redraw_offset = nv_dma_lin_lookup(s, ch->s2d_img_dst,
                                               draw_offset) - s->disp_offset;
    draw_offset += ch->draw.row * pitch;
    for (uint16_t y = ch->draw.row; y < height; y++) {
        if (!nv_draw_row(s, ch, y, width)) {
            return;
        }
        for (uint16_t x = 0; x < width; x++) {
            if (!clipped || (x >= clipx0 && x < clipx1 &&
                             y >= clipy0 && y < clipy1)) {
                uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst,
                    draw_offset, x, ch->s2d_color_bytes);
                nv_pixel_operation(s, ch, ch->gdi_operation,
                    &dstcolor, &srccolor, ch->s2d_color_bytes, dx + x, dy + y);
                nv_put_pixel(s, ch, draw_offset, x, dstcolor);
            }
        }
        draw_offset += pitch;
    }
    nv_redraw_area_nd_off(s, redraw_offset, width, height);
    ch->draw.run = NULL;
}

static void gdi_blit(NV15State *s, gf_channel *ch)
{
    uint32_t type = ch->draw.arg;
    int16_t dx = ch->gdi_image_xy & 0xFFFF;
    int16_t dy = ch->gdi_image_xy >> 16;
    int16_t clipx0 = (ch->gdi_clip_yx0 & 0xFFFF) - dx;
    int16_t clipy0 = (ch->gdi_clip_yx0 >> 16) - dy;
    int16_t clipx1 = (ch->gdi_clip_yx1 & 0xFFFF) - dx;
    int16_t clipy1 = (ch->gdi_clip_yx1 >> 16) - dy;
    uint32_t swidth = ch->gdi_image_swh & 0xFFFF;
    uint32_t dwidth = type ? ch->gdi_image_dwh & 0xFFFF : swidth;
    uint32_t height = ch->gdi_image_swh >> 16;
    uint32_t pitch = ch->s2d_pitch_dst;
    uint32_t bg_color = ch->gdi_bg_color;
    uint32_t fg_color = ch->gdi_fg_color;
    if (ch->s2d_color_bytes == 4 && ch->gdi_color_fmt != 3) {
        bg_color = color_565_to_888(bg_color);
        fg_color = color_565_to_888(fg_color);
    }
    uint32_t draw_offset = ch->s2d_ofs_dst + dy * pitch +
                           dx * ch->s2d_color_bytes;
    uint32_t redraw_offset = nv_dma_lin_lookup(s, ch->s2d_img_dst,
                                               draw_offset) - s->disp_offset;
    uint32_t bit_index = ch->draw.row * swidth;
    draw_offset += ch->draw.row * pitch;
    for (uint16_t y = ch->draw.row; y < height; y++) {
        if (!nv_draw_row(s, ch, y, dwidth)) {
            return;
        }
        for (uint16_t x = 0; x < dwidth; x++) {
            if (x >= clipx0 && x < clipx1 && y >= clipy0 && y < clipy1) {
                uint32_t word_offset = bit_index / 32;
                uint32_t bit_offset = bit_index % 32;
                if (ch->gdi_mono_fmt == 1) {
                    bit_offset ^= 7;
                }
                /* word_offset can run past the image when the guest sets
                 * dwidth > swidth (unsigned underflow of swidth - dwidth). */
                bool pixel = word_offset < ch->gdi_image.have ?
                    ((ch->gdi_image.words[word_offset] >> bit_offset) & 1) : 0;
                if (type || (!type && pixel)) {
                    uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst,
                        draw_offset, x, ch->s2d_color_bytes);
                    uint32_t srccolor = pixel ? fg_color : bg_color;
                    nv_pixel_operation(s, ch, ch->gdi_operation,
                        &dstcolor, &srccolor, ch->s2d_color_bytes,
                        dx + x, dy + y);
                    nv_put_pixel(s, ch, draw_offset, x, dstcolor);
                }
            }
            bit_index++;
        }
        bit_index += swidth - dwidth;
        draw_offset += pitch;
    }
    nv_redraw_area_nd_off(s, redraw_offset, dwidth, height);
    nv2d_upload_end(s, &ch->gdi_image);
    ch->draw.run = NULL;
}

/*
 * The rectangle of the CLIP object, for a source object that has one bound
 * (envytools, docs/hw/graph/2d: "CLIP", "Rasterization rules").
 */
static bool nv_in_clip(const gf_channel *ch, bool enable, int x, int y)
{
    int x0 = (int16_t)ch->clip_x, y0 = (int16_t)ch->clip_y;

    return !enable || (x >= x0 && x < x0 + ch->clip_width &&
                       y >= y0 && y < y0 + ch->clip_height);
}

/* A context object method: the null class disables what it binds. */
static bool nv_context_bound(NV15State *s, uint32_t object)
{
    return (nv_ramin_read32(s, object) & 0xFF) != 0x30;
}

static void rect(NV15State *s, gf_channel *ch)
{
    int16_t dx = ch->rect_yx & 0xFFFF;
    int16_t dy = ch->rect_yx >> 16;
    uint16_t width = ch->rect_hw & 0xFFFF;
    uint16_t height = ch->rect_hw >> 16;
    uint32_t pitch = ch->s2d_pitch_dst;
    uint32_t srccolor = ch->rect_color;
    uint32_t draw_offset = ch->s2d_ofs_dst + dy * pitch +
                           dx * ch->s2d_color_bytes;
    uint32_t redraw_offset = nv_dma_lin_lookup(s, ch->s2d_img_dst,
                                               draw_offset) - s->disp_offset;
    draw_offset += ch->draw.row * pitch;
    for (uint16_t y = ch->draw.row; y < height; y++) {
        if (!nv_draw_row(s, ch, y, width)) {
            return;
        }
        for (uint16_t x = 0; x < width; x++) {
            if (!nv_in_clip(ch, ch->rect_clip_enable, dx + x, dy + y)) {
                continue;
            }
            uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst,
                draw_offset, x, ch->s2d_color_bytes);
            nv_pixel_operation(s, ch, ch->rect_operation,
                &dstcolor, &srccolor, ch->s2d_color_bytes, dx + x, dy + y);
            nv_put_pixel(s, ch, draw_offset, x, dstcolor);
        }
        draw_offset += pitch;
    }
    nv_redraw_area_nd_off(s, redraw_offset, width, height);
    ch->draw.run = NULL;
}

/*
 * PGRAPH keeps the key as A1R10G10B10 (envytools, "CHROMA and PLANE"): the
 * bits above its colour enable it, and only the colour bits of a pixel are
 * compared, not its alpha or unused bits.
 */
static bool nv_color_key(gf_channel *ch, uint32_t color_bytes, bool rgb555,
                         uint32_t *mask)
{
    if (color_bytes == 4) {
        *mask = 0x00FFFFFF;
    } else if (color_bytes == 2) {
        *mask = rgb555 ? 0x7FFF : 0xFFFF;
    } else {
        *mask = 0xFF;
    }
    return ch->chroma_color & ~*mask;
}

static void ifc(NV15State *s, gf_channel *ch, uint32_t word)
{
    uint32_t key_mask;
    bool key_enabled = nv_color_key(ch, ch->ifc_color_bytes,
                                    ch->ifc_color_fmt == 2 ||
                                    ch->ifc_color_fmt == 3, &key_mask) &&
                       ch->ifc_color_key_enable;
    for (uint32_t i = 0; i < ch->ifc_pixels_per_word; i++) {
        if (ch->ifc_x >= ch->ifc_clip_x0 && ch->ifc_x < ch->ifc_clip_x1 &&
            ch->ifc_y >= ch->ifc_clip_y0 && ch->ifc_y < ch->ifc_clip_y1) {
            uint32_t srccolor;
            if (ch->ifc_color_bytes == 4) {
                srccolor = word;
            } else if (ch->ifc_color_bytes == 2) {
                srccolor = i == 0 ? word & 0xffff : word >> 16;
            } else {
                srccolor = (word >> (i * 8)) & 0xff;
            }
            if (!key_enabled || ((srccolor ^ ch->chroma_color) & key_mask)) {
                uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst,
                    ch->ifc_draw_offset, ch->ifc_x, ch->s2d_color_bytes);
                srccolor = nv_premult_source(ch->ifc_operation,
                    ch->ifc_color_fmt, ch->ifc_color_bytes, srccolor);
                if (ch->ifc_color_bytes == 4 && ch->s2d_color_bytes == 2) {
                    dstcolor = color_565_to_888(dstcolor);
                }
                nv_pixel_operation(s, ch, ch->ifc_operation, &dstcolor,
                    &srccolor, ch->ifc_color_bytes,
                    ch->ifc_ofs_x + ch->ifc_x, ch->ifc_ofs_y + ch->ifc_y);
                if (ch->ifc_color_bytes == 4 && ch->s2d_color_bytes == 2) {
                    dstcolor = color_888_to_565(dstcolor);
                }
                nv_put_pixel(s, ch, ch->ifc_draw_offset, ch->ifc_x, dstcolor);
            }
        }
        ch->ifc_x++;
        if (ch->ifc_x >= ch->ifc_src_width) {
            nv_redraw_area_nd_off(s, ch->ifc_redraw_offset,
                                  ch->ifc_dst_width, 1);
            ch->ifc_draw_offset += ch->s2d_pitch_dst;
            ch->ifc_redraw_offset += ch->s2d_pitch_dst;
            ch->ifc_x = 0;
            ch->ifc_y++;
        }
    }
}

static void iifc(NV15State *s, gf_channel *ch)
{
    int16_t dx = ch->iifc_yx & 0xFFFF;
    int16_t dy = ch->iifc_yx >> 16;
    int16_t clipx0 = ch->clip_x - dx;
    int16_t clipy0 = ch->clip_y - dy;
    int16_t clipx1 = clipx0 + ch->clip_width;
    int16_t clipy1 = clipy0 + ch->clip_height;
    uint32_t swidth = ch->iifc_shw & 0xFFFF;
    uint32_t dwidth = ch->iifc_dhw & 0xFFFF;
    uint32_t height = ch->iifc_dhw >> 16;
    uint32_t pitch = ch->s2d_pitch_dst;
    uint32_t draw_offset = ch->s2d_ofs_dst + dy * pitch +
                           dx * ch->s2d_color_bytes;
    uint32_t redraw_offset = nv_dma_lin_lookup(s, ch->s2d_img_dst,
                                               draw_offset) - s->disp_offset;
    uint32_t symbol_index = ch->draw.row * swidth;
    draw_offset += ch->draw.row * pitch;
    for (uint16_t y = ch->draw.row; y < height; y++) {
        if (!nv_draw_row(s, ch, y, dwidth)) {
            return;
        }
        for (uint16_t x = 0; x < dwidth; x++) {
            if (x >= clipx0 && x < clipx1 && y >= clipy0 && y < clipy1) {
                uint8_t symbol;
                if (ch->iifc_bpp4) {
                    uint32_t word_offset = symbol_index / 8;
                    uint32_t symbol_offset = (symbol_index % 8 ^ 1) * 4;
                    symbol = word_offset < ch->iifc_image.have ?
                        ((ch->iifc_image.words[word_offset] >> symbol_offset)
                         & 0xF) : 0;
                } else {
                    uint32_t word_offset = symbol_index / 4;
                    uint32_t symbol_offset = symbol_index % 4 * 8;
                    symbol = word_offset < ch->iifc_image.have ?
                        ((ch->iifc_image.words[word_offset] >> symbol_offset)
                         & 0xFF) : 0;
                }
                uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst,
                    draw_offset, x, ch->s2d_color_bytes);
                if (ch->iifc_color_bytes == 4) {
                    uint32_t srccolor = nv_premult_source(
                        ch->iifc_operation, ch->iifc_color_fmt, 4,
                        nv_dma_read32(s, ch->iifc_palette,
                                      ch->iifc_palette_ofs + symbol * 4));
                    if (ch->s2d_color_bytes == 2) {
                        dstcolor = color_565_to_888(dstcolor);
                    }
                    nv_pixel_operation(s, ch, ch->iifc_operation,
                        &dstcolor, &srccolor, 4, dx + x, dy + y);
                    if (ch->s2d_color_bytes == 2) {
                        dstcolor = color_888_to_565(dstcolor);
                    }
                } else if (ch->iifc_color_bytes == 2) {
                    uint32_t srccolor = nv_dma_read16(s, ch->iifc_palette,
                        ch->iifc_palette_ofs + symbol * 2);
                    nv_pixel_operation(s, ch, ch->iifc_operation,
                        &dstcolor, &srccolor, 2, dx + x, dy + y);
                }
                nv_put_pixel(s, ch, draw_offset, x, dstcolor);
            }
            symbol_index++;
        }
        symbol_index += swidth - dwidth;
        draw_offset += pitch;
    }
    nv_redraw_area_nd_off(s, redraw_offset, dwidth, height);
    nv2d_upload_end(s, &ch->iifc_image);
    ch->draw.run = NULL;
}

static void sifc(NV15State *s, gf_channel *ch)
{
    /* dxds/dydt are raw guest scale factors and default to 0; a zero divisor
     * would SIGFPE.  A zero scale is degenerate, so skip the blit. */
    if (ch->sifc_dxds == 0 || ch->sifc_dydt == 0) {
        nv2d_upload_end(s, &ch->sifc_image);
        ch->draw.run = NULL;
        return;
    }
    uint16_t dx = ch->sifc_clip_yx & 0xFFFF;
    uint16_t dy = ch->sifc_clip_yx >> 16;
    uint32_t dsdx = (uint32_t)(1099511627776ULL / ch->sifc_dxds);
    uint32_t dtdy = (uint32_t)(1099511627776ULL / ch->sifc_dydt);
    uint32_t swidth = ch->sifc_shw & 0xFFFF;
    uint32_t dwidth = ch->sifc_clip_hw & 0xFFFF;
    uint32_t height = ch->sifc_clip_hw >> 16;
    uint32_t pitch = ch->s2d_pitch_dst;
    uint32_t draw_offset = ch->s2d_ofs_dst + dy * pitch +
                           dx * ch->s2d_color_bytes;
    uint32_t redraw_offset = nv_dma_lin_lookup(s, ch->s2d_img_dst,
                                               draw_offset) - s->disp_offset;
    int32_t sx0 = ((ch->sifc_syx & 0xFFFF) << 16) - (dx << 20) - 0x80000;
    int32_t sy = (ch->sifc_syx & 0xFFFF0000) - (dy << 20) - 0x80000;
    if (sx0 < 0) {
        sx0 = 0;
    }
    if (sy < 0) {
        sy = 0;
    }
    sy += ch->draw.row * dtdy;
    uint32_t symbol_offset_y = ch->draw.row ? (sy >> 20) * swidth : 0;
    draw_offset += ch->draw.row * pitch;
    for (uint16_t y = ch->draw.row; y < height; y++) {
        if (!nv_draw_row(s, ch, y, dwidth)) {
            return;
        }
        uint32_t sx = sx0;
        for (uint16_t x = 0; x < dwidth; x++) {
            uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst, draw_offset,
                                             x, ch->s2d_color_bytes);
            uint32_t srccolor;
            uint32_t symbol_offset = symbol_offset_y + (sx >> 20);
            /* symbol_offset is driven by guest scale factors independently of
             * the image size; clamp to the image (counted in 32-bit words,
             * so *2 for 16-bit and *4 for 8-bit reinterpretations). */
            uint64_t words = ch->sifc_image.have;
            if (ch->sifc_color_bytes == 4) {
                srccolor = symbol_offset < words ?
                           ch->sifc_image.words[symbol_offset] : 0;
            } else if (ch->sifc_color_bytes == 2) {
                uint16_t *words16 = (uint16_t *)ch->sifc_image.words;
                srccolor = symbol_offset < words * 2 ?
                           words16[symbol_offset] : 0;
            } else {
                uint8_t *words8 = (uint8_t *)ch->sifc_image.words;
                srccolor = symbol_offset < words * 4 ?
                           words8[symbol_offset] : 0;
            }
            srccolor = nv_premult_source(ch->sifc_operation,
                ch->sifc_color_fmt, ch->sifc_color_bytes, srccolor);
            if (ch->sifc_color_bytes == 4 && ch->s2d_color_bytes == 2) {
                dstcolor = color_565_to_888(dstcolor);
            }
            nv_pixel_operation(s, ch, ch->sifc_operation, &dstcolor,
                &srccolor, ch->sifc_color_bytes, dx + x, dy + y);
            if (ch->sifc_color_bytes == 4 && ch->s2d_color_bytes == 2) {
                dstcolor = color_888_to_565(dstcolor);
            }
            nv_put_pixel(s, ch, draw_offset, x, dstcolor);
            sx += dsdx;
        }
        sy += dtdy;
        symbol_offset_y = (sy >> 20) * swidth;
        draw_offset += pitch;
    }
    nv_redraw_area_nd_off(s, redraw_offset, dwidth, height);
    nv2d_upload_end(s, &ch->sifc_image);
    ch->draw.run = NULL;
}

static void copyarea(NV15State *s, gf_channel *ch)
{
    uint16_t sx = ch->blit_syx & 0xFFFF;
    uint16_t sy = ch->blit_syx >> 16;
    uint16_t dx = ch->blit_dyx & 0xFFFF;
    uint16_t dy = ch->blit_dyx >> 16;
    uint16_t width = ch->blit_hw & 0xFFFF;
    uint16_t height = ch->blit_hw >> 16;
    uint32_t spitch = ch->s2d_pitch_src;
    uint32_t dpitch = ch->s2d_pitch_dst;
    uint32_t src_offset = ch->s2d_ofs_src;
    uint32_t draw_offset = ch->s2d_ofs_dst;
    bool xdir = dx > sx;
    bool ydir = dy > sy;
    src_offset += (sy + ydir * (height - 1)) * spitch + sx * ch->s2d_color_bytes;
    uint32_t redraw_offset = nv_dma_lin_lookup(s, ch->s2d_img_dst, draw_offset) +
        dy * dpitch + dx * ch->s2d_color_bytes - s->disp_offset;
    draw_offset += (dy + ydir * (height - 1)) * dpitch + dx * ch->s2d_color_bytes;
    uint32_t key_mask;
    bool key_enabled = nv_color_key(ch, ch->s2d_color_bytes,
                                    ch->s2d_color_fmt == 2 ||
                                    ch->s2d_color_fmt == 3, &key_mask) &&
                       ch->blit_color_key_enable;
    src_offset += ch->draw.row * spitch * (1 - 2 * ydir);
    draw_offset += ch->draw.row * dpitch * (1 - 2 * ydir);
    for (uint16_t y = ch->draw.row; y < height; y++) {
        if (!nv_draw_row(s, ch, y, width)) {
            return;
        }
        for (uint16_t x = 0; x < width; x++) {
            uint16_t xa = xdir ? width - x - 1 : x;
            uint32_t srccolor = nv_get_pixel(s, ch->s2d_img_src,
                src_offset, xa, ch->s2d_color_bytes);
            int px = dx + xa, py = ydir ? dy + height - y - 1 : dy + y;

            if (!nv_in_clip(ch, ch->blit_clip_enable, px, py)) {
                continue;
            }
            if (!key_enabled || ((srccolor ^ ch->chroma_color) & key_mask)) {
                uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst,
                    draw_offset, xa, ch->s2d_color_bytes);
                nv_pixel_operation(s, ch, ch->blit_operation,
                    &dstcolor, &srccolor, ch->s2d_color_bytes, px, py);
                nv_put_pixel(s, ch, draw_offset, xa, dstcolor);
            }
        }
        src_offset += spitch * (1 - 2 * ydir);
        draw_offset += dpitch * (1 - 2 * ydir);
    }
    nv_redraw_area_nd_off(s, redraw_offset, width, height);
    ch->draw.run = NULL;
}

static void m2mf(NV15State *s, gf_channel *ch)
{
    uint32_t notifier = ch->schs[ch->draw.subc].notifier;
    uint32_t src_offset = ch->m2mf_src_offset +
                          ch->draw.row * ch->m2mf_src_pitch;
    uint32_t dst_offset = ch->m2mf_dst_offset +
                          ch->draw.row * ch->m2mf_dst_pitch;
    for (uint32_t y = ch->draw.row; y < ch->m2mf_line_count; y++) {
        if (!nv_draw_row(s, ch, y, 0)) {
            return;
        }
        /* draw.arg: bytes of this line that are complete */
        ch->draw.arg += nv_dma_copy(s, ch->m2mf_dst, dst_offset + ch->draw.arg,
                                    ch->m2mf_src, src_offset + ch->draw.arg,
                                    ch->m2mf_line_length - ch->draw.arg);
        if (ch->draw.arg < ch->m2mf_line_length) {
            ch->draw.row = y;
            return;
        }
        ch->draw.arg = 0;
        src_offset += ch->m2mf_src_pitch;
        dst_offset += ch->m2mf_dst_pitch;
    }
    uint32_t dma_target = nv_ramin_read32(s, ch->m2mf_dst) >> 12 & 0xFF;
    if (dma_target == 0x03 || dma_target == 0x0b) {
        uint32_t redraw_offset = nv_dma_lin_lookup(s, ch->m2mf_dst,
            ch->m2mf_dst_offset) - s->disp_offset;
        uint32_t width = ch->m2mf_line_length / (s->svga_bpp >> 3);
        nv_redraw_area_nd_off(s, redraw_offset, width, ch->m2mf_line_count);
    }
    if ((nv_ramin_read32(s, notifier) & 0xFF) != 0x30) {
        nv_dma_write64(s, notifier, 0x10 + 0x0, nv_get_current_time(s));
        nv_dma_write32(s, notifier, 0x10 + 0x8, 0);
        nv_dma_write32(s, notifier, 0x10 + 0xC, 0);
    }
    ch->draw.run = NULL;
}

/*
 * The colour format can change after the size method made the buffer, so the
 * index can be larger than the image that the guest sent.
 */
static uint32_t tfc_pixel(gf_channel *ch, uint32_t index)
{
    uint64_t words = ch->tfc_image.have;

    if (ch->tfc_color_bytes == 4) {
        return index < words ? ch->tfc_image.words[index] : 0;
    } else if (ch->tfc_color_bytes == 2) {
        return index < words * 2 ? ((uint16_t *)ch->tfc_image.words)[index] : 0;
    } else {
        return index < words * 4 ? ((uint8_t *)ch->tfc_image.words)[index] : 0;
    }
}

static void tfc(NV15State *s, gf_channel *ch)
{
    uint16_t dx = ch->tfc_yx & 0xFFFF;
    uint16_t dy = ch->tfc_yx >> 16;
    int16_t clipx0 = (ch->tfc_clip_wx & 0xFFFF) - dx;
    int16_t clipy0 = (ch->tfc_clip_hy & 0xFFFF) - dy;
    int16_t clipx1 = clipx0 + (ch->tfc_clip_wx >> 16);
    int16_t clipy1 = clipy0 + (ch->tfc_clip_hy >> 16);
    uint32_t width = ch->tfc_hw & 0xFFFF;
    uint32_t height = ch->tfc_hw >> 16;
    uint32_t word_offset = ch->draw.row * width;
    if (ch->tfc_swizzled) {
        for (uint16_t y = ch->draw.row; y < height; y++) {
            if (!nv_draw_row(s, ch, y, width)) {
                return;
            }
            for (uint16_t x = 0; x < width; x++) {
                if (x >= clipx0 && x < clipx1 && y >= clipy0 && y < clipy1) {
                    uint32_t srccolor = tfc_pixel(ch, word_offset);
                    nv_put_pixel_swzs(s, ch, ch->swzs_ofs +
                        nv_swizzle(x + dx, y + dy, ch->swzs_width,
                                   ch->swzs_height) * ch->swzs_color_bytes,
                        srccolor);
                }
                word_offset++;
            }
        }
    } else {
        uint32_t pitch = ch->s2d_pitch_dst;
        uint32_t draw_offset = ch->s2d_ofs_dst + dy * pitch +
                               dx * ch->s2d_color_bytes;
        draw_offset += ch->draw.row * pitch;
        for (uint16_t y = ch->draw.row; y < height; y++) {
            if (!nv_draw_row(s, ch, y, width)) {
                return;
            }
            for (uint16_t x = 0; x < width; x++) {
                if (x >= clipx0 && x < clipx1 && y >= clipy0 && y < clipy1) {
                    uint32_t srccolor = tfc_pixel(ch, word_offset);
                    nv_put_pixel(s, ch, draw_offset, x, srccolor);
                }
                word_offset++;
            }
            draw_offset += pitch;
        }
    }
    nv2d_upload_end(s, &ch->tfc_image);
    ch->draw.run = NULL;
}

/* ---- SIFM: scaled image from memory ------------------------------------ */

/*
 * The COLOR_FORMAT codes that need a conversion (envytools rnndb
 * graph/nv1_ifm.xml); the names give the components from the top bits down.
 */
#define SIFM_A1R5G5B5           1
#define SIFM_X1R5G5B5           2
#define SIFM_A8R8G8B8           3
#define SIFM_X8R8G8B8           4
#define SIFM_V8YB8U8YA8         5
#define SIFM_YB8V8YA8U8         6
#define SIFM_R5G6B5             7
#define SIFM_Y8                 8

/* FORMAT: how POINT counts, and the filter */
#define SIFM_ORIGIN_CENTER      1
#define SIFM_FILTER_BILINEAR    1

/* CCIR 601 */
static uint32_t sifm_yuv(int y, int u, int v)
{
    int l = 298 * (y - 16) + 128;
    int r = (l + 409 * (v - 128)) >> 8;
    int g = (l - 100 * (u - 128) - 208 * (v - 128)) >> 8;
    int b = (l + 516 * (u - 128)) >> 8;

    r = MIN(MAX(r, 0), 255);
    g = MIN(MAX(g, 0), 255);
    b = MIN(MAX(b, 0), 255);
    return 0xFF000000 | r << 16 | g << 8 | b;
}

/* A pixel of the source image, as it is or as A8R8G8B8. */
static uint32_t sifm_texel(NV15State *s, gf_channel *ch, int x, int y,
                           bool raw)
{
    int width = ch->sifm_shw & 0xFFFF, height = ch->sifm_shw >> 16;
    uint32_t v, ofs;
    uint8_t r, g, b;

    x = MIN(MAX(x, 0), width - 1);
    y = MIN(MAX(y, 0), height - 1);
    ofs = ch->sifm_sofs + y * (ch->sifm_sfmt & 0xFFFF);
    if (ch->sifm_color_fmt == SIFM_V8YB8U8YA8 ||
        ch->sifm_color_fmt == SIFM_YB8V8YA8U8) {
        int luma = (ch->sifm_color_fmt == SIFM_V8YB8U8YA8 ? 0 : 8) +
                   (x & 1) * 16;
        int chroma = ch->sifm_color_fmt == SIFM_V8YB8U8YA8 ? 8 : 0;

        v = nv_get_pixel(s, ch->sifm_src, ofs, x >> 1, 4);
        return sifm_yuv(extract32(v, luma, 8), extract32(v, chroma, 8),
                        extract32(v, chroma + 16, 8));
    }
    v = nv_get_pixel(s, ch->sifm_src, ofs, x, ch->sifm_color_bytes);
    if (raw) {
        return v;
    }
    switch (ch->sifm_color_fmt) {
    case SIFM_A1R5G5B5:
    case SIFM_X1R5G5B5:
        EXTRACT_x555_TO_888(v, r, g, b);
        return r << 16 | g << 8 | b |
               (ch->sifm_color_fmt == SIFM_X1R5G5B5 || (v & 0x8000) ?
                0xFF000000 : 0);
    case SIFM_R5G6B5:
        return 0xFF000000 | color_565_to_888(v);
    case SIFM_Y8:
        return 0xFF000000 | v << 16 | v << 8 | v;
    case SIFM_X8R8G8B8:
        return 0xFF000000 | v;
    default:
        return v;
    }
}

/* k is the weight of b in 1/256. */
static uint32_t sifm_blend(uint32_t a, uint32_t b, int k)
{
    uint32_t v = 0;

    for (int i = 0; i < 32; i += 8) {
        v |= ((extract32(a, i, 8) * (256 - k) + extract32(b, i, 8) * k) >> 8)
             << i;
    }
    return v;
}

/* u and v are 12.20 source positions; pixel 0 of the source is at 0. */
static uint32_t sifm_sample(NV15State *s, gf_channel *ch, int64_t u, int64_t v,
                            bool bilinear, bool raw)
{
    int x = u >> 20, y = v >> 20;
    int ku = bilinear ? extract64(u, 12, 8) : 0;
    int kv = bilinear ? extract64(v, 12, 8) : 0;
    uint32_t c = sifm_texel(s, ch, x, y, raw);

    if (ku) {
        c = sifm_blend(c, sifm_texel(s, ch, x + 1, y, raw), ku);
    }
    if (kv) {
        uint32_t d = sifm_texel(s, ch, x, y + 1, raw);

        if (ku) {
            d = sifm_blend(d, sifm_texel(s, ch, x + 1, y + 1, raw), ku);
        }
        c = sifm_blend(c, d, kv);
    }
    return c;
}

/*
 * ORIGIN_CENTER counts POINT from the centre of a source pixel and
 * ORIGIN_CORNER from its corner.
 */
static void sifm(NV15State *s, gf_channel *ch)
{
    bool swizzled = ch->draw.arg;
    int dx = (int16_t)ch->sifm_dyx, dy = (int16_t)(ch->sifm_dyx >> 16);
    int cx = (int16_t)ch->sifm_clip_yx, cy = (int16_t)(ch->sifm_clip_yx >> 16);
    int x0 = MAX(MAX(dx, cx), 0), y0 = MAX(MAX(dy, cy), 0);
    int x1 = MIN(dx + (int)(ch->sifm_dhw & 0xFFFF),
                 cx + (int)(ch->sifm_clip_hw & 0xFFFF));
    int y1 = MIN(dy + (int)(ch->sifm_dhw >> 16),
                 cy + (int)(ch->sifm_clip_hw >> 16));
    int64_t du = (int32_t)ch->sifm_dudx, dv = (int32_t)ch->sifm_dvdy;
    bool center = extract32(ch->sifm_sfmt, 16, 8) == SIFM_ORIGIN_CENTER;
    bool bilinear = extract32(ch->sifm_sfmt, 24, 8) == SIFM_FILTER_BILINEAR;
    int64_t bias = bilinear ? (center ? 0 : -0x80000) : (center ? 0x80000 : 0);
    int64_t u0 = (int16_t)ch->sifm_syx * INT64_C(65536) + bias;
    int64_t v0 = (int16_t)(ch->sifm_syx >> 16) * INT64_C(65536) + bias;
    uint32_t dst_fmt = swizzled ? ch->swzs_fmt & 0xFFFF : ch->s2d_color_fmt;
    uint32_t dst_bytes = swizzled ? ch->swzs_color_bytes : ch->s2d_color_bytes;
    uint32_t pitch = ch->s2d_pitch_dst;
    bool dst_555 = dst_fmt == 2 || dst_fmt == 3;
    bool raw;

    if (x0 >= x1 || y0 >= y1 || !(ch->sifm_shw & 0xFFFF) ||
        !(ch->sifm_shw >> 16)) {
        ch->draw.run = NULL;
        return;
    }
    if (!((u0 | v0 | du | dv) & 0xFFFFF)) {
        bilinear = false;
    }
    switch (ch->sifm_color_fmt) {
    case SIFM_A1R5G5B5:
    case SIFM_X1R5G5B5:
        raw = !bilinear && dst_bytes == 2 && dst_555;
        break;
    case SIFM_R5G6B5:
        raw = !bilinear && dst_bytes == 2 && !dst_555;
        break;
    case SIFM_A8R8G8B8:
        raw = dst_bytes == 4;
        break;
    case SIFM_Y8:
        raw = dst_bytes == 1;
        break;
    default:
        raw = false;
        break;
    }

    for (int y = MAX(y0, (int)ch->draw.row); y < y1; y++) {
        uint32_t draw_offset = ch->s2d_ofs_dst + y * pitch;
        int64_t v = v0 + (y - dy) * dv;

        if (!nv_draw_row(s, ch, y, x1 - x0)) {
            return;
        }
        for (int x = x0; x < x1; x++) {
            uint32_t srccolor = sifm_sample(s, ch, u0 + (x - dx) * du, v,
                                            bilinear, raw);
            uint32_t dstcolor;

            if (!raw && dst_bytes == 2) {
                srccolor = dst_555 ? ((srccolor >> 16) & 0x8000) |
                                     ((srccolor >> 9) & 0x7C00) |
                                     ((srccolor >> 6) & 0x03E0) |
                                     ((srccolor >> 3) & 0x001F)
                                   : color_888_to_565(srccolor);
            }
            if (swizzled) {
                nv_put_pixel_swzs(s, ch, ch->swzs_ofs +
                    nv_swizzle(x, y, ch->swzs_width, ch->swzs_height) *
                    dst_bytes, srccolor);
                continue;
            }
            dstcolor = nv_get_pixel(s, ch->s2d_img_dst, draw_offset, x,
                                    dst_bytes);
            nv_pixel_operation(s, ch, ch->sifm_operation, &dstcolor, &srccolor,
                               dst_bytes, x, y);
            nv_put_pixel(s, ch, draw_offset, x, dstcolor);
        }
    }
    if (!swizzled) {
        uint32_t ofs = ch->s2d_ofs_dst + y0 * pitch + x0 * dst_bytes;

        nv_redraw_area_nd_off(s, nv_dma_lin_lookup(s, ch->s2d_img_dst, ofs) -
                              s->disp_offset, x1 - x0, y1 - y0);
    }
    ch->draw.run = NULL;
}

/* ---- 2D class method executors (dispatched from geforce.c) ------------ */

void nv2d_execute_clip(NV15State *s, gf_channel *ch, uint32_t method,
                       uint32_t param)
{
    if (method == 0x0c0) {
        ch->clip_x = (uint16_t)param;
        ch->clip_y = param >> 16;
    } else if (method == 0x0c1) {
        ch->clip_width = (uint16_t)param;
        ch->clip_height = param >> 16;
    }
}

void nv2d_execute_m2mf(NV15State *s, gf_channel *ch, uint32_t method,
                       uint32_t param)
{
    if (method == 0x061) {
        ch->m2mf_src = param;
    } else if (method == 0x062) {
        ch->m2mf_dst = param;
    } else if (method == 0x0c3) {
        ch->m2mf_src_offset = param;
    } else if (method == 0x0c4) {
        ch->m2mf_dst_offset = param;
    } else if (method == 0x0c5) {
        ch->m2mf_src_pitch = param;
    } else if (method == 0x0c6) {
        ch->m2mf_dst_pitch = param;
    } else if (method == 0x0c7) {
        /* Register widths: envytools hwtest/pgraph_class_m2mf.cc. */
        ch->m2mf_line_length = param & 0x3fffff;
    } else if (method == 0x0c8) {
        ch->m2mf_line_count = param & 0x7ff;
    } else if (method == 0x0c9) {
        ch->m2mf_format = param;
    } else if (method == 0x0ca) {
        ch->m2mf_buffer_notify = param;
        ch->draw.arg = 0;
        nv_draw_start(s, ch, m2mf);
    }
}

void nv2d_execute_rop(NV15State *s, gf_channel *ch, uint32_t method,
                      uint32_t param)
{
    if (method == 0x0c0) {
        ch->rop = param;
    }
}

void nv2d_execute_patt(NV15State *s, gf_channel *ch, uint32_t obj,
                       uint32_t cls, uint32_t method, uint32_t param)
{
    if (method == 0x0c0) {
        ch->patt_color_fmt = param;
        ch->patt_nv1_format = (cls & 0xff) == 0x18;
    } else if (method == 0x0c1) {
        nv_ramin_write32(s, obj + 4,
                         deposit32(nv_ramin_read32(s, obj + 4), 0, 2, param));
    } else if (method == 0x0c2) {
        ch->patt_shape = param;
    } else if (method == 0x0c3) {
        ch->patt_type_color = param == 2;
    } else if (method == 0x0c4) {
        ch->patt_bg_color = param;
    } else if (method == 0x0c5) {
        ch->patt_fg_color = param;
    } else if (method == 0x0c6 || method == 0x0c7) {
        /* Bitmap format 2 counts the bits of a byte from the low end. */
        uint32_t flip = (nv_ramin_read32(s, obj + 4) & 3) == 2 ? 0 : 7;

        for (uint32_t i = 0; i < 32; i++) {
            ch->patt_data_mono[i + (method & 1) * 32] =
                1u << (i ^ flip) & param;
        }
    } else if (method >= 0x100 && method < 0x110) {
        uint32_t i = (method - 0x100) * 4;
        ch->patt_data_color[i] = param & 0xFF;
        ch->patt_data_color[i + 1] = (param >> 8) & 0xFF;
        ch->patt_data_color[i + 2] = (param >> 16) & 0xFF;
        ch->patt_data_color[i + 3] = param >> 24;
    } else if (method >= 0x140 && method < 0x160) {
        uint32_t i = (method - 0x140) * 2;
        ch->patt_data_color[i] = param & 0xFFFF;
        ch->patt_data_color[i + 1] = param >> 16;
    } else if (method >= 0x1c0 && method < 0x200) {
        ch->patt_data_color[method - 0x1c0] = param;
    }
}

void nv2d_execute_gdi(NV15State *s, gf_channel *ch, uint32_t cls,
                      uint32_t method, uint32_t param)
{
    if (method == 0x0bf) {
        ch->gdi_operation = param;
    } else if (method == 0x0c0) {
        ch->gdi_color_fmt = param;
    } else if (method == 0x0c1) {
        ch->gdi_mono_fmt = param;
    } else if (method == 0x0ff) {
        ch->gdi_rect_color = param;
    } else if (method >= 0x100 && method < 0x140) {
        if (method & 1) {
            ch->gdi_rect_wh = param;
            ch->draw.arg = false;
            nv_draw_start(s, ch, gdi_fillrect);
        } else {
            ch->gdi_rect_xy = param;
        }
    } else if (method == 0x17d) {
        ch->gdi_clip_yx0 = param;
    } else if (method == 0x17e) {
        ch->gdi_clip_yx1 = param;
    } else if (method == 0x17f) {
        ch->gdi_rect_color = param;
    } else if (method >= 0x180 && method < 0x1c0) {
        if (method & 1) {
            ch->gdi_rect_yx1 = param;
            ch->draw.arg = true;
            nv_draw_start(s, ch, gdi_fillrect);
        } else {
            ch->gdi_rect_yx0 = param;
        }
    } else if ((method == 0x1fb && cls == 0x004a) ||
               (method == 0x2fb && cls == 0x004b)) {
        ch->gdi_clip_yx0 = param;
    } else if ((method == 0x1fc && cls == 0x004a) ||
               (method == 0x2fc && cls == 0x004b)) {
        ch->gdi_clip_yx1 = param;
    } else if ((method == 0x1fd && cls == 0x004a) ||
               (method == 0x2fd && cls == 0x004b)) {
        ch->gdi_fg_color = param;
    } else if ((method == 0x1fe && cls == 0x004a) ||
               (method == 0x2fe && cls == 0x004b)) {
        ch->gdi_image_swh = param;
    } else if ((method == 0x1ff && cls == 0x004a) ||
               (method == 0x2ff && cls == 0x004b)) {
        ch->gdi_image_xy = param;
        upload_begin(s, &ch->gdi_image, ch->gdi_image_swh, 1);
    } else if ((method >= 0x200 && method < 0x280 && cls == 0x004a) ||
               (method >= 0x300 && method < 0x380 && cls == 0x004b)) {
        if (upload_word(s, &ch->gdi_image, param)) {
            ch->draw.arg = 0;
            nv_draw_start(s, ch, gdi_blit);
        }
    } else if ((method == 0x2f9 && cls == 0x004a) ||
               (method == 0x4f9 && cls == 0x004b)) {
        ch->gdi_clip_yx0 = param;
    } else if ((method == 0x2fa && cls == 0x004a) ||
               (method == 0x4fa && cls == 0x004b)) {
        ch->gdi_clip_yx1 = param;
    } else if ((method == 0x2fb && cls == 0x004a) ||
               (method == 0x4fb && cls == 0x004b)) {
        ch->gdi_bg_color = param;
    } else if ((method == 0x2fc && cls == 0x004a) ||
               (method == 0x4fc && cls == 0x004b)) {
        ch->gdi_fg_color = param;
    } else if ((method == 0x2fd && cls == 0x004a) ||
               (method == 0x4fd && cls == 0x004b)) {
        ch->gdi_image_swh = param;
    } else if ((method == 0x2fe && cls == 0x004a) ||
               (method == 0x4fe && cls == 0x004b)) {
        ch->gdi_image_dwh = param;
    } else if ((method == 0x2ff && cls == 0x004a) ||
               (method == 0x4ff && cls == 0x004b)) {
        ch->gdi_image_xy = param;
        upload_begin(s, &ch->gdi_image, ch->gdi_image_swh, 1);
    } else if ((method >= 0x300 && method < 0x380 && cls == 0x004a) ||
               (method >= 0x500 && method < 0x580 && cls == 0x004b)) {
        if (upload_word(s, &ch->gdi_image, param)) {
            ch->draw.arg = 1;
            nv_draw_start(s, ch, gdi_blit);
        }
    } else if (method == 0x3fd) {
        ch->gdi_clip_yx0 = param;
    } else if (method == 0x3fe) {
        ch->gdi_clip_yx1 = param;
    } else if (method == 0x3ff) {
        ch->gdi_fg_color = param;
    }
}

void nv2d_execute_swzsurf(NV15State *s, gf_channel *ch, uint32_t method,
                          uint32_t param)
{
    if (method == 0x061) {
        ch->swzs_img_obj = param;
    } else if (method == 0x0c0) {
        ch->swzs_fmt = param;
        ch->swzs_width = 1 << ((param >> 16) & 0xff);
        ch->swzs_height = 1 << (param >> 24);
        uint32_t color_fmt = param & 0xffff;
        if (color_fmt == 1) {             /* Y8 */
            ch->swzs_color_bytes = 1;
        } else if (color_fmt == 2 ||      /* X1R5G5B5_Z1R5G5B5 */
                   color_fmt == 4) {      /* R5G6B5 */
            ch->swzs_color_bytes = 2;
        } else if (color_fmt == 0x6 ||    /* X8R8G8B8_Z8R8G8B8 */
                   color_fmt == 0xA ||    /* A8R8G8B8 */
                   color_fmt == 0xB) {    /* Y32 */
            ch->swzs_color_bytes = 4;
        } else {
            qemu_log_mask(LOG_GUEST_ERROR,
                "nv15: unknown swizzled surface color format 0x%02x\n",
                color_fmt);
        }
    } else if (method == 0x0c1) {
        ch->swzs_ofs = param;
    }
}

void nv2d_execute_chroma(NV15State *s, gf_channel *ch, uint32_t method,
                         uint32_t param)
{
    if (method == 0x0c0) {
        ch->chroma_color_fmt = param;
    } else if (method == 0x0c1) {
        ch->chroma_color = param;
    }
}

void nv2d_execute_rect(NV15State *s, gf_channel *ch, uint32_t method,
                       uint32_t param)
{
    if (method == 0x061) {
        ch->rect_clip_enable = nv_context_bound(s, param);
    } else if (method == 0x0bf) {
        ch->rect_operation = param;
    } else if (method == 0x0c0) {
        ch->rect_color_fmt = param;
    } else if (method == 0x0c1) {
        ch->rect_color = param;
    } else if (method >= 0x100 && method < 0x120) {
        if (method & 1) {
            ch->rect_hw = param;
            nv_draw_start(s, ch, rect);
        } else {
            ch->rect_yx = param;
        }
    }
}

/* ---- NV4_LIN (0x5c) / NV4_TRI (0x5d): solid line and triangle ---------- */

/* One solid pixel through the destination surface, honouring the ROP/op. */
static void nv2d_solid_pixel(NV15State *s, gf_channel *ch, uint32_t op,
                             uint32_t color, int px, int py)
{
    if (px < 0 || py < 0) {
        return;
    }
    uint32_t draw_offset = ch->s2d_ofs_dst + (uint32_t)py * ch->s2d_pitch_dst;
    uint32_t dstcolor = nv_get_pixel(s, ch->s2d_img_dst, draw_offset,
                                     (uint32_t)px, ch->s2d_color_bytes);
    uint32_t srccolor = color;
    nv_pixel_operation(s, ch, op, &dstcolor, &srccolor, ch->s2d_color_bytes,
                       (uint32_t)px, (uint32_t)py);
    nv_put_pixel(s, ch, draw_offset, (uint32_t)px, dstcolor);
}

/*
 * A half-open line: Bresenham in the direction of the increasing minor
 * coordinate, where "a tie in a decision whether to increase the minor
 * coordinate" increases it, and "the X[1], Y[1] pixel is not rasterized"
 * (envytools, docs/hw/graph/2d/solid.rst).  Lin32 has 32-bit coordinates, so
 * the distances need more bits.
 */
static void nv2d_lin_draw(NV15State *s, gf_channel *ch)
{
    gf_draw *d = &ch->draw;
    int64_t dx = llabs((int64_t)d->x[1] - d->x[0]);
    int64_t dy = llabs((int64_t)d->y[1] - d->y[0]);
    bool x_major = dx > dy;
    int64_t major = MAX(dx, dy), minor = MIN(dx, dy);
    int sx = d->x[0] < d->x[1] ? 1 : -1;
    int sy = d->y[0] < d->y[1] ? 1 : -1;
    int x = d->x[2], y = d->y[2];
    int64_t err = d->err;

    while (s->engine_work > 0) {
        bool first = x_major ? x == d->x[0] : y == d->y[0];
        bool last = x_major ? x == d->x[1] : y == d->y[1];

        s->engine_work--;
        if (err >= major) {
            err -= 2 * major;
            if (x_major) {
                y += sy;
            } else {
                x += sx;
            }
        }
        if (!(d->arg ? first : last) &&
            nv_in_clip(ch, ch->lin_clip_enable, x, y)) {
            nv2d_solid_pixel(s, ch, ch->lin_operation, ch->lin_color, x, y);
        }
        if (last) {
            d->run = NULL;
            return;
        }
        err += 2 * minor;
        if (x_major) {
            x += sx;
        } else {
            y += sy;
        }
    }
    d->x[2] = x;
    d->y[2] = y;
    d->err = err;
}

static void nv2d_lin_start(NV15State *s, gf_channel *ch,
                           int x0, int y0, int x1, int y1)
{
    gf_draw *d = &ch->draw;
    bool x_major = llabs((int64_t)x1 - x0) > llabs((int64_t)y1 - y0);

    if (x0 == x1 && y0 == y1) {
        return;
    }
    /* arg: the line is drawn from its second point, the one left out. */
    d->arg = x_major ? y1 < y0 : x1 < x0;
    d->x[0] = d->x[2] = d->arg ? x1 : x0;
    d->y[0] = d->y[2] = d->arg ? y1 : y0;
    d->x[1] = d->arg ? x0 : x1;
    d->y[1] = d->arg ? y0 : y1;
    d->err = 0;
    nv_draw_start(s, ch, nv2d_lin_draw);
}

/* The first pixel at or right of edge (ax,ay)-(bx,by), ay < by, in row y. */
static int nv2d_edge_x(int ax, int ay, int bx, int by, int y)
{
    int64_t n = (int64_t)(bx - ax) * (y - ay);
    int d = by - ay;

    return ax + (int)((n > 0 ? n + d - 1 : n) / d);
}

/*
 * The points are in the order of y.  "A triangle will include
 * exactly-horizontal top edges and left edges, but not exactly-horizontal
 * bottom edges nor right edges" (envytools, docs/hw/graph/2d/solid.rst).
 */
static void nv2d_tri_fill(NV15State *s, gf_channel *ch)
{
    const int32_t *px = ch->draw.x, *py = ch->draw.y;
    int ymin = MAX(py[0], 0);
    int ymax = MIN(py[2], 8192);            /* clamp work against wild coords */

    for (int y = MAX(ymin, (int)ch->draw.row); y < ymax; y++) {
        int xa = nv2d_edge_x(px[0], py[0], px[2], py[2], y);
        int xb = (y < py[1]) ? nv2d_edge_x(px[0], py[0], px[1], py[1], y)
                             : nv2d_edge_x(px[1], py[1], px[2], py[2], y);
        int xl = MAX(MIN(xa, xb), 0);
        int xr = MIN(MAX(xa, xb), 16384);
        if (!nv_draw_row(s, ch, y, xl < xr ? xr - xl : 0)) {
            return;
        }
        for (int x = xl; x < xr; x++) {
            if (nv_in_clip(ch, ch->tri_clip_enable, x, y)) {
                nv2d_solid_pixel(s, ch, ch->tri_operation, ch->tri_color,
                                 x, y);
            }
        }
    }
    ch->draw.run = NULL;
}

static void nv2d_tri_start(NV15State *s, gf_channel *ch,
                           int x0, int y0, int x1, int y1, int x2, int y2)
{
    int t;
    if (y0 > y1) { t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
    if (y0 > y2) { t = x0; x0 = x2; x2 = t; t = y0; y0 = y2; y2 = t; }
    if (y1 > y2) { t = x1; x1 = x2; x2 = t; t = y1; y1 = y2; y2 = t; }
    if (y2 == y0) {
        return; /* degenerate / zero height */
    }
    if (y0 < INT16_MIN || y2 > INT16_MAX ||
        MIN(MIN(x0, x1), x2) < INT16_MIN || MAX(MAX(x0, x1), x2) > INT16_MAX) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "nv15: triangle outside the range of the rasterizer\n");
        return;
    }
    ch->draw.x[0] = x0;
    ch->draw.y[0] = y0;
    ch->draw.x[1] = x1;
    ch->draw.y[1] = y1;
    ch->draw.x[2] = x2;
    ch->draw.y[2] = y2;
    nv_draw_start(s, ch, nv2d_tri_fill);
}

/*
 * Every line ends at the last vertex and starts at the one before, whichever
 * method gave that: Windows's nv4_disp draws the first segment of a polygon
 * with LINE and the others, without the shared point, with POLYLINE.
 */
static void nv2d_lin_vertex(NV15State *s, gf_channel *ch, int x, int y,
                            bool draw)
{
    int x0 = ch->lin_x, y0 = ch->lin_y;

    ch->lin_x = x;
    ch->lin_y = y;
    if (draw) {
        nv2d_lin_start(s, ch, x0, y0, x, y);
    }
}

void nv2d_execute_lin(NV15State *s, gf_channel *ch, uint32_t method,
                      uint32_t param)
{
    if (method == 0x061) {
        ch->lin_clip_enable = nv_context_bound(s, param);
    } else if (method == 0x0bf) {
        ch->lin_operation = param;
    } else if (method == 0x0c0) {
        ch->lin_color_fmt = param;
    } else if (method == 0x0c1) {
        ch->lin_color = param;
    } else if (method >= 0x100 && method < 0x120) {
        /* LINE: start, end */
        nv2d_lin_vertex(s, ch, (int16_t)param, (int16_t)(param >> 16),
                        method & 1);
    } else if (method >= 0x120 && method < 0x140) {
        /* LINE32: start x, y, end x, y */
        if (method & 1) {
            nv2d_lin_vertex(s, ch, ch->lin_x32, param, method & 2);
        } else {
            ch->lin_x32 = param;
        }
    } else if (method >= 0x140 && method < 0x160) {
        /* POLYLINE */
        nv2d_lin_vertex(s, ch, (int16_t)param, (int16_t)(param >> 16), true);
    } else if (method >= 0x160 && method < 0x180) {
        /* POLYLINE32: x, y */
        if (method & 1) {
            nv2d_lin_vertex(s, ch, ch->lin_x32, param, true);
        } else {
            ch->lin_x32 = param;
        }
    } else if (method >= 0x180 && method < 0x1a0) {
        /* CPOLYLINE: colour, point */
        if (method & 1) {
            nv2d_lin_vertex(s, ch, (int16_t)param, (int16_t)(param >> 16),
                            true);
        } else {
            ch->lin_color = param;
        }
    } else if (method >= 0x100) {
        NV_TRACE(s, "nv15 LIN unhandled method 0x%03x param 0x%08x\n",
                 method, param);
    }
}

/*
 * Point i of a triangle; -1 is the next point of a mesh, which replaces the
 * oldest of the three and draws.
 */
static void nv2d_tri_vertex(NV15State *s, gf_channel *ch, int i, int x, int y)
{
    bool draw = i < 0 || i == 2;

    if (i < 0) {
        i = ch->tri_next;
    }
    ch->tri_x[i] = x;
    ch->tri_y[i] = y;
    ch->tri_next = (i + 1) % 3;
    if (draw) {
        nv2d_tri_start(s, ch, ch->tri_x[0], ch->tri_y[0], ch->tri_x[1],
                       ch->tri_y[1], ch->tri_x[2], ch->tri_y[2]);
    }
}

void nv2d_execute_tri(NV15State *s, gf_channel *ch, uint32_t method,
                      uint32_t param)
{
    if (method == 0x061) {
        ch->tri_clip_enable = nv_context_bound(s, param);
    } else if (method == 0x0bf) {
        ch->tri_operation = param;
    } else if (method == 0x0c0) {
        ch->tri_color_fmt = param;
    } else if (method == 0x0c1) {
        ch->tri_color = param;
    } else if (method >= 0x0c4 && method < 0x0c7) {
        /* TRIANGLE */
        nv2d_tri_vertex(s, ch, method - 0x0c4, (int16_t)param,
                        (int16_t)(param >> 16));
    } else if (method >= 0x0c8 && method < 0x0ce) {
        /* TRIANGLE32: x, y */
        if (method & 1) {
            nv2d_tri_vertex(s, ch, (method - 0x0c8) >> 1, ch->tri_x32, param);
        } else {
            ch->tri_x32 = param;
        }
    } else if (method >= 0x100 && method < 0x120) {
        /* TRIMESH */
        nv2d_tri_vertex(s, ch, -1, (int16_t)param, (int16_t)(param >> 16));
    } else if (method >= 0x120 && method < 0x140) {
        /* TRIMESH32: x, y */
        if (method & 1) {
            nv2d_tri_vertex(s, ch, -1, ch->tri_x32, param);
        } else {
            ch->tri_x32 = param;
        }
    } else if (method >= 0x140 && method < 0x160) {
        /* CTRIANGLE: colour, three points */
        if (method & 3) {
            nv2d_tri_vertex(s, ch, (method & 3) - 1, (int16_t)param,
                            (int16_t)(param >> 16));
        } else {
            ch->tri_color = param;
        }
    } else if (method >= 0x160 && method < 0x180) {
        /* CTRIMESH: colour, point */
        if (method & 1) {
            nv2d_tri_vertex(s, ch, -1, (int16_t)param,
                            (int16_t)(param >> 16));
        } else {
            ch->tri_color = param;
        }
    } else if (method >= 0x100) {
        NV_TRACE(s, "nv15 TRI unhandled method 0x%03x param 0x%08x\n",
                 method, param);
    }
}

void nv2d_execute_imageblit(NV15State *s, gf_channel *ch, uint32_t method,
                            uint32_t param)
{
    if (method == 0x061) {
        ch->blit_color_key_enable = nv_context_bound(s, param);
    } else if (method == 0x062) {
        ch->blit_clip_enable = nv_context_bound(s, param);
    } else if (method == 0x0bf) {
        ch->blit_operation = param;
    } else if (method == 0x0c0) {
        ch->blit_syx = param;
    } else if (method == 0x0c1) {
        ch->blit_dyx = param;
    } else if (method == 0x0c2) {
        ch->blit_hw = param;
        nv_draw_start(s, ch, copyarea);
    }
}

void nv2d_execute_ifc(NV15State *s, gf_channel *ch, uint32_t method,
                      uint32_t param)
{
    if (method == 0x061) {
        ch->ifc_color_key_enable = nv_context_bound(s, param);
    } else if (method == 0x062) {
        ch->ifc_clip_enable = nv_context_bound(s, param);
    } else if (method == 0x0bf) {
        ch->ifc_operation = param;
    } else if (method == 0x0c0) {
        ch->ifc_color_fmt = param;
        update_color_bytes_ifc(s, ch);
        /* update_color_bytes() leaves ifc_color_bytes at 0 for an unknown
         * format; guard the divide so a bad SET_COLOR_FORMAT cannot crash. */
        ch->ifc_pixels_per_word =
            ch->ifc_color_bytes ? 4 / ch->ifc_color_bytes : 0;
    } else if (method == 0x0c1) {
        ch->ifc_x = 0;
        ch->ifc_y = 0;
        ch->ifc_ofs_x = param & 0xFFFF;
        ch->ifc_ofs_y = param >> 16;
        ch->ifc_draw_offset = ch->s2d_ofs_dst +
            ch->ifc_ofs_y * ch->s2d_pitch_dst +
            ch->ifc_ofs_x * ch->s2d_color_bytes;
        ch->ifc_redraw_offset = nv_dma_lin_lookup(s, ch->s2d_img_dst,
            ch->ifc_draw_offset) - s->disp_offset;
    } else if (method == 0x0c2) {
        ch->ifc_dst_width = param & 0xFFFF;
        ch->ifc_dst_height = param >> 16;
        ch->ifc_clip_x0 = 0;
        ch->ifc_clip_y0 = 0;
        ch->ifc_clip_x1 = ch->ifc_dst_width;
        ch->ifc_clip_y1 = ch->ifc_dst_height;
        if (ch->ifc_clip_enable) {
            int32_t clipx0 = ch->clip_x - ch->ifc_ofs_x;
            int32_t clipy0 = ch->clip_y - ch->ifc_ofs_y;
            int32_t clipx1 = clipx0 + ch->clip_width;
            int32_t clipy1 = clipy0 + ch->clip_height;
            ch->ifc_clip_x0 = MAX((int32_t)ch->ifc_clip_x0, clipx0);
            ch->ifc_clip_y0 = MAX((int32_t)ch->ifc_clip_y0, clipy0);
            ch->ifc_clip_x1 = MIN((int32_t)ch->ifc_clip_x1, clipx1);
            ch->ifc_clip_y1 = MIN((int32_t)ch->ifc_clip_y1, clipy1);
        }
    } else if (method == 0x0c3) {
        ch->ifc_src_width = param & 0xFFFF;
        ch->ifc_src_height = param >> 16;
    } else if (method >= 0x100 && method < 0x800) {
        ifc(s, ch, param);
    }
}

void nv2d_execute_surf2d(NV15State *s, gf_channel *ch, uint32_t method,
                         uint32_t param)
{
    ch->s2d_locked = true;
    if (method == 0x061) {
        ch->s2d_img_src = param;
    } else if (method == 0x062) {
        ch->s2d_img_dst = param;
    } else if (method == 0x0c0) {
        ch->s2d_color_fmt = param;
        uint32_t s2d_color_bytes_prev = ch->s2d_color_bytes;
        nv2d_update_color_bytes_s2d(s, ch);
        if (ch->s2d_color_bytes != s2d_color_bytes_prev &&
            (ch->s2d_color_bytes == 1 || s2d_color_bytes_prev == 1)) {
            update_color_bytes_ifc(s, ch);
            update_color_bytes_sifc(s, ch);
            update_color_bytes_tfc(s, ch);
        }
    } else if (method == 0x0c1) {
        ch->s2d_pitch_src = param & 0xFFFF;
        ch->s2d_pitch_dst = param >> 16;
    } else if (method == 0x0c2) {
        ch->s2d_ofs_src = param;
    } else if (method == 0x0c3) {
        ch->s2d_ofs_dst = param;
    }
}

void nv2d_execute_iifc(NV15State *s, gf_channel *ch, uint32_t method,
                       uint32_t param)
{
    if (method == 0x061) {
        ch->iifc_palette = param;
    } else if (method == 0x0f9) {
        ch->iifc_operation = param;
    } else if (method == 0x0fa) {
        ch->iifc_color_fmt = param;
        nv2d_update_color_bytes_iifc(s, ch);
    } else if (method == 0x0fb) {
        ch->iifc_bpp4 = param;
    } else if (method == 0x0fc) {
        ch->iifc_palette_ofs = param;
    } else if (method == 0x0fd) {
        ch->iifc_yx = param;
    } else if (method == 0x0fe) {
        ch->iifc_dhw = param;
    } else if (method == 0x0ff) {
        ch->iifc_shw = param;
        upload_begin(s, &ch->iifc_image, ch->iifc_shw, ch->iifc_bpp4 ? 4 : 8);
    } else if (method >= 0x100 && method < 0x800) {
        if (upload_word(s, &ch->iifc_image, param)) {
            nv_draw_start(s, ch, iifc);
        }
    }
}

void nv2d_execute_sifc(NV15State *s, gf_channel *ch, uint32_t method,
                       uint32_t param)
{
    if (method == 0x0bf) {
        ch->sifc_operation = param;
    } else if (method == 0x0c0) {
        ch->sifc_color_fmt = param;
        update_color_bytes_sifc(s, ch);
    } else if (method == 0x0c1) {
        ch->sifc_shw = param;
    } else if (method == 0x0c2) {
        ch->sifc_dxds = param;
    } else if (method == 0x0c3) {
        ch->sifc_dydt = param;
    } else if (method == 0x0c4) {
        ch->sifc_clip_yx = param;
    } else if (method == 0x0c5) {
        ch->sifc_clip_hw = param;
    } else if (method == 0x0c6) {
        ch->sifc_syx = param;
        upload_begin(s, &ch->sifc_image, ch->sifc_shw,
                     ch->sifc_color_bytes * 8);
    } else if (method >= 0x100 && method < 0x800) {
        if (upload_word(s, &ch->sifc_image, param)) {
            nv_draw_start(s, ch, sifc);
        }
    }
}

void nv2d_execute_beta(NV15State *s, gf_channel *ch, uint32_t method,
                       uint32_t param)
{
    if (method == 0x0c0) {
        ch->beta = param;
    }
}

void nv2d_execute_tfc(NV15State *s, gf_channel *ch, uint32_t method,
                      uint32_t param)
{
    if (method == 0x061) {
        uint8_t cls8 = nv_ramin_read32(s, param);
        ch->tfc_swizzled = cls8 == 0x52 || cls8 == 0x9e;
    } else if (method == 0x0c0) {
        ch->tfc_color_fmt = param;
        update_color_bytes_tfc(s, ch);
    } else if (method == 0x0c1) {
        ch->tfc_yx = param;
    } else if (method == 0x0c2) {
        ch->tfc_hw = param;
        ch->tfc_upload = param == 0x01000100 && ch->tfc_yx == 0 &&
            ch->tfc_color_fmt == 4 && ch->s2d_color_fmt == 0xA &&
            ch->s2d_pitch_src == 0x0400 && ch->s2d_pitch_dst == 0x0400;
        if (ch->tfc_upload) {
            ch->tfc_upload_offset = ch->s2d_ofs_dst;
        } else {
            upload_begin(s, &ch->tfc_image, ch->tfc_hw,
                         ch->tfc_color_bytes * 8);
        }
    } else if (method == 0x0c3) {
        ch->tfc_clip_wx = param;
    } else if (method == 0x0c4) {
        ch->tfc_clip_hy = param;
    } else if (method >= 0x100 && method < 0x800) {
        if (ch->tfc_upload) {
            nv_dma_write32(s, ch->s2d_img_dst, ch->tfc_upload_offset, param);
            ch->tfc_upload_offset += 4;
        } else if (upload_word(s, &ch->tfc_image, param)) {
            nv_draw_start(s, ch, tfc);
        }
    }
}

void nv2d_execute_sifm(NV15State *s, gf_channel *ch, uint32_t cls,
                       uint32_t method, uint32_t param)
{
    if (method == 0x061) {
        ch->sifm_src = param;
    } else if (method == 0x066) {
        uint8_t surf_cls8 = nv_ramin_read32(s, param);
        bool swizzled = surf_cls8 == 0x52 || surf_cls8 == 0x9e;
        if (cls == 0x0389) {
            ch->sifm_swizzled_0389 = swizzled;
        } else {
            ch->sifm_swizzled = swizzled;
        }
    } else if (method == 0x0c0) {
        ch->sifm_color_fmt = param;
        switch (param) {
        case SIFM_Y8:
            ch->sifm_color_bytes = 1;
            break;
        case SIFM_A1R5G5B5:
        case SIFM_X1R5G5B5:
        case SIFM_R5G6B5:
        case SIFM_V8YB8U8YA8:
        case SIFM_YB8V8YA8U8:
            ch->sifm_color_bytes = 2;
            break;
        case SIFM_A8R8G8B8:
        case SIFM_X8R8G8B8:
            ch->sifm_color_bytes = 4;
            break;
        default:
            qemu_log_mask(LOG_GUEST_ERROR,
                "nv15: unknown sifm color format 0x%02x\n",
                ch->sifm_color_fmt);
        }
    } else if (method == 0x0c1) {
        ch->sifm_operation = param;
    } else if (method == 0x0c2) {
        ch->sifm_clip_yx = param;
    } else if (method == 0x0c3) {
        ch->sifm_clip_hw = param;
    } else if (method == 0x0c4) {
        ch->sifm_dyx = param;
    } else if (method == 0x0c5) {
        ch->sifm_dhw = param;
    } else if (method == 0x0c6) {
        ch->sifm_dudx = param;
    } else if (method == 0x0c7) {
        ch->sifm_dvdy = param;
    } else if (method == 0x100) {
        ch->sifm_shw = param;
    } else if (method == 0x101) {
        ch->sifm_sfmt = param;
    } else if (method == 0x102) {
        ch->sifm_sofs = param;
    } else if (method == 0x103) {
        ch->sifm_syx = param;
        ch->draw.arg = cls == 0x0389 ? ch->sifm_swizzled_0389
                                     : ch->sifm_swizzled;
        nv_draw_start(s, ch, sifm);
    }
}
