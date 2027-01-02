/*
 * QEMU ATI Mach64 "3D Rage" (DEV_4754) emulation - 2D GUI engine
 *
 * The Mach64 GUI engine is a synchronous MMIO blitter: the guest programs the
 * data-path (DP_*), source (SRC_*), pattern (PAT_*), scissor (SC_*) and colour-
 * compare (CLR_CMP_*) context, then a write to a trajectory register
 * (DST_HEIGHT_WIDTH for rectangles, DST_BRES_LNTH for lines and trapezoids)
 * launches the operation.  Each launch executes immediately against the linear
 * framebuffer, except that a draw with a host source waits for its data.
 *
 * Every pixel takes the logical pixel data path of the RAGE PRO Programmer's
 * Guide, sec 6.2.2: the mono source selects the foreground or the background
 * colour source and mix, then come the mix, the colour compare and the mask.
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#include "qemu/osdep.h"
#include "mach64_int.h"
#include "mach64_regs.h"
#include "qemu/log.h"
#include "ui/console.h"

/* All in bits, so that 1 bpp areas need no case of their own. */
typedef struct {
    int64_t base;
    int64_t pitch;
    int bpp;
} Mach64Surf;

typedef struct {
    Mach64VGAState *s;
    uint8_t *vram;
    int64_t vram_bits;
    Mach64Surf dst;
    Mach64Surf src;         /* the blit source as colour, and as 1 bpp */
    Mach64Surf src_mono;
    bool lsb_first;         /* 1 bpp: DP_BYTE_PIX_ORDER */
    unsigned mono_src;
    unsigned frgd_src;
    unsigned bkgd_src;
    unsigned frgd_mix;
    unsigned bkgd_mix;
    uint32_t frgd_clr;
    uint32_t bkgd_clr;
    uint32_t write_mask;
    uint32_t px_mask;       /* the bits one pixel occupies */
    /* packed 24 bpp: colour byte of the first destination byte, and where */
    bool rot24;
    int rot_x0;
    int rot_p0;
    /* scissor (inclusive) */
    int sc_left, sc_right, sc_top, sc_bottom;
    /* colour-compare */
    unsigned cmp_fn;
    bool cmp_on_src;
    uint32_t cmp_clr;
    uint32_t cmp_msk;
    bool scale;             /* the front-end scaler gives a source */
    bool draw3d;            /* the 3D pipe does */
    Mach64Fes fes;
    /* destination trajectory; a line is w pixels in one row */
    bool line;
    uint32_t dst_cntl;
    int x, y, w, h;
    int xs, ys;             /* the steps along the axes, 1 or -1 */
    /* source trajectory */
    uint32_t src_cntl;
    int sx, sy, sxs;
    int w1, h1, w2, h2, sx2, sy2;
    Mach64Draw3D d3;        /* valid with draw3d */
} Mach64Ctx;

static int64_t surf_addr(const Mach64Surf *f, int x, int y)
{
    return f->base + y * f->pitch + (int64_t)x * f->bpp;
}

/* A pixel left of VRAM offset 0 or past its end does not exist. */
static bool addr_ok(const Mach64Ctx *c, int64_t addr, int bpp)
{
    return addr >= 0 && addr + bpp <= c->vram_bits;
}

static unsigned mono_shift(const Mach64Ctx *c, int64_t addr)
{
    return c->lsb_first ? addr & 7 : 7 - (addr & 7);
}

static uint32_t px_read(const Mach64Ctx *c, int64_t addr, int bpp)
{
    const uint8_t *p = c->vram + (addr >> 3);

    switch (bpp) {
    case 1:
        return (*p >> mono_shift(c, addr)) & 1;
    case 8:
        return p[0];
    case 16:
        return lduw_le_p(p);
    case 24:
        return p[0] | (p[1] << 8) | (p[2] << 16);
    default:
        return ldl_le_p(p);
    }
}

static void px_write(const Mach64Ctx *c, int64_t addr, uint32_t v)
{
    uint8_t *p = c->vram + (addr >> 3);

    switch (c->dst.bpp) {
    case 1:
        *p = deposit32(*p, mono_shift(c, addr), 1, v);
        break;
    case 8:
        p[0] = v;
        break;
    case 16:
        stw_le_p(p, v);
        break;
    case 24:
        p[0] = v;
        p[1] = v >> 8;
        p[2] = v >> 16;
        break;
    default:
        stl_le_p(p, v);
        break;
    }
}

static uint32_t apply_mix(unsigned mix, uint32_t src, uint32_t dst)
{
    switch (mix & 0xf) {
    case MIX_NOT_DST:          return ~dst;
    case MIX_0:                return 0;
    case MIX_1:                return ~0u;
    case MIX_DST:              return dst;
    case MIX_NOT_SRC:          return ~src;
    case MIX_XOR:              return src ^ dst;
    case MIX_XNOR:             return ~(src ^ dst);
    case MIX_SRC:              return src;
    case MIX_NAND:             return ~(src & dst);
    case MIX_NOT_SRC_OR_DST:   return ~src | dst;
    case MIX_SRC_OR_NOT_DST:   return src | ~dst;
    case MIX_OR:               return src | dst;
    case MIX_AND:              return src & dst;
    case MIX_SRC_AND_NOT_DST:  return src & ~dst;
    case MIX_NOT_SRC_AND_DST:  return ~src & dst;
    case MIX_NOR:              return ~(src | dst);
    default:                   return src;   /* arithmetic mixes: treat as SRC */
    }
}

