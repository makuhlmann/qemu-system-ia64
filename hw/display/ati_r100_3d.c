/*
 * QEMU ATI Radeon R100 fixed-function 3D emulation
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The fixed-function rasteriser of the RV100: register context, vertex fetch,
 * textures, combiners, fog, depth and stencil, blending.  Imported from
 * syunnPC's qemu-system-ia64 hw/display/ati_3d.c (60da5dd..2a8f7bb, the 3D
 * part); the command processor, the 2D packets and the memory controller
 * registers are ati.c's.  References: Linux drivers/gpu/drm/radeon
 * (radeon_reg.h, r100d.h, r100.c), Mesa's classic radeon driver
 * (src/mesa/drivers/dri/radeon), xf86-video-ati.
 *
 * TODO: Implement smooth polygons, ZPASS queries, and external index buffers.
 */

/*
 * The render-target tiling address equations are adapted from Mesa's
 * radeon_span.c.  The following upstream notice applies to those equations:
 *
 * Copyright (C) The Weather Channel, Inc. 2002. All Rights Reserved.
 * Copyright 2000, 2001 ATI Technologies Inc., Ontario, Canada, and
 *                      VA Linux Systems Inc., Fremont, California.
 *
 * The Weather Channel (TM) funded Tungsten Graphics to develop the initial
 * release of the Radeon 8500 driver under the XFree86 license. This notice
 * must be preserved.
 *
 * All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the next
 * paragraph) shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT. IN NO EVENT SHALL
 * THE COPYRIGHT OWNER(S) AND/OR ITS SUPPLIERS BE LIABLE FOR ANY CLAIM,
 * DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 * OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
 * USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * Authors:
 *   Kevin E. Martin <martin@valinux.com>
 *   Gareth Hughes <gareth@valinux.com>
 *   Keith Whitwell <keith@tungstengraphics.com>
 */

#include "qemu/osdep.h"
#include "qemu/cutils.h"
#include <math.h>
#include "ati_int.h"
#include "ati_regs.h"
#include "ati_r100_regs.h"
#include "exec/target_page.h"
#include "qemu/bswap.h"
#include "qemu/log.h"
#include "migration/vmstate.h"

#define R100_CONTEXT_BASE 0x1c00
#define R100_CONTEXT_END  0x1dff
#define R100_MAX_DRAW_VERTICES 16384
#define R100_MAX_DRAW_PIXELS (16U * 1024U * 1024U)
#define R100_MAX_RING_DWORDS (1U << 20)
#define R100_MAX_COMMAND_WORK (2U * R100_MAX_RING_DWORDS)
#define R100_MAX_PACKET_DWORDS (1U << 14)
#define R100_VERTEX_WORK_OVERHEAD 8U
#define R100_MAX_VERTEX_COMPONENTS 64
#define R100_MAX_SAFE_SCREEN_COORD 1048576.0f
#define R100_MAX_SAFE_TEXEL_COORD 1073741824.0f
#define R100_DIRTY_BATCH_RANGES 8

/* Merge local-VRAM pages written by one synchronous draw command. */
typedef struct R100DirtyRange {
    uint64_t start;
    uint64_t end;
} R100DirtyRange;

typedef struct R100DirtyBatch {
    R100DirtyRange ranges[R100_DIRTY_BATCH_RANGES];
    unsigned int count;
} R100DirtyBatch;

typedef struct R100Color {
    float r;
    float g;
    float b;
    float a;
} R100Color;

typedef struct R100Vertex {
    float x;
    float y;
    float z;
    float w;
    float s[3];
    float t[3];
    float q[3];
    R100Color color;
    R100Color specular;
} R100Vertex;

typedef struct R100Stream {
    uint64_t base;
    uint32_t pos;
    uint32_t remaining;
    uint32_t mask;
    bool ring;
} R100Stream;

typedef struct R100TextureAxis {
    int texel[2];
    bool border[2];
    float fraction;
} R100TextureAxis;

typedef struct R100TextureGradients {
    float dsdx[3];
    float dsdy[3];
    float dtdx[3];
    float dtdy[3];
    float dqdx[3];
    float dqdy[3];
} R100TextureGradients;

typedef struct R100TextureLevel {
    unsigned int width;
    unsigned int height;
    unsigned int pitch;
    unsigned int rows;  /* of texels, or of blocks if compressed */
    uint32_t tile;      /* R100_TXO_*_TILE* */
    uint64_t offset;
} R100TextureLevel;

typedef struct R100TextureState {
    uint32_t txformat;
    uint32_t txoffset;
    unsigned int format;
    unsigned int width;
    unsigned int height;
    unsigned int pitch;
    unsigned int cpp;
    unsigned int block_bytes;
    uint64_t offset;
    R100Color border_color;
    unsigned int smode;
    unsigned int tmode;
    bool d3d_border;
    bool yuv_to_rgb;
    unsigned int chroma_func;   /* 0: no key */
    bool chroma_zero;
    uint32_t chroma_clr;
    uint32_t chroma_msk;
    uint32_t filter;
    unsigned int route;
    unsigned int max_level;
    bool nonparametric;
    bool valid;
    bool cube;
    uint64_t face_offset[6];
    unsigned int face;          /* of the current sample */
    bool lambda_valid;
    float lambda;
    R100TextureLevel level[16];
} R100TextureState;

typedef struct R100TextureBlock {
    uint64_t address;
    uint64_t sample;
    unsigned int bytes;
    uint8_t data[16];
    R100Color palette[4];
    float alpha[8];
    unsigned int format;
    bool alpha_in_map;
    bool decoded;
} R100TextureBlock;

typedef struct R100TextureBlockCache {
    R100TextureBlock entry[4];
    unsigned int count;
    unsigned int next;
    uint64_t sample;
} R100TextureBlockCache;

typedef struct R100DepthState {
    uint32_t zcntl;
    uint32_t pitch;
    uint32_t offset;
    unsigned int cpp;
    uint32_t mask;
    bool tiled;
    uint8_t stencil_reference;
    uint8_t stencil_mask;
    uint8_t stencil_writemask;
} R100DepthState;

typedef struct R100DrawState {
    uint64_t generation;
    bool valid;
    uint32_t pp_cntl;
    uint32_t rb_cntl;
    unsigned int color_format;
    unsigned int color_cpp;
    uint32_t color_pitch_reg;
    uint32_t color_pitch;
    uint32_t color_offset;
    uint32_t color_mask;
    uint32_t plane_mask;
    unsigned int color_rop;
    bool color_reads_destination;
    int clip_left, clip_right, clip_top, clip_bottom;
    R100DepthState depth;
    R100TextureState texture[3];
    R100TextureBlockCache texture_cache[3];
    uint8_t coordinate_mask;
    bool specular_rgb;
    bool specular_alpha;
    bool texture_memory_local;
    bool chroma_kill;           /* the key drops this fragment */
    bool smooth;                /* the coverage goes into the alpha */
    float coverage;
    ATIReduce reduce;
} R100DrawState;

static uint32_t *r100_context_reg(ATIR100State *r, hwaddr addr)
{
    if (addr < R100_CONTEXT_BASE || addr > R100_CONTEXT_END ||
        (addr & 3)) {
        return NULL;
    }
    return &r->context[(addr - R100_CONTEXT_BASE) / 4];
}

static uint32_t r100_context_read(const ATIR100State *r, hwaddr addr)
{
    return r->context[(addr - R100_CONTEXT_BASE) / 4];
}

static uint32_t *r100_register_ptr(ATIR100State *r, hwaddr addr)
{
    uint32_t *reg = r100_context_reg(r, addr);

    if (reg != NULL) {
        return reg;
    }
    if (addr >= R100_PP_CUBIC_OFFSET_T1_0 &&
        addr < R100_PP_CUBIC_OFFSET_T1_0 + sizeof(r->cubic_offset) &&
        !(addr & 3)) {
        return &r->cubic_offset[(addr - R100_PP_CUBIC_OFFSET_T1_0) / 4];
    }
    switch (addr) {
    case R100_RE_TOP_LEFT:
        return &r->re_top_left;
    case R100_RE_MISC:
        return &r->re_misc;
    case R100_SE_VTX_FMT:
        return &r->se_vtx_fmt;
    case R100_SE_VF_CNTL:
        return &r->se_vf_cntl;
    case R100_RB3D_DEPTHCLEARVALUE:
        return &r->depth_clear_value;
    case R100_RB3D_ZMASKOFFSET:
        return &r->zmask_offset;
    default:
        return NULL;
    }
}

static uint32_t r100_merge_write(uint32_t old, hwaddr addr, uint64_t data,
                                 unsigned int size)
{
    unsigned int offset = addr & 3;

    if (size == 4 && offset == 0) {
        return data;
    }
    if (size > 4 || offset + size > 4) {
        return old;
    }
    return deposit32(old, offset * 8, size * 8, data);
}

static uint64_t r100_extract_read(uint32_t value, hwaddr addr,
                                  unsigned int size)
{
    unsigned int offset = addr & 3;

    if (size == 4 && offset == 0) {
        return value;
    }
    if (size > 4 || offset + size > 4) {
        return 0;
    }
    return extract32(value, offset * 8, size * 8);
}

static uint64_t r100_fb_start(ATIVGAState *s)
{
    return (uint64_t)(ati_r100_reg(s, R100_MC_FB_LOCATION) & 0xffffU) << 16;
}

static uint64_t r100_fb_top(ATIVGAState *s)
{
    return (uint64_t)(ati_r100_reg(s, R100_MC_FB_LOCATION) >> 16) << 16 |
           0xffffU;
}

static bool r100_programmed_vram_span(ATIVGAState *s, uint64_t address,
                                      uint64_t length, uint64_t *offset,
                                      uint64_t *span)
{
    uint64_t start = r100_fb_start(s);
    uint64_t top = r100_fb_top(s);
    uint64_t local;

    if (!length || top < start || address < start || address > top) {
        return false;
    }
    local = address - start;
    if (local >= s->vga.vram_size) {
        return false;
    }
    *offset = local;
    *span = MIN(length, MIN(top - address + 1,
                            s->vga.vram_size - local));
    return true;
}

static bool r100_zero_vram_span(ATIVGAState *s, uint64_t address,
                                uint64_t length, uint64_t *offset,
                                uint64_t *span)
{
    uint64_t start = r100_fb_start(s);
    uint64_t top = r100_fb_top(s);

    /* Keep a zero-based view only while no valid framebuffer window exists. */
    if (!length || top >= start || address >= s->vga.vram_size) {
        return false;
    }
    *offset = address;
    *span = MIN(length, s->vga.vram_size - address);
    return true;
}

bool ati_r100_gpu_vram_offset(ATIVGAState *s, uint64_t address,
                              uint64_t length, uint64_t *offset)
{
    uint64_t span;

    return (r100_programmed_vram_span(s, address, length, offset, &span) ||
            r100_zero_vram_span(s, address, length, offset, &span)) &&
           span == length;
}

static const uint8_t *r100_local_vram_ptr(ATIVGAState *s, uint64_t address,
                                         uint64_t length)
{
    uint64_t offset;
    uint64_t span;

    return r100_programmed_vram_span(s, address, length, &offset, &span) &&
           span == length ? s->vga.vram_ptr + offset : NULL;
}

static bool r100_in_gart(ATIVGAState *s, uint64_t address)
{
    return (ati_r100_reg(s, R100_AIC_CNTL) & R100_PCIGART_TRANSLATE_EN) &&
           address >= ati_r100_reg(s, R100_AIC_LO_ADDR) &&
           address <= ati_r100_reg(s, R100_AIC_HI_ADDR);
}

bool ati_r100_gart_contains(ATIVGAState *s, uint64_t address,
                            uint64_t length)
{
    return length && length - 1 <= UINT64_MAX - address &&
           r100_in_gart(s, address) &&
           address + length - 1 <= ati_r100_reg(s, R100_AIC_HI_ADDR);
}

static bool r100_translate_gart(ATIVGAState *s, uint64_t address,
                                uint64_t length, uint64_t *translated,
                                uint64_t *span)
{
    uint32_t table = ati_r100_reg(s, R100_AIC_PT_BASE) & ~0xfffU;
    uint32_t entry;
    uint64_t page;

    page = (address - ati_r100_reg(s, R100_AIC_LO_ADDR)) >> 12;
    if (page > (UINT32_MAX - table) / 4 ||
        pci_dma_read(&s->dev, table + page * 4,
                     &entry, sizeof(entry)) != MEMTX_OK) {
        return false;
    }
    *translated = (uint64_t)(le32_to_cpu(entry) & ~0xfffU) |
                  (address & 0xfffU);
    *span = MIN(length, MIN(0x1000U - (address & 0xfffU),
                            (uint64_t)ati_r100_reg(s, R100_AIC_HI_ADDR) -
                            address + 1));
    return true;
}

static void r100_cap_span_at(uint64_t address, uint64_t boundary,
                             uint64_t *span)
{
    if (address < boundary) {
        *span = MIN(*span, boundary - address);
    }
}

static bool r100_gpu_decode(ATIVGAState *s, uint64_t address,
                            uint64_t length, bool *vram,
                            uint64_t *translated, uint64_t *span)
{
    uint64_t fb_start = r100_fb_start(s);
    uint64_t fb_top = r100_fb_top(s);

    if (r100_programmed_vram_span(s, address, length, translated, span)) {
        *vram = true;
        return true;
    }
    if (r100_in_gart(s, address)) {
        *vram = false;
        if (!r100_translate_gart(s, address, length, translated, span)) {
            return false;
        }
        if (fb_top >= fb_start && s->vga.vram_size) {
            r100_cap_span_at(address, fb_start, span);
        }
        return true;
    }
    if (r100_zero_vram_span(s, address, length, translated, span)) {
        *vram = true;
        if (ati_r100_reg(s, R100_AIC_CNTL) & R100_PCIGART_TRANSLATE_EN) {
            r100_cap_span_at(address, ati_r100_reg(s, R100_AIC_LO_ADDR), span);
        }
        return true;
    }
    if (ati_r100_reg(s, R100_AIC_CNTL) & R100_DIS_OUT_OF_PCI_GART_ACCESS) {
        return false;
    }
    *vram = false;
    *translated = address;
    *span = length;
    if (fb_top >= fb_start && s->vga.vram_size) {
        r100_cap_span_at(address, fb_start, span);
    }
    if (ati_r100_reg(s, R100_AIC_CNTL) & R100_PCIGART_TRANSLATE_EN) {
        r100_cap_span_at(address, ati_r100_reg(s, R100_AIC_LO_ADDR), span);
    }
    return true;
}

bool ati_r100_gpu_access_valid(ATIVGAState *s, uint64_t address,
                               uint64_t length, bool is_write)
{
    uint64_t done = 0;
    uint64_t translated;
    uint64_t span;
    bool vram;

    if (length > UINT64_MAX - address) {
        return false;
    }
    while (done < length) {
        if (!r100_gpu_decode(s, address + done, length - done, &vram,
                             &translated, &span)) {
            return false;
        }
        if (!vram &&
            !dma_memory_valid(pci_get_address_space(&s->dev), translated,
                              span, is_write ? DMA_DIRECTION_FROM_DEVICE :
                                               DMA_DIRECTION_TO_DEVICE,
                              MEMTXATTRS_UNSPECIFIED)) {
            return false;
        }
        done += span;
    }
    return true;
}

bool ati_r100_gpu_ranges_overlap(ATIVGAState *s, uint64_t first,
                                 uint64_t first_length, uint64_t second,
                                 uint64_t second_length, bool *overlap)
{
    uint64_t first_done = 0;

    *overlap = false;
    if (first_length > UINT64_MAX - first ||
        second_length > UINT64_MAX - second) {
        return false;
    }
    while (first_done < first_length) {
        uint64_t first_translated;
        uint64_t first_span;
        uint64_t second_done = 0;
        bool first_vram;

        if (!r100_gpu_decode(s, first + first_done,
                             first_length - first_done, &first_vram,
                             &first_translated, &first_span)) {
            return false;
        }
        while (second_done < second_length) {
            uint64_t second_translated;
            uint64_t second_span;
            bool second_vram;

            if (!r100_gpu_decode(s, second + second_done,
                                 second_length - second_done, &second_vram,
                                 &second_translated, &second_span)) {
                return false;
            }
            if (first_vram == second_vram &&
                first_translated < second_translated + second_span &&
                second_translated < first_translated + first_span) {
                *overlap = true;
                return true;
            }
            second_done += second_span;
        }
        first_done += first_span;
    }
    return true;
}

bool ati_r100_gpu_read(ATIVGAState *s, uint64_t address, void *buf,
                       uint64_t length)
{
    uint8_t *out = buf;
    uint64_t done = 0;
    uint64_t translated;
    uint64_t span;
    bool vram;

    if (length > UINT64_MAX - address) {
        return false;
    }
    while (done < length) {
        if (!r100_gpu_decode(s, address + done, length - done, &vram,
                             &translated, &span)) {
            return false;
        }
        if (vram) {
            memcpy(out + done, s->vga.vram_ptr + translated, span);
        } else if (pci_dma_read(&s->dev, translated, out + done,
                                span) != MEMTX_OK) {
            return false;
        }
        done += span;
    }
    return true;
}

static void r100_dirty_batch_flush(ATIVGAState *s, R100DirtyBatch *batch)
{
    unsigned int i;

    for (i = 0; i < batch->count; i++) {
        R100DirtyRange *range = &batch->ranges[i];

        memory_region_set_dirty(&s->vga.vram, range->start,
                                range->end - range->start);
    }
    batch->count = 0;
}

static void r100_dirty_batch_add(ATIVGAState *s, R100DirtyBatch *batch,
                                 uint64_t offset, uint64_t length)
{
    uint64_t page_size = qemu_target_page_size();
    uint64_t page_mask = page_size - 1;
    uint64_t start = offset & ~page_mask;
    uint64_t end = MIN((offset + length + page_mask) & ~page_mask,
                       s->vga.vram_size);
    unsigned int i = 0;

    while (i < batch->count) {
        R100DirtyRange *range = &batch->ranges[i];

        if (start >= range->start && end <= range->end) {
            return;
        }
        if (start <= range->end && range->start <= end) {
            start = MIN(start, range->start);
            end = MAX(end, range->end);
            batch->ranges[i] = batch->ranges[--batch->count];
            i = 0;
        } else {
            i++;
        }
    }
    if (batch->count == R100_DIRTY_BATCH_RANGES) {
        r100_dirty_batch_flush(s, batch);
    }
    batch->ranges[batch->count++] = (R100DirtyRange) {
        .start = start,
        .end = end,
    };
}

static bool r100_gpu_write(ATIVGAState *s, uint64_t address, const void *buf,
                           uint64_t length, bool dirty,
                           R100DirtyBatch *batch)
{
    const uint8_t *in = buf;
    uint64_t done = 0;
    uint64_t translated;
    uint64_t span;
    bool vram;

    if (length > UINT64_MAX - address) {
        return false;
    }
    while (done < length) {
        if (!r100_gpu_decode(s, address + done, length - done, &vram,
                             &translated, &span)) {
            return false;
        }
        if (vram) {
            memcpy(s->vga.vram_ptr + translated, in + done, span);
            if (dirty) {
                if (batch) {
                    r100_dirty_batch_add(s, batch, translated, span);
                } else {
                    memory_region_set_dirty(&s->vga.vram, translated, span);
                }
            }
        } else if (pci_dma_write(&s->dev, translated, in + done,
                                 span) != MEMTX_OK) {
            return false;
        }
        done += span;
    }
    return true;
}

bool ati_r100_gpu_write(ATIVGAState *s, uint64_t address, const void *buf,
                        uint64_t length, bool dirty)
{
    return r100_gpu_write(s, address, buf, length, dirty, NULL);
}

static bool r100_gpu_read_u32(ATIVGAState *s, uint64_t address,
                              uint32_t *value)
{
    uint32_t raw;

    if (!ati_r100_gpu_read(s, address, &raw, sizeof(raw))) {
        return false;
    }
    *value = le32_to_cpu(raw);
    return true;
}

static uint32_t r100_swap_word(uint32_t value, unsigned int mode)
{
    switch (mode & 3) {
    case 1: /* 16-bit swap */
        return ((value & 0x00ff00ffU) << 8) |
               ((value & 0xff00ff00U) >> 8);
    case 2: /* 32-bit swap */
        return bswap32(value);
    case 3: /* Half-dword swap */
        return value << 16 | value >> 16;
    default:
        return value;
    }
}

static float r100_float(uint32_t value)
{
    float result;

    memcpy(&result, &value, sizeof(result));
    return result;
}

