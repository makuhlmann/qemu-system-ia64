/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QTest cases for the ATI mach64 (Rage XL).  The expected values and pictures
 * follow the RAGE XL Register Reference Guide (RRG-C04300-C,
 * "RRG") and the RAGE PRO Programmer's Guide ("PRG").
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/bswap.h"
#include "ia64-sdv-cfg.h"
#include "libqtest.h"
#include "qobject/qdict.h"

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
#define BM_HOSTDATA             0x91
#define BM_ADDR                 0x92
#define BM_GUI_TABLE_CMD        0x93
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
    /* Only the scaler and the 3D pipe read the formats 11, 12, 14 and 15. */
    static const struct {
        uint8_t width, bytes;
    } widths[] = {
        { 3, 2 }, { 4, 2 }, { 11, 2 }, { 12, 2 }, { 15, 2 },
        { 6, 4 }, { 14, 4 },
    };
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
    for (int i = 0; i < ARRAY_SIZE(widths); i++) {
        wr(qts, DP_PIX_WIDTH, 0x00010101 * widths[i].width);
        fill(qts, YX(0, 8 / widths[i].bytes), HW(1, 4 / widths[i].bytes));
        wr(qts, HOST_DATA0, 0x11223344 + i);
        g_assert_cmphex(qtest_readl(qts, at), ==, widths[i].bytes == 4 ?
                        0x44332211 + (i << 24) : 0x22114433 + (i << 8));
    }
    qtest_quit(qts);
}

static uint32_t ramp_identity(uint8_t i)
{
    return i * 0x010101;
}

static uint32_t ramp_test(uint8_t i)
{
    return (255 - i) << 16 | (i ^ 0x55) << 8 | i / 2;
}

/*
 * DAC_REGS: write index, data.  The DAC has 8 bits, and every mode goes
 * through the palette (RAGE PRO PRG, sec. 5.4.1.4).
 */
static void load_ramp(QTestState *qts, uint32_t (*ramp)(uint8_t i))
{
    wr(qts, DAC_CNTL, 0x100);                   /* DAC_8BIT_EN */
    qtest_writeb(qts, MMIO + DAC_REGS * 4, 0);
    for (int i = 0; i < 256; i++) {
        uint32_t rgb = ramp(i);

        qtest_writeb(qts, MMIO + DAC_REGS * 4 + 1, rgb >> 16);
        qtest_writeb(qts, MMIO + DAC_REGS * 4 + 1, rgb >> 8);
        qtest_writeb(qts, MMIO + DAC_REGS * 4 + 1, rgb);
    }
}

/* Show 64 x 16 pixels of the surface at 32 bpp, 21 lines in all. */
static void show(QTestState *qts, uint32_t gen_cntl)
{
    load_ramp(qts, ramp_identity);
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

/*
 * Every mode shows its pixels through the palette ("gamma correction"), a 5-bit
 * or 6-bit colour in the high bits of the index.
 */
static void test_gamma(void)
{
    static const struct {
        uint8_t bpp;                    /* the CRTC_PIX_WIDTH code */
        uint32_t pixel, eight, six, identity;
    } cases[] = {
        { 6, 0x123456, 0xed612b, 0xef6028, 0x123456 },
        { 5, 0x123456, 0xed612b, 0xef6028, 0x123456 },
        { 4, 0x001234, 0xef1150, 0xef1050, 0x1044a0 },
        { 3, 0x001234, 0xdfdd50, 0xdfdf50, 0x2088a0 },
    };
    QTestState *qts = m64_start();
    unsigned w, h;

    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        g_autofree uint8_t *first = NULL, *eight = NULL, *six = NULL;

        show(qts, 0);
        wr(qts, CRTC_GEN_CNTL, 0x03000000 | cases[i].bpp << 8);
        qtest_writel(qts, FB + SURF, cases[i].pixel);
        g_free(screen(qts, &w, &h));
        load_ramp(qts, ramp_test);
        eight = screen(qts, &w, &h);
        g_assert_cmphex((uint32_t)ldl_be_p(eight) >> 8, ==, cases[i].eight);
        wr(qts, DAC_CNTL, 0);
        six = screen(qts, &w, &h);
        g_assert_cmphex((uint32_t)ldl_be_p(six) >> 8, ==, cases[i].six);
        wr(qts, DAC_CNTL, 0x100);
        load_ramp(qts, ramp_identity);
        first = screen(qts, &w, &h);
        g_assert_cmphex((uint32_t)ldl_be_p(first) >> 8, ==, cases[i].identity);
    }
    qtest_quit(qts);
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

static void wr_pll(QTestState *qts, unsigned reg, uint8_t val)
{
    qtest_writeb(qts, MMIO + CLOCK_CNTL * 4 + 1, reg << 2 | 2);
    qtest_writeb(qts, MMIO + CLOCK_CNTL * 4 + 2, val);
}

/*
 * The refresh rate: the pixel clock of CLOCK_SEL, 2 * 29.5 MHz * N / (M * P),
 * over the totals of the CRTC.
 */
static void test_refresh_rate(void)
{
    const int64_t ms = 1000000;
    QTestState *qts = m64_start();
    uint32_t line;

    wr_pll(qts, 2, 59);                         /* PLL_REF_DIV */
    wr_pll(qts, 5, 3);                          /* PLLVCLK */
    wr_pll(qts, 6, 1 << 2);                     /* VCLK1 has a divider of 2 */
    wr_pll(qts, 7, 90);
    wr_pll(qts, 8, 60);
    wr(qts, CRTC_H_TOTAL_DISP, (1024 / 8 - 1) << 16 | (1200 / 8 - 1));
    wr(qts, CRTC_V_TOTAL_DISP, (700 - 1) << 16 | (750 - 1));
    wr(qts, CRTC_GEN_CNTL, 0x03000600);

    /* 100 Hz */
    line = rd(qts, CRTC_VLINE_CRNT_VLINE) >> 16;
    qtest_clock_step(qts, 20 * ms);
    g_assert_cmpuint(rd(qts, CRTC_VLINE_CRNT_VLINE) >> 16, ==, line);
    qtest_clock_step(qts, 2 * ms);
    line = (line + 150) % 750;
    g_assert_cmpuint(rd(qts, CRTC_VLINE_CRNT_VLINE) >> 16, ==, line);
    /* 33 1/3 Hz; the raster goes on from its line. */
    qtest_writeb(qts, MMIO + CLOCK_CNTL * 4, 1);
    g_assert_cmpuint(rd(qts, CRTC_VLINE_CRNT_VLINE) >> 16, ==, line);
    qtest_clock_step(qts, 6 * ms);
    line = (line + 150) % 750;
    g_assert_cmpint(abs((int)(rd(qts, CRTC_VLINE_CRNT_VLINE) >> 16) -
                        (int)line), <=, 1);
    qtest_quit(qts);
}

/* PALETTE_ACCESS_CNTL and PALETTE2_SNOOP_EN of the XL (RRG p. 4-95). */
static void test_second_palette(void)
{
    static const struct {
        uint32_t dac_cntl, palette[2];
    } step[] = {
        { 0x100, { 0x010101, 0 } },
        { 0x120, { 0x010101, 0x020202 } },
        { 0x140, { 0x030303, 0x030303 } },
        { 0x160, { 0x030303, 0x040404 } },
    };
    const uint64_t dac = MMIO + DAC_REGS * 4;
    QTestState *qts = m64_start();

    for (int i = 0; i < ARRAY_SIZE(step); i++) {
        wr(qts, DAC_CNTL, step[i].dac_cntl);
        qtest_writeb(qts, dac, 7);
        for (int c = 0; c < 3; c++) {
            qtest_writeb(qts, dac + 1, i + 1);
        }
        for (int p = 0; p < 2; p++) {
            uint32_t v = 0;

            wr(qts, DAC_CNTL, 0x100 | p << 5);
            qtest_writeb(qts, dac + 3, 7);
            for (int c = 0; c < 3; c++) {
                v = v << 8 | qtest_readb(qts, dac + 1);
            }
            g_assert_cmphex(v, ==, step[i].palette[p]);
        }
    }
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

/* ---- the 3D pipe ---- */

#define Z_OFF_PITCH             0x52
#define Z_CNTL                  0x53
#define ALPHA_TST_CNTL          0x54
#define SECONDARY_STW_EXP       0x56
#define SECONDARY_S_X_INC       0x57
#define TEX_0_OFFSET            0x70
#define SCALE_OFF               0x70
#define SCALE_WIDTH             0x77
#define SCALE_HEIGHT            0x78
#define SCALE_PITCH             0x7b
#define SCALE_X_INC             0x7c
#define SCALE_Y_INC             0x7d
#define SCALE_VACC              0x7e
#define SCALE_3D_CNTL           0x7f
#define TEX_PALETTE_INDEX       0xd0
#define S_X_INC2                0xd0
#define STW_EXP                 0xd1
#define S_X_INC                 0xd3
#define S_Y_INC                 0xd4
#define S_START                 0xd5
#define W_START                 0xd8
#define T_X_INC                 0xd9
#define T_START                 0xdb
#define TEX_SIZE_PITCH          0xdc
#define TEX_CNTL                0xdd
#define SECONDARY_TEX_OFFSET    0xde
#define TEX_PALETTE             0xdf
#define COMPOSITE_SHADOW_ID     0xe6
#define RED_X_INC               0xf0
#define RED_Y_INC               0xf1
#define RED_START               0xf2
#define GREEN_START             0xf5
#define BLUE_START              0xf8
#define Z_START                 0xfb
#define ALPHA_START             0xfe
/* Block 1, which the register BAR starts with. */
#define VERTEX_1                0x190
#define VERTEX_1_S_ALIAS        0x1ab
#define ONE_OVER_AREA_UC        0x1c0
#define SETUP_CNTL              0x1c1
#define VERTEX_1_SECONDARY_S    0x1ca

/* DP_SRC and DP_PIX_WIDTH */
#define BOTH_ARE_3D             0x00505
#define TEX_FMT(fmt)            ((uint32_t)(fmt) << 28)
#define COMP_FMT(fmt)           ((fmt) << 4)

/* SCALE_3D_CNTL */
#define PIX_EXPAND              0x00000001
#define DITHER_TABLE            0x00000002
#define DITHER_EN               0x00000004
#define ROUND_EN                0x00000010
#define PIX_REP                 0x00000100
#define SCALE                   0x00000040
#define TEXTURE                 0x00000080
#define SHADE                   0x000000c0
#define NEAREST_TEX_VIS         0x00000200
#define BLEND(src, dst)         (0x800 | (src) << 16 | (dst) << 19)
#define FOG                     (0x1000 | 4 << 16 | 5 << 19)
#define BIT_13                  0x00002000
#define LIGHT(fn)               ((fn) << 22)
#define NO_MIPS                 0x01000000
#define MAG_2X2                 0x02000000
#define MINIFY(fn)              ((fn) << 26)
#define AMASK                   0x10000000
#define AMASK_MODE              0x20000000
#define TEX_ALPHA               0x40000000
#define SIGNED_DST_CLAMP        0x00008000
#define SRC_3D_SEL              0x80000000

/* Where the textures and the depth buffer of the tests are. */
#define TEX                     0x200000
#define TEX2                    0x210000
#define ZBUF                    0x220000
#define PITCH32                 (PITCH * 4)

typedef struct {
    float x, y, s, t, w;
    uint32_t argb, spec;
    float z;
} Vertex;

static void wr1(QTestState *qts, unsigned reg, uint32_t val)
{
    qtest_writel(qts, MMIO - 0x400 + (reg - 0x100) * 4, val);
}

static uint32_t rd1(QTestState *qts, unsigned reg)
{
    return qtest_readl(qts, MMIO - 0x400 + (reg - 0x100) * 4);
}

static uint32_t fbits(float f)
{
    uint32_t v;

    memcpy(&v, &f, sizeof(v));
    return v;
}

static uint32_t xy(float x, float y)
{
    return YX((int)(y * 4), (int)(x * 4));
}

static void vertex(QTestState *qts, int n, const Vertex *v)
{
    const uint32_t regs[] = {
        fbits(v->s), fbits(v->t), fbits(v->w ?: 1.0f), v->spec,
        (uint32_t)(v->z * 65535) << 16, v->argb, xy(v->x, v->y),
    };

    for (int i = 0; i < ARRAY_SIZE(regs); i++) {
        wr1(qts, VERTEX_1 + n * 8 + i, regs[i]);
    }
}

static void triangle(QTestState *qts, const Vertex *a, const Vertex *b,
                     const Vertex *c)
{
    float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);

    vertex(qts, 0, a);
    vertex(qts, 1, b);
    vertex(qts, 2, c);
    wr1(qts, VERTEX_1 + 7 + 2 * 8, fbits(1.0f / area));
}

/* A right-angled triangle from the origin, which covers the first pixels. */
static void corner(QTestState *qts, float size, Vertex v)
{
    Vertex b = v, c = v;

    v.x = v.y = b.y = c.x = 0;
    b.x = c.y = size;
    triangle(qts, &v, &b, &c);
}

/* A 32 bpp surface that the 3D pipe draws to. */
static void setup_3d(QTestState *qts, uint32_t cntl)
{
    setup(qts);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(6) | 6);
    wr(qts, DP_SRC, BOTH_ARE_3D);
    wr(qts, Z_CNTL, 0);
    wr(qts, Z_OFF_PITCH, OFF_PITCH(ZBUF, PITCH));
    wr(qts, SCALE_3D_CNTL, cntl);
    wr(qts, TEX_CNTL, 0);
    wr(qts, ALPHA_TST_CNTL, 0);
    wr(qts, TEX_SIZE_PITCH, 0);
    for (unsigned i = 0; i <= 10; i++) {
        wr(qts, TEX_0_OFFSET + i, TEX);
    }
    wr(qts, SECONDARY_TEX_OFFSET, TEX2);
    wr1(qts, SETUP_CNTL, 0);
    qtest_memset(qts, FB + SURF, 0, 32 * PITCH32);
}

