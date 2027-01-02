/*
 * QEMU ATI Mach64 "3D Rage" (DEV_4754) emulation
 *
 * A PCI display adapter with a VGA-compatible core (VGACommonState) plus the
 * classic Mach64 GUI (2D) engine.  Unlike the Rage 128 (hw/display/ati.c) this
 * chip has no command processor, ring, DMA or AGP: 2D is driven entirely by
 * synchronous MMIO register writes, so it never touches the 460GX AGP GART and
 * cannot hit the >4 GiB AGP-DRI hazard.  Guaranteed inbox drivers exist on
 * Windows XP SP1 / Server 2003 (ati.sys, PCI\VEN_1002&DEV_4754) and Debian
 * (atimisc/atyfb).  Registers per the ATI mach64 Register Reference Guide for
 * the 264VT and 3D RAGE (RRG-G02700).
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#include "qemu/osdep.h"
#include "qemu/cutils.h"
#include "mach64_int.h"
#include "mach64_regs.h"
#include "vga_regs.h"
#include "hw/core/qdev-properties.h"
#include "qemu/timer.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/error-report.h"
#include "qapi/error.h"
#include "migration/vmstate.h"
#include "ui/console.h"

static const GraphicHwOps *mach64_vga_hw_ops;
static GraphicHwOps mach64_hw_ops;

/*
 * Opt-in mode-set/scanout diagnostic (MACH64_TRACE=1 in the environment).
 * Logs the infrequent CRTC/DAC/clock register writes and the extended-mode
 * switch decision to stderr; never hooks a guest tight loop.
 */
static bool mach64_trace_on(void)
{
    static int on = -1;

    if (on < 0) {
        on = getenv("MACH64_TRACE") != NULL;
    }
    return on;
}

/* MACH64_TRACE=<n> raises the line cap; anything else keeps the default. */
#define MACH64_TRACE_LINE_CAP 40000UL

static unsigned long mach64_trace_cap(void)
{
    static unsigned long cap;

    if (cap == 0) {
        const char *v = getenv("MACH64_TRACE");
        uint64_t n = 0;

        if (v == NULL || qemu_strtou64(v, NULL, 0, &n) < 0 || n <= 1) {
            n = MACH64_TRACE_LINE_CAP;
        }
        cap = n;
    }
    return cap;
}
#define M64_TRACE(fmt, ...) do {                                        \
    if (mach64_trace_on()) {                                            \
        fprintf(stderr, "mach64: " fmt "\n", ##__VA_ARGS__);           \
    }                                                                   \
} while (0)

/* Deduplicated register-access trace (collapses poll loops). */
static void mach64_trace_access(char rw, unsigned reg, uint32_t val)
{
    static char last_rw;
    static unsigned last_reg = ~0u, rep;
    /*
     * Hard line cap: an A/B/A/B poll loop can defeat the consecutive-dedup
     * below, and this trace is reachable from a guest poll, so bound the output
     * so it cannot fill the disk (CLAUDE.md tight-loop rule).
     */
    static unsigned long emitted;

    if (!mach64_trace_on() || emitted >= mach64_trace_cap()) {
        return;
    }
    if (rw != last_rw || reg != last_reg) {
        if (rep) {
            fprintf(stderr, "mach64:   (repeated x%u)\n", rep);
            emitted++;
        }
        fprintf(stderr, "mach64: %c reg[%03x] %s %08x\n", rw, reg,
                rw == 'r' ? "->" : "<-", val);
        emitted++;
        if (emitted == mach64_trace_cap()) {
            fprintf(stderr, "mach64: (trace line cap reached, silencing)\n");
        }
        last_rw = rw;
        last_reg = reg;
        rep = 0;
    } else {
        rep++;
    }
}

#ifdef CONFIG_PIXMAN
#define MACH64_DEFAULT_PIXMAN 3
#else
#define MACH64_DEFAULT_PIXMAN 0
#endif

/* Bits per pixel of the draw engine's destination, 0 for a reserved width. */
int mach64_dst_bpp(const Mach64VGAState *s)
{
    switch (s->regs[DP_PIX_WIDTH] & DP_DST_PIX_WIDTH) {
    case PIX_WIDTH_1BPP:
        return 1;
    case PIX_WIDTH_8BPP:
    case FES_RGB332:
    case FES_Y8:
    case FES_RGB8:
        return 8;
    case PIX_WIDTH_15BPP:
    case PIX_WIDTH_16BPP:
    case FES_VYUY422:
        return 16;
    case FES_YVYU422:
    case FES_RGB4444:           /* the 3D RAGE has neither */
        return mach64_is_xl(s) ? 16 : 0;
    case PIX_WIDTH_24BPP:
        return 24;
    case PIX_WIDTH_32BPP:
    case FES_AYUV444:
        return 32;
    default:
        return 0;
    }
}

/*
 * The accelerator CRTC registers are not the VGA CRTC registers, and
 * CRTC_EXT_DISP_EN only selects which of the two drives the display (264VT/3D
 * RAGE RRG p. 1-3, and CRTC_GEN_CNTL p. 4-27).  vbe_update_vgaregs() in vga.c
 * rewrites these VGA registers while the VBE path drives the extended display,
 * so keep the guest's values aside and put them back when the VGA display
 * returns.  The XFree86 4.1 MMIO-only mach64 driver never writes the VGA
 * registers and relies on this to get the text console back.
 */
static const uint8_t mach64_held_gr[] = { VGA_GFX_MODE, VGA_GFX_MISC };
static const uint8_t mach64_held_cr[] = {
    VGA_CRTC_H_DISP, VGA_CRTC_OVERFLOW, VGA_CRTC_MAX_SCAN, VGA_CRTC_V_DISP_END,
    VGA_CRTC_OFFSET, VGA_CRTC_MODE, VGA_CRTC_LINE_COMPARE,
};
QEMU_BUILD_BUG_ON(ARRAY_SIZE(mach64_held_gr) !=
                  ARRAY_SIZE(((Mach64VGAState *)0)->vga_gr));
QEMU_BUILD_BUG_ON(ARRAY_SIZE(mach64_held_cr) !=
                  ARRAY_SIZE(((Mach64VGAState *)0)->vga_cr));

static uint8_t *mach64_held_reg(Mach64VGAState *s, uint32_t port)
{
    VGACommonState *vga = &s->vga;
    int i;

    if (!s->vga_held || vga_ioport_invalid(vga, port)) {
        return NULL;
    }
    if (port == VGA_GFX_D) {
        for (i = 0; i < ARRAY_SIZE(mach64_held_gr); i++) {
            if (mach64_held_gr[i] == vga->gr_index) {
                return &s->vga_gr[i];
            }
        }
    } else if (port == VGA_CRT_DC || port == VGA_CRT_DM) {
        for (i = 0; i < ARRAY_SIZE(mach64_held_cr); i++) {
            if (mach64_held_cr[i] == vga->cr_index) {
                return &s->vga_cr[i];
            }
        }
    }
    return NULL;
}

static void mach64_vga_hold(Mach64VGAState *s)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(mach64_held_gr); i++) {
        s->vga_gr[i] = s->vga.gr[mach64_held_gr[i]];
    }
    for (i = 0; i < ARRAY_SIZE(mach64_held_cr); i++) {
        s->vga_cr[i] = s->vga.cr[mach64_held_cr[i]];
    }
    s->vga_held = true;
}

static void mach64_vga_release(Mach64VGAState *s)
{
    VGACommonState *vga = &s->vga;
    uint8_t gr_index = vga->gr_index;
    int i;

    s->vga_held = false;
    for (i = 0; i < ARRAY_SIZE(mach64_held_cr); i++) {
        vga->cr[mach64_held_cr[i]] = s->vga_cr[i];
    }
    /* Through the port, so that vga.c remaps the legacy window for GR6. */
    for (i = 0; i < ARRAY_SIZE(mach64_held_gr); i++) {
        vga->gr_index = mach64_held_gr[i];
        vga_ioport_write(vga, VGA_GFX_D, s->vga_gr[i]);
    }
    vga->gr_index = gr_index;
}

/*
 * PALETTE2_SNOOP_EN: "everything written to primary palette will be written to
 * secondary palette as well" (RAGE XL RRG p. 4-95).
 */
static void mach64_palette_snoop(Mach64VGAState *s)
{
    const VGACommonState *vga = &s->vga;
    unsigned i = (uint8_t)(vga->dac_write_index - 1) * 3;

    if (mach64_is_xl(s) && (s->regs[DAC_CNTL] & DAC_PALETTE2_SNOOP_EN) &&
        !vga->dac_sub_index) {
        memcpy(&s->palette2[i], &vga->palette[i], 3);
    }
}

static uint32_t mach64_vga_ioport_read(void *opaque, uint32_t addr)
{
    Mach64VGAState *s = container_of(opaque, Mach64VGAState, vga);
    uint8_t *held = mach64_held_reg(s, addr);

    if (addr == VGA_PEL_MSK) {
        return extract32(s->regs[DAC_REGS], 16, 8);
    }
    return held ? *held : vga_ioport_read(opaque, addr);
}

static void mach64_vga_regs_update(Mach64VGAState *s);

static void mach64_vga_ioport_write(void *opaque, uint32_t addr, uint32_t val)
{
    Mach64VGAState *s = container_of(opaque, Mach64VGAState, vga);
    VGACommonState *vga = &s->vga;
    uint8_t *held = mach64_held_reg(s, addr);

    if (held) {
        if (addr == VGA_GFX_D) {
            *held = val & gr_mask[vga->gr_index];
        } else if (!(vga->cr[VGA_CRTC_V_SYNC_END] & VGA_CR11_LOCK_CR0_CR7) ||
                   vga->cr_index > VGA_CRTC_OVERFLOW) {
            *held = val;
        } else if (vga->cr_index == VGA_CRTC_OVERFLOW) {
            *held = (*held & ~0x10) | (val & 0x10);
        }
    }
    if (addr == VGA_PEL_MSK) {
        s->regs[DAC_REGS] = deposit32(s->regs[DAC_REGS], 16, 8, val);
    }
    /* Only CRTC_EXT_DISP_EN leaves the extended display. */
    vga->vbe_legacy_mode_switch = s->mode != EXT_MODE;
    vga_ioport_write(opaque, addr, val);
    if (addr == VGA_GFX_D) {
        mach64_vga_regs_update(s);
    } else if (addr == VGA_PEL_D) {
        mach64_palette_snoop(s);
    }
}

static const MemoryRegionPortio mach64_vga_portio_list[] = {
    { 0x04,  2, 1, .read = mach64_vga_ioport_read,
                   .write = mach64_vga_ioport_write }, /* 3b4 */
    { 0x0a,  1, 1, .read = mach64_vga_ioport_read,
                   .write = mach64_vga_ioport_write }, /* 3ba */
    { 0x10, 16, 1, .read = mach64_vga_ioport_read,
                   .write = mach64_vga_ioport_write }, /* 3c0 */
    { 0x24,  2, 1, .read = mach64_vga_ioport_read,
                   .write = mach64_vga_ioport_write }, /* 3d4 */
    { 0x2a,  1, 1, .read = mach64_vga_ioport_read,
                   .write = mach64_vga_ioport_write }, /* 3da */
    PORTIO_END_OF_LIST(),
};

/*
 * Translate the extended-CRTC registers into a linear-framebuffer mode by
 * driving the VGACommonState VBE machinery, exactly as hw/display/ati.c does.
 * When the extended display enable is clear we fall back to the VGA core.
 *
 * The display is blank with CRTC_EN clear, which "resets CRTC", with
 * CRTC_DISPLAY_DIS, and with a sync off, the DPMS states of the monitor
 * (RAGE XL RRG pp. 4-55..4-57).
 */