static float r100_clamp_float(float value, float low, float high)
{
    if (!isfinite(value)) {
        return low;
    }
    return MIN(MAX(value, low), high);
}

static uint8_t r100_float_to_u8(float value)
{
    return (uint8_t)(r100_clamp_float(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

static unsigned int r100_vertex_dwords(uint32_t format)
{
    unsigned int size = 2;

    size += !!(format & R100_VTX_FMT_Z);
    size += !!(format & R100_VTX_FMT_W0);
    size += (format & R100_VTX_FMT_FPCOLOR) ? 3 : 0;
    size += !!(format & R100_VTX_FMT_FPALPHA);
    size += !!(format & R100_VTX_FMT_PKCOLOR);
    size += (format & R100_VTX_FMT_FPSPEC) ? 3 : 0;
    size += !!(format & R100_VTX_FMT_FPFOG);
    size += !!(format & R100_VTX_FMT_PKSPEC);
    size += (format & R100_VTX_FMT_ST0) ? 2 : 0;
    size += (format & R100_VTX_FMT_ST1) ? 2 : 0;
    size += !!(format & R100_VTX_FMT_Q1);
    size += (format & R100_VTX_FMT_ST2) ? 2 : 0;
    size += !!(format & R100_VTX_FMT_Q2);
    size += (format & R100_VTX_FMT_ST3) ? 2 : 0;
    size += !!(format & R100_VTX_FMT_Q3);
    size += !!(format & R100_VTX_FMT_Q0);
    size += extract32(format, 15, 3);
    size += (format & R100_VTX_FMT_N0) ? 3 : 0;
    size += (format & R100_VTX_FMT_XY1) ? 2 : 0;
    size += !!(format & R100_VTX_FMT_Z1);
    size += !!(format & R100_VTX_FMT_W1);
    size += !!(format & R100_VTX_FMT_N1);
    return size;
}

/*
 * VF_COLOR_ORDER_RGBA covers the specular dword too: Mesa's software TCL
 * packs both colours R, G, B from byte 0 with ORDER_RGBA set (Mesa 7.11
 * radeon_swtcl.c:129-156, radeon_ioctl.c:154).  Byte 3 is alpha or fog.
 */
static R100Color r100_unpack_color(uint32_t packed, uint32_t vf_cntl)
{
    R100Color c;

    if (vf_cntl & R100_VF_COLOR_ORDER_RGBA) {
        c.r = (packed & 0xff) / 255.0f;
        c.b = ((packed >> 16) & 0xff) / 255.0f;
    } else {
        c.b = (packed & 0xff) / 255.0f;
        c.r = ((packed >> 16) & 0xff) / 255.0f;
    }
    c.g = ((packed >> 8) & 0xff) / 255.0f;
    c.a = ((packed >> 24) & 0xff) / 255.0f;
    return c;
}

static bool r100_parse_vertex(const uint32_t *words, unsigned int count,
                              uint32_t format, uint32_t vf_cntl,
                              R100Vertex *vertex)
{
    unsigned int needed = r100_vertex_dwords(format);
    unsigned int i = 0;

    if (count < needed) {
        return false;
    }

    vertex->x = r100_float(words[i++]);
    vertex->y = r100_float(words[i++]);
    vertex->z = (format & R100_VTX_FMT_Z) ? r100_float(words[i++]) : 0.0f;
    vertex->w = (format & R100_VTX_FMT_W0) ? r100_float(words[i++]) : 1.0f;
    vertex->color = (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
    vertex->specular = (R100Color) { 0.0f, 0.0f, 0.0f, 0.0f };
    vertex->q[0] = vertex->q[1] = vertex->q[2] = 1.0f;

    if (format & R100_VTX_FMT_FPCOLOR) {
        vertex->color.r = r100_float(words[i++]);
        vertex->color.g = r100_float(words[i++]);
        vertex->color.b = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_FPALPHA) {
        vertex->color.a = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_PKCOLOR) {
        vertex->color = r100_unpack_color(words[i++], vf_cntl);
    }
    if (format & R100_VTX_FMT_FPSPEC) {
        vertex->specular.r = r100_float(words[i++]);
        vertex->specular.g = r100_float(words[i++]);
        vertex->specular.b = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_FPFOG) {
        vertex->specular.a = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_PKSPEC) {
        vertex->specular = r100_unpack_color(words[i++], vf_cntl);
    }

    /*
     * Q0 follows T0 although its format bit comes after Q3: Mesa emits s0,
     * t0, q0 together (Mesa 7.11 radeon_swtcl.c:83-88,198 and
     * radeon_maos_vbtmp.h:217-229; XFree86 4.3 radeon_maos_vbtmp.h:241-252).
     */
    if (format & R100_VTX_FMT_ST0) {
        vertex->s[0] = r100_float(words[i++]);
        vertex->t[0] = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_Q0) {
        vertex->q[0] = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_ST1) {
        vertex->s[1] = r100_float(words[i++]);
        vertex->t[1] = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_Q1) {
        vertex->q[1] = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_ST2) {
        vertex->s[2] = r100_float(words[i++]);
        vertex->t[2] = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_Q2) {
        vertex->q[2] = r100_float(words[i++]);
    }
    if (format & R100_VTX_FMT_ST3) {
        i += 2;
    }
    i += !!(format & R100_VTX_FMT_Q3);
    i += extract32(format, 15, 3);
    if (format & R100_VTX_FMT_N0) {
        i += 3;
    }
    if (format & R100_VTX_FMT_XY1) {
        i += 2;
    }
    i += !!(format & R100_VTX_FMT_Z1);
    i += !!(format & R100_VTX_FMT_W1);
    if (format & R100_VTX_FMT_N1) {
        i++;
    }
    return i == needed;
}

/* Coordinate sets that an enabled unit samples with PERSPECTIVE_ENABLE. */
static uint8_t r100_perspective_sets(ATIR100State *r)
{
    uint32_t pp_cntl = r100_context_read(r, R100_PP_CNTL);
    uint8_t sets = 0;
    unsigned int unit;

    for (unit = 0; unit < 3; unit++) {
        uint32_t txformat = r100_context_read(r, R100_PP_TXFORMAT_0 +
                                                 unit * 0x18);
        unsigned int route = extract32(txformat,
                                       R100_TXFORMAT_ST_ROUTE_SHIFT, 2);

        if ((pp_cntl & BIT(4 + unit)) && route < 3 &&
            (txformat & R100_TXFORMAT_PERSPECTIVE_ENABLE)) {
            sets |= BIT(route);
        }
    }
    return sets;
}

/*
 * SE_COORD_FMT says whether W0 holds w or 1/w and whether x, y and z are
 * already divided by w: Mesa sends clip coordinates with w or projected ones
 * with 1/w (Mesa 7.11 radeon_swtcl.c:284-295), XP 3790's Direct3D screen
 * coordinates with 1/w.  The coordinates of perspective units are scaled by
 * 1/w here, so that their interpolated s/q and t/q are perspective correct.
 */
static void r100_transform_vertex(ATIVGAState *s, R100Vertex *v,
                                  uint8_t perspective_sets)
{
    uint32_t se_cntl = r100_context_read(&s->r100, R100_SE_CNTL);
    uint32_t coord_fmt = r100_context_read(&s->r100, R100_SE_COORD_FMT);
    float rhw = v->w;
    unsigned int i;

    if (coord_fmt & R100_VTX_W0_IS_NOT_1_OVER_W0) {
        rhw = v->w != 0.0f ? 1.0f / v->w : 1.0f;
    }
    if (!(coord_fmt & R100_VTX_XY_PRE_MULT_1_OVER_W0)) {
        v->x *= rhw;
        v->y *= rhw;
    }
    if (!(coord_fmt & R100_VTX_Z_PRE_MULT_1_OVER_W0)) {
        v->z *= rhw;
    }
    if (se_cntl & R100_VPORT_XY_XFORM_ENABLE) {
        v->x = v->x * r100_float(r100_context_read(&s->r100,
                                                   R100_SE_VPORT_XSCALE)) +
               r100_float(r100_context_read(&s->r100, R100_SE_VPORT_XOFFSET));
        v->y = v->y * r100_float(r100_context_read(&s->r100,
                                                   R100_SE_VPORT_YSCALE)) +
               r100_float(r100_context_read(&s->r100, R100_SE_VPORT_YOFFSET));
    }
    if (se_cntl & R100_VPORT_Z_XFORM_ENABLE) {
        v->z = v->z * r100_float(r100_context_read(&s->r100,
                                                   R100_SE_VPORT_ZSCALE)) +
               r100_float(r100_context_read(&s->r100, R100_SE_VPORT_ZOFFSET));
    }
    for (i = 0; i < 3; i++) {
        if (perspective_sets & BIT(i)) {
            v->s[i] *= rhw;
            v->t[i] *= rhw;
            v->q[i] *= rhw;
        }
    }
}

static bool r100_vertex_valid(const R100Vertex *v)
{
    unsigned int i;

    if (!isfinite(v->x) || !isfinite(v->y) || !isfinite(v->z) ||
        !isfinite(v->w) || fabsf(v->x) > R100_MAX_SAFE_SCREEN_COORD ||
        fabsf(v->y) > R100_MAX_SAFE_SCREEN_COORD ||
        !isfinite(v->color.r) || !isfinite(v->color.g) ||
        !isfinite(v->color.b) || !isfinite(v->color.a) ||
        !isfinite(v->specular.r) || !isfinite(v->specular.g) ||
        !isfinite(v->specular.b) || !isfinite(v->specular.a)) {
        return false;
    }
    for (i = 0; i < 3; i++) {
        if (!isfinite(v->s[i]) || !isfinite(v->t[i]) ||
            !isfinite(v->q[i])) {
            return false;
        }
    }
    return true;
}

static R100Color r100_decode_color(uint32_t raw, unsigned int format)
{
    R100Color c = { 0.0f, 0.0f, 0.0f, 1.0f };

    switch (format) {
    case 3: /* ARGB1555 */
        c.a = (raw & 0x8000) ? 1.0f : 0.0f;
        c.r = ((raw >> 10) & 0x1f) / 31.0f;
        c.g = ((raw >> 5) & 0x1f) / 31.0f;
        c.b = (raw & 0x1f) / 31.0f;
        break;
    case 4: /* RGB565 */
        c.r = ((raw >> 11) & 0x1f) / 31.0f;
        c.g = ((raw >> 5) & 0x3f) / 63.0f;
        c.b = (raw & 0x1f) / 31.0f;
        break;
    case 6: /* ARGB8888 */
        c.a = ((raw >> 24) & 0xff) / 255.0f;
        c.r = ((raw >> 16) & 0xff) / 255.0f;
        c.g = ((raw >> 8) & 0xff) / 255.0f;
        c.b = (raw & 0xff) / 255.0f;
        break;
    case 7: /* RGB332 */
        c.r = ((raw >> 5) & 7) / 7.0f;
        c.g = ((raw >> 2) & 7) / 7.0f;
        c.b = (raw & 3) / 3.0f;
        break;
    case 8: /* Y8 */
        c.r = c.g = c.b = (raw & 0xff) / 255.0f;
        break;
    case 9: /* RGB8 */
        c.r = c.g = c.b = c.a = (raw & 0xff) / 255.0f;
        break;
    case 15: /* ARGB4444 */
        c.a = ((raw >> 12) & 0xf) / 15.0f;
        c.r = ((raw >> 8) & 0xf) / 15.0f;
        c.g = ((raw >> 4) & 0xf) / 15.0f;
        c.b = (raw & 0xf) / 15.0f;
        break;
    default:
        break;
    }
    return c;
}

static uint32_t r100_encode_color(R100DrawState *draw, R100Color c,
                                  unsigned int format, int x, int y)
{
    uint32_t a = r100_float_to_u8(c.a);
    uint32_t r = r100_float_to_u8(c.r);
    uint32_t g = r100_float_to_u8(c.g);
    uint32_t b = r100_float_to_u8(c.b);

    if (draw->reduce.mode != ATI_REDUCE_TRUNCATE) {
        uint32_t rgb = ati_reduce(&draw->reduce, format, r << 16 | g << 8 | b,
                                  x, y);

        r = (rgb >> 16) & 0xff;
        g = (rgb >> 8) & 0xff;
        b = rgb & 0xff;
    }

    switch (format) {
    case 3:
        return (a >= 128 ? 0x8000 : 0) | ((r >> 3) << 10) |
               ((g >> 3) << 5) | (b >> 3);
    case 4:
        return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    case 6:
        return a << 24 | r << 16 | g << 8 | b;
    case 7:
        return (r & 0xe0) | ((g >> 3) & 0x1c) | (b >> 6);
    case 8:
        return (r * 77 + g * 150 + b * 29) >> 8;
    case 9:
        /*
         * An intensity: all four channels on a read, red on a write (Rage 128
         * PRO register reference RRG-G04500-C, the datatype 9).  X.Org's EXA
         * code draws its A8 pictures in this format.
         */
        return r;
    case 15:
        return (a >> 4) << 12 | (r >> 4) << 8 |
               (g >> 4) << 4 | (b >> 4);
    default:
        return 0;
    }
}

static unsigned int r100_color_cpp(unsigned int format)
{
    switch (format) {
    case 7:
    case 8:
    case 9:
        return 1;
    case 3:
    case 4:
    case 15:
        return 2;
    case 6:
        return 4;
    default:
        return 0;
    }
}

static bool r100_read_pixel(ATIVGAState *s, uint64_t address,
                            unsigned int cpp, uint32_t *raw)
{
    uint8_t data[4] = { 0 };

    if (!cpp || cpp > sizeof(data) ||
        !ati_r100_gpu_read(s, address, data, cpp)) {
        return false;
    }
    *raw = ldn_le_p(data, cpp);
    return true;
}

static bool r100_write_pixel(ATIVGAState *s, uint64_t address,
                             unsigned int cpp, uint32_t raw,
                             R100DirtyBatch *batch)
{
    uint8_t data[4];

    switch (cpp) {
    case 1:
        stb_p(data, raw);
        break;
    case 2:
        stw_le_p(data, raw);
        break;
    case 4:
        stl_le_p(data, raw);
        break;
    default:
        return false;
    }
    return r100_gpu_write(s, address, data, cpp, true, batch);
}

static int r100_wrap_texel(int value, int size)
{
    value %= size;
    return value < 0 ? value + size : value;
}

static R100TextureAxis r100_texture_axis(float coord, int size,
                                         unsigned int mode, bool d3d_border,
                                         bool linear)
{
    R100TextureAxis axis = { 0 };
    float sample;
    bool use_border = false;
    int count = linear ? 2 : 1;
    int i;

    /* MIRRORED_REPEAT mirrors the continuous coordinate, then clamps it. */
    if (mode == R100_TXFILTER_CLAMP_MIRROR) {
        float period = size * 2.0f;

        coord = fmodf(coord, period);
        if (coord < 0.0f) {
            coord += period;
        }
        if (coord > size) {
            coord = period - coord;
        }
        mode = R100_TXFILTER_CLAMP_LAST;
    }

    /* Mirror-once modes reflect around zero before applying their clamp. */
    if (mode == R100_TXFILTER_MIRROR_CLAMP_LAST ||
        mode == R100_TXFILTER_MIRROR_CLAMP_BORDER ||
        mode == R100_TXFILTER_MIRROR_CLAMP_GL) {
        coord = fabsf(coord);
    }

    switch (mode) {
    case R100_TXFILTER_CLAMP_LAST:
    case R100_TXFILTER_MIRROR_CLAMP_LAST:
        coord = MAX(0.5f, MIN(coord, size - 0.5f));
        break;
    case R100_TXFILTER_CLAMP_BORDER:
    case R100_TXFILTER_CLAMP_GL:
        if (mode == R100_TXFILTER_CLAMP_GL && d3d_border) {
            coord = MAX(-0.5f, MIN(coord, size + 0.5f));
        } else {
            coord = MAX(0.0f, MIN(coord, (float)size));
        }
        use_border = mode == R100_TXFILTER_CLAMP_BORDER || linear ||
                     d3d_border;
        break;
    case R100_TXFILTER_MIRROR_CLAMP_BORDER:
    case R100_TXFILTER_MIRROR_CLAMP_GL:
        if (mode == R100_TXFILTER_MIRROR_CLAMP_GL && d3d_border) {
            coord = MAX(0.5f, MIN(coord, size + 0.5f));
        } else {
            coord = MAX(0.5f, MIN(coord, (float)size));
        }
        use_border = mode == R100_TXFILTER_MIRROR_CLAMP_BORDER || linear ||
                     d3d_border;
        break;
    default:
        break;
    }
    sample = linear ? coord - 0.5f : coord;
    if (!linear && d3d_border && coord == size &&
        (mode == R100_TXFILTER_CLAMP_GL ||
         mode == R100_TXFILTER_MIRROR_CLAMP_GL)) {
        /* GL nearest sampling maps the exact normalized upper edge to N - 1. */
        sample = size - 1;
    }

    axis.texel[0] = floorf(sample);
    axis.texel[1] = axis.texel[0] + 1;
    axis.fraction = sample - axis.texel[0];
    for (i = 0; i < count; i++) {
        int texel = axis.texel[i];

        if (mode == R100_TXFILTER_CLAMP_WRAP) {
            axis.texel[i] = r100_wrap_texel(texel, size);
        } else if (use_border && (texel < 0 || texel >= size)) {
            axis.border[i] = true;
            axis.texel[i] = MIN(MAX(texel, 0), size - 1);
        } else {
            axis.texel[i] = MIN(MAX(texel, 0), size - 1);
        }
    }
    return axis;
}

static unsigned int r100_texture_block_bytes(unsigned int format)
{
    switch (format) {
    case R100_TXFORMAT_DXT1:
        return 8;
    case R100_TXFORMAT_DXT23:
    case R100_TXFORMAT_DXT45:
        return 16;
    default:
        return 0;
    }
}

#define R100_TXO_TILE_MASK (R100_TXO_MACRO_TILE | R100_TXO_MICRO_TILE_X2 | \
                            R100_TXO_MICRO_TILE_OPT)

static unsigned int r100_texture_row_bytes(const R100TextureState *texture,
                                           unsigned int width)
{
    return texture->block_bytes ?
           DIV_ROUND_UP(width, 4) * texture->block_bytes :
           width * texture->cpp;
}

/*
 * The layout of a level of a power-of-two texture.  A micro-tiled one is
 * padded to its tile of 16 bytes by 2 rows, not to 32 bytes, and a level
 * narrower than a macro tile is not macro-tiled (Mesa 7.0 radeon_texstate.c
 * radeonSetTexImages; AMD R5xx Acceleration guide v1.5, section 4.5).
 */
static void r100_texture_level_layout(const R100TextureState *texture,
                                      R100TextureLevel *level)
{
    unsigned int bytes = r100_texture_row_bytes(texture, level->width);
    bool micro;

    level->tile = texture->txoffset & R100_TXO_TILE_MASK;
    if (bytes < 256) {
        level->tile &= ~R100_TXO_MACRO_TILE;
    }
    micro = level->tile & R100_TXO_MICRO_TILE_X2;
    level->pitch = QEMU_ALIGN_UP(bytes, micro ? 16 : 32);
    level->rows = QEMU_ALIGN_UP(
        texture->block_bytes ? DIV_ROUND_UP(level->height, 4) : level->height,
        (micro ? 2 : 1) * (level->tile & R100_TXO_MACRO_TILE ? 8 : 1));
}

static bool r100_texture_info(ATIVGAState *s, unsigned int unit,
                              R100TextureState *texture)
{
    ATIR100State *r = &s->r100;
    uint32_t tex_size;
    uint32_t tex_pitch;

    if (unit >= 3) {
        return false;
    }
    texture->txformat = r100_context_read(
        r, R100_PP_TXFORMAT_0 + unit * 0x18);
    texture->txoffset = r100_context_read(
        r, R100_PP_TXOFFSET_0 + unit * 0x18);
    if (!s->r100_tiling) {
        texture->txoffset &= ~R100_TXO_TILE_MASK;
    }
    tex_size = r100_context_read(r, R100_PP_TEX_SIZE_0 + unit * 8);
    tex_pitch = r100_context_read(r, R100_PP_TEX_PITCH_0 + unit * 8);

    texture->format = texture->txformat & R100_TXFORMAT_FORMAT_MASK;
    texture->block_bytes = r100_texture_block_bytes(texture->format);
    switch (texture->format) {
    case 0: /* I8 */
    case 2: /* RGB332 */
    case 8: /* Y8 */
        texture->cpp = 1;
        break;
    case 1: /* AI88 */
    case 3: /* ARGB1555 */
    case 4: /* RGB565 */
    case 5: /* ARGB4444 */
    case R100_TXFORMAT_VYUY422:
    case R100_TXFORMAT_YVYU422:
        texture->cpp = 2;
        break;
    case 6: /* ARGB8888 */
    case 7: /* RGBA8888 */
        texture->cpp = 4;
        break;
    case R100_TXFORMAT_DXT1:
    case R100_TXFORMAT_DXT23:
    case R100_TXFORMAT_DXT45:
        texture->cpp = 0;
        break;
    default:
        return false;
    }

    if (texture->block_bytes &&
        (texture->txformat & R100_TXFORMAT_NON_POWER2 ||
         texture->txoffset & R100_TXO_MICRO_TILE_OPT)) {
        /* TODO: Implement non-power-of-two compressed textures. */
        return false;
    }
    if (texture->txformat & R100_TXFORMAT_NON_POWER2) {
        texture->width = (tex_size & 0x7ffU) + 1;
        texture->height = ((tex_size >> 16) & 0x7ffU) + 1;
        texture->pitch = (tex_pitch & 0x3fe0U) + 32;
    } else {
        texture->width = 1U << extract32(
            texture->txformat, R100_TXFORMAT_WIDTH_SHIFT, 4);
        texture->height = 1U << extract32(
            texture->txformat, R100_TXFORMAT_HEIGHT_SHIFT, 4);
        texture->pitch = r100_texture_row_bytes(texture, texture->width);
    }
    texture->offset = texture->txoffset & ~0x1fU;
    /*
     * A row can be longer than the pitch: the XAA code of X.Org's radeon driver
     * puts the size, and not the size less one, into PP_TEX_SIZE.
     */
    return texture->width <= 2048 && texture->height <= 2048;
}

static bool r100_prepare_texture(ATIVGAState *s, unsigned int unit,
                                 R100TextureState *texture)
{
    ATIR100State *r = &s->r100;
    uint32_t filter = r100_context_read(r, R100_PP_TXFILTER_0 + unit * 0x18);
    uint32_t coord_fmt = r100_context_read(r, R100_SE_COORD_FMT);

    memset(texture, 0, sizeof(*texture));
    if (!r100_texture_info(s, unit, texture)) {
        return false;
    }
    texture->filter = filter;
    texture->border_color = r100_decode_color(r100_context_read(
        r, R100_PP_BORDER_COLOR_0 + unit * 4), 6);
    texture->smode = extract32(filter, R100_TXFILTER_CLAMP_S_SHIFT, 3);
    texture->tmode = extract32(filter, R100_TXFILTER_CLAMP_T_SHIFT, 3);
    texture->d3d_border = filter & R100_TXFILTER_BORDER_MODE_D3D;
    texture->yuv_to_rgb = unit == 0 && (filter & R100_TXFILTER_YUV_TO_RGB);
    if (texture->txformat & R100_TXFORMAT_CHROMA_KEY_ENABLE) {
        uint32_t misc = r100_context_read(r, R100_PP_MISC);

        texture->chroma_func = extract32(misc, R100_PP_MISC_CHROMA_FUNC_SHIFT,
                                         2);
        texture->chroma_zero = misc & R100_PP_MISC_CHROMA_KEY_ZERO;
        texture->chroma_clr = r100_context_read(r, R100_PP_CHROMA_CLR);
        texture->chroma_msk = r100_context_read(r, R100_PP_CHROMA_MSK);
    }
    if (!(texture->txformat & R100_TXFORMAT_ALPHA_IN_MAP)) {
        texture->border_color.a = 1.0f;
    }
    texture->route = extract32(texture->txformat,
                                R100_TXFORMAT_ST_ROUTE_SHIFT, 2);
    if (texture->route >= 3) {
        return false;
    }
    texture->nonparametric =
        coord_fmt & R100_VTX_ST_NONPARAMETRIC(texture->route);
    texture->max_level = extract32(filter,
                                    R100_TXFILTER_MAX_MIP_LEVEL_SHIFT, 4);
    texture->level[0] = (R100TextureLevel) {
        .width = texture->width,
        .height = texture->height,
        .pitch = texture->pitch,
        .rows = texture->height,
        .tile = texture->txoffset & R100_TXO_TILE_MASK,
        .offset = texture->offset,
    };
    if (texture->txformat & R100_TXFORMAT_CUBIC_MAP_ENABLE) {
        /*
         * The offsets of faces 0 to 4; PP_TXOFFSET has face 5.  S, T and Q are
         * a direction, so the division by the major axis replaces the one by
         * W.  The size of a face is that of face 5.
         */
        const uint32_t *face = unit == 0 ?
            &r->context[(R100_PP_CUBIC_OFFSET_T0_0 - R100_CONTEXT_BASE) / 4] :
            &r->cubic_offset[(unit - 1) * 5];

        texture->cube = true;
        texture->txformat |= R100_TXFORMAT_PERSPECTIVE_ENABLE;
        for (unsigned int i = 0; i < 5; i++) {
            texture->face_offset[i] = face[i] & ~0x1fU;
        }
        texture->face_offset[5] = texture->offset;
    }
    if (texture->txformat & R100_TXFORMAT_NON_POWER2 ||
        texture->txoffset & R100_TXO_MICRO_TILE_OPT) {
        texture->max_level = 0;
    } else {
        unsigned int last_level = MAX(
            extract32(texture->txformat, R100_TXFORMAT_WIDTH_SHIFT, 4),
            extract32(texture->txformat, R100_TXFORMAT_HEIGHT_SHIFT, 4));

        texture->max_level = MIN(texture->max_level, last_level);
        r100_texture_level_layout(texture, &texture->level[0]);
    }
    for (unsigned int i = 1; i <= texture->max_level; i++) {
        const R100TextureLevel *prev = &texture->level[i - 1];
        R100TextureLevel *level = &texture->level[i];

        level->offset = prev->offset + (uint64_t)prev->pitch * prev->rows;
        level->width = MAX(prev->width >> 1, 1U);
        level->height = MAX(prev->height >> 1, 1U);
        r100_texture_level_layout(texture, level);
    }
    texture->valid = true;
    return true;
}

static R100DrawState *r100_draw_state(ATIVGAState *s, R100DrawState *draw)
{
    ATIR100State *r = &s->r100;
    R100DepthState *depth = &draw->depth;
    uint32_t top_left;
    uint32_t width_height;
    uint32_t stencil_refmask;
    uint32_t depth_pitch;
    unsigned int depth_format;

    if (draw->valid && draw->generation == s->r100.generation) {
        return draw;
    }
    draw->generation = s->r100.generation;
    draw->valid = true;
    memset(draw->texture_cache, 0, sizeof(draw->texture_cache));
    draw->pp_cntl = r100_context_read(r, R100_PP_CNTL);
    draw->rb_cntl = r100_context_read(r, R100_RB3D_CNTL);
    /* The bits of the Rage 128's TEX_CNTL and SCALE_3D_CNTL. */
    ati_reduce_init(&draw->reduce,
                    draw->rb_cntl & R100_RB3D_ROUND_ENABLE,
                    draw->rb_cntl & R100_RB3D_DITHER_ENABLE,
                    draw->rb_cntl & R100_RB3D_SCALE_DITHER_ENABLE,
                    draw->rb_cntl & R100_RB3D_DITHER_INIT,
                    draw->rb_cntl & R100_RB3D_ALPHA_BLEND_ENABLE);
    draw->color_format = extract32(draw->rb_cntl,
                                   R100_RB3D_COLOR_FORMAT_SHIFT, 5);
    draw->color_cpp = r100_color_cpp(draw->color_format);
    draw->color_pitch_reg = r100_context_read(r, R100_RB3D_COLORPITCH);
    if (!s->r100_tiling) {
        draw->color_pitch_reg &= ~(R100_COLOR_TILE_ENABLE |
                                   R100_COLOR_MICROTILE_ENABLE);
    }
    draw->color_pitch = draw->color_pitch_reg & 0x1ff8U;
    draw->color_offset = r100_context_read(r, R100_RB3D_COLOROFFSET) & ~0xfU;
    draw->color_mask = draw->color_cpp ?
                      UINT32_MAX >> (32 - 8 * draw->color_cpp) : 0;
    draw->plane_mask = r100_context_read(r, R100_RB3D_PLANEMASK);
    draw->color_rop = extract32(r100_context_read(r, R100_RB3D_ROPCNTL), 8, 4);
    draw->color_reads_destination =
        (draw->rb_cntl & R100_RB3D_ALPHA_BLEND_ENABLE) ||
        ((draw->rb_cntl & R100_RB3D_ROP_ENABLE) &&
         ((draw->color_rop ^ (draw->color_rop >> 1)) & 5)) ||
        ((draw->rb_cntl & R100_RB3D_PLANE_MASK_ENABLE) &&
         (draw->plane_mask & draw->color_mask) != draw->color_mask);
    /*
     * RE_WIDTH_HEIGHT is the inclusive bottom-right corner, not a size: the
     * DRM writes (x2 - 1, y2 - 1) of each clip rectangle beside its top-left
     * (Linux 2.4 radeon_state.c:51-54) and the KMS command checker reads it
     * as the last line (Linux r100.c:1721-1722).
     *
     * SCISSOR_ENABLE gates only the top-left corner. The ATI driver
     * 6.13.10.6153 of Longhorn 4074 sets it exactly when a clip does not start
     * at 0,0; without it the driver leaves the corner of an earlier clip in
     * RE_TOP_LEFT and still writes the bottom-right corner of the viewport.
     */
    top_left = draw->pp_cntl & R100_PP_SCISSOR_ENABLE ? r->re_top_left : 0;
    width_height = r100_context_read(r, R100_RE_WIDTH_HEIGHT);
    draw->clip_left = top_left & 0xffff;
    draw->clip_top = top_left >> 16;
    draw->clip_right = width_height & 0x7ff;
    draw->clip_bottom = (width_height >> 16) & 0x7ff;
    depth->zcntl = r100_context_read(r, R100_RB3D_ZSTENCILCNTL);
    depth_pitch = r100_context_read(r, R100_RB3D_DEPTHPITCH);
    depth->pitch = depth_pitch & 0x1ff8U;
    depth->offset = r100_context_read(r, R100_RB3D_DEPTHOFFSET);
    /*
     * The R100 always tiles the depth buffer, the RV100 does not: Mesa 7.0
     * radeon_screen.c reads it as a linear one unless it sets both bits
     * ("RADEON_DEPTH_HYPERZ").  ATI's driver sets both for Direct3D.
     */
    depth->tiled = s->r100_tiling &&
                   (depth_pitch &
                    (R100_DEPTH_MACROTILE | R100_DEPTH_MICROTILE));
    depth_format = depth->zcntl & 0xf;
    depth->cpp = depth_format == 0 || depth_format == 7 ? 2 : 4;
    depth->mask = depth->cpp == 2 ? 0xffffU :
        (depth_format == 2 || depth_format == 3 || depth_format == 9) ?
        0xffffffU : UINT32_MAX;
    stencil_refmask = r100_context_read(r, R100_RB3D_STENCILREFMASK);
    depth->stencil_reference = extract32(stencil_refmask,
                                          R100_STENCIL_REF_SHIFT, 8);
    depth->stencil_mask = extract32(stencil_refmask,
                                     R100_STENCIL_MASK_SHIFT, 8);
    depth->stencil_writemask = extract32(stencil_refmask,
                                        R100_STENCIL_WRITEMASK_SHIFT, 8);
    draw->coordinate_mask = 0;
    draw->specular_rgb = draw->pp_cntl & R100_PP_SPECULAR_ENABLE;
    draw->specular_alpha = false;
    draw->texture_memory_local = true;
    for (unsigned int unit = 0; unit < 3; unit++) {
        R100TextureState *texture = &draw->texture[unit];
        bool prepared = r100_prepare_texture(s, unit, texture);

        /* A preceding unit's DMA may change PP_CNTL after dispatch began. */
        if ((draw->pp_cntl & BIT(4 + unit)) && prepared) {
            const R100TextureLevel *last = &texture->level[texture->max_level];
            uint64_t length = last->offset - texture->offset +
                (uint64_t)MAX(last->pitch,
                              r100_texture_row_bytes(texture, last->width)) *
                last->rows;

            draw->coordinate_mask |= BIT(texture->route);
            if ((texture->txoffset & R100_TXO_TILE_MASK) ||
                !r100_local_vram_ptr(s, texture->offset, length)) {
                draw->texture_memory_local = false;
            }
            for (unsigned int i = 0; texture->cube && i < 5; i++) {
                if (!r100_local_vram_ptr(s, texture->face_offset[i], length)) {
                    draw->texture_memory_local = false;
                }
            }
        }
        if (draw->pp_cntl & BIT(12 + unit)) {
            uint32_t color = r100_context_read(
                r, R100_PP_TXCBLEND_0 + unit * 0x18);
            uint32_t alpha = r100_context_read(
                r, R100_PP_TXABLEND_0 + unit * 0x18);
            const unsigned int cshift[] = { R100_COMBINER_ARG_A_SHIFT,
                R100_COMBINER_ARG_B_SHIFT, R100_COMBINER_ARG_C_SHIFT };
            const unsigned int ashift[] = { R100_ALPHA_ARG_A_SHIFT,
                R100_ALPHA_ARG_B_SHIFT, R100_ALPHA_ARG_C_SHIFT };

            for (unsigned int arg = 0; arg < 3; arg++) {
                unsigned int c = extract32(color, cshift[arg], 5);

                draw->specular_rgb |= c == 6;
                draw->specular_alpha |= c == 7 ||
                    extract32(alpha, ashift[arg], 4) == 3;
            }
        }
    }
    if (draw->pp_cntl & R100_PP_FOG_ENABLE) {
        uint32_t fog = r100_context_read(r, R100_PP_FOG_COLOR);

        draw->specular_alpha |= !(fog & R100_FOG_TABLE) ||
            (fog & R100_FOG_SOURCE_MASK) == R100_FOG_USE_SPEC_ALPHA;
    }
    if (!draw->texture_memory_local) {
        /* A texture DMA callback can change a later unit's route/combiner. */
        draw->coordinate_mask = 7;
        draw->specular_rgb = true;
        draw->specular_alpha = true;
    }
    return draw;
}

static R100Color r100_decode_texture_color(uint32_t raw,
                                            unsigned int format,
                                            bool alpha_in_map)
{
    R100Color c;

    switch (format) {
    case 0: /* I8 */
        c.r = c.g = c.b = (raw & 0xff) / 255.0f;
        c.a = alpha_in_map ? c.r : 1.0f;
        return c;
    case 1: /* AI88 */
        c.r = c.g = c.b = (raw & 0xff) / 255.0f;
        c.a = ((raw >> 8) & 0xff) / 255.0f;
        break;
    case 2: /* RGB332 */
        return r100_decode_color(raw, 7);
    case 3: /* ARGB1555 */
        c = r100_decode_color(raw, 3);
        break;
    case 4: /* RGB565 */
        return r100_decode_color(raw, 4);
    case 5: /* ARGB4444 */
        c = r100_decode_color(raw, 15);
        break;
    case 6: /* ARGB8888 */
        c = r100_decode_color(raw, 6);
        break;
    case 7: /* RGBA8888 */
        c.r = ((raw >> 24) & 0xff) / 255.0f;
        c.g = ((raw >> 16) & 0xff) / 255.0f;
        c.b = ((raw >> 8) & 0xff) / 255.0f;
        c.a = (raw & 0xff) / 255.0f;
        break;
    case 8: /* Y8 */
        return r100_decode_color(raw, 8);
    default:
        return (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
    }
    if (!alpha_in_map) {
        c.a = 1.0f;
    }
    return c;
}

/* 0 to 255 in each component. */
static R100Color r100_yuv_to_rgb(float y, float cb, float cr)
{
    float r, g, b;

    y = 1.164f * (y - 16.0f);
    cb -= 128.0f;
    cr -= 128.0f;
    r = y + 1.596f * cr;
    g = y - 0.813f * cr - 0.391f * cb;
    b = y + 2.018f * cb;
    return (R100Color) {
        r100_clamp_float(r / 255.0f, 0.0f, 1.0f),
        r100_clamp_float(g / 255.0f, 0.0f, 1.0f),
        r100_clamp_float(b / 255.0f, 0.0f, 1.0f),
        1.0f,
    };
}

static R100Color r100_decode_yuv422(const uint8_t pair[4],
                                    unsigned int format, bool odd,
                                    bool yuv_to_rgb)
{
    unsigned int y;
    unsigned int cb;
    unsigned int cr;

    if (format == R100_TXFORMAT_VYUY422) {
        /* Xorg programs this format for FOURCC_YUY2: Y0 Cb Y1 Cr. */
        y = pair[odd ? 2 : 0];
        cb = pair[1];
        cr = pair[3];
    } else {
        /* Xorg programs this format for FOURCC_UYVY: Cb Y0 Cr Y1. */
        y = pair[odd ? 3 : 1];
        cb = pair[0];
        cr = pair[2];
    }
    if (!yuv_to_rgb) {
        return (R100Color) {
            y / 255.0f, cb / 255.0f, cr / 255.0f, 1.0f,
        };
    }
    return r100_yuv_to_rgb(y, cb, cr);
}


/*
 * MICRO_TILE_X2 is the 16-byte by 2-line micro tile of colour surfaces;
 * MICRO_TILE_OPT is the guide's 16-bit 4x4 one, whose place inside a macro
 * tile no source gives.
 */
static bool r100_texture_pixel_offset(uint32_t tile, unsigned int pitch,
                                      unsigned int cpp, int x, int y,
                                      uint64_t *pixel_offset)
{
    unsigned int tile_width;
    unsigned int tile_height;
    bool macro = tile & R100_TXO_MACRO_TILE;

    if (x < 0 || y < 0) {
        return false;
    }
    if (!(tile & R100_TXO_MICRO_TILE_OPT)) {
        return ati_r100_tile_offset(
            (macro ? ATI_R100_TILE_MACRO : 0) |
            (tile & R100_TXO_MICRO_TILE_X2 ? ATI_R100_TILE_MICRO : 0),
            cpp, pitch, x * cpp, y, pixel_offset);
    }
    if (macro) {
        return false;
    }
    switch (cpp) {
    case 1:
        tile_width = 8;
        tile_height = 4;
        break;
    case 2:
        tile_width = 4;
        tile_height = 4;
        break;
    case 4:
        tile_width = 4;
        tile_height = 2;
        break;
    default:
        return false;
    }
    *pixel_offset = (uint64_t)(y / tile_height) * pitch * tile_height +
                    (uint64_t)(x / tile_width) * 32 +
                    (uint64_t)(y % tile_height) * tile_width * cpp +
                    (uint64_t)(x % tile_width) * cpp;
    return true;
}

static R100Color r100_dxt_interpolate(R100Color a, R100Color b,
                                      unsigned int a_weight,
                                      unsigned int b_weight,
                                      unsigned int divisor)
{
    return (R100Color) {
        (a.r * a_weight + b.r * b_weight) / divisor,
        (a.g * a_weight + b.g * b_weight) / divisor,
        (a.b * a_weight + b.b * b_weight) / divisor,
        (a.a * a_weight + b.a * b_weight) / divisor,
    };
}

static R100TextureBlock *r100_texture_cache_read(ATIVGAState *s,
                                                R100TextureBlockCache *cache,
                                                uint64_t address,
                                                unsigned int bytes)
{
    unsigned int i;
    R100TextureBlock *entry = NULL;
    uint8_t data[16];

    for (i = 0; i < cache->count; i++) {
        if (cache->entry[i].address == address &&
            cache->entry[i].bytes == bytes) {
            entry = &cache->entry[i];
            if (entry->sample == cache->sample) {
                return entry;
            }
            break;
        }
    }
    if (!ati_r100_gpu_read(s, address, data, bytes)) {
        return NULL;
    }
    if (!entry) {
        i = cache->count < ARRAY_SIZE(cache->entry) ? cache->count++ :
            cache->next++ % ARRAY_SIZE(cache->entry);
        entry = &cache->entry[i];
        entry->decoded = false;
    } else if (memcmp(entry->data, data, bytes)) {
        entry->decoded = false;
    }
    memcpy(entry->data, data, bytes);
    entry->address = address;
    entry->bytes = bytes;
    entry->sample = cache->sample;
    return entry;
}

static R100TextureBlock *r100_texture_block(ATIVGAState *s,
                                           R100TextureBlockCache *cache,
                                           const R100TextureLevel *level,
                                           unsigned int block_bytes,
                                           int x, int y)
{
    uint64_t offset;

    if (!r100_texture_pixel_offset(level->tile, level->pitch, 1,
                                   (x >> 2) * block_bytes, y >> 2, &offset)) {
        return NULL;
    }
    return r100_texture_cache_read(s, cache, level->offset + offset,
                                   block_bytes);
}

static R100Color r100_decode_dxt_texel(R100TextureBlock *entry,
                                       unsigned int format,
                                       bool alpha_in_map, int x, int y)
{
    const uint8_t *block = entry->data;
    const uint8_t *color_block = block +
        (format == R100_TXFORMAT_DXT1 ? 0 : 8);
    uint32_t selectors = ldl_le_p(color_block + 4);
    unsigned int index = (y & 3) * 4 + (x & 3);
    unsigned int selector = extract32(selectors, index * 2, 2);
    R100Color *palette = entry->palette;
    float *alpha = entry->alpha;
    R100Color color;

    if (!entry->decoded || entry->format != format ||
        entry->alpha_in_map != alpha_in_map) {
        uint16_t color0 = lduw_le_p(color_block);
        uint16_t color1 = lduw_le_p(color_block + 2);

        palette[0] = r100_decode_color(color0, 4);
        palette[1] = r100_decode_color(color1, 4);
        if (format != R100_TXFORMAT_DXT1 || color0 > color1) {
            palette[2] = r100_dxt_interpolate(palette[0], palette[1], 2, 1, 3);
            palette[3] = r100_dxt_interpolate(palette[0], palette[1], 1, 2, 3);
        } else {
            palette[2] = r100_dxt_interpolate(palette[0], palette[1], 1, 1, 2);
            palette[3] = (R100Color) { 0.0f, 0.0f, 0.0f,
                                       alpha_in_map ? 0.0f : 1.0f };
        }
        if (format == R100_TXFORMAT_DXT45) {
            alpha[0] = block[0] / 255.0f;
            alpha[1] = block[1] / 255.0f;
            if (block[0] > block[1]) {
                for (unsigned int i = 2; i < 8; i++) {
                    alpha[i] = ((8 - i) * alpha[0] + (i - 1) * alpha[1]) / 7;
                }
            } else {
                for (unsigned int i = 2; i < 6; i++) {
                    alpha[i] = ((6 - i) * alpha[0] + (i - 1) * alpha[1]) / 5;
                }
                alpha[6] = 0.0f;
                alpha[7] = 1.0f;
            }
        }
        entry->format = format;
        entry->alpha_in_map = alpha_in_map;
        entry->decoded = true;
    }
    color = palette[selector];
    if (format == R100_TXFORMAT_DXT23) {
        color.a = extract64(ldq_le_p(block), index * 4, 4) / 15.0f;
    } else if (format == R100_TXFORMAT_DXT45) {
        unsigned int alpha_selector = extract64(ldq_le_p(block) >> 16,
                                                 index * 3, 3);

        color.a = alpha[alpha_selector];
    }
    if (!alpha_in_map) {
        color.a = 1.0f;
    }
    return color;
}

/* CHROMA_FUNC: never, always, not equal, equal. */
static bool r100_chroma_hit(const R100TextureState *texture, uint32_t raw)
{
    bool equal = !((raw ^ texture->chroma_clr) & texture->chroma_msk);

    switch (texture->chroma_func) {
    case 0:
        return false;
    case 1:
        return true;
    case 2:
        return !equal;
    default:
        return equal;
    }
}

static R100Color r100_texture_texel(ATIVGAState *s,
                                    const R100TextureState *texture,
                                    const R100TextureLevel *level,
                                    bool border, int x, int y,
                                    R100TextureBlockCache *cache)
{
    unsigned int format = texture->format;
    unsigned int cpp = texture->cpp;
    bool alpha_in_map = texture->txformat & R100_TXFORMAT_ALPHA_IN_MAP;
    uint64_t pixel_offset;
    uint32_t raw;

    if (border) {
        return texture->border_color;
    }
    if (texture->block_bytes) {
        R100TextureBlock *block = r100_texture_block(
            s, cache, level, texture->block_bytes, x, y);

        return block ? r100_decode_dxt_texel(block, format, alpha_in_map,
                                             x, y) :
                       (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
    }
    if (format == R100_TXFORMAT_VYUY422 ||
        format == R100_TXFORMAT_YVYU422) {
        R100TextureBlock *pair;

        if (!r100_texture_pixel_offset(level->tile, level->pitch, cpp,
                                       x & ~1, y, &pixel_offset)) {
            return (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
        }
        pair = r100_texture_cache_read(s, cache,
                                       level->offset + pixel_offset, 4);
        if (!pair) {
            return (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
        }
        return r100_decode_yuv422(pair->data, format, x & 1,
                                  texture->yuv_to_rgb);
    }
    if (!r100_texture_pixel_offset(level->tile, level->pitch, cpp, x, y,
                                   &pixel_offset) ||
        !r100_read_pixel(s, level->offset + pixel_offset, cpp, &raw)) {
        return (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
    }
    if (texture->chroma_zero && r100_chroma_hit(texture, raw)) {
        return (R100Color) { 0 };
    }
    return r100_decode_texture_color(raw, format, alpha_in_map);
}

static R100Color r100_color_lerp(R100Color a, R100Color b, float f)
{
    return (R100Color) {
        a.r + (b.r - a.r) * f,
        a.g + (b.g - a.g) * f,
        a.b + (b.b - a.b) * f,
        a.a + (b.a - a.a) * f,
    };
}

static float r100_texture_lod_bias(uint32_t filter)
{
    int bias = sextract32(filter, R100_TXFILTER_LOD_BIAS_SHIFT, 8);

    /* R100 uses separate fixed-point slopes on either side of zero. */
    return bias < 0 ? bias / 128.0f : bias / 32.0f;
}

static float r100_texture_lambda(const R100TextureState *texture,
                                 const R100TextureGradients *gradients,
                                 unsigned int route, float s, float t, float q,
                                 bool nonparametric)
{
    float s_scale = nonparametric ? 1.0f : texture->width;
    float t_scale = nonparametric ? 1.0f : texture->height;
    float dudx, dudy, dvdx, dvdy;
    float rho;

    if (!gradients) {
        return -INFINITY;
    }
    if (texture->txformat & R100_TXFORMAT_PERSPECTIVE_ENABLE) {
        float qx = q + gradients->dqdx[route];
        float qy = q + gradients->dqdy[route];

        if (qx == 0.0f || qy == 0.0f) {
            return INFINITY;
        }
        dudx = s_scale * ((s + gradients->dsdx[route]) / qx - s / q);
        dvdx = t_scale * ((t + gradients->dtdx[route]) / qx - t / q);
        dudy = s_scale * ((s + gradients->dsdy[route]) / qy - s / q);
        dvdy = t_scale * ((t + gradients->dtdy[route]) / qy - t / q);
    } else {
        dudx = s_scale * gradients->dsdx[route];
        dvdx = t_scale * gradients->dtdx[route];
        dudy = s_scale * gradients->dsdy[route];
        dvdy = t_scale * gradients->dtdy[route];
    }
    rho = MAX(hypotf(dudx, dvdx), hypotf(dudy, dvdy));
    if (isnan(rho) || rho <= 0.0f) {
        return -INFINITY;
    }
    return log2f(rho);
}

/*
 * CHROMA_KEY_NEAREST: the texel nearest to the sample decides about the
 * fragment; CHROMA_KEY_ZERO blends a keyed texel as 0 instead.
 */
static bool r100_chroma_kill(ATIVGAState *s, const R100TextureState *texture,
                             const R100TextureLevel *level,
                             const R100TextureAxis *xaxis,
                             const R100TextureAxis *yaxis)
{
    int i = xaxis->fraction >= 0.5f, j = yaxis->fraction >= 0.5f;
    uint64_t offset;
    uint32_t raw;

    return texture->chroma_func && !texture->chroma_zero &&
           texture->cpp && texture->format <= 7 &&
           !xaxis->border[i] && !yaxis->border[j] &&
           r100_texture_pixel_offset(level->tile, level->pitch, texture->cpp,
                                     xaxis->texel[i], yaxis->texel[j],
                                     &offset) &&
           r100_read_pixel(s, level->offset + offset, texture->cpp, &raw) &&
           r100_chroma_hit(texture, raw);
}

static R100Color r100_sample_texture_level(ATIVGAState *s, R100DrawState *draw,
                                           const R100TextureState *texture,
                                           float s_coord, float t_coord,
                                           bool nonparametric,
                                           unsigned int level_index,
                                           bool linear,
                                           R100TextureBlockCache *shared_cache)
{
    const R100TextureLevel *level = &texture->level[level_index];
    R100TextureLevel face_level;
    R100TextureAxis xaxis;
    R100TextureAxis yaxis;
    R100TextureBlockCache local_cache = { 0 };
    R100TextureBlockCache *cache = shared_cache ? shared_cache : &local_cache;
    float u, v;

    cache->sample++;
    if (texture->cube) {
        face_level = *level;
        face_level.offset += texture->face_offset[texture->face] -
                             texture->offset;
        level = &face_level;
    }
    if (nonparametric) {
        u = s_coord * level->width / texture->width;
        v = t_coord * level->height / texture->height;
    } else {
        u = s_coord * level->width;
        v = t_coord * level->height;
    }
    if (!isfinite(u) || !isfinite(v) ||
        fabsf(u) >= R100_MAX_SAFE_TEXEL_COORD ||
        fabsf(v) >= R100_MAX_SAFE_TEXEL_COORD) {
        return (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
    }

    xaxis = r100_texture_axis(u, level->width, texture->smode,
                              texture->d3d_border, linear);
    yaxis = r100_texture_axis(v, level->height, texture->tmode,
                              texture->d3d_border, linear);
    if (r100_chroma_kill(s, texture, level, &xaxis, &yaxis)) {
        draw->chroma_kill = true;
    }
    if (!linear) {
        return r100_texture_texel(
            s, texture, level, xaxis.border[0] || yaxis.border[0],
            xaxis.texel[0], yaxis.texel[0], cache);
    }
    {
        R100Color c00 = r100_texture_texel(
            s, texture, level, xaxis.border[0] || yaxis.border[0],
            xaxis.texel[0], yaxis.texel[0], cache);
        R100Color c10 = r100_texture_texel(
            s, texture, level, xaxis.border[1] || yaxis.border[0],
            xaxis.texel[1], yaxis.texel[0], cache);
        R100Color c01 = r100_texture_texel(
            s, texture, level, xaxis.border[0] || yaxis.border[1],
            xaxis.texel[0], yaxis.texel[1], cache);
        R100Color c11 = r100_texture_texel(
            s, texture, level, xaxis.border[1] || yaxis.border[1],
            xaxis.texel[1], yaxis.texel[1], cache);

        return r100_color_lerp(
            r100_color_lerp(c00, c10, xaxis.fraction),
            r100_color_lerp(c01, c11, xaxis.fraction), yaxis.fraction);
    }
}

/*
 * Turn a direction into homogeneous coordinates on a face of the cube, as the
 * OpenGL 1.3 specification's table 3.19 has them; Direct3D's are the same.
 * The mapping is linear, so it does for the gradients as well.
 */
static void r100_cube_coordinates(unsigned int face, float *s, float *t,
                                  float *q)
{
    float x = *s, y = *t, z = *q;
    float sc, tc, ma;

    switch (face) {
    case 0:
        sc = -z;
        tc = -y;
        ma = x;
        break;
    case 1:
        sc = z;
        tc = -y;
        ma = -x;
        break;
    case 2:
        sc = x;
        tc = z;
        ma = y;
        break;
    case 3:
        sc = x;
        tc = -z;
        ma = -y;
        break;
    case 4:
        sc = x;
        tc = -y;
        ma = z;
        break;
    default:
        sc = -x;
        tc = -y;
        ma = -z;
        break;
    }
    *s = (sc + ma) / 2;
    *t = (tc + ma) / 2;
    *q = ma;
}

static unsigned int r100_cube_face(float s, float t, float q)
{
    if (fabsf(s) >= fabsf(t) && fabsf(s) >= fabsf(q)) {
        return s < 0.0f;
    }
    if (fabsf(t) >= fabsf(q)) {
        return 2 + (t < 0.0f);
    }
    return 4 + (q < 0.0f);
}

static R100Color r100_sample_texture(ATIVGAState *s, R100DrawState *draw,
                                     unsigned int unit,
                                     const float tex_s[3],
                                     const float tex_t[3],
                                     const float tex_q[3],
                                     const R100TextureGradients *gradients)
{
    R100TextureState *texture = &r100_draw_state(s, draw)->texture[unit];
    R100TextureBlockCache *cache = draw->texture_memory_local &&
        texture->block_bytes ? &draw->texture_cache[unit] : NULL;
    uint32_t filter = texture->filter;
    unsigned int route = texture->route;
    unsigned int min_filter = filter & R100_TXFILTER_MIN_MASK;
    unsigned int max_level = texture->max_level;
    unsigned int level;
    bool nonparametric;
    bool linear;
    float s_coord, t_coord, q;
    float lambda;
    R100TextureGradients face_gradients;

    if (!texture->valid) {
        return (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
    }
    s_coord = tex_s[route];
    t_coord = tex_t[route];
    q = tex_q[route];
    if (texture->cube) {
        texture->face = r100_cube_face(s_coord, t_coord, q);
        r100_cube_coordinates(texture->face, &s_coord, &t_coord, &q);
        if (gradients) {
            face_gradients = *gradients;
            r100_cube_coordinates(texture->face, &face_gradients.dsdx[route],
                                  &face_gradients.dtdx[route],
                                  &face_gradients.dqdx[route]);
            r100_cube_coordinates(texture->face, &face_gradients.dsdy[route],
                                  &face_gradients.dtdy[route],
                                  &face_gradients.dqdy[route]);
            gradients = &face_gradients;
        }
    }
    nonparametric = texture->nonparametric;
    if ((texture->txformat & R100_TXFORMAT_PERSPECTIVE_ENABLE) &&
        (!isfinite(q) || fabsf(q) < 0.00000000000000000001f)) {
        return (R100Color) { 1.0f, 1.0f, 1.0f, 1.0f };
    }
    if ((min_filter == R100_TXFILTER_MIN_NEAREST &&
         !(filter & R100_TXFILTER_MAG_LINEAR)) ||
        (min_filter == R100_TXFILTER_MIN_LINEAR &&
         (filter & R100_TXFILTER_MAG_LINEAR))) {
        /* MIN and MAG choose the same level and texel filter for every LOD. */
        lambda = -INFINITY;
    } else if (!(texture->txformat & R100_TXFORMAT_PERSPECTIVE_ENABLE) &&
               texture->lambda_valid) {
        lambda = texture->lambda;
    } else {
        lambda = r100_texture_lambda(texture, gradients, route, s_coord,
                                     t_coord, q, nonparametric);
        lambda += r100_texture_lod_bias(filter);
        if (!(texture->txformat & R100_TXFORMAT_PERSPECTIVE_ENABLE)) {
            texture->lambda = lambda;
            texture->lambda_valid = true;
        }
    }
    if (texture->txformat & R100_TXFORMAT_PERSPECTIVE_ENABLE) {
        s_coord /= q;
        t_coord /= q;
    }

    /* Two nearest-texel mip modes move the MAG/MIN boundary to lambda 0.5. */
    if (lambda <= ((filter & R100_TXFILTER_MAG_LINEAR) &&
                   (min_filter == R100_TXFILTER_MIN_NEAREST_MIP_NEAREST ||
                    min_filter == R100_TXFILTER_MIN_LINEAR_MIP_NEAREST) ?
                   0.5f : 0.0f)) {
        return r100_sample_texture_level(
            s, draw, texture, s_coord, t_coord, nonparametric, 0,
            filter & R100_TXFILTER_MAG_LINEAR, cache);
    }

    switch (min_filter) {
    case R100_TXFILTER_MIN_NEAREST:
    case R100_TXFILTER_MIN_LINEAR:
        return r100_sample_texture_level(
            s, draw, texture, s_coord, t_coord, nonparametric, 0,
            min_filter == R100_TXFILTER_MIN_LINEAR, cache);
    case R100_TXFILTER_MIN_NEAREST_MIP_NEAREST:
    case R100_TXFILTER_MIN_NEAREST_MIP_LINEAR:
        if (!isfinite(lambda) || lambda >= max_level + 0.5f) {
            level = max_level;
        } else {
            level = lambda <= 0.5f ? 0 : (unsigned int)(lambda + 0.5f);
        }
        linear = min_filter == R100_TXFILTER_MIN_NEAREST_MIP_LINEAR;
        return r100_sample_texture_level(s, draw, texture, s_coord, t_coord,
                                         nonparametric, level, linear, cache);
    case R100_TXFILTER_MIN_LINEAR_MIP_NEAREST:
    case R100_TXFILTER_MIN_LINEAR_MIP_LINEAR:
    {
        float lod;
        float fraction;
        R100Color lower;
        R100Color upper;

        if (!isfinite(lambda) || lambda >= max_level) {
            lod = max_level;
        } else {
            lod = MAX(lambda, 0.0f);
        }
        level = floorf(lod);
        fraction = lod - level;
        linear = min_filter == R100_TXFILTER_MIN_LINEAR_MIP_LINEAR;
        lower = r100_sample_texture_level(s, draw, texture, s_coord, t_coord,
                                          nonparametric, level, linear, cache);
        if (level == max_level ||
            (fraction == 0.0f && draw->texture_memory_local)) {
            return lower;
        }
        upper = r100_sample_texture_level(s, draw, texture, s_coord, t_coord,
                                          nonparametric, level + 1, linear,
                                          cache);
        return r100_color_lerp(lower, upper, fraction);
    }
    default:
        return r100_sample_texture_level(
            s, draw, texture, s_coord, t_coord, nonparametric, 0,
            filter & R100_TXFILTER_MAG_LINEAR, cache);
    }
}

static bool r100_compare(unsigned int operation, uint32_t source,
                         uint32_t destination)
{
    switch (operation & 7) {
    case 0:
        return false;
    case 1:
        return source < destination;
    case 2:
        return source <= destination;
    case 3:
        return source == destination;
    case 4:
        return source >= destination;
    case 5:
        return source > destination;
    case 6:
        return source != destination;
    case 7:
        return true;
    default:
        return false;
    }
}

static float r100_blend_factor(unsigned int factor, R100Color src,
                               R100Color dst, unsigned int component)
{
    float sc[] = { src.r, src.g, src.b, src.a };
    float dc[] = { dst.r, dst.g, dst.b, dst.a };

    switch (factor) {
    case 32:
        return 0.0f;
    case 33:
        return 1.0f;
    case 34:
        return sc[component];
    case 35:
        return 1.0f - sc[component];
    case 36:
        return dc[component];
    case 37:
        return 1.0f - dc[component];
    case 38:
        return src.a;
    case 39:
        return 1.0f - src.a;
    case 40:
        return dst.a;
    case 41:
        return 1.0f - dst.a;
    case 42:
        return component == 3 ? 1.0f : MIN(src.a, 1.0f - dst.a);
    default:
        return 1.0f;
    }
}

/*
 * The factors from 1 to 13 are Direct3D's D3DBLEND values, those from 32
 * OpenGL's (AMD R5xx Acceleration v1.5, RB3D_CBLEND).  The registers of the
 * RV100 that Linux and X.Org name are only the OpenGL ones.
 */
static unsigned int r100_blend_factor_gl(unsigned int factor)
{
    static const uint8_t gl[] = {
        [1] = 32, [2] = 33, [3] = 34, [4] = 35, [5] = 38, [6] = 39,
        [7] = 40, [8] = 41, [9] = 36, [10] = 37, [11] = 42,
    };

    return factor < ARRAY_SIZE(gl) ? gl[factor] : factor;
}

static R100Color r100_blend(ATIR100State *r, R100Color src, R100Color dst)
{
    uint32_t cntl = r100_context_read(r, R100_RB3D_BLENDCNTL);
    unsigned int src_factor = r100_blend_factor_gl(extract32(cntl, 16, 6));
    unsigned int dst_factor = r100_blend_factor_gl(extract32(cntl, 24, 6));
    unsigned int equation = extract32(cntl, 12, 2);
    float sc[] = { src.r, src.g, src.b, src.a };
    float dc[] = { dst.r, dst.g, dst.b, dst.a };
    float out[4];
    unsigned int i;

    /* D3DBLEND_BOTHSRCALPHA and _BOTHINVSRCALPHA replace both factors. */
    if (src_factor == 12) {
        src_factor = 38;
        dst_factor = 39;
    } else if (src_factor == 13) {
        src_factor = 39;
        dst_factor = 38;
    }
    for (i = 0; i < 4; i++) {
        float a = sc[i] * r100_blend_factor(src_factor, src, dst, i);
        float b = dc[i] * r100_blend_factor(dst_factor, src, dst, i);

        out[i] = equation >= 2 ? a - b : a + b;
    }
    return (R100Color) { out[0], out[1], out[2], out[3] };
}

static uint32_t r100_apply_rop(unsigned int rop, uint32_t src, uint32_t dst)
{
    switch (rop & 15) {
    case 0:
        return 0;
    case 1:
        return ~(src | dst);
    case 2:
        return ~src & dst;
    case 3:
        return ~src;
    case 4:
        return src & ~dst;
    case 5:
        return ~dst;
    case 6:
        return src ^ dst;
    case 7:
        return ~(src & dst);
    case 8:
        return src & dst;
    case 9:
        return ~(src ^ dst);
    case 10:
        return dst;
    case 11:
        return ~src | dst;
    case 12:
        return src;
    case 13:
        return src | ~dst;
    case 14:
        return src | dst;
    case 15:
        return UINT32_MAX;
    default:
        g_assert_not_reached();
    }
}

static R100Color r100_color_splat(float value)
{
    return (R100Color) { value, value, value, value };
}

static R100Color r100_combiner_color_arg(unsigned int arg,
                                         R100Color current,
                                         R100Color diffuse,
                                         R100Color specular,
                                         R100Color tfactor,
                                         const R100Color texture[3])
{
    const R100Color *source;

    switch (arg) {
    case 2:
    case 3:
        source = &current;
        break;
    case 4:
    case 5:
        source = &diffuse;
        break;
    case 6:
    case 7:
        source = &specular;
        break;
    case 8:
    case 9:
        source = &tfactor;
        break;
    case 10:
    case 11:
        source = &texture[0];
        break;
    case 12:
    case 13:
        source = &texture[1];
        break;
    case 14:
    case 15:
        source = &texture[2];
        break;
    default:
        return r100_color_splat(0.0f);
    }
    return (arg & 1) ? r100_color_splat(source->a) : *source;
}

static float r100_combiner_alpha_arg(unsigned int arg, R100Color current,
                                     R100Color diffuse, R100Color specular,
                                     R100Color tfactor,
                                     const R100Color texture[3])
{
    switch (arg) {
    case 1:
        return current.a;
    case 2:
        return diffuse.a;
    case 3:
        return specular.a;
    case 4:
        return tfactor.a;
    case 5:
        return texture[0].a;
    case 6:
        return texture[1].a;
    case 7:
        return texture[2].a;
    default:
        return 0.0f;
    }
}

static float r100_combiner_component(unsigned int operation, float a,
                                     float b, float c)
{
    switch (operation) {
    case R100_COMBINER_OP_ADD:
        return a * b + c;
    case R100_COMBINER_OP_SUBTRACT:
        return a * b - c;
    case R100_COMBINER_OP_ADDSIGNED:
        return a * b + c - 0.5f;
    case R100_COMBINER_OP_BLEND:
        return a * (1.0f - c) + b * c;
    default:
        return 0.0f;
    }
}

static R100Color r100_run_combiner(ATIR100State *r, unsigned int unit,
                                   R100Color current, R100Color diffuse,
                                   R100Color specular,
                                   const R100Color texture[3])
{
    uint32_t cblend = r100_context_read(r, R100_PP_TXCBLEND_0 + unit * 0x18);
    uint32_t ablend = r100_context_read(r, R100_PP_TXABLEND_0 + unit * 0x18);
    R100Color tfactor = r100_decode_color(
        r100_context_read(r, R100_PP_TFACTOR_0 + unit * 0x18), 6);
    R100Color args[3];
    R100Color result;
    float alpha[3];
    float *result_component[] = {
        &result.r, &result.g, &result.b,
    };
    unsigned int operation = extract32(cblend, R100_COMBINER_OP_SHIFT, 3);
    unsigned int alpha_operation = extract32(ablend,
                                              R100_COMBINER_OP_SHIFT, 3);
    unsigned int scale = 1U << extract32(cblend,
                                         R100_COMBINER_SCALE_SHIFT, 2);
    unsigned int alpha_scale = 1U << extract32(ablend,
                                               R100_COMBINER_SCALE_SHIFT, 2);
    float dot = 0.0f;
    unsigned int i;

    args[0] = r100_combiner_color_arg(extract32(
        cblend, R100_COMBINER_ARG_A_SHIFT, 5), current, diffuse, specular,
        tfactor, texture);
    args[1] = r100_combiner_color_arg(extract32(
        cblend, R100_COMBINER_ARG_B_SHIFT, 5), current, diffuse, specular,
        tfactor, texture);
    args[2] = r100_combiner_color_arg(extract32(
        cblend, R100_COMBINER_ARG_C_SHIFT, 5), current, diffuse, specular,
        tfactor, texture);
    for (i = 0; i < 3; i++) {
        if (cblend & BIT(15 + i)) {
            args[i].r = 1.0f - args[i].r;
            args[i].g = 1.0f - args[i].g;
            args[i].b = 1.0f - args[i].b;
        }
    }
    /*
     * DOT3 has no factor 4 of its own: Mesa programs SCALE_4X for GL's
     * 4 * dot(a - 0.5, b - 0.5) (Mesa 7.11 radeon_texstate.c:460-478).
     */
    if (operation == R100_COMBINER_OP_DOT3) {
        dot = (args[0].r - 0.5f) * (args[1].r - 0.5f) +
              (args[0].g - 0.5f) * (args[1].g - 0.5f) +
              (args[0].b - 0.5f) * (args[1].b - 0.5f);
        result.r = result.g = result.b = dot * scale;
    } else {
        const float a[] = { args[0].r, args[0].g, args[0].b };
        const float b[] = { args[1].r, args[1].g, args[1].b };
        const float c[] = { args[2].r, args[2].g, args[2].b };

        for (i = 0; i < 3; i++) {
            *result_component[i] =
                r100_combiner_component(operation, a[i], b[i], c[i]) * scale;
        }
    }
    if (cblend & R100_COMBINER_CLAMP) {
        result.r = r100_clamp_float(result.r, 0.0f, 1.0f);
        result.g = r100_clamp_float(result.g, 0.0f, 1.0f);
        result.b = r100_clamp_float(result.b, 0.0f, 1.0f);
    }

    alpha[0] = r100_combiner_alpha_arg(extract32(
        ablend, R100_ALPHA_ARG_A_SHIFT, 4), current, diffuse, specular,
        tfactor, texture);
    alpha[1] = r100_combiner_alpha_arg(extract32(
        ablend, R100_ALPHA_ARG_B_SHIFT, 4), current, diffuse, specular,
        tfactor, texture);
    alpha[2] = r100_combiner_alpha_arg(extract32(
        ablend, R100_ALPHA_ARG_C_SHIFT, 4), current, diffuse, specular,
        tfactor, texture);
    for (i = 0; i < 3; i++) {
        if (ablend & BIT(15 + i)) {
            alpha[i] = 1.0f - alpha[i];
        }
    }
    /* DOT3 replicates into alpha too (radeon_texstate.c:580-583). */
    if (operation == R100_COMBINER_OP_DOT3 &&
        !(ablend & R100_DOT_ALPHA_DONT_REPLICATE)) {
        result.a = dot * alpha_scale;
    } else {
        result.a = r100_combiner_component(alpha_operation, alpha[0],
                                           alpha[1], alpha[2]) * alpha_scale;
    }
    if (ablend & R100_COMBINER_CLAMP) {
        result.a = r100_clamp_float(result.a, 0.0f, 1.0f);
    }
    return result;
}

static R100Color r100_texture_pipeline(ATIVGAState *s, R100DrawState *draw,
                                       R100Color diffuse,
                                       R100Color specular,
                                       const float tex_s[3],
                                       const float tex_t[3],
                                       const float tex_q[3],
                                       const R100TextureGradients *gradients)
{
    ATIR100State *r = &s->r100;
    uint32_t pp_cntl = r100_context_read(r, R100_PP_CNTL);
    R100Color texture[3] = {
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f },
    };
    R100Color current = diffuse;
    unsigned int i;

    for (i = 0; i < 3; i++) {
        if (pp_cntl & BIT(4 + i)) {
            texture[i] = r100_sample_texture(s, draw, i, tex_s, tex_t, tex_q,
                                             gradients);
        }
    }
    /*
     * Planar video: textures 0, 1 and 2 hold Y, U and V in format Y8, and
     * texture 0 becomes the colour (X.Org radeon_textured_videofuncs.c,
     * RADEONDisplayTexturedVideo).
     */
    if ((pp_cntl & R100_PP_PLANAR_YUV_ENABLE) && draw->texture[0].yuv_to_rgb) {
        texture[0] = r100_yuv_to_rgb(texture[0].r * 255.0f,
                                     texture[1].r * 255.0f,
                                     texture[2].r * 255.0f);
    }
    for (i = 0; i < 3; i++) {
        if (pp_cntl & BIT(12 + i)) {
            current = r100_run_combiner(r, i, current, diffuse, specular,
                                        texture);
        }
    }
    if (pp_cntl & R100_PP_SPECULAR_ENABLE) {
        current.r += specular.r;
        current.g += specular.g;
        current.b += specular.b;
    }
    return current;
}

static float r100_table_fog_factor(const ATIR100State *r, float coordinate)
{
    float scaled = r100_clamp_float(coordinate, 0.0f, 1.0f) *
                   ATI_R100_FOG_TABLE_ENTRIES;
    unsigned int index = scaled;
    float fraction;

    if (index >= ATI_R100_FOG_TABLE_ENTRIES - 1) {
        return r->fog_table[ATI_R100_FOG_TABLE_ENTRIES - 1] / 255.0f;
    }
    fraction = scaled - index;
    return ((1.0f - fraction) * r->fog_table[index] +
            fraction * r->fog_table[index + 1]) / 255.0f;
}

static R100Color r100_fog(ATIR100State *r, R100Color color, float depth,
                          float diffuse_alpha, float specular_alpha)
{
    uint32_t fog_reg = r100_context_read(r, R100_PP_FOG_COLOR);
    R100Color fog_color;
    float factor;
    float inverse_factor;

    if (fog_reg & R100_FOG_TABLE) {
        switch (fog_reg & R100_FOG_SOURCE_MASK) {
        case R100_FOG_USE_DEPTH:
            factor = r100_table_fog_factor(r, depth);
            break;
        case R100_FOG_USE_DIFFUSE_ALPHA:
            factor = r100_table_fog_factor(r, diffuse_alpha);
            break;
        case R100_FOG_USE_SPEC_ALPHA:
            factor = r100_table_fog_factor(r, specular_alpha);
            break;
        default:
            return color;
        }
    } else {
        factor = specular_alpha;
    }
    fog_color = r100_decode_color(fog_reg & R100_FOG_COLOR_MASK, 6);
    factor = r100_clamp_float(factor, 0.0f, 1.0f);
    inverse_factor = 1.0f - factor;
    color.r = factor * r100_clamp_float(color.r, 0.0f, 1.0f) +
              inverse_factor * fog_color.r;
    color.g = factor * r100_clamp_float(color.g, 0.0f, 1.0f) +
              inverse_factor * fog_color.g;
    color.b = factor * r100_clamp_float(color.b, 0.0f, 1.0f) +
              inverse_factor * fog_color.b;
    return color;
}

static uint8_t r100_stencil_operation(unsigned int operation, uint8_t old,
                                      uint8_t reference)
{
    switch (operation & 7) {
    case 0:
        return old;
    case 1:
        return 0;
    case 2:
        return reference;
    case 3:
        return old == UINT8_MAX ? UINT8_MAX : old + 1;
    case 4:
        return old == 0 ? 0 : old - 1;
    case 5:
        return ~old;
    case 6:
        return old + 1;
    case 7:
        return old - 1;
    default:
        return old;
    }
}

static bool r100_color_pixel_offset(uint32_t pitch_reg, unsigned int pitch,
                                    unsigned int cpp, int x, int y,
                                    uint64_t *pixel_offset)
{
    unsigned int tile =
        (pitch_reg & R100_COLOR_TILE_ENABLE ? ATI_R100_TILE_MACRO : 0) |
        (pitch_reg & R100_COLOR_MICROTILE_ENABLE ? ATI_R100_TILE_MICRO : 0);

    if (x < 0 || y < 0) {
        return false;
    }
    return ati_r100_tile_offset(tile, cpp, pitch * cpp, x * cpp, y,
                                pixel_offset);
}

static uint64_t r100_depth_address(const R100DepthState *depth,
                                   unsigned int x, unsigned int y)
{
    return (depth->offset & ~0xfU) +
        (depth->tiled ? ati_r100_depth_offset(depth->cpp, depth->pitch, x, y) :
         ((uint64_t)y * depth->pitch + x) * depth->cpp);
}

/*
 * The fast depth clear.  3D_CLEAR_ZMASK marks tiles in the chip's Z mask and
 * leaves the memory alone; with decompression on, a marked tile reads as
 * RB3D_DEPTHCLEARVALUE.  The first fragment in a tile writes that value out
 * here.  No ATI document is at hand: the packet, its units and the registers
 * are those of Linux 4.4 radeon_state.c, radeon_cp_dispatch_clear, "rv 100":
 * 32 mask bits for each 256 pixels, on 16 lines of 16.
 */
static void r100_zmask_resolve(ATIVGAState *s, const R100DepthState *depth,
                               unsigned int x, unsigned int y,
                               R100DirtyBatch *batch)
{
    ATIR100State *r = &s->r100;
    uint64_t tile = (uint64_t)(y >> 4) * (depth->pitch >> 4) + (x >> 4);

    if (tile >= ATI_R100_ZMASK_TILES ||
        !(r->zmask_clear[tile / 64] & BIT_ULL(tile % 64))) {
        return;
    }
    r->zmask_clear[tile / 64] &= ~BIT_ULL(tile % 64);
    x &= ~15U;
    y &= ~15U;
    for (unsigned int i = 0; i < 256; i++) {
        r100_write_pixel(s, r100_depth_address(depth, x + (i & 15),
                                               y + (i >> 4)),
                         depth->cpp, r->depth_clear_value, batch);
    }
}

static bool r100_clear_zmask(ATIR100State *r, const uint32_t *payload,
                             unsigned int count)
{
    uint64_t tile, end;
    uint32_t mask;

    if (count != 3) {
        return false;
    }
    tile = payload[0] / 32;
    end = MIN(tile + payload[1], ATI_R100_ZMASK_TILES);
    /* A field of 2 bits that is not 0 leaves its 16 pixels uncleared. */
    mask = (payload[2] | payload[2] >> 1) & 0x55555555;
    if (mask != 0 && mask != 0x55555555) {
        qemu_log_mask(LOG_UNIMP, "ati-vga: 3D_CLEAR_ZMASK of a part of a "
                      "tile, mask 0x%08x\n", payload[2]);
    }
    for (; tile < end; tile++) {
        if (mask == 0) {
            r->zmask_clear[tile / 64] |= BIT_ULL(tile % 64);
        } else {
            r->zmask_clear[tile / 64] &= ~BIT_ULL(tile % 64);
        }
    }
    return true;
}

static bool r100_fragment(ATIVGAState *s, int x, int y, double z,
                          R100Color color, R100Color specular,
                          const float tex_s[3], const float tex_t[3],
                          const float tex_q[3],
                          const R100TextureGradients *gradients,
                          R100DirtyBatch *batch, R100DrawState *draw)
{
    ATIR100State *r = &s->r100;
    const R100DrawState *state = r100_draw_state(s, draw);
    uint32_t pp_cntl = state->pp_cntl;
    uint32_t rb_cntl = state->rb_cntl;
    uint32_t color_format = state->color_format;
    uint32_t color_pitch_reg = state->color_pitch_reg;
    uint32_t color_pitch = state->color_pitch;
    uint32_t color_offset = state->color_offset;
    int clip_left = state->clip_left;
    int clip_top = state->clip_top;
    int clip_right = state->clip_right;
    int clip_bottom = state->clip_bottom;
    unsigned int color_cpp = state->color_cpp;
    bool read_destination = state->color_reads_destination;
    uint64_t generation = state->generation;
    uint64_t color_address;
    uint64_t color_pixel_offset;
    uint32_t dst_raw = 0;
    float diffuse_alpha = color.a;
    uint32_t result;

    if (x < clip_left || x > clip_right || y < clip_top ||
        y > clip_bottom || !color_cpp || color_pitch == 0 ||
        (unsigned int)x >= color_pitch) {
        return false;
    }

    /*
     * NEVER is independent of memory contents, so its early rejection cannot
     * race a CPU depth update. Restrict skipped accesses to local VRAM, with
     * alpha and stencil disabled; value-dependent early Z retains its order.
     */
    if ((rb_cntl & R100_RB3D_Z_ENABLE) &&
        !(rb_cntl & R100_RB3D_STENCIL_ENABLE) &&
        !(pp_cntl & R100_PP_ALPHA_TEST_ENABLE) &&
        state->texture_memory_local &&
        extract32(state->depth.zcntl, 4, 3) == 0 &&
        state->depth.pitch && (unsigned int)x < state->depth.pitch &&
        r100_local_vram_ptr(s, (state->depth.offset & ~0xfU) +
            ((uint64_t)y * state->depth.pitch + x) * state->depth.cpp,
            state->depth.cpp)) {
        return false;
    }

    draw->chroma_kill = false;
    color = r100_texture_pipeline(s, draw, color, specular, tex_s, tex_t, tex_q,
                                  gradients);
    if (draw->chroma_kill) {
        return false;
    }
    if (pp_cntl & R100_PP_FOG_ENABLE) {
        color = r100_fog(r, color, z, diffuse_alpha, specular.a);
    }
    if (draw->smooth) {
        color.a *= draw->coverage;
    }

    if (pp_cntl & R100_PP_ALPHA_TEST_ENABLE) {
        uint32_t misc = r100_context_read(r, R100_PP_MISC);
        uint32_t alpha = r100_float_to_u8(color.a);

        if (!r100_compare(extract32(misc, 8, 3), alpha, misc & 0xff)) {
            return false;
        }
    }

    if (rb_cntl & (R100_RB3D_Z_ENABLE | R100_RB3D_STENCIL_ENABLE)) {
        const R100DepthState *depth = &r100_draw_state(s, draw)->depth;
        uint32_t zcntl = depth->zcntl;
        uint32_t depth_pitch = depth->pitch;
        unsigned int depth_cpp = depth->cpp;
        uint32_t depth_mask = depth->mask;
        bool stencil_enabled = rb_cntl & R100_RB3D_STENCIL_ENABLE;
        bool depth_enabled = rb_cntl & R100_RB3D_Z_ENABLE;
        uint64_t depth_address;
        uint32_t old_depth;
        uint32_t new_depth;
        uint32_t new_depth_stencil;
        uint8_t old_stencil;
        uint8_t new_stencil;
        uint8_t stencil_reference = depth->stencil_reference;
        uint8_t stencil_mask = depth->stencil_mask;
        uint8_t stencil_writemask = depth->stencil_writemask;
        bool stencil_pass = true;
        bool depth_pass = true;
        unsigned int stencil_op;

        if (!depth_pitch || (unsigned int)x >= depth_pitch) {
            return false;
        }
        if (zcntl & R100_RB3D_Z_DECOMPRESSION_ENABLE) {
            r100_zmask_resolve(s, depth, x, y, batch);
        }
        depth_address = r100_depth_address(depth, x, y);
        if (!r100_read_pixel(s, depth_address, depth_cpp, &old_depth)) {
            return false;
        }
        if (stencil_enabled && (depth_cpp != 4 || depth_mask != 0xffffffU)) {
            return false;
        }
        old_stencil = old_depth >> 24;
        new_stencil = old_stencil;
        if (stencil_enabled) {
            stencil_pass = r100_compare(extract32(
                zcntl, R100_STENCIL_TEST_SHIFT, 3),
                stencil_reference & stencil_mask,
                old_stencil & stencil_mask);
        }
        z = MIN(MAX(z, 0.0), 1.0);
        if (depth_cpp == 2) {
            new_depth = z * 65535.0;
        } else if (depth_mask == 0xffffffU) {
            new_depth = z * 16777215.0;
        } else {
            new_depth = z * 4294967295.0;
        }
        new_depth &= depth_mask;
        if (stencil_pass && depth_enabled) {
            depth_pass = r100_compare(extract32(zcntl, 4, 3), new_depth,
                                      old_depth & depth_mask);
        }
        if (stencil_enabled) {
            stencil_op = !stencil_pass ? extract32(
                zcntl, R100_STENCIL_FAIL_SHIFT, 3) :
                !depth_pass ? extract32(
                    zcntl, R100_STENCIL_ZFAIL_SHIFT, 3) :
                    extract32(zcntl, R100_STENCIL_ZPASS_SHIFT, 3);
            new_stencil = r100_stencil_operation(stencil_op, old_stencil,
                                                 stencil_reference);
            new_stencil = (new_stencil & stencil_writemask) |
                          (old_stencil & ~stencil_writemask);
        }
        new_depth_stencil = old_depth;
        if (stencil_pass && depth_enabled && depth_pass &&
            (zcntl & R100_RB3D_Z_WRITE_ENABLE)) {
            new_depth_stencil = (new_depth_stencil & ~depth_mask) | new_depth;
        }
        if (stencil_enabled) {
            new_depth_stencil = (new_depth_stencil & 0x00ffffffU) |
                                (uint32_t)new_stencil << 24;
        }
        if (new_depth_stencil != old_depth &&
            !r100_write_pixel(s, depth_address, depth_cpp,
                              new_depth_stencil, batch)) {
            return false;
        }
        if (!stencil_pass || !depth_pass) {
            return false;
        }
    }

    if (!r100_color_pixel_offset(color_pitch_reg, color_pitch, color_cpp,
                                 x, y, &color_pixel_offset)) {
        return false;
    }
    color_address = color_offset + color_pixel_offset;
    if (generation != s->r100.generation) {
        unsigned int rop = extract32(
            r100_context_read(r, R100_RB3D_ROPCNTL), 8, 4);
        uint32_t pixel_mask = UINT32_MAX >> (32 - 8 * color_cpp);
        read_destination = (rb_cntl & R100_RB3D_ALPHA_BLEND_ENABLE) ||
            ((rb_cntl & R100_RB3D_ROP_ENABLE) && ((rop ^ (rop >> 1)) & 5)) ||
            ((rb_cntl & R100_RB3D_PLANE_MASK_ENABLE) &&
             (r100_context_read(r, R100_RB3D_PLANEMASK) & pixel_mask) !=
             pixel_mask);

    }
    if ((read_destination ||
         !r100_local_vram_ptr(s, color_address, color_cpp)) &&
        !r100_read_pixel(s, color_address, color_cpp, &dst_raw)) {
        return false;
    }
    if (rb_cntl & R100_RB3D_ALPHA_BLEND_ENABLE) {
        color = r100_blend(r, color, r100_decode_color(dst_raw, color_format));
    }
    result = r100_encode_color(draw, color, color_format, x, y);
    if (rb_cntl & R100_RB3D_ROP_ENABLE) {
        result = r100_apply_rop(r100_draw_state(s, draw)->color_rop,
            result, dst_raw);
    }
    if (rb_cntl & R100_RB3D_PLANE_MASK_ENABLE) {
        uint32_t mask = r100_draw_state(s, draw)->plane_mask;

        result = (result & mask) | (dst_raw & ~mask);
    }
    return r100_write_pixel(s, color_address, color_cpp, result, batch);
}

typedef struct R100Edge {
    double x;
    double y;
    double constant;
    bool inclusive;
} R100Edge;

static R100Edge r100_triangle_edge(const R100Vertex *a,
                                   const R100Vertex *b,
                                   bool reverse)
{
    double ax = a->x;
    double ay = a->y;
    double bx = b->x;
    double by = b->y;
    double direction = reverse ? -1.0 : 1.0;
    double dx = (bx - ax) * direction;
    double dy = (by - ay) * direction;

    return (R100Edge) {
        .x = (by - ay) * direction,
        .y = (ax - bx) * direction,
        .constant = (ay * bx - ax * by) * direction,
        /* Framebuffer Y grows downwards: these are the top and left edges. */
        .inclusive = dy > 0.0 || (dy == 0.0 && dx < 0.0),
    };
}

static double r100_edge_value(const R100Edge *edge, double x, double y)
{
    return edge->x * x + edge->y * y + edge->constant;
}

static bool r100_edge_contains(const R100Edge *edge, double value)
{
    return value > 0.0 || (value == 0.0 && edge->inclusive);
}

/*
 * area > 0 is what FFACE_CULL_DIR calls counter-clockwise: Mesa sets CCW for
 * GL_CCW with the viewport's Y flipped and inverts it for an unflipped FBO
 * (Mesa 7.11 radeon_state.c radeonFrontFace).
 */
static bool r100_triangle_visible(ATIR100State *r, double area)
{
    uint32_t se_cntl = r100_context_read(r, R100_SE_CNTL);
    bool ccw_front = !!(se_cntl & BIT(0));
    bool front = (area > 0.0) == ccw_front;
    unsigned int mode = front ? extract32(se_cntl, 3, 2) :
                                extract32(se_cntl, 1, 2);

    return mode == 3;
}

/*
 * Where a pixel samples: at its centre, x + 0.5, with VTX_PIX_CENTER_OGL;
 * at x itself for Direct3D's integer centres.  Mesa and X.Org set OGL
 * (Mesa 7.11 radeon_state_init.c:973, xf86-video-ati 6.14.6
 * radeon_commonfuncs.c:800); XP 3790's Direct3D clears it.
 */
static float r100_pixel_center(ATIR100State *r)
{
    return r100_context_read(r, R100_SE_CNTL) & R100_VTX_PIX_CENTER_OGL ?
           0.5f : 0.0f;
}

/* The pixel a point or line sample at v lands in. */
static int r100_pixel_of(float v, float center)
{
    return floorf(v + 0.5f - center);
}

static bool r100_consume_draw_budget(ATIR100State *r, uint64_t pixels)
{
    if (pixels > r->draw_budget_remaining) {
        r->draw_budget_remaining = 0;
        r->rejected_commands++;
        return false;
    }
    r->draw_budget_remaining -= pixels;
    return true;
}

static bool r100_consume_command_work(ATIR100State *r, uint64_t work)
{
    if (work > r->command_work_remaining) {
        r->command_work_remaining = 0;
        r->command_budget_exhausted = true;
        return false;
    }
    r->command_work_remaining -= work;
    return true;
}

static void r100_triangle_gradients(const R100Vertex *v0,
                                     const R100Vertex *v1,
                                     const R100Vertex *v2,
                                     const R100Edge *edge0,
                                     const R100Edge *edge1,
                                     const R100Edge *edge2, double area,
                                     uint8_t mask,
                                     R100TextureGradients *gradients)
{
    for (unsigned int unit = 0; unit < 3; unit++) {
        if (!(mask & BIT(unit))) {
            continue;
        }
        gradients->dsdx[unit] = (v0->s[unit] * edge0->x +
                                  v1->s[unit] * edge1->x +
                                  v2->s[unit] * edge2->x) / area;
        gradients->dsdy[unit] = (v0->s[unit] * edge0->y +
                                  v1->s[unit] * edge1->y +
                                  v2->s[unit] * edge2->y) / area;
        gradients->dtdx[unit] = (v0->t[unit] * edge0->x +
                                  v1->t[unit] * edge1->x +
                                  v2->t[unit] * edge2->x) / area;
        gradients->dtdy[unit] = (v0->t[unit] * edge0->y +
                                  v1->t[unit] * edge1->y +
                                  v2->t[unit] * edge2->y) / area;
        gradients->dqdx[unit] = (v0->q[unit] * edge0->x +
                                  v1->q[unit] * edge1->x +
                                  v2->q[unit] * edge2->x) / area;
        gradients->dqdy[unit] = (v0->q[unit] * edge0->y +
                                  v1->q[unit] * edge1->y +
                                  v2->q[unit] * edge2->y) / area;
    }
}

static bool r100_exact_edge_coordinates(const R100Vertex *v)
{
    return fabsf(v->x) <= 0x1p20f && fabsf(v->y) <= 0x1p20f &&
           floorf(v->x * 16) == v->x * 16 &&
           floorf(v->y * 16) == v->y * 16;
}

static void r100_draw_begin_primitive(R100DrawState *draw)
{
    for (unsigned int unit = 0; unit < ARRAY_SIZE(draw->texture); unit++) {
        draw->texture[unit].lambda_valid = false;
    }
}

/*
 * What ZBIAS adds to the depth: the factor times the greatest slope and the
 * constant, both for depths from 0 to 1 (Mesa 7.11 radeon_state.c
 * radeonPolygonOffset).
 */
static double r100_z_bias(ATIR100State *r, uint32_t enable, double slope)
{
    if (!(r100_context_read(r, R100_SE_CNTL) & enable)) {
        return 0.0;
    }
    return r100_float(r100_context_read(r, R100_SE_ZBIAS_FACTOR)) * slope +
           r100_float(r100_context_read(r, R100_SE_ZBIAS_CONSTANT));
}

/*
 * One bit of the 32 by 32 polygon stipple.  Mesa puts the lowest line of the
 * window last and sets BIG_BIT_ORDER for OpenGL's bytes, whose first pixel is
 * bit 7.
 */
static bool r100_stipple_pixel(const ATIR100State *r, int x, int y)
{
    unsigned int bit = (x + extract32(r->re_misc, 0, 5)) & 31;
    unsigned int line = (y + extract32(r->re_misc, 8, 5)) & 31;

    if (r->re_misc & R100_STIPPLE_BIG_BIT_ORDER) {
        bit ^= 7;
    }
    return r->stipple[line] & BIT(bit);
}

static void r100_draw_triangle(ATIVGAState *s, const R100Vertex *v0,
                               const R100Vertex *v1, const R100Vertex *v2,
                               R100DirtyBatch *batch, R100DrawState *draw)
{
    ATIR100State *r = &s->r100;
    const R100DrawState *clip = r100_draw_state(s, draw);
    int clip_left = clip->clip_left;
    int clip_top = clip->clip_top;
    int clip_right = clip->clip_right;
    int clip_bottom = clip->clip_bottom;
    R100Edge area_edge = r100_triangle_edge(v0, v1, false);
    double area = r100_edge_value(&area_edge, v2->x, v2->y);
    bool reverse = area < 0.0;
    R100Edge edge0;
    R100Edge edge1;
    R100Edge edge2;
    double absolute_area;
    double row_value0;
    double row_value1;
    double row_value2;
    R100TextureGradients gradients;
    uint8_t gradients_ready = 0;
    bool exact_edges;
    bool stipple = clip->pp_cntl & R100_PP_STIPPLE_ENABLE;
    double center;
    double z_bias;
    int min_x, min_y, max_x, max_y;
    uint64_t pixels;
    unsigned int unit;
    int x, y;

    if (!isfinite(area) || fabs(area) < 0.0000000001 ||
        !r100_triangle_visible(r, area)) {
        return;
    }
    edge0 = r100_triangle_edge(v1, v2, reverse);
    edge1 = r100_triangle_edge(v2, v0, reverse);
    edge2 = r100_triangle_edge(v0, v1, reverse);
    absolute_area = fabs(area);
    /* These sixteenth-pixel coordinates keep edge sums exact in double. */
    exact_edges = r100_exact_edge_coordinates(v0) &&
                  r100_exact_edge_coordinates(v1) &&
                  r100_exact_edge_coordinates(v2);
    min_x = MAX((int)floorf(MIN(v0->x, MIN(v1->x, v2->x))), clip_left);
    min_y = MAX((int)floorf(MIN(v0->y, MIN(v1->y, v2->y))), clip_top);
    max_x = MIN((int)ceilf(MAX(v0->x, MAX(v1->x, v2->x))), clip_right);
    max_y = MIN((int)ceilf(MAX(v0->y, MAX(v1->y, v2->y))), clip_bottom);
    if (min_x > max_x || min_y > max_y) {
        return;
    }
    pixels = (uint64_t)(max_x - min_x + 1) * (max_y - min_y + 1);
    if (!r100_consume_draw_budget(r, pixels)) {
        return;
    }

    r100_draw_begin_primitive(draw);
    center = r100_pixel_center(r);
    z_bias = r100_z_bias(r, R100_ZBIAS_ENABLE_TRI,
                         MAX(fabs(v0->z * edge0.x + v1->z * edge1.x +
                                  v2->z * edge2.x),
                             fabs(v0->z * edge0.y + v1->z * edge1.y +
                                  v2->z * edge2.y)) / absolute_area);
    row_value0 = r100_edge_value(&edge0, min_x + center, min_y + center);
    row_value1 = r100_edge_value(&edge1, min_x + center, min_y + center);
    row_value2 = r100_edge_value(&edge2, min_x + center, min_y + center);
    for (y = min_y; y <= max_y; y++) {
        double value0 = row_value0;
        double value1 = row_value1;
        double value2 = row_value2;
        bool block_inside = false;

        for (x = min_x; x <= max_x; x++) {
            double pixel_value0 = value0;
            double pixel_value1 = value1;
            double pixel_value2 = value2;
            float w0;
            float w1;
            float w2;
            R100Color c;
            const R100DrawState *state;
            R100Color specular = { 0 };
            float tex_s[3];
            float tex_t[3];
            float tex_q[3];

            if (exact_edges && !((x - min_x) & 7)) {
                unsigned int count = MIN(8, max_x - x + 1);
                double end0 = value0 + edge0.x * (count - 1);
                double end1 = value1 + edge1.x * (count - 1);
                double end2 = value2 + edge2.x * (count - 1);

                if (!r100_edge_contains(&edge0, MAX(value0, end0)) ||
                    !r100_edge_contains(&edge1, MAX(value1, end1)) ||
                    !r100_edge_contains(&edge2, MAX(value2, end2))) {
                    value0 += edge0.x * count;
                    value1 += edge1.x * count;
                    value2 += edge2.x * count;
                    x += count - 1;
                    continue;
                }
                block_inside = r100_edge_contains(&edge0, MIN(value0, end0)) &&
                               r100_edge_contains(&edge1, MIN(value1, end1)) &&
                               r100_edge_contains(&edge2, MIN(value2, end2));
            }
            value0 += edge0.x;
            value1 += edge1.x;
            value2 += edge2.x;
            if (!block_inside &&
                (!r100_edge_contains(&edge0, pixel_value0) ||
                 !r100_edge_contains(&edge1, pixel_value1) ||
                 !r100_edge_contains(&edge2, pixel_value2))) {
                continue;
            }
            if (stipple && !r100_stipple_pixel(r, x, y)) {
                continue;
            }
            state = r100_draw_state(s, draw);
            if (state->coordinate_mask & ~gradients_ready) {
                r100_triangle_gradients(v0, v1, v2, &edge0, &edge1, &edge2,
                    absolute_area, state->coordinate_mask & ~gradients_ready,
                    &gradients);
                gradients_ready |= state->coordinate_mask;
            }
            w0 = pixel_value0 / absolute_area;
            w1 = pixel_value1 / absolute_area;
            w2 = pixel_value2 / absolute_area;
            c.r = v0->color.r * w0 + v1->color.r * w1 + v2->color.r * w2;
            c.g = v0->color.g * w0 + v1->color.g * w1 + v2->color.g * w2;
            c.b = v0->color.b * w0 + v1->color.b * w1 + v2->color.b * w2;
            c.a = v0->color.a * w0 + v1->color.a * w1 + v2->color.a * w2;
            if (state->specular_rgb) {
                specular.r = v0->specular.r * w0 + v1->specular.r * w1 +
                             v2->specular.r * w2;
                specular.g = v0->specular.g * w0 + v1->specular.g * w1 +
                             v2->specular.g * w2;
                specular.b = v0->specular.b * w0 + v1->specular.b * w1 +
                             v2->specular.b * w2;
            }
            if (state->specular_alpha) {
                specular.a = v0->specular.a * w0 + v1->specular.a * w1 +
                             v2->specular.a * w2;
            }
            for (unit = 0; unit < 3; unit++) {
                if (!(state->coordinate_mask & BIT(unit))) {
                    tex_s[unit] = tex_t[unit] = 0.0f;
                    tex_q[unit] = 1.0f;
                    continue;
                }
                tex_s[unit] = v0->s[unit] * w0 + v1->s[unit] * w1 +
                              v2->s[unit] * w2;
                tex_t[unit] = v0->t[unit] * w0 + v1->t[unit] * w1 +
                              v2->t[unit] * w2;
                tex_q[unit] = v0->q[unit] * w0 + v1->q[unit] * w1 +
                              v2->q[unit] * w2;
            }
            r100_fragment(s, x, y,
                          (v0->z * pixel_value0 + v1->z * pixel_value1 +
                           v2->z * pixel_value2) / absolute_area + z_bias, c,
                          specular, tex_s, tex_t, tex_q, &gradients, batch,
                          draw);
        }
        row_value0 += edge0.y;
        row_value1 += edge1.y;
        row_value2 += edge2.y;
    }
    r->submitted_primitives++;
}

/* The next bit of RE_LINE_PATTERN; RE_LINE_STATE counts the repeats from 1. */
static bool r100_line_pattern_bit(ATIR100State *r)
{
    uint32_t pattern = r100_context_read(r, R100_RE_LINE_PATTERN);
    uint32_t *state = r100_context_reg(r, R100_RE_LINE_STATE);
    unsigned int pointer = extract32(*state, 0, 4);
    unsigned int count = extract32(*state, 8, 8);
    bool on = pattern & BIT(pattern & R100_LINE_PATTERN_BIG_BIT_ORDER ?
                            15 - pointer : pointer);

    if (count == extract32(pattern, R100_LINE_REPEAT_COUNT_SHIFT, 8)) {
        pointer++;
        count = 0;
    }
    *state = deposit32(deposit32(*state, 0, 4, pointer), 8, 8, count + 1);
    return on;
}

/*
 * How much of the pixel around (x, y) a smooth line covers: a rectangle as
 * long as the line and as wide as its width, which is centred on the line
 * (OpenGL 1.5 specification, 3.4.4).
 */
static float r100_line_coverage(const R100Vertex *a, double dx, double dy,
                                double length, double width, double x,
                                double y)
{
    unsigned int inside = 0;

    for (int i = 0; i < 16; i++) {
        double px = x + ((i & 3) - 1.5) / 4 - a->x;
        double py = y + ((i >> 2) - 1.5) / 4 - a->y;
        double along = (px * dx + py * dy) / length;

        inside += along >= 0.0 && along < length &&
                  fabs(px * dy - py * dx) / length <= width / 2;
    }
    return inside / 16.0f;
}

static void r100_line_fragment(ATIVGAState *s, const R100Vertex *a,
                               const R100Vertex *b, float f, int x, int y,
                               double z_bias, R100DirtyBatch *batch,
                               R100DrawState *draw)
{
    R100Color c = r100_color_lerp(a->color, b->color, f);
    R100Color specular = r100_color_lerp(a->specular, b->specular, f);
    float tex_s[3];
    float tex_t[3];
    float tex_q[3];

    for (unsigned int unit = 0; unit < 3; unit++) {
        tex_s[unit] = a->s[unit] + (b->s[unit] - a->s[unit]) * f;
        tex_t[unit] = a->t[unit] + (b->t[unit] - a->t[unit]) * f;
        tex_q[unit] = a->q[unit] + (b->q[unit] - a->q[unit]) * f;
    }
    r100_fragment(s, x, y, a->z + ((double)b->z - a->z) * f + z_bias, c,
                  specular, tex_s, tex_t, tex_q, NULL, batch, draw);
}

/*
 * Along its major axis a line takes the pixels whose centres lie from its
 * start to just before its end, so that the next segment of a strip begins
 * with a pixel of its own.  A wide line repeats each of them across, centred
 * on the line (OpenGL 1.5 specification, 3.4.1 and 3.4.2).
 */
static void r100_draw_line(ATIVGAState *s, const R100Vertex *a,
                           const R100Vertex *b, R100DirtyBatch *batch,
                           R100DrawState *draw)
{
    ATIR100State *r = &s->r100;
    uint32_t pp_cntl = r100_draw_state(s, draw)->pp_cntl;
    uint32_t pattern = r100_context_read(r, R100_RE_LINE_PATTERN);
    bool smooth = pp_cntl & R100_PP_ANTI_ALIAS_LINE;
    double center = r100_pixel_center(r);
    double dx = (double)b->x - a->x, dy = (double)b->y - a->y;
    bool steep = fabs(dy) > fabs(dx);
    double start = steep ? a->y : a->x;
    double major = steep ? dy : dx;
    double slope = (steep ? dx : dy) / major;
    int direction = major < 0.0 ? -1 : 1;
    double first = ceil((start - center) * direction);
    double last = ceil((start + major - center) * direction);
    double length = hypot(dx, dy);
    double width = 1.0;
    double reach;
    double z_bias;
    int margin;
    int steps = last - first;

    if (major == 0.0 || steps > 8192) {
        return;
    }
    if (r100_context_read(r, R100_SE_CNTL) & R100_WIDELINE_ENABLE) {
        width = extract32(r100_context_read(r, R100_SE_LINE_WIDTH), 0, 10) /
                16.0;
    }
    if (smooth) {
        reach = (width / 2 + 1) * length / fabs(major);
        margin = ceil(width / 2);
    } else {
        width = MAX(rint(width), 1.0);
        reach = (width - 1) / 2;
        margin = 0;
    }
    if (!r100_consume_draw_budget(r, (steps + 2 * margin) * (width + 2))) {
        return;
    }
    r100_draw_begin_primitive(draw);
    z_bias = r100_z_bias(r, R100_ZBIAS_ENABLE_LINE,
                         fabs(((double)b->z - a->z) / major));
    if (pattern & R100_LINE_PATTERN_AUTO_RESET) {
        *r100_context_reg(r, R100_RE_LINE_STATE) =
            extract32(pattern, R100_LINE_PATTERN_START_SHIFT, 4) | 1 << 8;
    }
    draw->smooth = smooth;
    for (int i = -margin; i < steps + margin; i++) {
        int along = (first + i) * direction;
        double offset = along + center - start;
        double across = (steep ? a->x : a->y) + slope * offset;
        int low = r100_pixel_of(across - reach, center);
        int high = smooth ? r100_pixel_of(across + reach, center) :
                            low + (int)width - 1;
        float f = MIN(MAX(offset / major, 0.0), 1.0);

        if ((pp_cntl & R100_PP_PATTERN_ENABLE) && i >= 0 && i < steps &&
            !r100_line_pattern_bit(r)) {
            continue;
        }
        for (int j = low; j <= high; j++) {
            int x = steep ? j : along;
            int y = steep ? along : j;

            if (smooth) {
                draw->coverage = r100_line_coverage(a, dx, dy, length, width,
                                                    x + center, y + center);
                if (draw->coverage == 0.0f) {
                    continue;
                }
            }
            r100_line_fragment(s, a, b, f, x, y, z_bias, batch, draw);
        }
    }
    draw->smooth = false;
    r->submitted_primitives++;
}

static R100Color r100_rectangle_fourth_color(R100Color c0, R100Color c1,
                                             R100Color c2)
{
    return (R100Color) {
        c0.r + c2.r - c1.r,
        c0.g + c2.g - c1.g,
        c0.b + c2.b - c1.b,
        c0.a + c2.a - c1.a,
    };
}

static R100Vertex r100_rectangle_fourth_vertex(const R100Vertex *v0,
                                                const R100Vertex *v1,
                                                const R100Vertex *v2)
{
    R100Vertex result;
    unsigned int i;

    result.x = v0->x + v2->x - v1->x;
    result.y = v0->y + v2->y - v1->y;
    result.z = v0->z + v2->z - v1->z;
    result.w = v0->w + v2->w - v1->w;
    result.color = r100_rectangle_fourth_color(v0->color, v1->color,
                                               v2->color);
    result.specular = r100_rectangle_fourth_color(
        v0->specular, v1->specular, v2->specular);
    for (i = 0; i < 3; i++) {
        result.s[i] = v0->s[i] + v2->s[i] - v1->s[i];
        result.t[i] = v0->t[i] + v2->t[i] - v1->t[i];
        result.q[i] = v0->q[i] + v2->q[i] - v1->q[i];
    }
    return result;
}

enum {
    R100_VARY_DIFFUSE = BIT(0),
    R100_VARY_ALPHA = BIT(1),
    R100_VARY_SPECULAR = BIT(2),
    R100_VARY_FOG = BIT(3),
};

static uint32_t r100_vertex_variation(const R100Vertex *a,
                                      const R100Vertex *b)
{
    uint32_t variation = 0;

    if (a->color.r != b->color.r || a->color.g != b->color.g ||
        a->color.b != b->color.b) {
        variation |= R100_VARY_DIFFUSE;
    }
    if (a->color.a != b->color.a) {
        variation |= R100_VARY_ALPHA;
    }
    if (a->specular.r != b->specular.r ||
        a->specular.g != b->specular.g ||
        a->specular.b != b->specular.b) {
        variation |= R100_VARY_SPECULAR;
    }
    if (a->specular.a != b->specular.a) {
        variation |= R100_VARY_FOG;
    }
    return variation;
}

static uint32_t r100_primitive_variation(const R100Vertex *vertices,
                                         unsigned int count,
                                         unsigned int primitive)
{
    uint32_t variation = 0;
    unsigned int i;

    switch (primitive) {
    case R100_VF_PRIM_POINT_LIST:
        break;
    case R100_VF_PRIM_LINE_LIST:
        for (i = 0; i + 1 < count; i += 2) {
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 1]);
        }
        break;
    case R100_VF_PRIM_LINE_STRIP:
        for (i = 0; i + 1 < count; i++) {
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 1]);
        }
        break;
    case R100_VF_PRIM_TRIANGLE_LIST:
    case R100_VF_PRIM_RECTANGLE_LIST:
        for (i = 0; i + 2 < count; i += 3) {
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 1]);
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 2]);
        }
        break;
    case R100_VF_PRIM_TRIANGLE_FAN:
    case R100_VF_PRIM_POLYGON:
        for (i = 1; i + 1 < count; i++) {
            variation |= r100_vertex_variation(&vertices[0],
                                                &vertices[i]);
            variation |= r100_vertex_variation(&vertices[0],
                                                &vertices[i + 1]);
        }
        break;
    case R100_VF_PRIM_TRIANGLE_STRIP:
        for (i = 0; i + 2 < count; i++) {
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 1]);
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 2]);
        }
        break;
    case R100_VF_PRIM_QUAD_LIST:
        for (i = 0; i + 3 < count; i += 4) {
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 1]);
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 2]);
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 3]);
        }
        break;
    case R100_VF_PRIM_QUAD_STRIP:
        for (i = 0; i + 3 < count; i += 2) {
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 1]);
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 2]);
            variation |= r100_vertex_variation(&vertices[i],
                                                &vertices[i + 3]);
        }
        break;
    default:
        break;
    }
    return variation;
}