static uint32_t pixel(QTestState *qts, int x, int y)
{
    return qtest_readl(qts, FB + SURF + y * PITCH32 + x * 4);
}

/* Which pixels of the first rows are not 0. */
static void check_shape(QTestState *qts, const char *const *rows)
{
    for (int y = 0; rows[y]; y++) {
        g_autoptr(GString) got = g_string_new(NULL);

        for (int x = 0; rows[y][x]; x++) {
            uint32_t v = pixel(qts, x, y);

            g_string_append_c(got, v ? '0' + (v & 0xf) : '.');
        }
        g_assert_cmpstr(got->str, ==, rows[y]);
    }
    qtest_memset(qts, FB + SURF, 0, 32 * PITCH32);
}

#define SHAPE(qts, ...) \
    check_shape(qts, (const char *const []) { __VA_ARGS__, NULL })

/*
 * The setup engine: what a triangle covers, and its gradients.  Vertices are
 * in quarter pixels, a pixel belongs to the triangle when its centre does, and
 * on an edge to the one below or to the right.
 */
static void test_3d_triangle(void)
{
    QTestState *qts = m64_start();
    Vertex a = { 1, 0, .argb = 1 }, b = { 6, 0, .argb = 1 };
    Vertex c = { 1, 5, .argb = 1 }, d = { 6, 5, .argb = 1 };
    const Vertex e = { 2.5, 0.5, .argb = 1 }, f = { 5, 3, .argb = 1 };
    const Vertex g = { 0, 3, .argb = 1 };
    uint32_t id;

    /* Drawn twice, with either orientation, a pixel would be 2. */
    setup_3d(qts, SHADE | BLEND(1, 1));
    triangle(qts, &a, &b, &c);
    SHAPE(qts, ".1111..", ".111...", ".11....", ".1.....", ".......");
    triangle(qts, &d, &c, &b);
    SHAPE(qts, ".....1.", "....11.", "...111.", "..1111.", ".11111.",
          ".......");
    triangle(qts, &a, &b, &c);
    triangle(qts, &d, &b, &c);
    SHAPE(qts, ".11111.", ".11111.", ".11111.", ".11111.", ".11111.",
          ".......");
    triangle(qts, &e, &f, &g);
    SHAPE(qts, ".......", ".11....", "1111...", ".......");
    /* No area, no pixel. */
    triangle(qts, &a, &a, &c);
    SHAPE(qts, ".......");
    wr(qts, SC_LEFT_RIGHT, 3 << 16 | 2);
    wr(qts, SC_TOP_BOTTOM, 9 << 16 | 1);
    triangle(qts, &a, &b, &c);
    SHAPE(qts, ".......", "..11...", "..1....", ".......");

    /* The colour at a pixel centre, each component on its own. */
    setup_3d(qts, SHADE);
    wr(qts, ALPHA_TST_CNTL, 4 << 8);
    a = (Vertex) { 0, 0, .argb = 0x80000000 };
    b = (Vertex) { 16, 0, .argb = 0x80ff8000 };
    c = (Vertex) { 0, 16, .argb = 0xa0000040 };
    triangle(qts, &a, &b, &c);
    g_assert_cmphex(pixel(qts, 0, 0), ==, 0x81070402);
    g_assert_cmphex(pixel(qts, 8, 0), ==, 0x81874402);
    g_assert_cmphex(pixel(qts, 2, 7), ==, 0x8f27141e);
    /* FLAT_SHADE names the vertex with the colour. */
    wr1(qts, SETUP_CNTL, 2 << 3);
    triangle(qts, &a, &b, &c);
    g_assert_cmphex(pixel(qts, 2, 7), ==, 0x80ff8000);

    /* What starts a triangle, and the number of it. */
    setup_3d(qts, SHADE);
    id = rd(qts, COMPOSITE_SHADOW_ID);
    wr1(qts, SETUP_CNTL, 4);
    corner(qts, 2, (Vertex) { .argb = 5 });
    SHAPE(qts, "..");
    wr1(qts, ONE_OVER_AREA_UC, fbits(0.25f));
    SHAPE(qts, "5.");
    g_assert_cmphex(rd(qts, COMPOSITE_SHADOW_ID), ==, id + 1);
    wr1(qts, SETUP_CNTL, 0);
    wr1(qts, VERTEX_1 + 7, fbits(0.25f));
    SHAPE(qts, "5.");
    g_assert_cmphex(rd(qts, COMPOSITE_SHADOW_ID), ==, id + 2);

    /* The other addresses of the vertices. */
    for (unsigned i = 0; i < 21; i++) {
        wr1(qts, VERTEX_1_S_ALIAS + i, i + 1);
    }
    g_assert_cmphex(rd1(qts, VERTEX_1 + 1), ==, 2);             /* T 1 */
    g_assert_cmphex(rd1(qts, VERTEX_1 + 8 + 2), ==, 6);         /* W 2 */
    g_assert_cmphex(rd1(qts, VERTEX_1 + 3), ==, 10);            /* SPEC 1 */
    g_assert_cmphex(rd1(qts, VERTEX_1 + 8 + 4), ==, 14);        /* Z 2 */
    g_assert_cmphex(rd1(qts, VERTEX_1 + 16 + 5), ==, 18);       /* ARGB 3 */
    g_assert_cmphex(rd1(qts, VERTEX_1 + 6), ==, 19);            /* X_Y 1 */
    qtest_quit(qts);
}