/*
 * Colour compare (RAGE XL RRG CLR_CMP_CNTL MM 0_C2).  The comparison runs on
 * the destination or on the 2D source as CLR_CMP_SRC selects, and "if the
 * result of the comparison is false, the color source data is written to the
 * destination; otherwise destination data is written" -- a true result keeps
 * the pixel.  A source-keyed transparent blit is thus 2D source with the
 * EQUAL function, as WXPSP1 drivers/video/ms/ati/disp/ddraw64.c:447 programs
 * it, and a destination-keyed one is destination with NOT EQUAL (:454).  It
 * "is not supported in 1 bpp mode" (sec 5.2.5).
 */
static bool cmp_keeps_dst(const Mach64Ctx *c, uint32_t src, uint32_t dst)
{
    uint32_t v = c->cmp_on_src ? src : dst;
    uint32_t m = c->cmp_msk & c->px_mask;

    if (c->dst.bpp == 1) {
        return false;
    }
    switch (c->cmp_fn) {
    case CLR_CMP_FN_TRUE:
        return true;
    case CLR_CMP_FN_NOT_EQUAL:
        return (v & m) != (c->cmp_clr & m);
    case CLR_CMP_FN_EQUAL:
        return (v & m) == (c->cmp_clr & m);
    default:
        return false;   /* FALSE and the reserved codes: always write */
    }
}

/*
 * Packed 24 bpp is an 8 bpp draw with DST_24_ROT_EN set: the engine hands each
 * destination byte one component of DP_FRGD_CLR, DP_BKGD_CLR and
 * DP_WRITE_MASK, and treats three bytes as one pixel of the fixed 8x8 mono
 * pattern (RAGE PRO PRG sec 6.4.1).  DST_24_ROT is the starting byte's dword
 * number mod 6, which pins the component of that byte: bytes run
 * component 0, 1, 2 from each pixel's first byte, so byte b holds component
 * b mod 3 and b mod 24 = 4 * DST_24_ROT + (b & 3).
 */
static int rot_phase(const Mach64Ctx *c, int x)
{
    return ((c->rot_p0 + (x - c->rot_x0)) % 3 + 3) % 3;
}

static uint32_t rot_clr(const Mach64Ctx *c, uint32_t clr, int x)
{
    return c->rot24 ? (clr >> (8 * rot_phase(c, x))) & 0xff : clr;
}

/* The pixel a destination byte belongs to, for the pattern. */
static int rot_pixel(const Mach64Ctx *c, int x)
{
    int first = x - rot_phase(c, x);

    return c->rot24 ? (first >= 0 ? first / 3 : (first - 2) / 3) : x;
}

/*
 * Coordinates are two's complement: DST_X, SRC_X and the left/right scissors
 * are signed 14-bit numbers, DST_Y, SRC_Y and the top/bottom scissors signed
 * 15-bit ones (RAGE XL RRG MM 0_41, 0_42, 0_61, 0_62, 0_A8-0_AC).  Windows
 * draws a window dragged past the left or top edge of the screen at negative
 * coordinates and lets the scissors clip it.
 */
static int yx_x(uint32_t yx)
{
    return sextract32(yx, 16, 14);
}

static int yx_y(uint32_t yx)
{
    return sextract32(yx, 0, 15);
}

static void set_dst_yx(Mach64VGAState *s, int x, int y)
{
    s->regs[DST_Y_X] = ((uint32_t)(x & 0x3fff) << 16) | (y & 0x7fff);
    s->regs[DST_X] = x & 0x3fff;
    s->regs[DST_Y] = y & 0x7fff;
}

static bool in_scissor(const Mach64Ctx *c, int x, int y)
{
    return x >= c->sc_left && x <= c->sc_right &&
           y >= c->sc_top && y <= c->sc_bottom;
}

