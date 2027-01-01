/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QTest cases for the drawing engine of the ATI RAGE 128, the display adapter
 * of the 460gx machine.  The expected pictures follow the RAGE 128 VR/GL
 * Register Reference Manual (RRG-G04100-C, "RRG") and the RAGE 128 Software
 * Development Manual ("SDK"), whose appendix F defines the CCE packets.
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "ia64-ddc.h"
#include "ia64-sdv-cfg.h"
#include "libqtest.h"

#define MMIO                    0xf5000000ULL
#define FB                      0xf0000000ULL
/* Where the tests draw, and where they put a CCE indirect buffer. */
#define SURF                    0x100000
#define PROG                    0x200000
#define TEXTURE                 0x280000
#define PITCH                   64

#define MM_INDEX                0x0000
#define MM_DATA                 0x0004
#define GEN_INT_CNTL            0x0040
#define GEN_INT_STATUS          0x0044
#define CRTC_GEN_CNTL           0x0050
#define CRTC_EXT_CNTL           0x0054
#define CRTC_STATUS             0x005c
#define PALETTE_INDEX           0x00b0
#define PALETTE_DATA            0x00b4
#define CONFIG_CNTL             0x00e0
#define CONFIG_APER_0_BASE      0x0100
#define CONFIG_APER_1_BASE      0x0104
#define CONFIG_REG_1_BASE       0x010c
#define PCI_GART_PAGE           0x017c
#define CRTC_H_TOTAL_DISP       0x0200
#define CRTC_V_TOTAL_DISP       0x0208
#define CRTC_V_SYNC_STRT_WID    0x020c
#define CRTC_VLINE_CRNT_VLINE   0x0210
#define CRTC_GUI_TRIG_VLINE     0x0218
#define CRTC_OFFSET             0x0224
#define CRTC_PITCH              0x022c
#define CUR_HORZ_VERT_OFF       0x0268
#define SRC_PITCH_OFFSET        0x1428
#define DST_PITCH_OFFSET        0x142c
#define SRC_Y_X                 0x1434
#define DST_Y_X                 0x1438
#define DST_HEIGHT_WIDTH        0x143c
#define DP_GUI_MASTER_CNTL      0x146c
#define BRUSH_Y_X               0x1474
#define DP_BRUSH_BKGD_CLR       0x1478
#define DP_BRUSH_FRGD_CLR       0x147c
#define BRUSH_DATA0             0x1480
#define DST_X                   0x141c
#define DST_Y                   0x1420
#define DST_HEIGHT_WIDTH_8      0x158c
#define CLR_CMP_CNTL            0x15c0
#define CLR_CMP_CLR_SRC         0x15c4
#define CLR_CMP_CLR_DST         0x15c8
#define CLR_CMP_MASK            0x15cc
#define DP_SRC_FRGD_CLR         0x15d8
#define DP_SRC_BKGD_CLR         0x15dc
#define LEAD_BRES_ERR           0x1600
#define LEAD_BRES_INC           0x1604
#define LEAD_BRES_DEC           0x1608
#define TRAIL_BRES_ERR          0x160c
#define TRAIL_BRES_INC          0x1610
#define TRAIL_BRES_DEC          0x1614
#define TRAIL_X                 0x1618
#define LEAD_BRES_LNTH          0x161c
#define DST_BRES_ERR            0x1628
#define DST_BRES_INC            0x162c
#define DST_BRES_DEC            0x1630
#define DST_BRES_LNTH           0x1634
#define DP_CNTL                 0x16c0
#define DP_DATATYPE             0x16c4
#define DP_WRITE_MASK           0x16cc
#define DP_CNTL_XDIR_YDIR_YMAJOR 0x16d0
#define DEFAULT_OFFSET          0x16e0
#define DEFAULT_PITCH           0x16e4
#define DEFAULT_SC_BOTTOM_RIGHT 0x16e8
#define SC_TOP_LEFT             0x16ec
#define SC_BOTTOM_RIGHT         0x16f0
#define SRC_SC_BOTTOM_RIGHT     0x16f4
#define PM4_IW_INDOFF           0x0738
#define PM4_IW_INDSIZE          0x073c
#define SCALE_3D_CNTL           0x1a00
#define TEX_CNTL                0x1800
#define SETUP_CNTL              0x1bc4

/* DP_GUI_MASTER_CNTL: bit 30 opens the write mask. */
#define GMC_SRC_POC             0x00000001
#define GMC_DST_POC             0x00000002
#define GMC_SRC_CLIP            0x00000004
#define GMC_DST_CLIP            0x00000008
#define GMC_BRUSH(n)            ((n) << 4)
#define GMC_DST(n)              ((n) << 8)
#define GMC_SRC_COLOR           0x00003000
#define GMC_SRC_MONO_LA         0x00001000
#define GMC_LSB_FIRST           0x00004000
#define GMC_ROP(n)              ((uint32_t)(n) << 16)
#define GMC_SRC_MEM             0x02000000
#define GMC_SRC_HOST            0x03000000
#define GMC_CMP_CLEAR           0x10000000
#define GMC_MASK_OPEN           0x40000000
#define GMC_BRUSH_Y_X           0x80000000
#define PATCOPY                 0xf0
#define SRCCOPY                 0xcc
#define DSTINVERT               0x55

#define GMC_FILL                (GMC_BRUSH(13) | GMC_DST(6) | GMC_SRC_COLOR | \
                                 GMC_ROP(PATCOPY) | GMC_SRC_MEM | \
                                 GMC_CMP_CLEAR | GMC_MASK_OPEN)

/* A copy, or whatever the 3D and scaler pipe delivers. */
#define GMC_COPY                ((GMC_FILL & ~(GMC_ROP(0xff) | \
                                               GMC_BRUSH(15))) | \
                                 GMC_ROP(SRCCOPY) | GMC_BRUSH(15))

/* A type-3 packet with n payload dwords. */
#define P3(op, n)               (0xc0000000u | ((n) - 1) << 16 | (op) << 8)

#define YX(y, x)                (((uint32_t)(y) & 0xffff) << 16 | \
                                 ((uint32_t)(x) & 0xffff))

/* The colours of the pictures. */
#define BG                      0x00102030u
#define A                       0x00aa55ccu
#define B                       0x0033cc99u

static void wr(QTestState *qts, uint32_t reg, uint32_t val)
{
    qtest_writel(qts, MMIO + reg, val);
}

static uint32_t rd(QTestState *qts, uint32_t reg)
{
    return qtest_readl(qts, MMIO + reg);
}

static uint32_t px(QTestState *qts, int x, int y)
{
    return qtest_readl(qts, FB + SURF + (y * PITCH + x) * 4);
}

static void clear(QTestState *qts, uint32_t color)
{
    int i;

    for (i = 0; i < 32 * PITCH; i++) {
        qtest_writel(qts, FB + SURF + i * 4, color);
    }
}

static QTestState *r128_start(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx -m 256M -S");

    g_assert_cmphex(rd(qts, 0x0f00), ==, 0x52461002);   /* the GL */
    wr(qts, DEFAULT_OFFSET, SURF);
    wr(qts, DEFAULT_PITCH, PITCH / 8);
    wr(qts, DEFAULT_SC_BOTTOM_RIGHT, 0x1fff1fff);
    clear(qts, BG);
    return qts;
}

/* Put an indirect buffer at addr, which is card for the card, and run it. */
static void run(QTestState *qts, uint64_t addr, uint32_t card,
                const uint32_t *prog, unsigned n)
{
    unsigned i;

    for (i = 0; i < n; i++) {
        qtest_writel(qts, addr + i * 4, prog[i]);
    }
    wr(qts, PM4_IW_INDOFF, card);
    wr(qts, PM4_IW_INDSIZE, n);
}

#define RUN_AT(qts, addr, card, ...) do {                               \
    const uint32_t prog_[] = { __VA_ARGS__ };                           \
    run(qts, addr, card, prog_, ARRAY_SIZE(prog_));                     \
} while (0)
#define RUN(qts, ...)           RUN_AT(qts, FB + PROG, PROG, __VA_ARGS__)

/*
 * Compare the surface from the origin with rows of characters: '.' is the
 * background, '#' colour A, 'o' colour B.  Returns to the background after.
 */
static void check_picture(QTestState *qts, const char *const *rows)
{
    int x, y;

    for (y = 0; rows[y]; y++) {
        g_autoptr(GString) got = g_string_new(NULL);

        for (x = 0; rows[y][x]; x++) {
            uint32_t v = px(qts, x, y);

            g_string_append_c(got, v == BG ? '.' : v == A ? '#' :
                                   v == B ? 'o' : '?');
        }
        g_assert_cmpstr(got->str, ==, rows[y]);
    }
    clear(qts, BG);
}

#define PICTURE(qts, ...) \
    check_picture(qts, (const char *const []) { __VA_ARGS__, NULL })