/* S.8.12 above four unused bits. */
#define COLOR(c)                ((uint32_t)((c) * 65536.0) & 0x1ffffff)

/*
 * The interpolators under the other draws: START is for the first pixel, and
 * X_INC and Y_INC for the steps in the directions of DST_X_DIR and DST_Y_DIR
 * (3D RAGE RRG p. 6-12).
 */
static void interpolators(QTestState *qts)
{
    for (unsigned i = 0; i < 9; i++) {
        wr(qts, RED_X_INC + i, 0);
    }
    wr(qts, RED_START, COLOR(0x40));
    wr(qts, RED_X_INC, COLOR(2));
    wr(qts, RED_Y_INC, COLOR(-16));
    wr(qts, GREEN_START, COLOR(0x80));
    wr(qts, BLUE_START, COLOR(-1));
    wr(qts, DST_CNTL, X_DIR | Y_DIR);
    fill(qts, 0, HW(8, 8));
    g_assert_cmphex(pixel(qts, 0, 0), ==, 0x408000);
    g_assert_cmphex(pixel(qts, 3, 2), ==, 0x268000);
    g_assert_cmphex(pixel(qts, 7, 7), ==, 0x008000);
    g_assert_cmphex(pixel(qts, 8, 7), ==, 0);
    wr(qts, DST_CNTL, 0);
    fill(qts, YX(7, 7), HW(8, 8));
    g_assert_cmphex(pixel(qts, 7, 7), ==, 0x408000);
    g_assert_cmphex(pixel(qts, 4, 5), ==, 0x268000);

    /* A line, and a trapezoid whose edges go to the right. */
    setup_3d(qts, SHADE);
    wr(qts, DST_Y_X, 0);
    line_to(qts, X_DIR | Y_DIR | LAST_PEL, 7, 3);
    g_assert_cmphex(pixel(qts, 0, 0), ==, 0x408000);
    g_assert_cmphex(pixel(qts, 7, 3), ==, 0x1e8000);
    setup_3d(qts, SHADE);
    wr(qts, DST_Y_X, YX(0, 2));
    wr(qts, DST_BRES_ERR, 1);
    wr(qts, DST_BRES_INC, 1);
    wr(qts, DST_BRES_DEC, 1);
    wr(qts, TRAIL_BRES_ERR, 1);
    wr(qts, TRAIL_BRES_INC, 1);
    wr(qts, TRAIL_BRES_DEC, 1);
    wr(qts, DST_CNTL, X_DIR | Y_DIR | TRAIL_X_DIR | TRAP_FILL_DIR);
    wr(qts, LEAD_BRES_LNTH, BIT(31) | 6 << 16 | BIT(15) | 3);
    g_assert_cmphex(pixel(qts, 1, 0), ==, 0);
    g_assert_cmphex(pixel(qts, 2, 0), ==, 0x408000);
    g_assert_cmphex(pixel(qts, 5, 0), ==, 0x468000);
    g_assert_cmphex(pixel(qts, 3, 1), ==, 0x328000);
    g_assert_cmphex(pixel(qts, 7, 2), ==, 0x2a8000);
    g_assert_cmphex(pixel(qts, 8, 2), ==, 0);
}

static void test_3d_interpolators(void)
{
    const uint32_t texels[] = {
        0xff000001, 0xff000002, 0xff000003, 0xff000004,
    };
    QTestState *qts = m64_start();

    setup_3d(qts, SHADE);
    interpolators(qts);
    /* A scaler register has the same storage. */
    wr(qts, S_Y_INC, 0x123);
    g_assert_cmphex(rd(qts, SCALE_PITCH), ==, 0x123);

    /*
     * S and T from 24 bits of fraction, W with an exponent of 1, over a
     * texture of 4 x 1 texels: half a texel for each step, from texel 1.
     */
    setup_3d(qts, TEXTURE | NO_MIPS);
    qtest_memwrite(qts, FB + TEX, texels, sizeof(texels));
    wr(qts, TEX_SIZE_PITCH, 0x022);
    wr(qts, STW_EXP, 1 << 16);
    for (unsigned i = S_X_INC; i <= T_START; i++) {
        wr(qts, i, 0);
    }
    wr(qts, S_X_INC, 1 << 21);
    wr(qts, S_START, 1 << 22);
    wr(qts, W_START, 1 << 23);
    fill(qts, 0, HW(1, 8));
    SHAPE(qts, "22334411");
    qtest_quit(qts);

    /* The 3D RAGE, whose fields count in texels of a map of 1024. */
    qts = ia64_sdv_start("-machine 460gx,vga=mach64 -m 256M -S "
                         "-global mach64-vga.x-device-id=0x4754");
    setup_3d(qts, SHADE);
    interpolators(qts);
    setup_3d(qts, TEXTURE | NO_MIPS);
    qtest_memwrite(qts, FB + TEX, texels, sizeof(texels));
    wr(qts, TEX_SIZE_PITCH, 0x022);
    for (unsigned i = S_X_INC2; i <= T_START; i++) {
        wr(qts, i, 0);
    }
    /* The one map is in the register of its size. */
    for (unsigned i = 0; i <= 10; i++) {
        wr(qts, TEX_0_OFFSET + i, i == 2 ? TEX : TEX2);
    }
    wr(qts, S_X_INC, 1 << 23);
    wr(qts, S_START, 1 << 24);
    fill(qts, 0, HW(1, 8));
    SHAPE(qts, "22334411");
    /* Steps of 1/4, 3/4, 5/4 … texels. */
    wr(qts, S_START, 0);
    wr(qts, S_X_INC, 1 << 22);
    wr(qts, S_X_INC2, 1 << 23);
    fill(qts, 0, HW(1, 7));
    SHAPE(qts, "1123132");
    /* No magnification without BILINEAR_TEX_EN and with a 2x2 mode. */
    wr(qts, SCALE_3D_CNTL, TEXTURE | NO_MIPS | MINIFY(2));
    wr(qts, S_X_INC2, 0);
    fill(qts, 0, HW(1, 7));
    SHAPE(qts, ".......");
    qtest_quit(qts);
}

