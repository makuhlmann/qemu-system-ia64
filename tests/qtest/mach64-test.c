/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QTest cases for the ATI mach64 (Rage XL).  The expected values and pictures
 * follow the RAGE XL Register Reference Guide (RRG-C04300-C,
 * "RRG") and the RAGE PRO Programmer's Guide ("PRG").
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "ia64-sdv-cfg.h"
#include "libqtest.h"

#define MMIO                    0xf5000400ULL
#define FB                      0xf0000000ULL
/* Where the tests draw, and where they keep a source. */
#define SURF                    0x100000
#define SRC                     0x200000
#define PITCH                   64

#define CRTC_H_TOTAL_DISP       0x00
#define CRTC_V_TOTAL_DISP       0x02
#define CRTC_V_SYNC_STRT_WID    0x03
#define CRTC_VLINE_CRNT_VLINE   0x04
#define CRTC_OFF_PITCH          0x05
#define CRTC_INT_CNTL           0x06
#define CRTC_GEN_CNTL           0x07
#define CLOCK_CNTL              0x24
#define BUS_CNTL                0x28
#define DAC_REGS                0x30
#define DAC_CNTL                0x31
#define GEN_TEST_CNTL           0x34
#define CONFIG_CNTL             0x37
#define CONFIG_CHIP_ID          0x38
#define CONFIG_STAT0            0x39
#define DST_OFF_PITCH           0x40
#define DST_X                   0x41
#define DST_Y                   0x42
#define DST_Y_X                 0x43
#define DST_WIDTH               0x44
#define DST_HEIGHT              0x45
#define DST_HEIGHT_WIDTH        0x46
#define DST_BRES_LNTH           0x48
#define DST_BRES_ERR            0x49
#define DST_BRES_INC            0x4a
#define DST_BRES_DEC            0x4b
#define DST_CNTL                0x4c
#define TRAIL_BRES_ERR          0x4e
#define TRAIL_BRES_INC          0x4f
#define TRAIL_BRES_DEC          0x50
#define LEAD_BRES_LNTH          0x51
#define SRC_OFF_PITCH           0x60
#define SRC_X                   0x61
#define SRC_Y                   0x62
#define SRC_Y_X                 0x63
#define SRC_WIDTH1              0x64
#define SRC_Y_X_START           0x69
#define SRC_CNTL                0x6d
#define HOST_DATA0              0x80
#define HOST_CNTL               0x90
#define PAT_REG0                0xa0
#define PAT_REG1                0xa1
#define PAT_CNTL                0xa2
#define SC_LEFT                 0xa8
#define SC_RIGHT                0xa9
#define SC_LEFT_RIGHT           0xaa
#define SC_TOP                  0xab
#define SC_BOTTOM               0xac
#define SC_TOP_BOTTOM           0xad
#define USR1_DST_OFF_PITCH      0xae
#define USR2_DST_OFF_PITCH      0xaf
#define DP_BKGD_CLR             0xb0
#define DP_FRGD_CLR             0xb1
#define DP_WRITE_MASK           0xb2
#define DP_PIX_WIDTH            0xb4
#define DP_MIX                  0xb5
#define DP_SRC                  0xb6
#define DP_FRGD_CLR_MIX         0xb7
#define DP_FRGD_BKGD_CLR        0xb8
#define USR_DST_PITCH           0xbc
#define DP_SET_GUI_ENGINE2      0xbe
#define DP_SET_GUI_ENGINE       0xbf
#define CLR_CMP_CLR             0xc0
#define CLR_CMP_MSK             0xc1
#define CLR_CMP_CNTL            0xc2

/* DST_CNTL */
#define X_DIR                   0x000001
#define Y_DIR                   0x000002
#define Y_MAJOR                 0x000004
#define LAST_PEL                0x000020
#define POLYGON                 0x000040
#define BRES_SIGN               0x000800
#define RTEDGE_DIS              0x001000
#define TRAIL_X_DIR             0x002000
#define TRAP_FILL_DIR           0x004000
#define BRES_SIGN_AUTO          0x020000
#define SUB_PIX_ON              0x100000

/* DP_SRC */
#define FRGD_IS_BKGD_CLR        0x00000
#define FRGD_IS_CLR             0x00100
#define FRGD_IS_HOST            0x00200
#define FRGD_IS_BLIT            0x00300
#define FRGD_IS_PATTERN         0x00400
#define BKGD_IS_FRGD_CLR        0x00001
#define MONO_IS_PATTERN         0x10000
#define MONO_IS_HOST            0x20000
#define MONO_IS_BLIT            0x30000

/* SRC_CNTL */
#define SRC_LINEAR              0x0004
#define SRC_BYTE_ALIGN          0x0008
#define SRC_LINE_X_DIR          0x0010
#define SRC_BRUSH               0x0020
#define SRC_BRUSH_LOADED        0x1000

/* The colours of the pictures. */
#define BG                      0x11
#define A                       0xaa
#define B                       0x55

#define YX(y, x)                (((uint32_t)(x) & 0xffff) << 16 | \
                                 ((uint32_t)(y) & 0xffff))
#define HW(h, w)                YX(h, w)
#define OFF_PITCH(offset, px)   ((uint32_t)((px) / 8) << 22 | (offset) / 8)

static void wr(QTestState *qts, unsigned reg, uint32_t val)
{
    qtest_writel(qts, MMIO + reg * 4, val);
}

static uint32_t rd(QTestState *qts, unsigned reg)
{
    return qtest_readl(qts, MMIO + reg * 4);
}

static void clear(QTestState *qts)
{
    g_autofree uint8_t *bg = g_malloc(32 * PITCH);

    memset(bg, BG, 32 * PITCH);
    qtest_memwrite(qts, FB + SURF, bg, 32 * PITCH);
}