static void mach64_apply_mode(Mach64VGAState *s)
{
    VGACommonState *vga = &s->vga;

    M64_TRACE("switch_mode gen_cntl=%08x ext=%d en=%d htd=%08x vtd=%08x "
              "off_pitch=%08x pixw=%08x dac_cntl=%08x",
              s->regs[CRTC_GEN_CNTL],
              !!(s->regs[CRTC_GEN_CNTL] & CRTC_EXT_DISP_EN),
              !!(s->regs[CRTC_GEN_CNTL] & CRTC_EN),
              s->regs[CRTC_H_TOTAL_DISP], s->regs[CRTC_V_TOTAL_DISP],
              s->regs[CRTC_OFF_PITCH], s->regs[DP_PIX_WIDTH],
              s->regs[DAC_CNTL]);

    if (!(s->regs[CRTC_GEN_CNTL] & CRTC_EXT_DISP_EN)) {
        if (s->mode == EXT_MODE) {
            vga->ar_index |= BIT(5);
        }
        s->mode = VGA_MODE;
        vga->direct_palette = false;
        vbe_ioport_write_index(vga, 0, VBE_DISPI_INDEX_ENABLE);
        vbe_ioport_write_data(vga, 0, VBE_DISPI_DISABLED);
        vga->dac_8bit = !!(s->regs[DAC_CNTL] & DAC_8BIT_EN);
        if (s->vga_held) {
            mach64_vga_release(s);
        }
        M64_TRACE("  -> VGA_MODE");
        return;
    }

    s->mode = EXT_MODE;
    vga->direct_palette = true;
    /*
     * CRTC_EXT_DISP_EN selects the extended display over the VGA one (RAGE XL
     * RRG, CRTC_GEN_CNTL MM 0_07), so the attribute controller's PAS bit stops
     * gating the output -- but the VGA core keeps blanking the console while
     * that bit is clear (vga.c, GMODE_BLANK), and ati2drad programs the mode
     * through the extended registers alone.  hw/display/ati.c drives the same
     * bit from its own display enable.
     */
    if (!(s->regs[CRTC_GEN_CNTL] & CRTC_EN) ||
        (s->regs[CRTC_GEN_CNTL] &
         (CRTC_HSYNC_DIS | CRTC_VSYNC_DIS | CRTC_DISPLAY_DIS))) {
        vga->ar_index &= ~BIT(5);
    } else {
        vga->ar_index |= BIT(5);
    }
    if (!(s->regs[CRTC_GEN_CNTL] & CRTC_EN)) {
        return;
    }

    uint32_t htd = s->regs[CRTC_H_TOTAL_DISP];
    uint32_t vtd = s->regs[CRTC_V_TOTAL_DISP];
    int h = (((htd & CRTC_H_DISP) >> 16) + 1) * 8;
    int v = ((vtd & CRTC_V_DISP) >> 16) + 1;
    int pitch_px = ((s->regs[CRTC_OFF_PITCH] >> CRTC_PITCH_SHIFT) & 0x3ff) * 8;
    uint32_t offs = (s->regs[CRTC_OFF_PITCH] & CRTC_OFFSET_MASK) * 8;
    unsigned pw = (s->regs[CRTC_GEN_CNTL] & CRTC_PIX_WIDTH) >> CRTC_PIX_WIDTH_SHIFT;
    int bpp;

    switch (pw) {
    case PIX_WIDTH_8BPP:
        bpp = 8;
        break;
    case PIX_WIDTH_15BPP:
        bpp = 15;
        break;
    case PIX_WIDTH_16BPP:
        bpp = 16;
        break;
    case PIX_WIDTH_24BPP:
        bpp = 24;
        break;
    case PIX_WIDTH_32BPP:
        bpp = 32;
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "mach64: unsupported CRTC pix width %u\n", pw);
        M64_TRACE("  -> BAIL unsupported pix width %u", pw);
        return;
    }
    if (h <= 0 || v <= 0) {
        M64_TRACE("  -> BAIL bad geometry h=%d v=%d", h, v);
        return;
    }
    if (pitch_px <= 0) {
        pitch_px = h;
    }

    if (!s->vga_held &&
        !(vga->vbe_regs[VBE_DISPI_INDEX_ENABLE] & VBE_DISPI_ENABLED)) {
        mach64_vga_hold(s);
    }
    vbe_ioport_write_index(vga, 0, VBE_DISPI_INDEX_ENABLE);
    vbe_ioport_write_data(vga, 0, VBE_DISPI_DISABLED);
    vga->vbe_regs[VBE_DISPI_INDEX_XRES] = h;
    vga->vbe_regs[VBE_DISPI_INDEX_YRES] = v;
    vga->vbe_regs[VBE_DISPI_INDEX_BPP] = bpp;
    vbe_ioport_write_index(vga, 0, VBE_DISPI_INDEX_ENABLE);
    vbe_ioport_write_data(vga, 0, VBE_DISPI_ENABLED | VBE_DISPI_LFB_ENABLED |
                          VBE_DISPI_NOCLEARMEM |
                          (s->regs[DAC_CNTL] & DAC_8BIT_EN ?
                           VBE_DISPI_8BIT_DAC : 0));
    if (pitch_px) {
        vbe_ioport_write_index(vga, 0, VBE_DISPI_INDEX_VIRT_WIDTH);
        vbe_ioport_write_data(vga, 0, pitch_px);
    }
    int bypp = DIV_ROUND_UP(vga->vbe_regs[VBE_DISPI_INDEX_BPP], 8);
    bool dbl = s->regs[CRTC_GEN_CNTL] & CRTC_DBL_SCAN_EN;
    int lines = dbl ? DIV_ROUND_UP(v, 2) : v;
    bool off_ok = bypp &&
        (uint64_t)lines * pitch_px * bypp + offs <= vga->vbe_size;
    if (off_ok) {
        vga->vbe_start_addr = offs / 4;
    }
    if (dbl) {
        vga->cr[VGA_CRTC_MAX_SCAN] |= 0x80;
    }
    M64_TRACE("  -> EXT_MODE %dx%d bpp=%d pitch_px=%d offs=%#x start=%#x "
              "off_ok=%d vbe_size=%#x", h, v, bpp, pitch_px, offs,
              vga->vbe_start_addr, off_ok, vga->vbe_size);
}

/*
 * The pixel clock in Hz of VCLKn, 2 * XTALIN * N / (M * P) (RAGE PRO PRG
 * p. F-6), or 0.  No guide lists the post dividers of ALT_VCLKx_POST: they are
 * the ones of Linux atyfb.
 */
static uint32_t mach64_pixel_clock(Mach64VGAState *s, unsigned n)
{
    static const uint8_t post[] = { 1, 2, 4, 8, 3, 5, 6, 12 };
    const uint8_t *pll = s->pll_regs;
    uint64_t xtal = mach64_is_xl(s) ? 29500000 : 14318180;
    unsigned p = extract32(pll[PLL_VCLK_POST_DIV], n * 2, 2) |
                 extract32(pll[PLL_EXT_CNTL], n + 4, 1) << 2;

    if (!pll[PLL_REF_DIV] ||
        (pll[PLL_VCLK_CNTL] & PLL_VCLK_SRC_SEL) != PLL_VCLK_SRC_PLLVCLK) {
        return 0;
    }
    return MIN(2 * xtal * pll[PLL_VCLK0_FB_DIV + n] /
               (pll[PLL_REF_DIV] * post[p]), UINT32_MAX);
}

/*
 * VGA_CKSEL of GENMO selects the clock in a VGA mode, and CLOCK_SEL of
 * CLOCK_CNTL in the others (RAGE XL RRG p. 4-75); mach64_crtc_retime() has
 * the second.
 */
static void mach64_get_crtc_ext(VGACommonState *vga, VGACrtcExt *ext)
{
    Mach64VGAState *s = container_of(vga, Mach64VGAState, vga);

    if (!(s->regs[CRTC_GEN_CNTL] & CRTC_EXT_DISP_EN)) {
        ext->pixel_clock = mach64_pixel_clock(s, extract32(vga->msr, 2, 2));
    }
}

/* The overlay shows in the extended display mode only. */
static void mach64_switch_mode(Mach64VGAState *s)
{
    mach64_apply_mode(s);
    mach64_update_shadow(s);
    s->vga.update_retrace_info(&s->vga);
}

/* ---- hardware cursor ---- */

/*
 * "Each cursor pixel is defined by a 2-bit field": 00 cursor colour 0, 01
 * cursor colour 1, 10 transparent, 11 complement.  "Cursor pitch is always 64
 * pixels ... 16 bytes of data ... The pixel definition is specified in Intel
 * order.  The first pixel is defined in the low-order 2 bits of the low-order
 * byte in memory" (RAGE PRO PRG sec 6.4.3).
 *
 * The two halves of CUR_HORZ_VERT_OFF do not crop alike.  CUR_HORZ_OFF is a
 * shift: the first column displayed is CUR_HORZ_OFF, so the cursor is
 * 64 - CUR_HORZ_OFF wide.  Vertically there is no shift -- CUR_OFFSET already
 * addresses the first line to display, and CUR_VERT_OFF only shortens the
 * cursor to 64 - CUR_VERT_OFF lines.  The PRG's own SetHWCursorPos says so:
 * when the cursor runs off the top of the screen it raises CUR_VERT_OFF *and*
 * advances "CUR_OFFSET ... to point to the appropriate line in the cursor
 * definition", where the horizontal case moves CUR_HORZ_OFF alone.
 */
#define MACH64_CUR_CLR0         0
#define MACH64_CUR_CLR1         1
#define MACH64_CUR_TRANSPARENT  2

static unsigned mach64_cursor_pixel(const Mach64VGAState *s, uint32_t srcoff,
                                    unsigned row, unsigned col)
{
    uint8_t byte = s->vga.vram_ptr[srcoff + row * 16 + col / 4];

    return (byte >> ((col % 4) * 2)) & 3;
}

/*
 * "For controllers with integrated DACs (CT, ET), cursor color 0 going to the
 * internal DAC is 24 bits (CUR_CLR0_R, CUR_CLR0_G, CUR_CLR0_B) in all display
 * modes", in bits 31:24, 23:16 and 15:8; the index in bits 7:0 only drives the
 * VESA feature connector at 4 and 8 bpp (264VT and 3D RAGE RRG, CUR_CLR0; the
 * RAGE XL RRG has the same fields).  The PRG's "color indices" in pseudo color
 * modes (sec 6.4.3) is the external-DAC case.
 */
static uint32_t mach64_cursor_color(uint32_t clr)
{
    return (clr >> 8) | 0xff000000;
}

static void mach64_cursor_define(Mach64VGAState *s)
{
    uint32_t srcoff;
    unsigned hoff, voff;

    if (s->cursor_guest_mode) {
        return;
    }
    hoff = s->regs[CUR_HORZ_VERT_OFF] & 0x3f;
    voff = (s->regs[CUR_HORZ_VERT_OFF] >> 16) & 0x3f;
    srcoff = (s->regs[CUR_OFFSET] & 0x000fffff) * 8;
    if (srcoff > s->vga.vram_size - 64 * 16) {
        return;
    }
    if (!s->cursor) {
        s->cursor = cursor_alloc(64, 64);
    }
    for (unsigned y = 0; y < 64; y++) {
        for (unsigned x = 0; x < 64; x++) {
            uint32_t *px = &s->cursor->data[y * 64 + x];

            if (x + hoff >= 64 || y + voff >= 64) {
                *px = 0;
                continue;
            }
            switch (mach64_cursor_pixel(s, srcoff, y, x + hoff)) {
            case MACH64_CUR_CLR0:
                *px = mach64_cursor_color(s->regs[CUR_CLR0]);
                break;
            case MACH64_CUR_CLR1:
                *px = mach64_cursor_color(s->regs[CUR_CLR1]);
                break;
            case MACH64_CUR_TRANSPARENT:
                *px = 0;
                break;
            default:
                /* complement; ui/cursor.c marks such a pixel this way */
                *px = 0x80000000;
                break;
            }
        }
    }
    qemu_console_set_cursor(s->vga.con, s->cursor);
}

static bool mach64_cursor_enabled(Mach64VGAState *s)
{
    return !!(s->regs[GEN_TEST_CNTL] & GEN_CUR_EN);
}

static void mach64_cursor_invalidate(VGACommonState *vga)
{
    Mach64VGAState *s = container_of(vga, Mach64VGAState, vga);
    int size = mach64_cursor_enabled(s) ? 64 : 0;
    int x = s->regs[CUR_HORZ_VERT_POSN] & 0xffff;
    int y = (s->regs[CUR_HORZ_VERT_POSN] >> 16) & 0xffff;
    uint32_t off = (s->regs[CUR_OFFSET] & 0x000fffff) * 8;

    if (s->cursor_size != size || vga->hw_cursor_x != x ||
        vga->hw_cursor_y != y || s->cursor_offset != off) {
        vga_invalidate_scanlines(vga, vga->hw_cursor_y, vga->hw_cursor_y + 64);
        vga->hw_cursor_x = x;
        vga->hw_cursor_y = y;
        s->cursor_offset = off;
        s->cursor_size = size;
        if (size) {
            vga_invalidate_scanlines(vga, y, y + 64);
        }
    }
}

static void mach64_cursor_draw_line(VGACommonState *vga, uint8_t *d, int scr_y)
{
    Mach64VGAState *s = container_of(vga, Mach64VGAState, vga);
    uint32_t srcoff, color;
    /* With the CRTC off, the VGA core shows its own, maybe smaller, mode. */
    uint32_t h = surface_width(qemu_console_surface(vga->con));
    uint32_t *dp = (uint32_t *)d;
    unsigned hoff = s->regs[CUR_HORZ_VERT_OFF] & 0x3f;
    unsigned voff = (s->regs[CUR_HORZ_VERT_OFF] >> 16) & 0x3f;
    int row = scr_y - vga->hw_cursor_y;

    if (!mach64_cursor_enabled(s) || row < 0 || row + (int)voff >= 64) {
        return;
    }
    srcoff = (s->regs[CUR_OFFSET] & 0x000fffff) * 8;
    if (srcoff > s->vga.vram_size - 64 * 16) {
        return;
    }
    dp = &dp[vga->hw_cursor_x];
    for (int i = 0; i < 64 - (int)hoff; i++) {
        if (vga->hw_cursor_x + i >= h) {
            return;
        }
        switch (mach64_cursor_pixel(s, srcoff, row, i + hoff)) {
        case MACH64_CUR_CLR0:
            color = mach64_cursor_color(s->regs[CUR_CLR0]);
            break;
        case MACH64_CUR_CLR1:
            color = mach64_cursor_color(s->regs[CUR_CLR1]);
            break;
        case MACH64_CUR_TRANSPARENT:
            continue;
        default:
            color = dp[i] ^ 0x00ffffff;
            break;
        }
        dp[i] = color;
    }
}

/*
 * The VGA core calls these for a shadow surface only, which the guest cursor
 * and the overlay request through force_shadow.  The cursor sits above the
 * overlay.
 */
static void mach64_display_invalidate(VGACommonState *vga)
{
    Mach64VGAState *s = container_of(vga, Mach64VGAState, vga);

    mach64_ovl_invalidate(s);
    if (s->cursor_guest_mode) {
        mach64_cursor_invalidate(vga);
    }
}

static void mach64_display_draw_line(VGACommonState *vga, uint8_t *d,
                                     int scr_y)
{
    Mach64VGAState *s = container_of(vga, Mach64VGAState, vga);

    mach64_ovl_draw_line(s, d, scr_y);
    if (s->cursor_guest_mode) {
        mach64_cursor_draw_line(vga, d, scr_y);
    }
}

void mach64_update_shadow(Mach64VGAState *s)
{
    bool shadow = (s->cursor_guest_mode && mach64_cursor_enabled(s)) ||
                  mach64_ovl_active(s);

    if (s->vga.force_shadow != shadow) {
        s->vga.force_shadow = shadow;
        qemu_console_hw_invalidate(s->vga.con);
    }
}

/* ---- DAC palette access via the MMIO DAC_REGS byte window ---- */

/* The palette behind DAC_REGS; the second display itself is not modelled. */
static uint8_t *mach64_palette(Mach64VGAState *s)
{
    return mach64_is_xl(s) && (s->regs[DAC_CNTL] & DAC_PALETTE_ACCESS) ?
           s->palette2 : s->vga.palette;
}

static void mach64_dac_write(Mach64VGAState *s, unsigned byte, uint8_t val)
{
    VGACommonState *vga = &s->vga;

    switch (byte) {
    case 0: /* DAC_W_INDEX */
        vga->dac_write_index = val;
        vga->dac_sub_index = 0;
        break;
    case 1: /* DAC_DATA */
        mach64_palette(s)[vga->dac_write_index * 3 + vga->dac_sub_index] = val;
        if (++vga->dac_sub_index == 3) {
            vga->dac_sub_index = 0;
            vga->dac_write_index++;
            if (mach64_palette(s) == vga->palette) {
                mach64_palette_snoop(s);
            }
        }
        break;
    case 2: /* DAC_MASK */
        s->regs[DAC_REGS] = deposit32(s->regs[DAC_REGS], 16, 8, val);
        if (val != 0xff) {
            qemu_log_mask(LOG_UNIMP, "mach64: DAC_MASK %02x\n", val);
        }
        break;
    case 3: /* DAC_R_INDEX */
        vga->dac_read_index = val;
        vga->dac_sub_index = 0;
        break;
    }
}