/* One texel of each DP_SCALE_PIX_WIDTH, with its bits repeated down. */
static void test_3d_texture_formats(void)
{
    static const struct {
        uint32_t width, texel, pixel, plain;
    } formats[] = {
        { 3, 0xd22b, 0xffa58c5a, 0xffa08858 },
        { 4, 0xa22b, 0x00a5455a, 0x00a04458 },
        { 6, 0x12345678, 0x12345678, 0x12345678 },
        { 7, 0xca, 0x00db49aa, 0x00c04080 },
        { 9, 0x5a, 0x005a5a5a, 0x005a5a5a },
        { 15, 0x369c, 0x336699cc, 0x306090c0 },
        { 2, 0x21, 0xff112233, 0xff112233 },
        /* Y = 16 is black, and Y = 235 the brightest grey. */
        { 8, 16, 0x00000000, 0x00000000 },
        { 11, 0x801080eb, 0x00f6f6f6, 0x00f6f6f6 },
    };
    QTestState *qts = m64_start();

    setup_3d(qts, 0);
    wr(qts, ALPHA_TST_CNTL, 4 << 8);
    wr(qts, TEX_PALETTE_INDEX, 0x20);
    wr(qts, TEX_PALETTE, 0x445566);
    wr(qts, TEX_PALETTE, 0x112233);
    for (int i = 0; i < ARRAY_SIZE(formats); i++) {
        qtest_writel(qts, FB + TEX, formats[i].texel);
        wr(qts, DP_PIX_WIDTH, TEX_FMT(formats[i].width) | 6);
        wr(qts, SCALE_3D_CNTL, TEXTURE | TEX_ALPHA | PIX_EXPAND);
        corner(qts, 2, (Vertex) { });
        g_assert_cmphex(pixel(qts, 0, 0), ==, formats[i].pixel);
        wr(qts, SCALE_3D_CNTL, TEXTURE | TEX_ALPHA);
        corner(qts, 2, (Vertex) { });
        g_assert_cmphex(pixel(qts, 0, 0), ==, formats[i].plain);
    }
    /* Four bits of the texel, under the ones of CI4_RGB_INDEX. */
    qtest_writel(qts, FB + TEX, 0x01);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(2) | 1 << 26 | 2 << 20 | 6);
    corner(qts, 2, (Vertex) { });
    g_assert_cmphex(pixel(qts, 0, 0), ==, 0xff112233);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(2) | 1 << 27 | 2 << 20 | 6);
    corner(qts, 2, (Vertex) { });
    g_assert_cmphex(pixel(qts, 0, 0), ==, 0xff445566);
    qtest_quit(qts);
}

/* A triangle with the coordinates of a square texture, du texels per pixel. */
/* The scaler: twice as wide, indexed colours through the texture palette. */
static void test_scaler_palette(void)
{
    QTestState *qts = m64_start();

    wr(qts, TEX_PALETTE_INDEX, 1);
    wr(qts, TEX_PALETTE, 0x112233);
    wr(qts, TEX_PALETTE, 0x445566);
    qtest_writew(qts, FB + SRC, 0x0201);
    wr(qts, DP_SRC, BOTH_ARE_3D);
    wr(qts, SCALE_OFF, SRC);
    wr(qts, SCALE_PITCH, 64);
    wr(qts, SCALE_WIDTH, 2);
    wr(qts, SCALE_HEIGHT, 1);
    wr(qts, SCALE_X_INC, 0x8000);
    wr(qts, SCALE_Y_INC, 0x10000);
    wr(qts, SCALE_VACC, 0);
    wr(qts, RED_START, 0);                      /* SCALE_HACC */
    wr(qts, SCALE_3D_CNTL, SCALE | PIX_REP);

    wr(qts, DP_PIX_WIDTH, TEX_FMT(2) | 6);
    fill(qts, 0, HW(1, 4));
    for (int i = 0; i < 4; i++) {
        g_assert_cmphex(pixel(qts, i, 0) & 0xffffff, ==,
                        i < 2 ? 0x112233 : 0x445566);
    }
    /* To 8 bpp the indices stay as they are. */
    wr(qts, DP_PIX_WIDTH, TEX_FMT(2) | 2);
    fill(qts, 0, HW(1, 4));
    g_assert_cmphex(qtest_readl(qts, FB + SURF), ==, 0x02020101);
    qtest_quit(qts);
}

static void textured(QTestState *qts, float from, float du, float size)
{
    const float n = 16;
    Vertex a = { 0, 0, .s = from / size };
    Vertex b = { n, 0, .s = (from + n * du) / size };
    Vertex c = { 0, n, .s = from / size, .t = n * du / size };

    triangle(qts, &a, &b, &c);
}

static void test_3d_filters(void)
{
    const uint32_t texels[] = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
        0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10,
    };
    const uint32_t two[] = { 0x00, 0x80, 0x40, 0x00 };
    QTestState *qts = m64_start();
    Vertex a = { 0, 0, .w = 1 }, b = { 8, 0, .s = 1, .w = 1.0f / 3 };
    Vertex c = { 0, 8, .w = 1 };

    /* Nearest, repeated and held at the border. */
    setup_3d(qts, TEXTURE | NO_MIPS);
    qtest_memwrite(qts, FB + TEX, texels, sizeof(texels));
    wr(qts, TEX_SIZE_PITCH, 0x222);
    textured(qts, -2, 1, 4);
    SHAPE(qts, "34123412", "78567856");
    wr(qts, TEX_CNTL, 1 << 17);
    textured(qts, -2, 1, 4);
    SHAPE(qts, "11123444", "55567888");
    wr(qts, TEX_CNTL, 1 << 18);
    textured(qts, 0, 1, 4);
    g_assert_cmphex(pixel(qts, 1, 2), ==, 0x0a);
    g_assert_cmphex(pixel(qts, 1, 6), ==, 0x0e);

    /* Four texels around the sample. */
    setup_3d(qts, TEXTURE | NO_MIPS | MAG_2X2);
    qtest_memwrite(qts, FB + TEX, two, sizeof(two));
    wr(qts, TEX_SIZE_PITCH, 0x111);
    wr(qts, TEX_CNTL, 3 << 17);
    textured(qts, 0, 0.25, 2);
    g_assert_cmphex(pixel(qts, 0, 0), ==, 0);
    g_assert_cmphex(pixel(qts, 2, 0), ==, 0x10);
    g_assert_cmphex(pixel(qts, 3, 0), ==, 0x30);
    g_assert_cmphex(pixel(qts, 7, 0), ==, 0x80);
    g_assert_cmphex(pixel(qts, 0, 2), ==, 0x08);
    g_assert_cmphex(pixel(qts, 2, 2), ==, 0x15);     /* (16 * 7 + 56) / 8 */

    /*
     * Perspective: S = 1 and W = 1/3 at the right end give s / w = x / (4 -
     * x / 4) / 3 at x.  With TEX_ST_DIRECT the product is in S already.
     */
    setup_3d(qts, TEXTURE | NO_MIPS);
    qtest_memwrite(qts, FB + TEX, texels, sizeof(texels));
    wr(qts, TEX_SIZE_PITCH, 0x022);
    triangle(qts, &a, &b, &c);
    SHAPE(qts, "1111223");
    b.s = 1.0f / 3;
    wr(qts, TEX_CNTL, 1 << 19);
    triangle(qts, &a, &b, &c);
    SHAPE(qts, "1111223");
    qtest_quit(qts);
}

/*
 * The smaller maps of a texture.  "If a step of 1 pixel is greater than 1
 * texel", the next map is taken (3D RAGE RRG p. 6-6); LOD_BIAS moves that up
 * by sixteenths.
 */
static void test_3d_mip_maps(void)
{
    static const struct {
        uint32_t min, bias;
        float stride;
        uint32_t pixel;
    } steps[] = {
        { 0, 0, 0.5, 0x10 }, { 0, 0, 1, 0x10 }, { 0, 0, 1.5, 0x20 },
        { 0, 0, 2, 0x20 }, { 0, 0, 2.5, 0x40 }, { 0, 0, 4, 0x40 },
        { 0, 0, 5, 0x80 }, { 0, 0, 64, 0x80 },
        { 0, 8, 1.5, 0x10 }, { 0, 8, 2, 0x20 },
        /* Half way between two maps, log2(stride) = 1.5 */
        { 1, 0, 2.828427f, 0x30 }, { 1, 0, 2, 0x20 }, { 1, 0, 0.5, 0x10 },
        { 2, 0, 2.5, 0x40 },
        { 3, 0, 2.5, 0x20 },
    };
    QTestState *qts = m64_start();

    setup_3d(qts, 0);
    wr(qts, TEX_SIZE_PITCH, 0x333);
    for (int i = 0; i < 4; i++) {
        for (int n = 0; n < 64 >> (2 * i); n++) {
            qtest_writel(qts, FB + TEX + i * 0x1000 + n * 4, 0x10 << i);
        }
        wr(qts, TEX_0_OFFSET + 3 - i, TEX + i * 0x1000);
    }
    for (int i = 0; i < ARRAY_SIZE(steps); i++) {
        wr(qts, SCALE_3D_CNTL, TEXTURE | MAG_2X2 | MINIFY(steps[i].min));
        wr(qts, TEX_CNTL, steps[i].bias);
        textured(qts, 0, steps[i].stride, 8);
        g_assert_cmphex(pixel(qts, 1, 1), ==, steps[i].pixel);
    }
    wr(qts, SCALE_3D_CNTL, TEXTURE | NO_MIPS);
    textured(qts, 0, 4, 8);
    g_assert_cmphex(pixel(qts, 1, 1), ==, 0x10);
    qtest_quit(qts);
}