/* An 8 bpp surface, drawn on to the right and down in colour A. */
static void setup(QTestState *qts)
{
    wr(qts, DP_PIX_WIDTH, 0x00000202);
    wr(qts, DP_WRITE_MASK, 0xffffffff);
    wr(qts, DP_MIX, 0x00070007);
    wr(qts, DP_SRC, FRGD_IS_CLR);
    wr(qts, DP_FRGD_CLR, A);
    wr(qts, DP_BKGD_CLR, B);
    wr(qts, CLR_CMP_CNTL, 0);
    wr(qts, SC_LEFT_RIGHT, 0x1fff0000);
    wr(qts, SC_TOP_BOTTOM, 0x3fff0000);
    wr(qts, DST_CNTL, X_DIR | Y_DIR);
    wr(qts, SRC_CNTL, 0);
    wr(qts, PAT_CNTL, 0);
    wr(qts, HOST_CNTL, 0);
    wr(qts, DST_OFF_PITCH, OFF_PITCH(SURF, PITCH));
    wr(qts, SRC_OFF_PITCH, OFF_PITCH(SRC, PITCH));
    wr(qts, SRC_Y_X, 0);
    wr(qts, SRC_WIDTH1, 32);
}

static QTestState *m64_start(void)
{
    QTestState *qts = ia64_sdv_start("-machine 460gx,vga=mach64 -m 256M -S");

    setup(qts);
    clear(qts);
    return qts;
}

static void fill(QTestState *qts, uint32_t yx, uint32_t hw)
{
    wr(qts, DST_Y_X, yx);
    wr(qts, DST_HEIGHT_WIDTH, hw);
}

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
            uint8_t v = qtest_readb(qts, FB + SURF + y * PITCH + x);

            g_string_append_c(got, v == BG ? '.' : v == A ? '#' :
                                   v == B ? 'o' : '?');
        }
        g_assert_cmpstr(got->str, ==, rows[y]);
    }
    clear(qts);
}

#define PICTURE(qts, ...) \
    check_picture(qts, (const char *const []) { __VA_ARGS__, NULL })

/* The end of a line from DST_Y_X: large steps along its axis, small across. */
static void line_to(QTestState *qts, uint32_t cntl, int large, int small)
{
    wr(qts, DST_CNTL, cntl);
    wr(qts, DST_BRES_ERR, 2 * small - large);
    wr(qts, DST_BRES_INC, 2 * small);
    wr(qts, DST_BRES_DEC, 2 * small - 2 * large);
    wr(qts, DST_BRES_LNTH, large + 1);
}

/*
 * DST_BRES_LNTH is "the number of pixels that will be drawn when DST_LAST_PEL
 * is set" (RRG 5-4), and "the final DST_X, DST_Y rest on the last pixel of the
 * line" (PRG 6.2.4).
 */
static void test_line(void)
{
    QTestState *qts = m64_start();

    wr(qts, DST_Y_X, YX(1, 1));
    line_to(qts, X_DIR | Y_DIR | LAST_PEL, 7, 3);
    g_assert_cmphex(rd(qts, DST_Y_X), ==, YX(4, 8));
    PICTURE(qts, "..........",
                 ".##.......",
                 "...##.....",
                 ".....##...",
                 ".......##.");
    wr(qts, DST_Y_X, YX(1, 1));
    line_to(qts, X_DIR | Y_DIR, 7, 3);
    g_assert_cmphex(rd(qts, DST_Y_X), ==, YX(4, 8));
    PICTURE(qts, "..........",
                 ".##.......",
                 "...##.....",
                 ".....##...",
                 ".......#..");

    /* An XOR polyline inverts each joint once. */
    wr(qts, DP_MIX, 0x00050005);
    wr(qts, DP_FRGD_CLR, BG ^ A);
    wr(qts, DST_Y_X, YX(1, 1));
    line_to(qts, X_DIR | Y_DIR, 3, 0);
    line_to(qts, X_DIR | Y_DIR | Y_MAJOR | LAST_PEL, 3, 0);
    PICTURE(qts, "......",
                 ".####.",
                 "....#.",
                 "....#.",
                 "....#.");
    qtest_quit(qts);
}

/* An error term of 0: DST_BRES_SIGN and BRES_SIGN_AUTO (RRG 5-5, 5-6). */
static void test_line_zero_error(void)
{
    QTestState *qts = m64_start();

    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL, 2, 1);
    PICTURE(qts, "#..", ".##");
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL | BRES_SIGN, 2, 1);
    PICTURE(qts, "##.", "..#");
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL | BRES_SIGN_AUTO, 2, 1);
    PICTURE(qts, "##.", "..#");
    wr(qts, DST_Y_X, YX(1, 0));
    line_to(qts, X_DIR | LAST_PEL | BRES_SIGN_AUTO | BRES_SIGN, 2, 1);
    PICTURE(qts, ".##", "#..");
    qtest_quit(qts);
}