static uint8_t mach64_dac_read(Mach64VGAState *s, unsigned byte)
{
    VGACommonState *vga = &s->vga;
    uint8_t v = 0;

    switch (byte) {
    case 0: /* DAC_W_INDEX */
        v = vga->dac_write_index;
        break;
    case 1: /* DAC_DATA */
        v = mach64_palette(s)[vga->dac_read_index * 3 + vga->dac_sub_index];
        if (++vga->dac_sub_index == 3) {
            vga->dac_sub_index = 0;
            vga->dac_read_index++;
        }
        break;
    case 2: /* DAC_MASK */
        v = extract32(s->regs[DAC_REGS], 16, 8);
        break;
    }
    return v;                   /* DAC_R_INDEX is write only */
}

#define MACH64_VSYNC_LINE 490   /* of the 525-line frame below */

/* Total and displayed lines of the synthetic raster. */
static void mach64_raster(Mach64VGAState *s, int *lines, int *vdisp)
{
    unsigned total = s->regs[CRTC_V_TOTAL_DISP] & 0x7ff;
    unsigned vd = (s->regs[CRTC_V_TOTAL_DISP] & CRTC_V_DISP) >> 16;

    /*
     * The CRTC free-runs: it generates raster timing (and therefore a toggling
     * vblank status) whenever the chip is powered, even before software programs
     * a custom mode.  When CRTC_V_TOTAL is still zero (unprogrammed, or reset
     * mid-init) fall back to a standard 525-line frame with 480 active lines so
     * the scanline counter keeps cycling; otherwise the count would be pinned at
     * 0 and the vblank status could never toggle, hanging any driver that waits
     * on it.
     */
    *lines = total ? (int)total + 1 : 525;
    *vdisp = vd ? (int)vd + 1 : 480;
}

/* Synthetic current scanline, so drivers polling CRTC_VLINE make progress. */
static uint32_t mach64_crtc_vline(Mach64VGAState *s)
{
    int lines, vdisp;

    mach64_raster(s, &lines, &vdisp);
    return ati_raster_line(&s->raster, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
                           lines);
}

/* True while the synthetic raster is in the vertical-blank region. */
static bool mach64_in_vblank(Mach64VGAState *s)
{
    int lines, vdisp;

    mach64_raster(s, &lines, &vdisp);
    return (int)mach64_crtc_vline(s) >= vdisp;
}

/*
 * CRTC_VLINE_INT and CRTC_VBLANK_INT of CRTC_INT_CNTL, and CRTC_VSYNC_INT of
 * CRTC_GEN_CNTL, each enabled by the bit below it (RRG pp. 4-51..4-56).
 */
void mach64_update_irq(Mach64VGAState *s)
{
    uint32_t ic = s->regs[CRTC_INT_CNTL];
    uint32_t gc = s->regs[CRTC_GEN_CNTL];

    pci_set_irq(&s->dev, (ic & ((ic & CRTC_INT_ENS) << 1)) ||
                         (gc & ((gc & CRTC_VSYNC_INT_EN) << 1)));
}

/*
 * Whether the raster has reached the start of @line since the last update, and
 * when it will be there next.
 */
static bool mach64_line_passed(const Mach64VGAState *s, int64_t now,
                               unsigned line, unsigned lines, int64_t *next)
{
    return ati_raster_passes(&s->raster, now, line, lines, next) !=
           ati_raster_passes(&s->raster, s->crtc_ns, line, lines, NULL);
}

/* The start of the vertical blank, as CRTC_VBLANK reports it. */
static void mach64_vblank(Mach64VGAState *s)
{
    uint32_t status = CRTC_VBLANK_INT;

    /*
     * VBLANK_BIT2 is VBLANK, or with HW_DEBUG.SEL_VBLANK_DBL_BUF the double
     * buffer of CRTC_OFFSET, which takes a pending offset now (RAGE XL RRG
     * p. 4-30, CRTC_OFF_PITCH).  Its status bit has no enable and drives no
     * interrupt.  ati2drad's vsync flip acknowledges bit 31 and waits for it
     * to come back: without it the flip status never reads done.
     *
     * The XL has one CRTC, so CRTC2_VBLANK_INT (bit 13) stays 0 (RRG
     * p. 4-52, "NOT supported").  ati2drad waits for bit 13 as well only
     * when IOCTL_VIDEO_SET_CURRENT_MODE returns a controller mask that
     * holds the second controller; on the XL its flips acknowledge bit 31
     * alone.
     */
    if (!(s->regs[HW_DEBUG] & HW_DEBUG_SEL_VBLANK_DBL_BUF) ||
        (s->regs[CRTC_OFF_PITCH] & CRTC_OFFSET_LOCK)) {
        status |= CRTC_VBLANK_BIT2_INT;
    }
    s->regs[CRTC_OFF_PITCH] &= ~CRTC_OFFSET_LOCK;
    status |= mach64_ovl_vblank(s);
    s->regs[CRTC_INT_CNTL] |= status;
}

/*
 * Set the status bits of the raster's events since the last call, enabled or
 * not.  The vertical blank also latches registers, so the timer always runs
 * for it, and for the other two while they raise an interrupt.
 */
static void mach64_crtc_update(Mach64VGAState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t next, at;
    unsigned vline = s->regs[CRTC_VLINE_CRNT_VLINE] & CRTC_VLINE;
    unsigned vsync = MACH64_VSYNC_LINE;
    int lines, vdisp;

    mach64_raster(s, &lines, &vdisp);
    if (s->regs[CRTC_V_TOTAL_DISP] & 0x7ff) {
        /* CRTC_V_SYNC_STRT is one less, like the totals. */
        vsync = (s->regs[CRTC_V_SYNC_STRT_WID] & 0x7ff) + 1;
    }
    if (mach64_line_passed(s, now, vdisp < lines ? vdisp : 0, lines, &next)) {
        mach64_vblank(s);
    }
    if (vline < lines) {
        if (mach64_line_passed(s, now, vline, lines, &at)) {
            s->regs[CRTC_INT_CNTL] |= CRTC_VLINE_INT;
        }
        if (s->regs[CRTC_INT_CNTL] & CRTC_VLINE_INT_EN) {
            next = MIN(next, at);
        }
    }
    if (vsync < lines) {
        if (mach64_line_passed(s, now, vsync, lines, &at)) {
            s->regs[CRTC_GEN_CNTL] |= CRTC_VSYNC_INT;
        }
        if (s->regs[CRTC_GEN_CNTL] & CRTC_VSYNC_INT_EN) {
            next = MIN(next, at);
        }
    }
    s->crtc_ns = now;
    timer_mod(&s->vblank_timer, next);
    mach64_update_irq(s);
}

static void mach64_crtc_timer(void *opaque)
{
    mach64_crtc_update(opaque);
}

/*
 * After a write to a register that sets the rate of the raster.  One that also
 * moves its lines needs a mach64_crtc_update() before the write as well: the
 * events up to there belong to the old raster.
 */
static void mach64_crtc_retime(Mach64VGAState *s)
{
    uint32_t v_total = s->regs[CRTC_V_TOTAL_DISP] & 0x7ff;
    int64_t ns = ATI_RASTER_DEFAULT_NS;

    mach64_crtc_update(s);
    if ((s->regs[CRTC_GEN_CNTL] & CRTC_EXT_DISP_EN) && v_total) {
        ns = ati_raster_frame_ns(
            mach64_pixel_clock(s, extract32(s->regs[CLOCK_CNTL], 0, 2)),
            (extract32(s->regs[CRTC_H_TOTAL_DISP], 0, 9) + 1) * 8,
            v_total + 1);
    }
    if (ns != s->raster.frame_ns) {
        ati_raster_set_rate(&s->raster, s->crtc_ns, ns);
        mach64_crtc_update(s);
    }
}

/*
 * CRT DDC bit-bang.  LCD register 7 (via LCD_INDEX/LCD_DATA) carries the two
 * open-drain I2C lines SCL=bit6, SDA=bit5: a written 0 drives the line low, a 1
 * releases it; a read samples the wired-AND line level.  Drive the shared
 * bitbang_i2c master, which clocks the i2c-ddc EDID slave, and latch the
 * resulting line levels for readback.
 */
/* DDC I2C bus decoder states (mach64_ddc_clock). */
enum { DDC_IDLE, DDC_ADDR, DDC_WRITE, DDC_READ };

/*
 * Decode the guest's SCL/SDA bit-bang into I2C transactions on s->ddc_bus.
 * Unlike hw/i2c/bitbang_i2c, SDA is modelled as a true open-drain wired-AND of
 * the master drive and the slave (s->ddc_slave_sda): a master that releases SDA
 * while the slave holds it low (reading an ACK/data bit with SCL high) is NOT
 * mistaken for a STOP.  The ATI miniport releases SDA to sample the ACK while
 * SCL is high, which bitbang_i2c would misread as a STOP.
 *
 * scl/sda_m are the master's line intents (1 = high/released, 0 = pulled low).
 */
static void mach64_ddc_clock(Mach64VGAState *s, int scl, int sda_m)
{
    I2CBus *bus = s->ddc_bus;
    int prev_scl = s->ddc_scl;
    int prev_sda = s->ddc_sda_m;

    if (scl && prev_scl) {
        /* SCL steady high: an SDA edge is a START or (open-drain) STOP. */
        if (prev_sda && !sda_m) {
            if (s->ddc_bus_state != DDC_IDLE) {
                i2c_end_transfer(bus);
            }
            s->ddc_bus_state = DDC_ADDR;
            s->ddc_cnt = 0;
            s->ddc_buf = 0;
            s->ddc_addr = -1;
            s->ddc_slave_sda = 1;
        } else if (!prev_sda && sda_m && s->ddc_slave_sda) {
            /* Line actually rose (slave not holding it low): STOP. */
            if (s->ddc_bus_state != DDC_IDLE) {
                i2c_end_transfer(bus);
            }
            s->ddc_bus_state = DDC_IDLE;
            s->ddc_addr = -1;
            s->ddc_slave_sda = 1;
        }
    } else if (scl && !prev_scl) {
        /* SCL rising: the receiver samples.  ddc_cnt: 0-7 data bits, 8 the ACK
         * bit, 9 = ACK clocked (waiting for the falling edge to advance). */
        switch (s->ddc_bus_state) {
        case DDC_ADDR:
        case DDC_WRITE:
            if (s->ddc_cnt < 8) {
                s->ddc_buf = (s->ddc_buf << 1) | (sda_m & 1);
                if (++s->ddc_cnt == 8) {
                    int nack;
                    if (s->ddc_bus_state == DDC_ADDR) {
                        s->ddc_addr = s->ddc_buf;
                        nack = i2c_start_transfer(bus, s->ddc_addr >> 1,
                                                  s->ddc_addr & 1);
                    } else {
                        nack = i2c_send(bus, s->ddc_buf);
                    }
                    s->ddc_slave_sda = nack ? 1 : 0;   /* drive the ACK low */
                }
            } else if (s->ddc_cnt == 8) {
                s->ddc_cnt = 9;                        /* master read the ACK */
            }
            break;
        case DDC_READ:
            if (s->ddc_cnt < 8) {
                s->ddc_cnt++;                          /* master read a bit */
            } else if (s->ddc_cnt == 8) {
                if (sda_m == 0) {                      /* master ACK: continue */
                    i2c_ack(bus);
                    s->ddc_read_nacked = 0;
                } else {                               /* master NACK: end */
                    i2c_nack(bus);
                    s->ddc_read_nacked = 1;
                }
                s->ddc_cnt = 9;
            }
            break;
        default:
            break;
        }
    } else if (!scl && prev_scl) {
        /* SCL falling: the transmitter sets up the next bit. */
        switch (s->ddc_bus_state) {
        case DDC_ADDR:
        case DDC_WRITE:
            if (s->ddc_cnt == 9) {                     /* ACK complete */
                s->ddc_slave_sda = 1;                  /* release the ACK */
                s->ddc_cnt = 0;
                s->ddc_buf = 0;
                if (s->ddc_addr >= 0 && (s->ddc_addr & 1)) {
                    s->ddc_bus_state = DDC_READ;
                    s->ddc_buf = i2c_recv(bus);
                    s->ddc_slave_sda = (s->ddc_buf >> 7) & 1;
                } else {
                    s->ddc_bus_state = DDC_WRITE;
                }
            }
            break;
        case DDC_READ:
            if (s->ddc_cnt < 8) {                      /* drive the next bit */
                s->ddc_slave_sda = (s->ddc_buf >> (7 - s->ddc_cnt)) & 1;
            } else if (s->ddc_cnt == 8) {
                s->ddc_slave_sda = 1;                  /* release for master ACK */
            } else {                                   /* cnt == 9: after ACK */
                s->ddc_cnt = 0;
                if (s->ddc_read_nacked) {
                    s->ddc_slave_sda = 1;              /* done; wait for STOP */
                } else {
                    s->ddc_buf = i2c_recv(bus);        /* fetch next byte */
                    s->ddc_slave_sda = (s->ddc_buf >> 7) & 1;
                }
            }
            break;
        default:
            break;
        }
    }

    s->ddc_scl = scl;
    s->ddc_sda_m = sda_m;
}

static void mach64_ddc_access(Mach64VGAState *s, unsigned byte, uint32_t data)
{
    bool sda_out, scl_out, sda_st, scl_st;
    int scl_m, sda_m, sda_line, sda_rd, scl_rd;

    /*
     * The miniport drives each line with a direction (byte 3) and a state
     * (byte 1); latch whichever byte it just wrote.  A line is pulled low only
     * when it is an output with state 0, otherwise it is released.
     */
    if (byte == MACH64_DDC_DIR_BYTE) {
        s->ddc_dir = data & (MACH64_DDC_SDA | MACH64_DDC_SCL);
    } else if (byte == MACH64_DDC_STATE_BYTE) {
        s->ddc_state = data & (MACH64_DDC_SDA | MACH64_DDC_SCL);
    } else {
        return;
    }

    sda_out = s->ddc_dir & MACH64_DDC_SDA;
    scl_out = s->ddc_dir & MACH64_DDC_SCL;
    sda_st  = s->ddc_state & MACH64_DDC_SDA;
    scl_st  = s->ddc_state & MACH64_DDC_SCL;

    scl_m = (scl_out && !scl_st) ? 0 : 1;
    sda_m = (sda_out && !sda_st) ? 0 : 1;
    mach64_ddc_clock(s, scl_m, sda_m);

    /* Byte-1 state reads back the driven value while an output, else the live
     * wired-AND bus level (so a released SDA senses the slave). */
    sda_line = sda_m & s->ddc_slave_sda;
    sda_rd = sda_out ? (sda_st ? 1 : 0) : sda_line;
    scl_rd = scl_out ? (scl_st ? 1 : 0) : scl_m;
    s->ddc_gpio = (sda_out ? MACH64_DDC_SDA_DIR : 0) |
                  (scl_out ? MACH64_DDC_SCL_DIR : 0) |
                  (sda_rd ? MACH64_DDC_SDA_ST : 0) |
                  (scl_rd ? MACH64_DDC_SCL_ST : 0);
}