/* What becomes of a texel, the vertex colour and the pixel that is there. */
static void test_3d_pixel_functions(void)
{
    enum { ALWAYS = 7 << 4 | 1 };
    static const struct {
        uint32_t cntl, tex_cntl, alpha_cntl;
        uint32_t texel, argb, spec, dst;
        uint32_t pixel;
    } f[] = {
        /* TEX_LIGHT_FCN */
        { 0, 0, 0, 0x80406080, 0x40ff8000, 0, 0, 0x406080 },
        { LIGHT(1), 0, 0, 0x80406080, 0x40ff8000, 0, 0, 0x403000 },
        { LIGHT(2) | TEX_ALPHA, 0, 0, 0x00406080, 0x40ff8000, 0, 0, 0xff8000 },
        { LIGHT(2) | TEX_ALPHA, 0, 0, 0xff406080, 0x40ff8000, 0, 0, 0x406080 },
        /* SPECULAR_LIGHT_EN saturates. */
        { LIGHT(1), 0, 1u << 31, 0xffc0c0c0, 0xffffffff, 0x101080, 0,
          0xd0d0ff },
        /* ALPHA_DST_SEL: 0, 1, As, 1 - As, Ad, 1 - Ad */
        { 0, 0, 1 << 8, 1, 0x40000000, 0, 0x30000000, 0xff000001 },
        { 0, 0, 4 << 8, 1, 0x40000000, 0, 0x30000000, 0x40000001 },
        { 0, 0, 5 << 8, 1, 0x40000000, 0, 0x30000000, 0xbf000001 },
        { 0, 0, 6 << 8, 1, 0x40000000, 0, 0x30000000, 0x30000001 },
        { 0, 0, 7 << 8, 1, 0x40000000, 0, 0x30000000, 0xcf000001 },
        /* The source alpha: of the texel, and both with ALPHA_MOD_MSB. */
        { TEX_ALPHA, 0, 4 << 8, 0x80000001, 0x40000000, 0, 0, 0x80000001 },
        { TEX_ALPHA, 0, 4 << 8 | 0x80, 0x80000001, 0x40000000, 0, 0,
          0x20000001 },
        { TEX_ALPHA | LIGHT(2), 0, 4 << 8, 0xff000001, 0x40000000, 0, 0,
          0x40000001 },
        /* The low bit of the texel's alpha as a mask. */
        { TEX_ALPHA | AMASK, 0, 4 << 8, 0xfe000001, 0x40000000, 0, 7, 7 },
        { TEX_ALPHA | AMASK, 0, 4 << 8, 0x01000001, 0x40000000, 0, 7,
          0x40000001 },
        { TEX_ALPHA | AMASK | AMASK_MODE, 0, 4 << 8, 0xfe000001, 0x40000000, 0,
          7, 0x40000001 },
        { TEX_ALPHA | AMASK | AMASK_MODE, 0, 4 << 8, 0x01000001, 0x40000000, 0,
          7, 0xff000001 },
        /* The alpha test, on the texel's and on the source alpha */
        { TEX_ALPHA, 0, 0x80 << 16 | 1 << 4 | 1, 0x7f000001, 0, 0, 7, 1 },
        { TEX_ALPHA, 0, 0x80 << 16 | 1 << 4 | 1, 0x80000001, 0, 0, 7, 7 },
        { TEX_ALPHA, 0, 0x80 << 16 | 4 << 4 | 1, 0x80000001, 0, 0, 7, 1 },
        { 0, 0, 0x80 << 16 | 1 << 4 | 1, 0x7f000001, 0, 0, 7, 7 },
        { 0, 0, 0x80 << 16 | 1 << 12 | 1 << 4 | 1, 1, 0x7f000000, 0, 7, 1 },
        { 0, 0, 1, 1, 0, 0, 7, 7 },
        { 0, 0, ALWAYS, 1, 0, 0, 7, 1 },
        /* Blending */
        { BLEND(4, 5), 0, 0, 0xffffff, 0x80000000, 0, 0x404040, 0xa0a0a0 },
        { BLEND(1, 1), 0, 0, 0x908070, 0, 0, 0x808080, 0xffffe0 + 0x10 },
        { BLEND(0, 1), 0, 0, 0xffffff, 0, 0, 0x112233, 0x112233 },
        { BLEND(2, 0), 0, 0, 0xffffff, 0, 0, 0x112233, 0x112233 },
        { BLEND(3, 2), 0, 0, 0xff00ff, 0, 0, 0x40ff80, 0xff00ff },
        { BLEND(6, 7), 0, 0, 0xffffff, 0, 0, 0xff000000, 0xffffff },
        { BLEND(6, 7), 0, 0, 0xffffff, 0, 0, 0x00123456, 0x123456 },
        /* Mesa: bit 13 makes the source factor min(As, 1 - Ad). */
        { BLEND(4, 1) | BIT_13, 0, 0, 0xffffff, 0xc0000000, 0, 0xbf000000,
          0x404040 },
        /* Fog: the colour of DP_FRGD_CLR, the factor from the vertex */
        { FOG, 0, 0, 0xffffff, 0, 0xff000000, 0x123456, 0xffffff },
        { FOG, 0, 0, 0xffffff, 0, 0x00000000, 0x123456, 0x0000aa },
        /* The second texture, 0x80ff8040: 8/16 of it, its alpha */
        { 0, 1 << 8 | 8 << 4, 0, 0x808080, 0, 0, 0, 0xbf8060 },
        { 0, 1 << 8 | 1 << 13, 0, 0x808080, 0, 0, 0, 0xc08060 },
        { 0, 1 << 8 | 1 << 9, 0, 0x808080, 0, 0, 0, 0x804020 },
        { LIGHT(1), 1 << 8 | 2 << 9, 0, 0x808080, 0xff404040, 0, 0, 0xffa060 },
    };
    QTestState *qts = m64_start();

    setup_3d(qts, 0);
    qtest_writel(qts, FB + TEX2, 0x80ff8040);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(6) | COMP_FMT(6) | 6);
    for (int i = 0; i < ARRAY_SIZE(f); i++) {
        Vertex v = { .argb = f[i].argb, .spec = f[i].spec };

        qtest_writel(qts, FB + TEX, f[i].texel);
        qtest_writel(qts, FB + SURF, f[i].dst);
        wr(qts, SCALE_3D_CNTL, TEXTURE | NO_MIPS | f[i].cntl);
        wr(qts, TEX_CNTL, f[i].tex_cntl);
        wr(qts, ALPHA_TST_CNTL, f[i].alpha_cntl);
        corner(qts, 2, v);
        g_test_message("function %d", i);
        g_assert_cmphex(pixel(qts, 0, 0), ==, f[i].pixel);
    }
    qtest_quit(qts);
}

/* The second texture with its own coordinates, and as a map of shadows. */
static void test_3d_compositing(void)
{
    const uint32_t texels[] = { 0x010101, 0x020202, 0x030303, 0x040404 };
    QTestState *qts = m64_start();

    setup_3d(qts, TEXTURE | NO_MIPS);
    qtest_writel(qts, FB + TEX, 0xffffff);
    qtest_memwrite(qts, FB + TEX2, texels, sizeof(texels));
    wr(qts, DP_PIX_WIDTH, TEX_FMT(6) | COMP_FMT(6) | 6);
    wr(qts, TEX_SIZE_PITCH, 0x022 << 16);
    wr(qts, TEX_CNTL, 1u << 31 | 1 << 8 | 1 << 9);
    for (int i = 0; i < 3; i++) {
        static const uint32_t from[] = { 0x1ca, 0x1cd, 0x1a8 };

        wr1(qts, from[i], fbits(i == 1 ? 1 : 0));
        wr1(qts, from[i] + 1, 0);
        wr1(qts, from[i] + 2, fbits(1));
    }
    corner(qts, 4, (Vertex) { .s = 0.5 });
    SHAPE(qts, "123");

    /* The specular colour where the map has the number of the triangle. */
    wr(qts, TEX_CNTL, 1u << 31 | 1 << 8 | 2 << 9);
    wr(qts, ALPHA_TST_CNTL, 1 << 30);
    wr(qts, COMPOSITE_SHADOW_ID, 0x020202);
    qtest_writel(qts, FB + TEX, 0x01);
    corner(qts, 4, (Vertex) { .spec = 0x05 });
    SHAPE(qts, "161");
    qtest_quit(qts);
}