/* Bits 31 and 15 of DST_BRES_LNTH, and its second address (RRG 5-3, 5-4). */
static void test_bres_lnth(void)
{
    QTestState *qts = m64_start();

    wr(qts, DST_Y_X, YX(1, 1));
    wr(qts, DST_BRES_ERR, -1);
    wr(qts, DST_BRES_INC, 0);
    wr(qts, DST_BRES_DEC, 0);
    wr(qts, DST_CNTL, X_DIR | Y_DIR | LAST_PEL);
    wr(qts, DST_BRES_LNTH, BIT(31) | 9 << 16 | 5);
    g_assert_cmphex(rd(qts, DST_HEIGHT_WIDTH), ==, HW(9, 5));
    PICTURE(qts, ".......", ".......");
    wr(qts, LEAD_BRES_LNTH, 3);
    PICTURE(qts, ".......", ".###...");

    /* An upright leading edge, and a trailing one that goes to the right. */
    wr(qts, DST_CNTL, X_DIR | Y_DIR | TRAIL_X_DIR | TRAP_FILL_DIR);
    wr(qts, TRAIL_BRES_ERR, 0);
    wr(qts, TRAIL_BRES_INC, 0);
    wr(qts, TRAIL_BRES_DEC, 0);
    wr(qts, DST_Y_X, YX(1, 1));
    wr(qts, DST_BRES_LNTH, BIT(31) | 4 << 16 | BIT(15) | 4);
    g_assert_cmphex(rd(qts, DST_Y_X), ==, YX(5, 1));
    /* Without bit 31 the trailing edge goes on from where it is. */
    wr(qts, DST_BRES_LNTH, 1 << 16 | BIT(15) | 2);
    PICTURE(qts, "..........",
                 ".###......",
                 ".####.....",
                 ".#####....",
                 ".######...",
                 ".#######..",
                 ".########.",
                 "..........");

    /* Two bits of sub-pixel position: from 1.75 to 4.5, two lines. */
    wr(qts, DST_CNTL, X_DIR | Y_DIR | TRAIL_X_DIR | TRAP_FILL_DIR |
                      SUB_PIX_ON);
    wr(qts, TRAIL_BRES_ERR, -1);
    wr(qts, DST_Y_X, YX(0, 7));
    wr(qts, DST_BRES_LNTH, BIT(31) | 18 << 16 | BIT(15) | 8);
    PICTURE(qts, "..##..", "..##..", "......");
    qtest_quit(qts);
}

/* "All sources" serve a line as well (PRG 6.3.3.2). */
static void test_line_sources(void)
{
    static const uint8_t blit[] = { A, B, B, A, A };
    QTestState *qts = m64_start();

    wr(qts, PAT_CNTL, 1);
    wr(qts, PAT_REG0, 0x000000cc);
    wr(qts, DP_SRC, MONO_IS_PATTERN | FRGD_IS_CLR);
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL, 9, 0);
    PICTURE(qts, "##oo##oo##.");
    wr(qts, DP_MIX, 0x00070003);
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL, 9, 0);
    PICTURE(qts, "##..##..##.");

    wr(qts, DP_MIX, 0x00070007);
    wr(qts, DP_SRC, MONO_IS_HOST | FRGD_IS_CLR);
    wr(qts, DST_Y_X, YX(0, 7));
    line_to(qts, Y_DIR | LAST_PEL, 7, 0);
    PICTURE(qts, "........");
    wr(qts, HOST_DATA0, 0x000000b1);
    g_assert_cmphex(rd(qts, DST_Y_X), ==, 0);
    /* "Consumption for line draws is the same as for left-to-right". */
    PICTURE(qts, "#ooo##o#");

    /* The source of a line stays in its row, and goes by SRC_LINE_X_DIR. */
    qtest_memwrite(qts, FB + SRC, blit, sizeof(blit));
    wr(qts, DP_SRC, FRGD_IS_BLIT);
    wr(qts, SRC_CNTL, SRC_LINE_X_DIR);
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL, 3, 3);
    PICTURE(qts, "#...", ".o..", "..o.", "...#");
    wr(qts, SRC_CNTL, 0);
    wr(qts, SRC_Y_X, YX(0, 4));
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL, 3, 3);
    PICTURE(qts, "#...", ".#..", "..o.", "...o");
    qtest_quit(qts);
}

/* The outline in 1 bpp and the fill of a polygon, as in PRG 7.2. */
static void test_polygon(void)
{
    static const uint8_t outline[] = { 0, 0x14, 0x22, 0x41, 0 };
    QTestState *qts = m64_start();
    unsigned y;

    wr(qts, DP_PIX_WIDTH, 0);
    wr(qts, DST_OFF_PITCH, OFF_PITCH(SRC, 64));
    wr(qts, DP_MIX, 0x00010001);
    fill(qts, 0, HW(8, 64));
    wr(qts, DP_MIX, 0x00050005);
    wr(qts, DP_FRGD_CLR, 0xffffffff);
    /* A triangle: its peak, where two edges start, cancels itself. */
    wr(qts, DST_Y_X, YX(0, 4));
    line_to(qts, X_DIR | Y_DIR | Y_MAJOR | POLYGON, 4, 4);
    wr(qts, DST_Y_X, YX(0, 4));
    line_to(qts, Y_DIR | Y_MAJOR | POLYGON, 4, 4);
    wr(qts, DST_Y_X, YX(4, 0));
    line_to(qts, X_DIR | Y_DIR | POLYGON, 8, 0);
    for (y = 0; y < ARRAY_SIZE(outline); y++) {
        g_assert_cmphex(qtest_readb(qts, FB + SRC + y * 8), ==, outline[y]);
        g_assert_cmphex(qtest_readb(qts, FB + SRC + y * 8 + 1), ==, 0);
    }

    setup(qts);
    wr(qts, DP_PIX_WIDTH, 0x00000002);
    wr(qts, SRC_OFF_PITCH, OFF_PITCH(SRC, 64));
    wr(qts, SRC_WIDTH1, 9);
    wr(qts, DST_CNTL, X_DIR | Y_DIR | POLYGON);
    fill(qts, YX(1, 1), HW(5, 9));
    PICTURE(qts, "...........",
                 "...........",
                 "....###....",
                 "...#####...",
                 "..#######..",
                 "...........");
    wr(qts, DST_CNTL, X_DIR | Y_DIR | POLYGON | RTEDGE_DIS);
    fill(qts, YX(1, 1), HW(5, 9));
    PICTURE(qts, "...........",
                 "...........",
                 "....##.....",
                 "...####....",
                 "..######...",
                 "...........");

    /* An outline left of the scissor goes onto its edge. */
    wr(qts, SC_LEFT_RIGHT, 0x1fff0002);
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | Y_MAJOR | POLYGON, 3, 3);
    PICTURE(qts, "..#...", "..#...", "..#...", "......");
    qtest_quit(qts);
}

