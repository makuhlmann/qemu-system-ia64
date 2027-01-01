/*
 * QEMU ATI Rage 128 and Radeon video overlay (the OV0 back-end scaler)
 *
 * The scaler reads a video buffer from VRAM, scales it to the overlay window
 * and converts it to RGB; the keyer mixes it into the graphics stream on its
 * way to the DAC, below the hardware cursor.  The references are the RAGE 128
 * Register Reference Supplement - Multimedia ("RRS" below) and the RAGE 128
 * SDK (SDK-G04000) chapter 7.  The RV100 has the same scaler; what differs
 * (key ranges, colour matrix, base address) follows radeon_reg.h and the
 * overlay code that xf86-video-ati had up to version 6.14.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "migration/vmstate.h"
#include "ui/console.h"
#include "ati_int.h"
#include "ati_regs.h"
#include "ati_yuv.h"

#define REG(o, name)    ((o)->regs[((name) - OV0_Y_X_START) >> 2])
#define LIVE(o, name)   ((o)->live[((name) - OV0_Y_X_START) >> 2])

/* Positions and increments of the accumulators are in 1/4096 of a pixel. */
#define OVL_ONE         4096

#define OVL_MAX_PIXELS  2048

typedef struct OvlSource {
    unsigned format;
    bool yuv;
    unsigned chroma_shift;      /* log2 of the vertical subsampling */
    uint32_t base[3];
    uint32_t pitch[3];
} OvlSource;

/* One filtered source line: Y, U and V, or R, G and B. */
typedef struct OvlLine {
    int16_t c[3][OVL_MAX_PIXELS];
} OvlLine;

/* Report once what the model does not do: this is reached on every line. */
static void ovl_unimp(ATIOverlayState *o, unsigned bit, const char *what)
{
    if (!(o->unimp_seen & BIT(bit))) {
        o->unimp_seen |= BIT(bit);
        qemu_log_mask(LOG_UNIMP, "ati-vga: overlay: %s\n", what);
    }
}

static bool ovl_reg_exists(ATIVGAState *s, unsigned reg)
{
    switch (reg) {
    case OV0_Y_X_START ... OV0_EXCLUSIVE_VERT:
    case OV0_REG_LOAD_CNTL:
    case OV0_SCALE_CNTL ... OV0_P23_BLANK_LINES_AT_TOP:
    case OV0_VID_BUF0_BASE_ADRS ... OV0_VID_BUF5_BASE_ADRS:
    case OV0_VID_BUF_PITCH0_VALUE ... OV0_VID_BUF_PITCH1_VALUE:
    case OV0_AUTO_FLIP_CNTL ... OV0_DEINTERLACE_PATTERN:
    case OV0_H_INC ... OV0_P23_H_ACCUM_INIT:
    case OV0_P1_X_START_END ... OV0_P3_X_START_END:
    case OV0_FILTER_CNTL:
    case OV0_FOUR_TAP_COEF_0 ... OV0_FOUR_TAP_COEF_4:
    case OV0_COLOUR_CNTL ... OV0_TEST:
        return true;
    case OV0_BASE_ADDR:
    case OV0_FLAG_CNTL:
    case OV0_LIN_TRANS_A ... OV0_LIN_TRANS_F:
    case OV0_GAMMA_000_00F ... OV0_GAMMA_3C0_3FF:
        return !ati_is_rage128(s);
    default:
        return false;
    }
}

static uint32_t *ovl_reg(ATIOverlayState *o, unsigned reg)
{
    if (reg >= OV0_LIN_TRANS_A) {
        return &o->colour[(reg - OV0_LIN_TRANS_A) >> 2];
    }
    return &o->regs[(reg - OV0_Y_X_START) >> 2];
}

bool ati_ovl_active(ATIVGAState *s)
{
    uint32_t sc = REG(&s->ovl, OV0_SCALE_CNTL);

    return s->mode == EXT_MODE &&
           (sc & (OV0_OVERLAY_EN | OV0_SOFT_RESET)) == OV0_OVERLAY_EN &&
           (ati_is_rage128(s) || !(sc & OV0_CRTC_SEL));
}

/*
 * A change of SOFT_EOF_TOGGLE submits the buffer SOFT_BUF_NUM: it becomes the
 * most recent of the three fields the deinterlacer knows, and the pattern
 * advances (RRS, OV0_AUTO_FLIP_CNTRL).  The capture ports never submit one.
 */