/* 16 bits of depth in a buffer of its own, and the eight tests (RRG Z_CNTL). */
static void test_3d_depth(void)
{
    static const bool pass[8][3] = {
        { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 },
        { 0, 1, 1 }, { 0, 0, 1 }, { 1, 0, 1 }, { 1, 1, 1 },
    };
    QTestState *qts = m64_start();
    Vertex a = { 0, 0, .argb = 1, .z = 0 }, b = { 16, 0, .argb = 1, .z = 1 };
    Vertex c = { 0, 16, .argb = 1, .z = 0 };

    setup_3d(qts, SHADE);
    for (int fn = 0; fn < 8; fn++) {
        for (int i = 0; i < 3; i++) {
            Vertex v = { .argb = 1, .z = (0x7fff + i) / 65535.0 };

            qtest_writew(qts, FB + ZBUF, 0x8000);
            wr(qts, Z_CNTL, fn << 4 | 1);
            corner(qts, 2, v);
            SHAPE(qts, pass[fn][i] ? "1" : ".");
            g_assert_cmphex(qtest_readw(qts, FB + ZBUF), ==, 0x8000);
            wr(qts, Z_CNTL, 1 << 8 | fn << 4 | 1);
            corner(qts, 2, v);
            SHAPE(qts, pass[fn][i] ? "1" : ".");
            g_assert_cmphex(qtest_readw(qts, FB + ZBUF), ==,
                            pass[fn][i] ? 0x7fff + i : 0x8000);
        }
    }
    /* A slope, on the second line with the pitch of the depth buffer. */
    wr(qts, Z_CNTL, 1 << 8 | 7 << 4 | 1);
    wr(qts, Z_OFF_PITCH, OFF_PITCH(ZBUF, 32));
    triangle(qts, &a, &b, &c);
    g_assert_cmphex(qtest_readw(qts, FB + ZBUF + 64), ==, 0x07ff);
    g_assert_cmphex(qtest_readw(qts, FB + ZBUF + 64 + 2 * 8), ==, 0x87ff);

    /* A pixel that another test drops leaves the depth. */
    qtest_writew(qts, FB + ZBUF, 0x1234);
    wr(qts, ALPHA_TST_CNTL, 1);
    triangle(qts, &a, &b, &c);
    g_assert_cmphex(qtest_readw(qts, FB + ZBUF), ==, 0x1234);

    /* Z_SRC: the interpolator is added to the pixels of a blit source. */
    setup_3d(qts, SHADE);
    for (unsigned i = 0; i < 9; i++) {
        wr(qts, RED_X_INC + i, 0);
    }
    wr(qts, Z_START, 0x0123 << 15);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(6) | 4 << 8 | 6);
    wr(qts, Z_CNTL, 1 << 8 | 7 << 4 | 2 | 1);
    qtest_writel(qts, FB + SRC, 0x40003000);
    fill(qts, 0, HW(1, 2));
    g_assert_cmphex(qtest_readl(qts, FB + ZBUF), ==, 0x41233123);
    qtest_quit(qts);
}

/* The 2D data path around the pipe, and fewer bits for a pixel. */
static void test_3d_datapath(void)
{
    const uint32_t texels[] = { 0x010101, 0x020202 };
    QTestState *qts = m64_start();

    /* A hole where the texel is the key. */
    setup_3d(qts, TEXTURE | NO_MIPS);
    qtest_memwrite(qts, FB + TEX, texels, sizeof(texels));
    wr(qts, TEX_SIZE_PITCH, 0x011);
    wr(qts, CLR_CMP_CLR, 0x010101);
    wr(qts, CLR_CMP_MSK, 0xffffff);
    wr(qts, CLR_CMP_CNTL, 2 << 24 | 5);
    textured(qts, 0, 1, 2);
    SHAPE(qts, ".2.2.2");
    /* A filter takes the key from the four texels, or the nearest one. */
    wr(qts, SCALE_3D_CNTL, TEXTURE | NO_MIPS | MAG_2X2);
    textured(qts, 0, 0.25, 2);
    SHAPE(qts, "........");
    wr(qts, SCALE_3D_CNTL, TEXTURE | NO_MIPS | MAG_2X2 | NEAREST_TEX_VIS);
    textured(qts, 0, 0.25, 2);
    SHAPE(qts, "....2222");

    /* A stipple, and a mix. */
    setup_3d(qts, SHADE);
    wr(qts, DP_SRC, MONO_IS_PATTERN | BOTH_ARE_3D);
    wr(qts, PAT_REG0, 0xaaaaaaaa);
    wr(qts, DP_MIX, 0x00070003);
    corner(qts, 7, (Vertex) { .argb = 1 });
    SHAPE(qts, "1.1.1.");
    wr(qts, DP_SRC, BOTH_ARE_3D);
    wr(qts, DP_MIX, 0x00050003);
    qtest_writel(qts, FB + SURF, 0xff);
    corner(qts, 2, (Vertex) { .argb = 0x0f });
    g_assert_cmphex(pixel(qts, 0, 0), ==, 0xf0);

    /* RGB 565 and ARGB 4444: cut off, rounded, and dithered around it. */
    setup_3d(qts, SHADE);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(6) | 4);
    corner(qts, 16, (Vertex) { .argb = 0x844284 });
    g_assert_cmphex(qtest_readw(qts, FB + SURF), ==, 0x8210);
    wr(qts, SCALE_3D_CNTL, SHADE | ROUND_EN);
    corner(qts, 16, (Vertex) { .argb = 0x844284 });
    g_assert_cmphex(qtest_readw(qts, FB + SURF), ==, 0x8a31);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(6) | 15);
    wr(qts, SCALE_3D_CNTL, SHADE);
    wr(qts, ALPHA_TST_CNTL, 4 << 8);
    corner(qts, 16, (Vertex) { .argb = 0x9f8f7f6f });
    g_assert_cmphex(qtest_readw(qts, FB + SURF), ==, 0x9876);
    /* White times the alpha of the frame buffer, 0x99. */
    wr(qts, SCALE_3D_CNTL, SHADE | 1 << 11 | 6 << 16);
    corner(qts, 16, (Vertex) { .argb = 0xffffffff });
    g_assert_cmphex(qtest_readw(qts, FB + SURF), ==, 0xf999);
    wr(qts, ALPHA_TST_CNTL, 0);
    wr(qts, DP_PIX_WIDTH, TEX_FMT(6) | 4);
    for (int mode = 0; mode < 2; mode++) {
        int up = 0;

        wr(qts, SCALE_3D_CNTL, SHADE | DITHER_EN | mode * DITHER_TABLE);
        fill(qts, 0, HW(0, 0));
        corner(qts, 16, (Vertex) { .argb = 0x000004 });
        for (int i = 0; i < 16; i++) {
            up += qtest_readw(qts, FB + SURF + i / 4 * PITCH * 2 + i % 4 * 2);
        }
        g_assert_cmpint(up, ==, 8);
    }
    qtest_quit(qts);
}

/*
 * SRC_3D_SEL: the source pixels come from HOST_DATA, one for each doubleword
 * at bit 0, in the format of DP_SCALE_PIX_WIDTH (RRG HOST_DATA).
 */
static void test_3d_host_source(void)
{
    static const struct {
        unsigned fmt;
        uint32_t data, pixel;
    } f[] = {
        { 3, 0xffff7c1f, 0xff00ff }, { 4, 0xffff07e0, 0x00ff00 },
        { 6, 0x55123456, 0x55123456 }, { 7, 0xffffffe0, 0xff0000 },
        { 9, 0xffffff5a, 0x5a5a5a }, { 15, 0xffff8f0f, 0x88ff00ff },
    };
    QTestState *qts = m64_start();

    for (int i = 0; i < ARRAY_SIZE(f); i++) {
        setup_3d(qts, SHADE | SRC_3D_SEL | PIX_EXPAND);
        wr(qts, ALPHA_TST_CNTL, 4 << 8);
        wr(qts, DP_PIX_WIDTH, TEX_FMT(f[i].fmt) | 6);
        fill(qts, 0, HW(2, 2));
        for (int n = 0; n < 4; n++) {
            g_assert_cmphex(pixel(qts, n & 1, n >> 1), ==, 0);
            wr(qts, HOST_DATA0, f[i].data);
            g_assert_cmphex(pixel(qts, n & 1, n >> 1) & 0xffffff, ==,
                            f[i].pixel & 0xffffff);
        }
        g_assert_cmphex(pixel(qts, 2, 0), ==, 0);
    }

    /* The colour key works on them as on texels. */
    setup_3d(qts, TEXTURE | NO_MIPS | SRC_3D_SEL);
    wr(qts, CLR_CMP_CLR, 0x010101);
    wr(qts, CLR_CMP_MSK, 0xffffff);
    wr(qts, CLR_CMP_CNTL, 2 << 24 | 5);
    fill(qts, 0, HW(1, 3));
    wr(qts, HOST_DATA0, 0x020202);
    wr(qts, HOST_DATA0, 0x010101);
    wr(qts, HOST_DATA0, 0x030303);
    SHAPE(qts, "2.3.");
    qtest_quit(qts);
}

