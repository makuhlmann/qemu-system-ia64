/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ATI Radeon R100: where a pixel of a tiled surface sits in memory.
 *
 * AMD R5xx Acceleration guide v1.5, chapters 2 and 4: a micro tile is 32
 * consecutive bytes, a macro tile 2 KiB of 8x8 micro tiles, and the R100's
 * layouts are the same (Mesa's R100-R500 span code below uses one set of
 * formulas).  The reorder of micro tiles inside a macro tile is Mesa 7.11
 * radeon_span.c radeon_ptr_4byte and radeon_ptr_2byte_8x2; the depth buffer,
 * which the R100 always tiles, is XFree86 4.3 radeon_span.c radeon_mba_z16
 * and radeon_mba_z32.
 */

#include "qemu/osdep.h"
#include "ati_int.h"

/*
 * Colour and texture surfaces, in byte coordinates: 32-bit micro tiles are
 * 4x2 pixels and 16-bit ones 8x2, both 16 bytes by 2 lines, so the two Mesa
 * functions agree once x is counted in bytes.  radeon_ptr_2byte_8x2's lowest
 * terms, (x & 15) << 2 and (x & 3) << 2, would overlap the next field or drop
 * x bit 2; the guide's 128x8 and 64x16 macro tiles need x & 31 and x & 15 in
 * bytes, as here.  The R100 has no other micro tile for 8-bit pixels, unlike
 * the guide's 8x4: Linux 2.6 radeon_state.c radeon_cp_dispatch_texture tiles
 * every format 16 bytes by 2 lines, and the XP driver uploads its micro-tiled
 * DXT1 mipmaps as 8-bit blits whose 16x2 level takes 32 bytes.
 */
bool ati_r100_tile_offset(unsigned int tile, unsigned int cpp, uint32_t pitch,
                          uint32_t xbyte, uint32_t y, uint64_t *offset)
{
    uint64_t a;

    if (cpp != 1 && cpp != 2 && cpp != 4) {
        return false;
    }
    switch (tile & ATI_R100_TILE_BOTH) {
    case ATI_R100_TILE_LINEAR:
        a = (uint64_t)y * pitch + xbyte;
        break;
    case ATI_R100_TILE_MICRO:
        a = (uint64_t)(y >> 1) * pitch * 2 + (uint64_t)(xbyte >> 4) * 32 +
            (y & 1) * 16 + (xbyte & 15);
        break;
    case ATI_R100_TILE_MACRO:
        a = ((uint64_t)(y >> 3) * (pitch >> 8) + (xbyte >> 8)) << 11;
        a |= (((y >> 2) ^ (xbyte >> 8)) & 1U) << 10;
        a |= (((y >> 3) ^ (xbyte >> 7)) & 1U) << 9;
        a |= (((y >> 1) ^ (xbyte >> 7)) & 1U) << 8;
        a |= (((y >> 2) ^ (xbyte >> 6)) & 1U) << 7;
        a |= (y & 1U) << 6;
        a |= xbyte & 63;
        break;
    default:
        a = ((uint64_t)(y >> 4) * (pitch >> 7) + (xbyte >> 7)) << 11;
        a |= (((y >> 3) ^ (xbyte >> 7)) & 1U) << 10;
        a |= (((y >> 4) ^ (xbyte >> 6)) & 1U) << 9;
        a |= (((y >> 2) ^ (xbyte >> 6)) & 1U) << 8;
        a |= (((y >> 3) ^ (xbyte >> 5)) & 1U) << 7;
        a |= ((y >> 1) & 1U) << 6;
        a |= ((xbyte >> 4) & 1U) << 5;
        a |= (y & 1U) << 4;
        a |= xbyte & 15;
        break;
    }
    *offset = a;
    return true;
}

/* Bytes from xbyte on that lie together in memory: up to the micro tile line. */
uint32_t ati_r100_tile_run(unsigned int tile, uint32_t xbyte)
{
    switch (tile & ATI_R100_TILE_BOTH) {
    case ATI_R100_TILE_LINEAR:
        return UINT32_MAX - xbyte;
    case ATI_R100_TILE_MACRO:
        return 64 - (xbyte & 63);
    default:
        return 16 - (xbyte & 15);
    }
}

/*
 * Copy rectangle r between a tiled surface at vram + base and lin, whose
 * lines are stride bytes apart and whose first line is r->y.  Pixels left of
 * or above the surface or past the end of the video memory are left alone;
 * lo and hi grow around the bytes written to the video memory.
 */
void ati_r100_tile_copy(uint8_t *vram, uint64_t vram_size, uint32_t base,
                        unsigned int tile, unsigned int cpp, uint32_t pitch,
                        const QemuRect *r, uint8_t *lin, int stride,
                        bool to_vram, hwaddr *lo, hwaddr *hi)
{
    int first = MAX(r->x, 0);
    int64_t end = ((int64_t)r->x + r->width) * cpp;

    for (int y = 0; y < r->height; y++) {
        uint8_t *line = lin + (ptrdiff_t)y * stride;
        int64_t x = (int64_t)first * cpp;

        if (r->y + y < 0) {
            continue;
        }
        while (x < end) {
            uint32_t n = MIN(end - x, ati_r100_tile_run(tile, x));
            uint64_t off, room;

            if (!ati_r100_tile_offset(tile, cpp, pitch, x, r->y + y, &off)) {
                return;
            }
            off += base;
            room = off < vram_size ? (vram_size - off) / cpp * cpp : 0;
            if (room >= n) {
                uint8_t *v = vram + off;
                uint8_t *to = to_vram ? v : line + x;
                const uint8_t *from = to_vram ? line + x : v;

                /* A constant size is a move or two instead of a call. */
                if (n == 16) {
                    memcpy(to, from, 16);
                } else {
                    memcpy(to, from, n);
                }
            } else if (to_vram) {
                memcpy(vram + off, line + x, room);
            } else {
                memcpy(line + x, vram + off, room);
            }
            if (to_vram && room) {
                *lo = MIN(*lo, off);
                *hi = MAX(*hi, off + MIN(room, n));
            }
            x += n;
        }
    }
}

/* The depth buffer; pitch in pixels, as RB3D_DEPTHPITCH holds it. */
uint64_t ati_r100_depth_offset(unsigned int cpp, uint32_t pitch,
                               uint32_t x, uint32_t y)
{
    uint64_t ba;
    uint64_t a;

    if (cpp == 2) {
        ba = (uint64_t)(y / 16) * (pitch / 32) + x / 32;
        a = (x & 7) << 1;
        a |= (y & 7) << 4;
        a |= (x & 8) << 4;
        a |= (ba & 3) << 8;
        a |= (y & 8) << 7;
        a |= ((x & 0x10) ^ (y & 0x10)) << 7;
    } else {
        ba = (uint64_t)(y / 16) * (pitch / 16) + x / 16;
        a = (x & 7) << 2;
        a |= (y & 3) << 5;
        a |= (((x & 0x10) >> 2) ^ (y & 4)) << 5;
        a |= (ba & 3) << 8;
        a |= (y & 8) << 7;
        a |= (((x & 8) << 1) ^ (y & 0x10)) << 7;
    }
    return a | (ba & ~3ULL) << 10;
}