static void ovl_submit(ATIOverlayState *o, uint32_t flip)
{
    unsigned len = REG(o, OV0_DEINTERLACE_PATTERN) >> 28;

    if ((flip & OV0_VID_PORT_SELECT) != OV0_VID_PORT_SOFTWARE) {
        return;
    }
    o->field[2] = o->field[1];
    o->field[1] = o->field[0];
    o->field[0] = flip & (OV0_SOFT_BUF_NUM | OV0_SOFT_BUF_ODD);
    o->pattern = o->pattern >= MIN(len, 9) ? 0 : o->pattern + 1;
}

static void ovl_latch(ATIVGAState *s)
{
    ATIOverlayState *o = &s->ovl;
    uint32_t flip = REG(o, OV0_AUTO_FLIP_CNTL);

    if ((flip ^ LIVE(o, OV0_AUTO_FLIP_CNTL)) & OV0_SOFT_EOF_TOGGLE) {
        ovl_submit(o, flip);
    }
    memcpy(o->live, o->regs, sizeof(o->live));
}

/*
 * The scaler takes the double-buffered registers at the start of the vertical
 * blank unless OV0_LOCK is set (SDK 7.6.11).  This runs before each access and
 * each display update, for the blanks since the last time.
 */
static void ovl_sync(ATIVGAState *s)
{
    ATIOverlayState *o = &s->ovl;
    uint64_t vblank = ati_crtc_vblank_count(s);

    if (vblank == o->vblank) {
        return;
    }
    o->vblank = vblank;
    if (REG(o, OV0_REG_LOAD_CNTL) & OV0_LOCK) {
        o->vblank_in_lock = true;
    } else {
        o->flip_pending = false;
        ovl_latch(s);
    }
}

uint32_t ati_ovl_read(ATIVGAState *s, unsigned reg)
{
    ATIOverlayState *o = &s->ovl;
    uint32_t val;

    if (!ovl_reg_exists(s, reg)) {
        return 0;
    }
    ovl_sync(s);
    val = *ovl_reg(o, reg);
    switch (reg) {
    case OV0_REG_LOAD_CNTL:
        /*
         * The drivers wait here for the lock without a time limit.  It takes
         * effect at once.
         */
        if (val & OV0_LOCK) {
            val |= OV0_LOCK_READBACK;
        }
        /*
         * Clear from the release of the lock until the new settings take
         * effect (SDK 7.5.1); xf86-video-ati waits for it before each image.
         */
        if (!ati_is_rage128(s) && !o->flip_pending) {
            val |= OV0_FLIP_READBACK;
        }
        break;
    case OV0_DEINTERLACE_PATTERN:
        val = deposit32(val, 24, 4, o->pattern);
        break;
    }
    return val;
}

void ati_ovl_write(ATIVGAState *s, unsigned reg, uint32_t val)
{
    ATIOverlayState *o = &s->ovl;
    uint32_t old;

    if (!ovl_reg_exists(s, reg)) {
        return;
    }
    ovl_sync(s);
    o->touched = true;
    old = *ovl_reg(o, reg);
    switch (reg) {
    case OV0_REG_LOAD_CNTL:
        /* VBLANK_DURING_LOCK changes only when the lock goes away. */
        val &= ~(OV0_FLIP_READBACK | OV0_LOCK_READBACK |
                 OV0_VBLANK_DURING_LOCK);
        val |= old & OV0_VBLANK_DURING_LOCK;
        if ((old & ~val) & OV0_LOCK) {
            val = deposit32(val, 1, 1, o->vblank_in_lock);
            o->flip_pending = true;
        } else if ((val & ~old) & OV0_LOCK) {
            o->vblank_in_lock = false;
        }
        break;
    case OV0_SCALE_CNTL:
        if (!ati_is_rage128(s) && (val & OV0_GAMMA_SEL)) {
            ovl_unimp(o, 3, "gamma curve");
        }
        break;
    }
    *ovl_reg(o, reg) = val;
    if (!(REG(o, OV0_SCALE_CNTL) & OV0_DOUBLE_BUFFER_REGS)) {
        ovl_latch(s);
    }
    if (reg == OV0_SCALE_CNTL) {
        ati_update_shadow(s);
    }
}