static bool ctx_load(Mach64VGAState *s, Mach64Ctx *c, bool line)
{
    uint32_t dst = s->regs[DST_OFF_PITCH], src = s->regs[SRC_OFF_PITCH];
    uint32_t hw = s->regs[DST_HEIGHT_WIDTH];

    memset(c, 0, offsetof(Mach64Ctx, d3));
    c->s = s;
    c->vram = s->vga.vram_ptr;
    c->vram_bits = (int64_t)s->vga.vram_size * 8;
    c->dst.bpp = mach64_dst_bpp(s);
    if (c->dst.bpp == 0) {
        return false;
    }
    c->dst.base = (int64_t)(dst & CRTC_OFFSET_MASK) * 64;
    c->dst.pitch = (int64_t)(dst >> CRTC_PITCH_SHIFT) * 8 * c->dst.bpp;
    c->src.bpp = c->dst.bpp;
    c->src.base = (int64_t)(src & CRTC_OFFSET_MASK) * 64;
    c->src.pitch = (int64_t)(src >> CRTC_PITCH_SHIFT) * 8 * c->src.bpp;
    c->src_mono.bpp = 1;
    c->src_mono.base = c->src.base;
    c->src_mono.pitch = (int64_t)(src >> CRTC_PITCH_SHIFT) * 8;
    c->lsb_first = s->regs[DP_PIX_WIDTH] & DP_BYTE_PIX_ORDER;
    c->px_mask = MAKE_64BIT_MASK(0, c->dst.bpp);

    c->line = line;
    c->dst_cntl = s->regs[DST_CNTL];
    c->x = yx_x(s->regs[DST_Y_X]);
    c->y = yx_y(s->regs[DST_Y_X]);
    c->w = line ? extract32(hw, 16, 15) : extract32(hw, 16, 14);
    c->h = line ? 1 : extract32(hw, 0, 15);
    /*
     * DST_X_DIR and DST_Y_DIR "determine the trajectory quadrant that the
     * destination area and the source area will take" (RAGE XL RRG,
     * DST_CNTL): DST_Y_X is where the draw starts, and the rectangle extends
     * from it the way the trajectory runs -- leftwards and upwards when the
     * bits are clear, which is how the tiling side effect subtracts the width
     * there.  It is not a walk order inside a fixed rectangle.
     */
    c->xs = c->dst_cntl & DST_X_DIR ? 1 : -1;
    c->ys = c->dst_cntl & DST_Y_DIR ? 1 : -1;

    c->rot24 = c->dst.bpp == 8 && (c->dst_cntl & DST_24_ROT_EN);
    if (c->rot24) {
        int rot = (c->dst_cntl & DST_24_ROT) >> DST_24_ROT_SHIFT;

        c->rot_x0 = c->x;
        c->rot_p0 = (4 * rot + (c->rot_x0 & 3)) % 3;
    }

    c->src_cntl = s->regs[SRC_CNTL];
    c->sx = yx_x(s->regs[SRC_Y_X]);
    c->sy = yx_y(s->regs[SRC_Y_X]);
    c->sxs = !line ? c->xs : c->src_cntl & SRC_LINE_X_DIR ? 1 : -1;
    c->w1 = extract32(s->regs[SRC_HEIGHT1_WIDTH1], 16, 14);
    c->h1 = extract32(s->regs[SRC_HEIGHT1_WIDTH1], 0, 15);
    c->w2 = extract32(s->regs[SRC_HEIGHT2_WIDTH2], 16, 14);
    c->h2 = extract32(s->regs[SRC_HEIGHT2_WIDTH2], 0, 15);
    c->sx2 = yx_x(s->regs[SRC_Y_X_START]);
    c->sy2 = yx_y(s->regs[SRC_Y_X_START]);

    c->mono_src = (s->regs[DP_SRC] & DP_MONO_SRC) >> DP_MONO_SRC_SHIFT;
    c->frgd_src = (s->regs[DP_SRC] & DP_FRGD_SRC) >> DP_FRGD_SRC_SHIFT;
    c->bkgd_src = s->regs[DP_SRC] & DP_BKGD_SRC;
    c->frgd_mix = (s->regs[DP_MIX] & DP_FRGD_MIX) >> DP_FRGD_MIX_SHIFT;
    c->bkgd_mix = s->regs[DP_MIX] & DP_BKGD_MIX;
    c->frgd_clr = s->regs[DP_FRGD_CLR];
    c->bkgd_clr = s->regs[DP_BKGD_CLR];
    c->write_mask = s->regs[DP_WRITE_MASK];

    c->sc_left = sextract32(s->regs[SC_LEFT], 0, 14);
    c->sc_right = sextract32(s->regs[SC_RIGHT], 0, 14);
    c->sc_top = sextract32(s->regs[SC_TOP], 0, 15);
    c->sc_bottom = sextract32(s->regs[SC_BOTTOM], 0, 15);

    c->cmp_fn = s->regs[CLR_CMP_CNTL] & CLR_CMP_FN;
    c->cmp_on_src = ((s->regs[CLR_CMP_CNTL] & CLR_CMP_SRC) >> 24) !=
                    CLR_CMP_SRC_DST;
    c->cmp_clr = s->regs[CLR_CMP_CLR];
    c->cmp_msk = s->regs[CLR_CMP_MSK];
    if (c->frgd_src == SRC_SCALER || c->bkgd_src == SRC_SCALER) {
        unsigned fcn = extract32(s->regs[SCALE_3D_CNTL], 6, 2);

        if (fcn == FES_FCN_TEXTURE || fcn == FES_FCN_SHADE) {
            c->draw3d = mach64_3d_init(s, &c->d3);
            if (c->draw3d && c->d3.z_from_2d) {
                c->src.bpp = 16;        /* a surface of depths */
                c->src.pitch = (int64_t)(src >> CRTC_PITCH_SHIFT) * 8 * 16;
            }
        } else {
            c->scale = mach64_fes_init(s, &c->fes);
        }
        if ((s->regs[CLR_CMP_CNTL] & CLR_CMP_SRC) >> 24 ==
            CLR_CMP_SRC_SCALER) {
            c->cmp_fn = CLR_CMP_FN_FALSE;
        }
    }
    return true;
}

/* The same for a draw whose size is in DST_HEIGHT_WIDTH. */
static bool ctx_init(Mach64VGAState *s, Mach64Ctx *c, bool line)
{
    if (!ctx_load(s, c, line) || c->w <= 0 || c->h <= 0) {
        return false;
    }
    if (c->draw3d) {
        mach64_3d_start(&c->d3, c->x, c->y, c->xs, c->ys);
    }
    return true;
}

/* ---- sources ---- */

/*
 * Row y of the pattern is byte y of PAT_REG0:PAT_REG1, and DST_X 0 takes its
 * bit 7 unless DP_BYTE_PIX_ORDER reverses the order (RAGE XL RRG Tables 5-2
 * and 5-3).
 */
static bool pat_mono_bit(const Mach64VGAState *s, int x, int y)
{
    uint64_t pat = (uint64_t)s->regs[PAT_REG0] |
                   ((uint64_t)s->regs[PAT_REG1] << 32);
    int bit = (s->regs[DP_PIX_WIDTH] & DP_BYTE_PIX_ORDER) ? (x & 7)
                                                         : 7 - (x & 7);

    return (pat >> ((y & 7) * 8 + bit)) & 1;
}