/* DP_MONO_SRC = 3, the example of PRG 6.3.3.1. */
static void test_mono_blit(void)
{
    static const uint8_t bits[2][2] = { { 0x15, 0xa0 }, { 0x1f, 0xe0 } };
    QTestState *qts = m64_start();

    qtest_memwrite(qts, FB + SRC + 8, bits[0], 2);
    qtest_memwrite(qts, FB + SRC + 16, bits[1], 2);
    wr(qts, DP_PIX_WIDTH, 0x00000002);
    wr(qts, DP_SRC, MONO_IS_BLIT | FRGD_IS_CLR);
    wr(qts, SRC_Y_X, YX(1, 3));
    wr(qts, SRC_WIDTH1, 8);
    fill(qts, YX(0, 1), HW(2, 8));
    PICTURE(qts, ".#o#o##o#.", ".########.", "..........");
    wr(qts, DP_PIX_WIDTH, 0x01000002);          /* DP_BYTE_PIX_ORDER */
    fill(qts, 0, HW(1, 8));
    PICTURE(qts, "o#oooooo.");
    qtest_quit(qts);
}

/*
 * SRC_LINEAR_EN "enables the source to be advanced linearly in memory", from
 * SRC_OFFSET, and SRC_BYTE_ALIGN starts each row of it at a byte (RRG 5-21).
 */
static void test_linear_source(void)
{
    static const uint8_t bits[] = { 0xa5, 0xc0, 0x0f, 0x00 };
    QTestState *qts = m64_start();
    uint8_t brush[64];
    unsigned i;

    for (i = 0; i < 30; i++) {
        qtest_writeb(qts, FB + SRC + i, i % 3 ? B : A);
    }
    wr(qts, DP_SRC, FRGD_IS_BLIT);
    wr(qts, SRC_CNTL, SRC_LINEAR);
    wr(qts, SRC_Y_X, YX(3, 5));                 /* ignored */
    fill(qts, 0, HW(3, 10));
    PICTURE(qts, "#oo#oo#oo#.", "oo#oo#oo#o.", "o#oo#oo#oo.");

    qtest_memwrite(qts, FB + SRC, bits, sizeof(bits));
    wr(qts, DP_PIX_WIDTH, 0x00000002);
    wr(qts, DP_SRC, MONO_IS_BLIT | FRGD_IS_CLR);
    fill(qts, 0, HW(2, 10));
    PICTURE(qts, "#o#oo#o###.", "oooooooooo.");
    wr(qts, SRC_CNTL, SRC_LINEAR | SRC_BYTE_ALIGN);
    fill(qts, 0, HW(2, 10));
    PICTURE(qts, "#o#oo#o###.", "oooo####oo.");

    /* The 8x8x8 brush is aligned to the destination, and may be kept. */
    for (i = 0; i < 64; i++) {
        brush[i] = i % 9 ? B : A;
    }
    qtest_memwrite(qts, FB + SRC, brush, sizeof(brush));
    wr(qts, DP_PIX_WIDTH, 0x00000202);
    wr(qts, DP_SRC, FRGD_IS_BLIT);
    wr(qts, SRC_CNTL, SRC_LINEAR | SRC_BRUSH);
    fill(qts, YX(1, 2), HW(2, 8));
    PICTURE(qts, "...........", "..ooooooo#.", "..#ooooooo.");
    memset(brush, A, sizeof(brush));
    qtest_memwrite(qts, FB + SRC, brush, sizeof(brush));
    wr(qts, SRC_CNTL, SRC_LINEAR | SRC_BRUSH | SRC_BRUSH_LOADED);
    fill(qts, YX(1, 2), HW(1, 8));
    PICTURE(qts, "...........", "..ooooooo#.");
    wr(qts, SRC_CNTL, SRC_LINEAR | SRC_BRUSH);
    fill(qts, YX(1, 2), HW(1, 8));
    PICTURE(qts, "...........", "..########.");
    qtest_quit(qts);
}

/* The colour patterns of PAT_REG0 and PAT_REG1 (RRG Tables 5-4 and 5-5). */
static void test_color_pattern(void)
{
    static const uint8_t p4x2[2][6] = {
        { 0x22, 0x33, 0x44, 0x11, 0x22, 0x33 },
        { 0x66, 0x77, 0x88, 0x55, 0x66, 0x77 },
    };
    static const uint8_t p8x1[] = {
        0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x11,
    };
    QTestState *qts = m64_start();
    uint8_t got[8];

    wr(qts, PAT_REG0, 0x44332211);
    wr(qts, PAT_REG1, 0x88776655);
    wr(qts, DP_SRC, FRGD_IS_PATTERN);
    wr(qts, PAT_CNTL, 2);
    fill(qts, YX(2, 1), HW(2, 6));
    qtest_memread(qts, FB + SURF + 2 * PITCH + 1, got, 6);
    g_assert_cmpmem(got, 6, p4x2[0], 6);
    qtest_memread(qts, FB + SURF + 3 * PITCH + 1, got, 6);
    g_assert_cmpmem(got, 6, p4x2[1], 6);
    wr(qts, PAT_CNTL, 4);
    fill(qts, YX(5, 1), HW(1, 8));
    qtest_memread(qts, FB + SURF + 5 * PITCH + 1, got, 8);
    g_assert_cmpmem(got, 8, p8x1, 8);
    qtest_quit(qts);
}

