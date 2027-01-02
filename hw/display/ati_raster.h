/*
 * The raster of ATI's display controllers as a function of the virtual time
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ATI_RASTER_H
#define ATI_RASTER_H

#include "qemu/timer.h"

/* The frame of a display controller without usable settings. */
#define ATI_RASTER_DEFAULT_NS   (NANOSECONDS_PER_SECOND / 60)

typedef struct ATIRaster {
    int64_t frame_ns;
    int64_t base;       /* where frame 0 would start at the present rate */
} ATIRaster;

static inline void ati_raster_init(ATIRaster *r)
{
    r->frame_ns = ATI_RASTER_DEFAULT_NS;
    r->base = 0;
}

/* For a state that was loaded. */
static inline bool ati_raster_valid(const ATIRaster *r, int64_t now)
{
    return r->frame_ns >= SCALE_MS && r->frame_ns <= NANOSECONDS_PER_SECOND &&
           r->base <= now && r->base > INT64_MIN / 2;
}

/*
 * How often the start of @line has passed at time @t; *@next is the time of
 * the next one.  @line 0 counts the frames.
 */
static inline int64_t ati_raster_passes(const ATIRaster *r, int64_t t,
                                        uint32_t line, uint32_t lines,
                                        int64_t *next)
{
    int64_t start = DIV_ROUND_UP(line * r->frame_ns, lines);
    int64_t count = (t - r->base - start + r->frame_ns) / r->frame_ns;

    if (next) {
        *next = r->base + start + count * r->frame_ns;
    }
    return count;
}

static inline uint32_t ati_raster_line(const ATIRaster *r, int64_t t,
                                       uint32_t lines)
{
    return (t - r->base) % r->frame_ns * lines / r->frame_ns;
}

/*
 * The length of a frame.  A pixel clock of 0 is an unknown one; a length that
 * no monitor shows comes from registers that are written one by one.
 */
static inline int64_t ati_raster_frame_ns(uint32_t pixel_clock,
                                          uint32_t h_total, uint32_t v_total)
{
    int64_t ns = pixel_clock ? (int64_t)h_total * v_total *
                               NANOSECONDS_PER_SECOND / pixel_clock : 0;

    return ns >= SCALE_MS && ns <= NANOSECONDS_PER_SECOND ?
           ns : ATI_RASTER_DEFAULT_NS;
}

/*
 * Change the rate at time @t; the position and 32 bits of the frame count
 * stay, so that the count times the longest frame is in range.
 */
static inline void ati_raster_set_rate(ATIRaster *r, int64_t t, int64_t ns)
{
    int64_t frames = (t - r->base) / r->frame_ns & UINT32_MAX;
    int64_t pos = (t - r->base) % r->frame_ns;

    r->base = t - frames * ns - muldiv64(pos, ns, r->frame_ns);
    r->frame_ns = ns;
}

#endif