void ati_ovl_reset(ATIVGAState *s)
{
    ATIOverlayState *o = &s->ovl;

    memset(o, 0, sizeof(*o));
    REG(o, OV0_SCALE_CNTL) = OV0_SOFT_RESET | 0xff0000;
    REG(o, OV0_P1_V_ACCUM_INIT) = 1;
    REG(o, OV0_P23_V_ACCUM_INIT) = 1;
    REG(o, OV0_P1_BLANK_LINES_AT_TOP) = 0xfff;
    REG(o, OV0_P23_BLANK_LINES_AT_TOP) = 0x7ff;
    REG(o, OV0_P1_H_ACCUM_INIT) = 2u << 28;
    REG(o, OV0_P23_H_ACCUM_INIT) = 2u << 28;
    REG(o, OV0_TEST) = 0x10;
    memcpy(o->live, o->regs, sizeof(o->live));
    if (!ati_is_rage128(s)) {
        /* ITU-R BT.601, as the driver loads it; reset values are not known. */
        static const uint32_t bt601[] = {
            0x12a20000, 0x198a190e, 0x12a2f9da,
            0xf2fe0442, 0x12a22046, 0x0000175f,
        };

        memcpy(o->colour, bt601, sizeof(bt601));
    }
    o->drawn_y0 = -1;
}

/*
 * The window, whose end is inclusive, in display coordinates.  ATI's driver
 * for the RV100 writes them as they are; X.Org's adds 8 to the columns on
 * every Radeon before the R200.  No register tells the two apart, and ATI's
 * driver is taken as right.
 */
static void ovl_window(ATIVGAState *s, int *x0, int *y0, int *x1, int *y1)
{
    uint32_t start = LIVE(&s->ovl, OV0_Y_X_START);
    uint32_t end = LIVE(&s->ovl, OV0_Y_X_END);

    *x0 = start & 0x7ff;
    *y0 = (start >> 16) & 0x7ff;
    *x1 = end & 0x7ff;
    *y1 = (end >> 16) & 0x7ff;
}

/*
 * The video changes without a write to the graphics lines below it, so the
 * lines of the window are redrawn on every update, and those a moved window
 * left once.
 */
void ati_ovl_invalidate(ATIVGAState *s)
{
    ATIOverlayState *o = &s->ovl;
    int x0, y0 = -1, x1, y1 = -1;

    ovl_sync(s);
    if (ati_ovl_active(s)) {
        ovl_window(s, &x0, &y0, &x1, &y1);
        if (y1 < y0) {
            y0 = y1 = -1;
        }
    }
    if (o->drawn_y0 >= 0 && (y0 != o->drawn_y0 || y1 != o->drawn_y1)) {
        vga_invalidate_scanlines(&s->vga, o->drawn_y0, o->drawn_y1 + 1);
    }
    if (y0 >= 0) {
        vga_invalidate_scanlines(&s->vga, y0, y1 + 1);
    }
    o->drawn_y0 = y0;
    o->drawn_y1 = y1;
}

/*
 * The field to show, and whether the scaler moves it down by half a line.
 * Weaving two different buffers is not modelled: the most recent of the two
 * stands for both.
 */
static unsigned ovl_field(ATIOverlayState *o, bool *shift_down)
{
    unsigned mode = (REG(o, OV0_DEINTERLACE_PATTERN) >> (o->pattern * 2)) & 3;
    unsigned field = o->field[mode & 1];

    if (mode & 2) {
        *shift_down = REG(o, OV0_AUTO_FLIP_CNTL) &
                      (field & OV0_SOFT_BUF_ODD ? OV0_SHIFT_ODD_DOWN :
                                                  OV0_SHIFT_EVEN_DOWN);
    } else {
        *shift_down = false;
        if (field != o->field[(mode & 1) + 1]) {
            ovl_unimp(o, 0, "two woven buffers");
        }
    }
    return field;
}