/* The mono source selects between any two colour sources (PRG 6.2.2). */
static void test_sources(void)
{
    QTestState *qts = m64_start();
    uint8_t row[16];

    wr(qts, DP_SRC, FRGD_IS_BKGD_CLR);
    fill(qts, YX(0, 1), HW(1, 3));
    PICTURE(qts, ".ooo.");

    memset(row, B, sizeof(row));
    qtest_memwrite(qts, FB + SRC, row, sizeof(row));
    wr(qts, PAT_CNTL, 1);
    wr(qts, PAT_REG0, 0x000000f0);
    wr(qts, DP_SRC, MONO_IS_PATTERN | FRGD_IS_BLIT | BKGD_IS_FRGD_CLR);
    fill(qts, 0, HW(1, 8));
    PICTURE(qts, "oooo####.");

    /* A masked copy. */
    wr(qts, DP_SRC, MONO_IS_HOST | FRGD_IS_BLIT);
    wr(qts, DP_MIX, 0x00070003);
    fill(qts, 0, HW(1, 8));
    wr(qts, HOST_DATA0, 0x000000a1);
    PICTURE(qts, "o.o....o.");

    /* Colour host data is spent on each pixel, wherever it goes. */
    wr(qts, PAT_REG0, 0x000000aa);
    wr(qts, DP_PIX_WIDTH, 0x00020202);
    wr(qts, DP_SRC, MONO_IS_PATTERN | FRGD_IS_HOST);
    fill(qts, 0, HW(1, 4));
    wr(qts, HOST_DATA0, 0x0055aa00 | A);
    PICTURE(qts, "#.o..");
    qtest_quit(qts);
}

/* What the masks and the scissor say, 0 and an empty area included. */
static void test_masks(void)
{
    QTestState *qts = m64_start();

    wr(qts, DP_WRITE_MASK, 0);
    fill(qts, 0, HW(1, 4));
    PICTURE(qts, "....");
    wr(qts, DP_WRITE_MASK, 0x0f);
    fill(qts, 0, HW(1, 1));
    g_assert_cmphex(qtest_readb(qts, FB + SURF), ==, (BG & 0xf0) | (A & 0x0f));

    /* With a compare mask of 0 every pixel is equal, and stays. */
    clear(qts);
    wr(qts, DP_WRITE_MASK, 0xffffffff);
    wr(qts, CLR_CMP_CLR, B);
    wr(qts, CLR_CMP_MSK, 0);
    wr(qts, CLR_CMP_CNTL, 5);
    fill(qts, 0, HW(1, 4));
    PICTURE(qts, "....");
    wr(qts, CLR_CMP_CNTL, 0);

    wr(qts, SC_LEFT_RIGHT, 5 << 16 | 10);
    fill(qts, 0, HW(2, 16));
    wr(qts, SC_LEFT_RIGHT, 0x1fff0000);
    wr(qts, SC_TOP_BOTTOM, 0 << 16 | 1);
    fill(qts, 0, HW(2, 16));
    PICTURE(qts, "................", "................");
    qtest_quit(qts);
}

/* The registers that load others (RRG 5-43, 5-44, 5-57). */
static void test_composites(void)
{
    QTestState *qts = m64_start();

    wr(qts, DP_FRGD_BKGD_CLR, 0x12345678);
    g_assert_cmphex(rd(qts, DP_FRGD_CLR), ==, 0x5678);
    g_assert_cmphex(rd(qts, DP_BKGD_CLR), ==, 0x1234);
    wr(qts, DP_FRGD_CLR_MIX, 0x0305abcd);
    g_assert_cmphex(rd(qts, DP_FRGD_CLR), ==, 0xabcd);
    g_assert_cmphex(rd(qts, DP_MIX), ==, 0x00050003);

    /* Host mono to blit and background colour, 8 bpp, pitch 1024. */
    wr(qts, DP_WRITE_MASK, 0);
    wr(qts, DST_CNTL, LAST_PEL);
    wr(qts, CLR_CMP_CNTL, 5);
    wr(qts, DP_SET_GUI_ENGINE2, 0x80000000 | 8 << 27 | 1 << 26 | 2 << 23 |
                                1 << 22 | 3 << 16 | 2 << 14 | 3 << 11 |
                                7 << 4 | 3);
    g_assert_cmphex(rd(qts, DP_MIX), ==, 0x00070003);
    g_assert_cmphex(rd(qts, DP_SRC), ==, MONO_IS_HOST | FRGD_IS_BLIT);
    g_assert_cmphex(rd(qts, DP_PIX_WIDTH), ==, 0x00000202);
    g_assert_cmphex(rd(qts, DST_OFF_PITCH), ==, OFF_PITCH(SURF, 1024));
    g_assert_cmphex(rd(qts, SRC_OFF_PITCH), ==, OFF_PITCH(SURF, 1024));
    g_assert_cmphex(rd(qts, DP_WRITE_MASK), ==, 0xffffffff);
    g_assert_cmphex(rd(qts, DST_CNTL), ==, X_DIR | Y_DIR | LAST_PEL);
    g_assert_cmphex(rd(qts, CLR_CMP_CNTL), ==, 0);
    qtest_quit(qts);
}

