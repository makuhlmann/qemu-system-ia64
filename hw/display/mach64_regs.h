/*
 * QEMU ATI Mach64 "3D Rage" (DEV_4754) register definitions
 *
 * Register numbers here are the Mach64 "IOPortTag" block index (tag >> 2 &
 * 0x1ff), NOT a byte offset.  A guest reaches a register through MMIO BAR2:
 * Block 0 registers (index 0x00-0xff, the CRTC/DAC/config plus the GUI engine)
 * sit at BAR2 + 0x400 + index*4; Block 1 registers (index 0x100-0x1ff, the
 * overlay/scaler among them) sit at BAR2 + (index-0x100)*4.  See
 * xf86-video-mach64 atimach64io.h and the Mach64 Register Reference Guide.
 *
 * This work is licensed under the GNU GPL license version 2 or later.
 */

#ifndef MACH64_REGS_H
#define MACH64_REGS_H

/* BAR2 (MMIO register aperture) size. */
#define MACH64_MMIO_SIZE        0x1000

/*
 * Decode a BAR2 byte offset to a Block-0/Block-1 register index (see the file
 * header).  Block 0 lives in the upper half of the 2 KiB register window at
 * BAR2 + 0x400; Block 1 (overlay/scaler) in the lower half.
 */
#define MACH64_REG_BLOCK0_BASE  0x400
#define MACH64_OFF_TO_REG(off)                                          \
    (((off) >= MACH64_REG_BLOCK0_BASE) ?                                \
     (((off) - MACH64_REG_BLOCK0_BASE) >> 2) :                          \
     (0x100 + ((off) >> 2)))

/* Number of Block-0 register slots we back with storage. */
#define MACH64_NREGS            0x100
/*
 * Block 1 starts at index 0x100; the overlay/scaler set lies below 0x180,
 * and the setup engine of the 3D pipe above it.
 */
#define MACH64_BLOCK1           0x100
#define MACH64_NREGS1           0x80
/* Where the two blocks are in the linear aperture, in the order of BAR2. */
#define MACH64_APER_REGS        0x7ff800
/* The registers of block 0 before this one are not those of the GUI engine. */
#define MACH64_GUI_FIRST        0x40

/* ---- Block 0: CRTC / DAC / clock / config / cursor ---- */
#define CRTC_H_TOTAL_DISP       0x00
#define CRTC_H_SYNC_STRT_WID    0x01
#define CRTC_V_TOTAL_DISP       0x02
#define CRTC_V_SYNC_STRT_WID    0x03
#define CRTC_VLINE_CRNT_VLINE   0x04
#define CRTC_OFF_PITCH          0x05
#define CRTC_INT_CNTL           0x06
#define CRTC_GEN_CNTL           0x07
#define DSP_CONFIG              0x08
#define DSP_ON_OFF              0x09
#define OVR_CLR                 0x10
#define OVR_WID_LEFT_RIGHT      0x11
#define OVR_WID_TOP_BOTTOM      0x12
#define CUR_CLR0                0x18
#define CUR_CLR1                0x19
#define CUR_OFFSET              0x1a
#define CUR_HORZ_VERT_POSN      0x1b
#define CUR_HORZ_VERT_OFF       0x1c
#define HW_DEBUG                0x1f
#define SCRATCH_REG0            0x20
#define SCRATCH_REG1            0x21
#define SCRATCH_REG2            0x22
#define SCRATCH_REG3            0x23
#define CLOCK_CNTL              0x24
#define CONFIG_STAT1            0x25
/*
 * CLOCK_CNTL indirect PLL access (dword view of the byte-addressable register):
 * byte 1 holds (PLL_ADDR << 2) | PLL_WR_EN, byte 2 is the PLL data window.
 */
#define CLOCK_CNTL_PLL_WR_EN      0x00000200ul   /* byte 1, bit 1 */
#define CLOCK_CNTL_PLL_ADDR_MASK  0x0000fc00ul   /* byte 1, bits [7:2] */
#define CLOCK_CNTL_PLL_ADDR_SHIFT 10
#define CLOCK_CNTL_PLL_DATA_MASK  0x00ff0000ul   /* byte 2 */
#define CLOCK_CNTL_PLL_DATA_SHIFT 16
#define BUS_CNTL                0x28
#define BUS_APER_REG_DIS        0x00000010u
#define BUS_MASTER_DIS          0x00000040u
#define BUS_EXT_REG_EN          0x08000000u
#define LCD_INDEX               0x29
#define LCD_DATA                0x2a
#define MEM_CNTL                0x2c

/*
 * The DDC (monitor EDID) I2C bus is exposed as LCD register 7, reached through
 * the LCD_INDEX/LCD_DATA indirection.  Each of the two lines follows the
 * Mach64 "monitor-ID pin" direction+state open-drain model, split across two
 * bytes of the 32-bit LCD_DATA register (the miniport accesses each byte on
 * its own, read-modify-write, via ReadLcdRegisterUchar/WriteLcdRegisterUchar):
 *
 *   byte 3 (bits 24-31) = DIRECTION: SDA=bit29, SCL=bit30 (1 = output/drive-enable)
 *   byte 1 (bits 8-15)  = STATE:     SDA=bit13, SCL=bit14 (driven value while an
 *       output; the live wired-AND bus level while an input, so a released SDA
 *       reads 0 when a slave pulls it low to ACK).
 * A line is pulled low only when it is an output with state 0; otherwise it is
 * released.  Within a byte the two lines sit at bit5 (SDA) and bit6 (SCL).
 */