static bool ovl_source(ATIVGAState *s, OvlSource *src, unsigned field)
{
    ATIOverlayState *o = &s->ovl;
    unsigned buf = field & OV0_SOFT_BUF_NUM;
    unsigned planes = 1;

    src->format = (REG(o, OV0_SCALE_CNTL) & OV0_SURFACE_FORMAT) >> 8;
    src->yuv = true;
    src->chroma_shift = 0;
    switch (src->format) {
    case OV0_FORMAT_15BPP:
    case OV0_FORMAT_16BPP:
    case OV0_FORMAT_32BPP:
        src->yuv = false;
        break;
    case OV0_FORMAT_VYUY422:
    case OV0_FORMAT_YVYU422:
        break;
    case OV0_FORMAT_YUV9:
        planes = 3;
        src->chroma_shift = 2;
        break;
    case OV0_FORMAT_YUV12:
        planes = 3;
        src->chroma_shift = 1;
        break;
    default:
        ovl_unimp(o, 1, "unknown source format");
        return false;
    }
    buf = planes == 3 ? (buf >= 3 ? 3 : 0) : MIN(buf, 5);
    for (unsigned i = 0; i < planes; i++) {
        uint32_t adrs = o->regs[((OV0_VID_BUF0_BASE_ADRS -
                                  OV0_Y_X_START) >> 2) + buf + i];
        uint32_t pitch = adrs & OV0_VID_BUF_PITCH_SEL ?
                         REG(o, OV0_VID_BUF_PITCH1_VALUE) :
                         REG(o, OV0_VID_BUF_PITCH0_VALUE);

        if (adrs & OV0_VID_BUF_TILED_ADRS) {
            ovl_unimp(o, 2, "tiled source");
        }
        src->base[i] = adrs & 0x03fffff0;
        if (!ati_is_rage128(s)) {
            src->base[i] = ati_mc_vram_offset(s, REG(o, OV0_BASE_ADDR) +
                                                 src->base[i]);
            if (src->base[i] == UINT32_MAX) {
                return false;
            }
        }
        src->pitch[i] = pitch & 0x03fffff0;
    }
    return true;
}

static int ovl_expand(uint32_t v, int bits, bool repeat)
{
    v <<= 8 - bits;
    return repeat ? v | v >> bits : v;
}

/*
 * Read samples first ... first + n - 1 of plane @c of a source line, @step
 * apart.
 */
static void ovl_read_line(ATIVGAState *s, const OvlSource *src, int c,
                          int line, int first, int last, int step,
                          int16_t *out)
{
    ATIOverlayState *o = &s->ovl;
    bool repeat = !ati_is_rage128(s) ||
                  (REG(o, OV0_SCALE_CNTL) & OV0_PIX_EXPAND);
    int plane = src->chroma_shift ? c : 0;
    int sign = c && (REG(o, OV0_SCALE_CNTL) & OV0_SIGNED_UV) ? 0x80 : 0;
    unsigned bytes, add = 0;
    uint64_t base = src->base[plane] + (uint64_t)line * src->pitch[plane];

    switch (src->format) {
    case OV0_FORMAT_15BPP:
    case OV0_FORMAT_16BPP:
        bytes = 2;
        break;
    case OV0_FORMAT_32BPP:
        bytes = 4;
        add = 2 - c;
        break;
    case OV0_FORMAT_VYUY422:    /* bytes Y0 U Y1 V */
        bytes = c ? 4 : 2;
        add = c ? c * 2 - 1 : 0;
        break;
    case OV0_FORMAT_YVYU422:    /* bytes U Y0 V Y1 */
        bytes = c ? 4 : 2;
        add = c ? (c - 1) * 2 : 1;
        break;
    default:
        bytes = 1;
        break;
    }
    for (int i = first; i <= last; i++) {
        uint64_t addr = base + (uint64_t)i * step * bytes;
        uint32_t v;

        if (addr + bytes > s->vga.vram_size) {
            out[i] = 0;
            continue;
        }
        if (src->format == OV0_FORMAT_15BPP) {
            v = lduw_le_p(s->vga.vram_ptr + addr);
            out[i] = ovl_expand((v >> (10 - c * 5)) & 31, 5, repeat);
        } else if (src->format == OV0_FORMAT_16BPP) {
            v = lduw_le_p(s->vga.vram_ptr + addr);
            out[i] = c == 1 ? ovl_expand((v >> 5) & 63, 6, repeat) :
                              ovl_expand((v >> (c ? 0 : 11)) & 31, 5, repeat);
        } else {
            out[i] = s->vga.vram_ptr[addr + add] ^ sign;
        }
    }
}

/*
 * The coefficients of a position between the second and the third of the four
 * taps, in 1/32.  The registers hold five of the eight phases, the others
 * are their mirror images (SDK 7.6.9).  The hard-coded set is not documented
 * beyond "suitable for upscaling": linear here.
 */