/* The fixed colour patterns, 8 bpp only (RAGE XL RRG Tables 5-4 and 5-5). */
static uint32_t pat_color(const Mach64VGAState *s, int x, int y)
{
    if (s->regs[PAT_CNTL] & PAT_CLR_4x2_EN) {
        return extract32(s->regs[y & 1 ? PAT_REG1 : PAT_REG0],
                         (x & 3) * 8, 8);
    }
    return extract32(s->regs[x & 4 ? PAT_REG1 : PAT_REG0], (x & 3) * 8, 8);
}

/*
 * The source position of the n-th pixel along one axis.  A general pattern
 * source (SRC_PATT_EN) restarts at SRC_X after SRC_WIDTH1 pixels and at SRC_Y
 * after SRC_HEIGHT1 lines; with SRC_PATT_ROT_EN only the first run is
 * SRC_WIDTH1 / SRC_HEIGHT1 long, after which it restarts at SRC_X_START /
 * SRC_Y_START every SRC_WIDTH2 / SRC_HEIGHT2 (RAGE PRO PRG sec 6.2.3.5-6,
 * source trajectories 3 and 4).  That is a brush: WXPSP1
 * drivers/video/ms/ati/disp/bltm64.c:492-506 sets SRC_X = brush phase,
 * SRC_WIDTH1 = 8 - phase, SRC_X_START = 0 and SRC_WIDTH2 = 8.
 */
static int src_pos(uint32_t cntl, int start, int n, int dir, int len1,
                   int start2, int len2)
{
    if (len1 <= 0) {
        return start + n * dir;
    }
    if (!(cntl & SRC_PATT_ROT_EN) || len2 <= 0) {
        return start + (n % len1) * dir;
    }
    return n < len1 ? start + n * dir : start2 + ((n - len1) % len2) * dir;
}

/*
 * The blit source of pixel n in row r of the destination.  The strictly linear
 * source runs through memory from SRC_OFFSET; with SRC_BYTE_ALIGN each row of
 * a 1 bpp one starts at a byte.  The one without a pattern bit, "unbounded Y",
 * goes to its next line when SRC_WIDTH1 pixels are consumed (RAGE PRO PRG sec
 * 6.2.3.3, 6.2.3.4, 6.2.3.7); an SRC_WIDTH1 of 0 "is an invalid condition",
 * and follows the destination here.  For a line the source stays in its row.
 */
static int64_t src_addr(const Mach64Ctx *c, const Mach64Surf *f, int n, int r)
{
    if (c->src_cntl & SRC_LINEAR_EN) {
        int64_t row = c->w;

        if (f->bpp == 1 && (c->src_cntl & SRC_BYTE_ALIGN)) {
            row = ROUND_UP(row, 8);
        }
        return f->base + (r * row + n) * f->bpp;
    }
    if (c->src_cntl & SRC_PATT_EN) {
        return surf_addr(f, src_pos(c->src_cntl, c->sx, n, c->sxs, c->w1,
                                    c->sx2, c->w2),
                         src_pos(c->src_cntl, c->sy, r, c->ys, c->h1,
                                 c->sy2, c->h2));
    }
    if (c->w1 > 0 && (c->line || c->w1 != c->w)) {
        int64_t i = (int64_t)r * c->w + n;

        n = i % c->w1;
        r = c->line ? 0 : i / c->w1;
    }
    return surf_addr(f, c->sx + n * c->sxs, c->sy + r * c->ys);
}

/*
 * SRC_8x8x8_BRUSH: the linear source is a destination-aligned 8x8 pattern of
 * 8 bpp pixels, held for the next draw with SRC_8x8x8_BRUSH_LOADED (RAGE XL
 * RRG SRC_CNTL, sec 5.2.2).
 */
static bool src_is_brush(const Mach64Ctx *c)
{
    return (c->src_cntl & SRC_8X8X8_BRUSH) && (c->src_cntl & SRC_LINEAR_EN);
}

static void brush_load(Mach64Ctx *c)
{
    if (src_is_brush(c) && !(c->src_cntl & SRC_8X8X8_BRUSH_LOADED) &&
        addr_ok(c, c->src.base, sizeof(c->s->brush) * 8)) {
        memcpy(c->s->brush, c->vram + c->src.base / 8, sizeof(c->s->brush));
    }
}

/* ---- the pixel data path ---- */

/* host is the next pixel of the host data, if the draw takes any. */
static void draw_px(Mach64Ctx *c, int x, int y, int n, int r, uint32_t host)
{
    Mach64VGAState *s = c->s;
    int64_t addr, from;
    uint32_t src, dst, wm, bit = 1;
    unsigned mix, from_src;
    bool shaded;

    if (!in_scissor(c, x, y)) {
        return;
    }
    addr = surf_addr(&c->dst, x, y);
    if (!addr_ok(c, addr, c->dst.bpp)) {
        return;
    }
    switch (c->mono_src) {
    case DP_MONO_SRC_PATTERN:
        bit = pat_mono_bit(s, rot_pixel(c, x), y);
        break;
    case DP_MONO_SRC_HOST:
        bit = host;
        break;
    case DP_MONO_SRC_BLIT:
        from = src_addr(c, &c->src_mono, n, r);
        if (!addr_ok(c, from, 1)) {
            return;
        }
        bit = px_read(c, from, 1);
        break;
    }
    mix = bit ? c->frgd_mix : c->bkgd_mix;
    dst = px_read(c, addr, c->dst.bpp);
    from_src = bit ? c->frgd_src : c->bkgd_src;
    shaded = from_src == SRC_SCALER && c->draw3d;
    switch (from_src) {
    case SRC_BKGD:
        src = rot_clr(c, c->bkgd_clr, x);
        break;
    case SRC_FRGD:
        src = rot_clr(c, c->frgd_clr, x);
        break;
    case SRC_HOST:
        src = host;
        break;
    case SRC_BLIT:
        if (src_is_brush(c)) {
            src = s->brush[(y & 7) * 8 + (x & 7)];
            break;
        }
        from = src_addr(c, &c->src, n, r);
        if (!addr_ok(c, from, c->src.bpp)) {
            return;
        }
        src = px_read(c, from, c->src.bpp);
        break;
    case SRC_PATTERN:
        src = pat_color(s, x, y);
        break;
    case SRC_SCALER:
        if (shaded) {
            uint32_t src_2d = 0;

            if (c->d3.z_from_2d) {
                from = src_addr(c, &c->src, n, r);
                if (!addr_ok(c, from, c->src.bpp)) {
                    return;
                }
                src_2d = px_read(c, from, c->src.bpp);
            }
            if (!mach64_3d_pixel(&c->d3, x, y, dst, host, src_2d, &src)) {
                return;
            }
        } else if (!c->scale ||
                   !mach64_fes_pixel(s, &c->fes, n, r, dst, &src)) {
            return;
        }
        break;
    default:
        return;
    }

    if (cmp_keeps_dst(c, src, dst)) {
        return;
    }
    if (shaded) {
        mach64_3d_written(&c->d3);
    }
    wm = rot_clr(c, c->write_mask, x);
    px_write(c, addr, (apply_mix(mix, src, dst) & wm) | (dst & ~wm));
}

