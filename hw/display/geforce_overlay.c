/*
 * QEMU NVIDIA NV15 video overlay (PVIDEO)
 *
 * PVIDEO reads a packed YUV picture from VRAM, scales it to the output window
 * and mixes it into the graphics stream below the cursor, where the graphics
 * pixels have the key colour or everywhere.  The registers are those of
 * envytools rnndb/display/nv10_pvideo.xml; their use follows nv_video.c of
 * xf86-video-nv and dispnv04/overlay.c of the Linux nouveau driver.  The
 * latter reads planar formats only from the NV17 on.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bswap.h"
#include "ui/console.h"
#include "ui/surface.h"
#include "geforce.h"

#define PVIDEO_INTR             0x8100
#define PVIDEO_INTR_EN          0x8140
#define PVIDEO_BUFFER           0x8700
#define PVIDEO_STOP             0x8704
#define PVIDEO_BASE             0x8900
#define PVIDEO_LIMIT            0x8908
#define PVIDEO_LUMINANCE        0x8910
#define PVIDEO_CHROMINANCE      0x8918
#define PVIDEO_OFFSET_BUFF      0x8920
#define PVIDEO_SIZE_IN          0x8928
#define PVIDEO_POINT_IN         0x8930
#define PVIDEO_DS_DX            0x8938
#define PVIDEO_DT_DY            0x8940
#define PVIDEO_POINT_OUT        0x8948
#define PVIDEO_SIZE_OUT         0x8950
#define PVIDEO_FORMAT           0x8958
#define PVIDEO_COLOR_KEY        0x8b00

#define PVIDEO_FORMAT_YUY2      BIT(16)
#define PVIDEO_FORMAT_KEY       BIT(20)
#define PVIDEO_FORMAT_BT709     BIT(24)

#define REG(s, addr)            ((s)->video_regs[((addr) - 0x8000) >> 2])

typedef struct OvlLine {
    int line;
    int16_t y[2048], u[1024], v[1024];
} OvlLine;

bool nv_ovl_active(NV15State *s)
{
    return s->video_buffer >= 0 && !(REG(s, PVIDEO_STOP) & 1);
}

uint32_t nv_ovl_read(NV15State *s, uint32_t address)
{
    return REG(s, address);
}

void nv_ovl_write(NV15State *s, uint32_t address, uint32_t value)
{
    switch (address) {
    case PVIDEO_INTR:
        value = REG(s, address) & ~value;
        break;
    }
    REG(s, address) = value;
    s->full_update_pending = true;
}

/* A buffer that the guest marks for use is shown from the next blank on. */
void nv_ovl_vblank(NV15State *s)
{
    for (int i = 0; i < 2; i++) {
        uint32_t use = 1U << (i * 4);

        if (REG(s, PVIDEO_BUFFER) & use) {
            REG(s, PVIDEO_BUFFER) &= ~use;
            s->video_buffer = i;
        }
    }
}

void nv_ovl_reset(NV15State *s)
{
    memset(s->video_regs, 0, sizeof(s->video_regs));
    s->video_buffer = -1;
}

static void ovl_read_line(NV15State *s, OvlLine *l, uint32_t base,
                          uint32_t limit, int line, int width, bool yuy2)
{
    const uint8_t *vram = s->vga.vram_ptr;

    if (l->line == line) {
        return;
    }
    l->line = line;
    for (int x = 0; x < width; x += 2) {
        uint32_t addr = base + x * 2;
        uint32_t c = 0;

        if ((uint64_t)addr + 3 <= limit) {
            c = ldl_le_p(vram + addr);
        }
        if (!yuy2) {
            c = (c & 0x00ff00ff) << 8 | (c >> 8 & 0x00ff00ff);
        }
        l->y[x] = c & 0xff;
        l->y[x + 1] = c >> 16 & 0xff;
        l->u[x / 2] = c >> 8 & 0xff;
        l->v[x / 2] = c >> 24;
    }
}

static int ovl_lerp(int a, int b, int frac)
{
    return a + ((b - a) * frac + 128) / 256;
}

static uint8_t ovl_clamp(int v)
{
    return MIN(MAX((v + 2048) >> 12, 0), 255);
}

/*
 * Brightness, contrast and the product of saturation and the hue's sine and
 * cosine have 4096 for 1.0, as the default values of the drivers show.
 */
static uint32_t ovl_rgb(NV15State *s, int y, int u, int v)
{
    static const int matrix[2][4] = {
        { 6537, -3330, -1602, 8266 },           /* ITU-R BT.601 */
        { 7344, -2187, -872, 8663 },            /* ITU-R BT.709 */
    };
    int i = s->video_buffer;
    const int *m = matrix[!!(REG(s, PVIDEO_FORMAT + i * 4) &
                             PVIDEO_FORMAT_BT709)];
    uint32_t luma = REG(s, PVIDEO_LUMINANCE + i * 4);
    uint32_t chroma = REG(s, PVIDEO_CHROMINANCE + i * 4);
    int c = (int16_t)chroma, n = (int16_t)(chroma >> 16);
    int64_t yy = (int64_t)(y - 16) * 4769 * (luma & 0xffff) / 4096 +
                 (int16_t)(luma >> 16) * 4096;
    int uu = ((u - 128) * c + (v - 128) * n) / 4096;
    int vv = ((v - 128) * c - (u - 128) * n) / 4096;

    yy = MIN(MAX(yy, -(1 << 24)), 1 << 24);
    return ovl_clamp(yy + m[0] * vv) << 16 |
           ovl_clamp(yy + m[1] * vv + m[2] * uu) << 8 |
           ovl_clamp(yy + m[3] * uu);
}