static void ovl_taps(ATIOverlayState *o, bool fixed, unsigned frac, int *tap)
{
    unsigned phase = frac / (OVL_ONE / 8);
    bool mirror = phase > 4;
    uint32_t r;

    if (fixed) {
        tap[0] = tap[3] = 0;
        tap[2] = frac / (OVL_ONE / 32);
        tap[1] = 32 - tap[2];
        return;
    }
    r = o->regs[((OV0_FOUR_TAP_COEF_0 - OV0_Y_X_START) >> 2) +
                (mirror ? 8 - phase : phase)];
    tap[mirror ? 3 : 0] = sextract32(r, 0, 4);
    tap[mirror ? 2 : 1] = sextract32(r, 8, 7);
    tap[mirror ? 1 : 2] = sextract32(r, 16, 7);
    tap[mirror ? 0 : 3] = sextract32(r, 24, 4);
}

static int ovl_clamp(int v)
{
    return MIN(MAX(v, 0), 255);
}

/* What the scaler sees outside the source: black. */
static int ovl_black(const OvlSource *src, int c)
{
    return !src->yuv ? 0 : c ? 128 : 16;
}

/*
 * Filter the samples first ... last of component @c vertically for the
 * display line @y of the window.
 */
static void ovl_vertical(ATIVGAState *s, const OvlSource *src, int c, int y,
                         bool shift_down, int first, int last, int step,
                         bool four_tap, int16_t *out)
{
    ATIOverlayState *o = &s->ovl;
    bool uv_plane = c && src->chroma_shift;
    uint32_t accum = uv_plane ? LIVE(o, OV0_P23_V_ACCUM_INIT) & 0x01ff8000 :
                                LIVE(o, OV0_P1_V_ACCUM_INIT) & 0x03ff8000;
    uint32_t lines = uv_plane ? LIVE(o, OV0_P23_BLANK_LINES_AT_TOP) :
                                LIVE(o, OV0_P1_BLANK_LINES_AT_TOP);
    int blank = (uv_plane ? sextract32(lines, 0, 11) :
                            sextract32(lines, 0, 12)) + 1;
    int active = extract32(lines, 16, uv_plane ? 11 : 12) + 1;
    int64_t inc = (LIVE(o, OV0_V_INC) >> 8) & 0x3ffff;
    int tap[4] = { 0 }, acc[OVL_MAX_PIXELS];
    int64_t pos;
    int line;

    /*
     * The integer part of the initial value counts the lines already in the
     * filter when the first display line is made (RRS, OV0_P1_V_ACCUM_INIT):
     * with two in the two-tap filter, or three in the four-tap one, the
     * position is the first line of the source.
     */
    pos = (int64_t)(accum >> 8) - (four_tap ? 3 : 2) * OVL_ONE;
    pos += (inc * y) >> (uv_plane ? src->chroma_shift : 0);
    if (shift_down) {
        pos -= OVL_ONE / 2;
    }
    line = pos >> 12;
    if (REG(o, OV0_SCALE_CNTL) & OV0_VERT_PICK_NEAREST) {
        tap[1] = 32;
    } else {
        ovl_taps(o, !four_tap || (REG(o, OV0_FILTER_CNTL) &
                                  (c ? OV0_HC_COEF_ON_VERT_UV :
                                       OV0_HC_COEF_ON_VERT_Y)),
                 pos & (OVL_ONE - 1), tap);
    }
    line -= blank;

    memset(acc, 0, sizeof(acc));
    for (int t = 0; t < 4; t++) {
        int l = line + t - 1;

        if (!tap[t]) {
            continue;
        }
        if (l < 0 || l >= active) {
            for (int i = first; i <= last; i++) {
                acc[i] += tap[t] * ovl_black(src, c);
            }
            continue;
        }
        ovl_read_line(s, src, c, l, first, last, step, out);
        for (int i = first; i <= last; i++) {
            acc[i] += tap[t] * out[i];
        }
    }
    for (int i = first; i <= last; i++) {
        out[i] = ovl_clamp(acc[i] >> 5);
    }
}

/* One horizontal accumulator with the samples it runs over. */
typedef struct OvlHorizontal {
    int first, last;            /* the samples of the source, after STEP_BY */
    int64_t pos;                /* of the first display pixel */
    int inc;
    bool fixed;
} OvlHorizontal;