/* Shade mode 3 is not defined (Linux radeon_reg.h *_SHADE_*). */
static bool r100_shade_mode_supported(uint32_t variation,
                                      uint32_t variation_bit,
                                      uint32_t se_cntl,
                                      unsigned int shift)
{
    return !(variation & variation_bit) || extract32(se_cntl, shift, 2) != 3;
}

/*
 * SOLID specular and fog have no known source; they are taken as flat.
 * Mesa never selects SOLID; X.Org and XP 3790's driver leave both SOLID
 * with specular and fog off.
 */
static bool r100_shade_flat(uint32_t se_cntl, unsigned int shift)
{
    unsigned int mode = extract32(se_cntl, shift, 2);

    return mode == R100_SE_SHADE_FLAT ||
           (mode == R100_SE_SHADE_SOLID &&
            (shift == R100_SE_SPECULAR_SHADE_SHIFT ||
             shift == R100_SE_FOG_SHADE_SHIFT));
}

static bool r100_flat_shading_needed(ATIR100State *r)
{
    uint32_t se_cntl = r100_context_read(r, R100_SE_CNTL);

    return r100_shade_flat(se_cntl, R100_SE_DIFFUSE_SHADE_SHIFT) ||
           r100_shade_flat(se_cntl, R100_SE_ALPHA_SHADE_SHIFT) ||
           r100_shade_flat(se_cntl, R100_SE_SPECULAR_SHADE_SHIFT) ||
           r100_shade_flat(se_cntl, R100_SE_FOG_SHADE_SHIFT);
}

