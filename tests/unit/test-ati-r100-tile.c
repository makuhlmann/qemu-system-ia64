/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ati_r100_tile_copy() moves runs of pixels; compare it with a copy that
 * asks ati_r100_tile_offset() for every pixel.
 */

#include "qemu/osdep.h"
#include "hw/display/ati_int.h"

#define VRAM_SIZE (256 * 1024)
#define LINES 48

static void reference_copy(uint8_t *vram, uint64_t vram_size, uint32_t base,
                           unsigned int tile, unsigned int cpp, uint32_t pitch,
                           const QemuRect *r, uint8_t *lin, int stride,
                           bool to_vram, hwaddr *lo, hwaddr *hi)
{
    for (int y = 0; y < r->height; y++) {
        for (int x = r->x; x < r->x + r->width; x++) {
            uint8_t *p = lin + (ptrdiff_t)y * stride + (ptrdiff_t)x * cpp;
            uint64_t off;

            if (x < 0 || r->y + y < 0 ||
                !ati_r100_tile_offset(tile, cpp, pitch, x * cpp, r->y + y,
                                      &off) ||
                base + off + cpp > vram_size) {
                continue;
            }
            if (to_vram) {
                memcpy(vram + base + off, p, cpp);
                *lo = MIN(*lo, base + off);
                *hi = MAX(*hi, base + off + cpp);
            } else {
                memcpy(p, vram + base + off, cpp);
            }
        }
    }
}

static void fill(uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        p[i] = g_test_rand_int();
    }
}

static void test_copy(gconstpointer opaque)
{
    unsigned int tile = GPOINTER_TO_UINT(opaque);
    g_autofree uint8_t *vram = g_malloc(VRAM_SIZE);
    g_autofree uint8_t *vram_ref = g_malloc(VRAM_SIZE);

    fill(vram, VRAM_SIZE);
    memcpy(vram_ref, vram, VRAM_SIZE);
    for (int i = 0; i < 1000; i++) {
        unsigned int cpp = 1 << g_test_rand_int_range(0, 3);
        uint32_t pitch = g_test_rand_int_range(1, 9) * 256;
        /* A rectangle may reach past the pitch, into the next lines. */
        int stride = pitch + g_test_rand_int_range(0, 3) * 256;
        int pixels = stride / cpp;
        /* The last bases put part of the rectangle past the memory's end. */
        uint32_t base = g_test_rand_int_range(0, VRAM_SIZE / 1024 + 1) * 1024;
        size_t size = LINES * stride;
        g_autofree uint8_t *lin = g_malloc(size);
        g_autofree uint8_t *lin_ref = g_malloc(size);
        bool to_vram = g_test_rand_bit();
        hwaddr lo = HWADDR_MAX, hi = 0, lo_ref = HWADDR_MAX, hi_ref = 0;
        QemuRect r;

        r.x = g_test_rand_int_range(-8, pixels);
        r.y = g_test_rand_int_range(-8, 80);
        r.width = g_test_rand_int_range(0, pixels - MAX(r.x, 0) + 1);
        r.height = g_test_rand_int_range(0, LINES + 1);
        fill(lin, size);
        memcpy(lin_ref, lin, size);

        ati_r100_tile_copy(vram, VRAM_SIZE, base, tile, cpp, pitch, &r,
                           lin, stride, to_vram, &lo, &hi);
        reference_copy(vram_ref, VRAM_SIZE, base, tile, cpp, pitch, &r,
                       lin_ref, stride, to_vram, &lo_ref, &hi_ref);
        g_assert_cmphex(lo, ==, lo_ref);
        g_assert_cmphex(hi, ==, hi_ref);
        g_assert_cmpmem(lin, size, lin_ref, size);
        g_assert_cmpmem(vram, VRAM_SIZE, vram_ref, VRAM_SIZE);
    }
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_data_func("/ati-r100-tile/copy/linear",
                         GUINT_TO_POINTER(ATI_R100_TILE_LINEAR), test_copy);
    g_test_add_data_func("/ati-r100-tile/copy/macro",
                         GUINT_TO_POINTER(ATI_R100_TILE_MACRO), test_copy);
    g_test_add_data_func("/ati-r100-tile/copy/micro",
                         GUINT_TO_POINTER(ATI_R100_TILE_MICRO), test_copy);
    g_test_add_data_func("/ati-r100-tile/copy/both",
                         GUINT_TO_POINTER(ATI_R100_TILE_BOTH), test_copy);
    return g_test_run();
}