/* The offset and pitch presets of DP_SET_GUI_ENGINE (RRG 5-53 to 5-55). */
static void test_gui_engine(void)
{
    QTestState *qts = m64_start();
    const uint32_t bpp8 = 2 << 3 | 1 << 6;

    wr(qts, USR1_DST_OFF_PITCH, 100u << 22 | 0x1234);
    wr(qts, USR2_DST_OFF_PITCH, 200u << 22 | 0x5678);
    wr(qts, SRC_Y_X_START, YX(3, 4));
    wr(qts, DP_SET_GUI_ENGINE, bpp8);
    g_assert_cmphex(rd(qts, DST_OFF_PITCH), ==, 100u << 22);
    g_assert_cmphex(rd(qts, SRC_Y_X_START), ==, 0);
    wr(qts, DP_SET_GUI_ENGINE, bpp8 | 6 << 7);
    g_assert_cmphex(rd(qts, DST_OFF_PITCH), ==, 100u << 22 | 0x1234);
    wr(qts, DP_SET_GUI_ENGINE, bpp8 | 7 << 7 | 1 << 14);
    g_assert_cmphex(rd(qts, DST_OFF_PITCH), ==, 200u << 22 | 0x5678);
    wr(qts, DP_SET_GUI_ENGINE, bpp8 | 3 << 7 | 8 << 10 | 1 << 14 | 1 << 15);
    g_assert_cmphex(rd(qts, DST_OFF_PITCH), ==, OFF_PITCH(768 * 1024, 2048));
    g_assert_cmphex(rd(qts, SRC_OFF_PITCH), ==, OFF_PITCH(768 * 1024, 2048));
    wr(qts, DP_SET_GUI_ENGINE, bpp8 | 1 << 28);
    g_assert_cmphex(rd(qts, DP_PIX_WIDTH), ==, 0x00002202);
    wr(qts, USR_DST_PITCH, 77);
    wr(qts, DP_SET_GUI_ENGINE, bpp8);
    g_assert_cmphex(rd(qts, DST_OFF_PITCH), ==, 77u << 22);
    qtest_quit(qts);
}

/* The order of colour host data (PRG 6.2.2.3, RRG HOST_CNTL). */
static void test_host_color(void)
{
    QTestState *qts = m64_start();
    const uint64_t at = FB + SURF + 8;

    wr(qts, DP_SRC, FRGD_IS_HOST);
    wr(qts, DP_PIX_WIDTH, 0x00020202);
    /* From right to left, the most significant pixel comes first. */
    wr(qts, DST_CNTL, Y_DIR);
    fill(qts, YX(0, 11), HW(1, 4));
    wr(qts, HOST_DATA0, 0x44332211);
    g_assert_cmphex(qtest_readl(qts, at), ==, 0x44332211);

    wr(qts, DST_CNTL, X_DIR | Y_DIR);
    wr(qts, HOST_CNTL, 2);
    fill(qts, YX(0, 8), HW(1, 4));
    wr(qts, HOST_DATA0, 0x88776655);
    g_assert_cmphex(qtest_readl(qts, at), ==, 0x88776655);
    wr(qts, DP_PIX_WIDTH, 0x00040404);
    fill(qts, YX(0, 4), HW(1, 2));
    wr(qts, HOST_DATA0, 0x11223344);
    g_assert_cmphex(qtest_readl(qts, at), ==, 0x22114433);
    wr(qts, DP_PIX_WIDTH, 0x00060606);
    fill(qts, YX(0, 2), HW(1, 1));
    wr(qts, HOST_DATA0, 0x11223344);
    g_assert_cmphex(qtest_readl(qts, at), ==, 0x44332211);
    qtest_quit(qts);
}

/* Show 64 x 16 pixels of the surface at 32 bpp, 21 lines in all. */
static void show(QTestState *qts, uint32_t gen_cntl)
{
    wr(qts, CRTC_H_TOTAL_DISP, (64 / 8 - 1) << 16 | 9);
    wr(qts, CRTC_V_TOTAL_DISP, (16 - 1) << 16 | 20);
    wr(qts, CRTC_OFF_PITCH, OFF_PITCH(SURF, 64));
    wr(qts, CRTC_GEN_CNTL, 0x03000600 | gen_cntl);
}

