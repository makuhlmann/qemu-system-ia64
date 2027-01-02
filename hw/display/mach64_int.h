/*
 * QEMU ATI Mach64 "3D Rage" (DEV_4754) emulation - internal header
 *
 * A minimal-but-growing model of the classic Mach64 GUI (2D) engine: a
 * synchronous MMIO rectangle/line/host blitter over a linear framebuffer,
 * with a VGA-compatible core provided by VGACommonState.  The chips have no
 * command processor, so none of the r128 CCE machinery applies; their bus
 * master can write the registers from a list in system memory (mach64_bm.c).
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#ifndef MACH64_INT_H
#define MACH64_INT_H

#include "qemu/units.h"
#include "qemu/timer.h"
#include "hw/pci/pci_device.h"
#include "hw/i2c/i2c.h"
#include "hw/display/i2c-ddc.h"
#include "vga_int.h"
#include "qom/object.h"
#include "ui/console.h"
#include "ati_raster.h"
#include "ati_reduce.h"
#include "mach64_regs.h"

#define PCI_VENDOR_ID_ATI            0x1002
/* Mach64 GR = Rage XL (the default: the one id XP 2002 *and* XP 2003 auto-match) */
#define PCI_DEVICE_ID_ATI_MACH64_GR  0x4752
/* Mach64 GT = "3D Rage II"; XP 2002 only, and only with a matching REV */
#define PCI_DEVICE_ID_ATI_MACH64_GT  0x4754

/* Auto-selected revision sentinel for the x-revision property. */
#define MACH64_REV_AUTO              0x100
/* Plausible per-chip PCI revisions.  For Rage XL the inbox INFs carry no REV
 * qualifier so any value matches; for 3D Rage II XP 2002 requires one of
 * {01,19,1A,41,5A,9A} (display.inf), 9A = "3D RAGE II+ PCI". */
#define MACH64_REV_RAGE_XL           0x27
#define MACH64_REV_3DRAGE_II         0x9a

#define MACH64_LINEAR_APER_SIZE      (16 * MiB)

enum { VGA_MODE, EXT_MODE };

#define TYPE_MACH64_VGA "mach64-vga"
OBJECT_DECLARE_SIMPLE_TYPE(Mach64VGAState, MACH64_VGA)

/*
 * Host-data (CPU-to-screen) draw state.  A draw with a source of SRC_HOST (or
 * whose mono source is HOST) is set up by its launch, then consumes dwords the
 * guest streams into HOST_DATA*.  We walk the destination rectangle or line
 * pixel by pixel as the data arrives.
 */
typedef struct Mach64HostData {
    bool active;
    bool mono;            /* 1bpp expansion vs. colour copy */
    unsigned x;           /* current dst column within the rectangle */
    unsigned y;           /* current dst row within the rectangle */
    bool line;
    int32_t line_x;       /* where the line is */
    int32_t line_y;
    int32_t err;          /* and its Bresenham error term */
} Mach64HostData;

struct Mach64VGAState {
    PCIDevice dev;
    VGACommonState vga;

    uint16_t dev_id;
    uint16_t revision;            /* x-revision property; MACH64_REV_AUTO = pick */
    uint8_t chip_rev;             /* effective PCI revision, resolved in realize */
    uint8_t mode;                 /* VGA_MODE or EXT_MODE */
    uint8_t use_pixman;
    bool cursor_guest_mode;

    /*
     * The guest's values of the VGA registers that vga.c's VBE path
     * overwrites while it drives the extended display (mach64.c).
     */
    bool vga_held;
    uint8_t vga_gr[2];
    uint8_t vga_cr[7];
    PCIVGASpace vga_space;
    PortioList vga_port_list;

    /* Hardware cursor host-overlay bookkeeping (see mach64.c). */
    uint16_t cursor_size;
    uint32_t cursor_offset;
    QEMUCursor *cursor;

    MemoryRegion linear_aper;
    MemoryRegion io;
    MemoryRegion mm;
    MemoryRegion vga_aper;
    MemoryRegion be_aper;
    MemoryRegion aper_block0;
    MemoryRegion aper_block1;
    MemoryRegion vga_block0;
    MemoryRegion vga_block1;

    /* Block-0 register file, indexed by Mach64 block index (see mach64_regs.h). */
    uint32_t regs[MACH64_NREGS];