static void ovl_horizontal(ATIVGAState *s, const OvlSource *src, bool uv,
                           OvlHorizontal *h, int *step, bool *four_tap)
{
    ATIOverlayState *o = &s->ovl;
    int ecp = (s->regs.pll_regs[VCLK_ECP_CNTL] >> 8) & 3;
    uint32_t range = uv ? LIVE(o, OV0_P2_X_START_END) :
                          LIVE(o, OV0_P1_X_START_END);
    uint32_t init = uv ? LIVE(o, OV0_P23_H_ACCUM_INIT) & 0x7fffffff :
                         LIVE(o, OV0_P1_H_ACCUM_INIT);
    unsigned by = (LIVE(o, OV0_STEP_BY) >> (uv ? 8 : 0)) & 7;
    int start = (range >> 16) & 0xf;
    int end = range & (uv ? 0x3ff : 0x7ff);
    int group, full;

    *four_tap = by == 0 && src->format != OV0_FORMAT_15BPP &&
                src->format != OV0_FORMAT_16BPP;
    *step = by > 1 ? 1 << (by - 1) : 1;
    full = (LIVE(o, OV0_H_INC) >> (uv ? 16 : 0)) & 0x3fff;

    /*
     * The preshift counts from the group of pixels, which the vertical filter
     * makes in one clock, that holds the start pixel: the driver adds the
     * start pixel modulo the group to it (SDK 7.6.6, P1GroupSize).
     */
    group = uv || *four_tap ? 2 : 4;
    h->first = start / *step;
    h->last = MIN(end / *step, OVL_MAX_PIXELS - 1);
    h->pos = (int64_t)(h->first / group * group) * OVL_ONE +
             ((init >> 28) * OVL_ONE | ((init >> 8) & 0xf80)) - 3 * OVL_ONE;
    /*
     * The accumulator steps once per scaler clock (ECP).  With ECP below
     * VCLK the driver multiplies the increment by the ratio.
     */
    h->inc = full >> ecp;
    h->pos -= (full - h->inc) / 2;
    h->fixed = REG(o, OV0_FILTER_CNTL) & (uv ? OV0_HC_COEF_ON_HORZ_UV :
                                               OV0_HC_COEF_ON_HORZ_Y);
}

static int ovl_sample(ATIVGAState *s, const OvlSource *src,
                      const OvlHorizontal *h, int c, const int16_t *line,
                      int x)
{
    int64_t pos = h->pos + (int64_t)h->inc * x;
    int64_t i = pos >> 12;
    int tap[4], v = 0;

    if (REG(&s->ovl, OV0_SCALE_CNTL) & OV0_HORZ_PICK_NEAREST) {
        return i < h->first || i > h->last ? ovl_black(src, c) : line[i];
    }
    ovl_taps(&s->ovl, h->fixed, pos & (OVL_ONE - 1), tap);
    for (int t = 0; t < 4; t++) {
        int64_t k = i + t - 1;

        if (tap[t]) {
            v += tap[t] * (k < h->first || k > h->last ? ovl_black(src, c) :
                                                         line[k]);
        }
    }
    return ovl_clamp(v >> 5);
}

/*
 * The Radeon's matrix: three rows of a luma, Cb and Cr factor in S3.12 (the
 * RV100 uses their upper 12 bits) and an offset in S11.1, on 10-bit values.
 */
static uint32_t ovl_matrix(ATIOverlayState *o, int y, int u, int v)
{
    uint32_t rgb = 0;

    for (int i = 0; i < 3; i++) {
        uint32_t a = o->colour[i * 2], b = o->colour[i * 2 + 1];
        int64_t c = (int64_t)(sextract32(a, 20, 12) * y +
                              sextract32(a, 4, 12) * u +
                              sextract32(b, 20, 12) * v) * 4;

        /* S3.8 on 10 bits, and the offset of half units. */
        c = c * 2 + (int64_t)sextract32(b, 0, 13) * 256;
        rgb = rgb << 8 | ovl_clamp(c >> 11);
    }
    return rgb;
}