/* SIGNED_DST_CLAMP: blending with differences in the frame buffer. */
static void test_3d_signed_destination(void)
{
    static const struct {
        uint32_t cntl, dst, src, pixel;
    } f[] = {
        { 0, 0x00f010ff, 0x204080, 0xff50ff },
        { SIGNED_DST_CLAMP, 0x00f010ff, 0x204080, 0x10507f },
        { SIGNED_DST_CLAMP, 0x0080c07f, 0x1040f0, 0x0000ff },
    };
    QTestState *qts = m64_start();

    for (int i = 0; i < ARRAY_SIZE(f); i++) {
        setup_3d(qts, SHADE | BLEND(1, 1) | f[i].cntl);
        qtest_writel(qts, FB + SURF, f[i].dst);
        corner(qts, 2, (Vertex) { .argb = f[i].src });
        g_assert_cmphex(pixel(qts, 0, 0) & 0xffffff, ==, f[i].pixel);
    }
    qtest_quit(qts);
}

/* ---- bus mastering (RRG sec 6.2, PRG sec 8.10) ---- */

#define BM_FRAME_BUF_OFFSET     0x160
#define BM_COMMAND              0x162
#define BM_GUI_TABLE            0x16e
#define BM_SYSTEM_TABLE         0x16f
#define BUS_MASTER_DIS          0x00000040
#define BUSMASTER_EOL_INT       0x02000000

/* Descriptors, two pages for lists of registers, and plain data in RAM. */
#define TABLE                   0x1000000
#define LIST                    0x1010000
#define LIST2                   0x1011000
#define DATA                    0x1020000

#define APER_REG(reg)           (0x7ffc00 + (reg) * 4)
#define HOLD                    0x40000000
#define LAST                    0x80000000
#define BM_START(op)            (0x300 | (op) << 10)

static void desc(QTestState *qts, uint32_t at, uint32_t frame, uint32_t addr,
                 uint32_t command)
{
    qtest_writel(qts, at, frame);
    qtest_writel(qts, at + 4, addr);
    qtest_writel(qts, at + 8, command);
    qtest_writel(qts, at + 12, 0);
}

/* Start the GUI transfer of SRC_CNTL: "the value you write does not matter". */
static void bm_start(QTestState *qts, unsigned op)
{
    wr(qts, SRC_CNTL, BM_START(op));
    wr(qts, DST_HEIGHT_WIDTH, HW(3, 3));
}

static uint32_t list(QTestState *qts, uint32_t at, const uint32_t *v, int n)
{
    for (int i = 0; i < n; i++) {
        qtest_writel(qts, at + i * 4, v[i]);
    }
    return n * 4;
}

#define LIST_AT(qts, at, ...) \
    list(qts, at, (const uint32_t []) { __VA_ARGS__ }, \
         ARRAY_SIZE(((const uint32_t []) { __VA_ARGS__ })))

/* The list of register writes, the "virtual FIFO". */
static void test_bm_registers(void)
{
    QTestState *qts = m64_start();
    uint32_t n;

    /* As ATI's sample BMGUI.C: pairs, of which one starts a draw. */
    n = LIST_AT(qts, LIST, DP_FRGD_CLR, B, DST_Y_X, YX(1, 1),
                DST_HEIGHT_WIDTH, HW(1, 2), DP_FRGD_CLR, A, DST_Y_X, YX(0, 4),
                DST_HEIGHT_WIDTH, HW(2, 1));
    desc(qts, TABLE, APER_REG(BM_ADDR), LIST, n | HOLD | LAST);
    wr1(qts, BM_GUI_TABLE, TABLE);
    bm_start(qts, 3);
    PICTURE(qts, "....#.",
                 ".oo.#.",
                 "......");
    g_assert_cmphex(rd1(qts, BM_GUI_TABLE), ==, TABLE + 16);
    g_assert_cmphex(rd1(qts, BM_FRAME_BUF_OFFSET), ==, APER_REG(BM_ADDR));
    g_assert_cmphex(rd1(qts, BM_COMMAND), ==, n | HOLD | LAST);

    /* A count writes registers that follow, also of block 1 with bit 8. */
    n = LIST_AT(qts, LIST, PAT_REG0 | 1 << 16, 0x01234567, 0x89abcdef,
                VERTEX_1 | 2 << 16, 1, 2, 3, SRC_CNTL, 0);
    desc(qts, TABLE, APER_REG(BM_ADDR), LIST, n | HOLD | LAST);
    wr1(qts, BM_GUI_TABLE, TABLE);
    bm_start(qts, 3);
    g_assert_cmphex(rd(qts, PAT_REG0), ==, 0x01234567);
    g_assert_cmphex(rd(qts, PAT_REG1), ==, 0x89abcdef);
    g_assert_cmphex(rd1(qts, VERTEX_1), ==, 1);
    g_assert_cmphex(rd1(qts, VERTEX_1 + 2), ==, 3);
    g_assert_cmphex(rd(qts, SRC_CNTL), ==, 0);

    /* The same through the register itself; another write resets it. */
    wr(qts, BM_ADDR, PAT_REG0 | 1 << 16);
    wr(qts, BM_ADDR, 1);
    wr(qts, BM_ADDR, 2);
    g_assert_cmphex(rd(qts, PAT_REG0), ==, 1);
    g_assert_cmphex(rd(qts, PAT_REG1), ==, 2);
    wr(qts, BM_ADDR, PAT_REG0);
    wr(qts, PAT_CNTL, 0);
    wr(qts, BM_ADDR, PAT_REG1);
    wr(qts, BM_ADDR, 3);
    g_assert_cmphex(rd(qts, PAT_REG0), ==, 1);
    g_assert_cmphex(rd(qts, PAT_REG1), ==, 3);

    /* Only the registers of the GUI engine are behind the FIFO. */
    n = rd(qts, CRTC_V_TOTAL_DISP);
    wr(qts, BM_ADDR, CRTC_V_TOTAL_DISP);
    wr(qts, BM_ADDR, ~n);
    g_assert_cmphex(rd(qts, CRTC_V_TOTAL_DISP), ==, n);

    /* Without the increment held, the data goes to registers in a row. */
    LIST_AT(qts, LIST, 5, 6);
    desc(qts, TABLE, APER_REG(PAT_REG0), LIST, 8 | LAST);
    wr1(qts, BM_GUI_TABLE, TABLE);
    bm_start(qts, 3);
    g_assert_cmphex(rd(qts, PAT_REG0), ==, 5);
    g_assert_cmphex(rd(qts, PAT_REG1), ==, 6);

    /* BUS_MASTER_DIS: a draw is a draw. */
    wr(qts, BUS_CNTL, rd(qts, BUS_CNTL) | BUS_MASTER_DIS);
    wr(qts, DP_FRGD_CLR, A);
    wr(qts, DST_Y_X, 0);
    wr(qts, DST_HEIGHT_WIDTH, HW(1, 2));
    PICTURE(qts, "##..");
    qtest_quit(qts);
}

/* The circular table of 16 KB, with a picture through BM_HOSTDATA. */
static void test_bm_ring(void)
{
    QTestState *qts = m64_start();
    const uint32_t end = TABLE + 16 * 1024;
    uint32_t n;

    n = LIST_AT(qts, LIST, DP_SRC, FRGD_IS_HOST, DP_PIX_WIDTH, 0x00020202,
                DST_Y_X, YX(1, 1), DST_HEIGHT_WIDTH, HW(2, 4));
    desc(qts, end - 32, APER_REG(BM_ADDR), LIST, n | HOLD);
    LIST_AT(qts, LIST2, 0x55aa55aa);
    desc(qts, end - 16, APER_REG(BM_HOSTDATA), LIST2, 4 | HOLD);
    LIST_AT(qts, LIST2 + 4, 0xaa5555aa);
    desc(qts, TABLE, APER_REG(BM_HOSTDATA), LIST2 + 4, 4 | HOLD | LAST);
    wr(qts, BM_GUI_TABLE_CMD, end - 32);
    bm_start(qts, 3);
    PICTURE(qts, "......",
                 ".#o#o.",
                 ".#oo#.",
                 "......");
    g_assert_cmphex(rd1(qts, BM_GUI_TABLE), ==, TABLE + 16);

    /* A table without an end does not run for ever. */
    for (int i = 0; i < 1024; i++) {
        desc(qts, TABLE + i * 16, APER_REG(BM_ADDR), LIST, 0);
    }
    bm_start(qts, 3);
    wr(qts, SRC_CNTL, 0);
    qtest_quit(qts);
}