    /*
     * Block-1 overlay/scaler registers as written, and the double-buffered
     * set the display uses (mach64_overlay.c).
     */
    uint32_t regs1[MACH64_NREGS1];
    uint32_t ovl[MACH64_NREGS1];
    uint32_t setup[MACH64_NSETUP];      /* the setup engine, mach64_3d.c */
    uint32_t tex_palette[256];
    bool bm_running;            /* during a GUI transfer, mach64_bm.c */
    bool bm_idct;
    uint16_t bm_addr;           /* the register BM_DATA writes next */
    uint16_t bm_left;           /* how many; 0 = BM_ADDR is next */
    bool ovl_locked;
    int ovl_drawn_y0, ovl_drawn_y1;

    /*
     * Internal PLL / clock generator.  The Mach64 exposes its PLL registers
     * indirectly through CLOCK_CNTL (0x24): byte 1 selects a PLL register
     * ((addr << 2) | PLL_WR_EN) and byte 2 is a data window over the selected
     * register.  Without this, native drivers (ati2mpad's ReadPllRegisterUchar
     * / GetMCLK path) that read back a PLL register spin forever polling a
     * value the plain CLOCK_CNTL latch never produces.
     */
    uint8_t pll_regs[64];

    uint8_t palette2[768];      /* the XL's second display */

    Mach64HostData host_data;
    uint8_t brush[64];          /* the last SRC_8x8x8_BRUSH loaded */

    /* The next event of the synthetic raster. */
    QEMUTimer vblank_timer;
    ATIRaster raster;
    /* The registers show the raster's events up to here; transient. */
    int64_t crtc_ns;

    /*
     * CRT DDC/EDID monitor detection.  The native ATI miniport bit-bangs I2C
     * over an indexed GPIO byte (LCD register 7, reached through the
     * LCD_INDEX/LCD_DATA pair): SCL=bit6, SDA=bit5, open-drain.  Without a
     * valid EDID the miniport spins forever in its DAC load-sense fallback, so
     * back the bus with an i2c-ddc slave.
     */
    I2CBus *ddc_bus;
    I2CBus *amc_bus;            /* the hardware I2C engine's pins */
    bool amc_active;            /* an addressed slave acknowledged */
    I2CDDCState i2cddc;
    uint8_t lcd_index;
    uint8_t ddc_dir;            /* pin directions   (SDA/SCL bit5/bit6; 1=output) */
    uint8_t ddc_state;          /* output state     (SDA/SCL bit5/bit6) */
    uint32_t ddc_gpio;          /* assembled LCD_DATA readback */
    /* Bit-bang -> I2C decoder state (proper open-drain wired-AND, see mach64.c). */
    uint8_t ddc_scl;            /* last master SCL level (1 high) */
    uint8_t ddc_sda_m;          /* last master SDA drive (1 released) */
    uint8_t ddc_slave_sda;      /* slave's SDA contribution (1 released, 0 low) */
    uint8_t ddc_bus_state;      /* DDC_IDLE / DDC_ADDR / DDC_WRITE / DDC_READ */
    uint8_t ddc_cnt;            /* bit counter within the current byte (0..9) */
    uint8_t ddc_buf;            /* byte being shifted in/out */
    uint8_t ddc_read_nacked;    /* master NACKed the last read byte (end) */
    int16_t ddc_addr;           /* current I2C address, -1 when unaddressed */
};

/* mach64.c */
void mach64_update_irq(Mach64VGAState *s);
void mach64_gui_reg_write(Mach64VGAState *s, unsigned reg, uint32_t val);

/* mach64_bm.c: bus mastering */
bool mach64_bm_gui(Mach64VGAState *s);
void mach64_bm_addr_write(Mach64VGAState *s, uint32_t val);
bool mach64_bm_read(const Mach64VGAState *s, unsigned reg, uint32_t *val);
bool mach64_bm_write(Mach64VGAState *s, unsigned reg, unsigned byte,
                     unsigned size, uint32_t data);

/* mach64_2d.c */
void mach64_2d_dst_trigger(Mach64VGAState *s);
void mach64_2d_line_trigger(Mach64VGAState *s);
void mach64_2d_trapezoid(Mach64VGAState *s);
void mach64_2d_triangle(Mach64VGAState *s);
void mach64_2d_host_data(Mach64VGAState *s, uint32_t data);

/* mach64_scaler.c: the front-end scaler, set up for one draw */
typedef struct Mach64Fes {
    uint32_t cntl;              /* SCALE_3D_CNTL */
    unsigned fmt, dst_fmt;      /* DP_PIX_WIDTH codes */
    bool yuv;
    unsigned key_fn;
    int bypp, width, height;
    uint32_t off, pitch;
    uint32_t x_inc, y_inc;      /* 16.16 */
    int x_acc, y_acc;
} Mach64Fes;

