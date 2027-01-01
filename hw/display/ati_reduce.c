/*
 * QEMU ATI video: rounding and dithering of the 3D engines
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#include "qemu/osdep.h"
#include "ati_reduce.h"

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