#define MACH64_LCD_DDC_INDEX    0x07
#define MACH64_DDC_SDA          (1u << 5)      /* SDA within a LCD_DATA byte */
#define MACH64_DDC_SCL          (1u << 6)      /* SCL within a LCD_DATA byte */
#define MACH64_DDC_STATE_BYTE   1
#define MACH64_DDC_DIR_BYTE     3
#define MACH64_DDC_SDA_ST       (1u << 13)     /* dword: SDA state (byte1 bit5) */
#define MACH64_DDC_SCL_ST       (1u << 14)     /* dword: SCL state (byte1 bit6) */
#define MACH64_DDC_SDA_DIR      (1u << 29)     /* dword: SDA dir   (byte3 bit5) */
#define MACH64_DDC_SCL_DIR      (1u << 30)     /* dword: SCL dir   (byte3 bit6) */

/*
 * Rage XL hardware I2C engine (Block-0 0x0F and 0x2F, I2C_CNTL_0/1 of the
 * Rage Pro register set; the XL guide leaves both undocumented, the bit
 * names are the X.Org mach64 driver's).  The engine drives the AMC
 * connector's I2C pins (GPIO 12/13, CHS-R3L sec 3.6), where multimedia
 * boards carry their tuner and decoder; monitor DDC uses other pins.
 */
#define I2C_CNTL_0              0x0f
#define I2C_CNTL_STAT           0x0000000ful   /* byte 0: status field */
#define I2C_CNTL_DONE           0x00000001ul   /* transfer complete */
#define I2C_CNTL_NACK           0x00000002ul   /* slave did not acknowledge */
#define I2C_CNTL_HALT           0x00000004ul
#define I2C_CNTL_START          0x00000100ul
#define I2C_CNTL_STOP           0x00000200ul
#define I2C_CNTL_GO             0x00000400ul
#define I2C_CNTL_RECEIVE        0x00000800ul
#define I2C_CNTL_1              0x2f
#define I2C_DATA_PORT           0x000000fful
#define MEM_VGA_WP_SEL          0x2d
#define MEM_VGA_RP_SEL          0x2e
#define MEM_VGA_PS0             0x0000fffful   /* page of the 0xA0000 window */
#define MEM_VGA_PS1_SHIFT       16             /* page of the 0xA8000 window */
#define MEM_VGA_PAGE_SIZE       0x8000
#define DAC_REGS                0x30
#define DAC_CNTL                0x31
#define GEN_TEST_CNTL           0x34
#define CUSTOM_MACRO_CNTL       0x35
#define CONFIG_CNTL             0x37
#define CFG_MEM_AP_SIZE         0x00000003ul   /* bits 1:0, read-only */
#define CFG_MEM_AP_SIZE_2X8M    0x00000002ul
#define CFG_MEM_VGA_AP_EN       0x00000004ul   /* bit 2 */
#define CFG_MEM_AP_LOC          0x00003ff0ul   /* bits 13:4, read-only */
#define CONFIG_CHIP_ID          0x38
#define CONFIG_STAT0            0x39

/* ---- Block 0: GUI (2D) engine ---- */
#define DST_OFF_PITCH           0x40
#define DST_X                   0x41
#define DST_Y                   0x42
#define DST_Y_X                 0x43
#define DST_WIDTH               0x44
#define DST_HEIGHT              0x45
#define DST_HEIGHT_WIDTH        0x46
#define DST_X_WIDTH             0x47
#define DST_BRES_LNTH           0x48
#define DST_BRES_ERR            0x49
#define DST_BRES_INC            0x4a
#define DST_BRES_DEC            0x4b
#define DST_CNTL                0x4c
#define DST_Y_X_ALIAS           0x4d           /* RAGE XL RRG: DST_Y_X alias */
#define TRAIL_BRES_ERR          0x4e
#define TRAIL_BRES_INC          0x4f
#define TRAIL_BRES_DEC          0x50
#define LEAD_BRES_LNTH          0x51           /* DST_BRES_LNTH again */
#define Z_OFF_PITCH             0x52
#define Z_CNTL                  0x53
#define ALPHA_TST_CNTL          0x54
#define SECONDARY_STW_EXP       0x56
#define SECONDARY_S_X_INC       0x57           /* X_INC, Y_INC, START each */
#define SECONDARY_W_X_INC       0x5a           /* of S, W and T */
#define SECONDARY_T_X_INC       0x5d
#define SRC_OFF_PITCH           0x60
#define SRC_X                   0x61
#define SRC_Y                   0x62
#define SRC_Y_X                 0x63
#define SRC_WIDTH1              0x64
#define SRC_HEIGHT1             0x65
#define SRC_HEIGHT1_WIDTH1      0x66
#define SRC_X_START             0x67
#define SRC_Y_START             0x68
#define SRC_Y_X_START           0x69
#define SRC_WIDTH2              0x6a
#define SRC_HEIGHT2             0x6b
#define SRC_HEIGHT2_WIDTH2      0x6c
#define SRC_CNTL                0x6d
#define TEX_0_OFFSET            0x70           /* to TEX_10_OFFSET, 0x7a */
#define SCALE_OFF               0x70
#define SCALE_WIDTH             0x77
#define SCALE_HEIGHT            0x78
#define SCALE_PITCH             0x7b
#define SCALE_X_INC             0x7c
#define SCALE_Y_INC             0x7d
#define SCALE_VACC              0x7e
#define SCALE_3D_CNTL           0x7f
#define HOST_DATA0              0x80
#define HOST_DATA1              0x81
#define HOST_DATA2              0x82
#define HOST_DATA3              0x83
#define HOST_DATA4              0x84
#define HOST_DATA5              0x85
#define HOST_DATA6              0x86
#define HOST_DATA7              0x87
#define HOST_DATA8              0x88
#define HOST_DATA9              0x89
#define HOST_DATAA              0x8a
#define HOST_DATAB              0x8b
#define HOST_DATAC              0x8c
#define HOST_DATAD              0x8d
#define HOST_DATAE              0x8e
#define HOST_DATAF              0x8f
#define HOST_CNTL               0x90
#define BM_HOSTDATA             0x91
#define BM_ADDR                 0x92    /* and BM_DATA */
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
#define DP_CHAIN_MASK           0xb3
#define DP_PIX_WIDTH            0xb4
#define DP_MIX                  0xb5
#define DP_SRC                  0xb6
#define DP_FRGD_CLR_MIX         0xb7
#define DP_FRGD_BKGD_CLR        0xb8
#define USR_DST_PITCH           0xbc
#define DP_SET_GUI_ENGINE2      0xbe
#define DP_SET_GUI_ENGINE       0xbf