static void r100_apply_flat_shading(ATIR100State *r, R100Vertex *vertices,
                                    unsigned int count)
{
    uint32_t se_cntl = r100_context_read(r, R100_SE_CNTL);
    unsigned int source = extract32(se_cntl,
                                    R100_SE_FLAT_SHADE_VTX_SHIFT, 2);
    R100Color color;
    R100Color specular;
    unsigned int i;

    if (!count) {
        return;
    }
    if (source >= count || source == 3) {
        source = count - 1;
    }
    color = vertices[source].color;
    specular = vertices[source].specular;
    for (i = 0; i < count; i++) {
        if (r100_shade_flat(se_cntl, R100_SE_DIFFUSE_SHADE_SHIFT)) {
            vertices[i].color.r = color.r;
            vertices[i].color.g = color.g;
            vertices[i].color.b = color.b;
        }
        if (r100_shade_flat(se_cntl, R100_SE_ALPHA_SHADE_SHIFT)) {
            vertices[i].color.a = color.a;
        }
        if (r100_shade_flat(se_cntl, R100_SE_SPECULAR_SHADE_SHIFT)) {
            vertices[i].specular.r = specular.r;
            vertices[i].specular.g = specular.g;
            vertices[i].specular.b = specular.b;
        }
        if (r100_shade_flat(se_cntl, R100_SE_FOG_SHADE_SHIFT)) {
            vertices[i].specular.a = specular.a;
        }
    }
}