/* System transfers, and the interrupt at their end. */
static void test_bm_system(void)
{
    QTestState *qts = m64_start();
    uint8_t want[8];

    for (int i = 0; i < 8; i++) {
        qtest_writeb(qts, DATA + 1 + i, i);
    }
    /* Bits 1:0 of the source are also those of the destination. */
    desc(qts, TABLE, SURF + 4, DATA + 1, 6);
    desc(qts, TABLE + 16, SURF + 16, DATA + 4, 2 | LAST);
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & BUSMASTER_EOL_INT, ==, 0);
    wr1(qts, BM_SYSTEM_TABLE, TABLE);
    for (int i = 0; i < 6; i++) {
        g_assert_cmphex(qtest_readb(qts, FB + SURF + 5 + i), ==, i);
    }
    g_assert_cmphex(qtest_readb(qts, FB + SURF + 4), ==, BG);
    g_assert_cmphex(qtest_readb(qts, FB + SURF + 11), ==, BG);
    g_assert_cmphex(qtest_readw(qts, FB + SURF + 16), ==, 0x0403);
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & BUSMASTER_EOL_INT, !=, 0);
    wr(qts, CRTC_INT_CNTL, BUSMASTER_EOL_INT);
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & BUSMASTER_EOL_INT, ==, 0);

    /* From the frame buffer; the largest transfer has 4096 bytes. */
    qtest_memset(qts, FB + SRC, 0x77, 4096);
    qtest_memset(qts, DATA, 0, 4100);
    desc(qts, TABLE, SRC, DATA, 4096 | LAST);
    wr1(qts, BM_SYSTEM_TABLE, TABLE | 1);
    g_assert_cmphex(qtest_readl(qts, DATA), ==, 0x77777777);
    g_assert_cmphex(qtest_readl(qts, DATA + 4092), ==, 0x77777777);
    g_assert_cmphex(qtest_readl(qts, DATA + 4096), ==, 0);
    g_assert_cmphex(rd(qts, CRTC_INT_CNTL) & BUSMASTER_EOL_INT, !=, 0);

    /* The same kinds in the place of a draw, and the foreground colour. */
    clear(qts);
    qtest_memset(qts, DATA, 0x66, 8);
    desc(qts, TABLE, SURF, DATA, 8 | LAST);
    wr1(qts, BM_GUI_TABLE, TABLE);
    bm_start(qts, 1);
    g_assert_cmphex(qtest_readl(qts, FB + SURF + 4), ==, 0x66666666);
    g_assert_cmphex(qtest_readl(qts, FB + SURF + 8), ==, BG * 0x01010101);
    desc(qts, TABLE + 16, SURF + 8, DATA, 4 | LAST);
    bm_start(qts, 0);
    g_assert_cmphex(qtest_readl(qts, DATA), ==, BG * 0x01010101);
    wr(qts, DP_FRGD_CLR, 0x04030201);
    desc(qts, TABLE + 32, 0, DATA + 1, 7 | LAST);
    bm_start(qts, 2);
    qtest_memread(qts, DATA + 1, want, 7);
    g_assert_cmpmem(want, 7, ((uint8_t []) { 1, 2, 3, 4, 1, 2, 3 }), 7);
    qtest_quit(qts);
}

static void fill_state_3d(QTestState *qts)
{
    for (unsigned i = VERTEX_1; i <= 0x1cf; i++) {
        if (i != VERTEX_1 + 7 && i != VERTEX_1 + 15 && i != VERTEX_1 + 23 &&
            i != ONE_OVER_AREA_UC) {
            wr1(qts, i, i * 0x01030507);
        }
    }
    wr(qts, TEX_PALETTE_INDEX, 0);
    for (unsigned i = 0; i < 256; i++) {
        wr(qts, TEX_PALETTE, i * 0x010203);
    }
}

static void read_state_3d(QTestState *qts, GArray *state)
{
    uint32_t v;

    for (unsigned i = VERTEX_1; i <= 0x1cf; i++) {
        v = rd1(qts, i);
        g_array_append_val(state, v);
    }
    wr(qts, TEX_PALETTE_INDEX, 0);
    for (unsigned i = 0; i < 256; i++) {
        v = rd(qts, TEX_PALETTE);
        g_array_append_val(state, v);
    }
    g_assert_cmphex(g_array_index(state, uint32_t, state->len - 1), ==,
                    255 * 0x010203);
}

static void wait_migration(QTestState *qts)
{
    const gint64 deadline = g_get_monotonic_time() + 60 * G_USEC_PER_SEC;

    for (;;) {
        QDict *rsp = qtest_qmp(qts, "{ 'execute': 'query-migrate' }");
        QDict *ret = qdict_get_qdict(rsp, "return");
        g_autofree char *status = g_strdup(
            qdict_get_try_str(ret, "status") ?: "none");

        qobject_unref(rsp);
        g_assert_cmpstr(status, !=, "failed");
        if (!strcmp(status, "completed")) {
            return;
        }
        g_assert_cmpint(g_get_monotonic_time(), <, deadline);
        g_usleep(1000);
    }
}

static void test_3d_migration(void)
{
    QTestState *qts = m64_start();
    g_autoptr(GArray) before = g_array_new(false, false, sizeof(uint32_t));
    g_autoptr(GArray) after = g_array_new(false, false, sizeof(uint32_t));
    g_autofree char *path = NULL;
    g_autofree char *uri = NULL;
    int fd;

    fd = g_file_open_tmp("mach64-XXXXXX.state", &path, NULL);
    g_assert_cmpint(fd, >=, 0);
    close(fd);
    uri = g_strdup_printf("file:%s", path);
    fill_state_3d(qts);
    read_state_3d(qts, before);
    qtest_qmp_assert_success(qts, "{ 'execute': 'migrate',"
                             " 'arguments': { 'uri': %s } }", uri);
    wait_migration(qts);
    qtest_quit(qts);

    qts = qtest_initf("-machine 460gx,vga=mach64 -m 256M -S -incoming %s", uri);
    wait_migration(qts);
    read_state_3d(qts, after);
    g_assert_cmpmem(before->data, before->len * 4, after->data,
                    after->len * 4);
    qtest_quit(qts);
    unlink(path);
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
    qtest_add_func("/mach64/gamma", test_gamma);
    qtest_add_func("/mach64/double-scan", test_double_scan);
    qtest_add_func("/mach64/display-disable", test_display_disable);
    qtest_add_func("/mach64/crtc-events", test_crtc_events);
    qtest_add_func("/mach64/refresh-rate", test_refresh_rate);
    qtest_add_func("/mach64/second-palette", test_second_palette);
    qtest_add_func("/mach64/dac-access", test_dac_access);
    qtest_add_func("/mach64/vga-aperture-regs", test_vga_aperture_regs);
    qtest_add_func("/mach64/single-registers", test_single_registers);
    qtest_add_func("/mach64/reset-values", test_reset_values);
    qtest_add_func("/mach64/3d-triangle", test_3d_triangle);
    qtest_add_func("/mach64/3d-interpolators", test_3d_interpolators);
    qtest_add_func("/mach64/3d-texture-formats", test_3d_texture_formats);
    qtest_add_func("/mach64/scaler-palette", test_scaler_palette);
    qtest_add_func("/mach64/3d-filters", test_3d_filters);
    qtest_add_func("/mach64/3d-mip-maps", test_3d_mip_maps);
    qtest_add_func("/mach64/3d-pixel-functions", test_3d_pixel_functions);
    qtest_add_func("/mach64/3d-compositing", test_3d_compositing);
    qtest_add_func("/mach64/3d-depth", test_3d_depth);
    qtest_add_func("/mach64/3d-datapath", test_3d_datapath);
    qtest_add_func("/mach64/3d-host-source", test_3d_host_source);
    qtest_add_func("/mach64/3d-signed-destination",
                   test_3d_signed_destination);
    qtest_add_func("/mach64/3d-migration", test_3d_migration);
    qtest_add_func("/mach64/bm-registers", test_bm_registers);
    qtest_add_func("/mach64/bm-ring", test_bm_ring);
    qtest_add_func("/mach64/bm-system", test_bm_system);
    return g_test_run();
}