/*
 * DP_SET_GUI_ENGINE (RAGE XL Register Reference sec 5.2): one write programs
 * the whole data path.  SET_DST_PITCH anchors the low fields -- it is 4 (640)
 * on a 640-wide guest and 8 (1024) on a 1024-wide one -- and SET_DRAWING_COMBO
 * the high ones: at bits 23:20 the values XP and Server 2003 write decode to
 * the defined rows of RRG Table 5-12 (1, 2, 3, 5, 11, 13) and nowhere else.
 * Only the fields the model can act on are decoded.
 */
#define DP_SGE_DST_PIX_WIDTH    0x00000038ul   /* 000 = mono, 010 = 8 bpp ... */
#define DP_SGE_DST_PIX_WIDTH_SHIFT 3
#define DP_SGE_SRC_PIX_WIDTH    0x00000040ul   /* 0 = mono, 1 = same as dst   */
#define DP_SGE_DST_OFFSET       0x00000380ul
#define DP_SGE_DST_OFFSET_SHIFT 7
#define DP_SGE_DST_PITCH        0x00003c00ul
#define DP_SGE_DST_PITCH_SHIFT  10
#define DP_SGE_DST_PITCH_BY_2   0x00004000ul
#define DP_SGE_SRC_OFFPITCH_COPY 0x00008000ul
#define DP_SGE_SRC_HGTWID       0x00030000ul
#define DP_SGE_SRC_HGTWID_SHIFT 16
#define DP_SGE_DRAWING_COMBO    0x00f00000ul
#define DP_SGE_DRAWING_COMBO_SHIFT 20
#define DP_SGE_BUS_MASTER_OP_SHIFT 24
#define DP_SGE_BUS_MASTER_EN    0x04000000ul
#define DP_SGE_BUS_MASTER_SYNC  0x08000000ul
#define DP_SGE_HOST_TRIPLE_EN   0x10000000ul

/* DP_SET_GUI_ENGINE2, the fields that have no register layout of their own. */
#define DP_SGE2_BKGD_MIX        0x0000000ful
#define DP_SGE2_FRGD_MIX_SHIFT  4
#define DP_SGE2_BKGD_SRC_SHIFT  8
#define DP_SGE2_FRGD_SRC_SHIFT  11
#define DP_SGE2_MONO_SRC_SHIFT  14
#define DP_SGE2_DST_DIR_SHIFT   16             /* DST_X_DIR and DST_Y_DIR */
#define DP_SGE2_PAT_MONO_EN     0x00040000ul
#define DP_SGE2_SRC_PATT_ROT_EN 0x00080000ul
#define DP_SGE2_SET_WRITE_MASK  0x00400000ul
#define DP_SGE2_DST_PIX_WIDTH_SHIFT 23
#define DP_SGE2_SRC_PIX_WIDTH   0x04000000ul
#define DP_SGE2_DST_PITCH_SHIFT 27
#define DP_SGE2_SRC_OFFPITCH_COPY 0x80000000ul

/* DST_BRES_LNTH, over the fields of the same draw size and trailing edge. */
#define DST_BRES_DRAW_TRAP      0x00008000ul
#define DST_BRES_TRAIL_X_SHIFT  16
#define DST_BRES_LINE_DIS       0x80000000ul

