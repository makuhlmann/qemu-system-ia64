/*
 * A DDC master for the qtests of the graphics cards, whose registers give the
 * guest the two lines of the monitor's I2C bus.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef IA64_DDC_H
#define IA64_DDC_H

#include "qemu/bswap.h"

/* Drive the lines low or release them, and return the level of SDA. */
typedef bool IA64DDCLines(void *opaque, bool scl, bool sda);

static inline bool ia64_ddc_bit(IA64DDCLines *lines, void *opaque, bool sda)
{
    bool level;

    lines(opaque, false, sda);
    level = lines(opaque, true, sda);
    lines(opaque, false, sda);
    return level;
}

/* Read the EDID from where the monitor stands, one block. */
static inline void ia64_ddc_read_edid(IA64DDCLines *lines, void *opaque,
                                      uint8_t edid[128])
{
    lines(opaque, false, true);
    lines(opaque, true, true);
    lines(opaque, true, false);                         /* START */
    for (int i = 7; i >= 0; i--) {
        ia64_ddc_bit(lines, opaque, 0xa1 & (1 << i));
    }
    g_assert_false(ia64_ddc_bit(lines, opaque, true));  /* ACK */
    for (int n = 0; n < 128; n++) {
        edid[n] = 0;
        for (int i = 0; i < 8; i++) {
            edid[n] = edid[n] << 1 | ia64_ddc_bit(lines, opaque, true);
        }
        ia64_ddc_bit(lines, opaque, n == 127);
    }
    lines(opaque, false, false);
    lines(opaque, true, false);
    lines(opaque, true, true);                          /* STOP */
}

/* The EDID is one block, and the monitor's input is analog (byte 20 bit 7). */
static inline void ia64_ddc_check_analog(IA64DDCLines *lines, void *opaque)
{
    uint8_t edid[128];
    uint8_t sum = 0;

    ia64_ddc_read_edid(lines, opaque, edid);
    for (int i = 0; i < 128; i++) {
        sum += edid[i];
    }
    g_assert_cmphex(ldq_le_p(edid), ==, 0x00ffffffffffff00ull);
    g_assert_cmpuint(edid[126], ==, 0);
    g_assert_cmpuint(sum, ==, 0);
    g_assert_cmpuint(edid[20] & 0x80, ==, 0);
}

#endif