/*
 * SOLID diffuse and alpha come from RE_SOLID_COLOR, read as ARGB8888.  The
 * Rage 128 SDK manual (ch. 6, Shading) gives solid shading the colour of its
 * CONSTANT_COLOR_C; the Radeon keeps RE_SOLID_COLOR in its 3D context (Mesa
 * 7.11 radeon_state_init.c:912), and the Radeon's CONSTANT_COLOR_C (1D34h)
 * is the alternative.
 */
static void r100_apply_solid_shading(ATIR100State *r, R100Vertex *vertices,
                                     unsigned int count)
{
    uint32_t se_cntl = r100_context_read(r, R100_SE_CNTL);
    R100Color solid = r100_decode_color(r100_context_read(
        r, R100_RE_SOLID_COLOR), 6);
    bool diffuse = extract32(se_cntl, R100_SE_DIFFUSE_SHADE_SHIFT, 2) ==
                   R100_SE_SHADE_SOLID;
    bool alpha = extract32(se_cntl, R100_SE_ALPHA_SHADE_SHIFT, 2) ==
                 R100_SE_SHADE_SOLID;
    unsigned int i;

    for (i = 0; (diffuse || alpha) && i < count; i++) {
        if (diffuse) {
            vertices[i].color.r = solid.r;
            vertices[i].color.g = solid.g;
            vertices[i].color.b = solid.b;
        }
        if (alpha) {
            vertices[i].color.a = solid.a;
        }
    }
}