/* The Bresenham registers, but for the count that starts the line. */
static void bres_terms(QTestState *qts, uint32_t yx, uint32_t dir, int large,
                       int small)
{
    wr(qts, DP_CNTL_XDIR_YDIR_YMAJOR, dir);
    wr(qts, DST_Y_X, yx);
    wr(qts, DST_BRES_ERR, -large);
    wr(qts, DST_BRES_INC, 2 * small);
    wr(qts, DST_BRES_DEC, -2 * large);
}

static void bres_line(QTestState *qts, uint32_t yx, uint32_t dir, int large,
                      int small)
{
    bres_terms(qts, yx, dir, large, small);
    wr(qts, DST_BRES_LNTH, large + 1);
}

/* Lines by register writes, as SDK 4.3.2 draws them. */
static void test_bres_line(void)
{
    QTestState *qts = r128_start();

    wr(qts, DP_GUI_MASTER_CNTL, GMC_FILL);
    wr(qts, DP_BRUSH_FRGD_CLR, A);
    bres_line(qts, YX(1, 2), BIT(31) | BIT(15), 7, 3);
    PICTURE(qts, "............",
                 "..##........",
                 "....##......",
                 "......##....",
                 "........##..",
                 "............");
    /* Up and to the left, on the Y axis. */
    bres_line(qts, YX(6, 6), BIT(2), 5, 2);
    PICTURE(qts, "........",
                 "....#...",
                 "....#...",
                 ".....#..",
                 ".....#..",
                 "......#.",
                 "......#.",
                 "........");
    /* With DST_LAST_PEL the last pixel comes on top of the count. */
    bres_terms(qts, YX(1, 2), BIT(31) | BIT(15), 7, 3);
    wr(qts, DP_CNTL, rd(qts, DP_CNTL) | BIT(5));
    wr(qts, DST_BRES_LNTH, 7);
    PICTURE(qts, "............",
                 "..##........",
                 "....##......",
                 "......##....",
                 "........##..",
                 "............");
    bres_terms(qts, YX(1, 2), BIT(31) | BIT(15), 0, 0);
    wr(qts, DST_BRES_LNTH, 0);
    PICTURE(qts, ".....", "..#..", ".....");
    wr(qts, DP_CNTL, rd(qts, DP_CNTL) & ~BIT(5));
    wr(qts, DST_BRES_LNTH, 0);
    PICTURE(qts, ".....", ".....", ".....");
    /* The scissor and the raster operation apply. */
    wr(qts, DP_GUI_MASTER_CNTL, (GMC_FILL & ~GMC_ROP(0xff)) |
                                GMC_ROP(DSTINVERT) | GMC_DST_CLIP);
    wr(qts, SC_TOP_LEFT, YX(0, 3));
    wr(qts, SC_BOTTOM_RIGHT, YX(9, 5));
    clear(qts, ~A);
    bres_line(qts, YX(0, 0), BIT(31) | BIT(15), 7, 0);
    g_assert_cmphex(px(qts, 2, 0), ==, ~A);
    g_assert_cmphex(px(qts, 3, 0), ==, A);
    g_assert_cmphex(px(qts, 5, 0), ==, A);
    g_assert_cmphex(px(qts, 6, 0), ==, ~A);
    qtest_quit(qts);
}

/* A dashed pen: the pattern runs along the line, whatever its direction. */
static void test_pen(void)
{
    QTestState *qts = r128_start();
    uint32_t gmc = (GMC_FILL & ~GMC_BRUSH(15)) | GMC_LSB_FIRST;

    wr(qts, DP_GUI_MASTER_CNTL, gmc | GMC_BRUSH(6));
    wr(qts, DP_BRUSH_FRGD_CLR, A);
    wr(qts, DP_BRUSH_BKGD_CLR, B);
    wr(qts, BRUSH_DATA0, 0x0000000b);
    wr(qts, BRUSH_Y_X, 0);
    bres_line(qts, YX(0, 7), 0, 6, 0);
    PICTURE(qts, ".ooo#o##", "........");
    /* Leave the gaps alone, and start at the pattern's bit 1. */
    wr(qts, DP_GUI_MASTER_CNTL, gmc | GMC_BRUSH(7));
    wr(qts, BRUSH_Y_X, 1 << 16 | 1);
    bres_line(qts, YX(0, 0), BIT(31) | BIT(15) | BIT(2), 4, 0);
    PICTURE(qts, "#.", "..", "#.", "..", "..");
    /*
     * POLYLINE without the last pixel, the pattern running on over the
     * joints: 3 + 2 + 1 pixels.
     */
    RUN(qts, P3(0x95, 8), gmc | GMC_BRUSH(6) | GMC_BRUSH_Y_X, B, A, 0x2b, 0,
        YX(0, 0), YX(0, 3), YX(2, 3));
    PICTURE(qts, "##o#", "...o", "....");
    qtest_quit(qts);
}

/* POLYLINE takes any raster operation. */
static void test_polyline_rop(void)
{
    QTestState *qts = r128_start();

    RUN(qts, P3(0x95, 5), (GMC_FILL & ~GMC_ROP(0xff)) | GMC_ROP(DSTINVERT), 0,
        YX(1, 0), YX(1, 4), YX(1, 6));
    g_assert_cmphex(px(qts, 0, 1), ==, ~BG);
    g_assert_cmphex(px(qts, 5, 1), ==, ~BG);
    g_assert_cmphex(px(qts, 6, 1), ==, BG);
    qtest_quit(qts);
}

/* LEAD_BRES_* and TRAIL_* are a trapezoid's edges; loading them draws nothing. */
static void test_trapezoid(void)
{
    QTestState *qts = r128_start();

    wr(qts, DP_GUI_MASTER_CNTL, GMC_FILL);
    wr(qts, DP_BRUSH_FRGD_CLR, A);
    wr(qts, DST_Y_X, YX(1, 2));
    wr(qts, DP_CNTL, BIT(0) | BIT(1) | BIT(6) | BIT(7));
    wr(qts, LEAD_BRES_ERR, -4);
    wr(qts, LEAD_BRES_INC, 2);
    wr(qts, LEAD_BRES_DEC, -4);
    wr(qts, TRAIL_BRES_ERR, -4);
    wr(qts, TRAIL_BRES_INC, 8);
    wr(qts, TRAIL_BRES_DEC, -4);
    wr(qts, TRAIL_X, 3);
    PICTURE(qts, "............",
                 "............",
                 "............");
    wr(qts, LEAD_BRES_LNTH, 4);
    PICTURE(qts, "............",
                 "..#.........",
                 "..###.......",
                 "...####.....",
                 "...######...",
                 "............");
    qtest_quit(qts);
}

/* HOSTDATA_BLT holds any number of characters (SDK Table F-12). */
static void test_hostdata_chars(void)
{
    QTestState *qts = r128_start();

    RUN(qts, P3(0x94, 11),
        (GMC_FILL & ~(GMC_ROP(0xff) | GMC_BRUSH(15) | GMC_SRC_COLOR)) |
        GMC_BRUSH(15) | GMC_SRC_MONO_LA | GMC_ROP(SRCCOPY) | GMC_SRC_HOST |
        GMC_LSB_FIRST,
        A, B,
        YX(0, 1), YX(2, 4), 1, 0x00000095,
        YX(2, 3), YX(1, 8), 1, 0x000000c3);
    PICTURE(qts, ".#.#........",
                 ".#..#.......",
                 "...##....##.",
                 "............");
    qtest_quit(qts);
}

/* Host data in the formats that only the 3D engine reads: texture uploads. */
static void test_hostdata_formats(void)
{
    static const struct {
        uint8_t type, bypp;
    } formats[] = {
        { 7, 1 }, { 8, 1 }, { 9, 1 }, { 11, 2 }, { 12, 2 }, { 14, 4 },
        { 15, 2 },
    };
    QTestState *qts = r128_start();
    unsigned f, i;

    for (f = 0; f < ARRAY_SIZE(formats); f++) {
        uint32_t at = FB + SURF + formats[f].bypp;

        qtest_memset(qts, FB + SURF, 0, 16);
        RUN(qts, P3(0x94, 8),
            (GMC_COPY & ~(GMC_DST(15) | GMC_SRC_MEM)) |
            GMC_DST(formats[f].type) | GMC_SRC_HOST,
            0, 0, YX(0, 1), YX(1, 8 / formats[f].bypp), 2,
            0x44332211, 0x88776655);
        for (i = 0; i < 8; i++) {
            g_assert_cmphex(qtest_readb(qts, at + i), ==, 0x11 * (i + 1));
        }
        g_assert_cmphex(qtest_readb(qts, at + 8), ==, 0);
    }
    qtest_quit(qts);
}