/*
 * One byte through the hardware I2C engine, started by a write to byte 1 of
 * I2C_CNTL_0: START sends I2C_CNTL_1's data byte as the address, RECEIVE
 * reads a byte into it, else the byte is written; STOP ends the transfer.
 * The engine has no latency.  Nothing on the board answers on its pins, so
 * an address gets NACK and a read gets the pulled-up FFh; ati2mpad's
 * expander probe (0x70, 0x78, 0x76) then finds no multimedia chips.
 */
static void mach64_i2c_engine(Mach64VGAState *s)
{
    uint32_t cntl = s->regs[I2C_CNTL_0];
    uint8_t data = s->regs[I2C_CNTL_1] & I2C_DATA_PORT;
    bool nack = false;

    if (cntl & I2C_CNTL_START) {
        if (s->amc_active) {
            i2c_end_transfer(s->amc_bus);
        }
        nack = i2c_start_transfer(s->amc_bus, data >> 1, data & 1);
        s->amc_active = !nack;
    } else if (cntl & I2C_CNTL_RECEIVE) {
        data = s->amc_active ? i2c_recv(s->amc_bus) : 0xff;
        s->regs[I2C_CNTL_1] = (s->regs[I2C_CNTL_1] & ~I2C_DATA_PORT) | data;
    } else {
        nack = !s->amc_active || i2c_send(s->amc_bus, data);
    }
    if ((cntl & I2C_CNTL_STOP) && s->amc_active) {
        i2c_end_transfer(s->amc_bus);
        s->amc_active = false;
    }
    cntl &= ~(I2C_CNTL_STAT | I2C_CNTL_START | I2C_CNTL_STOP | I2C_CNTL_GO |
              I2C_CNTL_RECEIVE);
    s->regs[I2C_CNTL_0] = cntl | I2C_CNTL_DONE | (nack ? I2C_CNTL_NACK : 0);
}

/* Diagnostic wrapper: log the VBE/scanout state each render (MACH64_TRACE=1). */
static bool mach64_gfx_update(void *opaque)
{
    VGACommonState *vga = opaque;
    bool r = mach64_vga_hw_ops->gfx_update(opaque);

    if (mach64_trace_on()) {
        M64_TRACE("gfx_update vbe_en=%04x %ux%u bpp=%u start=%#x "
                  "graphic_mode=%d ret=%d",
                  vga->vbe_regs[VBE_DISPI_INDEX_ENABLE],
                  vga->vbe_regs[VBE_DISPI_INDEX_XRES],
                  vga->vbe_regs[VBE_DISPI_INDEX_YRES],
                  vga->vbe_regs[VBE_DISPI_INDEX_BPP],
                  vga->vbe_start_addr, vga->graphic_mode, r);
    }
    return r;
}

/* ---- MMIO register access ---- */

/*
 * GUI_TRAJ_CNTL is the composite view of DST_CNTL, SRC_CNTL, PAT_CNTL and
 * HOST_CNTL (RAGE XL RRG sec 5.2.9).  The engine reads the four, so a write
 * here has to reach them; native drivers set the trajectory through this
 * register alone.
 */
static void mach64_gui_traj_split(Mach64VGAState *s, uint32_t v)
{
    s->regs[DST_CNTL] = (v & GUI_TRAJ_DST_CNTL_MASK) >>
                        GUI_TRAJ_DST_CNTL_SHIFT;
    s->regs[SRC_CNTL] = (s->regs[SRC_CNTL] & SRC_BUS_MASTER) |
                        (v & GUI_TRAJ_SRC_CNTL_MASK) >>
                        GUI_TRAJ_SRC_CNTL_SHIFT;
    s->regs[PAT_CNTL] = (v & GUI_TRAJ_PAT_CNTL_MASK) >>
                        GUI_TRAJ_PAT_CNTL_SHIFT;
    s->regs[HOST_CNTL] = (v & GUI_TRAJ_HOST_CNTL_MASK) >>
                         GUI_TRAJ_HOST_CNTL_SHIFT;
}

static uint32_t mach64_gui_traj_compose(const Mach64VGAState *s)
{
    return ((s->regs[DST_CNTL] << GUI_TRAJ_DST_CNTL_SHIFT) &
            GUI_TRAJ_DST_CNTL_MASK) |
           ((s->regs[SRC_CNTL] << GUI_TRAJ_SRC_CNTL_SHIFT) &
            GUI_TRAJ_SRC_CNTL_MASK) |
           ((s->regs[PAT_CNTL] << GUI_TRAJ_PAT_CNTL_SHIFT) &
            GUI_TRAJ_PAT_CNTL_MASK) |
           ((s->regs[HOST_CNTL] << GUI_TRAJ_HOST_CNTL_SHIFT) &
            GUI_TRAJ_HOST_CNTL_MASK);
}

/*
 * Small dual paged apertures (RAGE PRO PRG sec 3.2.2.2): two 32 KiB windows at
 * 0xA0000 and 0xA8000 whose pages into the frame buffer are selected
 * independently for reads (MEM_VGA_RP_SEL) and writes (MEM_VGA_WP_SEL), the
 * low half of each register paging the first window and the high half the
 * second (RRG 0_2D/0_2E).  They reach the whole 8 MiB.
 *
 * ATI's adapter BIOS sizes video memory through them: for each candidate size
 * it writes a page-derived pattern to 32 bytes of every 32 KiB page and reads
 * it back (Rage II GT BIOS 113-38206-100, offsets 0x7B96 and 0x7CAA).  Without
 * the paging every page aliases onto the same window, every candidate above
 * one page fails, and the BIOS leaves MEM_CNTL's MEM_SIZE at 1 MiB.
 *
 * The PRG gates the apertures on accelerator or SVGA packed-pixel mode and
 * names CFG_MEM_VGA_AP_EN only as the gate for the memory-mapped registers.
 * We gate on CFG_MEM_VGA_AP_EN alone: guests that page these windows set it
 * first, and it is zero in every VGA and VBE path, so the banked VBE window at
 * 0xA0000 keeps the plain VGA behaviour.
 */
static hwaddr mach64_vga_aper_off(Mach64VGAState *s, hwaddr addr, bool write)
{
    uint32_t sel = s->regs[write ? MEM_VGA_WP_SEL : MEM_VGA_RP_SEL];
    uint32_t page;

    addr &= 0xffff;
    page = (addr & MEM_VGA_PAGE_SIZE) ? (sel >> MEM_VGA_PS1_SHIFT) & 0xffff
                                      : sel & MEM_VGA_PS0;
    /* Unpopulated address bits alias, which is what makes the sizing work. */
    return ((hwaddr)page * MEM_VGA_PAGE_SIZE + (addr & (MEM_VGA_PAGE_SIZE - 1)))
           % s->vga.vram_size;
}

static uint64_t mach64_vga_aper_read(void *opaque, hwaddr addr, unsigned size)
{
    Mach64VGAState *s = opaque;
    uint64_t val = 0;
    unsigned i;

    for (i = 0; i < size; i++) {
        val |= (uint64_t)s->vga.vram_ptr[mach64_vga_aper_off(s, addr + i,
                                                             false)] << (i * 8);
    }
    return val;
}

static void mach64_vga_aper_write(void *opaque, hwaddr addr, uint64_t data,
                                  unsigned size)
{
    Mach64VGAState *s = opaque;
    unsigned i;

    for (i = 0; i < size; i++) {
        hwaddr off = mach64_vga_aper_off(s, addr + i, true);

        s->vga.vram_ptr[off] = (data >> (i * 8)) & 0xff;
        memory_region_set_dirty(&s->vga.vram, off, 1);
    }
}

static const MemoryRegionOps mach64_vga_aper_ops = {
    .read = mach64_vga_aper_read,
    .write = mach64_vga_aper_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = { .min_access_size = 1, .max_access_size = 4 },
};

/*
 * Second half of the linear aperture.  Enabling the big aperture also enables
 * an 8 MiB big-endian view of the same frame buffer "at the standard linear
 * aperture address plus 8MB", which is why the part needs a 16 MiB BAR and why
 * CFG_MEM_AP_SIZE reads "2x8MB" (RAGE PRO PRG sec 3.2.2.3, RRG 0_37).  Windows'
 * miniport sizes the frame buffer as half the aperture, so an 8 MiB BAR made it
 * refuse every configuration above 4 MiB.
 */
static uint64_t mach64_be_aper_read(void *opaque, hwaddr addr, unsigned size)
{
    Mach64VGAState *s = opaque;
    uint64_t val = 0;
    unsigned i;

    for (i = 0; i < size; i++) {
        val |= (uint64_t)s->vga.vram_ptr[(addr + i) % s->vga.vram_size]
               << (i * 8);
    }
    return val;
}

static void mach64_be_aper_write(void *opaque, hwaddr addr, uint64_t data,
                                 unsigned size)
{
    Mach64VGAState *s = opaque;
    unsigned i;

    for (i = 0; i < size; i++) {
        hwaddr off = (addr + i) % s->vga.vram_size;

        s->vga.vram_ptr[off] = (data >> (i * 8)) & 0xff;
        memory_region_set_dirty(&s->vga.vram, off, 1);
    }
}

static const MemoryRegionOps mach64_be_aper_ops = {
    .read = mach64_be_aper_read,
    .write = mach64_be_aper_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .impl = { .min_access_size = 1, .max_access_size = 4 },
};

static void mach64_vga_aper_update(Mach64VGAState *s)
{
    memory_region_set_enabled(&s->vga_aper,
                              (s->regs[CONFIG_CNTL] & CFG_MEM_VGA_AP_EN) != 0);
}

/*
 * The register blocks also show at the top of the first 8 MB of the linear
 * aperture, block 0 at 7FFC00h unless BUS_APER_REG_DIS and block 1 at 7FF800h
 * with BUS_EXT_REG_EN, over the frame buffer (RRG-C04300-C 2.3.1, Table 2-8).
 */
static void mach64_aper_regs_update(Mach64VGAState *s)
{
    bool regs = !(s->regs[BUS_CNTL] & BUS_APER_REG_DIS);

    memory_region_set_enabled(&s->aper_block0, regs);
    memory_region_set_enabled(&s->aper_block1,
                              regs && (s->regs[BUS_CNTL] & BUS_EXT_REG_EN));
}

/*
 * And at the top of the VGA aperture, block 0 at BFC00h with CFG_MEM_VGA_AP_EN
 * and block 1 at BF800h with BUS_EXT_REG_EN as well, while GRPH_ADRSEL of GRA06
 * maps that part of the aperture (RRG-C04300-C 2.3.2, Table 2-9).
 */
static void mach64_vga_regs_update(Mach64VGAState *s)
{
    uint8_t misc = s->vga_held ? s->vga_gr[1] : s->vga.gr[VGA_GFX_MISC];
    unsigned adrsel = extract32(misc, 2, 2);
    bool regs = (s->regs[CONFIG_CNTL] & CFG_MEM_VGA_AP_EN) &&
                (adrsel == 0 || adrsel == 3);

    memory_region_set_enabled(&s->vga_block0, regs);
    memory_region_set_enabled(&s->vga_block1,
                              regs && (s->regs[BUS_CNTL] & BUS_EXT_REG_EN));
}