#define DST_X_Y                 0xba
#define DST_WIDTH_HEIGHT        0xbb
#define CLR_CMP_CLR             0xc0
#define CLR_CMP_MSK             0xc1
#define CLR_CMP_CNTL            0xc2
#define FIFO_STAT               0xc4
#define CONTEXT_MASK            0xc8
#define CONTEXT_LOAD_CNTL       0xcb
#define GUI_TRAJ_CNTL           0xcc
#define GUI_STAT                0xce
#define S_X_INC2                0xd0           /* the 3D RAGE */
#define T_X_INC2                0xd6
#define TEX_PALETTE_INDEX       0xd0           /* the RAGE PRO and RAGE XL */
#define STW_EXP                 0xd1
#define LOG_MAX_INC             0xd2
#define S_X_INC                 0xd3           /* S_XINC_START on the 3D RAGE */
#define S_Y_INC                 0xd4
#define S_START                 0xd5
#define W_X_INC                 0xd6
#define T_X_INC                 0xd9
#define T_Y_INC                 0xda
#define T_START                 0xdb
#define TEX_SIZE_PITCH          0xdc
#define TEX_CNTL                0xdd
#define SECONDARY_TEX_OFFSET    0xde
#define TEX_PALETTE             0xdf
#define COMPOSITE_SHADOW_ID     0xe6
#define SPECULAR_RED_X_INC      0xe7           /* X_INC, Y_INC, START each */
#define RED_X_INC               0xf0           /* of red, green and blue */
#define GREEN_X_INC             0xf3
#define BLUE_X_INC              0xf6
#define Z_X_INC                 0xf9
#define ALPHA_X_INC             0xfc           /* ALPHA_FOG_X_INC */
#define SCALE_HACC              0xf2

/*
 * Three registers of the scaler are the ones of an interpolator as well
 * (3D RAGE RRG p. 6-9, 6-12, 6-13).
 */
static inline unsigned mach64_reg_canonical(unsigned reg)
{
    switch (reg) {
    case S_Y_INC:
        return SCALE_PITCH;
    case RED_X_INC:
        return SCALE_X_INC;
    case GREEN_X_INC:
        return SCALE_Y_INC;
    default:
        return reg;
    }
}

/* ---- Block 1: bus mastering (RAGE XL RRG sec 6.2) ---- */
#define BM_FRAME_BUF_OFFSET     0x160
#define BM_SYSTEM_MEM_ADDR      0x161
#define BM_COMMAND              0x162
#define BM_STATUS               0x163
#define BM_GUI_TABLE            0x16e
#define BM_SYSTEM_TABLE         0x16f

#define BM_BYTE_COUNT           0x00001ffful
#define BM_FRAME_OFFSET_HOLD    0x40000000ul
#define BM_END_OF_LIST          0x80000000ul
#define BM_ADDR_IDCT            0x80000000ul

/* BUS_MASTER_OP of SRC_CNTL */
#define BM_OP_FRAME_TO_SYSTEM   0
#define BM_OP_SYSTEM_TO_FRAME   1
#define BM_OP_FRGD_TO_SYSTEM    2
#define BM_OP_SYSTEM_TO_REGS    3

/* ---- CRTC_GEN_CNTL bits ---- */
#define CRTC_DBL_SCAN_EN        0x00000001ul
#define CRTC_HSYNC_DIS          0x00000004ul
#define CRTC_VSYNC_DIS          0x00000008ul
#define CRTC_DISPLAY_DIS        0x00000040ul
#define CRTC_PIX_WIDTH          0x00000700ul
#define CRTC_PIX_WIDTH_SHIFT    8
#define CRTC_VSYNC_INT_EN       0x00001000ul
#define CRTC_VSYNC_INT          0x00002000ul   /* status; write 1 to ack */
#define CRTC_LOCK_REGS          0x00400000ul
#define CRTC_EXT_DISP_EN        0x01000000ul
#define CRTC_EN                 0x02000000ul

/* ---- CRTC_H_TOTAL_DISP / CRTC_V_TOTAL_DISP ---- */
#define CRTC_H_DISP             0x01ff0000ul   /* (chars - 1) in high half */
#define CRTC_V_DISP             0x07ff0000ul   /* (lines - 1) in high half */

/* ---- CRTC_OFF_PITCH ---- */
#define CRTC_OFFSET_MASK        0x000ffffful   /* in units of 8 bytes */
#define CRTC_OFFSET_LOCK        0x00100000ul   /* R: offset not yet used */
#define CRTC_PITCH_MASK         0xffc00000ul   /* in units of 8 pixels */
#define CRTC_PITCH_SHIFT        22

/* ---- CRTC_INT_CNTL (reg 0x06): interrupt enable + status ---- */
#define CRTC_VBLANK             0x00000001ul   /* vblank status (read-only) */
#define CRTC_VBLANK_INT_EN      0x00000002ul
#define CRTC_VBLANK_INT         0x00000004ul   /* status; write 1 to ack */
#define CRTC_VLINE_INT_EN       0x00000008ul
#define CRTC_VLINE_INT          0x00000010ul   /* status; write 1 to ack */
#define CRTC_VLINE_SYNC         0x00000020ul   /* odd scan line (read-only) */
#define CRTC_FRAME              0x00000040ul   /* odd frame (read-only) */
#define CRTC_OVERLAY_EOF_INT    0x00200000ul   /* status; write 1 to ack */
#define BUSMASTER_EOL_INT       0x02000000ul   /* status; write 1 to ack */
#define CRTC_VBLANK_BIT2_INT    0x80000000ul   /* status, no enable bit */
/*
 * RAGE XL RRG pp. 4-51..4-53: the _INT status bits (2, 4, 8, 10, 13, 15, 17,
 * 19, 21, 23, 25, 27, 30, 31) clear when 1 is written to them, the _INT_EN
 * bits are read/write, and the rest (VBLANK, VLINE_SYNC, FRAME, CRTC2_VBLANK,
 * CRTC2_VLINE_SYNC) is live status that ignores writes.
 */