/* The brush packets of SDK Table F-2, each with BRUSH_Y_X and without. */
static void test_brushes(void)
{
    QTestState *qts = r128_start();
    uint32_t gmc = (GMC_FILL & ~GMC_BRUSH(15)) | GMC_LSB_FIRST;
    uint32_t prog[80];
    unsigned i, n;

    /* 0: 8x8 mono without an alignment dword */
    RUN(qts, P3(0x9a, 7), gmc | GMC_BRUSH(0), B, A, 0x0000f00f, 0,
        0, YX(9, 3));
    PICTURE(qts, "####oooo#.", "oooo####o.", "ooooooooo.", "..........");
    /* 1: the same, foreground only: no background dword */
    RUN(qts, P3(0x9a, 7), gmc | GMC_BRUSH(1) | GMC_BRUSH_Y_X, A, 0x0000f00f, 0,
        1 << 8 | 1, 0, YX(9, 1));
    PICTURE(qts, "...####...", "..........");
    /* It masks an operation that does not read the pattern too. */
    clear(qts, ~A);
    RUN(qts, P3(0x9a, 7),
        (gmc & ~GMC_ROP(0xff)) | GMC_ROP(DSTINVERT) | GMC_BRUSH(1) |
        GMC_BRUSH_Y_X, A, 0x0000f00f, 0, 1 << 8 | 1, 0, YX(9, 1));
    PICTURE(qts, "???####???", "??????????");
    /* 3: 8x1, 5: 1x8 */
    wr(qts, BRUSH_Y_X, 0);
    RUN(qts, P3(0x9a, 5), gmc | GMC_BRUSH(3), A, 0x05, 0, YX(9, 2));
    PICTURE(qts, "#.#.....#.", "#.#.....#.", "..........");
    RUN(qts, P3(0x9a, 5), gmc | GMC_BRUSH(5), A, 0x05, 0, YX(2, 4));
    PICTURE(qts, "##.", "...", "##.", "...", "...");
    /* 6: 32x1 */
    RUN(qts, P3(0x9a, 6), gmc | GMC_BRUSH(6), B, A, 0x00000300, 0, YX(11, 1));
    PICTURE(qts, "oooooooo##o.", "............");
    /* 9: 32x32, foreground only */
    n = 0;
    prog[n++] = P3(0x9a, 36);
    prog[n++] = gmc | GMC_BRUSH(9);
    prog[n++] = A;
    for (i = 0; i < 32; i++) {
        prog[n++] = i < 9 ? 1u << i : 0;
    }
    prog[n++] = 0;
    prog[n++] = YX(10, 10);
    run(qts, FB + PROG, PROG, prog, n);
    PICTURE(qts, "#.........", ".#........", "..#.......", "...#......",
                 "....#.....", ".....#....", "......#...", ".......#..",
                 "........#.", "..........");
    /* 10: 8x8 colour, 12: 1x8 colour, in destination pixels */
    n = 0;
    prog[n++] = P3(0x9a, 67);
    prog[n++] = gmc | GMC_BRUSH(10);
    for (i = 0; i < 64; i++) {
        prog[n++] = (i / 8 + i) & 1 ? A : B;
    }
    prog[n++] = 0;
    prog[n++] = YX(9, 2);
    run(qts, FB + PROG, PROG, prog, n);
    PICTURE(qts, "o#o#o#o#o.", "#o#o#o#o#.", "..........");
    RUN(qts, P3(0x9a, 11), gmc | GMC_BRUSH(12), A, B, A, A, A, A, A, A,
        0, YX(2, 3));
    PICTURE(qts, "##.", "oo.", "##.", "...");
    /* Bits from the most significant one down when PIX_ORDER is 0. */
    RUN(qts, P3(0x9a, 5), (gmc & ~GMC_LSB_FIRST) | GMC_BRUSH(3), A, 0x05,
        0, YX(8, 1));
    PICTURE(qts, ".....#.#", "........");
    qtest_quit(qts);
}

/* SRC_SC_BOT_RITE and the brush of the settings, in packets that copy. */
static void test_settings(void)
{
    QTestState *qts = r128_start();
    uint32_t gmc = (GMC_FILL & ~(GMC_ROP(0xff) | GMC_BRUSH(15))) |
                   GMC_ROP(SRCCOPY);
    int i;

    for (i = 0; i < 8; i++) {
        qtest_writel(qts, FB + SURF + (20 * PITCH + i) * 4, A);
    }
    /* The brush colour must not be taken for a coordinate. */
    RUN(qts, P3(0x9b, 5), gmc | GMC_BRUSH(13), B, YX(0, 20), YX(0, 1),
        YX(8, 1));
    PICTURE(qts, "........", "########", "........");
    for (i = 0; i < 8; i++) {
        qtest_writel(qts, FB + SURF + (20 * PITCH + i) * 4, A);
    }
    RUN(qts, P3(0x9b, 5), gmc | GMC_BRUSH(15) | GMC_SRC_CLIP, YX(20, 4),
        YX(0, 20), YX(0, 1), YX(8, 1));
    PICTURE(qts, "........", "#####...", "........");
    /* A pattern blit: D = S & P, MERGECOPY. */
    for (i = 0; i < 8; i++) {
        qtest_writel(qts, FB + SURF + (20 * PITCH + i) * 4, 0x00ffffff);
    }
    RUN(qts, P3(0x9b, 5), (gmc & ~GMC_ROP(0xff)) | GMC_ROP(0xc0) |
        GMC_BRUSH(13), B, YX(0, 20), YX(0, 1), YX(8, 1));
    PICTURE(qts, "........", "oooooooo", "........");
    qtest_quit(qts);
}

/* PAINT and the scan lines have signed corners. */
static void test_signed_corners(void)
{
    QTestState *qts = r128_start();

    RUN(qts, P3(0x91, 4), GMC_FILL, A, YX(-2, -4), YX(1, 3));
    PICTURE(qts, "###..", ".....");
    RUN(qts, P3(0x1d, 2), YX(1, 1), YX(2, -5));
    PICTURE(qts, ".....", "##...", ".....");
    qtest_quit(qts);
}

/* POLYSCANLINES with its scans in the packet (SDK Tables F-27 and F-28). */
static void test_polyscanlines(void)
{
    QTestState *qts = r128_start();

    RUN(qts, P3(0x98, 10), GMC_FILL, A, 2,
        2, YX(1, 0), YX(3, 1), YX(7, 5),
        1, YX(2, 2), YX(4, 0));
    PICTURE(qts, ".##..##..", ".........", "####.....", "####.....",
                 ".........");
    qtest_quit(qts);
}

/* DP_WRITE_MSK, and bit 30 of the GUI control, which opens it. */
static void test_write_mask(void)
{
    QTestState *qts = r128_start();

    wr(qts, DP_WRITE_MASK, 0x0000ffff);
    wr(qts, DP_GUI_MASTER_CNTL, GMC_FILL & ~GMC_MASK_OPEN);
    wr(qts, DP_BRUSH_FRGD_CLR, 0x55667788);
    wr(qts, DST_Y_X, 0);
    wr(qts, DST_HEIGHT_WIDTH, YX(1, 2));
    g_assert_cmphex(px(qts, 1, 0), ==, (BG & 0xffff0000) | 0x7788);
    wr(qts, DP_GUI_MASTER_CNTL, GMC_FILL);
    g_assert_cmphex(rd(qts, DP_WRITE_MASK), ==, 0xffffffff);
    g_assert_cmphex(rd(qts, CLR_CMP_MASK), ==, 0xffffffff);
    wr(qts, DST_HEIGHT_WIDTH, YX(1, 2));
    g_assert_cmphex(px(qts, 1, 0), ==, 0x55667788);
    qtest_quit(qts);
}

/* The two colour compares of TRANS_BITBLT (RRG CLR_CMP_CNTL). */
static void test_color_compare(void)
{
    QTestState *qts = r128_start();
    uint32_t gmc = (GMC_FILL & ~(GMC_ROP(0xff) | GMC_BRUSH(15) |
                                 GMC_CMP_CLEAR)) |
                   GMC_ROP(SRCCOPY) | GMC_BRUSH(15);
    static const uint32_t src[4] = { A, B, A, B };
    static const uint32_t dst[4] = { BG, BG, A, A };
    static const struct {
        uint32_t cntl;
        const char *picture;
    } cases[] = {
        { 2 << 24, "#o#o" },
        { 1 << 24 | 5, ".o#o" },            /* source: draw when not equal */
        { 1 << 24 | 4, "#.##" },            /* source: draw when equal */
        { 0 << 24 | 4 << 8 | 5, "#o##" },   /* destination: draw when equal */
        { 0 << 24 | 5 << 8 | 5, "..#o" },   /* ... when not equal */
        { 2 << 24 | 4 << 8 | 5, ".o##" },   /* both */
        { 2 << 24 | 1, "..##" },            /* the source never */
    };
    unsigned i, j;

    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        for (j = 0; j < 4; j++) {
            qtest_writel(qts, FB + SURF + (20 * PITCH + j) * 4, src[j]);
            qtest_writel(qts, FB + SURF + j * 4, dst[j]);
        }
        RUN(qts, P3(0x9c, 7), gmc, cases[i].cntl, A, BG, YX(0, 20), YX(0, 0),
            YX(4, 1));
        PICTURE(qts, cases[i].picture, "....");
        g_assert_cmphex(rd(qts, CLR_CMP_CNTL), ==, 0);
    }
    /* The raster operation need not take the source itself (SDK p. 4-7). */
    for (j = 0; j < 4; j++) {
        qtest_writel(qts, FB + SURF + (20 * PITCH + j) * 4, src[j]);
        qtest_writel(qts, FB + SURF + j * 4, dst[j]);
    }
    RUN(qts, P3(0x9c, 7), (gmc & ~GMC_ROP(0xff)) | GMC_ROP(DSTINVERT),
        1 << 24 | 5, A, BG, YX(0, 20), YX(0, 0), YX(4, 1));
    for (j = 0; j < 4; j++) {
        g_assert_cmphex(qtest_readl(qts, FB + SURF + j * 4), ==,
                        src[j] == A ? dst[j] : ~dst[j]);
        qtest_writel(qts, FB + SURF + j * 4, BG);
    }
    /* Function 7 exchanges the foreground for its XOR with the key colour. */
    qtest_writel(qts, FB + SURF + 20 * PITCH * 4, 0);
    qtest_writel(qts, FB + SURF + (20 * PITCH + 1) * 4, B);
    wr(qts, DP_SRC_FRGD_CLR, A);
    RUN(qts, P3(0x9c, 7), gmc, 1 << 24 | 7, 0, 0, YX(0, 20), YX(0, 0),
        YX(2, 1));
    PICTURE(qts, "#o..");
    qtest_quit(qts);
}