/* The screen's pixels as RGB bytes, with the picture's size. */
static uint8_t *screen(QTestState *qts, unsigned *w, unsigned *h)
{
    g_autofree char *path = NULL;
    g_autofree char *data = NULL;
    char *end;
    gsize len;
    int fd = g_file_open_tmp("mach64-XXXXXX.ppm", &path, NULL);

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

/* CRTC_DBL_SCAN_EN shows each line of the frame buffer twice (RRG 4-47). */
static void test_double_scan(void)
{
    QTestState *qts = m64_start();
    unsigned i, y, w, h;

    for (i = 0; i < 16; i++) {
        qtest_writel(qts, FB + SURF + i * 64 * 4, 0x00010203 * (i + 1));
    }
    show(qts, 0);
    wr(qts, CRTC_GEN_CNTL, 0x03000601);
    for (i = 2; i > 0; i--) {
        g_autofree uint8_t *px = screen(qts, &w, &h);

        g_assert_cmpuint(w, ==, 64);
        g_assert_cmpuint(h, ==, 16);
        for (y = 0; y < 16; y++) {
            g_assert_cmpuint(px[y * 64 * 3], ==, y / i + 1);
        }
        wr(qts, CRTC_GEN_CNTL, 0x03000600);
    }
    qtest_quit(qts);
}

/*
 * The display is dark with CRTC_DISPLAY_DIS, with a sync off (DPMS) and with
 * the CRTC in reset; CRTC_LOCK_REGS holds its timing (RRG 4-55 to 4-57).
 */
static void test_display_disable(void)
{
    static const uint32_t dark[] = {
        0x03000640, 0x03000604, 0x03000608, 0x0300060c, 0x01000600,
    };
    QTestState *qts = m64_start();
    unsigned w, h;

    show(qts, 0);
    for (int i = 0; i < ARRAY_SIZE(dark); i++) {
        g_autofree uint8_t *on = screen(qts, &w, &h), *off = NULL;

        g_assert_cmphex(on[0], ==, BG);
        wr(qts, CRTC_GEN_CNTL, dark[i]);
        off = screen(qts, &w, &h);
        g_assert_cmphex(off[0], ==, 0);
        wr(qts, CRTC_GEN_CNTL, 0x03000600);
    }
    wr(qts, CRTC_GEN_CNTL, 0x03400600);
    wr(qts, CRTC_V_TOTAL_DISP, (8 - 1) << 16 | 20);
    g_assert_cmphex(rd(qts, CRTC_V_TOTAL_DISP), ==, (16 - 1) << 16 | 20);
    wr(qts, CRTC_GEN_CNTL, 0x03000600);
    wr(qts, CRTC_V_TOTAL_DISP, (8 - 1) << 16 | 20);
    g_free(screen(qts, &w, &h));
    g_assert_cmpuint(h, ==, 8);
    qtest_quit(qts);
}

/* The status bits of CRTC_INT_CNTL and CRTC_GEN_CNTL (RRG 4-51, 4-56). */
static void test_crtc_events(void)
{
    const int64_t frame = 1000000000 / 60;
    const uint32_t status = 0x74;       /* FRAME, SYNC, VLINE and VBLANK_INT */
    QTestState *qts = m64_start();
    uint32_t v;

    show(qts, 0);
    wr(qts, CRTC_V_SYNC_STRT_WID, 1 << 16 | (18 - 1));
    wr(qts, CRTC_VLINE_CRNT_VLINE, 5);
    /* To the start of a frame, then to the middle of its line 2. */
    qtest_clock_step(qts, frame - qtest_clock_step(qts, 1) % frame);
    qtest_clock_step(qts, frame * 5 / 42);
    wr(qts, CRTC_INT_CNTL, 0x14);
    wr(qts, CRTC_GEN_CNTL, 0x03002600);
    v = rd(qts, CRTC_INT_CNTL) & status;
    g_assert_cmphex(v & ~0x40, ==, 0);
    g_assert_cmphex(rd(qts, CRTC_GEN_CNTL), ==, 0x03000600);

    qtest_clock_step(qts, frame * 3 / 21);              /* line 5 */
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & status, ==, v | 0x30);
    g_assert_cmphex(rd(qts, CRTC_VLINE_CRNT_VLINE), ==, 0x00050005);
    qtest_clock_step(qts, frame * 11 / 21);             /* line 16 */
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & status, ==, v | 0x14);
    g_assert_cmphex(rd(qts, CRTC_GEN_CNTL), ==, 0x03000600);
    qtest_clock_step(qts, frame * 2 / 21);              /* line 18 */
    g_assert_cmphex(rd(qts, CRTC_GEN_CNTL), ==, 0x03002600);
    wr(qts, CRTC_INT_CNTL, 0x10);
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & status, ==, v | 0x04);
    qtest_clock_step(qts, frame * 5 / 21);              /* the next frame */
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & status, ==, (v ^ 0x40) | 0x04);
    qtest_quit(qts);
}

/*
 * DAC_REGS: four 8-bit registers, a wider cycle being "2 or 4 sequential
 * cycles starting with the lowest address" (RRG Table 2-7).
 */
static void test_dac_access(void)
{
    const uint64_t dac = MMIO + DAC_REGS * 4;
    QTestState *qts = m64_start();

    wr(qts, DAC_CNTL, 0x100);                   /* DAC_8BIT_EN */
    qtest_writew(qts, dac, 0x1107);             /* index 7 and its red */
    qtest_writeb(qts, dac + 1, 0x22);
    qtest_writeb(qts, dac + 1, 0x33);
    qtest_writeb(qts, dac + 1, 0x44);           /* 8 */
    g_assert_cmphex(qtest_readb(qts, dac), ==, 8);
    qtest_writeb(qts, dac + 3, 7);
    g_assert_cmphex(qtest_readb(qts, dac + 1), ==, 0x11);
    g_assert_cmphex(qtest_readb(qts, dac + 1), ==, 0x22);
    g_assert_cmphex(qtest_readl(qts, dac), ==, 0x00ff3308);
    g_assert_cmphex(qtest_readb(qts, dac + 1), ==, 0x44);
    qtest_writeb(qts, dac + 2, 0x0f);
    g_assert_cmphex(qtest_readb(qts, dac + 2), ==, 0x0f);
    qtest_quit(qts);
}

/* The register blocks in the VGA aperture (RRG 2.3.2, Table 2-9). */
static void test_vga_aperture_regs(void)
{
    QTestState *qts = m64_start();
    const uint64_t vga0 = 0xbfc00, vga1 = 0xbf800;

    wr(qts, 0x20, 0x12345678);                  /* SCRATCH_REG0 */
    qtest_writel(qts, MMIO - 0x400, 0x00080004); /* OVERLAY_Y_X_START */
    g_assert_cmphex(qtest_readl(qts, vga0 + 0x80), !=, 0x12345678);
    wr(qts, CONFIG_CNTL, 4);                    /* CFG_MEM_VGA_AP_EN */
    g_assert_cmphex(qtest_readl(qts, vga0 + 0x80), ==, 0x12345678);
    g_assert_cmphex(qtest_readl(qts, vga1), !=, 0x00080004);
    wr(qts, BUS_CNTL, rd(qts, BUS_CNTL) | 0x08000000); /* BUS_EXT_REG_EN */
    g_assert_cmphex(qtest_readl(qts, vga1), ==, 0x00080004);
    qtest_writel(qts, vga0 + 0x80, 0x9abcdef0);
    g_assert_cmphex(rd(qts, 0x20), ==, 0x9abcdef0);
    qtest_quit(qts);
}