static uint32_t ovl_rgb(ATIVGAState *s, const OvlSource *src, const int *c)
{
    ATIOverlayState *o = &s->ovl;
    uint32_t cc;
    int y, u, v;

    if (!src->yuv) {
        return c[0] << 16 | c[1] << 8 | c[2];
    }
    if (!ati_is_rage128(s)) {
        return ovl_matrix(o, c[0], c[1], c[2]);
    }
    if (REG(o, OV0_TEST) & OV0_SCALE_Y2R_DIS) {
        return c[0] << 16 | c[1] << 8 | c[2];
    }
    /* Brightness acts on Y, the saturations (1.4) on U and V. */
    cc = REG(o, OV0_COLOUR_CNTL);
    y = ovl_clamp(c[0] + sextract32(cc, 0, 7));
    u = ovl_clamp((c[1] - 128) * (int)((cc >> 8) & 31) / 16 + 128);
    v = ovl_clamp((c[2] - 128) * (int)((cc >> 16) & 31) / 16 + 128);
    return ati_yuv_to_rgb(y, u, v, REG(o, OV0_SCALE_CNTL) & OV0_Y2R_TEMP);
}

static bool ovl_in_range(uint32_t pix, uint32_t low, uint32_t high)
{
    for (int i = 0; i < 32; i += 8) {
        uint8_t v = pix >> i;

        if (v < (uint8_t)(low >> i) || v > (uint8_t)(high >> i)) {
            return false;
        }
    }
    return true;
}

/*
 * The Rage 128 compares a masked value, the Radeon each component with a
 * range; the function codes differ as well.
 */
static bool ovl_key(ATIVGAState *s, unsigned fn, uint32_t pix, uint32_t a,
                    uint32_t b)
{
    if (ati_is_rage128(s)) {
        switch (fn & 7) {
        case 1:
            return true;
        case 4:
            return (pix & b) != (a & b);
        case 5:
            return (pix & b) == (a & b);
        default:
            return false;
        }
    }
    switch (fn & 3) {
    case 0:
        return false;
    case 1:
        return true;
    default:
        return ovl_in_range(pix, a, b) == ((fn & 3) == 2);
    }
}

/*
 * The graphics pixel in the keyer's form: the Rage 128's as it is in the
 * frame buffer, the Radeon's with the low bits of its components zero and an
 * 8-bit one in each of them (xf86-video-ati RADEONSetColorKey).
 */
static uint32_t ovl_graphics(ATIVGAState *s, int x, int y, uint32_t drawn)
{
    uint32_t depth = s->regs.crtc_gen_cntl & CRTC_PIX_WIDTH_MASK;
    uint32_t cpp, addr;
    bool r128 = ati_is_rage128(s);

    if (!r128) {
        switch (depth) {
        case CRTC_PIX_WIDTH_15BPP:
            return drawn & 0xf8f8f8;
        case CRTC_PIX_WIDTH_16BPP:
            return drawn & 0xf8fcf8;
        case CRTC_PIX_WIDTH_24BPP:
        case CRTC_PIX_WIDTH_32BPP:
            return drawn & 0xffffff;
        }
    }
    cpp = depth == CRTC_PIX_WIDTH_32BPP ? 4 :
          depth == CRTC_PIX_WIDTH_24BPP ? 3 :
          depth == CRTC_PIX_WIDTH_8BPP ? 1 : 2;
    if (s->regs.crtc_gen_cntl & CRTC2_DBL_SCAN_EN) {
        y /= 2;
    }
    addr = (s->regs.crtc_offset & 0x07ffffff) +
           (y * (s->regs.crtc_pitch & 0x7ff) * 8 + x) * cpp;
    if (addr + cpp > s->vga.vram_size) {
        return 0;
    }
    switch (cpp) {
    case 1:
        return s->vga.vram_ptr[addr] * (r128 ? 1 : 0x010101);
    case 2:
        return lduw_le_p(s->vga.vram_ptr + addr);
    case 3:
        return lduw_le_p(s->vga.vram_ptr + addr) |
               s->vga.vram_ptr[addr + 2] << 16;
    default:
        return ldl_le_p(s->vga.vram_ptr + addr);
    }
}