static uint64_t mach64_mm_read(void *opaque, hwaddr addr, unsigned size)
{
    Mach64VGAState *s = opaque;
    unsigned reg = MACH64_OFF_TO_REG(addr);
    unsigned byte = addr & 3;
    uint32_t val;

    if (reg >= MACH64_NREGS) {
        val = 0;
        if (!mach64_3d_setup_read(s, reg, &val) &&
            !mach64_bm_read(s, reg, &val)) {
            mach64_ovl_read(s, reg, &val);
        }
        mach64_trace_access('r', reg, val);
        return size < 4 ? (val >> (byte * 8)) & ((1u << (size * 8)) - 1) : val;
    }
    if (reg == LEAD_BRES_LNTH) {
        reg = DST_BRES_LNTH;
    }
    reg = mach64_reg_canonical(reg);

    switch (reg) {
    case CONFIG_CHIP_ID:
        /* type field = PCI device id, rev field [31:24] = PCI revision. */
        val = s->dev_id | ((uint32_t)s->chip_rev << 24);
        break;
    case GUI_STAT:
        /* Engine idle, and the whole command FIFO free (see GUI_FIFO_SHIFT). */
        val = (uint32_t)GUI_FIFO_PIO_DWORDS << GUI_FIFO_SHIFT;
        break;
    case FIFO_STAT:
        val = 0;           /* no entry filled: a wait for room passes */
        break;
    case CONFIG_CNTL:
    {
        /*
         * CFG_MEM_AP_LOC reports bits 31:22 of the linear aperture, which on
         * PCI the base address register fixes (RRG-C04300-C, CONFIG_CNTL).
         */
        pcibus_t base = pci_get_bar_addr(PCI_DEVICE(s), 0);

        val = (s->regs[CONFIG_CNTL] & ~CFG_MEM_AP_LOC) |
              (base == PCI_BAR_UNMAPPED ? 0 :
               ((uint32_t)(base >> 22) << 4) & CFG_MEM_AP_LOC);
        break;
    }
    case GUI_TRAJ_CNTL:
        val = mach64_gui_traj_compose(s);
        break;
    case CONFIG_STAT1:
        /* SUBSYS_DEV_ID 15:0, SUBSYS_VEN_ID 31:16 (RRG 0_25) */
        val = pci_get_word(s->dev.config + PCI_SUBSYSTEM_ID) |
              (uint32_t)pci_get_word(s->dev.config +
                                     PCI_SUBSYSTEM_VENDOR_ID) << 16;
        break;
    /* The registers of one field show it whichever register wrote it. */
    case DST_X:
        val = extract32(s->regs[DST_Y_X], 16, 14);
        break;
    case DST_Y:
        val = extract32(s->regs[DST_Y_X], 0, 15);
        break;
    case DST_WIDTH:
        val = extract32(s->regs[DST_HEIGHT_WIDTH], 16, 14);
        break;
    case DST_HEIGHT:
        val = extract32(s->regs[DST_HEIGHT_WIDTH], 0, 15);
        break;
    case SRC_X:
        val = extract32(s->regs[SRC_Y_X], 16, 14);
        break;
    case SRC_Y:
        val = extract32(s->regs[SRC_Y_X], 0, 15);
        break;
    case SRC_WIDTH1:
        val = extract32(s->regs[SRC_HEIGHT1_WIDTH1], 16, 14);
        break;
    case SRC_HEIGHT1:
        val = extract32(s->regs[SRC_HEIGHT1_WIDTH1], 0, 15);
        break;
    case SRC_X_START:
        val = extract32(s->regs[SRC_Y_X_START], 16, 14);
        break;
    case SRC_Y_START:
        val = extract32(s->regs[SRC_Y_X_START], 0, 15);
        break;
    case SRC_WIDTH2:
        val = extract32(s->regs[SRC_HEIGHT2_WIDTH2], 16, 14);
        break;
    case SRC_HEIGHT2:
        val = extract32(s->regs[SRC_HEIGHT2_WIDTH2], 0, 15);
        break;
    case TEX_PALETTE:
        val = mach64_is_xl(s) && !byte ? mach64_3d_palette_read(s)
                                       : s->regs[reg];
        break;
    case CRTC_OFF_PITCH:
    case CRTC_GEN_CNTL:
        mach64_crtc_update(s);
        val = s->regs[reg];
        break;
    case CRTC_VLINE_CRNT_VLINE:
        val = (mach64_crtc_vline(s) << CRTC_CRNT_VLINE_SHIFT) & CRTC_CRNT_VLINE;
        val |= s->regs[reg] & CRTC_VLINE;   /* keep the programmed compare value */
        break;
    case CRTC_INT_CNTL:
        mach64_crtc_update(s);
        val = s->regs[reg] & ~CRTC_INT_LIVE;
        if (mach64_in_vblank(s)) {
            val |= CRTC_VBLANK;
        }
        if (mach64_crtc_vline(s) & 1) {
            val |= CRTC_VLINE_SYNC;
        }
        if (!(ati_raster_passes(&s->raster,
                                qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
                                0, 1, NULL) & 1)) {
            val |= CRTC_FRAME;
        }
        break;
    case CLOCK_CNTL: {
        /*
         * Indirect PLL read window: byte 2 reflects the PLL register selected
         * by byte 1, not the last value latched into CLOCK_CNTL itself.  A
         * native driver setting PLL_ADDR and reading the register back must see
         * the addressed PLL register (ati2mpad's GetMCLK/ReadPllRegisterUchar
         * poll it), otherwise it spins forever on the stale latch.
         */
        unsigned pll_addr = (s->regs[reg] & CLOCK_CNTL_PLL_ADDR_MASK)
                            >> CLOCK_CNTL_PLL_ADDR_SHIFT;
        uint8_t pll_data = s->pll_regs[pll_addr];
        /*
         * EXT_VPLL_UPDATE reads 0 when the new dividers are in use, here at
         * once (RAGE XL RRG p. 4-85); ati2mpad waits for that.
         */
        if (pll_addr == PLL_EXT_VPLL_MSB) {
            pll_data &= ~PLL_EXT_VPLL_UPDATE;
        }
        val = s->regs[reg] & ~CLOCK_CNTL_PLL_DATA_MASK;
        val |= (uint32_t)pll_data << CLOCK_CNTL_PLL_DATA_SHIFT;
        break;
    }
    case LCD_DATA:
        /* LCD register 7 is the DDC I2C GPIO; other indices are plain latches. */
        val = (s->lcd_index == MACH64_LCD_DDC_INDEX) ? s->ddc_gpio : s->regs[reg];
        break;
    case DAC_REGS:
        /*
         * Four 8-bit registers: a wider cycle is "broken up internally into 2
         * or 4 sequential cycles starting with the lowest address first"
         * (RAGE XL RRG Table 2-7).
         */
        val = 0;
        for (unsigned i = 0; i < size; i++) {
            val |= (uint32_t)mach64_dac_read(s, byte + i) << (i * 8);
        }
        return val;
    default:
        val = s->regs[reg];
        break;
    }

    if (reg != DAC_REGS) {
        mach64_trace_access('r', reg, val);
    }

    if (size < 4) {
        val = (val >> (byte * 8)) & ((1u << (size * 8)) - 1);
    }
    return val;
}

/*
 * SET_DST_PITCH as the pitch field of DST_OFF_PITCH.  Index 0 takes the preset
 * of USR1_DST_OFF_PITCH, or of USR2 with SET_DST_PITCH_BY_2, which doubles the
 * other pitches (RAGE XL RRG, DP_SET_GUI_ENGINE).
 */
static uint32_t mach64_dst_pitch_preset(const Mach64VGAState *s, unsigned idx,
                                        bool by_2)
{
    static const uint16_t pitch[16] = {
        0, 320, 352, 384, 640, 800, 896, 512,
        1024, 1152, 1280, 400, 832, 1600, 448, 2048,
    };

    if (idx == 0) {
        return s->regs[by_2 ? USR2_DST_OFF_PITCH : USR1_DST_OFF_PITCH] &
               CRTC_PITCH_MASK;
    }
    return (uint32_t)(pitch[idx] / 8) << (CRTC_PITCH_SHIFT + by_2);
}

/*
 * DP_SET_GUI_ENGINE (0_BF, write only): one store programs the data path.
 * RAGE XL Register Reference sec 5.2, Table 5-11 for the registers it resets
 * and Table 5-12 for the DRAWING_COMBO presets.  Server 2003's ati2drad writes
 * it before every batch of glyph rectangles, so ignoring it left the engine
 * running on whatever the previous operation had left behind.
 */
static void mach64_dp_set_gui_engine(Mach64VGAState *s, uint32_t v)
{
    /* RRG Table 5-12; row 0 and row 14 are undefined and leave the path be. */
    static const struct { uint32_t src, mix, traj; } combo[16] = {
        [1]  = { 0x0000100, 0x0070003, 0x00000023 },
        [2]  = { 0x0000200, 0x0070007, 0x00000003 },
        [3]  = { 0x0020100, 0x0070007, 0x00000003 },
        [4]  = { 0x0000100, 0x0070007, 0x00000023 },
        [5]  = { 0x0010100, 0x0070007, 0x01000003 },
        [6]  = { 0x0000100, 0x0070007, 0x00000003 },
        [7]  = { 0x0000300, 0x0070007, 0x00030003 },
        [8]  = { 0x0000300, 0x0070007, 0x00000000 },
        [9]  = { 0x0000300, 0x0070007, 0x00000001 },
        [10] = { 0x0000300, 0x0070007, 0x00000002 },
        [11] = { 0x0000300, 0x0070007, 0x00000003 },
        [12] = { 0x0020100, 0x0070003, 0x1004001b },
        [13] = { 0x0020100, 0x0070003, 0x0004001b },
        [15] = { 0x0000300, 0x0070007, 0x0004001b },
    };
    unsigned dstw = (v & DP_SGE_DST_PIX_WIDTH) >> DP_SGE_DST_PIX_WIDTH_SHIFT;
    unsigned cmb = (v & DP_SGE_DRAWING_COMBO) >> DP_SGE_DRAWING_COMBO_SHIFT;
    unsigned pidx = (v & DP_SGE_DST_PITCH) >> DP_SGE_DST_PITCH_SHIFT;
    unsigned oidx = (v & DP_SGE_DST_OFFSET) >> DP_SGE_DST_OFFSET_SHIFT;
    unsigned srcw = (v & DP_SGE_SRC_PIX_WIDTH) ? dstw : PIX_WIDTH_1BPP;
    uint32_t offset;

    /* Table 5-11 leaves DP_HOST_PIX_WIDTH and DP_BYTE_PIX_ORDER at 0. */
    s->regs[DP_PIX_WIDTH] = dstw | (srcw << DP_SRC_PIX_WIDTH_SHIFT) |
                            (v & DP_SGE_HOST_TRIPLE_EN ? DP_HOST_TRIPLE_EN : 0);
    switch (oidx) {
    case 0 ... 4:
        offset = oidx * (256 * KiB / 8);
        break;
    case 6:
        offset = s->regs[USR1_DST_OFF_PITCH];
        break;
    case 7:
        offset = s->regs[USR2_DST_OFF_PITCH];
        break;
    default:
        offset = s->regs[DST_OFF_PITCH];        /* reserved */
        break;
    }
    s->regs[DST_OFF_PITCH] = (offset & CRTC_OFFSET_MASK) |
        mach64_dst_pitch_preset(s, pidx, v & DP_SGE_DST_PITCH_BY_2);
    s->regs[SRC_OFF_PITCH] = (v & DP_SGE_SRC_OFFPITCH_COPY) ?
                             s->regs[DST_OFF_PITCH] : 0;
    if (combo[cmb].src != 0) {
        s->regs[DP_SRC] = combo[cmb].src;
        s->regs[DP_MIX] = combo[cmb].mix;
        mach64_gui_traj_split(s, combo[cmb].traj);
    }
    s->regs[SRC_CNTL] = (s->regs[SRC_CNTL] & ~SRC_BUS_MASTER) |
        extract32(v, DP_SGE_BUS_MASTER_OP_SHIFT, 2) << SRC_BUS_MASTER_OP_SHIFT |
        (v & DP_SGE_BUS_MASTER_SYNC ? SRC_BUS_MASTER_SYNC : 0) |
        (v & DP_SGE_BUS_MASTER_EN ? SRC_BUS_MASTER_EN : 0);
    /* SET_SRC_HGTWID1_2: both general-pattern extents, 8x8, 32x1 or 24x8. */
    switch ((v & DP_SGE_SRC_HGTWID) >> DP_SGE_SRC_HGTWID_SHIFT) {
    case 0:
        s->regs[SRC_HEIGHT1_WIDTH1] = s->regs[SRC_HEIGHT2_WIDTH2] =
            (8u << 16) | 8;
        break;
    case 1:
        s->regs[SRC_HEIGHT1_WIDTH1] = s->regs[SRC_HEIGHT2_WIDTH2] =
            (32u << 16) | 1;
        break;
    case 2:
        s->regs[SRC_HEIGHT1_WIDTH1] = s->regs[SRC_HEIGHT2_WIDTH2] =
            (24u << 16) | 8;
        break;
    }
    /* Table 5-11: the registers the write leaves in a known state. */
    s->regs[SRC_Y_X_START] = 0;
    s->regs[DST_Y_X] = 0;
    s->regs[DST_HEIGHT_WIDTH] = 0;
    s->regs[SRC_Y_X] = 0;
    s->regs[SC_TOP_BOTTOM] = 0x3fff0000;
    s->regs[SC_LEFT_RIGHT] = 0x1fff0000;
    s->regs[SC_TOP] = 0;                /* the engine reads these, not the */
    s->regs[SC_BOTTOM] = 0x3fff;        /* composites above */
    s->regs[SC_LEFT] = 0;
    s->regs[SC_RIGHT] = 0x1fff;
    s->regs[DP_WRITE_MASK] = 0xffffffff;
    s->regs[CLR_CMP_CNTL] = 0;
}

/*
 * DP_SET_GUI_ENGINE2 (0_BE) sets the sources and mixes by themselves, and
 * leaves the scissor and what it does not name (RAGE XL RRG sec 5.2).
 */
static void mach64_dp_set_gui_engine2(Mach64VGAState *s, uint32_t v)
{
    uint32_t dstw = extract32(v, DP_SGE2_DST_PIX_WIDTH_SHIFT, 3);
    uint32_t srcw = v & DP_SGE2_SRC_PIX_WIDTH ? dstw : PIX_WIDTH_1BPP;
    uint32_t dir = DST_X_DIR | DST_Y_DIR;

    s->regs[DP_MIX] = (v & DP_SGE2_BKGD_MIX) |
        extract32(v, DP_SGE2_FRGD_MIX_SHIFT, 4) << DP_FRGD_MIX_SHIFT;
    s->regs[DP_SRC] = extract32(v, DP_SGE2_BKGD_SRC_SHIFT, 3) |
        extract32(v, DP_SGE2_FRGD_SRC_SHIFT, 3) << DP_FRGD_SRC_SHIFT |
        extract32(v, DP_SGE2_MONO_SRC_SHIFT, 2) << DP_MONO_SRC_SHIFT;
    s->regs[DST_CNTL] = (s->regs[DST_CNTL] & ~dir) |
                        ((v >> DP_SGE2_DST_DIR_SHIFT) & dir);
    s->regs[PAT_CNTL] = (s->regs[PAT_CNTL] & ~PAT_MONO_EN) |
                        (v & DP_SGE2_PAT_MONO_EN ? PAT_MONO_EN : 0);
    s->regs[SRC_CNTL] = (s->regs[SRC_CNTL] & ~SRC_PATT_ROT_EN) |
                        (v & DP_SGE2_SRC_PATT_ROT_EN ? SRC_PATT_ROT_EN : 0);
    if (v & DP_SGE2_SET_WRITE_MASK) {
        s->regs[DP_WRITE_MASK] = 0xffffffff;
    }
    s->regs[DP_PIX_WIDTH] = (s->regs[DP_PIX_WIDTH] &
                             ~(DP_DST_PIX_WIDTH | DP_SRC_PIX_WIDTH |
                               DP_HOST_PIX_WIDTH | DP_BYTE_PIX_ORDER)) |
                            dstw | (srcw << DP_SRC_PIX_WIDTH_SHIFT);
    s->regs[DST_OFF_PITCH] = (s->regs[DST_OFF_PITCH] & ~CRTC_PITCH_MASK) |
        mach64_dst_pitch_preset(s, extract32(v, DP_SGE2_DST_PITCH_SHIFT, 4),
                                false);
    s->regs[SRC_OFF_PITCH] = v & DP_SGE2_SRC_OFFPITCH_COPY ?
                             s->regs[DST_OFF_PITCH] : 0;
    s->regs[DST_Y_X] = 0;
    s->regs[DST_HEIGHT_WIDTH] = 0;
    s->regs[SRC_Y_X] = 0;
    s->regs[CLR_CMP_CNTL] = 0;
}