#define CRTC_INT_ACKS           0xcaaaa514ul
#define CRTC_INT_ENS            0x2555528aul
#define CRTC_INT_LIVE           0x10000861ul

/* ---- HW_DEBUG (reg 0x1F), RAGE XL RRG p. 4-30 ---- */
#define HW_DEBUG_BYPASS_SUBPIC_DBF   0x00000001ul
#define HW_DEBUG_BLOCK_DBL_BUF       0x00008000ul
#define HW_DEBUG_SEL_VBLANK_DBL_BUF  0x00100000ul

/* ---- CRTC_VLINE_CRNT_VLINE (reg 0x04): current scanline ---- */
#define CRTC_VLINE              0x000007fful   /* programmed compare value */
#define CRTC_CRNT_VLINE         0x07ff0000ul   /* current scanline */
#define CRTC_CRNT_VLINE_SHIFT   16

/* ---- DAC_CNTL ---- */
#define DAC_PALETTE_ACCESS      0x00000020ul   /* XL: DAC_REGS = palette 2 */
#define DAC_PALETTE2_SNOOP_EN   0x00000040ul   /* XL: palette 1 writes both */
#define DAC_8BIT_EN             0x00000100ul

/* ---- GEN_TEST_CNTL ---- */
#define GEN_CUR_EN              0x00000080ul   /* hardware cursor enable */
#define GEN_GUI_RESETB          0x00000100ul   /* 264xT: 0 = engine in reset */
#define GEN_SOFT_RESET          0x00000200ul   /* VTB/GTB: engine soft reset */

/* ---- CONFIG_CHIP_ID ---- */
#define CFG_CHIP_TYPE           0x0000fffful   /* = PCI device id */
#define CFG_CHIP_CLASS          0x00ff0000ul
#define CFG_CHIP_REV            0xff000000ul

/* ---- CONFIG_STAT0 (CONFIG_STATUS64_0) straps a real VBIOS POST leaves ---- */
#define CFG_MEM_TYPE_T          0x00000007ul   /* 264xT memory type (bits[2:0]) */
#define CFG_VGA_EN_T            0x00000010ul   /* VT/GT VGA enable */
#define CFG_CLOCK_EN_T          0x00000020ul   /* GUI clock always on */
#define CFG_VGA_EN              0x00800000ul   /* GX/CX VGA enable */
#define CFG_CHIP_EN             0x02000000ul   /* GX/CX chip enable */
#define MEM_264_SGRAM           0x5            /* SGRAM (1:1) memory type */

/* ---- MEM_CNTL memory-size fields ---- */
#define CTL_MEM_SIZE            0x00000007ul   /* <264VTB: index into size table */
#define CTL_MEM_SIZEB          0x0000000ful    /* 264VTB+: encoded size */
#define CTL_MEM_SIZE_8M         0x5            /* videoRamSizes[5] = 8192 KiB */
#define CTL_MEM_SIZEB_8M        0xB            /* (0xB-3)*1024 = 8192 KiB */

/* ---- GUI_STAT / FIFO_STAT ---- */
#define GUI_ACTIVE              0x00000001ul
/*
 * GUI_STAT's GUI_FIFO field counts the DWORDs still FREE in the command FIFO
 * (RAGE XL Register Reference sec 5.2.8), the opposite sense to FIFO_STAT,
 * where a set bit marks a filled entry (sec 5.2.6).  A driver that waits for
 * room spins for ever on a zero here.  The depth follows
 * CMDFIFO_SIZE_MODE@GUI_CNTL, whose reset mode 00 gives 512 DWORDs of PIO.
 */
#define GUI_FIFO_SHIFT          16
#define GUI_FIFO_PIO_DWORDS     512

/* ---- pixel-width codes (CRTC_PIX_WIDTH and DP_*_PIX_WIDTH nibbles) ---- */
#define PIX_WIDTH_1BPP          0x00
#define PIX_WIDTH_4BPP          0x01
#define PIX_WIDTH_8BPP          0x02
#define PIX_WIDTH_15BPP         0x03
#define PIX_WIDTH_16BPP         0x04
#define PIX_WIDTH_24BPP         0x05
#define PIX_WIDTH_32BPP         0x06

/* ---- DP_PIX_WIDTH fields ---- */
#define DP_DST_PIX_WIDTH        0x0000000ful
#define DP_SRC_PIX_WIDTH        0x00000f00ul
#define DP_SRC_PIX_WIDTH_SHIFT  8
#define DP_COMPOSITE_PIX_WIDTH  0x000000f0ul
#define DP_HOST_PIX_WIDTH       0x000f0000ul
#define DP_HOST_PIX_WIDTH_SHIFT 16
#define DP_HOST_TRIPLE_EN       0x00002000ul
#define DP_BYTE_PIX_ORDER       0x01000000ul   /* 1 = LSB first in each byte */
#define DP_CONVERSION_TEMP      0x02000000ul   /* 1 = red at 9300 K too */
#define DP_CI4_RGB_LOW          0x04000000ul   /* a nibble of the texel is */
#define DP_CI4_RGB_HIGH         0x08000000ul   /* bits 23:20 over the index */