/* Mix the overlay into one displayed line of host xRGB8888 pixels. */
void ati_ovl_draw_line(ATIVGAState *s, uint8_t *d, int scr_y)
{
    ATIOverlayState *o = &s->ovl;
    uint32_t *dp = (uint32_t *)d;
    uint32_t key = REG(o, OV0_KEY_CNTL);
    uint32_t excl = REG(o, OV0_EXCLUSIVE_HORZ);
    uint32_t excl_y = REG(o, OV0_EXCLUSIVE_VERT);
    int width = surface_width(qemu_console_surface(s->vga.con));
    int x0, y0, x1, y1;
    bool shift_down, exclusive;
    uint32_t vmask;
    g_autofree OvlLine *line = NULL;
    OvlHorizontal h[2];
    OvlSource src;

    if (!ati_ovl_active(s)) {
        return;
    }
    ovl_window(s, &x0, &y0, &x1, &y1);
    if (scr_y < y0 || scr_y > y1 || x1 < x0) {
        return;
    }
    if (!ovl_source(s, &src, ovl_field(o, &shift_down))) {
        return;
    }

    line = g_new(OvlLine, 1);
    for (int c = 0; c < 3; c++) {
        bool uv = c && src.yuv, four_tap;
        int step;

        ovl_horizontal(s, &src, uv, &h[uv], &step, &four_tap);
        ovl_vertical(s, &src, c, scr_y - y0, shift_down, h[uv].first,
                     h[uv].last, step, four_tap, line->c[c]);
    }
    if (REG(o, OV0_TEST) & OV0_SWAP_UV) {
        int a = src.yuv ? 1 : 0;

        for (int i = 0; i < OVL_MAX_PIXELS; i++) {
            int16_t v = line->c[a][i];

            line->c[a][i] = line->c[2][i];
            line->c[2][i] = v;
        }
    }

    exclusive = (excl & OV0_EXCLUSIVE_EN) && scr_y >= (excl_y & 0x7ff) &&
                scr_y <= ((excl_y >> 16) & 0x7ff);
    vmask = REG(o, OV0_VIDEO_KEY_MSK);
    if (ati_is_rage128(s)) {
        vmask = (vmask & 0xff) * 0x010101;
    }
    for (int x = MAX(x0, 0); x <= MIN(x1, width - 1); x++) {
        int c[3];
        uint32_t video;
        bool show;

        for (int i = 0; i < 3; i++) {
            c[i] = ovl_sample(s, &src, &h[i && src.yuv], i, line->c[i],
                              x - x0);
        }
        video = ovl_rgb(s, &src, c);
        if (exclusive && x >= (excl & 0xff) * 8 &&
            x < ((excl >> 8) & 0xff) * 8) {
            show = true;
        } else {
            bool g = ovl_key(s, key >> 4, ovl_graphics(s, x, scr_y, dp[x]),
                             REG(o, OV0_GRAPHICS_KEY_CLR),
                             REG(o, OV0_GRAPHICS_KEY_MSK));
            bool v = ovl_key(s, key, video, REG(o, OV0_VIDEO_KEY_CLR), vmask);

            show = key & OV0_CMP_MIX_AND ? g && v : g || v;
        }
        if (show) {
            dp[x] = video;
        }
    }
}

static bool ati_ovl_needed(void *opaque)
{
    ATIVGAState *s = opaque;

    return s->ovl.touched;
}

static int ati_ovl_post_load(void *opaque, int version_id)
{
    ATIVGAState *s = opaque;

    if (s->ovl.pattern > 9) {
        return -EINVAL;
    }
    s->ovl.touched = true;
    s->ovl.drawn_y0 = -1;
    return 0;
}

const VMStateDescription vmstate_ati_overlay = {
    .name = "ati-vga/overlay",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ati_ovl_needed,
    .post_load = ati_ovl_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(ovl.regs, ATIVGAState, ATI_OVL_REGS),
        VMSTATE_UINT32_ARRAY(ovl.live, ATIVGAState, ATI_OVL_REGS),
        VMSTATE_UINT32_ARRAY(ovl.colour, ATIVGAState, ATI_OVL_COLOUR_REGS),
        VMSTATE_UINT64(ovl.vblank, ATIVGAState),
        VMSTATE_BOOL(ovl.vblank_in_lock, ATIVGAState),
        VMSTATE_BOOL(ovl.flip_pending, ATIVGAState),
        VMSTATE_UINT8_ARRAY(ovl.field, ATIVGAState, 3),
        VMSTATE_UINT8(ovl.pattern, ATIVGAState),
        VMSTATE_END_OF_LIST()
    },
};
