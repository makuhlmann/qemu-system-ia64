/*
 * QEMU ATI video: colour space conversion of the scalers
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#ifndef HW_DISPLAY_ATI_YUV_H
#define HW_DISPLAY_ATI_YUV_H

/*
 * CCIR-601 YUV to RGB (RAGE PRO PRG sec 8.4.5), with the inputs first
 * saturated to 16..235 and 16..240.  Without red9300, red stays at 6500 K:
 * "0 = Red@6500 K, GB@9300 K" (RAGE XL RRG, DP_PIX_WIDTH; RAGE 128 RRG,
 * DP_DATATYPE).
 */
static inline uint32_t ati_yuv_to_rgb(int y, int u, int v, bool red9300)
{
    int r, g, b;

    y = MIN(MAX(y, 16), 235);
    u = MIN(MAX(u, 16), 240);
    v = MIN(MAX(v, 16), 240);
    if (red9300) {
        r = 9 * y / 8 + 25 * v / 16 - 218;
    } else {
        r = 9 * y / 8 + 25 * v / 8 - 418;
    }
    g = 9 * y / 8 - 13 * v / 16 - 25 * u / 64 + 136;
    b = 9 * y / 8 + 2 * u - 274;
    r = MIN(MAX(r, 0), 255);
    g = MIN(MAX(g, 0), 255);
    b = MIN(MAX(b, 0), 255);
    return (r << 16) | (g << 8) | b;
}

#endif