/* ---- DP_MIX ---- */
#define DP_BKGD_MIX             0x0000001ful
#define DP_FRGD_MIX             0x001f0000ul
#define DP_FRGD_MIX_SHIFT       16

/* ROP / mix codes (DP_FRGD_MIX and DP_BKGD_MIX). */
#define MIX_NOT_DST             0x00
#define MIX_0                   0x01
#define MIX_1                   0x02
#define MIX_DST                 0x03
#define MIX_NOT_SRC             0x04
#define MIX_XOR                 0x05
#define MIX_XNOR                0x06
#define MIX_SRC                 0x07
#define MIX_NAND                0x08
#define MIX_NOT_SRC_OR_DST      0x09
#define MIX_SRC_OR_NOT_DST      0x0a
#define MIX_OR                  0x0b
#define MIX_AND                 0x0c
#define MIX_SRC_AND_NOT_DST     0x0d
#define MIX_NOT_SRC_AND_DST     0x0e
#define MIX_NOR                 0x0f

/* ---- DP_SRC ---- */
#define DP_BKGD_SRC             0x00000007ul
#define DP_FRGD_SRC             0x00000700ul
#define DP_FRGD_SRC_SHIFT       8
#define DP_MONO_SRC             0x00030000ul
#define DP_MONO_SRC_SHIFT       16
#define DP_MONO_SRC_ALLONES     0x0
#define DP_MONO_SRC_PATTERN     0x1
#define DP_MONO_SRC_HOST        0x2
#define DP_MONO_SRC_BLIT        0x3

/* Source-select codes for DP_FRGD_SRC / DP_BKGD_SRC. */
#define SRC_BKGD                0x0            /* DP_BKGD_CLR */
#define SRC_FRGD                0x1            /* DP_FRGD_CLR */
#define SRC_HOST                0x2            /* HOST_DATA* */
#define SRC_BLIT                0x3            /* blit source pixels */
#define SRC_PATTERN             0x4            /* the fixed colour patterns */
#define SRC_SCALER              0x5            /* front-end scaler or 3D */

/* ---- DST_CNTL ---- */
#define DST_X_DIR               0x00000001ul   /* 1 = left-to-right */
#define DST_Y_DIR               0x00000002ul   /* 1 = top-to-bottom */
#define DST_Y_MAJOR             0x00000004ul
#define DST_X_TILE              0x00000008ul
#define DST_Y_TILE              0x00000010ul
#define DST_LAST_PEL            0x00000020ul
#define DST_POLYGON_EN          0x00000040ul
#define DST_24_ROT_EN           0x00000080ul
#define DST_24_ROT              0x00000700ul
#define DST_24_ROT_SHIFT        8
#define DST_BRES_SIGN           0x00000800ul   /* 1 = error term 0 is negative */
#define DST_POLYGON_RTEDGE_DIS  0x00001000ul
#define TRAIL_X_DIR             0x00002000ul
#define TRAP_FILL_DIR           0x00004000ul   /* 1 = left-to-right */
#define TRAIL_BRES_SIGN         0x00008000ul
#define BRES_SIGN_AUTO          0x00020000ul
#define SUB_PIX_ON              0x00100000ul

/* ---- DST_WIDTH ---- */
#define DST_WIDTH_FILL_DIS      0x80000000ul   /* write without launching */

/* ---- SRC_CNTL ---- */
#define SRC_PATT_EN             0x00000001ul
#define SRC_PATT_ROT_EN         0x00000002ul
#define SRC_LINEAR_EN           0x00000004ul
#define SRC_BYTE_ALIGN          0x00000008ul
#define SRC_LINE_X_DIR          0x00000010ul
#define SRC_8X8X8_BRUSH         0x00000020ul
#define SRC_BUS_MASTER_EN       0x00000100ul
#define SRC_BUS_MASTER_SYNC     0x00000200ul
#define SRC_BUS_MASTER          0x00000f00ul   /* _EN, _SYNC and _OP */
#define SRC_BUS_MASTER_OP_SHIFT 10
#define SRC_8X8X8_BRUSH_LOADED  0x00001000ul
#define SRC_COLOR_REG_WRITE_EN  0x00002000ul

/* ---- PAT_CNTL ---- */
#define PAT_MONO_EN             0x00000001ul
#define PAT_CLR_4x2_EN          0x00000002ul

/* ---- HOST_CNTL ---- */
#define HOST_BYTE_ALIGN         0x00000001ul
#define HOST_BIG_ENDIAN_EN      0x00000002ul

/*
 * GUI_TRAJ_CNTL (MM 0_CC) "is a composite of registers DST_CNTL, SRC_CNTL,
 * PAT_CNTL, and HOST_CNTL" (RAGE XL RRG sec 5.2.9), in that order from the
 * low byte up: DST_CNTL takes two bytes, the other three one nibble or byte
 * each.  Anchored by the DRAWING_COMBO values of RRG Table 5-12 --
 * SrcLinearEnable is 0004_0000h (SRC_CNTL bit 2), PatMonoEnable 0100_0000h
 * (PAT_CNTL bit 0) and HostByteAlign 1000_0000h (HOST_CNTL bit 0).
 */