/* The pixels between two corners, whichever way the draw went. */
static void draw_dirty(const Mach64Ctx *c, int x0, int y0, int x1, int y1)
{
    int64_t start = surf_addr(&c->dst, MIN(x0, x1), MIN(y0, y1));
    int64_t end = surf_addr(&c->dst, MAX(x0, x1) + 1, MAX(y0, y1));

    start = MAX(start, 0);
    end = MIN(DIV_ROUND_UP(end, 8), c->vram_bits / 8);
    if (start / 8 < end) {
        memory_region_set_dirty(&c->s->vga.vram, start / 8, end - start / 8);
    }
}

static bool wants_host(const Mach64Ctx *c)
{
    /* DP_BKGD_SRC does not matter while the mono source is always 1. */
    return c->frgd_src == SRC_HOST || c->mono_src == DP_MONO_SRC_HOST ||
           (c->draw3d && c->d3.from_host) ||
           (c->bkgd_src == SRC_HOST && c->mono_src != DP_MONO_SRC_ALLONES);
}

/* ---- rectangles ---- */

/*
 * DST_X_TILE and DST_Y_TILE "determine the side effect of the DST_X and DST_Y
 * registers after the draw operation is completed": DST_X becomes
 * DST_X+DST_WIDTH for a left-to-right draw (DST_X-DST_WIDTH for right to
 * left), DST_Y likewise with DST_HEIGHT (RAGE XL RRG DST_CNTL MM 0_4C).  A
 * driver that tiles a strip issues the next rectangle without writing DST_Y_X.
 */
static void tile_advance(Mach64VGAState *s)
{
    uint32_t cntl = s->regs[DST_CNTL];
    uint32_t yx = s->regs[DST_Y_X];
    int x = yx_x(yx), y = yx_y(yx);
    int w = (s->regs[DST_HEIGHT_WIDTH] >> 16) & 0x3fff;
    int h = s->regs[DST_HEIGHT_WIDTH] & 0x7fff;

    if (cntl & DST_X_TILE) {
        x += (cntl & DST_X_DIR) ? w : -w;
    }
    if (cntl & DST_Y_TILE) {
        y += (cntl & DST_Y_DIR) ? h : -h;
    }
    set_dst_yx(s, x, y);
}

static void rect_end(Mach64Ctx *c)
{
    if (c->scale) {
        mach64_fes_done(c->s, &c->fes, c->h);
    } else if (c->draw3d) {
        mach64_3d_done(&c->d3);
    }
    draw_dirty(c, c->x, c->y, c->x + (c->w - 1) * c->xs,
               c->y + (c->h - 1) * c->ys);
    tile_advance(c->s);
}

/* The fill that needs neither the destination nor a choice between sources. */
static bool rect_is_solid(const Mach64Ctx *c)
{
    return c->mono_src == DP_MONO_SRC_ALLONES && c->frgd_src <= SRC_FRGD &&
           (c->frgd_mix & 0xf) == MIX_SRC && c->dst.bpp != 1 && !c->rot24 &&
           (c->write_mask & c->px_mask) == c->px_mask &&
           c->cmp_fn != CLR_CMP_FN_TRUE &&
           c->cmp_fn != CLR_CMP_FN_EQUAL &&
           c->cmp_fn != CLR_CMP_FN_NOT_EQUAL;
}

/*
 * With DST_POLYGON_EN the blit source is an implicit 1 bpp picture of the
 * polygon's edges.  A flag, "reset at the beginning of each destination line",
 * toggles at each edge pixel and lets the pixels between two edges through.
 * "Both left and right edges of the polygon are inclusive", the right one
 * unless DST_POLYGON_RTEDGE_DIS is set (RAGE PRO PRG sec 6.2.3.8).
 */