/* What a DP_GUI_MASTER_CNTL write does beside its fields (RRG 7-33, 7-40). */
static void test_gui_master_side_effects(void)
{
    QTestState *qts = r128_start();

    wr(qts, DP_CNTL, 0);
    wr(qts, SCALE_3D_CNTL, 0x82);
    wr(qts, DP_GUI_MASTER_CNTL, GMC_FILL | 0x08000000);
    g_assert_cmphex(rd(qts, DP_CNTL) & 3, ==, 3);
    g_assert_cmphex(rd(qts, SCALE_3D_CNTL), ==, 0x82);
    wr(qts, DP_GUI_MASTER_CNTL, GMC_FILL);
    g_assert_cmphex(rd(qts, SCALE_3D_CNTL), ==, 0x02);
    wr(qts, DP_CNTL, 0);
    wr(qts, 0x1c84, GMC_FILL | GMC_DST_CLIP);   /* DP_GUI_MASTER_CNTL_C */
    g_assert_cmphex(rd(qts, DP_CNTL) & 3, ==, 3);
    wr(qts, 0x1c88, YX(1, 1));                  /* SC_TOP_LEFT_C */
    wr(qts, 0x1c8c, YX(1, 2));                  /* SC_BOTTOM_RIGHT_C */
    wr(qts, DP_BRUSH_FRGD_CLR, A);
    wr(qts, DST_Y_X, 0);
    wr(qts, DST_HEIGHT_WIDTH_8, 4 << 24 | 4 << 16);
    PICTURE(qts, "....", ".##.", "....");
    /* Empty the scissor: nothing is inside. */
    wr(qts, SC_TOP_LEFT, YX(0, 3));
    wr(qts, SC_BOTTOM_RIGHT, YX(9, 2));
    wr(qts, DST_Y_X, 0);
    wr(qts, DST_HEIGHT_WIDTH, YX(4, 4));
    PICTURE(qts, "....", "....");
    qtest_quit(qts);
}

/*
 * The setup engine fills 16 x 4 pixels of RGB565 with the colour 83h, 42h,
 * 05h, as ati2draa fills a title bar.  Counts the pixels of the first line
 * that get one more in red, green and blue than the truncated colour has.
 */
static void check_dither(QTestState *qts, uint32_t tex, uint32_t scale,
                         unsigned r, unsigned g, unsigned b)
{
    static const uint32_t color[3] = { 0x83, 0x42, 0x05 };
    unsigned up[3] = { 0, 0, 0 }, i, x;

    wr(qts, DP_CNTL, 3);
    wr(qts, DP_GUI_MASTER_CNTL, (GMC_COPY & ~GMC_DST(15)) | GMC_DST(4) |
                                0x08000000);
    wr(qts, TEX_CNTL, tex);
    g_assert_cmphex(rd(qts, TEX_CNTL), ==, tex);
    wr(qts, SCALE_3D_CNTL, 0x80 | scale);
    wr(qts, SETUP_CNTL, 4 << 3);
    for (i = 0; i < 3; i++) {
        wr(qts, 0x1a40 + i * 12, 0);
        wr(qts, 0x1a44 + i * 12, 0);
        wr(qts, 0x1a48 + i * 12, color[i] << 16);
    }
    wr(qts, DST_Y_X, 0);
    wr(qts, DST_HEIGHT_WIDTH, YX(4, 16));
    for (x = 0; x < 16; x++) {
        uint16_t v = qtest_readw(qts, FB + SURF + x * 2);

        up[0] += (v >> 11) - (0x83 >> 3);
        up[1] += ((v >> 5) & 0x3f) - (0x42 >> 2);
        up[2] += (v & 0x1f) - (0x05 >> 3);
    }
    g_assert_cmpuint(up[0], ==, r);
    g_assert_cmpuint(up[1], ==, g);
    g_assert_cmpuint(up[2], ==, b);
}

/*
 * TEX_CNTL and SCALE_3D_CNTL choose how the engine leaves 24 bits: it
 * truncates, dithers with a table or along the line, or rounds.
 */
static void test_dither(void)
{
    QTestState *qts = r128_start();

    check_dither(qts, 0, 0x02, 0, 0, 0);
    check_dither(qts, 0x100, 0x02, 4, 8, 8);
    check_dither(qts, 0x100, 0x08, 6, 8, 10);
    check_dither(qts, 0x100, 0x12, 0, 16, 16);
    check_dither(qts, 0x300, 0x0a, 0, 0, 0);
    qtest_quit(qts);
}

/* The memory interface registers keep what is written (RRG 3-5, 6-32, 6-34). */
static void test_memory_registers(void)
{
    QTestState *qts = r128_start();

    g_assert_cmphex(rd(qts, 0x0130), ==, 0x0000207f);
    g_assert_cmphex(rd(qts, 0x0158), ==, 0x00300000);
    wr(qts, 0x0130, 0x0000107f);
    wr(qts, 0x0150, 0x00000003);
    wr(qts, 0x0158, 0x00300231);
    g_assert_cmphex(rd(qts, 0x0130), ==, 0x0000107f);
    g_assert_cmphex(rd(qts, 0x0150), ==, 0x00000003);
    g_assert_cmphex(rd(qts, 0x0158), ==, 0x00300231);
    qtest_quit(qts);
}

/*
 * The data block of SCALE with TEXTURE as the source.  Bit 10 of the state
 * replicates pixels instead of blending them.
 */
#define SCALE_BODY(type, pitch, xinc, yinc, xy, wh) \
    0x100 | 1 << 10, 0, 0, type, TEXTURE, pitch, 0, xinc, yinc, xy, wh

static void test_scale_formats(void)
{
    QTestState *qts = r128_start();
    static const struct {
        uint32_t type;
        uint32_t texels;    /* the first two */
        unsigned bytes;
        uint32_t expect[2];
    } cases[] = {
        { 2,  0x0000fe03, 1, { 0x11223303, 0x112233fe } },
        { 1 | 5 << 4, 0x00000f03, 1, { 0x11223353, 0x1122335f } },
        { 3,  0x001ffc00, 2, { 0xffff0000, 0x000000ff } },
        { 4,  0x001f07e0, 2, { 0xff00ff00, 0xff0000ff } },
        { 6,  0x80123456, 4, { 0x80123456, 0x00000000 } },
        { 7,  0x000003e0, 1, { 0xffff0000, 0xff0000ff } },
        { 8,  0x00008001, 1, { 0xff010101, 0xff808080 } },
        { 9,  0x00008001, 1, { 0xff010101, 0xff808080 } },
        { 10, 0x40fe8003, 2, { 0x80223303, 0x402233fe } },
        { 11, 0x80eb8010, 2, { 0xff000000, 0xfff6f6f6 } },  /* Y U Y V */
        { 12, 0xeb801080, 2, { 0xff000000, 0xfff6f6f6 } },  /* U Y V Y */
        { 13, 0x40ff8001, 2, { 0x80010101, 0x40ffffff } },
        { 14, 0x7f108080, 4, { 0x7f000000, 0x00008700 } },
        { 15, 0x0a5b8f12, 2, { 0x88ff1122, 0x00aa55bb } },
    };
    uint32_t pal[258] = { P3(0x2c, 257), 2 };
    uint32_t dac;
    unsigned i;

    /* LOAD_PALETTE fills the scaler's palette, not the display's. */
    qtest_writeb(qts, MMIO + PALETTE_INDEX, 3);
    wr(qts, PALETTE_DATA, 0x00445566);
    qtest_writeb(qts, MMIO + PALETTE_INDEX + 2, 3);
    dac = rd(qts, PALETTE_DATA);
    g_assert_cmphex(dac, !=, 0);
    for (i = 0; i < 256; i++) {
        pal[2 + i] = 0x11223300 | i;
    }
    run(qts, FB + PROG, PROG, pal, 258);
    qtest_writeb(qts, MMIO + PALETTE_INDEX + 2, 3);
    g_assert_cmphex(rd(qts, PALETTE_DATA), ==, dac);

    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        uint32_t e0 = cases[i].expect[0], e1 = cases[i].expect[1];

        g_test_message("source type %u", cases[i].type & 0xf);
        qtest_writel(qts, FB + TEXTURE, cases[i].texels);
        qtest_writel(qts, FB + TEXTURE + 4, 0);
        RUN(qts, P3(0x96, 12), GMC_COPY,
            SCALE_BODY(cases[i].type, 1, 0x8000, 0x10000, 0, YX(1, 4)));
        g_assert_cmphex(px(qts, 0, 0), ==, e0);
        g_assert_cmphex(px(qts, 1, 0), ==, e0);
        g_assert_cmphex(px(qts, 2, 0), ==, e1);
        g_assert_cmphex(px(qts, 3, 0), ==, e1);
        g_assert_cmphex(px(qts, 4, 0), ==, BG);
    }
    qtest_quit(qts);
}