static void r100_draw_shaded_line(ATIVGAState *s, const R100Vertex *v0,
                                  const R100Vertex *v1,
                                  R100DirtyBatch *batch, R100DrawState *draw)
{
    R100Vertex vertices[2];

    if (r100_flat_shading_needed(&s->r100)) {
        vertices[0] = *v0;
        vertices[1] = *v1;
        r100_apply_flat_shading(&s->r100, vertices, ARRAY_SIZE(vertices));
        v0 = &vertices[0];
        v1 = &vertices[1];
    }
    r100_draw_line(s, v0, v1, batch, draw);
}

static void r100_draw_shaded_triangle(ATIVGAState *s,
                                      const R100Vertex *v0,
                                      const R100Vertex *v1,
                                      const R100Vertex *v2,
                                      R100DirtyBatch *batch,
                                      R100DrawState *draw)
{
    R100Vertex vertices[3];

    if (r100_flat_shading_needed(&s->r100)) {
        vertices[0] = *v0;
        vertices[1] = *v1;
        vertices[2] = *v2;
        r100_apply_flat_shading(&s->r100, vertices, ARRAY_SIZE(vertices));
        v0 = &vertices[0];
        v1 = &vertices[1];
        v2 = &vertices[2];
    }
    r100_draw_triangle(s, v0, v1, v2, batch, draw);
}