static void draw_rect(Mach64Ctx *c)
{
    bool polygon = c->dst_cntl & DST_POLYGON_EN;
    bool solid = !polygon && rect_is_solid(c);
    uint32_t color = c->frgd_src == SRC_FRGD ? c->frgd_clr : c->bkgd_clr;
    int left = c->xs > 0 ? c->x : c->x - c->w + 1;
    int right = MIN(left + c->w - 1, c->sc_right);
    int n0 = 0, n1 = c->w;

    left = MAX(left, c->sc_left);
    if (!polygon) {
        n0 = MAX(c->xs > 0 ? left - c->x : c->x - right, 0);
        n1 = n0 + right - left + 1;
    }
    for (int r = 0; r < c->h; r++) {
        int y = c->y + r * c->ys;
        bool inside = false;

        if (y < c->sc_top || y > c->sc_bottom || left > right) {
            continue;
        }
        if (solid && addr_ok(c, surf_addr(&c->dst, left, y), c->dst.bpp) &&
            addr_ok(c, surf_addr(&c->dst, right, y), c->dst.bpp)) {
            for (int x = left; x <= right; x++) {
                px_write(c, surf_addr(&c->dst, x, y), color);
            }
            continue;
        }
        for (int n = n0; n < n1; n++) {
            if (polygon) {
                int64_t from = src_addr(c, &c->src_mono, n, r);
                bool edge = addr_ok(c, from, 1) && px_read(c, from, 1);

                inside ^= edge;
                if (!inside && (!edge ||
                                (c->dst_cntl & DST_POLYGON_RTEDGE_DIS))) {
                    continue;
                }
            }
            draw_px(c, c->x + n * c->xs, y, n, r, 0);
        }
    }
    rect_end(c);
}

void mach64_2d_dst_trigger(Mach64VGAState *s)
{
    Mach64Ctx c;

    if (mach64_bm_gui(s)) {
        return;
    }
    s->host_data.active = false;
    /*
     * COLOR_REG_WRITE_EN makes the launch a "color register blit for SGRAM"
     * (RAGE XL RRG SRC_CNTL MM 0_6D): it loads the colour a following block
     * write fill uses and puts no pixel in memory.  Drivers aim it at 0,0 with
     * a 1x1 rectangle (WXPSP1 drivers/video/ms/ati/disp/bltm64-2.c:145).
     */
    if (s->regs[SRC_CNTL] & SRC_COLOR_REG_WRITE_EN) {
        return;
    }
    if (!ctx_init(s, &c, false)) {
        return;
    }
    brush_load(&c);
    if (wants_host(&c)) {
        memset(&s->host_data, 0, sizeof(s->host_data));
        s->host_data.active = true;
        s->host_data.mono = c.mono_src == DP_MONO_SRC_HOST;
        return;
    }
    draw_rect(&c);
}

/* ---- Bresenham lines ---- */

#define BRES(v)                 sextract32(v, 0, 18)

/*
 * Whether an error term of 0 counts as positive.  BRES_SIGN_AUTO overrides the
 * sign bit: "zero error term is positive for X Major lines whose Y_DIR is 0 or
 * for Y Major Lines whose X_DIR is 0" (RAGE XL RRG DST_CNTL).
 */
static bool bres_diagonal(const Mach64Ctx *c, int err, uint32_t sign,
                          bool minor_dir)
{
    if (err == 0) {
        return c->dst_cntl & BRES_SIGN_AUTO ? !minor_dir
                                            : !(c->dst_cntl & sign);
    }
    return err > 0;
}

/*
 * Draw the pixel a line is at, and go to the next one.  DST_BRES_LNTH counts
 * the pixels of the line with its last one, which DST_LAST_PEL draws; DST_X and
 * DST_Y "rest on the last pixel of the line" either way (RAGE XL RRG
 * DST_BRES_LNTH, RAGE PRO PRG sec 6.2.4).
 *
 * An outline for a polygon fill (DST_POLYGON_EN) gets one pixel per scan line,
 * a horizontal line none, and what is left of the left scissor goes onto it.
 * The pixel is the one from which the line leaves its row: thus a line drawn
 * without its last pixel has none in its last row, X major or not, and a
 * horizontal one has none at all.
 */
static void line_pixel(Mach64Ctx *c, Mach64HostData *t, uint32_t host)
{
    bool y_major = c->dst_cntl & DST_Y_MAJOR;
    bool diagonal = bres_diagonal(c, t->err, DST_BRES_SIGN,
                                  y_major ? c->xs > 0 : c->ys > 0);
    bool last = t->x + 1 >= c->w;
    bool draw = !last || (c->dst_cntl & DST_LAST_PEL);
    int x = t->line_x;

    if (c->dst_cntl & DST_POLYGON_EN) {
        draw = draw && (last ? t->line_y != c->y : y_major || diagonal);
        x = MAX(x, c->sc_left);
    }
    if (draw) {
        draw_px(c, x, t->line_y, t->x, 0, host);
    }
    if (last) {
        return;
    }
    t->err = BRES(t->err + BRES(c->s->regs[diagonal ? DST_BRES_DEC
                                                    : DST_BRES_INC]));
    if (!y_major || diagonal) {
        t->line_x += c->xs;
    }
    if (y_major || diagonal) {
        t->line_y += c->ys;
    }
}

static void line_end(Mach64Ctx *c, const Mach64HostData *t)
{
    Mach64VGAState *s = c->s;

    if (c->draw3d) {
        mach64_3d_done(&c->d3);
    }
    draw_dirty(c, MAX(c->x, c->dst_cntl & DST_POLYGON_EN ? c->sc_left : c->x),
               c->y, t->line_x, t->line_y);
    set_dst_yx(s, t->line_x, t->line_y);
    s->regs[DST_BRES_ERR] = t->err;
}