/* The scaled pixels go through the 2D datapath. */
static void test_scale_datapath(void)
{
    QTestState *qts = r128_start();
    uint32_t gmc = GMC_COPY;
    unsigned i;

    for (i = 0; i < 48; i++) {
        qtest_writel(qts, FB + TEXTURE + i * 4,
                     ((i & 2) != 0) ^ (i / 16 == 1) ? B : A);
    }
    /* Negative X, SCALE_PITCH_ADJ = 2 (x1 to x2), and a scissor. */
    RUN(qts, P3(0x96, 14), gmc | GMC_DST_CLIP, YX(1, 1), YX(9, 4),
        SCALE_BODY(6, 1 | 1 << 30, 0x10000, 0x10000, YX(-2, 0), YX(3, 8)));
    PICTURE(qts, "......", ".#oo#.", ".o##o.", "......");
    /* TRANS_SCALE: the three compare dwords stand in front (Table F-24). */
    RUN(qts, P3(0x97, 15), gmc, 1 << 24 | 5, A, 0,
        SCALE_BODY(6, 1, 0x10000, 0x10000, 0, YX(1, 8)));
    PICTURE(qts, "..oo..oo", "........");
    g_assert_cmphex(rd(qts, CLR_CMP_CNTL), ==, 0);
    /* The plain opcode takes the state of the packet before it. */
    RUN(qts, P3(0x16, 11),
        SCALE_BODY(6, 1, 0x10000, 0x10000, 1 << 16, YX(1, 3)));
    PICTURE(qts, ".##o....", "........");
    /* Blended without bit 10: the middle of A and B. */
    RUN(qts, P3(0x96, 12), gmc, 0x100, 0, 0, 6, TEXTURE + 4, 1, 0, 0x8000,
        0x10000, 0, YX(1, 2));
    g_assert_cmphex(px(qts, 0, 0), ==, A);
    g_assert_cmphex(px(qts, 1, 0), ==, 0x006e90b2);
    qtest_quit(qts);
}

static uint32_t f32(float f)
{
    union { float f; uint32_t u; } c = { .f = f };

    return c.u;
}

/* A vertex with a diffuse ARGB (VC_FORMAT bit 3). */
#define VTX(x, y, argb)         f32(x), f32(y), f32(0), argb

/* The primitives of 3D_RNDR_GEN_PRIM (SDK Table F-44). */
static void test_3d_primitives(void)
{
    QTestState *qts = r128_start();

    wr(qts, DP_GUI_MASTER_CNTL, GMC_COPY);
    RUN(qts, P3(0x25, 10), BIT(3), 2 << 16 | 3 << 4 | 1, VTX(1, 0, A),
        VTX(3, 1, B));
    PICTURE(qts, ".#...", "...o.", ".....");
    /* A line has no last pixel; the polyline's joint is drawn once. */
    RUN(qts, P3(0x25, 10), BIT(3), 2 << 16 | 3 << 4 | 2, VTX(0, 1, A),
        VTX(4, 1, A));
    PICTURE(qts, ".....", "####.", ".....");
    wr(qts, DP_GUI_MASTER_CNTL, (GMC_COPY & ~GMC_ROP(0xff)) | GMC_ROP(0x66));
    clear(qts, 0);
    RUN(qts, P3(0x25, 14), BIT(3), 3 << 16 | 3 << 4 | 3, VTX(0, 0, A),
        VTX(3, 0, A), VTX(3, 3, A));
    g_assert_cmphex(px(qts, 2, 0), ==, A);
    g_assert_cmphex(px(qts, 3, 0), ==, A);
    g_assert_cmphex(px(qts, 3, 2), ==, A);
    g_assert_cmphex(px(qts, 3, 3), ==, 0);
    clear(qts, 0);
    /*
     * Two triangles that share the diagonal of a 4x4 square: XOR shows a
     * pixel that both draw, or that none does.
     */
    RUN(qts, P3(0x25, 18), BIT(3), 4 << 16 | 3 << 4 | 6, VTX(0, 0, A),
        VTX(4, 0, A), VTX(0, 4, A), VTX(4, 4, A));
    for (int y = 0; y < 5; y++) {
        for (int x = 0; x < 5; x++) {
            g_assert_cmphex(px(qts, x, y), ==, x < 4 && y < 4 ? A : 0);
        }
    }
    clear(qts, BG);
    /* A fan, clipped. */
    wr(qts, DP_GUI_MASTER_CNTL, GMC_COPY | GMC_DST_CLIP);
    wr(qts, SC_TOP_LEFT, YX(1, 1));
    wr(qts, SC_BOTTOM_RIGHT, YX(2, 9));
    RUN(qts, P3(0x25, 18), BIT(3), 4 << 16 | 3 << 4 | 5, VTX(0, 0, A),
        VTX(4, 0, A), VTX(4, 4, A), VTX(0, 4, A));
    PICTURE(qts, ".....", ".###.", ".###.", ".....");
    qtest_quit(qts);
}

/* 3D_RNDR_GEN_INDX_PRIM takes the vertices that its indices select. */
static void test_3d_indexed(void)
{
    QTestState *qts = r128_start();
    const uint32_t vertices[] = {
        VTX(9, 9, B), VTX(0, 0, A), VTX(9, 0, B), VTX(3, 0, A), VTX(0, 3, A),
        VTX(3, 3, A),
    };
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(vertices); i++) {
        qtest_writel(qts, FB + TEXTURE + i * 4, vertices[i]);
    }
    wr(qts, DP_GUI_MASTER_CNTL, GMC_COPY);
    RUN(qts, P3(0x23, 7), TEXTURE, 6, BIT(3), 6 << 16 | 1 << 4 | 4,
        3 << 16 | 1, 3 << 16 | 4, 4 << 16 | 5);
    PICTURE(qts, "###.", "###.", "###.", "....");
    /* Type-2 triangles have a word of flags behind each three indices. */
    RUN(qts, P3(0x23, 8), TEXTURE, 6, BIT(3), 6 << 16 | 1 << 4 | 7,
        3 << 16 | 1, 0u << 16 | 4, 5 << 16 | 3, 0u << 16 | 4);
    PICTURE(qts, "###.", "###.", "###.", "....");
    /* Walk 2 draws the whole list. */
    RUN(qts, P3(0x23, 4), TEXTURE + 16, 2, BIT(3), 2 << 16 | 2 << 4 | 1);
    PICTURE(qts, "#........o", "..........");
    qtest_quit(qts);
}

/* A configuration cycle of the 460GX, through CF8h and CFCh. */
static void cfg_writew(QTestState *qts, uint8_t bus, uint8_t dev, uint8_t reg,
                       uint16_t val)
{
#define IO(port) (IA64_PCI_IO_BASE + (((uint64_t)(port) >> 2) << 12 | \
                                      ((port) & 0xfff)))
    qtest_writel(qts, IO(0xcf8), 0x80000000u | bus << 16 | dev << 11 | reg);
    qtest_writew(qts, IO(0xcfc), val);
}

/*
 * Give the GXB its bus number, as the firmware does, then enable the card.
 * Out of reset the chipset itself answers on bus FFh.
 */
static void enable_bus_master(QTestState *qts)
{
    cfg_writew(qts, 0xff, 0x14, 0x48, IA64_460GX_GXB_BUS * 0x0101);
    cfg_writew(qts, IA64_460GX_GXB_BUS, IA64_460GX_GXB_VGA_SLOT, 0x04, 0x0006);
}

/*
 * Surfaces in the AGP half of the card's memory (RRG 2.2.1), here through the
 * PCI GART: a copy from system memory, and a fill in it.  The indirect buffer
 * lies there as well.
 */