/*
 * DST_BRES_LNTH holds the draw width and, but for a trapezoid that keeps its
 * trailing edge, TRAIL_X in the draw height; LINE_DIS alone only loads them
 * (RAGE XL RRG, DST_BRES_LNTH).
 */
static void mach64_bres_lnth_write(Mach64VGAState *s, uint32_t v)
{
    uint32_t *hw = &s->regs[DST_HEIGHT_WIDTH];
    bool trap = v & DST_BRES_DRAW_TRAP;

    *hw = deposit32(*hw, 16, 15, v);
    if (!trap || (v & DST_BRES_LINE_DIS)) {
        *hw = deposit32(*hw, 0, 15, v >> DST_BRES_TRAIL_X_SHIFT);
    }
    if (trap) {
        mach64_2d_trapezoid(s);
    } else if (!(v & DST_BRES_LINE_DIS)) {
        mach64_2d_line_trigger(s);
    }
}

static void mach64_reg_store(Mach64VGAState *s, unsigned reg, unsigned byte,
                             unsigned size, uint32_t data)
{
    if (size >= 4) {
        s->regs[reg] = data;
        return;
    }
    uint32_t mask = ((1u << (size * 8)) - 1) << (byte * 8);
    s->regs[reg] = (s->regs[reg] & ~mask) | ((data << (byte * 8)) & mask);
}

static void mach64_mm_write(void *opaque, hwaddr addr, uint64_t data,
                            unsigned size)
{
    Mach64VGAState *s = opaque;
    unsigned reg = MACH64_OFF_TO_REG(addr);
    unsigned byte = addr & 3;

    if (reg != BM_ADDR) {
        s->bm_left = 0;         /* mach64_bm_addr_write() */
    }
    if (reg >= MACH64_NREGS) {
        mach64_trace_access('w', reg, data);
        if (!mach64_3d_setup_write(s, reg, byte, size, data) &&
            !mach64_bm_write(s, reg, byte, size, data)) {
            mach64_ovl_write(s, reg, byte, size, data);
        }
        return;
    }
    if (reg == LEAD_BRES_LNTH) {
        reg = DST_BRES_LNTH;
    }
    reg = mach64_reg_canonical(reg);

    /* Host-data stream: any of HOST_DATA0..F feeds the active blit. */
    if ((reg >= HOST_DATA0 && reg <= HOST_DATAF) || reg == BM_HOSTDATA) {
        s->regs[reg] = data;
        mach64_2d_host_data(s, data);
        return;
    }

    if (reg != DAC_REGS) {
        mach64_trace_access('w', reg, data);
    }

    switch (reg) {
    case DAC_REGS:
        for (unsigned i = 0; i < size; i++) {
            mach64_dac_write(s, byte + i, data >> (i * 8));
        }
        return;
    case CONFIG_CHIP_ID:
    case CONFIG_STAT1:
    case GUI_STAT:
    case FIFO_STAT:
        return; /* read-only */
    case CONFIG_STAT0:
        if (mach64_is_xl(s) && byte == 0) {
            s->regs[reg] = deposit32(s->regs[reg], 0, 8, data &
                                     (CFG_MEM_TYPE_T | CFG_VGA_EN_T |
                                      CFG_CLOCK_EN_T));
        }
        return;
    case CRTC_H_TOTAL_DISP:
    case CRTC_H_SYNC_STRT_WID:
    case CRTC_V_TOTAL_DISP:
    case CRTC_V_SYNC_STRT_WID:
        /*
         * CRTC_LOCK_REGS: "Lock extended CRTC registers from being written
         * to" (RAGE XL RRG p. 4-57), without a list; the timing is certain.
         */
        if (s->regs[CRTC_GEN_CNTL] & CRTC_LOCK_REGS) {
            return;
        }
        /* fall through */
    case CRTC_VLINE_CRNT_VLINE:
        /* The events up to now belong to the old raster. */
        mach64_crtc_update(s);
        mach64_reg_store(s, reg, byte, size, data);
        mach64_crtc_retime(s);
        if (reg == CRTC_H_TOTAL_DISP || reg == CRTC_V_TOTAL_DISP) {
            mach64_switch_mode(s);
        }
        return;
    case CRTC_GEN_CNTL:
    {
        uint32_t old, ack = ((uint32_t)data << (byte * 8)) & CRTC_VSYNC_INT;

        mach64_crtc_update(s);
        old = s->regs[reg];
        mach64_reg_store(s, reg, byte, size, data);
        s->regs[reg] = (s->regs[reg] & ~CRTC_VSYNC_INT) |
                       (old & ~ack & CRTC_VSYNC_INT);
        mach64_crtc_retime(s);
        /* An acknowledge or an interrupt enable alone leaves the mode be. */
        if (!((old ^ s->regs[reg]) & (CRTC_VSYNC_INT | CRTC_VSYNC_INT_EN)) ||
            ((old ^ s->regs[reg]) & ~(CRTC_VSYNC_INT | CRTC_VSYNC_INT_EN))) {
            mach64_switch_mode(s);
        }
        return;
    }
    case CONFIG_CNTL:
        mach64_reg_store(s, reg, byte, size, data);
        /* CFG_MEM_AP_SIZE is read-only on PCI and always 2x8MB (RRG 0_37). */
        s->regs[CONFIG_CNTL] = (s->regs[CONFIG_CNTL] & ~CFG_MEM_AP_SIZE) |
                               CFG_MEM_AP_SIZE_2X8M;
        mach64_vga_aper_update(s);
        mach64_vga_regs_update(s);
        return;
    case BUS_CNTL:
        mach64_reg_store(s, reg, byte, size, data);
        mach64_aper_regs_update(s);
        mach64_vga_regs_update(s);
        return;
    case GUI_TRAJ_CNTL:
        mach64_reg_store(s, reg, byte, size, data);
        mach64_gui_traj_split(s, s->regs[reg]);
        return;
    case CRTC_OFF_PITCH: {
        /*
         * CRTC_OFFSET_LOCK reads 1 from a write of CRTC_OFFSET until the next
         * vertical blank uses the offset, unless HW_DEBUG.BLOCK_DBL_BUF turns
         * the double buffer off (RRG CRTC_OFF_PITCH, HW_DEBUG).  The display
         * takes the new offset at once.
         */
        uint32_t lock;

        mach64_crtc_update(s);
        lock = s->regs[reg] & CRTC_OFFSET_LOCK;
        mach64_reg_store(s, reg, byte, size, data);
        if (byte < 3 && !(s->regs[HW_DEBUG] & HW_DEBUG_BLOCK_DBL_BUF)) {
            lock = CRTC_OFFSET_LOCK;
        }
        s->regs[reg] = (s->regs[reg] & ~CRTC_OFFSET_LOCK) | lock;
        mach64_switch_mode(s);
        return;
    }
    case CRTC_INT_CNTL: {
        /*
         * Writing 1 to an _INT status bit clears it ("to clear interrupt,
         * write '1'", RAGE XL RRG pp. 4-51..4-53, which also asks for the ack
         * and the enable in two separate writes); writing 0 keeps it.  The
         * X driver acks so (atilock.c, CRTC_INT_ACKS), and ati2drad's vsync
         * flip ORs bit 31 into its write-back.  An ISR that writes the value
         * back with the status bits at 0, as under the forced interrupt line
         * of 31f3af06, leaves the sources it did not handle pending.
         */
        uint32_t lanes = size >= 4 ? UINT32_MAX :
                         ((1u << (size * 8)) - 1) << (byte * 8);
        uint32_t written = ((uint32_t)data << (byte * 8)) & lanes;
        uint32_t v;

        mach64_crtc_update(s);
        v = s->regs[reg];
        v = (v & ~(lanes & CRTC_INT_ENS)) | (written & CRTC_INT_ENS);
        s->regs[reg] = v & ~(written & CRTC_INT_ACKS);
        mach64_crtc_update(s);
        return;
    }
    case BM_ADDR:
        if (size == 4) {
            mach64_bm_addr_write(s, data);
        }
        return;
    case DP_SET_GUI_ENGINE:
        mach64_dp_set_gui_engine(s, data);
        return;
    case DP_SET_GUI_ENGINE2:
        mach64_reg_store(s, reg, byte, size, data);
        mach64_dp_set_gui_engine2(s, s->regs[reg]);
        return;
    case LCD_INDEX:
        s->lcd_index = data & 0xff;
        mach64_reg_store(s, reg, byte, size, data);
        return;
    case LCD_DATA:
        if (s->lcd_index == MACH64_LCD_DDC_INDEX) {
            mach64_ddc_access(s, byte, data);   /* drive the DDC I2C bus */
        }
        mach64_reg_store(s, reg, byte, size, data);
        return;
    }

    mach64_reg_store(s, reg, byte, size, data);

    switch (reg) {
    case TEX_PALETTE:
        if (mach64_is_xl(s) && byte + size == 4) {
            mach64_3d_palette_write(s, s->regs[reg]);
        }
        break;
    case I2C_CNTL_0:
        if (byte <= 1 && byte + size > 1 &&
            (s->regs[reg] & (I2C_CNTL_START | I2C_CNTL_STOP | I2C_CNTL_GO |
                             I2C_CNTL_RECEIVE))) {
            mach64_i2c_engine(s);
        }
        break;
    case CLOCK_CNTL:
        /*
         * Indirect PLL write: when PLL_WR_EN is set, a write of byte 2 goes to
         * the PLL register selected by byte 1.  (For a read the driver leaves
         * PLL_WR_EN clear and byte 2 is a don't-care window filled in on read.)
         */
        if ((s->regs[reg] & CLOCK_CNTL_PLL_WR_EN) &&
            byte <= 2 && byte + size > 2) {
            unsigned pll_addr = (s->regs[reg] & CLOCK_CNTL_PLL_ADDR_MASK)
                                >> CLOCK_CNTL_PLL_ADDR_SHIFT;
            s->pll_regs[pll_addr] = (s->regs[reg] & CLOCK_CNTL_PLL_DATA_MASK)
                                    >> CLOCK_CNTL_PLL_DATA_SHIFT;
            s->vga.update_retrace_info(&s->vga);
        }
        mach64_crtc_retime(s);
        break;
    case DAC_CNTL:
        vga_set_dac_width(&s->vga, s->regs[reg] & DAC_8BIT_EN);
        mach64_switch_mode(s);
        break;
    case GEN_TEST_CNTL: {
        bool en = mach64_cursor_enabled(s);

        if (s->cursor_guest_mode) {
            mach64_update_shadow(s);
            qemu_console_hw_invalidate(s->vga.con);
        } else if (en) {
            mach64_cursor_define(s);
            qemu_console_set_mouse(s->vga.con,
                                   s->regs[CUR_HORZ_VERT_POSN] & 0xffff,
                                   (s->regs[CUR_HORZ_VERT_POSN] >> 16) & 0xffff,
                                   1);
        } else {
            qemu_console_set_mouse(s->vga.con, 0, 0, 0);
        }
        break;
    }
    case CUR_HORZ_VERT_POSN:
        if (!s->cursor_guest_mode) {
            qemu_console_set_mouse(s->vga.con, s->regs[reg] & 0xffff,
                                   (s->regs[reg] >> 16) & 0xffff,
                                   mach64_cursor_enabled(s));
        }
        break;
    case CUR_OFFSET:
    case CUR_HORZ_VERT_OFF:
    case CUR_CLR0:
    case CUR_CLR1:
        if (!s->cursor_guest_mode && mach64_cursor_enabled(s)) {
            mach64_cursor_define(s);
        }
        break;

    /*
     * Fold the separate and alternate-order destination / scissor registers
     * into the canonical DST_Y_X (X high, Y low), DST_HEIGHT_WIDTH (W high,
     * H low) and SC_LEFT/RIGHT/TOP/BOTTOM that the engine reads, so a guest
     * may program the engine through whichever aliases it prefers.
     */
    case DST_X:
        s->regs[DST_Y_X] = (s->regs[DST_Y_X] & 0x0000ffff) |
                           ((s->regs[reg] & 0x3fff) << 16);
        break;
    case DST_Y:
        s->regs[DST_Y_X] = (s->regs[DST_Y_X] & 0xffff0000) |
                           (s->regs[reg] & 0x7fff);
        break;
    case DST_X_Y:  /* X low, Y high */
        s->regs[DST_Y_X] = ((s->regs[reg] & 0x3fff) << 16) |
                           ((s->regs[reg] >> 16) & 0x7fff);
        break;
    case DST_Y_X_ALIAS:
        s->regs[DST_Y_X] = s->regs[reg];
        break;
    case SRC_X:
        s->regs[SRC_Y_X] = (s->regs[SRC_Y_X] & 0x0000ffff) |
                           ((s->regs[reg] & 0x3fff) << 16);
        break;
    case SRC_Y:
        s->regs[SRC_Y_X] = (s->regs[SRC_Y_X] & 0xffff0000) |
                           (s->regs[reg] & 0x7fff);
        break;
    case SRC_WIDTH1:
        s->regs[SRC_HEIGHT1_WIDTH1] = (s->regs[SRC_HEIGHT1_WIDTH1] &
                                       0x0000ffff) |
                                      ((s->regs[reg] & 0x3fff) << 16);
        break;
    case SRC_HEIGHT1:
        s->regs[SRC_HEIGHT1_WIDTH1] = (s->regs[SRC_HEIGHT1_WIDTH1] &
                                       0xffff0000) |
                                      (s->regs[reg] & 0x7fff);
        break;
    case SRC_X_START:
        s->regs[SRC_Y_X_START] = (s->regs[SRC_Y_X_START] & 0x0000ffff) |
                                 ((s->regs[reg] & 0x3fff) << 16);
        break;
    case SRC_Y_START:
        s->regs[SRC_Y_X_START] = (s->regs[SRC_Y_X_START] & 0xffff0000) |
                                 (s->regs[reg] & 0x7fff);
        break;
    case SRC_WIDTH2:
        s->regs[SRC_HEIGHT2_WIDTH2] = (s->regs[SRC_HEIGHT2_WIDTH2] &
                                       0x0000ffff) |
                                      ((s->regs[reg] & 0x3fff) << 16);
        break;
    case SRC_HEIGHT2:
        s->regs[SRC_HEIGHT2_WIDTH2] = (s->regs[SRC_HEIGHT2_WIDTH2] &
                                       0xffff0000) |
                                      (s->regs[reg] & 0x7fff);
        break;
    case SC_LEFT_RIGHT:  /* LEFT low, RIGHT high */
        s->regs[SC_LEFT] = s->regs[reg] & 0x3fff;
        s->regs[SC_RIGHT] = (s->regs[reg] >> 16) & 0x3fff;
        break;
    case SC_TOP_BOTTOM:  /* TOP low, BOTTOM high */
        s->regs[SC_TOP] = s->regs[reg] & 0x7fff;
        s->regs[SC_BOTTOM] = (s->regs[reg] >> 16) & 0x7fff;
        break;

    case DST_HEIGHT:
        s->regs[DST_HEIGHT_WIDTH] = (s->regs[DST_HEIGHT_WIDTH] & 0xffff0000) |
                                    (s->regs[reg] & 0x7fff);
        break;

    /*
     * Trajectory launches.  Of the separate registers it is DST_WIDTH that
     * "initiates a draw operation", unless DST_WIDTH_FILL_DIS is set in the
     * same write; DST_HEIGHT only holds the height (RAGE XL RRG MM 0_44,
     * 0_45).  A span fill writes DST_HEIGHT = 1 once and then DST_X and
     * DST_WIDTH per span, stepping down with DST_Y_TILE (WXPSP1
     * drivers/video/ms/ati/disp/fastfill.c:1037-1069).
     */
    case DST_WIDTH:
        s->regs[DST_HEIGHT_WIDTH] = (s->regs[DST_HEIGHT_WIDTH] & 0x0000ffff) |
                                    ((s->regs[reg] & 0x3fff) << 16);
        if (!(data & DST_WIDTH_FILL_DIS)) {
            mach64_2d_dst_trigger(s);
        }
        break;
    case DST_X_WIDTH:  /* X low, W high */
        s->regs[DST_Y_X] = (s->regs[DST_Y_X] & 0x0000ffff) |
                           ((s->regs[reg] & 0x3fff) << 16);
        s->regs[DST_HEIGHT_WIDTH] = (s->regs[DST_HEIGHT_WIDTH] & 0x0000ffff) |
                                    (s->regs[reg] & 0x3fff0000);
        mach64_2d_dst_trigger(s);
        break;
    case DST_WIDTH_HEIGHT:  /* W low, H high */
        s->regs[DST_HEIGHT_WIDTH] = ((s->regs[reg] & 0x3fff) << 16) |
                                    ((s->regs[reg] >> 16) & 0x7fff);
        mach64_2d_dst_trigger(s);
        break;
    case DST_HEIGHT_WIDTH:
        mach64_2d_dst_trigger(s);
        break;
    case DST_BRES_LNTH:
        mach64_bres_lnth_write(s, s->regs[reg]);
        break;

    case BM_GUI_TABLE_CMD:
        s->regs1[BM_GUI_TABLE - MACH64_BLOCK1] = s->regs[reg];
        break;
    case DP_FRGD_BKGD_CLR:
        s->regs[DP_FRGD_CLR] = s->regs[reg] & 0xffff;
        s->regs[DP_BKGD_CLR] = s->regs[reg] >> 16;
        break;
    case DP_FRGD_CLR_MIX:
        s->regs[DP_FRGD_CLR] = s->regs[reg] & 0xffff;
        s->regs[DP_MIX] = extract32(s->regs[reg], 16, 5) << DP_FRGD_MIX_SHIFT |
                          extract32(s->regs[reg], 24, 5);
        break;
    case USR_DST_PITCH:
        /* The older name of the preset that USR1_DST_OFF_PITCH holds. */
        s->regs[USR1_DST_OFF_PITCH] =
            deposit32(s->regs[USR1_DST_OFF_PITCH], CRTC_PITCH_SHIFT, 10,
                      s->regs[reg]);
        break;
    }
}