static void r100_draw_shaded_quad(ATIVGAState *s, const R100Vertex *v0,
                                  const R100Vertex *v1,
                                  const R100Vertex *v2,
                                  const R100Vertex *v3,
                                  bool strip, R100DirtyBatch *batch,
                                  R100DrawState *draw)
{
    R100Vertex vertices[4];

    if (r100_flat_shading_needed(&s->r100)) {
        vertices[0] = *v0;
        vertices[1] = *v1;
        vertices[2] = *v2;
        vertices[3] = *v3;
        r100_apply_flat_shading(&s->r100, vertices, ARRAY_SIZE(vertices));
        v0 = &vertices[0];
        v1 = &vertices[1];
        v2 = &vertices[2];
        v3 = &vertices[3];
    }
    r100_draw_triangle(s, v0, v1, v2, batch, draw);
    if (strip) {
        r100_draw_triangle(s, v1, v3, v2, batch, draw);
    } else {
        r100_draw_triangle(s, v0, v2, v3, batch, draw);
    }
}

static bool r100_draw_state_supported(ATIVGAState *s,
                                      const R100Vertex *vertices,
                                      unsigned int count,
                                      unsigned int primitive)
{
    ATIR100State *r = &s->r100;
    uint32_t rb_cntl = r100_context_read(r, R100_RB3D_CNTL);
    uint32_t variation;
    uint32_t se_cntl;

    if (rb_cntl & (R100_RB3D_Z_ENABLE | R100_RB3D_STENCIL_ENABLE)) {
        uint32_t zcntl = r100_context_read(r, R100_RB3D_ZSTENCILCNTL);
        unsigned int format = zcntl & R100_DEPTH_FORMAT_MASK;

        if (format != R100_DEPTH_FORMAT_16BIT_INT_Z &&
            format != R100_DEPTH_FORMAT_24BIT_INT_Z &&
            format != R100_DEPTH_FORMAT_32BIT_INT_Z) {
            return false;
        }
        if ((rb_cntl & R100_RB3D_STENCIL_ENABLE) &&
            format != R100_DEPTH_FORMAT_24BIT_INT_Z) {
            return false;
        }
    }

    se_cntl = r100_context_read(r, R100_SE_CNTL);
    if (r100_shade_mode_supported(UINT32_MAX, R100_VARY_DIFFUSE, se_cntl,
                                  R100_SE_DIFFUSE_SHADE_SHIFT) &&
        r100_shade_mode_supported(UINT32_MAX, R100_VARY_ALPHA, se_cntl,
                                  R100_SE_ALPHA_SHADE_SHIFT) &&
        r100_shade_mode_supported(UINT32_MAX, R100_VARY_SPECULAR, se_cntl,
                                  R100_SE_SPECULAR_SHADE_SHIFT) &&
        r100_shade_mode_supported(UINT32_MAX, R100_VARY_FOG, se_cntl,
                                  R100_SE_FOG_SHADE_SHIFT)) {
        return true;
    }
    variation = r100_primitive_variation(vertices, count, primitive);
    if (!r100_shade_mode_supported(variation, R100_VARY_DIFFUSE, se_cntl,
                                   R100_SE_DIFFUSE_SHADE_SHIFT) ||
        !r100_shade_mode_supported(variation, R100_VARY_ALPHA, se_cntl,
                                   R100_SE_ALPHA_SHADE_SHIFT) ||
        !r100_shade_mode_supported(variation, R100_VARY_SPECULAR, se_cntl,
                                   R100_SE_SPECULAR_SHADE_SHIFT) ||
        !r100_shade_mode_supported(variation, R100_VARY_FOG, se_cntl,
                                   R100_SE_FOG_SHADE_SHIFT)) {
        return false;
    }
    return true;
}

static void r100_draw_vertices(ATIVGAState *s, R100Vertex *vertices,
                               unsigned int count, uint32_t vf_cntl)
{
    unsigned int primitive = vf_cntl & R100_VF_PRIM_TYPE_MASK;
    R100DirtyBatch batch = { 0 };
    R100DrawState draw = { .valid = false };
    float center = r100_pixel_center(&s->r100);
    uint8_t perspective_sets;
    unsigned int i;

    if (!r100_draw_state_supported(s, vertices, count, primitive)) {
        s->r100.rejected_commands++;
        goto out;
    }
    r100_apply_solid_shading(&s->r100, vertices, count);
    /* TODO: Clip primitives in homogeneous space before viewport transform. */
    perspective_sets = r100_perspective_sets(&s->r100);
    for (i = 0; i < count; i++) {
        r100_transform_vertex(s, &vertices[i], perspective_sets);
        if (!r100_vertex_valid(&vertices[i])) {
            s->r100.rejected_commands++;
            goto out;
        }
    }
    switch (primitive) {
    case R100_VF_PRIM_POINT_LIST:
        for (i = 0; i < count; i++) {
            int x = r100_pixel_of(vertices[i].x, center);
            int y = r100_pixel_of(vertices[i].y, center);

            if (!r100_consume_draw_budget(&s->r100, 1)) {
                break;
            }
            r100_fragment(s, x, y, vertices[i].z +
                          r100_z_bias(&s->r100, R100_ZBIAS_ENABLE_POINT, 0.0),
                          vertices[i].color,
                          vertices[i].specular, vertices[i].s,
                          vertices[i].t, vertices[i].q, NULL, &batch, &draw);
            s->r100.submitted_primitives++;
        }
        break;
    case R100_VF_PRIM_LINE_LIST:
        for (i = 0; i + 1 < count; i += 2) {
            r100_draw_shaded_line(s, &vertices[i], &vertices[i + 1],
                                  &batch, &draw);
        }
        break;
    case R100_VF_PRIM_LINE_STRIP:
        for (i = 0; i + 1 < count; i++) {
            r100_draw_shaded_line(s, &vertices[i], &vertices[i + 1],
                                  &batch, &draw);
        }
        break;
    case R100_VF_PRIM_TRIANGLE_LIST:
        for (i = 0; i + 2 < count; i += 3) {
            r100_draw_shaded_triangle(s, &vertices[i], &vertices[i + 1],
                                      &vertices[i + 2], &batch, &draw);
        }
        break;
    case R100_VF_PRIM_RECTANGLE_LIST:
        for (i = 0; i + 2 < count; i += 3) {
            const R100Vertex *v = &vertices[i];
            R100Vertex rectangle[3];
            R100Vertex fourth;

            if (r100_flat_shading_needed(&s->r100)) {
                memcpy(rectangle, v, sizeof(rectangle));
                r100_apply_flat_shading(&s->r100, rectangle,
                                        ARRAY_SIZE(rectangle));
                v = rectangle;
            }
            fourth = r100_rectangle_fourth_vertex(&v[0], &v[1], &v[2]);
            r100_draw_triangle(s, &v[0], &v[1], &v[2], &batch, &draw);
            r100_draw_triangle(s, &v[0], &v[2], &fourth, &batch, &draw);
        }
        break;
    case R100_VF_PRIM_TRIANGLE_FAN:
        for (i = 1; i + 1 < count; i++) {
            r100_draw_shaded_triangle(s, &vertices[0], &vertices[i],
                                      &vertices[i + 1], &batch, &draw);
        }
        break;
    case R100_VF_PRIM_POLYGON:
        r100_apply_flat_shading(&s->r100, vertices, count);
        for (i = 1; i + 1 < count; i++) {
            r100_draw_triangle(s, &vertices[0], &vertices[i],
                               &vertices[i + 1], &batch, &draw);
        }
        break;
    case R100_VF_PRIM_TRIANGLE_STRIP:
        for (i = 0; i + 2 < count; i++) {
            const R100Vertex *v = &vertices[i];
            R100Vertex triangle[3];

            if (r100_flat_shading_needed(&s->r100)) {
                memcpy(triangle, v, sizeof(triangle));
                r100_apply_flat_shading(&s->r100, triangle,
                                        ARRAY_SIZE(triangle));
                v = triangle;
            }
            if (i & 1) {
                r100_draw_triangle(s, &v[1], &v[0], &v[2], &batch, &draw);
            } else {
                r100_draw_triangle(s, &v[0], &v[1], &v[2], &batch, &draw);
            }
        }
        break;
    case R100_VF_PRIM_QUAD_LIST:
        for (i = 0; i + 3 < count; i += 4) {
            r100_draw_shaded_quad(s, &vertices[i], &vertices[i + 1],
                                  &vertices[i + 2], &vertices[i + 3], false,
                                  &batch, &draw);
        }
        break;
    case R100_VF_PRIM_QUAD_STRIP:
        for (i = 0; i + 3 < count; i += 2) {
            r100_draw_shaded_quad(s, &vertices[i], &vertices[i + 1],
                                  &vertices[i + 2], &vertices[i + 3], true,
                                  &batch, &draw);
        }
        break;
    default:
        s->r100.rejected_commands++;
        break;
    }
out:
    r100_dirty_batch_flush(s, &batch);
}