static void test_agp_surface(void)
{
    const uint32_t table = 0x04000000, page = 0x04010000;
    const uint32_t prog = page + 3 * 0x2000;
    QTestState *qts = r128_start();
    uint32_t gmc = GMC_COPY;
    unsigned i;

    enable_bus_master(qts);
    for (i = 0; i < 4; i++) {
        qtest_writel(qts, table + i * 4, page + i * 0x2000);
        qtest_memset(qts, page + i * 0x2000, 0, 0x1000);
    }
    wr(qts, 0x017c, table);
    /* The row at Y = 15 ends its first page, X = 32 on is in the second. */
    qtest_writel(qts, page + 0xffc, A);
    qtest_writel(qts, page + 0x2000, B);
    RUN_AT(qts, prog, 0x02003000, P3(0x9b, 5), gmc | GMC_SRC_POC,
        (PITCH / 8) << 21 | (0x02000000 + 0x80) >> 5,
        YX(31, 15), 0, YX(2, 1));
    PICTURE(qts, "#o..", "....");
    /* The scaler reads there as well. */
    RUN_AT(qts, prog, 0x02003000, P3(0x96, 12), gmc, 0x500, 0, 0, 6, 0x02000ffc, 8, 0, 0x10000,
        0x10000, 0, YX(1, 2));
    PICTURE(qts, "#o..", "....");
    RUN_AT(qts, prog, 0x02003000, P3(0x9a, 5), GMC_FILL | GMC_DST_POC,
        (PITCH / 8) << 21 | 0x02001000 >> 5, A, 5 << 16, YX(1, 1));
    g_assert_cmphex(qtest_readl(qts, page + 0x2000 + 5 * 4), ==, A);
    g_assert_cmphex(qtest_readl(qts, page + 0x2000 + 6 * 4), ==, 0);
    qtest_quit(qts);
}

/*
 * CRTC_GEN_CNTL bit 0: "Double scan only affects the calculation of display
 * addresses by adding the CRTC_PITCH every second line" (RRG, p. 6-1).
 */
static void test_double_scan(void)
{
    QTestState *qts = r128_start();
    g_autofree char *path = NULL;
    g_autofree char *data = NULL;
    const uint8_t *ppm;
    unsigned i, y;
    gsize len;
    int fd;

    for (i = 0; i < 16; i++) {
        qtest_writel(qts, FB + SURF + i * 64 * 4, 0x00010203 * (i + 1));
    }
    wr(qts, CRTC_H_TOTAL_DISP, (64 / 8 - 1) << 16 | 100);
    wr(qts, CRTC_V_TOTAL_DISP, (16 - 1) << 16 | 20);
    wr(qts, CRTC_OFFSET, SURF);
    wr(qts, CRTC_PITCH, 64 / 8);
    wr(qts, CRTC_EXT_CNTL, 0);              /* the display is not disabled */
    wr(qts, CRTC_GEN_CNTL, 0x03000600);
    wr(qts, CRTC_GEN_CNTL, 0x03000601);

    fd = g_file_open_tmp("ati-r128-XXXXXX.ppm", &path, NULL);
    g_assert_cmpint(fd, >=, 0);
    close(fd);
    for (i = 2; i > 0; i--) {
        qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                                 "{'filename':%s}}", path);
        g_assert_true(g_file_get_contents(path, &data, &len, NULL));
        g_assert_true(g_str_has_prefix(data, "P6\n64 16\n255\n"));
        ppm = (const uint8_t *)data + strlen("P6\n64 16\n255\n");
        for (y = 0; y < 16; y++) {
            g_assert_cmpuint(ppm[y * 64 * 3], ==, y / i + 1);
        }
        g_free(g_steal_pointer(&data));
        wr(qts, CRTC_GEN_CNTL, 0x03000600);
    }
    unlink(path);
    qtest_quit(qts);
}

/*
 * CONFIG_APER_1_BASE: "Both the first and second linear apertures function
 * the same", and its bit 25 "is hard-wired to ONE" (RRG, p. 4-12); CONFIG_CNTL
 * swaps the bytes in each of them by itself.
 */
static void test_second_aperture(void)
{
    QTestState *qts = r128_start();
    const uint64_t fb1 = FB + 32 * 1024 * 1024;

    g_assert_cmphex(rd(qts, CONFIG_APER_0_BASE), ==, FB);
    g_assert_cmphex(rd(qts, CONFIG_APER_1_BASE), ==, fb1);
    qtest_writel(qts, fb1 + SURF, 0x11223344);
    g_assert_cmphex(px(qts, 0, 0), ==, 0x11223344);
    g_assert_cmphex(qtest_readl(qts, fb1 + SURF), ==, 0x11223344);

    wr(qts, CONFIG_CNTL, 2 << 2);
    g_assert_cmphex(qtest_readl(qts, fb1 + SURF), ==, 0x44332211);
    g_assert_cmphex(qtest_readb(qts, fb1 + SURF), ==, 0x11);
    qtest_writew(qts, fb1 + SURF, 0x5566);
    g_assert_cmphex(px(qts, 0, 0), ==, 0x66553344);
    wr(qts, CONFIG_CNTL, 1);
    g_assert_cmphex(px(qts, 0, 0), ==, 0x55664433);
    g_assert_cmphex(qtest_readl(qts, fb1 + SURF), ==, 0x66553344);

    /* The engine works on the frame buffer itself. */
    wr(qts, DP_GUI_MASTER_CNTL, GMC_FILL);
    wr(qts, DP_BRUSH_FRGD_CLR, 0x01020304);
    wr(qts, DST_Y_X, 0);
    wr(qts, DST_HEIGHT_WIDTH, YX(1, 1));
    g_assert_cmphex(qtest_readl(qts, fb1 + SURF), ==, 0x01020304);
    wr(qts, CONFIG_CNTL, 0);
    g_assert_cmphex(px(qts, 0, 0), ==, 0x01020304);
    qtest_quit(qts);
}

/* Show 64 x 16 pixels of the surface, bpp being the CRTC_PIX_WIDTH code. */
static void show(QTestState *qts, unsigned bpp)
{
    wr(qts, CRTC_H_TOTAL_DISP, (64 / 8 - 1) << 16 | 100);
    wr(qts, CRTC_V_TOTAL_DISP, (16 - 1) << 16 | 20);
    wr(qts, CRTC_OFFSET, SURF);
    wr(qts, CRTC_PITCH, 64 / 8);
    wr(qts, CRTC_EXT_CNTL, 0);              /* the display is not disabled */
    wr(qts, CRTC_GEN_CNTL, 0x03000000 | bpp << 8);
}

/* The screen's pixels as RGB bytes, with the picture's size. */
static uint8_t *screen(QTestState *qts, unsigned *w, unsigned *h)
{
    g_autofree char *path = NULL;
    g_autofree char *data = NULL;
    char *end;
    gsize len;
    int fd = g_file_open_tmp("ati-r128-XXXXXX.ppm", &path, NULL);

    g_assert_cmpint(fd, >=, 0);
    close(fd);
    qtest_qmp_assert_success(qts, "{'execute':'screendump','arguments':"
                             "{'filename':%s}}", path);
    g_assert_true(g_file_get_contents(path, &data, &len, NULL));
    unlink(path);
    g_assert_true(g_str_has_prefix(data, "P6\n"));
    *w = g_ascii_strtoull(data + 3, &end, 10);
    *h = g_ascii_strtoull(end, &end, 10);
    g_assert_true(g_str_has_prefix(end, "\n255\n"));
    g_assert_cmpuint(data + len - end - 5, ==, *w * *h * 3);
    return g_memdup2(end + 5, *w * *h * 3);
}

/*
 * GEN_INT_STATUS: "each field may be used for polling, even if not enabled to
 * generate an interrupt" (RRG, p. 8-4).  An enable alone is no event.
 */