/*
 * A register write of the bus master.  It goes through the command FIFO, and
 * so only to the GUI engine and the setup engine.
 */
void mach64_gui_reg_write(Mach64VGAState *s, unsigned reg, uint32_t val)
{
    if (reg < MACH64_GUI_FIRST || (reg >= MACH64_NREGS && reg < SETUP_FIRST)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mach64: bus master to register %03x\n",
                      reg);
        return;
    }
    mach64_mm_write(s, (reg ^ MACH64_BLOCK1) * 4, val, 4);
}

static const MemoryRegionOps mach64_mm_ops = {
    .read = mach64_mm_read,
    .write = mach64_mm_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* ---- vmstate ---- */

static int mach64_post_load(void *opaque, int version_id)
{
    Mach64VGAState *s = opaque;

    s->crtc_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (!ati_raster_valid(&s->raster, s->crtc_ns)) {
        return -EINVAL;
    }
    s->mode = (s->regs[CRTC_GEN_CNTL] & CRTC_EXT_DISP_EN) ? EXT_MODE : VGA_MODE;
    s->vga.direct_palette = s->mode == EXT_MODE;
    s->vga.dac_8bit = !!(s->regs[DAC_CNTL] & DAC_8BIT_EN);
    s->vga.graphic_mode = -1;
    s->vga.update_retrace_info(&s->vga);
    if (s->cursor_guest_mode) {
        s->cursor_size = UINT16_MAX;
    } else if (mach64_cursor_enabled(s)) {
        mach64_cursor_define(s);
    }
    s->ovl_drawn_y0 = -1;
    mach64_update_shadow(s);
    mach64_crtc_retime(s);
    mach64_vga_aper_update(s);
    mach64_aper_regs_update(s);
    mach64_vga_regs_update(s);
    qemu_console_hw_invalidate(s->vga.con);
    return 0;
}

static const VMStateDescription vmstate_mach64_host_data = {
    .name = "mach64-vga/host-data",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(active, Mach64HostData),
        VMSTATE_BOOL(mono, Mach64HostData),
        VMSTATE_UINT32(x, Mach64HostData),
        VMSTATE_UINT32(y, Mach64HostData),
        VMSTATE_END_OF_LIST()
    },
};

static bool mach64_engine_needed(void *opaque)
{
    Mach64VGAState *s = opaque;

    return (s->host_data.active && s->host_data.line) ||
           !buffer_is_zero(s->brush, sizeof(s->brush));
}

static const VMStateDescription vmstate_mach64_engine = {
    .name = "mach64-vga/engine",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = mach64_engine_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(host_data.line, Mach64VGAState),
        VMSTATE_INT32(host_data.line_x, Mach64VGAState),
        VMSTATE_INT32(host_data.line_y, Mach64VGAState),
        VMSTATE_INT32(host_data.err, Mach64VGAState),
        VMSTATE_UINT8_ARRAY(brush, Mach64VGAState, 64),
        VMSTATE_END_OF_LIST()
    },
};

static bool mach64_3d_needed(void *opaque)
{
    Mach64VGAState *s = opaque;

    return !buffer_is_zero(s->setup, sizeof(s->setup)) ||
           !buffer_is_zero(s->tex_palette, sizeof(s->tex_palette));
}

static const VMStateDescription vmstate_mach64_3d = {
    .name = "mach64-vga/3d",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = mach64_3d_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(setup, Mach64VGAState, MACH64_NSETUP),
        VMSTATE_UINT32_ARRAY(tex_palette, Mach64VGAState, 256),
        VMSTATE_END_OF_LIST()
    },
};

static bool mach64_bm_needed(void *opaque)
{
    Mach64VGAState *s = opaque;

    return s->bm_left != 0;
}

static const VMStateDescription vmstate_mach64_bm = {
    .name = "mach64-vga/bm",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = mach64_bm_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(bm_idct, Mach64VGAState),
        VMSTATE_UINT16(bm_addr, Mach64VGAState),
        VMSTATE_UINT16(bm_left, Mach64VGAState),
        VMSTATE_END_OF_LIST()
    },
};

static bool mach64_vga_held_needed(void *opaque)
{
    Mach64VGAState *s = opaque;

    return s->vga_held;
}

static const VMStateDescription vmstate_mach64_vga_held = {
    .name = "mach64-vga/vga-held",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = mach64_vga_held_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(vga_held, Mach64VGAState),
        VMSTATE_UINT8_ARRAY(vga_gr, Mach64VGAState, 2),
        VMSTATE_UINT8_ARRAY(vga_cr, Mach64VGAState, 7),
        VMSTATE_END_OF_LIST()
    },
};

static bool mach64_palette2_needed(void *opaque)
{
    Mach64VGAState *s = opaque;

    return !buffer_is_zero(s->palette2, sizeof(s->palette2));
}

static const VMStateDescription vmstate_mach64_palette2 = {
    .name = "mach64-vga/palette2",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = mach64_palette2_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_ARRAY(palette2, Mach64VGAState, 768),
        VMSTATE_END_OF_LIST()
    },
};

static bool mach64_raster_needed(void *opaque)
{
    Mach64VGAState *s = opaque;

    return s->raster.base;
}

static const VMStateDescription vmstate_mach64_raster = {
    .name = "mach64-vga/raster",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = mach64_raster_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_INT64(raster.frame_ns, Mach64VGAState),
        VMSTATE_INT64(raster.base, Mach64VGAState),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_mach64_vga = {
    .name = "mach64-vga",
    .version_id = 4,
    .minimum_version_id = 1,
    .post_load = mach64_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(dev, Mach64VGAState),
        VMSTATE_STRUCT(vga, Mach64VGAState, 0, vmstate_vga_common,
                       VGACommonState),
        VMSTATE_UINT32_ARRAY(regs, Mach64VGAState, MACH64_NREGS),
        VMSTATE_STRUCT(host_data, Mach64VGAState, 0, vmstate_mach64_host_data,
                       Mach64HostData),
        VMSTATE_TIMER(vblank_timer, Mach64VGAState),
        VMSTATE_UINT8(lcd_index, Mach64VGAState),
        VMSTATE_UINT8(ddc_dir, Mach64VGAState),
        VMSTATE_UINT8(ddc_state, Mach64VGAState),
        VMSTATE_UINT32(ddc_gpio, Mach64VGAState),
        VMSTATE_UINT8(ddc_scl, Mach64VGAState),
        VMSTATE_UINT8(ddc_sda_m, Mach64VGAState),
        VMSTATE_UINT8(ddc_slave_sda, Mach64VGAState),
        VMSTATE_UINT8(ddc_bus_state, Mach64VGAState),
        VMSTATE_UINT8(ddc_cnt, Mach64VGAState),
        VMSTATE_UINT8(ddc_buf, Mach64VGAState),
        VMSTATE_UINT8(ddc_read_nacked, Mach64VGAState),
        VMSTATE_INT16(ddc_addr, Mach64VGAState),
        VMSTATE_BOOL_V(amc_active, Mach64VGAState, 2),
        VMSTATE_UINT32_ARRAY_V(regs1, Mach64VGAState, MACH64_NREGS1, 3),
        VMSTATE_UINT32_ARRAY_V(ovl, Mach64VGAState, MACH64_NREGS1, 3),
        VMSTATE_BOOL_V(ovl_locked, Mach64VGAState, 3),
        VMSTATE_UINT8_ARRAY_V(pll_regs, Mach64VGAState, 64, 4),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_mach64_vga_held,
        &vmstate_mach64_engine,
        &vmstate_mach64_3d,
        &vmstate_mach64_bm,
        &vmstate_mach64_palette2,
        &vmstate_mach64_raster,
        NULL
    },
};

/* ---- realize / reset ---- */