static bool ovl_key(NV15State *s, int x, int y)
{
    const uint8_t *row = s->vga.vram_ptr + s->disp_offset +
                         (uint64_t)y * s->svga_pitch;
    uint32_t pixel, mask;

    if (s->svga_bpp == 8) {
        pixel = row[x];
        mask = 0xff;
    } else if (s->svga_bpp == 16) {
        pixel = lduw_le_p(row + x * 2);
        mask = 0xffff;
    } else {
        pixel = ldl_le_p(row + x * 4);
        mask = 0xffffff;
    }
    return !((pixel ^ REG(s, PVIDEO_COLOR_KEY)) & mask);
}

/* Mix the picture into a finished frame, whose scanout is inside the VRAM. */
void nv_ovl_draw(NV15State *s, DisplaySurface *surface)
{
    g_autofree OvlLine *line = g_new(OvlLine, 2);
    unsigned o = s->video_buffer * 4;
    uint32_t format = REG(s, PVIDEO_FORMAT + o);
    uint32_t pitch = format & 0xffff;
    uint32_t base = REG(s, PVIDEO_BASE + o) + REG(s, PVIDEO_OFFSET_BUFF + o);
    uint32_t limit = MIN(REG(s, PVIDEO_LIMIT + o), s->vga.vram_size - 1);
    int in_w = MIN(REG(s, PVIDEO_SIZE_IN + o) & 0xffff, 2048);
    int in_h = REG(s, PVIDEO_SIZE_IN + o) >> 16;
    int x0 = REG(s, PVIDEO_POINT_OUT + o) & 0xffff;
    int y0 = REG(s, PVIDEO_POINT_OUT + o) >> 16;
    int w = REG(s, PVIDEO_SIZE_OUT + o) & 0xffff;
    int h = REG(s, PVIDEO_SIZE_OUT + o) >> 16;
    /* POINT_IN has 4 bits of fraction, the steps have 20. */
    uint64_t s0 = (uint64_t)(REG(s, PVIDEO_POINT_IN + o) & 0xffff) << 16;
    uint64_t t0 = (uint64_t)(REG(s, PVIDEO_POINT_IN + o) >> 16) << 16;

    if (!in_w || !in_h) {
        return;
    }
    line[0].line = line[1].line = -1;
    w = MIN(w, surface_width(surface) - x0);
    h = MIN(h, surface_height(surface) - y0);
    for (int y = 0; y < h; y++) {
        uint64_t t = t0 + (uint64_t)y * REG(s, PVIDEO_DT_DY + o);
        int l0 = MIN(t >> 20, in_h - 1);
        int l1 = MIN(l0 + 1, in_h - 1);
        int tf = t >> 12 & 0xff;
        OvlLine *a = &line[l0 & 1], *b = &line[l1 & 1];
        uint32_t *dst = (uint32_t *)(surface_data(surface) +
                        (y0 + y) * surface_stride(surface)) + x0;

        ovl_read_line(s, a, base + l0 * pitch, limit, l0, in_w,
                      format & PVIDEO_FORMAT_YUY2);
        ovl_read_line(s, b, base + l1 * pitch, limit, l1, in_w,
                      format & PVIDEO_FORMAT_YUY2);
        for (int x = 0; x < w; x++) {
            uint64_t sx = s0 + (uint64_t)x * REG(s, PVIDEO_DS_DX + o);
            int p0 = MIN(sx >> 20, in_w - 1);
            int p1 = MIN(p0 + 1, in_w - 1);
            int c0 = p0 / 2;
            int c1 = MIN(c0 + 1, (in_w - 1) / 2);
            int pf = sx >> 12 & 0xff, cf = sx >> 13 & 0xff;

            if ((format & PVIDEO_FORMAT_KEY) && !ovl_key(s, x0 + x, y0 + y)) {
                continue;
            }
            dst[x] = ovl_rgb(s,
                ovl_lerp(ovl_lerp(a->y[p0], a->y[p1], pf),
                         ovl_lerp(b->y[p0], b->y[p1], pf), tf),
                ovl_lerp(ovl_lerp(a->u[c0], a->u[c1], cf),
                         ovl_lerp(b->u[c0], b->u[c1], cf), tf),
                ovl_lerp(ovl_lerp(a->v[c0], a->v[c1], cf),
                         ovl_lerp(b->v[c0], b->v[c1], cf), tf));
        }
    }
}