static void test_crtc_events(void)
{
    const int64_t frame = 1000000000 / 60;
    QTestState *qts = r128_start();
    uint32_t v;

    show(qts, 6);                           /* 21 lines, 16 displayed */
    wr(qts, CRTC_V_SYNC_STRT_WID, 1 << 16 | (18 - 1));
    wr(qts, CRTC_VLINE_CRNT_VLINE, 5);
    wr(qts, CRTC_GUI_TRIG_VLINE, 7 << 16 | 4);
    g_assert_cmphex(rd(qts, CRTC_VLINE_CRNT_VLINE) & 0xffff, ==, 5);
    /* To the start of a frame, then to the middle of its line 2. */
    qtest_clock_step(qts, frame - qtest_clock_step(qts, 1) % frame);
    qtest_clock_step(qts, frame * 5 / 42);
    wr(qts, GEN_INT_STATUS, 7);
    wr(qts, CRTC_STATUS, 2);
    wr(qts, GEN_INT_CNTL, 7);
    g_assert_cmphex(rd(qts, GEN_INT_STATUS) & 7, ==, 0);
    wr(qts, GEN_INT_CNTL, 0);
    v = rd(qts, CRTC_STATUS);
    g_assert_cmphex(v & 7, ==, 0);
    g_assert_cmphex(rd(qts, CRTC_GUI_TRIG_VLINE), ==, 0x00070004);

    qtest_clock_step(qts, frame * 3 / 21);              /* line 5 */
    g_assert_cmphex(rd(qts, GEN_INT_STATUS) & 7, ==, 2);
    g_assert_cmphex(rd(qts, CRTC_GUI_TRIG_VLINE), ==, 0x80070004);
    g_assert_cmphex(rd(qts, CRTC_VLINE_CRNT_VLINE), ==, 0x00050005);
    g_assert_cmphex(rd(qts, CRTC_STATUS), ==, v | 4);
    qtest_clock_step(qts, frame * 11 / 21);             /* line 16 */
    g_assert_cmphex(rd(qts, GEN_INT_STATUS) & 7, ==, 3);
    g_assert_cmphex(rd(qts, CRTC_STATUS), ==, v | 3);
    qtest_clock_step(qts, frame * 2 / 21);              /* line 18 */
    g_assert_cmphex(rd(qts, GEN_INT_STATUS) & 7, ==, 7);
    qtest_writeb(qts, MMIO + GEN_INT_STATUS, 5);
    g_assert_cmphex(qtest_readb(qts, MMIO + GEN_INT_STATUS), ==, 2);
    wr(qts, CRTC_STATUS, 2);
    g_assert_cmphex(rd(qts, CRTC_STATUS), ==, v | 1);
    qtest_clock_step(qts, frame * 5 / 21);              /* the next frame */
    g_assert_cmphex(rd(qts, CRTC_STATUS), ==, v ^ 8);
    g_assert_cmphex(rd(qts, GEN_INT_STATUS) & 7, ==, 2);
    qtest_quit(qts);
}

/* The CRTC's pixel width and size act when they are written (RRG, 6-1). */
static void test_mode_change(void)
{
    QTestState *qts = r128_start();
    g_autofree uint8_t *p32 = NULL, *p16 = NULL, *small = NULL;
    unsigned w, h;

    show(qts, 6);
    p32 = screen(qts, &w, &h);
    g_assert_cmpuint(w, ==, 64);
    g_assert_cmpuint(h, ==, 16);
    g_assert_cmphex(p32[0], ==, BG >> 16);
    wr(qts, CRTC_GEN_CNTL, 0x03000400);
    p16 = screen(qts, &w, &h);
    g_assert_cmphex(p16[0], ==, 0x21);      /* 2030h as RGB 565 */
    g_assert_cmphex(p16[2], ==, 0x84);
    wr(qts, CRTC_V_TOTAL_DISP, (8 - 1) << 16 | 20);
    qtest_writeb(qts, MMIO + CRTC_H_TOTAL_DISP + 2, 32 / 8 - 1);
    g_assert_cmphex(rd(qts, CRTC_H_TOTAL_DISP), ==, 3 << 16 | 100);
    small = screen(qts, &w, &h);
    g_assert_cmpuint(w, ==, 32);
    g_assert_cmpuint(h, ==, 8);
    qtest_quit(qts);
}

/*
 * The overlay: a 4x2 picture in YUY2 at its own size in a window at (20, 5),
 * shown where the graphics pixels have the key colour.
 */
static void test_overlay(void)
{
    static const struct {
        uint16_t reg;
        uint32_t value;
    } setup[] = {
        { 0x0400, YX(5, 20) }, { 0x0404, YX(6, 23) },
        { 0x0424, 1u << 20 },                       /* V_INC */
        { 0x0428, 2u << 20 }, { 0x042c, 2u << 20 }, /* V_ACCUM_INIT */
        { 0x0430, 1u << 16 | 0xfff }, { 0x0434, 0 },
        { 0x0440, TEXTURE }, { 0x0460, 64 },        /* VID_BUF0, PITCH0 */
        { 0x0480, 0x08001000 },                     /* H_INC: UV, Y */
        { 0x0484, 1 | 1 << 8 },                     /* STEP_BY */
        { 0x0488, 3u << 28 }, { 0x048c, 3u << 28 }, /* H_ACCUM_INIT */
        { 0x0494, 3 }, { 0x0498, 1 }, { 0x049c, 1 },
        { 0x04a0, 0xf },                            /* FILTER_CNTL */
        { 0x04e0, 0x00101000 },                     /* COLOUR_CNTL */
        { 0x04ec, BG }, { 0x04f0, 0x00ffffff },
        { 0x04f4, 1u | 5u << 4 | 1u << 8 },         /* KEY_CNTL */
        { 0x0420, 0x41000b00 },                     /* enable, YUY2 */
    };
    QTestState *qts = r128_start();
    g_autofree uint8_t *p = NULL, *off = NULL;
    unsigned w, h;

    show(qts, 6);
    qtest_writel(qts, FB + SURF + (5 * PITCH + 22) * 4, A);
    qtest_writel(qts, FB + TEXTURE, 0x80eb8010);            /* black, white */
    qtest_writel(qts, FB + TEXTURE + 4, 0x80108010);
    qtest_writel(qts, FB + TEXTURE + 64, 0xf0515a51);       /* red */
    qtest_writel(qts, FB + TEXTURE + 68, 0xf0515a51);
    for (unsigned i = 0; i < ARRAY_SIZE(setup); i++) {
        wr(qts, setup[i].reg, setup[i].value);
    }
    qtest_clock_step(qts, 20 * 1000 * 1000);
    p = screen(qts, &w, &h);
    g_assert_cmphex(p[(5 * w + 19) * 3], ==, BG >> 16);
    g_assert_cmphex(p[(5 * w + 20) * 3], ==, 0);
    g_assert_cmphex(p[(5 * w + 21) * 3], ==, 0xf6);   /* 9 * 235 / 8 - 18 */
    g_assert_cmphex(p[(5 * w + 22) * 3], ==, A >> 16);
    g_assert_cmphex(p[(5 * w + 23) * 3], ==, 0);
    g_assert_cmphex(p[(5 * w + 24) * 3], ==, BG >> 16);
    g_assert_cmphex(p[(6 * w + 22) * 3], ==, 0xff);
    g_assert_cmphex(p[(6 * w + 22) * 3 + 1], ==, 0);
    g_assert_cmphex(p[(7 * w + 22) * 3], ==, BG >> 16);

    wr(qts, 0x0420, 0);
    off = screen(qts, &w, &h);
    g_assert_cmphex(off[(5 * w + 21) * 3], ==, BG >> 16);
    qtest_quit(qts);
}

/* GPIO_MONID drives the lines low with the enables, bits 18 SCL, 17 SDA. */
static bool r128_ddc(void *opaque, bool scl, bool sda)
{
    wr(opaque, 0x0068, 1u << 25 | (scl ? 0 : 1u << 18) | (sda ? 0 : 1u << 17));
    return rd(opaque, 0x0068) & 1u << 9;
}

static void test_monitor_edid(void)
{
    QTestState *qts = r128_start();

    ia64_ddc_check_analog(r128_ddc, qts);
    qtest_quit(qts);
}

/* CRTC_OFFSET_LOCK holds the displayed address (RRG, p. 6-10). */
static void test_offset_lock(void)
{
    QTestState *qts = r128_start();
    g_autofree uint8_t *held = NULL, *moved = NULL;
    unsigned w, h;

    show(qts, 6);
    qtest_writel(qts, FB + SURF + 0x1000, A);
    wr(qts, CRTC_OFFSET, 0xfe000000 | (SURF + 0x1007));
    g_assert_cmphex(rd(qts, CRTC_OFFSET), ==, 0xc0000000 | (SURF + 0x1000));
    held = screen(qts, &w, &h);
    g_assert_cmphex(held[0], ==, BG >> 16);
    wr(qts, CRTC_OFFSET, SURF + 0x1000);
    g_assert_cmphex(rd(qts, CRTC_OFFSET), ==, SURF + 0x1000);
    moved = screen(qts, &w, &h);
    g_assert_cmphex(moved[0], ==, A >> 16);
    qtest_quit(qts);
}

/* PALETTE_INDEX and PALETTE_DATA, access 8/16/32 (RRG, 6-39 and 6-40). */
static void test_palette_access(void)
{
    QTestState *qts = r128_start();

    wr(qts, PALETTE_INDEX, 0x00200010);
    g_assert_cmphex(rd(qts, PALETTE_INDEX), ==, 0x00200010);
    wr(qts, PALETTE_DATA, 0x00112233);
    g_assert_cmphex(qtest_readb(qts, MMIO + PALETTE_INDEX), ==, 0x11);
    g_assert_cmphex(qtest_readb(qts, MMIO + PALETTE_INDEX + 2), ==, 0x20);
    qtest_writeb(qts, MMIO + PALETTE_INDEX, 0x10);
    qtest_writeb(qts, MMIO + PALETTE_DATA + 2, 0x44);
    qtest_writeb(qts, MMIO + PALETTE_INDEX, 0x10);
    qtest_writeb(qts, MMIO + PALETTE_DATA + 1, 0x55);
    qtest_writew(qts, MMIO + PALETTE_INDEX + 2, 0x10);
    g_assert_cmphex(rd(qts, PALETTE_DATA), ==, 0x00445533);
    g_assert_cmphex(rd(qts, PALETTE_INDEX), ==, 0x00110011);
    qtest_quit(qts);
}