#define GUI_TRAJ_DST_CNTL_SHIFT  0
#define GUI_TRAJ_DST_CNTL_MASK   0x0000fffful
#define GUI_TRAJ_SRC_CNTL_SHIFT  16
#define GUI_TRAJ_SRC_CNTL_MASK   0x00ff0000ul
#define GUI_TRAJ_PAT_CNTL_SHIFT  24
#define GUI_TRAJ_PAT_CNTL_MASK   0x0f000000ul
#define GUI_TRAJ_HOST_CNTL_SHIFT 28
#define GUI_TRAJ_HOST_CNTL_MASK  0xf0000000ul

/* ---- CLR_CMP_CNTL ---- */
#define CLR_CMP_FN              0x00000007ul   /* a true result keeps dst */
#define CLR_CMP_FN_FALSE        0x0
#define CLR_CMP_FN_TRUE         0x1
#define CLR_CMP_FN_NOT_EQUAL    0x4
#define CLR_CMP_FN_EQUAL        0x5
#define CLR_CMP_SRC             0x03000000ul
#define CLR_CMP_SRC_DST         0x0
#define CLR_CMP_SRC_2D          0x1
#define CLR_CMP_SRC_SCALER      0x2

/* ---- SCALE_3D_CNTL (264VT/3D RAGE RRG p. 6-4) ---- */
#define FES_PIX_EXPAND          0x00000001ul
#define FES_DITHER_TABLE        0x00000002ul
#define FES_DITHER_EN           0x00000004ul
#define FES_DITHER_INIT         0x00000008ul
#define FES_ROUND_EN            0x00000010ul
#define FES_PIX_REP             0x00000100ul
#define FES_NEAREST_TEX_VIS     0x00000200ul
#define FES_APPLE_YUV           0x00000400ul
#define FES_COLOR_OVERRIDE      0x00002000ul
#define FES_SIGNED_DST_CLAMP    0x00008000ul
#define FES_MIP_MAP_DISABLE     0x01000000ul
#define FES_BILINEAR_TEX_EN     0x02000000ul
#define FES_TEX_AMASK_AEN       0x10000000ul
#define FES_TEX_AMASK_MODE      0x20000000ul
#define FES_TEX_MAP_AEN         0x40000000ul
#define FES_SRC_3D_SEL          0x80000000ul
#define FES_FCN_SCALE           1              /* SCALE_3D_FCN, bits 7:6 */
#define FES_FCN_TEXTURE         2
#define FES_FCN_SHADE           3
#define FES_ALPHA_EN            1              /* ALPHA_FOG_EN, bits 12:11 */
#define FES_FOG_EN              2

/* ---- Z_CNTL (RAGE XL RRG) ---- */
#define Z_EN                    0x00000001ul
#define Z_SRC_2D                0x00000002ul
#define Z_MASK                  0x00000100ul   /* 1 = write the depth */

/* ---- ALPHA_TST_CNTL (RAGE XL RRG) ---- */
#define ALPHA_TST_EN            0x00000001ul
#define ALPHA_MOD_MSB           0x00000080ul
#define ALPHA_TST_SRC_SEL       0x00001000ul
#define FOG_TABLE_EN            0x00002000ul
#define COMPOSITE_CI4_RGB_LOW   0x10000000ul
#define COMPOSITE_CI4_RGB_HIGH  0x20000000ul
#define COMPOSITE_SHADOW        0x40000000ul
#define SPECULAR_LIGHT_EN       0x80000000ul

/*
 * ---- TEX_CNTL ----
 * The bits are from the header of Mesa's mach64 driver, except for the LOD
 * bias in bits 3:0.
 */
#define TEX_COMP_FACTOR_SHIFT   4
#define TEX_COMPOSITE           0x00000100ul
#define TEX_COMP_MIN_2X2        0x00000800ul
#define TEX_COMP_MAG_2X2        0x00001000ul
#define TEX_COMP_ALPHA          0x00002000ul
#define TEX_TILING              0x00004000ul
#define TEX_COMP_TILING         0x00008000ul
#define TEX_CLAMP_S             0x00020000ul
#define TEX_CLAMP_T             0x00040000ul
#define TEX_ST_DIRECT           0x00080000ul   /* S and T have the factor W */
#define TEX_SRC_AGP             0x00100000ul
#define TEX_VQ                  0x00200000ul
#define TEX_COMP_VQ             0x00400000ul
#define TEX_SEC_CLAMP_S         0x01000000ul
#define TEX_SEC_CLAMP_T         0x02000000ul
#define TEX_WRAP_S              0x10000000ul
#define TEX_WRAP_T              0x20000000ul
#define TEX_SECONDARY_STW       0x80000000ul

/*
 * The pixel widths that only the scaler tells apart, in DP_SCALE_PIX_WIDTH
 * (DP_PIX_WIDTH bits 31:28) and in part in DP_DST_PIX_WIDTH.
 */
#define FES_CI8                 0x2
#define FES_RGB1555             0x3
#define FES_RGB565              0x4
#define FES_RGB8888             0x6
#define FES_RGB332              0x7
#define FES_Y8                  0x8
#define FES_RGB8                0x9
#define FES_VYUY422             0xb
#define FES_YVYU422             0xc
#define FES_AYUV444             0xe
#define FES_RGB4444             0xf

/*
 * ---- Block 1: overlay and back-end scaler (264VT/3D RAGE RRG chapter 5) ----
 * The SCALER_BUF* and SCALER_COLOUR_CNTL/H_COEFF indices and the field
 * positions follow xf86-video-mach64 atiregs.h for the GTPro family.
 */