static bool r100_draw_immediate(ATIVGAState *s, uint32_t format,
                                uint32_t vf_cntl, const uint32_t *words,
                                unsigned int word_count)
{
    unsigned int vertex_size = r100_vertex_dwords(format);
    unsigned int vertex_count = extract32(vf_cntl,
                                           R100_VF_NUM_VERTICES_SHIFT, 16);
    g_autofree R100Vertex *vertices = NULL;
    unsigned int i;

    if ((vf_cntl & R100_VF_PRIM_WALK_MASK) != R100_VF_PRIM_WALK_DATA ||
        vertex_count == 0 || vertex_count > R100_MAX_DRAW_VERTICES ||
        vertex_size == 0 || vertex_count > word_count / vertex_size ||
        vertex_count * vertex_size != word_count) {
        s->r100.rejected_commands++;
        return false;
    }

    vertices = g_new0(R100Vertex, vertex_count);
    for (i = 0; i < vertex_count; i++) {
        if (!r100_parse_vertex(words + i * vertex_size, vertex_size,
                               format, vf_cntl, &vertices[i])) {
            s->r100.rejected_commands++;
            return false;
        }
    }
    s->r100.se_vtx_fmt = format;
    s->r100.se_vf_cntl = vf_cntl;
    r100_draw_vertices(s, vertices, vertex_count, vf_cntl);
    return true;
}

typedef struct R100VertexCacheEntry {
    uint32_t index;
    uint32_t words[R100_MAX_VERTEX_COMPONENTS];
    R100Vertex vertex;
    bool valid;
} R100VertexCacheEntry;

/* The format and VF control are fixed for this indexed draw. */
typedef struct R100VertexCache {
    R100VertexCacheEntry entry[8];
} R100VertexCache;

static bool r100_fetch_vertex(ATIVGAState *s, uint32_t index,
                              uint32_t format, uint32_t vf_cntl,
                              R100Vertex *vertex, R100VertexCache *cache)
{
    ATIR100State *r = &s->r100;
    unsigned int vertex_size = r100_vertex_dwords(format);
    uint32_t words[R100_MAX_VERTEX_COMPONENTS];
    unsigned int word = 0;
    unsigned int i, j;

    if (!vertex_size || vertex_size > ARRAY_SIZE(words)) {
        return false;
    }
    for (i = 0; i < r->vertex_array_count; i++) {
        ATIR100VertexArray *array = &r->vertex_array[i];

        if (!array->components ||
            (array->stride && array->stride < array->components) ||
            array->components > vertex_size - word) {
            return false;
        }
        {
            uint64_t dword = (uint64_t)index * array->stride;
            const uint8_t *data = NULL;

            if (dword <= (UINT64_MAX - array->address) / 4) {
                data = r100_local_vram_ptr(s, array->address + dword * 4,
                                           (uint64_t)array->components * 4);
            }
            if (data) {
                /* One validated contiguous VRAM read, then per-word swap. */
                memcpy(words + word, data, array->components * 4);
                for (j = 0; j < array->components; j++, word++) {
                    words[word] = r100_swap_word(le32_to_cpu(words[word]),
                        r->se_cntl_status & R100_VC_SWAP_MASK);
                }
                continue;
            }
        }
        for (j = 0; j < array->components; j++) {
            uint64_t dword = (uint64_t)index * array->stride + j;

            if (dword > (UINT64_MAX - array->address) / 4 ||
                !r100_gpu_read_u32(s, array->address + dword * 4,
                                   &words[word++])) {
                return false;
            }
            words[word - 1] = r100_swap_word(words[word - 1],
                                             r->se_cntl_status &
                                             R100_VC_SWAP_MASK);
        }
    }
    if (word != vertex_size) {
        return false;
    }
    if (cache) {
        R100VertexCacheEntry *entry = &cache->entry[index %
                                                   ARRAY_SIZE(cache->entry)];

        /* CPU/DMA writes and MMIO reads remain visible on every reference. */
        if (entry->valid && entry->index == index &&
            !memcmp(entry->words, words, vertex_size * sizeof(*words))) {
            *vertex = entry->vertex;
            return true;
        }
        if (!r100_parse_vertex(words, vertex_size, format, vf_cntl, vertex)) {
            return false;
        }
        entry->index = index;
        memcpy(entry->words, words, vertex_size * sizeof(*words));
        entry->vertex = *vertex;
        entry->valid = true;
        return true;
    }
    return r100_parse_vertex(words, vertex_size, format, vf_cntl, vertex);
}

static bool r100_draw_vbuf(ATIVGAState *s, uint32_t format,
                           uint32_t vf_cntl)
{
    ATIR100State *r = &s->r100;
    unsigned int vertex_size = r100_vertex_dwords(format);
    unsigned int vertex_count = extract32(vf_cntl,
                                           R100_VF_NUM_VERTICES_SHIFT, 16);
    g_autofree R100Vertex *vertices = NULL;
    unsigned int i;

    if (r->vertex_array_count == 0 ||
        (vf_cntl & R100_VF_PRIM_WALK_MASK) != R100_VF_PRIM_WALK_LIST ||
        vertex_count == 0 || vertex_count > R100_MAX_DRAW_VERTICES ||
        vertex_size == 0 || vertex_size > R100_MAX_VERTEX_COMPONENTS ||
        !r100_consume_command_work(
            r, (uint64_t)vertex_count *
               (vertex_size + R100_VERTEX_WORK_OVERHEAD))) {
        r->rejected_commands++;
        return false;
    }

    vertices = g_new0(R100Vertex, vertex_count);
    for (i = 0; i < vertex_count; i++) {
        if (!r100_fetch_vertex(s, i, format, vf_cntl, &vertices[i], NULL)) {
            r->rejected_commands++;
            return false;
        }
    }
    r->se_vtx_fmt = format;
    r->se_vf_cntl = vf_cntl;
    r100_draw_vertices(s, vertices, vertex_count, vf_cntl);
    return true;
}

static bool r100_draw_indexed(ATIVGAState *s, uint32_t format,
                              uint32_t vf_cntl, const uint32_t *indices,
                              unsigned int index_dwords)
{
    ATIR100State *r = &s->r100;
    unsigned int vertex_size = r100_vertex_dwords(format);
    unsigned int vertex_count = extract32(vf_cntl,
                                           R100_VF_NUM_VERTICES_SHIFT, 16);
    bool index32 = vf_cntl & R100_VF_INDEX_SIZE_32;
    unsigned int expected_dwords = index32 ? vertex_count :
                                           DIV_ROUND_UP(vertex_count, 2);
    g_autofree R100Vertex *vertices = NULL;
    unsigned int i;
    R100VertexCache cache = { 0 };

    if (!r->vertex_array_count ||
        (vf_cntl & R100_VF_PRIM_WALK_MASK) != R100_VF_PRIM_WALK_IND ||
        !vertex_count || vertex_count > R100_MAX_DRAW_VERTICES ||
        index_dwords != expected_dwords || vertex_size == 0 ||
        vertex_size > R100_MAX_VERTEX_COMPONENTS ||
        !r100_consume_command_work(
            r, (uint64_t)vertex_count *
               (vertex_size + R100_VERTEX_WORK_OVERHEAD))) {
        r->rejected_commands++;
        return false;
    }
    vertices = g_new0(R100Vertex, vertex_count);
    for (i = 0; i < vertex_count; i++) {
        uint32_t index = index32 ? indices[i] :
                         i & 1 ? indices[i / 2] >> 16 :
                                 indices[i / 2] & 0xffff;

        if (!r100_fetch_vertex(s, index, format, vf_cntl, &vertices[i],
                               &cache)) {
            r->rejected_commands++;
            return false;
        }
    }
    r->se_vtx_fmt = format;
    r->se_vf_cntl = vf_cntl;
    r100_draw_vertices(s, vertices, vertex_count, vf_cntl);
    return true;
}

static bool r100_load_vbpntr(ATIVGAState *s, const uint32_t *payload,
                             unsigned int count)
{
    ATIR100State *r = &s->r100;
    unsigned int arrays;
    unsigned int word = 1;
    unsigned int i;

    if (!count) {
        return false;
    }
    /*
     * The count is 5 bits (Linux r100.c r100_packet3_load_vbpntr); XP 3790's
     * driver loads zero arrays.
     */
    arrays = payload[0] & 0x1f;
    if (arrays > ATI_R100_MAX_VERTEX_ARRAYS) {
        return false;
    }
    memset(r->vertex_array, 0, sizeof(r->vertex_array));
    for (i = 0; i < arrays; i += 2) {
        uint32_t descriptor;

        if (word >= count) {
            return false;
        }
        descriptor = payload[word++];
        if (word >= count) {
            return false;
        }
        r->vertex_array[i].components = descriptor & 0xff;
        r->vertex_array[i].stride = (descriptor >> 8) & 0xff;
        r->vertex_array[i].address = payload[word++];
        if (i + 1 < arrays) {
            if (word >= count) {
                return false;
            }
            r->vertex_array[i + 1].components = (descriptor >> 16) & 0xff;
            r->vertex_array[i + 1].stride = descriptor >> 24;
            r->vertex_array[i + 1].address = payload[word++];
        }
    }
    r->vertex_array_count = arrays;
    return word == count;
}

/*
 * Run one draw with fresh work limits: the CP calls in here synchronously,
 * so the limits bound a single packet or SE_PORT_DATA batch.
 */
static void r100_budget_begin(ATIR100State *r)
{
    r->draw_budget_remaining = R100_MAX_DRAW_PIXELS;
    r->command_work_remaining = R100_MAX_COMMAND_WORK;
    r->command_budget_exhausted = false;
}

static void r100_budget_end(ATIR100State *r)
{
    r->draw_budget_remaining = 0;
    r->command_work_remaining = 0;
}

/* x-r100-3d=off keeps the 3D registers and packets but drops their draws. */
static bool r100_draws_enabled(ATIVGAState *s)
{
    static bool logged;

    if (s->r100_3d) {
        return true;
    }
    if (!logged) {
        logged = true;
        qemu_log_mask(LOG_UNIMP, "ati-vga: R100 3D draws are off "
                      "(x-r100-3d)\n");
    }
    return false;
}

/* Vertices written to SE_PORT_DATA0-31 draw once SE_VF_CNTL's count is in. */
static void r100_port_submit(ATIVGAState *s)
{
    ATIR100State *r = &s->r100;

    if (!r->port_data_expected ||
        r->port_data_count < r->port_data_expected) {
        return;
    }
    if (r100_draws_enabled(s)) {
        r100_budget_begin(r);
        r100_draw_immediate(s, r->se_vtx_fmt, r->se_vf_cntl,
                            r->port_data, r->port_data_expected);
        r100_budget_end(r);
    }
    r->port_data_count = 0;
}

bool ati_r100_3d_packet3(ATIVGAState *s, unsigned int opcode,
                         const uint32_t *payload, unsigned int count)
{
    ATIR100State *r = &s->r100;
    bool ok;

    if (opcode == R100_PACKET3_3D_LOAD_VBPNTR) {
        return r100_load_vbpntr(s, payload, count);
    }
    if (opcode == R100_PACKET3_3D_CLEAR_ZMASK) {
        return r100_clear_zmask(r, payload, count);
    }
    if (!r100_draws_enabled(s)) {
        return true;
    }
    r100_budget_begin(r);
    switch (opcode) {
    case R100_PACKET3_3D_RNDR_GEN_INDX_PRIM:
        if (count < 4) {
            ok = false;
            break;
        }
        r->vertex_array_count = 1;
        r->vertex_array[0].address = payload[0];
        r->vertex_array[0].components = r100_vertex_dwords(payload[2]);
        r->vertex_array[0].stride = r->vertex_array[0].components;
        if ((payload[3] & R100_VF_PRIM_WALK_MASK) == R100_VF_PRIM_WALK_IND) {
            ok = r100_draw_indexed(s, payload[2], payload[3],
                                   payload + 4, count - 4);
        } else {
            ok = count == 4 && r100_draw_vbuf(s, payload[2], payload[3]);
        }
        break;
    case R100_PACKET3_3D_DRAW_VBUF:
        ok = count >= 2 && r100_draw_vbuf(s, payload[0], payload[1]);
        break;
    case R100_PACKET3_3D_DRAW_VBUF_2:
        ok = count >= 1 && r100_draw_vbuf(s, r->se_vtx_fmt, payload[0]);
        break;
    case R100_PACKET3_3D_RNDR_GEN_PRIM:
    case R100_PACKET3_3D_DRAW_IMMD:
        ok = count >= 2 && r100_draw_immediate(s, payload[0], payload[1],
                                               payload + 2, count - 2);
        break;
    case R100_PACKET3_3D_DRAW_IMMD_2:
        ok = count >= 1 && r100_draw_immediate(s, r->se_vtx_fmt, payload[0],
                                               payload + 1, count - 1);
        break;
    case R100_PACKET3_3D_DRAW_INDX:
        ok = count >= 2 && r100_draw_indexed(s, payload[0], payload[1],
                                             payload + 2, count - 2);
        break;
    case R100_PACKET3_3D_DRAW_INDX_2:
        ok = count >= 1 && r100_draw_indexed(s, r->se_vtx_fmt, payload[0],
                                             payload + 1, count - 1);
        break;
    default:
        ok = false;
        break;
    }
    r100_budget_end(r);
    return ok;
}

bool ati_r100_3d_read(ATIVGAState *s, hwaddr addr, unsigned int size,
                      uint32_t *val)
{
    ATIR100State *r = &s->r100;
    hwaddr base = addr & ~3ULL;
    uint32_t *reg;
    uint32_t value;

    if (base == R100_SE_CNTL_STATUS) {
        value = r->se_cntl_status;
    } else {
        reg = r100_register_ptr(r, base);
        if (reg == NULL) {
            return false;
        }
        value = *reg;
    }
    *val = r100_extract_read(value, addr, size);
    return true;
}

bool ati_r100_3d_write(ATIVGAState *s, hwaddr addr, uint64_t data,
                       unsigned int size)
{
    ATIR100State *r = &s->r100;
    hwaddr base = addr & ~3ULL;
    uint32_t *reg;
    uint32_t value;

    if (base == R100_FOG_TABLE_INDEX) {
        if (size == 4 && !(addr & 3)) {
            r->fog_table_index = data & UINT8_MAX;
        }
        return true;
    }
    if (base == R100_FOG_TABLE_DATA) {
        if (size == 4 && !(addr & 3)) {
            r->fog_table[r->fog_table_index++] = data & UINT8_MAX;
        }
        return true;
    }
    if (base == R100_RE_STIPPLE_DATA) {
        uint32_t *line = r100_context_reg(r, R100_RE_STIPPLE_ADDR);

        if (size == 4 && !(addr & 3)) {
            r->stipple[*line & 31] = data;
            *line = (*line + 1) & 31;
        }
        return true;
    }
    if (base >= R100_SE_PORT_DATA0 && base <= R100_SE_PORT_DATA_END) {
        if (size == 4 && !(addr & 3) &&
            r->port_data_count < ATI_R100_MAX_VERTEX_DWORDS) {
            r->port_data[r->port_data_count++] = data;
            r100_port_submit(s);
        }
        return true;
    }
    if (base == R100_SE_CNTL_STATUS) {
        /* The RV100 has no TCL (Mesa gives it no RADEON_CHIPSET_TCL). */
        value = r100_merge_write(r->se_cntl_status, addr, data, size);
        r->se_cntl_status = (value & R100_VC_SWAP_MASK) | R100_TCL_BYPASS;
        return true;
    }
    reg = r100_register_ptr(r, base);
    if (reg == NULL) {
        return false;
    }
    *reg = r100_merge_write(*reg, addr, data, size);
    r->generation++;
    if (base == R100_SE_VF_CNTL) {
        r->port_data_count = 0;
        r->port_data_expected = r100_vertex_dwords(r->se_vtx_fmt) *
            extract32(r->se_vf_cntl, R100_VF_NUM_VERTICES_SHIFT, 16);
        if (r->port_data_expected > ATI_R100_MAX_VERTEX_DWORDS) {
            r->port_data_expected = 0;
            r->rejected_commands++;
        }
    }
    return true;
}

void ati_r100_3d_reset(ATIVGAState *s)
{
    ATIR100State *r = &s->r100;
    uint64_t generation = r->generation;

    memset(r, 0, sizeof(*r));
    r->generation = generation + 1;
    r->se_cntl_status = R100_TCL_BYPASS;
    r->context[(R100_RB3D_PLANEMASK - R100_CONTEXT_BASE) / 4] = UINT32_MAX;
    r->context[(R100_SE_CNTL - R100_CONTEXT_BASE) / 4] =
        (3U << 1) | (3U << 3) | (2U << 8) | (2U << 10);
}

int ati_r100_3d_post_load(ATIVGAState *s)
{
    ATIR100State *r = &s->r100;

    r->generation++;
    r100_budget_end(r);
    r->command_budget_exhausted = false;
    r->se_cntl_status = (r->se_cntl_status & R100_VC_SWAP_MASK) |
                        R100_TCL_BYPASS;
    if (r->vertex_array_count > ATI_R100_MAX_VERTEX_ARRAYS ||
        r->port_data_count > ATI_R100_MAX_VERTEX_DWORDS ||
        r->port_data_expected > ATI_R100_MAX_VERTEX_DWORDS) {
        return -EINVAL;
    }
    return 0;
}

static const VMStateDescription vmstate_ati_r100_vertex_array = {
    .name = "ati-vga/r100-3d/vertex-array",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(address, ATIR100VertexArray),
        VMSTATE_UINT16(stride, ATIR100VertexArray),
        VMSTATE_UINT8(components, ATIR100VertexArray),
        VMSTATE_UINT8(reserved, ATIR100VertexArray),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_r100_zmask_needed(void *opaque)
{
    ATIR100State *r = opaque;

    return r->depth_clear_value || r->zmask_offset ||
           !buffer_is_zero(r->zmask_clear, sizeof(r->zmask_clear));
}

static const VMStateDescription vmstate_ati_r100_zmask = {
    .name = "ati-vga/r100-3d/zmask",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_r100_zmask_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(depth_clear_value, ATIR100State),
        VMSTATE_UINT32(zmask_offset, ATIR100State),
        VMSTATE_UINT64_ARRAY(zmask_clear, ATIR100State,
                             ATI_R100_ZMASK_TILES / 64),
        VMSTATE_END_OF_LIST()
    },
};

static bool ati_r100_stipple_needed(void *opaque)
{
    ATIR100State *r = opaque;

    return !buffer_is_zero(r->stipple, sizeof(r->stipple)) ||
           !buffer_is_zero(r->cubic_offset, sizeof(r->cubic_offset));
}

static const VMStateDescription vmstate_ati_r100_stipple = {
    .name = "ati-vga/r100-3d/stipple",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_r100_stipple_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(stipple, ATIR100State, 32),
        VMSTATE_UINT32_ARRAY(cubic_offset, ATIR100State, 10),
        VMSTATE_END_OF_LIST()
    },
};

const VMStateDescription vmstate_ati_r100_3d = {
    .name = "ati-vga/r100-3d",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(context, ATIR100State, ATI_R100_CONTEXT_DWORDS),
        VMSTATE_UINT32(re_top_left, ATIR100State),
        VMSTATE_UINT32(re_misc, ATIR100State),
        VMSTATE_UINT32(se_vtx_fmt, ATIR100State),
        VMSTATE_UINT32(se_vf_cntl, ATIR100State),
        VMSTATE_UINT32(se_cntl_status, ATIR100State),
        VMSTATE_UINT8_ARRAY(fog_table, ATIR100State,
                            ATI_R100_FOG_TABLE_ENTRIES),
        VMSTATE_UINT8(fog_table_index, ATIR100State),
        VMSTATE_STRUCT_ARRAY(vertex_array, ATIR100State,
                             ATI_R100_MAX_VERTEX_ARRAYS, 1,
                             vmstate_ati_r100_vertex_array,
                             ATIR100VertexArray),
        VMSTATE_UINT32(vertex_array_count, ATIR100State),
        VMSTATE_UINT32_ARRAY(port_data, ATIR100State,
                             ATI_R100_MAX_VERTEX_DWORDS),
        VMSTATE_UINT32(port_data_count, ATIR100State),
        VMSTATE_UINT32(port_data_expected, ATIR100State),
        VMSTATE_UINT64(submitted_primitives, ATIR100State),
        VMSTATE_UINT64(rejected_commands, ATIR100State),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_ati_r100_zmask,
        &vmstate_ati_r100_stipple,
        NULL
    },
};