static void mach64_vga_realize(PCIDevice *dev, Error **errp)
{
    Mach64VGAState *s = MACH64_VGA(dev);
    VGACommonState *vga = &s->vga;

    if (s->dev_id != PCI_DEVICE_ID_ATI_MACH64_GR &&
        s->dev_id != PCI_DEVICE_ID_ATI_MACH64_GT) {
        error_setg(errp, "mach64: only device id 0x4752 (Rage XL) or 0x4754 "
                   "(3D Rage II) is supported");
        return;
    }
    pci_set_word(dev->config + PCI_DEVICE_ID, s->dev_id);

    /*
     * Resolve the PCI revision.  Windows' inbox INFs bind the miniport by
     * hardware id: Rage XL (0x4752) carries no REV qualifier so any value
     * matches on both XP 2002 and XP 2003; 3D Rage II (0x4754) matches only
     * with a REV in the display.inf set, of which 0x9A ("3D RAGE II+ PCI") is
     * one.  A revision of 0 (our previous default) matched nothing, which is
     * why the driver never installed.
     */
    if (s->revision > 0xff) {
        s->chip_rev = (s->dev_id == PCI_DEVICE_ID_ATI_MACH64_GT) ?
                      MACH64_REV_3DRAGE_II : MACH64_REV_RAGE_XL;
    } else {
        s->chip_rev = s->revision;
    }
    pci_set_byte(dev->config + PCI_REVISION_ID, s->chip_rev);

    pci_init_pci22_config(dev, PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                          PCI_COMMAND_MASTER | PCI_COMMAND_VGA_PALETTE, 0xff);
    if (mach64_is_xl(s)) {
        /*
         * RRG-C04300-C 6.1: fast back-to-back capable, address stepping,
         * palette snooping, MIN_GNT 8.  Bit 0 of 40h, set at power-up, turns
         * the decode of port 46E8h off; the model has no decode of it.
         *
         * 1002:4752 is a PCI part without the AGP capability, so the list
         * holds only power management at 5Ch: D1 and D2, no PME#, POWER_STATE
         * the one writable field.  The manual does not give the PMI version;
         * Linux lists "Capabilities: [5c] Power Management version 2" for the
         * chip.
         */
        pci_set_word(dev->config + PCI_COMMAND, PCI_COMMAND_WAIT);
        dev->config[0x40] = 0x01;
        dev->wmask[0x40] = 0x01;
        pci_set_word(dev->config + PCI_STATUS,
                     PCI_STATUS_FAST_BACK | PCI_STATUS_DEVSEL_MEDIUM);
        dev->config[PCI_MIN_GNT] = 8;
        if (pci_pm_init(dev, 0x5c, errp) < 0) {
            return;
        }
        pci_set_word(dev->config + 0x5c + PCI_PM_PMC,
                     PCI_PM_CAP_D1 | PCI_PM_CAP_D2 | 2);
        pci_set_word(dev->wmask + 0x5c + PCI_PM_CTRL, PCI_PM_CTRL_STATE_MASK);
    }

    if (!vga_common_init(vga, OBJECT(s), errp)) {
        return;
    }
    vga->get_crtc_ext = mach64_get_crtc_ext;
    ati_raster_init(&s->raster);
    pci_init_vga_space(dev, &s->vga_space);
    vga_init(vga, OBJECT(s), &s->vga_space.mem, &s->vga_space.io, false);
    portio_list_init(&s->vga_port_list, OBJECT(s), mach64_vga_portio_list,
                     vga, "vga");
    portio_list_set_flush_coalesced(&s->vga_port_list);
    portio_list_add(&s->vga_port_list, &s->vga_space.io, 0x3b0);
    mach64_vga_hw_ops = vga->hw_ops;
    mach64_hw_ops = *vga->hw_ops;
    mach64_hw_ops.gfx_update = mach64_gfx_update;
    vga->con = qemu_graphic_console_create(DEVICE(s), 0, &mach64_hw_ops, vga);
    vga->cursor_invalidate = mach64_display_invalidate;
    vga->cursor_draw_line = mach64_display_draw_line;

    /*
     * Paged VGA aperture, disabled until CFG_MEM_VGA_AP_EN turns it on.  It
     * needs a priority above 2: the guests that page it also put the VGA into
     * chain-4 packed-pixel mode, for which vga_update_memory_access() maps the
     * frame buffer straight onto 0xA0000 as a RAM alias at priority 2.
     */
    memory_region_init_io(&s->vga_aper, OBJECT(s), &mach64_vga_aper_ops, s,
                          "mach64.vga-paged-aper", 0x10000);
    memory_region_set_enabled(&s->vga_aper, false);
    memory_region_add_subregion_overlap(pci_address_space(dev), 0x000a0000,
                                        &s->vga_aper, 3);

    /* MMIO register block (BAR2). */
    memory_region_init_io(&s->mm, OBJECT(s), &mach64_mm_ops, s,
                          "mach64.mmregs", MACH64_MMIO_SIZE);
    memory_region_init_alias(&s->vga_block1, OBJECT(s), "mach64.vga-block1",
                             &s->mm, 0, MACH64_REG_BLOCK0_BASE);
    memory_region_set_enabled(&s->vga_block1, false);
    memory_region_add_subregion_overlap(pci_address_space(dev), 0x000bf800,
                                        &s->vga_block1, 3);
    memory_region_init_alias(&s->vga_block0, OBJECT(s), "mach64.vga-block0",
                             &s->mm, MACH64_REG_BLOCK0_BASE, 0x400);
    memory_region_set_enabled(&s->vga_block0, false);
    memory_region_add_subregion_overlap(pci_address_space(dev), 0x000bfc00,
                                        &s->vga_block0, 3);
    /*
     * Block-I/O alias (BAR1): CPIO register access.  A block-I/O port at
     * offset N reaches Block-0 register index N/4, which lives at BAR2 + 0x400
     * + N in the MMIO window - so alias the I/O BAR onto the Block-0 region,
     * not the start of the window (which decodes as the unmodelled Block 1).
     */
    memory_region_init_alias(&s->io, OBJECT(s), "mach64.io", &s->mm,
                             MACH64_REG_BLOCK0_BASE, 0x100);

    /* Linear framebuffer aperture (BAR0): 8 MiB, then its big-endian view. */
    memory_region_init(&s->linear_aper, OBJECT(dev), "mach64.vram",
                       MACH64_LINEAR_APER_SIZE);
    memory_region_add_subregion(&s->linear_aper, 0, &vga->vram);
    memory_region_init_io(&s->be_aper, OBJECT(s), &mach64_be_aper_ops, s,
                          "mach64.vram-be", MACH64_LINEAR_APER_SIZE / 2);
    memory_region_add_subregion(&s->linear_aper, MACH64_LINEAR_APER_SIZE / 2,
                                &s->be_aper);
    memory_region_init_alias(&s->aper_block1, OBJECT(s), "mach64.aper-block1",
                             &s->mm, 0, MACH64_REG_BLOCK0_BASE);
    memory_region_add_subregion_overlap(&s->linear_aper, MACH64_APER_REGS,
                                        &s->aper_block1, 1);
    memory_region_init_alias(&s->aper_block0, OBJECT(s), "mach64.aper-block0",
                             &s->mm, MACH64_REG_BLOCK0_BASE, 0x400);
    memory_region_add_subregion_overlap(&s->linear_aper,
                                        MACH64_APER_REGS +
                                        MACH64_REG_BLOCK0_BASE,
                                        &s->aper_block0, 1);

    pci_register_bar(dev, 0, PCI_BASE_ADDRESS_MEM_PREFETCH, &s->linear_aper);
    pci_register_bar(dev, 1, PCI_BASE_ADDRESS_SPACE_IO, &s->io);
    pci_register_bar(dev, 2, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->mm);

    dev->config[PCI_INTERRUPT_PIN] = 1;
    timer_init_ns(&s->vblank_timer, QEMU_CLOCK_VIRTUAL, mach64_crtc_timer, s);

    /* DDC/EDID: an i2c-ddc slave at 0x50 driven by the LCD-reg-7 bit-bang. */
    s->ddc_bus = i2c_init_bus(DEVICE(s), "mach64.ddc");
    s->amc_bus = i2c_init_bus(DEVICE(s), "mach64.amc");
    i2c_slave_set_address(I2C_SLAVE(&s->i2cddc), 0x50);
    /* A monitor on the VGA connector takes analog RGB. */
    s->i2cddc.edid_info.analog = true;
    qdev_realize(DEVICE(&s->i2cddc), BUS(s->ddc_bus), &error_abort);
    s->ddc_scl = 1;
    s->ddc_sda_m = 1;
    s->ddc_slave_sda = 1;
    s->ddc_addr = -1;
}

static const uint8_t mach64_xl_pll[] = {
    0xac, 0xac, 0x24, 0xdf, 0xf6, 0x04, 0x00, 0xfd,     /* MPLL_CNTL */
    0x8e, 0x9e, 0x65, 0x05, 0x00, 0x00, 0x00, 0x00,     /* VCLK1_FB_DIV */
    0x06, 0xcf, 0x80, 0x00, 0x10, 0xf6, 0xac, 0x53,     /* LVDSPLL_CNTL0 */
    0x00, 0x80, 0x24, 0xfd, 0x00, 0x00, 0x00, 0x02,     /* APLL_STRAPS */
    0x06, 0xac, 0x06, 0xac, 0x14, 0x24, 0xfd, 0x00,     /* TV_PLL_CNTL2 */
    0x00, 0x05, 0x55,                                   /* HTOTAL2_CNTL */
};

static const uint8_t mach64_gt_pll[] = {
    0x00,
    0xd4,   /* PLL_MACRO_CNTL */
    0x36,   /* PLL_REF_DIV */
    0x4f,   /* PLL_GEN_CNTL */
    0x97,   /* MCLK_FB_DIV (40 MHz) */
    0x04,   /* PLL_VCLK_CNTL */
    0x6a,   /* VCLK_POST_DIV */
    0xbe,   /* VCLK0_FB_DIV */
    0xd6,   /* VCLK1_FB_DIV */
    0xee,   /* VCLK2_FB_DIV */
    0x88,   /* VCLK3_FB_DIV */
    0x00,   /* PLL_XCLK_CNTL */
    0x41,   /* PLL_FCP_CNTL */
};

static void mach64_vga_reset(DeviceState *dev)
{
    Mach64VGAState *s = MACH64_VGA(dev);

    if (mach64_is_xl(s)) {
        PCI_DEVICE(dev)->config[0x40] = 0x01;
    }
    memset(s->regs, 0, sizeof(s->regs));
    memset(&s->host_data, 0, sizeof(s->host_data));
    memset(s->brush, 0, sizeof(s->brush));
    memset(s->setup, 0, sizeof(s->setup));
    memset(s->tex_palette, 0, sizeof(s->tex_palette));
    s->bm_left = 0;
    mach64_ovl_reset(s);
    s->mode = VGA_MODE;
    s->vga_held = false;
    s->cursor_size = 0;
    s->cursor_offset = 0;
    s->lcd_index = 0;
    s->ddc_dir = 0;
    s->ddc_state = 0;
    s->ddc_gpio = 0;
    s->ddc_scl = 1;
    s->ddc_sda_m = 1;
    s->ddc_slave_sda = 1;
    s->ddc_bus_state = DDC_IDLE;
    s->ddc_cnt = 0;
    s->ddc_buf = 0;
    s->ddc_read_nacked = 0;
    s->ddc_addr = -1;
    s->amc_active = false;
    if (mach64_is_xl(s)) {
        /* ADAPTER_ID (RRG-C04300-C p. 6-6) */
        pci_set_word(s->dev.config + PCI_SUBSYSTEM_VENDOR_ID,
                     PCI_VENDOR_ID_ATI);
        pci_set_word(s->dev.config + PCI_SUBSYSTEM_ID, 0x6987);
    } else {
        /* Engine out of reset on 264xT parts; 0 on the RAGE XL (RRG 0_34). */
        s->regs[GEN_TEST_CNTL] = GEN_GUI_RESETB;
    }
    s->regs[DAC_REGS] = 0x00ff0000;                 /* DAC_MASK */
    s->regs[CONFIG_CNTL] = CFG_MEM_AP_SIZE_2X8M;   /* read-only, RRG 0_37 */
    ati_raster_init(&s->raster);
    s->crtc_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    mach64_crtc_update(s);
    mach64_vga_aper_update(s);
    mach64_aper_regs_update(s);
    mach64_vga_regs_update(s);
    mach64_update_shadow(s);

    /*
     * The power-on values of the internal PLL, from the PLL register tables of
     * RRG-C04300-C (RAGE XL, Table 4-6) and RRG-G02700 (264VT/3D RAGE).  The
     * miniport divides by PLL_REF_DIV and cannot take a 0 there.
     */
    memset(s->pll_regs, 0, sizeof(s->pll_regs));
    memset(s->palette2, 0, sizeof(s->palette2));
    if (mach64_is_xl(s)) {
        memcpy(s->pll_regs, mach64_xl_pll, sizeof(mach64_xl_pll));
    } else {
        memcpy(s->pll_regs, mach64_gt_pll, sizeof(mach64_gt_pll));
    }

    /*
     * The IA-64 firmware runs no Mach64 video-BIOS POST, so populate the
     * configuration straps a real POST would leave in the chip: the miniport
     * reads CONFIG_STAT0 for the chip/VGA-enable bits and memory type, and
     * MEM_CNTL for the installed VRAM size.  Without these it fails with
     * "Unable to obtain configuration information for graphics card" and never
     * initialises the display.
     */
    s->regs[CONFIG_STAT0] = CFG_VGA_EN_T | MEM_264_SGRAM;
    if (!mach64_is_xl(s)) {
        s->regs[CONFIG_STAT0] |= CFG_CHIP_EN | CFG_VGA_EN;
        s->regs[MEM_CNTL] = CTL_MEM_SIZE_8M;    /* <264VTB reads bits[2:0] */
    } else {
        s->regs[MEM_CNTL] = CTL_MEM_SIZEB_8M;   /* 264VTB+ reads bits[3:0] */
    }
}

static void mach64_vga_exit(PCIDevice *dev)
{
    Mach64VGAState *s = MACH64_VGA(dev);

    timer_del(&s->vblank_timer);
    qemu_graphic_console_close(s->vga.con);
    if (s->cursor) {
        cursor_unref(s->cursor);
        s->cursor = NULL;
    }
}

static const Property mach64_vga_properties[] = {
    DEFINE_PROP_UINT32("vgamem_mb", Mach64VGAState, vga.vram_size_mb, 8),
    DEFINE_PROP_UINT16("x-device-id", Mach64VGAState, dev_id,
                       PCI_DEVICE_ID_ATI_MACH64_GR),
    DEFINE_PROP_UINT16("x-revision", Mach64VGAState, revision,
                       MACH64_REV_AUTO),
    DEFINE_PROP_BOOL("guest_hwcursor", Mach64VGAState, cursor_guest_mode,
                     false),
    DEFINE_PROP_UINT8("x-pixman", Mach64VGAState, use_pixman,
                      MACH64_DEFAULT_PIXMAN),
    DEFINE_EDID_PROPERTIES(Mach64VGAState, i2cddc.edid_info),
};

static void mach64_vga_instance_init(Object *obj)
{
    Mach64VGAState *s = MACH64_VGA(obj);

    object_initialize_child(obj, "ddc", &s->i2cddc, TYPE_I2CDDC);
}

/* Diagnostic: trace PCI config writes to the ROM BAR / command register. */
static void mach64_config_write(PCIDevice *dev, uint32_t addr, uint32_t val,
                                int len)
{
    if (mach64_trace_on() &&
        (ranges_overlap(addr, len, PCI_ROM_ADDRESS, 4) ||
         ranges_overlap(addr, len, PCI_COMMAND, 2))) {
        M64_TRACE("pci cfg wr [%02x/%d] <- %08x (rom_bar now %08x cmd %04x)",
                  addr, len, val,
                  pci_get_long(dev->config + PCI_ROM_ADDRESS),
                  pci_get_word(dev->config + PCI_COMMAND));
    }
    pci_default_write_config(dev, addr, val, len);
    /* ADAPTER_ID_W at 4Ch, the write port of the subsystem IDs (RRG p. 6-7) */
    if (mach64_is_xl(MACH64_VGA(dev))) {
        for (int i = 0; i < len; i++, val >>= 8) {
            unsigned byte = addr + i - 0x4c;

            if (byte < 4) {
                dev->config[PCI_SUBSYSTEM_VENDOR_ID + byte] = val;
            }
        }
    }
}

static void mach64_vga_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, mach64_vga_reset);
    device_class_set_props(dc, mach64_vga_properties);
    dc->vmsd = &vmstate_mach64_vga;
    dc->hotpluggable = false;
    set_bit(DEVICE_CATEGORY_DISPLAY, dc->categories);

    k->class_id = PCI_CLASS_DISPLAY_VGA;
    k->vendor_id = PCI_VENDOR_ID_ATI;
    k->device_id = PCI_DEVICE_ID_ATI_MACH64_GR;
    k->romfile = "vgabios-mach64.bin";
    k->realize = mach64_vga_realize;
    k->exit = mach64_vga_exit;
    k->config_write = mach64_config_write;
}

static const TypeInfo mach64_vga_info = {
    .name = TYPE_MACH64_VGA,
    .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(Mach64VGAState),
    .instance_init = mach64_vga_instance_init,
    .class_init = mach64_vga_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

static void mach64_vga_register_types(void)
{
    type_register_static(&mach64_vga_info);
}

type_init(mach64_vga_register_types)