/* A register of one field shows what a register of two wrote (RRG 5-11...). */
static void test_single_registers(void)
{
    QTestState *qts = m64_start();

    wr(qts, DST_CNTL, 0);
    wr(qts, DST_Y_X, YX(3, 5));
    g_assert_cmphex(rd(qts, DST_X), ==, 5);
    g_assert_cmphex(rd(qts, DST_Y), ==, 3);
    wr(qts, DST_X, 9);
    g_assert_cmphex(rd(qts, DST_X), ==, 9);
    g_assert_cmphex(rd(qts, DST_Y), ==, 3);
    wr(qts, DST_CNTL, X_DIR | Y_DIR);
    wr(qts, DST_HEIGHT_WIDTH, HW(2, 7));
    g_assert_cmphex(rd(qts, DST_WIDTH), ==, 7);
    g_assert_cmphex(rd(qts, DST_HEIGHT), ==, 2);
    wr(qts, SRC_Y_X, YX(11, 12));
    g_assert_cmphex(rd(qts, SRC_X), ==, 12);
    g_assert_cmphex(rd(qts, SRC_Y), ==, 11);
    wr(qts, SC_LEFT_RIGHT, 60 << 16 | 1);
    wr(qts, SC_TOP_BOTTOM, 30 << 16 | 2);
    g_assert_cmphex(rd(qts, SC_LEFT), ==, 1);
    g_assert_cmphex(rd(qts, SC_RIGHT), ==, 60);
    g_assert_cmphex(rd(qts, SC_TOP), ==, 2);
    g_assert_cmphex(rd(qts, SC_BOTTOM), ==, 30);
    qtest_quit(qts);
}

static uint8_t pll(QTestState *qts, unsigned reg)
{
    qtest_writeb(qts, MMIO + CLOCK_CNTL * 4 + 1, reg << 2);
    return qtest_readb(qts, MMIO + CLOCK_CNTL * 4 + 2);
}

/* The power-on values (RRG 4-25, 4-35, Table 4-6), and their access. */
static void test_reset_values(void)
{
    static const uint8_t pll_defaults[] = {
        0xac, 0xac, 0x24, 0xdf, 0xf6, 0x04, 0x00, 0xfd,
        0x8e, 0x9e, 0x65, 0x05,
    };
    QTestState *qts = ia64_sdv_start("-machine 460gx,vga=mach64 -m 256M -S");

    g_assert_cmphex(rd(qts, GEN_TEST_CNTL), ==, 0);
    g_assert_cmphex(rd(qts, CONFIG_STAT0), ==, 0x15);
    wr(qts, CONFIG_STAT0, 0xffffffff);
    g_assert_cmphex(rd(qts, CONFIG_STAT0), ==, 0x37);
    for (int i = 0; i < ARRAY_SIZE(pll_defaults); i++) {
        g_assert_cmphex(pll(qts, i), ==, pll_defaults[i]);
    }
    g_assert_cmphex(pll(qts, 25), ==, 0x80);
    g_assert_cmphex(pll(qts, 42), ==, 0x55);
    /* EXT_VPLL_MSB: only EXT_VPLL_UPDATE reads back as done (RRG 4-85). */
    qtest_writeb(qts, MMIO + CLOCK_CNTL * 4 + 1, 28 << 2 | 2);
    qtest_writeb(qts, MMIO + CLOCK_CNTL * 4 + 2, 0x5a);
    g_assert_cmphex(pll(qts, 28), ==, 0x52);
    /* Naming a register with PLL_WR_EN does not write it. */
    qtest_writeb(qts, MMIO + CLOCK_CNTL * 4 + 1, 2 << 2 | 2);
    g_assert_cmphex(pll(qts, 2), ==, 0x24);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    if (!qtest_has_machine("460gx")) {
        g_test_skip("no 460gx machine");
        return g_test_run();
    }
    qtest_add_func("/mach64/line", test_line);
    qtest_add_func("/mach64/line-zero-error", test_line_zero_error);
    qtest_add_func("/mach64/bres-lnth", test_bres_lnth);
    qtest_add_func("/mach64/line-sources", test_line_sources);
    qtest_add_func("/mach64/polygon", test_polygon);
    qtest_add_func("/mach64/mono-blit", test_mono_blit);
    qtest_add_func("/mach64/linear-source", test_linear_source);
    qtest_add_func("/mach64/color-pattern", test_color_pattern);
    qtest_add_func("/mach64/sources", test_sources);
    qtest_add_func("/mach64/masks", test_masks);
    qtest_add_func("/mach64/composites", test_composites);
    qtest_add_func("/mach64/gui-engine", test_gui_engine);
    qtest_add_func("/mach64/host-color", test_host_color);
    qtest_add_func("/mach64/double-scan", test_double_scan);
    qtest_add_func("/mach64/display-disable", test_display_disable);
    qtest_add_func("/mach64/crtc-events", test_crtc_events);
    qtest_add_func("/mach64/dac-access", test_dac_access);
    qtest_add_func("/mach64/vga-aperture-regs", test_vga_aperture_regs);
    qtest_add_func("/mach64/single-registers", test_single_registers);
    qtest_add_func("/mach64/reset-values", test_reset_values);
    return g_test_run();
}