void mach64_2d_line_trigger(Mach64VGAState *s)
{
    Mach64HostData t = { .line = true };
    Mach64Ctx c;

    s->host_data.active = false;
    if (!ctx_init(s, &c, true)) {
        return;
    }
    brush_load(&c);
    t.line_x = c.x;
    t.line_y = c.y;
    t.err = BRES(s->regs[DST_BRES_ERR]);
    if (wants_host(&c)) {
        t.active = true;
        t.mono = c.mono_src == DP_MONO_SRC_HOST;
        s->host_data = t;
        return;
    }
    for (t.x = 0; t.x < c.w; t.x++) {
        line_pixel(&c, &t, 0);
    }
    line_end(&c, &t);
}

/* ---- trapezoids ---- */

/*
 * DST_BRES_LNTH lines between the leading edge from DST_X and the trailing one
 * from TRAIL_X.  An edge moves by the documented rule of the error term: "if
 * the error term is negative, an axial step is taken", here down its line,
 * "otherwise, a diagonal step".  SUB_PIX_ON gives the coordinates two bits of
 * sub-pixel position; a pixel belongs to the area when its centre does, "to
 * include pixels on the top/left".  The registers keep where the edges end:
 * from there goes on a launch that does not load TRAIL_X (RAGE XL RRG,
 * DST_BRES_ERR, DST_BRES_LNTH, DST_CNTL).
 */
void mach64_2d_trapezoid(Mach64VGAState *s)
{
    uint32_t hw = s->regs[DST_HEIGHT_WIDTH];
    int scale, lead, trail, lead_err, trail_err, y, y_end;
    bool right;
    Mach64Ctx c;

    s->host_data.active = false;
    if (!ctx_init(s, &c, true)) {
        return;
    }
    if (wants_host(&c)) {
        qemu_log_mask(LOG_UNIMP, "mach64: trapezoid from host data\n");
        return;
    }
    brush_load(&c);
    c.line = false;
    c.sxs = c.xs = c.dst_cntl & TRAP_FILL_DIR ? 1 : -1;
    scale = c.dst_cntl & SUB_PIX_ON ? 1 : 4;
    lead = c.x * scale;
    trail = sextract32(hw, 0, 15) * scale;
    lead_err = BRES(s->regs[DST_BRES_ERR]);
    trail_err = BRES(s->regs[TRAIL_BRES_ERR]);
    y_end = c.y + c.w * c.ys;
    y = (c.y * scale + 1) >> 2;
    if (c.draw3d) {
        mach64_3d_start(&c.d3, (lead + 1) >> 2, y,
                        c.dst_cntl & DST_X_DIR ? 1 : -1, c.ys);
    }
    c.h = abs(((y_end * scale + 1) >> 2) - y);
    for (int r = 0; r < c.h; r++, y += c.ys) {
        int x0 = (MIN(lead, trail) + 1) >> 2, x1 = (MAX(lead, trail) + 1) >> 2;

        c.w = x1 - x0;
        right = c.dst_cntl & TRAP_FILL_DIR;
        if (right == (trail >= lead)) {
            int xa = MAX(x0, c.sc_left), xb = MIN(x1 - 1, c.sc_right);

            for (int x = xa; x <= xb; x++) {
                draw_px(&c, x, y, right ? x - x0 : x1 - 1 - x, r, 0);
            }
            if (xa <= xb) {
                draw_dirty(&c, xa, y, xb, y);
            }
        }

        right = c.dst_cntl & DST_X_DIR;
        if (bres_diagonal(&c, lead_err, DST_BRES_SIGN, right)) {
            lead += right ? 4 : -4;
            lead_err = BRES(lead_err + BRES(s->regs[DST_BRES_DEC]));
        } else {
            lead_err = BRES(lead_err + BRES(s->regs[DST_BRES_INC]));
        }
        right = c.dst_cntl & TRAIL_X_DIR;
        if (bres_diagonal(&c, trail_err, TRAIL_BRES_SIGN, right)) {
            trail += right ? 4 : -4;
            trail_err = BRES(trail_err + BRES(s->regs[TRAIL_BRES_DEC]));
        } else {
            trail_err = BRES(trail_err + BRES(s->regs[TRAIL_BRES_INC]));
        }
    }
    if (c.draw3d) {
        mach64_3d_done(&c.d3);
    }
    set_dst_yx(s, lead / scale, y_end);
    s->regs[DST_HEIGHT_WIDTH] = deposit32(hw, 0, 15, trail / scale);
    s->regs[DST_BRES_ERR] = lead_err;
    s->regs[TRAIL_BRES_ERR] = trail_err;
}

/* ---- triangles of the setup engine ---- */

static int64_t floor_div(int64_t a, int64_t b)
{
    return a >= 0 ? a / b : -((b - 1 - a) / b);
}

/*
 * The pixels whose centre is inside of the three vertices, in quarter pixels.
 * A centre on a top or a left edge belongs to the triangle, as it does for a
 * trapezoid, and triangles with a common edge draw each pixel once.
 */