/* MM_INDEX bit 31: MM_DATA is the frame buffer, on the screen as well. */
static void test_indexed_memory(void)
{
    QTestState *qts = r128_start();
    g_autofree uint8_t *before = NULL, *after = NULL;
    unsigned w, h;

    show(qts, 4);                           /* a converted picture */
    before = screen(qts, &w, &h);
    g_assert_cmphex(before[0], ==, 0x21);
    wr(qts, MM_INDEX, 0x80000000 | SURF);
    wr(qts, MM_DATA, A);
    after = screen(qts, &w, &h);
    g_assert_cmphex(after[0], ==, 0x52);    /* 55CCh as RGB 565 */
    g_assert_cmphex(px(qts, 0, 0), ==, A);
    qtest_quit(qts);
}

/* DP_DATATYPE bit 29 swaps the host's 16 and 32-bit pixels (RRG, p. 7-36). */
static void test_host_big_endian(void)
{
    QTestState *qts = r128_start();
    const uint32_t gmc = (GMC_COPY & ~GMC_SRC_MEM) | GMC_SRC_HOST;

    wr(qts, DP_DATATYPE, 1u << 29);
    wr(qts, DP_GUI_MASTER_CNTL, gmc);
    g_assert_cmphex(rd(qts, DP_DATATYPE) & (1u << 29), ==, 1u << 29);
    wr(qts, DST_Y_X, 0);
    wr(qts, DST_HEIGHT_WIDTH, YX(1, 4));
    wr(qts, 0x17c0, 0x11223344);
    wr(qts, 0x17c4, 0x55667788);
    wr(qts, 0x17c8, 0x99aabbcc);
    wr(qts, 0x17cc, 0xddeeff00);
    g_assert_cmphex(px(qts, 0, 0), ==, 0x44332211);
    g_assert_cmphex(px(qts, 3, 0), ==, 0x00ffeedd);
    wr(qts, DP_GUI_MASTER_CNTL, (gmc & ~GMC_DST(15)) | GMC_DST(4));
    wr(qts, DST_HEIGHT_WIDTH, YX(1, 8));
    wr(qts, 0x17c0, 0x11223344);
    wr(qts, 0x17c4, 0x55667788);
    wr(qts, 0x17c8, 0x99aabbcc);
    wr(qts, 0x17cc, 0xddeeff00);
    g_assert_cmphex(px(qts, 0, 0), ==, 0x22114433);
    qtest_quit(qts);
}

/* PCI_GART_PAGE bit 0, PCI_GART_DIS: AGP_BASE instead of the table. */
static void test_gart_disable(void)
{
    const uint32_t table = 0x04000000, page = 0x04010000;
    QTestState *qts = r128_start();

    enable_bus_master(qts);
    qtest_writel(qts, table, page);
    wr(qts, 0x0170, page + 0x10000);
    wr(qts, PCI_GART_PAGE, table | 1);
    RUN_AT(qts, page + 0x10000, 0x02000000, P3(0x9a, 5),
        GMC_FILL | GMC_DST_POC, (PITCH / 8) << 21 | SURF >> 5, A, 0, YX(1, 1));
    PICTURE(qts, "#.");
    wr(qts, PCI_GART_PAGE, table);
    RUN_AT(qts, page, 0x02000000, P3(0x9a, 5),
        GMC_FILL | GMC_DST_POC, (PITCH / 8) << 21 | SURF >> 5, B, 0, YX(1, 1));
    PICTURE(qts, "o.");
    qtest_quit(qts);
}

/* The defaults of the registers, and the configuration space (RRG, 4-2). */
static void test_reset_values(void)
{
    static const struct {
        uint32_t reg, gl, pro;
    } regs[] = {
        { 0x0030, 0x880f4f41, 0x880f4f41 },     /* BUS_CNTL */
        { CRTC_GEN_CNTL, 0x04000000, 0x04000000 },
        { CRTC_EXT_CNTL, 0x00200000, 0x00200000 },
        { 0x0058, 0xff000000, 0xff00008a },     /* DAC_CNTL, a CRT there */
        { 0x0140, 0x08000000, 0x08000300 },     /* MEM_CNTL */
        { 0x0144, 0x0000d67f, 0x0000d67f },     /* EXT_MEM_CNTL */
        { 0x0154, 0x00000000, 0x3fffffff },     /* MEM_INIT_LAT_TIMER */
        { 0x016c, 0x00000000, 0x08180616 },     /* PAD_CTLR_UPDATE */
        { 0x0174, 0x00f00000, 0x00700000 },     /* AGP_CNTL */
        { PCI_GART_PAGE, 0x00000001, 0x00000001 },
        { 0x0b00, 0x00000153, 0x00000131 },     /* SURFACE_DELAY */
        { CONFIG_REG_1_BASE, MMIO + 0x2000, MMIO + 0x2000 },
        { 0x0f04, 0x02b00087, 0x02b00087 },     /* COMMAND, STATUS */
        { 0x0f3c, 0x000801ff, 0x000801ff },     /* INTERRUPT_LINE, MIN_GRANT */
        { 0x0f50, 0x00105c02, 0x00205c02 },     /* CAPABILITIES_ID */
        { 0x0f5c, 0x02010001, 0x02020001 },     /* PMI_CAP_ID, PMI_PMC */
    };

    for (int pro = 0; pro < 2; pro++) {
        QTestState *qts = ia64_sdv_start("-machine 460gx%s -m 256M -S",
                                          pro ? ",vga=rage128" : "");

        g_assert_cmphex(rd(qts, 0x0f00), ==, pro ? 0x50461002 : 0x52461002);
        for (int i = 0; i < ARRAY_SIZE(regs); i++) {
            uint32_t mask = regs[i].reg == 0x0f04 ? 0xffff0080 : 0xffffffff;

            g_test_message("register %04xh", regs[i].reg);
            g_assert_cmphex(rd(qts, regs[i].reg) & mask, ==,
                            (pro ? regs[i].pro : regs[i].gl) & mask);
        }
        /* CONFIG_CNTL: CFG_ATI_REV_ID and the reserved bits do not store. */
        wr(qts, CONFIG_CNTL, 0xffffffe0);
        g_assert_cmphex(rd(qts, CONFIG_CNTL), ==, 0x00000300);
        qtest_quit(qts);
    }
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    if (!qtest_has_machine("460gx")) {
        g_test_skip("no 460gx machine");
        return g_test_run();
    }
    qtest_add_func("/ati-r128/bres-line", test_bres_line);
    qtest_add_func("/ati-r128/pen", test_pen);
    qtest_add_func("/ati-r128/polyline-rop", test_polyline_rop);
    qtest_add_func("/ati-r128/trapezoid", test_trapezoid);
    qtest_add_func("/ati-r128/hostdata-chars", test_hostdata_chars);
    qtest_add_func("/ati-r128/hostdata-formats", test_hostdata_formats);
    qtest_add_func("/ati-r128/brushes", test_brushes);
    qtest_add_func("/ati-r128/settings", test_settings);
    qtest_add_func("/ati-r128/signed-corners", test_signed_corners);
    qtest_add_func("/ati-r128/polyscanlines", test_polyscanlines);
    qtest_add_func("/ati-r128/write-mask", test_write_mask);
    qtest_add_func("/ati-r128/color-compare", test_color_compare);
    qtest_add_func("/ati-r128/gui-master-side-effects",
                   test_gui_master_side_effects);
    qtest_add_func("/ati-r128/dither", test_dither);
    qtest_add_func("/ati-r128/memory-registers", test_memory_registers);
    qtest_add_func("/ati-r128/scale-formats", test_scale_formats);
    qtest_add_func("/ati-r128/scale-datapath", test_scale_datapath);
    qtest_add_func("/ati-r128/3d-primitives", test_3d_primitives);
    qtest_add_func("/ati-r128/3d-indexed", test_3d_indexed);
    qtest_add_func("/ati-r128/agp-surface", test_agp_surface);
    qtest_add_func("/ati-r128/double-scan", test_double_scan);
    qtest_add_func("/ati-r128/second-aperture", test_second_aperture);
    qtest_add_func("/ati-r128/crtc-events", test_crtc_events);
    qtest_add_func("/ati-r128/mode-change", test_mode_change);
    qtest_add_func("/ati-r128/overlay", test_overlay);
    qtest_add_func("/ati-r128/monitor-edid", test_monitor_edid);
    qtest_add_func("/ati-r128/offset-lock", test_offset_lock);
    qtest_add_func("/ati-r128/palette-access", test_palette_access);
    qtest_add_func("/ati-r128/indexed-memory", test_indexed_memory);
    qtest_add_func("/ati-r128/host-big-endian", test_host_big_endian);
    qtest_add_func("/ati-r128/gart-disable", test_gart_disable);
    qtest_add_func("/ati-r128/reset-values", test_reset_values);
    return g_test_run();
}
