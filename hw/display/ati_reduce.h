/*
 * QEMU ATI video: rounding and dithering of the 3D engines
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#ifndef HW_DISPLAY_ATI_REDUCE_H
#define HW_DISPLAY_ATI_REDUCE_H

/* How a colour gets to the fewer bits of a pixel. */
typedef enum ATIReduceMode {
    ATI_REDUCE_TRUNCATE,
    ATI_REDUCE_ROUND,
    ATI_REDUCE_TABLE,
    ATI_REDUCE_ERROR,
} ATIReduceMode;

typedef struct ATIReduce {
    ATIReduceMode mode;
    bool line_init;
    int line;
    uint8_t error[3];
} ATIReduce;

void ati_reduce_init(ATIReduce *red, bool round, bool dither, bool table,
                     bool init, bool blend);
uint32_t ati_reduce(ATIReduce *red, unsigned int format, uint32_t argb,
                    int x, int y);

#endif