void mach64_2d_triangle(Mach64VGAState *s)
{
    int x[3], y[3], first, last;
    int64_t area;
    Mach64Ctx c;

    s->host_data.active = false;
    if (!ctx_load(s, &c, false)) {
        return;
    }
    if (wants_host(&c)) {
        qemu_log_mask(LOG_UNIMP, "mach64: triangle from host data\n");
        return;
    }
    brush_load(&c);
    for (int i = 0; i < 3; i++) {
        mach64_3d_vertex(s, i, &x[i], &y[i]);
    }
    area = (int64_t)(x[1] - x[0]) * (y[2] - y[0]) -
           (int64_t)(x[2] - x[0]) * (y[1] - y[0]);
    if (!area) {
        return;
    }
    if (c.draw3d) {
        mach64_3d_triangle(&c.d3, area);
    }
    first = MAX((MIN(MIN(y[0], y[1]), y[2]) + 1) >> 2, c.sc_top);
    last = MIN((MAX(MAX(y[0], y[1]), y[2]) - 2) >> 2, c.sc_bottom);
    for (int py = first; py <= last; py++) {
        int64_t left = c.sc_left, right = c.sc_right;

        for (int i = 0; i < 3; i++) {
            int a = area > 0 ? i : (i + 1) % 3;
            int b = area > 0 ? (i + 1) % 3 : i;
            int64_t dx = x[b] - x[a], up = y[a] - y[b], at;

            /* At 4 * px + 2 the edge has the value at + 4 * up * px. */
            at = dx * (4 * py + 2 - y[a]) + up * (2 - x[a]);
            if (up < 0 || (!up && dx < 0)) {
                at--;
            }
            if (up > 0) {
                left = MAX(left, -floor_div(at, 4 * up));
            } else if (up < 0) {
                right = MIN(right, floor_div(at, -4 * up));
            } else if (at < 0) {
                right = left - 1;
            }
        }
        if (left > right) {
            continue;
        }
        for (int px = left; px <= right; px++) {
            draw_px(&c, px, py, px - left, py - first, 0);
        }
        draw_dirty(&c, left, py, right, py);
    }
    if (c.draw3d) {
        mach64_3d_done(&c.d3);
    }
}

/* ---- host-data (CPU-to-screen) stream ---- */

/*
 * Monochrome host pixels are consumed a byte at a time -- byte 0 first for a
 * left-to-right trajectory, byte 3 first for a right-to-left one -- and from
 * the most significant bit down inside each byte, unless DP_BYTE_PIX_ORDER
 * reverses that (RAGE PRO PRG sec 6.2.2.3, RAGE XL RRG DP_PIX_WIDTH MM 0_B4).
 */
static bool host_mono_bit(uint32_t data, unsigned n, bool lsb_first, bool l2r)
{
    unsigned byte = l2r ? n / 8 : 3 - n / 8;
    unsigned bit = n % 8;

    if (l2r != lsb_first) {
        bit = 7 - bit;
    }
    return (data >> (byte * 8 + bit)) & 1;
}

/* Feed one host pixel to the draw; true when that ends a row. */
static bool host_pixel(Mach64Ctx *c, Mach64HostData *t, uint32_t v)
{
    if (t->line) {
        line_pixel(c, t, v);
    } else {
        draw_px(c, c->x + (int)t->x * c->xs, c->y + (int)t->y * c->ys,
                t->x, t->y, v);
    }
    if (++t->x < c->w) {
        return false;
    }
    t->x = 0;
    t->y++;
    return true;
}

void mach64_2d_host_data(Mach64VGAState *s, uint32_t data)
{
    Mach64HostData *t = &s->host_data;
    Mach64Ctx c;
    bool l2r;

    if (!t->active || !ctx_init(s, &c, t->line)) {
        return;
    }
    if (s->regs[HOST_CNTL] & HOST_BIG_ENDIAN_EN) {
        switch ((s->regs[DP_PIX_WIDTH] & DP_HOST_PIX_WIDTH) >>
                DP_HOST_PIX_WIDTH_SHIFT) {
        case PIX_WIDTH_15BPP:
        case PIX_WIDTH_16BPP:
        case FES_VYUY422:
        case FES_YVYU422:
        case FES_RGB4444:
            data = bswap32(rol32(data, 16));
            break;
        case PIX_WIDTH_32BPP:
        case FES_AYUV444:
            data = bswap32(data);
            break;
        }
    }
    /* "Consumption for line draws is the same as for left-to-right". */
    l2r = t->line || c.xs > 0;
    if (t->mono || c.dst.bpp == 1) {
        /*
         * HOST_BYTE_ALIGN: "when the destination trajectory advances in the Y
         * direction, pixels are consumed from the host data port until the
         * nearest byte boundary is reached" (RAGE XL RRG HOST_CNTL MM 0_90).
         * Windows sends a glyph wider than a byte this way, each row padded.
         */
        bool byte_align = !t->line && (s->regs[HOST_CNTL] & HOST_BYTE_ALIGN);
        /*
         * DP_HOST_TRIPLE_EN "enable[s] triplication of monochrome host data"
         * (RAGE XL RRG DP_PIX_WIDTH MM 0_B4): each bit covers the three bytes
         * of a packed 24 bpp pixel, which is how the ATI driver sends text.
         */
        int reps = (s->regs[DP_PIX_WIDTH] & DP_HOST_TRIPLE_EN) ? 3 : 1;

        for (unsigned n = 0; n < 32 && t->y < c.h; n++) {
            bool bit = host_mono_bit(data, n, c.lsb_first, l2r);

            for (int r = 0; r < reps && t->y < c.h; r++) {
                if (host_pixel(&c, t, bit) && byte_align) {
                    n |= 7;
                    break;
                }
            }
        }
    } else if (c.draw3d && c.d3.from_host) {
        /* "only a single pixel at a time" (RAGE XL RRG HOST_DATA) */
        host_pixel(&c, t, data);
    } else {
        /* Right to left takes the most significant pixel first. */
        int count = 32 / c.dst.bpp;

        for (int n = 0; n < count && t->y < c.h; n++) {
            int i = l2r ? n : count - 1 - n;

            host_pixel(&c, t, extract32(data, i * c.dst.bpp, c.dst.bpp));
        }
    }
    if (c.draw3d) {
        mach64_3d_done(&c.d3);
    }

    if (t->y >= c.h) {
        t->active = false;
        if (t->line) {
            line_end(&c, t);
        } else {
            rect_end(&c);
        }
    }
}