bool mach64_fes_init(const Mach64VGAState *s, Mach64Fes *f);
bool mach64_fes_pixel(const Mach64VGAState *s, const Mach64Fes *f,
                      int n, int r, uint32_t dst, uint32_t *src);
void mach64_fes_done(Mach64VGAState *s, const Mach64Fes *f, int rows);

/* mach64_3d.c: shading and texture mapping, set up for one draw */
enum {
    AT_COLOR,                                   /* A, R, G, B */
    AT_SPECULAR = AT_COLOR + 4,                 /* R, G, B */
    AT_Z = AT_SPECULAR + 3,
    AT_TEX0,                                    /* S, T, W */
    AT_TEX1 = AT_TEX0 + 3,
    AT_COUNT = AT_TEX1 + 3,
};

#define TEX_MAX_LOG2            10

typedef struct Mach64Texture {
    unsigned fmt;               /* DP_PIX_WIDTH code */
    int bypp;
    int attr;                   /* where its coordinates are in AT_* */
    bool secondary;
    bool clamp_s, clamp_t;
    bool mipmap, mag_2x2, need_lod;
    unsigned min;               /* TEX_BLEND_FCN */
    double threshold;           /* of the stride for the next smaller map */
    int log2_width, log2_height, log2_size;
    int ci4_shift, ci4_index;
    uint32_t offset[TEX_MAX_LOG2 + 1];
} Mach64Texture;

typedef struct Mach64Draw3D {
    Mach64VGAState *s;
    uint8_t *vram;
    uint32_t vram_size;
    bool xl;
    uint32_t cntl, tex_cntl, alpha_cntl, z_cntl;
    unsigned dst_fmt;
    int budget;
    /* texture functions */
    bool textured, map_alpha, amask, override, shadow, from_host;
    int textures;
    unsigned light, comp_fn, host_fmt;
    unsigned key_fn;
    uint32_t key_clr, key_msk;
    Mach64Texture tex[2];
    /* raster operations */
    unsigned blend;
    bool saturate, signed_dst;
    ATIReduce reduce;
    int64_t z_offset, z_pitch;
    int64_t z_addr, z_first, z_last;
    bool z_from_2d;
    uint16_t z_new;
    /* the interpolators: their values at (x0, y0) and the steps from there */
    int x0, y0, row, attrs;
    bool row_valid, quadratic;
    double at[AT_COUNT], dx[AT_COUNT], dy[AT_COUNT], at_row[AT_COUNT];
    double dxx[2], dyy[2], dxy[2];
} Mach64Draw3D;

bool mach64_3d_init(Mach64VGAState *s, Mach64Draw3D *d);
void mach64_3d_start(Mach64Draw3D *d, int x, int y, int xs, int ys);
void mach64_3d_triangle(Mach64Draw3D *d, int64_t area);
bool mach64_3d_pixel(Mach64Draw3D *d, int x, int y, uint32_t dst,
                     uint32_t host, uint32_t src_2d, uint32_t *src);
void mach64_3d_written(Mach64Draw3D *d);
void mach64_3d_done(Mach64Draw3D *d);
void mach64_3d_vertex(const Mach64VGAState *s, int n, int *x, int *y);
bool mach64_3d_setup_read(const Mach64VGAState *s, unsigned reg,
                          uint32_t *val);
bool mach64_3d_setup_write(Mach64VGAState *s, unsigned reg, unsigned byte,
                           unsigned size, uint32_t data);
uint32_t mach64_3d_palette_read(Mach64VGAState *s);
void mach64_3d_palette_write(Mach64VGAState *s, uint32_t val);

/* mach64_overlay.c */
bool mach64_ovl_active(const Mach64VGAState *s);
bool mach64_ovl_read(Mach64VGAState *s, unsigned reg, uint32_t *val);
void mach64_ovl_write(Mach64VGAState *s, unsigned reg, unsigned byte,
                      unsigned size, uint32_t data);
uint32_t mach64_ovl_vblank(Mach64VGAState *s);
void mach64_ovl_reset(Mach64VGAState *s);
void mach64_ovl_invalidate(Mach64VGAState *s);
void mach64_ovl_draw_line(Mach64VGAState *s, uint8_t *d, int scr_y);

/* mach64.c helpers shared with the engine. */
void mach64_update_shadow(Mach64VGAState *s);
int mach64_dst_bpp(const Mach64VGAState *s);

static inline bool mach64_is_xl(const Mach64VGAState *s)
{
    return s->dev_id == PCI_DEVICE_ID_ATI_MACH64_GR;
}

#endif /* MACH64_INT_H */