#define OVERLAY_Y_X_START       0x100
#define OVERLAY_Y_X_END         0x101
#define OVERLAY_VIDEO_KEY_CLR   0x102
#define OVERLAY_VIDEO_KEY_MSK   0x103
#define OVERLAY_GRAPHICS_KEY_CLR 0x104
#define OVERLAY_GRAPHICS_KEY_MSK 0x105
#define OVERLAY_KEY_CNTL        0x106
#define OVERLAY_SCALE_INC       0x108
#define OVERLAY_SCALE_CNTL      0x109
#define SCALER_HEIGHT_WIDTH     0x10a
#define OVERLAY_TEST            0x10b
#define SCALER_THRESHOLD        0x10c
#define SCALER_BUF0_OFFSET      0x10d
#define SCALER_BUF1_OFFSET      0x10e
#define SCALER_BUF_PITCH        0x10f
#define VIDEO_FORMAT            0x112
#define SCALER_COLOUR_CNTL      0x154
#define SCALER_H_COEFF0         0x155
#define SCALER_H_COEFF4         0x159
#define SCALER_BUF0_OFFSET_U    0x175
#define SCALER_BUF0_OFFSET_V    0x176
#define SCALER_BUF1_OFFSET_U    0x177
#define SCALER_BUF1_OFFSET_V    0x178

/* OVERLAY_Y_X_START / _END */
#define OVERLAY_Y_MASK          0x000003fful
#define OVERLAY_X_MASK          0x03ff0000ul
#define OVERLAY_X_SHIFT         16
#define OVERLAY_LOCK            0x80000000ul

/* OVERLAY_KEY_CNTL; the CMP_MIX field width is from the ATI SDK DEFINEVT.H */
#define OVERLAY_VIDEO_FN        0x00000007ul
#define OVERLAY_GRAPHICS_FN     0x00000070ul
#define OVERLAY_GRAPHICS_FN_SHIFT 4
#define OVERLAY_CMP_MIX         0x00000f00ul
#define OVERLAY_CMP_MIX_SHIFT   8
#define OVERLAY_EXCLUSIVE_EN    0x80000000ul   /* video only in the window */

/* OVERLAY_SCALE_CNTL */
#define SCALE_PIX_EXPAND        0x00000001ul
#define SCALE_Y2R_TEMP          0x00000002ul
#define SCALE_HORZ_MODE         0x00000004ul
#define SCALE_VERT_MODE         0x00000008ul
#define SCALE_SIGNED_UV         0x00000010ul
#define SCALE_GAMMA_SEL         0x00000060ul
#define SCALE_BANDWIDTH         0x04000000ul
#define OVERLAY_EN              0x40000000ul
#define SCALE_EN                0x80000000ul

/* VIDEO_FORMAT.SCALER_IN */
#define SCALER_IN_MASK          0x000f0000ul
#define SCALER_IN_15BPP         0x00030000ul
#define SCALER_IN_16BPP         0x00040000ul
#define SCALER_IN_32BPP         0x00060000ul
#define SCALER_IN_YUV9          0x00090000ul
#define SCALER_IN_YUV12         0x000a0000ul
#define SCALER_IN_VYUY422       0x000b0000ul
#define SCALER_IN_YVYU422       0x000c0000ul

/*
 * ---- Block 1: setup engine ----
 * The RAGE XL RRG only mentions it.  The addresses are from the register lists
 * of the RAGE LT PRO RRG-G03300, without those of VERTEX_3_SECONDARY_*: the
 * list puts them on other registers of the vertices, and Mesa has these.  The
 * bits of SETUP_CNTL are from Mesa too.
 */
#define SETUP_FIRST             0x190          /* VERTEX_1_S */
#define ONE_OVER_AREA_1         0x197
#define ONE_OVER_AREA_2         0x19f
#define ONE_OVER_AREA_3         0x1a7
#define VERTEX_3_SECONDARY_S    0x1a8
#define VERTEX_1_S_ALIAS        0x1ab
#define VERTEX_3_X_Y_ALIAS      0x1bf
#define ONE_OVER_AREA_UC        0x1c0
#define SETUP_CNTL              0x1c1
#define VERTEX_1_SECONDARY_S    0x1ca
#define VERTEX_2_SECONDARY_S    0x1cd
#define SETUP_LAST              0x1cf
#define MACH64_NSETUP           (SETUP_LAST - SETUP_FIRST + 1)

#define SETUP_DONT_START_TRI    0x00000001ul
#define SETUP_DONT_START_ANY    0x00000004ul
#define SETUP_SOLID_MODE        0x00000020ul
#define SETUP_CONTINUE          0x80000000ul

/* Internal PLL registers (RAGE XL RRG pp. 4-73..4-76, 4-85) */
#define PLL_REF_DIV             0x02
#define PLL_VCLK_CNTL           0x05
#define PLL_VCLK_SRC_SEL        0x03
#define PLL_VCLK_SRC_PLLVCLK    0x03
#define PLL_ECP_DIV             0x30
#define PLL_VCLK_POST_DIV       0x06
#define PLL_VCLK0_FB_DIV        0x07
#define PLL_VCLK3_FB_DIV        0x0a
#define PLL_EXT_CNTL            0x0b
#define PLL_EXT_VPLL_MSB        0x1c
#define PLL_EXT_VPLL_UPDATE     0x08

#endif /* MACH64_REGS_H */
