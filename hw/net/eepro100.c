/*
 * QEMU i8255x (PRO100) emulation
 *
 * Copyright (C) 2006-2011 Stefan Weil
 *
 * Portions of the code are copies from grub / etherboot eepro100.c
 * and linux e100.c.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * The PME# pin and the programmable wake-up filters are not implemented.
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "hw/pci/pci_device.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "net/net.h"
#include "net/eth.h"
#include "net/checksum.h"
#include "hw/nvram/eeprom93xx.h"
#include "system/system.h"
#include "system/dma.h"
#include "system/reset.h"
#include "system/runstate.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/main-loop.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "trace.h"

/* QEMU sends frames smaller than 60 bytes to ethernet nics.
 * Such frames are rejected by real nics and their emulations.
 * To avoid this behaviour, other nic emulations pad received
 * frames. The following definition enables this padding for
 * eepro100, too. We keep the define around in case it might
 * become useful the future if the core networking is ever
 * changed to pad short packets itself. */
#define CONFIG_PAD_RECEIVED_FRAMES

/* Debug EEPRO100 card. */
#if 0
# define DEBUG_EEPRO100
#endif

#ifdef DEBUG_EEPRO100
#define logout(fmt, ...) fprintf(stderr, "EE100\t%-24s" fmt, __func__, ## __VA_ARGS__)
#else
#define logout(fmt, ...) ((void)0)
#endif

/* Set flags to 0 to disable debug output. */
#define INT     1       /* interrupt related actions */
#define MDI     1       /* mdi related actions */
#define OTHER   1
#define RXTX    1
#define EEPROM  1       /* eeprom related actions */

#define TRACE(flag, command) ((flag) ? (command) : (void)0)

#define missing(text) \
    qemu_log_mask(LOG_UNIMP, "eepro100: not implemented: " text "\n")

#define MAX_ETH_FRAME_SIZE 1514

/* This driver supports several different devices which are declared here. */
#define i82550          0x82550
#define i82551          0x82551
#define i82557A         0x82557a
#define i82557B         0x82557b
#define i82557C         0x82557c
#define i82558A         0x82558a
#define i82558B         0x82558b
#define i82559A         0x82559a
#define i82559B         0x82559b
#define i82559C         0x82559c
#define i82559ER        0x82559e
#define i82562          0x82562
#define i82801          0x82801

/* Use 64 word EEPROM. TODO: could be a runtime option. */
#define EEPROM_SIZE     64

#define PCI_MEM_SIZE            (4 * KiB)
#define PCI_IO_MAX_SIZE         64

/* The receive FIFO of the 82558 and later (82559 data sheet 2.2). */
#define E100_RX_FIFO_SIZE       (3 * KiB)
/* A record: length, status and the frame.  The 4 bytes stand for the CRC. */
#define E100_RX_FIFO_HEADER     4

/* 512 bit times at 100 Mb/s. */
#define E100_SLOT_TIME_NS       5120

#define BITS(n, m) (((0xffffffffU << (31 - n)) >> (31 - n + m)) << m)

/* The SCB accepts the following controls for the Tx and Rx units: */
#define  CU_NOP         0x0000  /* No operation. */
#define  CU_START       0x0010  /* CU start. */
#define  CU_RESUME      0x0020  /* CU resume. */
#define  CU_HP_START    0x0030  /* CU high-priority queue start. */
#define  CU_STATSADDR   0x0040  /* Load dump counters address. */
#define  CU_SHOWSTATS   0x0050  /* Dump statistical counters. */
#define  CU_CMD_BASE    0x0060  /* Load CU base address. */
#define  CU_DUMPSTATS   0x0070  /* Dump and reset statistical counters. */
#define  CU_SRESUME     0x00a0  /* CU static resume. */
#define  CU_HP_RESUME   0x00b0  /* CU high-priority queue resume. */

#define  RU_NOP         0x0000
#define  RX_START       0x0001
#define  RX_RESUME      0x0002
#define  RU_ABORT       0x0004
#define  RX_HDS_LOAD    0x0005
#define  RX_ADDR_LOAD   0x0006
#define  RX_RESUMENR    0x0007
#define INT_MASK        0x0100
#define DRVR_INT        0x0200  /* Driver generated interrupt. */

typedef struct {
    uint32_t io_size;
    uint32_t flash_size;
    bool mem_prefetch;
} E100PCIBarInfo;

typedef struct {
    const char *name;
    const char *desc;
    uint16_t device_id;
    uint8_t revision;
    uint16_t subsystem_vendor_id;
    uint16_t subsystem_id;

    uint32_t device;
    const E100PCIBarInfo *bar;
    uint8_t stats_size;
    bool has_extended_tcb_support;
    bool has_priority_queues;
    bool has_static_resume;
    bool power_management;
    /* Max_Lat and PMC where a part differs from the manual (0: 18h, 7E21h). */
    uint8_t max_lat;
    uint16_t pmc;
} E100PCIDeviceInfo;

/* Offsets to the various registers.
   All accesses need not be longword aligned. */
typedef enum {
    SCBStatus = 0,              /* Status Word. */
    SCBAck = 1,
    SCBCmd = 2,                 /* Rx/Command Unit command and status. */
    SCBIntmask = 3,
    SCBPointer = 4,             /* General purpose pointer. */
    SCBPort = 8,                /* Misc. commands and operands.  */
    SCBflash = 12,              /* Flash memory control. */
    SCBeeprom = 14,             /* EEPROM control. */
    SCBCtrlMDI = 16,            /* MDI interface control. */
    SCBEarlyRx = 20,            /* Early receive byte count. */
    SCBFlow = 24,               /* Flow Control. */
    SCBpmdr = 27,               /* Power Management Driver. */
    SCBgctrl = 28,              /* General Control. */
    SCBgstat = 29,              /* General Status. */
    SCBeepromSemaphore = 30,
} E100RegisterOffset;

/* A speedo3 transmit buffer descriptor with two buffers... */
typedef struct {
    uint16_t status;
    uint16_t command;
    uint32_t link;              /* void * */
    uint32_t tbd_array_addr;    /* transmit buffer descriptor array address. */
    uint16_t tcb_bytes;         /* transmit command block byte count (in lower 14 bits */
    uint8_t tx_threshold;       /* transmit threshold */
    uint8_t tbd_count;          /* TBD number */
#if 0
    /* This constitutes two "TBD" entries: hdr and data */
    uint32_t tx_buf_addr0;  /* void *, header of frame to be transmitted.  */
    int32_t  tx_buf_size0;  /* Length of Tx hdr. */
    uint32_t tx_buf_addr1;  /* void *, data to be transmitted.  */
    int32_t  tx_buf_size1;  /* Length of Tx data. */
#endif
} eepro100_tx_t;

/* Receive frame descriptor. */
typedef struct {
    int16_t status;
    uint16_t command;
    uint32_t link;              /* struct RxFD * */
    uint32_t rx_buf_addr;       /* void * */
    uint16_t count;
    uint16_t size;
    /* Ethernet frame data follows. */
} eepro100_rx_t;

#define E100_NO_RBD             0xffffffffU

typedef enum {
    COMMAND_EL = BIT(15),
    COMMAND_S = BIT(14),
    COMMAND_I = BIT(13),
    COMMAND_NC = BIT(4),        /* TxCB */
    COMMAND_H = BIT(4),         /* RFD */
    COMMAND_SF = BIT(3),
    COMMAND_CMD = BITS(2, 0),
} scb_command_bit;

typedef enum {
    STATUS_C = BIT(15),
    STATUS_OK = BIT(13),
} scb_status_bit;

typedef struct {
    uint32_t tx_good_frames, tx_max_collisions, tx_late_collisions,
             tx_underruns, tx_lost_crs, tx_deferred, tx_single_collisions,
             tx_multiple_collisions, tx_total_collisions;
    uint32_t rx_good_frames, rx_crc_errors, rx_alignment_errors,
             rx_resource_errors, rx_overrun_errors, rx_cdt_errors,
             rx_short_frame_errors;
    uint32_t fc_xmt_pause, fc_rcv_pause, fc_rcv_unsupported;
    uint16_t xmt_tco_frames, rcv_tco_frames;
    /* TODO: i82559 has six reserved statistics but a total of 24 dwords. */
    uint32_t reserved[4];
} eepro100_stats_t;

typedef enum {
    cu_idle = 0,
    cu_suspended = 1,
    cu_active = 2,
    cu_lpq_active = 2,
    cu_hqp_active = 3
} cu_state_t;

typedef enum {
    cu_queue_idle = 0,
    cu_queue_suspended = 1,
    cu_queue_active = 2,
} cu_queue_state_t;

typedef enum {
    cu_queue_lp = 0,
    cu_queue_hp = 1,
} cu_queue_t;

typedef struct {
    uint32_t next_offset;
    uint32_t last_offset;
    uint8_t state;
    bool last_valid;
} E100CUContext;

typedef enum {
    ru_idle = 0,
    ru_suspended = 1,
    ru_no_resources = 2,
    ru_ready = 4
} ru_state_t;

/*
 * RUS bit 3: the free RBD list is used up.  It goes with suspended, no
 * resources and ready (RUS 9, 10 and 12; FreeBSD if_fxpreg.h
 * FXP_SCB_RUS_*_NORBDS; the 82596CA data sheet's SCB status Ah and Ch).
 */
#define RUS_NO_RBDS             BIT(5)

typedef enum {
    fc_run = 0,
    fc_pause = 1,               /* no transmission */
    fc_pause_low = 2,           /* no transmission from the LPQ */
} e100_fc_t;

typedef struct {
    PCIDevice dev;
    /* Hash register (multicast mask array, multiple individual addresses). */
    uint8_t mult[8];
    MemoryRegion mmio_bar;
    MemoryRegion io_bar;
    MemoryRegion flash_bar;
    NICState *nic;
    QEMUBH *cu_bh;
    VMChangeStateEntry *cu_vmstate;
    NICConf conf;
    uint8_t scb_stat;           /* SCB stat/ack byte */
    uint8_t int_stat;           /* PCI interrupt status */
    /* region must not be saved by nic_save. */
    uint16_t mdimem[32];
    eeprom_t *eeprom;
    uint32_t device;            /* device variant */
    /* CU base plus a queue's next offset addresses its next command block. */
    uint32_t cu_base;           /* CU base address */
    E100CUContext cu_lp;
    E100CUContext cu_hp;
    /* (ru_base + ru_offset) address the RFD in the Receive Frame Area. */
    uint32_t ru_base;           /* RU base address */
    uint32_t ru_offset;         /* RU address offset */
    /*
     * The next free RBD of a flexible RFA, as an offset in the RU base
     * (the RBD chain of SCB RU command 011b, manual Table 14), or
     * E100_NO_RBD.  Only the first RFD after RU Start carries an RBD
     * pointer.
     */
    uint32_t rbd_offset;
    /*
     * The RBD with EL that the RU used last, or E100_NO_RBD.  RBD Resume
     * goes on at its link.
     */
    uint32_t rbd_last;
    /* The header size of header RFDs, 0 before Load HDS. */
    uint16_t hds;
    /*
     * The frames that came while the RU was suspended or had no resources
     * (manual 6.4.3.4).
     */
    uint8_t rx_fifo[E100_RX_FIFO_SIZE + E100_RX_FIFO_HEADER];
    uint32_t rx_fifo_len;
    bool rx_fifo_overrun;       /* the last frame in it is cut off */
    /* A delayed CNA interrupt (manual 6.4.2.5.4). */
    QEMUTimer cna_timer;
    /* Flow control (manual 6.6). */
    uint8_t fc_tx_state;        /* e100_fc_t, until fc_tx_timer */
    bool fc_full;               /* a pause frame was sent */
    bool fc_xoff;
    QEMUTimer fc_tx_timer;
    QEMUTimer fc_rx_timer;      /* the end of the pause we asked for */
    uint8_t pmdr;               /* without PME Status */
    /* The individual address register; conf.macaddr is the EEPROM's address. */
    uint8_t individual_address[ETH_ALEN];
    uint32_t statsaddr;         /* pointer to eepro100_stats_t */

    /* Temporary status information (no need to save these values),
     * used while processing CU commands. */
    eepro100_tx_t tx;           /* transmit buffer descriptor */
    uint32_t cb_address;        /* CU base plus active queue offset */
    bool cu_held;               /* the CU waits for fc_tx_timer */

    /* Statistical counters. Also used for wake-up packet (i82559). */
    eepro100_stats_t statistics;

    /* Data in mem is always in the byte order of the controller (le).
     * It must be dword aligned to allow direct access to 32 bit values. */
    uint8_t mem[PCI_MEM_SIZE] __attribute__((aligned(8)));

    /* Configuration bytes: 22, and 32 on the 82550 and 82551. */
    uint8_t configuration[32];

    /* vmstate for each particular nic */
    VMStateDescription *vmstate;

    /* Derived state and device properties (not migrated directly). */
    uint16_t stats_size;
    bool has_extended_tcb_support;
    uint8_t pci_revision_override;
    uint16_t pci_subsystem_vendor_override;
    uint16_t pci_subsystem_override;
    uint16_t eeprom_compatibility;
    uint16_t eeprom_words;
    uint32_t eeprom_image_len;
    uint32_t *eeprom_image;
} EEPRO100State;

/* Word indices in EEPROM. */
typedef enum {
    EEPROM_COMPATIBILITY       = 0x03,
    EEPROM_CONTROLLER         = 0x05,
    EEPROM_PHY_ID             = 0x06,
    EEPROM_82559_ID           = 0x0a,
    EEPROM_SUBSYSTEM_ID       = 0x0b,
    EEPROM_SUBSYSTEM_VENDOR_ID = 0x0c,
    EEPROM_CONFIG_ASF = 0x0d,
    EEPROM_DEVICE_ID  = 0x23,
    EEPROM_SMBUS_ADDR = 0x90,
} EEPROMOffset;

/* Bit values for EEPROM ID word. */
typedef enum {
    EEPROM_ID_MDM = BIT(0),     /* Modem */
    EEPROM_ID_STB = BIT(1),     /* Standby Enable */
    EEPROM_ID_WMR = BIT(2),     /* ??? */
    EEPROM_ID_WOL = BIT(5),     /* Wake on LAN */
    EEPROM_ID_DPD = BIT(6),     /* Deep Power Down */
    EEPROM_ID_PM = BIT(7),      /* Power management, always set on 82559 */
    /* BITS(10, 8) device revision */
    EEPROM_ID_BD = BIT(11),     /* boot disable */
    EEPROM_ID_ID = BIT(13),     /* id bit */
    /* BITS(15, 14) signature */
    EEPROM_ID_VALID = BIT(14),  /* signature for valid eeprom */
} eeprom_id_bit;

/* Default values for MDI (PHY) registers */
static const uint16_t eepro100_mdi_default[] = {
    /* MDI Registers 0 - 6, 7 */
    0x3000, 0x780d, 0x02a8, 0x0154, 0x05e1, 0x0000, 0x0000, 0x0000,
    /* MDI Registers 8 - 15 */
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    /* MDI Registers 16 - 31 */
    0x0000, 0x0000, 0x0001, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
};

#define E100_MII_BMSR                    1U
#define E100_MII_BMSR_LINK_STATUS        0x0004U
#define E100_MII_BMSR_AUTONEG_COMPLETE   0x0020U
#define E100_MII_PHY_STATUS              16U
#define E100_MII_PHY_STATUS_100_FD       0x0003U

/* Readonly mask for MDI (PHY) registers */
static const uint16_t eepro100_mdi_mask[] = {
    0x0000, 0xffff, 0xffff, 0xffff, 0xc01f, 0xffff, 0xffff, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0fff, 0x0000, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
    0xffff, 0xffff, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
};

static E100PCIDeviceInfo *eepro100_get_class(EEPRO100State *s);

static bool e100_is_82557(const EEPRO100State *s)
{
    return s->device == i82557A || s->device == i82557B ||
           s->device == i82557C;
}

static bool e100_is_82559_up(const EEPRO100State *s)
{
    return !e100_is_82557(s) && s->device != i82558A && s->device != i82558B;
}

/* The PMDR bits that the 82559 and later have (82559 data sheet Table 16). */
#define PMDR_LINK_CHANGE        BIT(7)
#define PMDR_MAGIC_PACKET       BIT(6)
#define PMDR_PME_STATUS         BIT(0)

/*
 * A wake-up event sets PME Status whatever PME Enable says (82559 data sheet
 * 9.1.11).
 */
static void e100_wake_event(EEPRO100State *s, uint8_t pmdr, bool pme)
{
    if (e100_is_82559_up(s)) {
        s->pmdr |= pmdr;
    }
    if (pme && (s->dev.cap_present & QEMU_PCI_CAP_PM)) {
        pci_word_test_and_set_mask(s->dev.config + s->dev.pm_cap +
                                   PCI_PM_CTRL, PCI_PM_CTRL_PME_STATUS);
    }
}

static void eepro100_update_link_status(EEPRO100State *s, bool link_down)
{
    /*
     * The 82555's register 16 bits 1:0 are the auto-negotiation result
     * (manual 7.3.1), 0 without a link (rx2600 capture 2026-10-04, DEV-1).
     */
    if (link_down) {
        s->mdimem[E100_MII_BMSR] &=
            ~(E100_MII_BMSR_LINK_STATUS |
              E100_MII_BMSR_AUTONEG_COMPLETE);
        s->mdimem[E100_MII_PHY_STATUS] &= ~E100_MII_PHY_STATUS_100_FD;
    } else {
        s->mdimem[E100_MII_BMSR] |=
            E100_MII_BMSR_LINK_STATUS |
            E100_MII_BMSR_AUTONEG_COMPLETE;
        s->mdimem[E100_MII_PHY_STATUS] |= E100_MII_PHY_STATUS_100_FD;
    }
}

/* Read a 16 bit control/status (CSR) register. */
static uint16_t e100_read_reg2(EEPRO100State *s, E100RegisterOffset addr)
{
    assert(!((uintptr_t)&s->mem[addr] & 1));
    return lduw_le_p(&s->mem[addr]);
}

/* Read a 32 bit control/status (CSR) register. */
static uint32_t e100_read_reg4(EEPRO100State *s, E100RegisterOffset addr)
{
    assert(!((uintptr_t)&s->mem[addr] & 3));
    return ldl_le_p(&s->mem[addr]);
}

/* Write a 16 bit control/status (CSR) register. */
static void e100_write_reg2(EEPRO100State *s, E100RegisterOffset addr,
                            uint16_t val)
{
    assert(!((uintptr_t)&s->mem[addr] & 1));
    stw_le_p(&s->mem[addr], val);
}

/* Read a 32 bit control/status (CSR) register. */
static void e100_write_reg4(EEPRO100State *s, E100RegisterOffset addr,
                            uint32_t val)
{
    assert(!((uintptr_t)&s->mem[addr] & 3));
    stl_le_p(&s->mem[addr], val);
}

#if defined(DEBUG_EEPRO100)
static const char *nic_dump(const uint8_t * buf, unsigned size)
{
    static char dump[3 * 16 + 1];
    char *p = &dump[0];
    if (size > 16) {
        size = 16;
    }
    while (size-- > 0) {
        p += sprintf(p, " %02x", *buf++);
    }
    return dump;
}
#endif                          /* DEBUG_EEPRO100 */

enum scb_stat_ack {
    stat_ack_not_ours = 0x00,
    stat_ack_sw_gen = 0x04,
    stat_ack_rnr = 0x10,
    stat_ack_cu_idle = 0x20,
    stat_ack_frame_rx = 0x40,
    stat_ack_cu_cmd_done = 0x80,
    stat_ack_not_present = 0xFF,
    stat_ack_rx = (stat_ack_sw_gen | stat_ack_rnr | stat_ack_frame_rx),
    stat_ack_tx = (stat_ack_cu_idle | stat_ack_cu_cmd_done),
};

static void disable_interrupt(EEPRO100State * s)
{
    if (s->int_stat) {
        TRACE(INT, logout("interrupt disabled\n"));
        pci_irq_deassert(&s->dev);
        s->int_stat = 0;
    }
}

static void enable_interrupt(EEPRO100State * s)
{
    if (!s->int_stat) {
        TRACE(INT, logout("interrupt enabled\n"));
        pci_irq_assert(&s->dev);
        s->int_stat = 1;
    }
}

static void eepro100_interrupt(EEPRO100State *s, uint8_t status);

static void eepro100_acknowledge(EEPRO100State * s)
{
    s->scb_stat &= ~s->mem[SCBAck];
    s->mem[SCBAck] = s->scb_stat;
    /* Events that remain hold INTA# only when they are not masked. */
    eepro100_interrupt(s, 0);
}

static void eepro100_interrupt(EEPRO100State * s, uint8_t status)
{
    uint8_t intmask = s->mem[SCBIntmask];

    s->mem[SCBAck] |= status;
    status = s->scb_stat = s->mem[SCBAck];
    if (!e100_is_82557(s)) {
        /*
         * CX, FR, CNA and RNR in bits 7:4, ER in bit 3 and FCP in bit 2; MDI
         * and SWI have only the M bit (manual Table 14).
         */
        status &= ~((intmask & 0xf0) | ((intmask >> 2) & 0x03));
    }
    if (status && !(intmask & 0x01)) {
        enable_interrupt(s);
    } else if (s->int_stat) {
        disable_interrupt(s);
    }
}

static void eepro100_cx_interrupt(EEPRO100State * s)
{
    /* CU completed action command. */
    /* Transmit not ok (82557 only, not in emulation). */
    eepro100_interrupt(s, 0x80);
}

/*
 * The CU left the active state.  Configure byte 6 bit 3 selects the CI
 * interrupt, which comes only for the idle state (manual 6.4.2.3).  The delay
 * is the TxCB's CID field, in units of 8 us (manual 6.4.2.5.4).
 */
static void eepro100_cna_interrupt(EEPRO100State *s, cu_queue_state_t state,
                                   unsigned int cid)
{
    if (state != cu_queue_idle && (s->configuration[6] & BIT(3))) {
        return;
    }
    if (cid && !e100_is_82557(s)) {
        timer_mod(&s->cna_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                  cid * 8 * SCALE_US);
    } else {
        eepro100_interrupt(s, 0x20);
    }
}

static void e100_cna_timer_cb(void *opaque)
{
    eepro100_interrupt(opaque, 0x20);
}

static void eepro100_fr_interrupt(EEPRO100State * s)
{
    uint8_t status = 0x40;

    /* The end of a reception also ends the delay of CNA. */
    if (timer_pending(&s->cna_timer)) {
        timer_del(&s->cna_timer);
        status |= 0x20;
    }
    eepro100_interrupt(s, status);
}

static void eepro100_rnr_interrupt(EEPRO100State * s)
{
    /* RU is not ready. */
    eepro100_interrupt(s, 0x10);
}

static void eepro100_mdi_interrupt(EEPRO100State * s)
{
    /* MDI completed read or write cycle. */
    eepro100_interrupt(s, 0x08);
}

static void eepro100_swi_interrupt(EEPRO100State * s)
{
    /* Software has requested an interrupt. */
    eepro100_interrupt(s, 0x04);
}

static void eepro100_update_stats_size(EEPRO100State *s)
{
    E100PCIDeviceInfo *info = eepro100_get_class(s);

    if (info->stats_size == 0) {
        /* The i82557 has only the original statistical counters. */
        s->stats_size = 64;
    } else if (info->stats_size == 80) {
        if ((s->configuration[6] & (BIT(2) | BIT(5))) ==
            (BIT(2) | BIT(5))) {
            /* TCO statistical counters. */
            s->stats_size = 80;
        } else if (s->configuration[6] & BIT(5)) {
            /* No extended statistical counters, i82557 compatible. */
            s->stats_size = 64;
        } else {
            /* i82558 compatible. */
            s->stats_size = 76;
        }
    } else if (s->configuration[6] & BIT(5)) {
        /* No extended statistical counters. */
        s->stats_size = 64;
    } else {
        s->stats_size = info->stats_size;
    }

    assert(s->stats_size > 0 &&
           s->stats_size <= sizeof(s->statistics));
}

static void eepro100_default_configuration(EEPRO100State *s)
{
    /* The defaults of the configure command (manual 6.4.2.3). */
    static const uint8_t defaults[22] = {
        [0] = 0x16, [1] = 0x08, [6] = 0x32, [8] = 0x01, [10] = 0x2e,
        [12] = 0x60, [14] = 0xf2, [15] = 0xc8, [17] = 0x40, [18] = 0xf2,
        [19] = 0x80, [20] = 0x3f, [21] = 0x05,
    };

    memset(s->configuration, 0, sizeof(s->configuration));
    memcpy(s->configuration, defaults, sizeof(defaults));
    eepro100_update_stats_size(s);
}

/*
 * The Data register and Data Scale follow Data Select (manual Table 6, the
 * 82559's values): consumed and dissipated power in D0-D3, then the common
 * function, all in 0.01 W, and nothing for selects 9 to 15.  The 82550 has
 * the same table with 0.75 W in D0 and 0.40 W in D1-D3 (rx2600 capture
 * 2026-10-04, B5).
 */
static void e100_pm_update_data(EEPRO100State *s)
{
    static const uint8_t i82550_data[9] = { 75, 40, 40, 40, 75, 40, 40, 40, 0 };
    static const uint8_t i82559_data[9] = { 58, 40, 40, 40, 58, 40, 40, 40, 0 };
    uint8_t *pm = s->dev.config + s->dev.pm_cap;
    uint16_t ctrl = pci_get_word(pm + PCI_PM_CTRL);
    unsigned int sel = (ctrl & PCI_PM_CTRL_DATA_SEL_MASK) >> 9;
    uint8_t data = 0, scale = 0;

    switch (s->device) {
    case i82550:
        if (sel < ARRAY_SIZE(i82550_data)) {
            data = i82550_data[sel];
            scale = 2;
        }
        break;
    case i82559A:
    case i82559B:
    case i82559C:
    case i82559ER:
        if (sel < ARRAY_SIZE(i82559_data)) {
            data = i82559_data[sel];
            scale = 2;
        }
        break;
    default:
        break;
    }
    ctrl = (ctrl & ~PCI_PM_CTRL_DATA_SCALE_MASK) | (scale << 13);
    pci_set_word(pm + PCI_PM_CTRL, ctrl);
    pm[PCI_PM_DATA_REGISTER] = data;
}

static unsigned int e100_power_state(const EEPRO100State *s)
{
    if (!(s->dev.cap_present & QEMU_PCI_CAP_PM)) {
        return 0;
    }
    return pci_get_word(s->dev.config + s->dev.pm_cap + PCI_PM_CTRL) &
           PCI_PM_CTRL_STATE_MASK;
}

static void nic_reset(void *opaque);

static void e100_write_config(PCIDevice *pci_dev, uint32_t addr, uint32_t val,
                              int len)
{
    EEPRO100State *s = DO_UPCAST(EEPRO100State, dev, pci_dev);
    unsigned int old_state = e100_power_state(s);
    uint8_t cls;
    int i;

    pci_default_write_config(pci_dev, addr, val, len);
    if (old_state == 3 && e100_power_state(s) == 0) {
        /*
         * A software reset and a reset of the configuration registers; the
         * PHY and the power management events keep their state (82559 data
         * sheet 4.1.1).
         */
        pci_default_write_config(pci_dev, PCI_COMMAND, 0, 2);
        for (i = PCI_BASE_ADDRESS_0; i <= PCI_BASE_ADDRESS_2; i += 4) {
            pci_default_write_config(pci_dev, i, 0, 4);
        }
        pci_default_write_config(pci_dev, PCI_ROM_ADDRESS, 0, 4);
        pci_default_write_config(pci_dev, PCI_INTERRUPT_LINE, 0, 1);
        pci_set_byte(pci_dev->config + PCI_CACHE_LINE_SIZE, 0);
        pci_set_byte(pci_dev->config + PCI_LATENCY_TIMER, 0x20);
        nic_reset(s);
    }

    /* Only 8 and 16 dwords stick (manual 4.1.7). */
    cls = pci_dev->config[PCI_CACHE_LINE_SIZE];
    if (range_covers_byte(addr, len, PCI_CACHE_LINE_SIZE) &&
        cls != 8 && cls != 16) {
        pci_dev->config[PCI_CACHE_LINE_SIZE] = 0;
    }
    if ((pci_dev->cap_present & QEMU_PCI_CAP_PM) &&
        ranges_overlap(addr, len, pci_dev->pm_cap + PCI_PM_CTRL, 2)) {
        e100_pm_update_data(s);
    }
}

/* PCI RST# also returns Data Select and the latency timer. */
static void e100_pci_config_reset(EEPRO100State *s)
{
    pci_set_byte(s->dev.config + PCI_LATENCY_TIMER, 0x20);
    if (s->dev.cap_present & QEMU_PCI_CAP_PM) {
        pci_word_test_and_clear_mask(s->dev.config + s->dev.pm_cap +
                                     PCI_PM_CTRL, PCI_PM_CTRL_DATA_SEL_MASK);
        e100_pm_update_data(s);
    }
}

static void e100_pci_reset(EEPRO100State *s, Error **errp)
{
    E100PCIDeviceInfo *info = eepro100_get_class(s);
    uint32_t device = s->device;
    uint8_t *pci_conf = s->dev.config;

    TRACE(OTHER, logout("%p\n", s));

    /* PCI Status */
    pci_set_word(pci_conf + PCI_STATUS, PCI_STATUS_DEVSEL_MEDIUM |
                                        PCI_STATUS_FAST_BACK);
    /* PCI Latency Timer */
    pci_set_byte(pci_conf + PCI_LATENCY_TIMER, 0x20);   /* latency timer = 32 clocks */
    /* Set by the bus arbiter (manual 4.1.8). */
    pci_set_byte(s->dev.wmask + PCI_LATENCY_TIMER, 0xff);
    /* The command bits of a PCI 2.2 device (manual 4.1.3). */
    pci_set_word(s->dev.wmask + PCI_COMMAND,
                 PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER |
                 PCI_COMMAND_INVALIDATE | PCI_COMMAND_PARITY |
                 PCI_COMMAND_SERR);
    /* The 82557 has no MWI and reads 0 (manual 4.1.7). */
    if (device == i82557A || device == i82557B || device == i82557C) {
        pci_set_byte(s->dev.wmask + PCI_CACHE_LINE_SIZE, 0);
        pci_word_test_and_clear_mask(s->dev.wmask + PCI_COMMAND,
                                     PCI_COMMAND_INVALIDATE);
    }
    /* Capability Pointer is set by PCI framework. */
    /* Interrupt Line */
    /* Interrupt Pin */
    pci_set_byte(pci_conf + PCI_INTERRUPT_PIN, 1);      /* interrupt pin A */
    /* Minimum Grant */
    pci_set_byte(pci_conf + PCI_MIN_GNT, 0x08);
    /* Maximum Latency */
    pci_set_byte(pci_conf + PCI_MAX_LAT, info->max_lat ? info->max_lat : 0x18);
    /* Nothing but the PM registers lives past the header (manual Figure 3). */
    memset(s->dev.wmask + PCI_CONFIG_HEADER_SIZE, 0,
           PCI_CONFIG_SPACE_SIZE - PCI_CONFIG_HEADER_SIZE);

    s->has_extended_tcb_support = info->has_extended_tcb_support;

    switch (device) {
    case i82550:
    case i82551:
    case i82557A:
    case i82557B:
    case i82557C:
    case i82558A:
    case i82558B:
    case i82559A:
    case i82559B:
    case i82559ER:
    case i82562:
    case i82801:
    case i82559C:
        break;
    default:
        logout("Device %X is undefined!\n", device);
    }

    eepro100_default_configuration(s);

    if (info->power_management) {
        /* Power Management Capabilities */
        int cfg_offset = 0xdc;
        int r = pci_pm_init(&s->dev, cfg_offset, errp);
        if (r < 0) {
            return;
        }

        pci_set_word(pci_conf + cfg_offset + PCI_PM_PMC,
                     info->pmc ? info->pmc : 0x7e21);
        /* PMCSR (manual Table 5); Data Select from the 82559 on. */
        pci_set_word(s->dev.wmask + cfg_offset + PCI_PM_CTRL,
                     PCI_PM_CTRL_STATE_MASK | PCI_PM_CTRL_PME_ENABLE |
                     (e100_is_82559_up(s) ? PCI_PM_CTRL_DATA_SEL_MASK : 0));
        pci_set_word(s->dev.w1cmask + cfg_offset + PCI_PM_CTRL,
                     PCI_PM_CTRL_PME_STATUS);
        e100_pm_update_data(s);
    }

#if EEPROM_SIZE > 0
    if (device == i82557C || device == i82558B || device == i82559C) {
        /*
        TODO: get vendor id from EEPROM for i82557C or later.
        TODO: get device id from EEPROM for i82557C or later.
        TODO: status bit 4 can be disabled by EEPROM for i82558, i82559.
        TODO: header type is determined by EEPROM for i82559.
        TODO: get subsystem id from EEPROM for i82557C or later.
        TODO: get subsystem vendor id from EEPROM for i82557C or later.
        TODO: exp. rom baddr depends on a bit in EEPROM for i82558 or later.
        TODO: capability pointer depends on EEPROM for i82558.
        */
        logout("Get device id and revision from EEPROM!!!\n");
    }
#endif /* EEPROM_SIZE > 0 */
}

static void eepro100_cu_reset_contexts(EEPRO100State *s)
{
    memset(&s->cu_lp, 0, sizeof(s->cu_lp));
    memset(&s->cu_hp, 0, sizeof(s->cu_hp));
}

static void e100_eeprom_init(EEPRO100State *s)
{
    uint16_t *eeprom_contents = eeprom93xx_data(s->eeprom);
    uint16_t sum = 0;
    size_t i;

    /* The serial EEPROM stores the MAC as little-endian words. */
    for (i = 0; i < 3; i++) {
        eeprom_contents[i] = s->conf.macaddr.a[2 * i] |
                             s->conf.macaddr.a[2 * i + 1] << 8;
    }
    if (s->eeprom_image_len) {
        /*
         * A board's own EEPROM image: the words it programs, given as
         * index << 16 | value, and erased words elsewhere.
         */
        for (i = 3; i < s->eeprom_words - 1; i++) {
            eeprom_contents[i] = 0xffff;
        }
        for (i = 0; i < s->eeprom_image_len; i++) {
            unsigned int word = s->eeprom_image[i] >> 16;

            if (word >= 3 && word < s->eeprom_words - 1U) {
                eeprom_contents[word] = s->eeprom_image[i];
            }
        }
    } else if (s->device == i82550 || s->device == i82551 ||
               s->device == i82559A || s->device == i82559B ||
               s->device == i82559C || s->device == i82559ER) {
        /* The 82550/82551 use the 82559-compatible EEPROM map. */
        eeprom_contents[EEPROM_COMPATIBILITY] = s->eeprom_compatibility;
        eeprom_contents[EEPROM_CONTROLLER] = 0x0201; /* 82559, RJ-45 */
        eeprom_contents[EEPROM_PHY_ID] = 0x4701;     /* internal PHY */
        eeprom_contents[EEPROM_82559_ID] =
            EEPROM_ID_VALID | EEPROM_ID_PM |
            ((!s->dev.romfile || !s->dev.romfile[0]) ? EEPROM_ID_BD : 0);
        eeprom_contents[EEPROM_SUBSYSTEM_ID] =
            pci_get_word(s->dev.config + PCI_SUBSYSTEM_ID);
        eeprom_contents[EEPROM_SUBSYSTEM_VENDOR_ID] =
            pci_get_word(s->dev.config + PCI_SUBSYSTEM_VENDOR_ID);
    } else {
        eeprom_contents[EEPROM_CONTROLLER] = EEPROM_ID_VALID;
        if (s->device == i82557B || s->device == i82557C) {
            eeprom_contents[EEPROM_CONTROLLER] = 0x0100;
        }
        eeprom_contents[EEPROM_PHY_ID] = 1;
    }
    for (i = 0; i < s->eeprom_words - 1; i++) {
        sum += eeprom_contents[i];
    }
    eeprom_contents[s->eeprom_words - 1] = 0xbaba - sum;
    TRACE(EEPROM, logout("checksum=0x%04x\n",
                         eeprom_contents[s->eeprom_words - 1]));
}

static void nic_selective_reset(EEPRO100State *s)
{
    if (s->cu_bh) {
        qemu_bh_cancel(s->cu_bh);
    }

    disable_interrupt(s);
    s->scb_stat = 0;
    memset(s->mem, 0, sizeof(s->mem));
    eepro100_cu_reset_contexts(s);
    s->rbd_offset = E100_NO_RBD;
    s->rbd_last = E100_NO_RBD;
    s->rx_fifo_len = 0;
    s->rx_fifo_overrun = false;
    s->fc_tx_state = fc_run;
    s->fc_full = false;
    s->fc_xoff = false;
    timer_del(&s->cna_timer);
    timer_del(&s->fc_tx_timer);
    timer_del(&s->fc_rx_timer);
    e100_write_reg4(s, SCBCtrlMDI, BIT(21));
}

static void nic_reset(void *opaque)
{
    EEPRO100State *s = opaque;
    TRACE(OTHER, logout("%p\n", s));
    eepro100_default_configuration(s);
    memset(&s->statistics, 0, sizeof(s->statistics));
    memset(&s->mult[0], 0, sizeof(s->mult));
    /* Broadcast until the first IA Setup (manual 6.4.2.2). */
    memset(s->individual_address, 0xff, sizeof(s->individual_address));
    nic_selective_reset(s);
    s->cu_base = 0;
    s->ru_base = 0;
    s->hds = 0;
}

/* Only ALTRST# and RST# reset the PHY (82559 data sheet 4.1.1). */
static void e100_phy_reset(EEPRO100State *s)
{
    assert(sizeof(s->mdimem) == sizeof(eepro100_mdi_default));
    memcpy(&s->mdimem[0], &eepro100_mdi_default[0], sizeof(s->mdimem));
    eepro100_update_link_status(s, qemu_get_queue(s->nic)->link_down);
}

static void eepro100_reset_hold(Object *obj, ResetType type)
{
    EEPRO100State *s = DO_UPCAST(EEPRO100State, dev, PCI_DEVICE(obj));

    e100_pci_config_reset(s);
    nic_reset(s);
    e100_phy_reset(s);
    /* RST# keeps the wake-up events on auxiliary power (PME# in D3cold). */
    if ((s->dev.cap_present & QEMU_PCI_CAP_PM) &&
        !(pci_get_word(s->dev.config + s->dev.pm_cap + PCI_PM_PMC) &
          PCI_PM_CAP_PME_D3cold)) {
        s->pmdr = 0;
        pci_word_test_and_clear_mask(s->dev.config + s->dev.pm_cap +
                                     PCI_PM_CTRL, PCI_PM_CTRL_PME_STATUS);
    }
}

#if defined(DEBUG_EEPRO100)
static const char * const e100_reg[PCI_IO_MAX_SIZE / 4] = {
    "Command/Status",
    "General Pointer",
    "Port",
    "EEPROM/Flash Control",
    "MDI Control",
    "Receive DMA Byte Count",
    "Flow Control",
    "General Status/Control"
};

static char *regname(uint32_t addr)
{
    static char buf[32];
    if (addr < PCI_IO_MAX_SIZE) {
        const char *r = e100_reg[addr / 4];
        if (r != 0) {
            snprintf(buf, sizeof(buf), "%s+%u", r, addr % 4);
        } else {
            snprintf(buf, sizeof(buf), "0x%02x", addr);
        }
    } else {
        snprintf(buf, sizeof(buf), "??? 0x%08x", addr);
    }
    return buf;
}
#endif                          /* DEBUG_EEPRO100 */

/*****************************************************************************
 *
 * Command emulation.
 *
 ****************************************************************************/

#if 0
static uint16_t eepro100_read_command(EEPRO100State * s)
{
    uint16_t val = 0xffff;
    TRACE(OTHER, logout("val=0x%04x\n", val));
    return val;
}
#endif

/* Commands that can be put in a command list entry. */
enum commands {
    CmdNOp = 0,
    CmdIASetup = 1,
    CmdConfigure = 2,
    CmdMulticastList = 3,
    CmdTx = 4,
    CmdTDR = 5,                 /* load microcode */
    CmdDump = 6,
    CmdDiagnose = 7,
    CmdIPCB = 9,                /* 82550/82551 (manual B.1) */

    /* And some extra flags: */
    CmdSuspend = 0x4000,        /* Suspend after completion. */
    CmdIntr = 0x2000,           /* Interrupt after completion. */
    CmdTxFlex = 0x0008,         /* Use "Flexible mode" for CmdTx command. */
};

static cu_state_t get_cu_state(EEPRO100State * s)
{
    return ((s->mem[SCBStatus] & BITS(7, 6)) >> 6);
}

static void set_cu_state(EEPRO100State * s, cu_state_t state)
{
    s->mem[SCBStatus] = (s->mem[SCBStatus] & ~BITS(7, 6)) + (state << 6);
}

static E100CUContext *eepro100_cu_context(EEPRO100State *s,
                                         cu_queue_t queue)
{
    return queue == cu_queue_lp ? &s->cu_lp : &s->cu_hp;
}

static E100CUContext *eepro100_cu_other_context(EEPRO100State *s,
                                               cu_queue_t queue)
{
    return queue == cu_queue_lp ? &s->cu_hp : &s->cu_lp;
}

static bool eepro100_cu_any_active(EEPRO100State *s)
{
    return s->cu_lp.state == cu_queue_active ||
           s->cu_hp.state == cu_queue_active;
}

static bool eepro100_cu_all_idle(EEPRO100State *s)
{
    return s->cu_lp.state == cu_queue_idle &&
           s->cu_hp.state == cu_queue_idle;
}

static void eepro100_cu_consume_legacy_alias(EEPRO100State *s,
                                             cu_queue_t queue)
{
    E100CUContext *context = eepro100_cu_context(s, queue);
    E100CUContext *other = eepro100_cu_other_context(s, queue);

    /* Legacy streams alias one saved offset to both queue contexts. */
    if (context->state == cu_queue_suspended &&
        other->state == cu_queue_suspended &&
        !context->last_valid && !other->last_valid &&
        context->next_offset == other->next_offset) {
        memset(other, 0, sizeof(*other));
    }
}

static void eepro100_cu_sync_status(EEPRO100State *s)
{
    bool lp_active = s->cu_lp.state == cu_queue_active;
    bool hp_active = s->cu_hp.state == cu_queue_active;

    assert(!(lp_active && hp_active));
    if (lp_active) {
        set_cu_state(s, cu_lpq_active);
    } else if (hp_active) {
        set_cu_state(s, cu_hqp_active);
    } else if (s->cu_lp.state == cu_queue_suspended ||
               s->cu_hp.state == cu_queue_suspended) {
        set_cu_state(s, cu_suspended);
    } else {
        set_cu_state(s, cu_idle);
    }
}

static ru_state_t get_ru_state(EEPRO100State * s)
{
    return ((s->mem[SCBStatus] & BITS(4, 2)) >> 2);
}

static void set_ru_state(EEPRO100State * s, ru_state_t state)
{
    s->mem[SCBStatus] = (s->mem[SCBStatus] & ~BITS(4, 2)) + (state << 2);
}

static void dump_statistics(EEPRO100State * s)
{
    const eepro100_stats_t *st = &s->statistics;
    /* In the order of manual Table 17; the TCO counters stay 0. */
    const uint32_t counters[] = {
        st->tx_good_frames, st->tx_max_collisions, st->tx_late_collisions,
        st->tx_underruns, st->tx_lost_crs, st->tx_deferred,
        st->tx_single_collisions, st->tx_multiple_collisions,
        st->tx_total_collisions, st->rx_good_frames, st->rx_crc_errors,
        st->rx_alignment_errors, st->rx_resource_errors,
        st->rx_overrun_errors, st->rx_cdt_errors, st->rx_short_frame_errors,
        st->fc_xmt_pause, st->fc_rcv_pause, st->fc_rcv_unsupported, 0,
    };
    uint32_t dump[ARRAY_SIZE(counters)];
    unsigned int i;

    assert(s->stats_size <= sizeof(dump));
    for (i = 0; i < ARRAY_SIZE(dump); i++) {
        dump[i] = cpu_to_le32(counters[i]);
    }
    pci_dma_write(&s->dev, s->statsaddr, dump, s->stats_size);
}

/*
 * The dump area of the Dump action command and the PORT Dump (manual Tables
 * 50 and 51).  The registers of the micromachine and of the FIFO extender
 * have no counterpart here and read 0.
 */
#define E100_DUMP_SIZE          596

static void e100_dump(EEPRO100State *s, uint8_t *d)
{
    const eepro100_stats_t *st = &s->statistics;
    /* Dwords 38 to 53. */
    const uint32_t counters[] = {
        st->rx_short_frame_errors, st->rx_cdt_errors, st->rx_overrun_errors,
        st->rx_resource_errors, st->rx_alignment_errors, st->rx_crc_errors,
        st->rx_good_frames, st->tx_total_collisions,
        st->tx_multiple_collisions, st->tx_single_collisions,
        st->tx_deferred, st->tx_lost_crs, st->tx_underruns,
        st->tx_late_collisions, st->tx_max_collisions, st->tx_good_frames,
    };
    unsigned int i;

    memset(d, 0, E100_DUMP_SIZE);
    memcpy(d + 24, s->configuration + 8, 14);
    memcpy(d + 39, s->individual_address, sizeof(s->individual_address));
    memcpy(d + 63, s->mult, sizeof(s->mult));
    d[74] = 0xfc;
    for (i = 0; i < ARRAY_SIZE(counters); i++) {
        stl_le_p(d + (38 + i) * 4, counters[i]);
    }
    memcpy(d + 66 * 4, s->mem + SCBPort, 4);
    memcpy(d + 67 * 4, s->mem + SCBPointer, 4);
    memcpy(d + 68 * 4, s->mem + SCBStatus, 4);
    memcpy(d + 69 * 4, s->mem + SCBStatus, 4);
}

static MemTxResult read_cb(EEPRO100State *s)
{
    MemTxResult result;

    result = pci_dma_read(&s->dev, s->cb_address, &s->tx, sizeof(s->tx));
    s->tx.status = le16_to_cpu(s->tx.status);
    s->tx.command = le16_to_cpu(s->tx.command);
    s->tx.link = le32_to_cpu(s->tx.link);
    s->tx.tbd_array_addr = le32_to_cpu(s->tx.tbd_array_addr);
    s->tx.tcb_bytes = le16_to_cpu(s->tx.tcb_bytes);

    return result;
}

static bool e100_is_82550(const EEPRO100State *s)
{
    return s->device == i82550 || s->device == i82551;
}

/*
 * A configure command sets its byte count's worth of bytes, at least 8
 * (manual 6.4.2.3); the bytes past the count keep their values.
 */
static void eepro100_configure(EEPRO100State *s)
{
    size_t max = e100_is_82550(s) ? 32 : 22;
    uint8_t count;

    pci_dma_read(&s->dev, s->cb_address + 8, &count, 1);
    count = MIN(MAX(count & 0x3f, 8), max);
    pci_dma_read(&s->dev, s->cb_address + 8, &s->configuration[0], count);
    eepro100_update_stats_size(s);
}

/* The 82550's IPv4 parser: Ethernet II or SNAP, after an optional VLAN tag. */
static bool e100_parse_ipv4(const uint8_t *f, size_t len, size_t *l3,
                            size_t *l4, uint8_t *proto)
{
    size_t off = 12;
    uint16_t type;
    size_t ihl;

    if (len < 14) {
        return false;
    }
    type = lduw_be_p(f + off);
    if (type == ETH_P_VLAN) {
        off += 4;
        if (len < off + 2) {
            return false;
        }
        type = lduw_be_p(f + off);
    }
    off += 2;
    if (type <= ETH_MTU) {
        /* An 802.3 length: SNAP with control field 03h (manual B.4.1.1). */
        if (len < off + 8 || f[off] != 0xaa || f[off + 1] != 0xaa ||
            f[off + 2] != 0x03) {
            return false;
        }
        type = lduw_be_p(f + off + 6);
        off += 8;
    }
    if (type != ETH_P_IP || len < off + 20 || (f[off] >> 4) != 4) {
        return false;
    }
    ihl = (f[off] & 0x0f) * 4;
    if (ihl < 20 || len < off + ihl) {
        return false;
    }
    *l3 = off;
    *l4 = off + ihl;
    *proto = f[off + 9];
    return true;
}

static size_t e100_l4_csum_offset(bool tcp)
{
    return tcp ? 16 : 6;
}

/*
 * The checksums the 82550 inserts (manual B.2): the IP header checksum, and
 * the TCP or UDP checksum over the segment the IP total length gives, with
 * the pseudo-header partial sum the driver left in the checksum field.
 */
static void e100_insert_csum(uint8_t *f, size_t len, size_t l3, size_t l4,
                             bool tcp, bool ip_csum, bool l4_csum)
{
    size_t ip_end;
    uint16_t sum;

    if (l3 + 20 > len || l4 + (tcp ? 20 : 8) > len) {
        return;
    }
    ip_end = MIN(len, l3 + lduw_be_p(f + l3 + 2));
    if (ip_csum && l3 + (f[l3] & 0x0f) * 4 <= len) {
        /* Over the header length the frame gives (manual B.2.3). */
        stw_be_p(f + l3 + 10, 0);
        stw_be_p(f + l3 + 10, net_raw_checksum(f + l3, (f[l3] & 0x0f) * 4));
    }
    if (l4_csum && ip_end > l4) {
        sum = net_raw_checksum(f + l4, ip_end - l4);
        if (!tcp && sum == 0) {
            sum = 0xffff;
        }
        stw_be_p(f + l4 + e100_l4_csum_offset(tcp), sum);
    }
}

static ssize_t e100_receive(EEPRO100State *s, const uint8_t *buf, size_t size);

/*
 * Frame based flow control of the 82558 and later (manual 6.3.8, 6.4.2.3 bytes
 * 16 to 20, and 6.6.2).
 */
#define E100_FC_TYPE            0x8808
#define E100_FC_OP_PAUSE        0x0001
#define CONFIG19_FC_TX_OFF      BIT(2)
#define CONFIG19_FC_RESTOP      BIT(3)
#define CONFIG19_FC_RESTART     BIT(4)
#define CONFIG19_FC_REJECT      BIT(5)

static const uint8_t e100_fc_macaddr[ETH_ALEN] = {
    0x01, 0x80, 0xc2, 0x00, 0x00, 0x01
};

static bool e100_loopback(const EEPRO100State *s);

static void e100_fc_send_pause(EEPRO100State *s, uint16_t time)
{
    uint8_t f[60] = { 0 };

    memcpy(f, e100_fc_macaddr, ETH_ALEN);
    memcpy(f + 6, s->individual_address, ETH_ALEN);
    stw_be_p(f + 12, E100_FC_TYPE);
    stw_be_p(f + 14, E100_FC_OP_PAUSE);
    stw_be_p(f + 16, time);
    s->statistics.fc_xmt_pause++;
    if (!e100_loopback(s)) {
        qemu_send_packet(qemu_get_queue(s->nic), f, sizeof(f));
    }
}

/* The device ignores the low 5 bits of FC Delay in its own count. */
static bool e100_fc_start_rx_timer(EEPRO100State *s)
{
    uint16_t slots = lduw_le_p(s->configuration + 16) & ~31;

    if (slots == 0 && !(s->configuration[19] & CONFIG19_FC_RESTOP)) {
        return false;
    }
    /*
     * With a delay below 32, ReStop sends pause frames "continuously" (manual
     * 6.6.2.3.2): here one each 32 slot times, for the host's sake.
     */
    timer_mod(&s->fc_rx_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
              (int64_t)MAX(slots, 32) * E100_SLOT_TIME_NS);
    return true;
}

/*
 * The receive FIFO got more or less full, or the driver wrote Xon or Xoff.  A
 * pause frame goes out when the FIFO passes the threshold; the congestion
 * lasts until the FIFO is empty.
 */
static void e100_fc_update(EEPRO100State *s)
{
    /* The free bytes of manual Table 30. */
    static const uint16_t threshold[8] = {
        512, 1024, 1280, 1536, 1792, 2048, 2304, 2560
    };
    uint8_t modes = s->configuration[19] &
                    (CONFIG19_FC_RESTOP | CONFIG19_FC_RESTART);

    if (s->fc_full) {
        if (s->rx_fifo_len || s->fc_xoff) {
            return;
        }
        s->fc_full = false;
        if ((modes & CONFIG19_FC_RESTART) && timer_pending(&s->fc_rx_timer)) {
            e100_fc_send_pause(s, 0);
        }
        timer_del(&s->fc_rx_timer);
    } else if (modes && !e100_is_82557(s) &&
               (s->fc_xoff || s->rx_fifo_len + threshold[s->mem[SCBFlow + 1] &
                                                         7] >
                              E100_RX_FIFO_SIZE)) {
        s->fc_full = true;
        e100_fc_start_rx_timer(s);
        e100_fc_send_pause(s, lduw_le_p(s->configuration + 16));
    }
}

/* The pause that the device asked for ends, and it is still congested. */
static void e100_fc_rx_timer_cb(void *opaque)
{
    EEPRO100State *s = opaque;

    if (s->configuration[19] & CONFIG19_FC_RESTOP) {
        e100_fc_start_rx_timer(s);
        e100_fc_send_pause(s, lduw_le_p(s->configuration + 16));
    } else {
        /* ReStart alone looks at the FIFO again. */
        s->fc_full = false;
        e100_fc_update(s);
    }
}

static void e100_fc_tx_timer_cb(void *opaque)
{
    EEPRO100State *s = opaque;

    s->fc_tx_state = fc_run;
    qemu_bh_schedule(s->cu_bh);
}

static bool e100_fc_holds(const EEPRO100State *s, cu_queue_t queue)
{
    return s->fc_tx_state == fc_pause ||
           (s->fc_tx_state == fc_pause_low && queue == cu_queue_lp);
}

/*
 * A MAC control frame to the device or to the address of flow control frames.
 * The priority field, against the threshold in byte 18 bits 6:4, makes a pause
 * frame one for the low priority queue only (manual 6.6.3).  The newest frame
 * replaces the one before.
 */
static bool e100_fc_receive(EEPRO100State *s, const uint8_t *buf, size_t size)
{
    uint8_t threshold = (s->configuration[18] >> 4) & 7;
    uint8_t priority;
    uint16_t time;
    bool low;

    if (e100_is_82557(s) || e100_power_state(s) != 0 || size < 32 ||
        lduw_be_p(buf + 12) != E100_FC_TYPE ||
        (memcmp(buf, e100_fc_macaddr, ETH_ALEN) != 0 &&
         memcmp(buf, s->individual_address, ETH_ALEN) != 0)) {
        return false;
    }
    if (lduw_be_p(buf + 14) != E100_FC_OP_PAUSE) {
        s->statistics.fc_rcv_unsupported++;
        return true;
    }
    /* Bytes 19 and 31 of the manual, which counts from 1. */
    priority = buf[s->configuration[20] & BIT(5) ? 30 : 18] & 7;
    low = priority > threshold;
    if (low) {
        s->statistics.fc_rcv_unsupported++;
    } else {
        s->statistics.fc_rcv_pause++;
    }
    if (s->configuration[19] & CONFIG19_FC_TX_OFF) {
        return true;
    }
    time = lduw_be_p(buf + 16);
    if (time) {
        s->fc_tx_state = low ? fc_pause_low : fc_pause;
        timer_mod(&s->fc_tx_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                  (int64_t)time * E100_SLOT_TIME_NS);
    } else {
        s->fc_tx_state = fc_run;
        timer_del(&s->fc_tx_timer);
    }
    /* What the last frame held back may go now. */
    qemu_bh_schedule(s->cu_bh);
    eepro100_interrupt(s, 0x01);
    return true;
}

/* The internal and external loopback, and the PHY's own (reg 0 bit 14). */
static bool e100_loopback(const EEPRO100State *s)
{
    return (s->configuration[10] & 0xc0) || (s->mdimem[0] & BIT(14));
}

static void e100_transmit(EEPRO100State *s, uint8_t *f, size_t len)
{
    /* NSAI, configure byte 10 bit 3: 0 takes the source address from the IA. */
    if (!(s->configuration[10] & BIT(3)) && len >= 12) {
        memcpy(f + 6, s->individual_address, sizeof(s->individual_address));
    }
    if (e100_loopback(s)) {
        e100_receive(s, f, len);
    } else {
        qemu_send_packet(qemu_get_queue(s->nic), f, len);
    }
    s->statistics.tx_good_frames++;
}

static void e100_send(EEPRO100State *s, uint8_t *f, size_t len, bool vlan,
                      uint16_t tci)
{
    if (vlan && len >= 12) {
        g_autofree uint8_t *tagged = g_malloc(len + 4);

        memcpy(tagged, f, 12);
        stw_be_p(tagged + 12, ETH_P_VLAN);
        stw_be_p(tagged + 14, tci);
        memcpy(tagged + 16, f + 12, len - 12);
        e100_transmit(s, tagged, len + 4);
    } else {
        e100_transmit(s, f, len);
    }
}

static uint16_t e100_ones_add(uint16_t a, uint16_t b)
{
    uint32_t sum = a + b;

    return (sum & 0xffff) + (sum >> 16);
}

/* IP activation word at IPCB offset 12h (manual Tables 70 and 71). */
#define IPCB_IP_CSUM        BIT(4)
#define IPCB_L4_CSUM        BIT(5)
#define IPCB_TCP            BIT(6)
#define IPCB_LARGE_SEND     BIT(7)
#define IPCB_HW_PARSE       BIT(8)
#define IPCB_INSERT_VLAN    BIT(9)
/* A Large Send buffer holds up to 64 KiB of payload behind its headers. */
#define IPCB_MAX_FRAME      (64 * KiB + 256)

/*
 * The IP command block (manual B.1, Table 69).  Only an extended TxCB can be
 * an IPCB.  Its last two dwords are the first TBD, whose upper word is the
 * total TCP payload, so the TBD end-of-list bit moves to bit 15; the TBD
 * array address points to the second TBD.  A Large Send uses the TBD number
 * field for the maximum TCP payload, so its TBDs end with the EL bit.
 */
static void ipcb_command(EEPRO100State *s)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    g_autofree uint8_t *f = g_malloc(IPCB_MAX_FRAME);
    uint32_t cb = s->cb_address;
    uint16_t imm, act, mss, tci, tbd0_size;
    uint32_t tbd_addr, tbd0 = 0, tbd_array;
    uint8_t tbd_count, sw_l3, sw_l4, proto = 0;
    size_t len = 0, l3 = 0, l4 = 0;
    unsigned i;
    bool el = false, tcp, ip_found, parsed;

    lduw_le_pci_dma(&s->dev, cb + 0x0c, &imm, attrs);
    lduw_le_pci_dma(&s->dev, cb + 0x0e, &mss, attrs);
    lduw_le_pci_dma(&s->dev, cb + 0x12, &act, attrs);
    lduw_be_pci_dma(&s->dev, cb + 0x14, &tci, attrs);
    ldub_pci_dma(&s->dev, cb + 0x16, &sw_l3, attrs);
    ldub_pci_dma(&s->dev, cb + 0x17, &sw_l4, attrs);
    ldl_le_pci_dma(&s->dev, cb + 0x08, &tbd_array, attrs);
    tbd_count = (act & IPCB_LARGE_SEND) ? 0xff : mss >> 8;

    imm &= 0x3fff;
    if (imm) {
        pci_dma_read(&s->dev, cb + 0x20, f, MIN(imm, IPCB_MAX_FRAME));
        len = MIN(imm, IPCB_MAX_FRAME);
    }
    tbd_addr = cb + 0x18;
    /* FFh: the list ends at the EL bit; never read more than 256 TBDs. */
    for (i = 0; !el && i < (tbd_count == 0xff ? 256 : tbd_count); i++) {
        uint32_t addr, size;

        if (i == 1) {
            tbd_addr = s->cu_base + tbd_array;
        }
        ldl_le_pci_dma(&s->dev, tbd_addr, &addr, attrs);
        ldl_le_pci_dma(&s->dev, tbd_addr + 4, &size, attrs);
        tbd_addr += 8;
        if (i == 0) {
            tbd0 = size;
        }
        if (addr == 0) {
            break;
        }
        el = size & BIT(15);
        size = MIN(size & 0x3fff, IPCB_MAX_FRAME - len);
        pci_dma_read(&s->dev, addr, f + len, size);
        len += size;
    }
    if (len == 0) {
        return;
    }
    tbd0_size = i ? tbd0 >> 16 : 0;

    /*
     * The IP header checksum needs only an IPv4 header, whatever it
     * carries; the TCP/UDP checksum needs a TCP or UDP header (manual
     * B.2.3).
     */
    if (act & IPCB_HW_PARSE) {
        ip_found = e100_parse_ipv4(f, len, &l3, &l4, &proto);
        tcp = proto == IP_PROTO_TCP;
        parsed = ip_found && (tcp || proto == IP_PROTO_UDP);
    } else {
        l3 = sw_l3;
        l4 = sw_l4;
        tcp = act & IPCB_TCP;
        ip_found = parsed = true;
    }

    if ((act & IPCB_LARGE_SEND) && parsed && tcp && l4 + 20 <= len) {
        size_t thl = (f[l4 + 12] >> 4) * 4;
        size_t hdr = l4 + thl;
        size_t total, off = 0;
        uint16_t id0 = lduw_be_p(f + l3 + 4);
        uint32_t seq0 = ldl_be_p(f + l4 + 4);
        uint8_t flags0 = f[l4 + 13];
        uint16_t partial0 = lduw_be_p(f + l4 + 16);
        uint16_t first_len;
        g_autofree uint8_t *seg = NULL;

        if (hdr > len) {
            return;
        }
        total = len - hdr;
        if (tbd0_size && tbd0_size < total) {
            total = tbd0_size;
        }
        if (mss == 0) {
            mss = total;
        }
        seg = g_malloc(hdr + MAX(mss, 1));
        first_len = thl + MIN(mss, total);
        /*
         * Each frame carries the prototype headers with its own IP length,
         * an IP identification one higher than the last, the sequence
         * number of its first byte, FIN and PSH only in the last frame, and
         * the pseudo-header sum adjusted from the first frame's TCP length
         * (manual B.3.4).
         */
        for (i = 0; i == 0 || off < total; i++) {
            size_t chunk = MIN(mss, total - off);
            bool last = off + chunk >= total;

            memcpy(seg, f, hdr);
            memcpy(seg + hdr, f + hdr + off, chunk);
            stw_be_p(seg + l3 + 2, (l4 - l3) + thl + chunk);
            stw_be_p(seg + l3 + 4, id0 + i);
            stl_be_p(seg + l4 + 4, seq0 + off);
            seg[l4 + 13] = last ? flags0 : flags0 & ~(0x01 | 0x08);
            stw_be_p(seg + l4 + 16,
                     e100_ones_add(e100_ones_add(partial0, thl + chunk),
                                   ~first_len));
            e100_insert_csum(seg, hdr + chunk, l3, l4, true,
                             act & IPCB_IP_CSUM, act & IPCB_L4_CSUM);
            e100_send(s, seg, hdr + chunk, act & IPCB_INSERT_VLAN, tci);
            off += chunk;
        }
        return;
    }

    if (ip_found && (act & (IPCB_IP_CSUM | IPCB_L4_CSUM))) {
        e100_insert_csum(f, len, l3, l4, tcp, act & IPCB_IP_CSUM,
                         parsed && (act & IPCB_L4_CSUM));
    }
    e100_send(s, f, len, act & IPCB_INSERT_VLAN, tci);
}

static void tx_command(EEPRO100State *s, bool no_crc)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    /* Relative to the CU base, unlike the buffers (manual Table 9). */
    uint32_t tbd_array = s->cu_base + s->tx.tbd_array_addr;
    uint16_t tcb_bytes = s->tx.tcb_bytes & 0x3fff;
    /* Sends larger than MAX_ETH_FRAME_SIZE are allowed, up to 2600 bytes. */
    uint8_t buf[2600];
    uint16_t size = 0;
    uint32_t tbd_address = s->cb_address + 0x10;
    /*
     * The SF bit selects simplified or flexible mode.  An extended TxCB
     * (82558 and later, configure byte 6 bit 4 clear) is always flexible:
     * its last 4 Dwords are the first two TBDs, the TBD array address
     * points to the third, and the TBD number counts all of them (8255x
     * manual 6.4.2.5).
     */
    bool extended = s->has_extended_tcb_support &&
                    !(s->configuration[6] & BIT(4));
    bool flexible = extended || (s->tx.command & COMMAND_SF);
    uint8_t tbd_count = 0;
    bool el = false;
    TRACE(RXTX, logout
        ("transmit, TBD array address 0x%08x, TCB byte count 0x%04x, TBD count %u\n",
         tbd_array, tcb_bytes, s->tx.tbd_count));

    if (tcb_bytes > 2600) {
        logout("TCB byte count too large, using 2600\n");
        tcb_bytes = 2600;
    }
    /* Data in the TCB comes first, right after the TCB. */
    if (tcb_bytes > 0) {
        pci_dma_read(&s->dev, tbd_address + (extended ? 0x10 : 0),
                     buf, tcb_bytes);
        size = tcb_bytes;
    }
    if (flexible) {
        for (; !el && tbd_count < s->tx.tbd_count; tbd_count++) {
            uint32_t tx_buffer_address;
            uint16_t tx_buffer_size;
            uint16_t tx_buffer_el;

            if (extended && tbd_count == 2) {
                tbd_address = tbd_array;
            } else if (!extended && tbd_count == 0) {
                tbd_address = tbd_array;
            }
            ldl_le_pci_dma(&s->dev, tbd_address, &tx_buffer_address, attrs);
            lduw_le_pci_dma(&s->dev, tbd_address + 4, &tx_buffer_size, attrs);
            lduw_le_pci_dma(&s->dev, tbd_address + 6, &tx_buffer_el, attrs);
            tbd_address += 8;
            TRACE(RXTX, logout
                ("TBD (flexible mode): buffer address 0x%08x, size 0x%04x\n",
                 tx_buffer_address, tx_buffer_size));
            tx_buffer_size = MIN(tx_buffer_size & 0x3fff, sizeof(buf) - size);
            pci_dma_read(&s->dev, tx_buffer_address,
                         &buf[size], tx_buffer_size);
            size += tx_buffer_size;
            el = tx_buffer_el & 1;
        }
    }
    TRACE(RXTX, logout("%p sending frame, len=%d,%s\n", s, size, nic_dump(buf, size)));
    if (no_crc) {
        /*
         * NC: the source address and the CRC "come from memory".  The
         * backends carry no CRC, and a receiver drops a frame with a wrong one.
         */
        if (size > 4 &&
            ldl_le_p(buf + size - 4) == (uint32_t)~net_crc32_le(buf, size - 4)) {
            qemu_send_packet(qemu_get_queue(s->nic), buf, size - 4);
        }
        s->statistics.tx_good_frames++;
    } else {
        e100_transmit(s, buf, size);
    }
    /* Transmit with bad status would raise an CX/TNO interrupt.
     * (82557 only). Emulation never has bad status. */
#if 0
    eepro100_cx_interrupt(s);
#endif
}

static void set_multicast_list(EEPRO100State *s)
{
    uint16_t multicast_count = s->tx.tbd_array_addr & BITS(13, 0);
    uint16_t i;
    memset(&s->mult[0], 0, sizeof(s->mult));
    TRACE(OTHER, logout("multicast list, multicast count = %u\n", multicast_count));
    for (i = 0; i + 6 <= multicast_count; i += 6) {
        uint8_t multicast_addr[6];
        pci_dma_read(&s->dev, s->cb_address + 10 + i, multicast_addr, 6);
        TRACE(OTHER, logout("multicast entry %s\n", nic_dump(multicast_addr, 6)));
        unsigned mcast_idx = (net_crc32(multicast_addr, ETH_ALEN) &
                              BITS(7, 2)) >> 2;
        assert(mcast_idx < 64);
        s->mult[mcast_idx >> 3] |= (1 << (mcast_idx & 7));
    }
}

static bool action_command(EEPRO100State *s, cu_queue_t queue)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    E100CUContext *context = eepro100_cu_context(s, queue);
    /* The loop below won't stop if it gets special handcrafted data.
       Therefore we limit the number of iterations. */
    unsigned max_loop_count = 16;

    s->cu_held = false;
    for (;;) {
        MemTxResult read_result;
        uint32_t current_offset;
        bool bit_el;
        bool bit_s;
        bool bit_i;
        bool bit_nc;
        uint16_t cb_status;
        uint16_t cb_command;
        uint16_t cb_cmd;
        uint32_t cb_link;
        uint16_t ok_status = STATUS_OK;
        unsigned int cid = 0;

        if (max_loop_count-- == 0) {
            /* Continue the command list in the next BH invocation. */
            return true;
        }

        current_offset = context->next_offset;
        s->cb_address = s->cu_base + current_offset;
        read_result = read_cb(s);
        if (read_result != MEMTX_OK) {
            logout("failed to read CU command block at 0x%08x\n",
                   s->cb_address);
            /* Retain the active queue state after a DMA read failure. */
            return true;
        }
        cb_status = s->tx.status;
        cb_command = s->tx.command;
        cb_link = s->tx.link;
        bit_el = ((s->tx.command & COMMAND_EL) != 0);
        bit_s = ((s->tx.command & COMMAND_S) != 0);
        bit_i = ((s->tx.command & COMMAND_I) != 0);
        bit_nc = ((s->tx.command & COMMAND_NC) != 0);
#if 0
        bool bit_sf = ((s->tx.command & COMMAND_SF) != 0);
#endif

        cb_cmd = s->tx.command & COMMAND_CMD;
        /*
         * The IPCB's command field is 1001b in bits 19:16 (manual Table 69);
         * in the other commands bit 19 is the SF bit.
         */
        if (e100_is_82550(s) &&
            (s->tx.command & (COMMAND_SF | COMMAND_CMD)) == CmdIPCB) {
            cb_cmd = CmdIPCB;
        }
        if (cb_cmd == CmdTx || cb_cmd == CmdIPCB) {
            if (e100_fc_holds(s, queue)) {
                /* CUS stays active (manual 6.6.3.1). */
                s->cu_held = true;
                return true;
            }
            cid = extract32(cb_command, 8, 5);
        }

        context->last_offset = current_offset;
        context->next_offset = cb_link;
        context->last_valid = true;
        TRACE(OTHER,
              logout("val=(cu start), status=0x%04x, command=0x%04x, link=0x%08x\n",
                     s->tx.status, s->tx.command, s->tx.link));
        switch (cb_cmd) {
        case CmdNOp:
            /* Do nothing. */
            break;
        case CmdIASetup:
            pci_dma_read(&s->dev, s->cb_address + 8, s->individual_address,
                         sizeof(s->individual_address));
            TRACE(OTHER, logout("macaddr: %s\n",
                                nic_dump(s->individual_address, 6)));
            break;
        case CmdConfigure:
            eepro100_configure(s);
            TRACE(OTHER, logout("configuration: %s\n",
                                nic_dump(&s->configuration[0], 16)));
            TRACE(OTHER, logout("configuration: %s\n",
                                nic_dump(&s->configuration[16],
                                ARRAY_SIZE(s->configuration) - 16)));
            if (s->configuration[20] & BIT(6)) {
                TRACE(OTHER, logout("Multiple IA bit\n"));
            }
            break;
        case CmdMulticastList:
            set_multicast_list(s);
            break;
        case CmdTx:
            tx_command(s, bit_nc);
            break;
        case CmdIPCB:
            if (s->configuration[6] & BIT(4)) {
                missing("IPCB without an 82550 extended TxCB");
                ok_status = 0;
                break;
            }
            ipcb_command(s);
            break;
        case CmdTDR:
            TRACE(OTHER, logout("load microcode\n"));
            /* Starting with offset 8, the command contains
             * 64 dwords microcode which we just ignore here. */
            break;
        case CmdDump: {
            uint8_t dump[E100_DUMP_SIZE];

            e100_dump(s, dump);
            pci_dma_write(&s->dev, s->cu_base + s->tx.tbd_array_addr, dump,
                          sizeof(dump));
            break;
        }
        case CmdDiagnose:
            TRACE(OTHER, logout("diagnose\n"));
            /* Make sure error flag is not set. */
            s->tx.status = 0;
            break;
        default:
            missing("undefined command");
            ok_status = 0;
            break;
        }
        /* Write new status. */
        {
            uint16_t completion_status =
                s->tx.status | ok_status | STATUS_C;
            MemTxResult write_result;

            write_result = stw_le_pci_dma(&s->dev, s->cb_address,
                                          completion_status, attrs);
            if (trace_event_get_state_backends(TRACE_EEPRO100_CU_CB_DMA)) {
                uint16_t readback = 0;
                MemTxResult readback_result;

                readback_result = lduw_le_pci_dma(&s->dev, s->cb_address,
                                                  &readback, attrs);
                trace_eepro100_cu_cb_dma(
                    qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
                    s->cb_address, cb_status, cb_command, cb_link,
                    completion_status, read_result, write_result, readback,
                    readback_result);
            }
        }
        if (bit_i) {
            /* CU completed action. */
            eepro100_cx_interrupt(s);
        }
        if (bit_el) {
            /* CU becomes idle. Terminate command loop. */
            context->state = cu_queue_idle;
            eepro100_cu_sync_status(s);
            eepro100_cna_interrupt(s, cu_queue_idle, cid);
            break;
        } else if (bit_s) {
            /* CU becomes suspended. Terminate command loop. */
            context->state = cu_queue_suspended;
            eepro100_cu_sync_status(s);
            eepro100_cna_interrupt(s, cu_queue_suspended, cid);
            break;
        } else {
            /* More entries in list. */
            TRACE(OTHER, logout("CU list with at least one more entry\n"));
        }
    }
    TRACE(OTHER, logout("CU command processing stopped\n"));
    return false;
}

static void eepro100_cu_bh(void *opaque)
{
    EEPRO100State *s = opaque;
    bool more = false;

    if (!runstate_is_running()) {
        return;
    }
    if (s->cu_lp.state == cu_queue_active) {
        more = action_command(s, cu_queue_lp);
    } else if (s->cu_hp.state == cu_queue_active) {
        more = action_command(s, cu_queue_hp);
    }
    if (more && !s->cu_held) {
        /* Leave a circular CBL active for the next BH invocation. */
        qemu_bh_schedule_idle(s->cu_bh);
    }
}

static void eepro100_vm_state_change(void *opaque, bool running,
                                     RunState state)
{
    EEPRO100State *s = opaque;

    if (!running) {
        qemu_bh_cancel(s->cu_bh);
    } else if (eepro100_cu_any_active(s)) {
        qemu_bh_schedule(s->cu_bh);
    }
}

static void eepro100_cu_run(EEPRO100State *s, cu_queue_t queue)
{
    /* CU Start and CU Resume cancel a delayed CNA (manual 6.4.2.5.4). */
    timer_del(&s->cna_timer);
    if (action_command(s, queue) && !s->cu_held) {
        qemu_bh_schedule(s->cu_bh);
    }
}

static void eepro100_cu_start(EEPRO100State *s, cu_queue_t queue)
{
    E100CUContext *context = eepro100_cu_context(s, queue);

    eepro100_cu_consume_legacy_alias(s, queue);
    if (eepro100_cu_any_active(s)) {
        /* CU Start while either queue is active is prohibited. */
        logout("CU start while a queue is active\n");
        return;
    }

    context->next_offset = e100_read_reg4(s, SCBPointer);
    context->last_offset = 0;
    context->last_valid = false;
    context->state = cu_queue_active;
    eepro100_cu_sync_status(s);
    eepro100_cu_run(s, queue);
}

static bool eepro100_cu_resume_allowed(EEPRO100State *s,
                                       E100CUContext *context)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    uint32_t command_address;
    uint16_t command;
    MemTxResult result;

    if (!context->last_valid) {
        /* Legacy migration streams did not preserve the previous CB. */
        return true;
    }

    command_address = s->cu_base + context->last_offset +
                      offsetof(eepro100_tx_t, command);
    result = lduw_le_pci_dma(&s->dev, command_address, &command, attrs);
    if (result != MEMTX_OK) {
        logout("failed to re-read the previous CU command\n");
        return false;
    }

    /* Resume re-reads only S; the next offset remains the saved link. */
    return !(command & COMMAND_S);
}

static void eepro100_cu_resume(EEPRO100State *s, cu_queue_t queue)
{
    E100CUContext *context = eepro100_cu_context(s, queue);
    E100CUContext *other = eepro100_cu_other_context(s, queue);

    if (context->state == cu_queue_idle) {
        return;
    }
    eepro100_cu_consume_legacy_alias(s, queue);
    if (other->state == cu_queue_active) {
        logout("CU resume while the other queue is active\n");
        return;
    }
    if (!eepro100_cu_resume_allowed(s, context)) {
        context->state = cu_queue_suspended;
        eepro100_cu_sync_status(s);
        return;
    }

    context->state = cu_queue_active;
    eepro100_cu_sync_status(s);
    eepro100_cu_run(s, queue);
}

static void eepro100_cu_static_resume(EEPRO100State *s)
{
    /* The model accepts Static Resume only for a suspended LP queue. */
    if (s->cu_lp.state == cu_queue_suspended) {
        eepro100_cu_resume(s, cu_queue_lp);
    }
}

static void eepro100_cu_command(EEPRO100State * s, uint8_t val)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    E100PCIDeviceInfo *info = eepro100_get_class(s);

    switch (val) {
    case CU_NOP:
        /* No operation. */
        break;
    case CU_START:
        eepro100_cu_start(s, cu_queue_lp);
        break;
    case CU_HP_START:
        if (!info->has_priority_queues) {
            logout("CU HPQ start is not supported by this controller\n");
            break;
        }
        eepro100_cu_start(s, cu_queue_hp);
        break;
    case CU_RESUME:
        eepro100_cu_resume(s, cu_queue_lp);
        break;
    case CU_HP_RESUME:
        if (!info->has_priority_queues) {
            logout("CU HPQ resume is not supported by this controller\n");
            break;
        }
        eepro100_cu_resume(s, cu_queue_hp);
        break;
    case CU_STATSADDR:
        /* Load dump counters address. */
        s->statsaddr = e100_read_reg4(s, SCBPointer);
        TRACE(OTHER, logout("val=0x%02x (dump counters address)\n", val));
        if (s->statsaddr & 3) {
            /* Memory must be Dword aligned. */
            logout("unaligned dump counters address\n");
            s->statsaddr &= ~3;
        }
        break;
    case CU_SHOWSTATS:
        /* Dump statistical counters. */
        TRACE(OTHER, logout("val=0x%02x (dump stats)\n", val));
        dump_statistics(s);
        stl_le_pci_dma(&s->dev, s->statsaddr + s->stats_size, 0xa005, attrs);
        break;
    case CU_CMD_BASE:
        /* Load CU base. */
        TRACE(OTHER, logout("val=0x%02x (CU base address)\n", val));
        if (eepro100_cu_all_idle(s)) {
            s->cu_base = e100_read_reg4(s, SCBPointer);
            eepro100_cu_reset_contexts(s);
        } else {
            logout("load CU base while a queue is not idle\n");
        }
        break;
    case CU_DUMPSTATS:
        /* Dump and reset statistical counters. */
        TRACE(OTHER, logout("val=0x%02x (dump stats and reset)\n", val));
        dump_statistics(s);
        stl_le_pci_dma(&s->dev, s->statsaddr + s->stats_size, 0xa007, attrs);
        memset(&s->statistics, 0, sizeof(s->statistics));
        break;
    case CU_SRESUME:
        /* CU static resume. */
        if (!info->has_static_resume) {
            logout("CU static resume is not supported by this controller\n");
            break;
        }
        eepro100_cu_static_resume(s);
        break;
    default:
        missing("Undefined CU command");
    }
}

static void e100_rx_fifo_drain(EEPRO100State *s);

static void eepro100_ru_command(EEPRO100State * s, uint8_t val)
{
    switch (val) {
    case RU_NOP:
        /* No operation. */
        break;
    case RX_START:
        /* RU start. */
        if (get_ru_state(s) != ru_idle) {
            logout("RU state is %u, should be %u\n", get_ru_state(s), ru_idle);
#if 0
            assert(!"wrong RU state");
#endif
        }
        set_ru_state(s, ru_ready);
        s->mem[SCBStatus] &= ~RUS_NO_RBDS;
        s->ru_offset = e100_read_reg4(s, SCBPointer);
        s->rbd_offset = E100_NO_RBD;
        s->rbd_last = E100_NO_RBD;
        e100_rx_fifo_drain(s);
        qemu_flush_queued_packets(qemu_get_queue(s->nic));
        TRACE(OTHER, logout("val=0x%02x (rx start)\n", val));
        break;
    case RX_RESUME:
        /* Restart RU. */
        /* Ignored outside the suspended state (manual 6.5.4.2). */
        if (get_ru_state(s) == ru_suspended) {
            set_ru_state(s, ru_ready);
            e100_rx_fifo_drain(s);
        }
        break;
    case RU_ABORT:
        /* RU abort. */
        if (get_ru_state(s) == ru_ready) {
            eepro100_rnr_interrupt(s);
        }
        set_ru_state(s, ru_idle);
        s->mem[SCBStatus] &= ~RUS_NO_RBDS;
        s->rx_fifo_len = 0;
        s->rx_fifo_overrun = false;
        e100_fc_update(s);
        break;
    case RX_HDS_LOAD:
        s->hds = e100_read_reg4(s, SCBPointer) & 0x3ffe;
        break;
    case RX_ADDR_LOAD:
        /* Load RU base. */
        TRACE(OTHER, logout("val=0x%02x (RU base address)\n", val));
        s->ru_base = e100_read_reg4(s, SCBPointer);
        break;
    case RX_RESUMENR:
        /*
         * RBD Resume (manual Table 16) leaves RUS 9, 10 and 12.  No document
         * says where the RU takes the new RBDs from.  HP-UX 11i v1.5's
         * intl100 answers the RNR of a used-up list with this command alone:
         * it first re-arms every RFD and RBD, leaves EL on the RBD that the RU
         * used last, gives no RFD an RBD pointer and writes no SCB pointer.
         * So the RU goes on at that RBD's link without testing EL again.
         */
        if (!(s->mem[SCBStatus] & RUS_NO_RBDS)) {
            qemu_log_mask(LOG_UNIMP,
                          "eepro100: RBD Resume outside RUS 9, 10 and 12\n");
            break;
        }
        if (s->rbd_offset == E100_NO_RBD && s->rbd_last != E100_NO_RBD) {
            ldl_le_pci_dma(&s->dev, s->ru_base + s->rbd_last + 4,
                           &s->rbd_offset, MEMTXATTRS_UNSPECIFIED);
        }
        s->rbd_last = E100_NO_RBD;
        s->mem[SCBStatus] &= ~RUS_NO_RBDS;
        if (get_ru_state(s) == ru_no_resources) {
            set_ru_state(s, ru_ready);
            e100_rx_fifo_drain(s);
        }
        break;
    default:
        logout("val=0x%02x (undefined RU command)\n", val);
        missing("RU command 3 (receive DMA redirect)");
    }
}

static void eepro100_write_command(EEPRO100State * s, uint8_t val)
{
    eepro100_ru_command(s, val & 0x07);
    eepro100_cu_command(s, val & 0xf0);
    if ((val) == 0) {
        TRACE(OTHER, logout("val=0x%02x\n", val));
    }
    /* Clear command byte after command was accepted. */
    s->mem[SCBCmd] = 0;
}

/*****************************************************************************
 *
 * EEPROM emulation.
 *
 ****************************************************************************/

#define EEPROM_CS       0x02
#define EEPROM_SK       0x01
#define EEPROM_DI       0x04
#define EEPROM_DO       0x08

static uint16_t eepro100_read_eeprom(EEPRO100State * s)
{
    uint16_t val = e100_read_reg2(s, SCBeeprom);
    if (eeprom93xx_read(s->eeprom)) {
        val |= EEPROM_DO;
    } else {
        val &= ~EEPROM_DO;
    }
    TRACE(EEPROM, logout("val=0x%04x\n", val));
    return val;
}

static void eepro100_write_eeprom(eeprom_t * eeprom, uint8_t val)
{
    TRACE(EEPROM, logout("val=0x%02x\n", val));

    /* mask unwritable bits */
#if 0
    val = SET_MASKED(val, 0x31, eeprom->value);
#endif

    int eecs = ((val & EEPROM_CS) != 0);
    int eesk = ((val & EEPROM_SK) != 0);
    int eedi = ((val & EEPROM_DI) != 0);
    eeprom93xx_write(eeprom, eecs, eesk, eedi);
}

/*****************************************************************************
 *
 * MDI emulation.
 *
 ****************************************************************************/

#if defined(DEBUG_EEPRO100)
static const char * const mdi_op_name[] = {
    "opcode 0",
    "write",
    "read",
    "opcode 3"
};

static const char * const mdi_reg_name[] = {
    "Control",
    "Status",
    "PHY Identification (Word 1)",
    "PHY Identification (Word 2)",
    "Auto-Negotiation Advertisement",
    "Auto-Negotiation Link Partner Ability",
    "Auto-Negotiation Expansion"
};

static const char *reg2name(uint8_t reg)
{
    static char buffer[10];
    const char *p = buffer;
    if (reg < ARRAY_SIZE(mdi_reg_name)) {
        p = mdi_reg_name[reg];
    } else {
        snprintf(buffer, sizeof(buffer), "reg=0x%02x", reg);
    }
    return p;
}
#endif                          /* DEBUG_EEPRO100 */

static uint32_t eepro100_read_mdi(EEPRO100State * s)
{
    uint32_t val = e100_read_reg4(s, SCBCtrlMDI);

#ifdef DEBUG_EEPRO100
    uint8_t raiseint = (val & BIT(29)) >> 29;
    uint8_t opcode = (val & BITS(27, 26)) >> 26;
    uint8_t phy = (val & BITS(25, 21)) >> 21;
    uint8_t reg = (val & BITS(20, 16)) >> 16;
    uint16_t data = (val & BITS(15, 0));
#endif
    /* Emulation takes no time to finish MDI transaction. */
    val |= BIT(28);
    TRACE(MDI, logout("val=0x%08x (int=%u, %s, phy=%u, %s, data=0x%04x\n",
                      val, raiseint, mdi_op_name[opcode], phy,
                      reg2name(reg), data));
    return val;
}

static void eepro100_write_mdi(EEPRO100State *s)
{
    uint32_t val = e100_read_reg4(s, SCBCtrlMDI);
    uint8_t raiseint = (val & BIT(29)) >> 29;
    uint8_t opcode = (val & BITS(27, 26)) >> 26;
    uint8_t phy = (val & BITS(25, 21)) >> 21;
    uint8_t reg = (val & BITS(20, 16)) >> 16;
    uint16_t data = (val & BITS(15, 0));
    bool link_down = qemu_get_queue(s->nic)->link_down;
    TRACE(MDI, logout("val=0x%08x (int=%u, %s, phy=%u, %s, data=0x%04x\n",
          val, raiseint, mdi_op_name[opcode], phy, reg2name(reg), data));
    if (phy != 1) {
        /* Unsupported PHY address. */
#if 0
        logout("phy must be 1 but is %u\n", phy);
#endif
        data = 0;
    } else if (opcode != 1 && opcode != 2) {
        /* Unsupported opcode. */
        logout("opcode must be 1 or 2 but is %u\n", opcode);
        data = 0;
    } else {
        TRACE(MDI, logout("val=0x%08x (int=%u, %s, phy=%u, %s, data=0x%04x\n",
                          val, raiseint, mdi_op_name[opcode], phy,
                          reg2name(reg), data));
        if (opcode == 1) {
            /* MDI write */
            switch (reg) {
            case 0:            /* Control Register */
                if (data & 0x8000) {
                    /* Reset status and control registers to default. */
                    s->mdimem[0] = eepro100_mdi_default[0];
                    s->mdimem[1] = eepro100_mdi_default[1];
                    data = s->mdimem[reg];
                } else {
                    /* Restart Auto Configuration = Normal Operation */
                    data &= ~0x0200;
                }
                break;
            /*
             * Registers 1-6 are the generic MDI set and 16-27 the 82555 set
             * that the 82558 and later embed (8255x OSDM 7.2, Tables 59 and
             * 60); eepro100_mdi_mask keeps their read-only bits, so a write
             * to a read-only register changes nothing, as on the PHY.
             */
            case 1 ... 6:
            case 16 ... 27:
                break;
            default:
                qemu_log_mask(LOG_UNIMP,
                              "eepro100: MDI write of reserved PHY register "
                              "%u, data 0x%04x\n", reg, data);
            }
            s->mdimem[reg] &= eepro100_mdi_mask[reg];
            s->mdimem[reg] |= data & ~eepro100_mdi_mask[reg];
        } else if (opcode == 2) {
            /* MDI read */
            switch (reg) {
            case 0:            /* Control Register */
                if (data & 0x8000) {
                    /* Reset status and control registers to default. */
                    s->mdimem[0] = eepro100_mdi_default[0];
                    s->mdimem[1] = eepro100_mdi_default[1];
                }
                break;
            case 1:            /* Status Register */
            case E100_MII_PHY_STATUS:
                eepro100_update_link_status(s, link_down);
                break;
            case 2:            /* PHY Identification Register (Word 1) */
            case 3:            /* PHY Identification Register (Word 2) */
            case 4:            /* Auto-Negotiation Advertisement Register */
                break;
            case 5:            /* Auto-Negotiation Link Partner Ability Register */
                /* Acknowledge, 100 and 10 Mbps in both modes, IEEE 802.3 */
                s->mdimem[reg] = link_down ? 0 : 0x41e1;
                break;
            case 6:            /* Auto-Negotiation Expansion Register */
                s->mdimem[reg] = link_down ? 0 : 0x0001;
                break;
            }
            data = s->mdimem[reg];
        }
        /*
         * Emulation takes no time to finish MDI transaction.  The MDI status
         * bit "only occurs if it is enabled" by bit 29 (manual Table 13).
         */
        val |= BIT(28);
        if (raiseint) {
            eepro100_mdi_interrupt(s);
        }
    }
    val = (val & 0xffff0000) + data;
    e100_write_reg4(s, SCBCtrlMDI, val);
}

/*****************************************************************************
 *
 * Port emulation.
 *
 ****************************************************************************/

#define PORT_SOFTWARE_RESET     0
#define PORT_SELFTEST           1
#define PORT_SELECTIVE_RESET    2
#define PORT_DUMP               3
#define PORT_DUMP_WAKE_UP       7       /* 82559 and later */
#define PORT_SELECTION_MASK     15      /* manual Table 19 */

typedef struct {
    uint32_t st_sign;           /* Self Test Signature */
    uint32_t st_result;         /* Self Test Results */
} eepro100_selftest_t;

static uint32_t eepro100_read_port(EEPRO100State * s)
{
    return 0;
}

static void eepro100_write_port(EEPRO100State *s)
{
    uint32_t val = e100_read_reg4(s, SCBPort);
    uint32_t address = (val & ~PORT_SELECTION_MASK);
    uint8_t selection = (val & PORT_SELECTION_MASK);
    switch (selection) {
    case PORT_SOFTWARE_RESET:
        nic_reset(s);
        break;
    case PORT_SELFTEST:
        TRACE(OTHER, logout("selftest address=0x%08x\n", address));
        eepro100_selftest_t data;
        /* Self-test performs a selective reset before the test. */
        nic_selective_reset(s);
        pci_dma_read(&s->dev, address, (uint8_t *) &data, sizeof(data));
        data.st_sign = 0xffffffff;
        data.st_result = 0;
        pci_dma_write(&s->dev, address, (uint8_t *) &data, sizeof(data));
        /* It finishes with a software reset, which also clears CU base. */
        nic_reset(s);
        break;
    case PORT_SELECTIVE_RESET:
        TRACE(OTHER, logout("selective reset, selftest address=0x%08x\n", address));
        nic_selective_reset(s);
        break;
    case PORT_DUMP: {
        uint8_t dump[E100_DUMP_SIZE + 4];

        /* A PORT command resets the device (manual 6.3.3). */
        e100_dump(s, dump);
        nic_selective_reset(s);
        stl_le_p(dump + E100_DUMP_SIZE, 0xa006);
        pci_dma_write(&s->dev, address, dump, sizeof(dump));
        break;
    }
    case PORT_DUMP_WAKE_UP:
        if (!e100_is_82559_up(s)) {
            break;
        }
        /*
         * The packet that woke the system: none, because only the packets of
         * the programmable filters are kept, not a Magic Packet (82559 data
         * sheet 4.3.2.1).
         */
        nic_selective_reset(s);
        stl_le_pci_dma(&s->dev, address + 4, 0, MEMTXATTRS_UNSPECIFIED);
        stl_le_pci_dma(&s->dev, address, 0xa000, MEMTXATTRS_UNSPECIFIED);
        break;
    default:
        logout("val=0x%08x\n", val);
        missing("unknown port selection");
    }
}

/*****************************************************************************
 *
 * General hardware emulation.
 *
 ****************************************************************************/

/*
 * The receive DMA byte count is the size of the next receive buffer until a
 * frame comes (manual 6.3.6); this model transfers a frame at once.
 */
static uint32_t e100_rx_byte_count(EEPRO100State *s)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    dma_addr_t rfd = s->ru_base + s->ru_offset;
    uint16_t command, size;

    if (get_ru_state(s) != ru_ready ||
        lduw_le_pci_dma(&s->dev, rfd + offsetof(eepro100_rx_t, command),
                        &command, attrs) != MEMTX_OK ||
        lduw_le_pci_dma(&s->dev, rfd + offsetof(eepro100_rx_t, size),
                        &size, attrs) != MEMTX_OK) {
        return 0;
    }
    return (s->hds && (command & COMMAND_H) ? s->hds : size) & 0x07f8;
}

static uint8_t eepro100_read1(EEPRO100State * s, uint32_t addr)
{
    uint8_t val = 0;
    if (addr <= sizeof(s->mem) - sizeof(val)) {
        val = s->mem[addr];
    }

    switch (addr) {
    case SCBStatus:
    case SCBAck:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBCmd:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
#if 0
        val = eepro100_read_command(s);
#endif
        break;
    case SCBIntmask:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBPort + 3:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBeeprom:
        val = eepro100_read_eeprom(s);
        break;
    case SCBCtrlMDI:
    case SCBCtrlMDI + 1:
    case SCBCtrlMDI + 2:
    case SCBCtrlMDI + 3:
        val = (uint8_t)(eepro100_read_mdi(s) >> (8 * (addr & 3)));
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBFlow + 2:   /* FC Xon/Xoff: Xon reads 0 */
        val = s->fc_xoff << 1 | s->fc_full << 2 |
              (s->fc_tx_state == fc_pause) << 3 |
              (s->fc_tx_state == fc_pause_low) << 4;
        break;
    case SCBpmdr:       /* Power Management Driver Register */
        val = s->pmdr;
        if ((s->dev.cap_present & QEMU_PCI_CAP_PM) &&
            (pci_get_word(s->dev.config + s->dev.pm_cap + PCI_PM_CTRL) &
             PCI_PM_CTRL_PME_STATUS)) {
            val |= PMDR_PME_STATUS;
        }
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBgctrl:      /* General Control Register */
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBgstat:      /* General Status Register */
        /* 100 Mbps full duplex, valid link */
        val = qemu_get_queue(s->nic)->link_down ? 0 : 0x07;
        TRACE(OTHER, logout("addr=General Status val=%02x\n", val));
        break;
    /* The rest of the CSR map (8255x OSDM Table 11). */
    case SCBPointer ... SCBPointer + 3:
    case SCBPort ... SCBPort + 2:
    case SCBeeprom + 1:
    case SCBFlow ... SCBFlow + 1:
    case SCBeepromSemaphore ... SCBeepromSemaphore + 1:
        break;
    case SCBflash ... SCBflash + 1:     /* reserved below EEPROM control */
        val = 0;
        break;
    case SCBEarlyRx ... SCBEarlyRx + 3:
        val = e100_rx_byte_count(s) >> (8 * (addr & 3));
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "eepro100: byte read of CSR 0x%02x\n", addr);
    }
    return val;
}

static uint16_t eepro100_read2(EEPRO100State * s, uint32_t addr)
{
    uint16_t val = 0;
    if (addr <= sizeof(s->mem) - sizeof(val)) {
        val = e100_read_reg2(s, addr);
    }

    switch (addr) {
    case SCBStatus:
    case SCBCmd:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    case SCBeeprom:
        val = eepro100_read_eeprom(s);
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    case SCBCtrlMDI:
    case SCBCtrlMDI + 2:
        val = (uint16_t)(eepro100_read_mdi(s) >> (8 * (addr & 3)));
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    case SCBeepromSemaphore:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    default:
        val = eepro100_read1(s, addr) | eepro100_read1(s, addr + 1) << 8;
    }
    return val;
}

static uint32_t eepro100_read4(EEPRO100State * s, uint32_t addr)
{
    uint32_t val = 0;
    if (addr <= sizeof(s->mem) - sizeof(val)) {
        val = e100_read_reg4(s, addr);
    }

    switch (addr) {
    case SCBStatus:
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        break;
    case SCBPointer:
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        break;
    case SCBPort:
        val = eepro100_read_port(s);
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        break;
    case SCBflash:
        /* EEPROM control occupies bits 16:19 of this combined CSR. */
        val = (uint32_t)eepro100_read_eeprom(s) << 16;
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        break;
    case SCBCtrlMDI:
        val = eepro100_read_mdi(s);
        break;
    default:
        val = eepro100_read2(s, addr) |
              (uint32_t)eepro100_read2(s, addr + 2) << 16;
    }
    return val;
}

static void eepro100_write1(EEPRO100State * s, uint32_t addr, uint8_t val)
{
    /* SCBStatus is readonly. */
    if (addr > SCBStatus && addr <= sizeof(s->mem) - sizeof(val)) {
        s->mem[addr] = val;
    }

    switch (addr) {
    case SCBStatus:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBAck:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        eepro100_acknowledge(s);
        break;
    case SCBCmd:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        eepro100_write_command(s, val);
        break;
    case SCBIntmask: {
        bool intx_before = s->int_stat;

        s->mem[SCBIntmask] = val & ~BIT(1);     /* SI reads 0 */

        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        if (val & BIT(1)) {
            eepro100_swi_interrupt(s);
        }
        eepro100_interrupt(s, 0);
        trace_eepro100_scb_intmask(qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
                                  val, s->mem[SCBStatus], s->scb_stat,
                                  intx_before, s->int_stat);
        break;
    }
    case SCBPointer:
    case SCBPointer + 1:
    case SCBPointer + 2:
    case SCBPointer + 3:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBPort:
    case SCBPort + 1:
    case SCBPort + 2:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBPort + 3:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        eepro100_write_port(s);
        break;
    case SCBFlow:       /* does not exist on 82557 */
    case SCBFlow + 1:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBFlow + 2:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        if (val & BIT(1)) {
            s->fc_xoff = true;
        }
        if (val & BIT(0)) {
            s->fc_xoff = false;
        }
        e100_fc_update(s);
        break;
    case SCBpmdr:       /* does not exist on 82557 */
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        s->pmdr &= ~val;
        if ((val & PMDR_PME_STATUS) &&
            (s->dev.cap_present & QEMU_PCI_CAP_PM)) {
            pci_word_test_and_clear_mask(s->dev.config + s->dev.pm_cap +
                                         PCI_PM_CTRL, PCI_PM_CTRL_PME_STATUS);
        }
        break;
    case SCBeeprom:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        eepro100_write_eeprom(s->eeprom, val);
        break;
    case SCBCtrlMDI:
    case SCBCtrlMDI + 1:
    case SCBCtrlMDI + 2:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        break;
    case SCBCtrlMDI + 3:
        TRACE(OTHER, logout("addr=%s val=0x%02x\n", regname(addr), val));
        eepro100_write_mdi(s);
        break;
    case SCBgctrl:
        /*
         * Bit 1 is Deep Power Down on Link Down, bit 0 Clockrun Disable;
         * bits 7:2 are reserved (8255x OSDM Table 34).
         */
        s->mem[SCBgctrl] = val & 0x03;
        break;
    case SCBflash ... SCBflash + 1:
    case SCBeeprom + 1:
    case SCBEarlyRx ... SCBEarlyRx + 3:
    case SCBgstat:
    case SCBeepromSemaphore ... SCBeepromSemaphore + 1:
        break;
    default:
        qemu_log_mask(LOG_UNIMP,
                      "eepro100: byte write of CSR 0x%02x val 0x%02x\n",
                      addr, val);
    }
}

static void eepro100_write2(EEPRO100State * s, uint32_t addr, uint16_t val)
{
    /* SCBStatus is readonly. */
    if (addr > SCBStatus && addr <= sizeof(s->mem) - sizeof(val)) {
        e100_write_reg2(s, addr, val);
    }

    switch (addr) {
    case SCBStatus:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        s->mem[SCBAck] = (val >> 8);
        eepro100_acknowledge(s);
        break;
    case SCBCmd:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        eepro100_write_command(s, val);
        eepro100_write1(s, SCBIntmask, val >> 8);
        break;
    case SCBPointer:
    case SCBPointer + 2:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    case SCBPort:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    case SCBPort + 2:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        eepro100_write_port(s);
        break;
    case SCBeeprom:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        eepro100_write_eeprom(s->eeprom, val);
        break;
    case SCBCtrlMDI:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    case SCBCtrlMDI + 2:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        eepro100_write_mdi(s);
        break;
    case SCBeepromSemaphore:
        TRACE(OTHER, logout("addr=%s val=0x%04x\n", regname(addr), val));
        break;
    default:
        eepro100_write1(s, addr, val);
        eepro100_write1(s, addr + 1, val >> 8);
    }
}

static void eepro100_write4(EEPRO100State * s, uint32_t addr, uint32_t val)
{
    /* The two halves of the SCB have their own rules in eepro100_write2(). */
    if (addr != SCBStatus && addr <= sizeof(s->mem) - sizeof(val)) {
        e100_write_reg4(s, addr, val);
    }

    switch (addr) {
    case SCBPointer:
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        break;
    case SCBPort:
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        eepro100_write_port(s);
        break;
    case SCBflash:
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        val = val >> 16;
        eepro100_write_eeprom(s->eeprom, val);
        break;
    case SCBCtrlMDI:
        TRACE(OTHER, logout("addr=%s val=0x%08x\n", regname(addr), val));
        eepro100_write_mdi(s);
        break;
    default:
        eepro100_write2(s, addr, val);
        eepro100_write2(s, addr + 2, val >> 16);
    }
}

static uint64_t eepro100_read(void *opaque, hwaddr addr,
                              unsigned size)
{
    EEPRO100State *s = opaque;
    uint64_t value;

    switch (size) {
    case 1:
        value = eepro100_read1(s, addr);
        break;
    case 2:
        value = eepro100_read2(s, addr);
        break;
    case 4:
        value = eepro100_read4(s, addr);
        break;
    default: abort();
    }
    trace_eepro100_io_read(addr, size, value);
    return value;
}

static void eepro100_write(void *opaque, hwaddr addr,
                           uint64_t data, unsigned size)
{
    EEPRO100State *s = opaque;

    trace_eepro100_io_write(addr, size, data);
    switch (size) {
    case 1:
        eepro100_write1(s, addr, data);
        break;
    case 2:
        eepro100_write2(s, addr, data);
        break;
    case 4:
        eepro100_write4(s, addr, data);
        break;
    default:
        abort();
    }
}

static const MemoryRegionOps eepro100_ops = {
    .read = eepro100_read,
    .write = eepro100_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static uint64_t eepro100_flash_read(void *opaque, hwaddr addr,
                                    unsigned size)
{
    return 0;
}

static void eepro100_flash_write(void *opaque, hwaddr addr,
                                 uint64_t data, unsigned size)
{
}

static const MemoryRegionOps eepro100_flash_ops = {
    .read = eepro100_flash_read,
    .write = eepro100_flash_write,
    .valid.min_access_size = 1,
    .valid.max_access_size = 4,
    .impl.min_access_size = 1,
    .impl.max_access_size = 4,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

/* The 82550 and 82551 extended RFD, configure byte 7 bit 5. */
static bool e100_ext_rfa(const EEPRO100State *s)
{
    return e100_is_82550(s) && (s->configuration[7] & BIT(5));
}

#define RFD_STATUS_PARSE        BIT(3)
#define RFD_STATUS_TYPE         BIT(5)
#define RFD_STATUS_OVERRUN      BIT(8)
#define RFD_STATUS_NO_SPACE     BIT(9)
#define RFD_STATUS_VLAN         BIT(12)
#define RFDX_P_TCP              0x00
#define RFDX_P_UDP              0x01
#define RFDX_P_IP               0x03
#define RFDX_P_PARSE            BIT(3)
#define RFDX_CS_IP_CHECKED      BIT(0)
#define RFDX_CS_IP_VALID        BIT(1)
#define RFDX_CS_L4_CHECKED      BIT(4)
#define RFDX_CS_L4_VALID        BIT(5)

/*
 * Flexible RFA (RFD SF bit set), as HP-UX 11i v1.5's intl100 driver for the
 * i2000's 82559 builds it: RFDs of size 0, and the frame in a chain of
 * 16-byte RBDs (the B.11.20 kernel's intl100_rbd): the actual count with
 * EOF and F, a link, a buffer address, and the size with EL.  The manual
 * gives only SF = 0 (6.4.3.1.2).  Links are offsets in the RU base like an
 * RFD's; buffer addresses are not, like a TBD's.
 */
#define RBD_EOF                 BIT(15)
#define RBD_F                   BIT(14)
#define RBD_EL                  BIT(15)
#define RBD_COUNT               BITS(13, 0)
#define E100_MAX_RBDS           256

/* The bytes, up to need, that the RBD chain from rbd_offset can hold. */
static size_t e100_rbd_space(EEPRO100State *s, size_t need)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    uint32_t rbd = s->rbd_offset;
    size_t space = 0;
    unsigned n;

    for (n = 0; rbd != E100_NO_RBD && space < need && n < E100_MAX_RBDS;
         n++) {
        uint16_t size;
        uint32_t link;

        lduw_le_pci_dma(&s->dev, s->ru_base + rbd + 12, &size, attrs);
        space += size & RBD_COUNT;
        if (size & RBD_EL) {
            break;
        }
        ldl_le_pci_dma(&s->dev, s->ru_base + rbd + 4, &link, attrs);
        rbd = link;
    }
    return MIN(space, need);
}

static void e100_rbd_write(EEPRO100State *s, const uint8_t *buf, size_t len)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    unsigned n;

    for (n = 0; len && s->rbd_offset != E100_NO_RBD && n < E100_MAX_RBDS;
         n++) {
        dma_addr_t rbd = s->ru_base + s->rbd_offset;
        uint32_t link, addr;
        uint16_t size;
        size_t chunk;

        ldl_le_pci_dma(&s->dev, rbd + 4, &link, attrs);
        ldl_le_pci_dma(&s->dev, rbd + 8, &addr, attrs);
        lduw_le_pci_dma(&s->dev, rbd + 12, &size, attrs);
        chunk = MIN(len, size & RBD_COUNT);
        pci_dma_write(&s->dev, addr, buf, chunk);
        buf += chunk;
        len -= chunk;
        stw_le_pci_dma(&s->dev, rbd, chunk | RBD_F | (len ? 0 : RBD_EOF),
                       attrs);
        if (size & RBD_EL) {
            s->rbd_last = s->rbd_offset;
            s->rbd_offset = E100_NO_RBD;
            s->mem[SCBStatus] |= RUS_NO_RBDS;
        } else {
            s->rbd_offset = link;
        }
    }
}

/*
 * The 16 bytes an extended RFD adds at 10h (manual B.4, B.5): the VLAN tag,
 * the parser status, the security status and the checksum status.
 * Configure byte 22 bit 0 enables the receive parser, bit 1 strips the tag.
 * Returns the frame length after stripping.
 */
static size_t e100_rx_extended(EEPRO100State *s, uint8_t *f, size_t len,
                               uint16_t *status, uint8_t ext[16])
{
    size_t l3, l4, ihl, tot;
    uint8_t proto;
    bool tcp;

    memset(ext, 0, 16);
    if (len >= 18 && lduw_be_p(f + 12) == ETH_P_VLAN) {
        *status |= RFD_STATUS_VLAN;
        memcpy(ext, f + 14, 2);
        if (s->configuration[22] & BIT(1)) {
            memmove(f + 12, f + 16, len - 16);
            len -= 4;
        }
    }
    if (!(s->configuration[22] & BIT(0)) ||
        !e100_parse_ipv4(f, len, &l3, &l4, &proto)) {
        return len;
    }
    *status |= RFD_STATUS_PARSE;
    ext[2] = RFDX_P_PARSE | RFDX_P_IP;
    ext[6] = RFDX_CS_IP_CHECKED;
    ihl = l4 - l3;
    if (net_raw_checksum(f + l3, ihl) == 0) {
        ext[6] |= RFDX_CS_IP_VALID;
    }
    tcp = proto == IP_PROTO_TCP;
    tot = lduw_be_p(f + l3 + 2);
    /* Fragments carry no checkable TCP or UDP header (manual B.4.1.2). */
    if ((!tcp && proto != IP_PROTO_UDP) ||
        (lduw_be_p(f + l3 + 6) & 0x3fff) ||
        l3 + tot > len || tot < ihl + (tcp ? 20 : 8)) {
        return len;
    }
    ext[2] = RFDX_P_PARSE | (tcp ? RFDX_P_TCP : RFDX_P_UDP);
    ext[6] |= RFDX_CS_L4_CHECKED;
    /* A UDP checksum of 0 means none was sent: a match (manual B.4). */
    if ((!tcp && lduw_be_p(f + l4 + 6) == 0) ||
        net_checksum_tcpudp(tot - ihl, proto, f + l3 + 12, f + l4) == 0) {
        ext[6] |= RFDX_CS_L4_VALID;
    }
    return len;
}

/* The hash index is bits 7:2 of the address's CRC (manual 6.4.2.4). */
static bool e100_hash_match(const EEPRO100State *s, const uint8_t *addr)
{
    unsigned idx = (net_crc32(addr, ETH_ALEN) & BITS(7, 2)) >> 2;

    return s->mult[idx >> 3] & (1 << (idx & 7));
}

static ssize_t nic_receive(NetClientState *nc, const uint8_t *buf, size_t size)
{
    EEPRO100State *s = qemu_get_nic_opaque(nc);

    /* The wire is cut off in the loopback modes. */
    return e100_loopback(s) ? size : e100_receive(s, buf, size);
}

/*
 * Six bytes FFh and then sixteen times the device's address, anywhere in the
 * frame.
 */
static bool e100_magic_packet(const EEPRO100State *s, const uint8_t *buf,
                              size_t size)
{
    const uint8_t *end = buf + size;
    unsigned int i;

    if (!(s->dev.cap_present & QEMU_PCI_CAP_PM) || s->device == i82559ER) {
        return false;
    }
    while (end - buf >= 6 + 16 * ETH_ALEN) {
        buf = memchr(buf, 0xff, end - buf);
        if (!buf || end - buf < 6 + 16 * ETH_ALEN) {
            return false;
        }
        for (i = 0; i < 6 && buf[i] == 0xff; i++) {
        }
        if (i < 6) {
            buf += i + 1;
            continue;
        }
        for (i = 0; i < 16; i++) {
            if (memcmp(buf + 6 + i * ETH_ALEN, s->individual_address,
                       ETH_ALEN) != 0) {
                break;
            }
        }
        if (i == 16) {
            return true;
        }
        buf++;
    }
    return false;
}

/*
 * Give a frame that passed the address filter to the RFA.  The RU is ready;
 * false means that it found no room for the frame and is not ready any more.
 */
static bool e100_rx_frame(EEPRO100State *s, const uint8_t *buf, size_t size,
                          uint16_t rfd_status)
{
    const MemTxAttrs attrs = MEMTXATTRS_UNSPECIFIED;
    eepro100_rx_t rx;

    if (rfd_status & RFD_STATUS_OVERRUN) {
        s->statistics.rx_overrun_errors++;
        /* Byte 6 bit 6 passes it to memory, bit 7 keeps it there. */
        if ((s->configuration[6] & 0xc0) != 0xc0) {
            return true;
        }
    }
    pci_dma_read(&s->dev, s->ru_base + s->ru_offset,
                 &rx, sizeof(eepro100_rx_t));
    const uint8_t *wire = buf;
    uint16_t rfd_command = le16_to_cpu(rx.command);
    uint16_t rfd_size = le16_to_cpu(rx.size);
    size_t rfd_header = sizeof(eepro100_rx_t);
    size_t wire_size = size;
    uint16_t type_length = size >= ETH_HLEN ? lduw_be_p(buf + 12) : 0;
    bool type_frame = type_length == 0 || type_length > ETH_MTU;
    g_autofree uint8_t *frame = NULL;
    uint8_t rfd_ext[16];
    bool flexible = (rfd_command & COMMAND_SF) && !e100_ext_rfa(s);
    size_t rfd_room = rfd_size;

    /* The size of a header RFD leaves out its header (manual 6.4.3.1.2). */
    if (s->hds && (rfd_command & COMMAND_H) && !flexible) {
        rfd_room += s->hds;
    }
    if (flexible) {
        uint32_t rbd = le32_to_cpu(rx.rx_buf_addr);

        if (rbd != E100_NO_RBD) {
            s->rbd_offset = rbd;
            s->mem[SCBStatus] &= ~RUS_NO_RBDS;
        }
    }
    if (rfd_room == 0 && !(flexible && e100_rbd_space(s, 1))) {
        /*
         * No room for a single byte.  The device does not write to such an
         * RFD, and with EL it stops there: Linux's e100 changes the link of
         * the last RFDs under this rule (drivers/net/ethernet/intel/e100.c,
         * e100_rx_alloc_list).
         */
        if (!flexible && !(rfd_command & COMMAND_EL)) {
            s->statistics.rx_resource_errors++;
            return true;
        }
        if (flexible) {
            s->mem[SCBStatus] |= RUS_NO_RBDS;
        }
        set_ru_state(s, ru_no_resources);
        eepro100_rnr_interrupt(s);
        return false;
    }

    if (type_frame) {
        rfd_status |= RFD_STATUS_TYPE;
    }
    /*
     * Configure byte 18 bit 2 puts the CRC in memory, which the backends
     * leave out, and overrides bit 0, which strips what follows an 802.3
     * length.
     */
    if (s->configuration[18] & BIT(2)) {
        frame = g_malloc(size + 4);
        memcpy(frame, buf, size);
        stl_le_p(frame + size, ~net_crc32_le(frame, size));
        buf = frame;
        size += 4;
    } else if ((s->configuration[18] & BIT(0)) && !type_frame &&
               ETH_HLEN + type_length < size) {
        size = ETH_HLEN + type_length;
    }

    if (e100_ext_rfa(s)) {
        /* The data follows the 16 extended bytes. */
        if (!frame) {
            frame = g_memdup2(buf, size);
        }
        size = e100_rx_extended(s, frame, size, &rfd_status, rfd_ext);
        buf = frame;
        rfd_header += sizeof(rfd_ext);
    }

    if ((s->configuration[9] & BIT(0)) && e100_is_82559_up(s) &&
        !e100_ext_rfa(s) && wire_size > ETH_HLEN) {
        /*
         * The one's complement sum of the frame, not inverted, is the last
         * of the data (manual 6.4.3.4.1).
         */
        if (!frame) {
            frame = g_malloc(size + 2);
            memcpy(frame, buf, size);
        } else {
            frame = g_realloc(frame, size + 2);
        }
        stw_be_p(frame + size, ~net_raw_checksum((uint8_t *)wire + ETH_HLEN,
                                                 wire_size - ETH_HLEN));
        buf = frame;
        size += 2;
    }

    bool rbds_out = false;
    size_t rbd_size = 0;
    if (flexible && size > rfd_room) {
        rbd_size = e100_rbd_space(s, size - rfd_room);
    }

    /*
     * The frame does not fit: status bit 9 without OK (manual 6.4.3.3.2 step
     * 4), and in the simplified model EL and S alone say how the RU goes on
     * (Table 52, note).  In the flexible model the free RBD list ran out: the
     * RU goes to No Resources, and unless bad frames are saved the RFD is used
     * again (82596CA data sheet, "Flexible Memory Structure"; RUS 10).
     */
    if (size > rfd_room + rbd_size) {
        rfd_status = (rfd_status & ~STATUS_OK) | RFD_STATUS_NO_SPACE;
        rbds_out = flexible;
        if (!(s->configuration[6] & BIT(7))) {
            s->statistics.rx_resource_errors++;
            if (rbds_out) {
                s->mem[SCBStatus] |= RUS_NO_RBDS;
                set_ru_state(s, ru_no_resources);
                eepro100_rnr_interrupt(s);
                return true;
            }
        }
        size = rfd_room + rbd_size;
    }
    size_t rfd_count = MIN(size, rfd_room);
#if !defined(CONFIG_PAD_RECEIVED_FRAMES)
    if (size < 64) {
        rfd_status |= 0x0080;
    }
#endif
    TRACE(OTHER, logout("command 0x%04x, link 0x%08x, addr 0x%08x, size %u\n",
          rfd_command, rx.link, rx.rx_buf_addr, rfd_size));
    if (rfd_header > sizeof(eepro100_rx_t)) {
        pci_dma_write(&s->dev, s->ru_base + s->ru_offset +
                      sizeof(eepro100_rx_t), rfd_ext, sizeof(rfd_ext));
    }
    if (size > rfd_count) {
        e100_rbd_write(s, buf + rfd_count, size - rfd_count);
    }
    pci_dma_write(&s->dev, s->ru_base + s->ru_offset + rfd_header, buf,
                  rfd_count);
    /*
     * A kept frame passes the next free RBD on in the next RFD's RBD
     * pointer (82596CA data sheet, "Flexible Memory Structure"), before C
     * hands this RFD to the driver.
     */
    if (flexible && !(rfd_command & COMMAND_EL) &&
        s->rbd_offset != E100_NO_RBD) {
        stl_le_pci_dma(&s->dev, s->ru_base + le32_to_cpu(rx.link) +
                       offsetof(eepro100_rx_t, rx_buf_addr), s->rbd_offset,
                       attrs);
    }
    /*
     * The device sets EOF and F with the actual count (manual Figure 25),
     * and C last: a processor that polls the RFD may run while this does.
     * EOF stays clear when the frame goes on in the RBDs.
     */
    stw_le_pci_dma(&s->dev, s->ru_base + s->ru_offset +
                   offsetof(eepro100_rx_t, count),
                   rfd_count | RBD_F | (size > rfd_count ? 0 : RBD_EOF),
                   attrs);
    stw_le_pci_dma(&s->dev, s->ru_base + s->ru_offset +
                offsetof(eepro100_rx_t, status), rfd_status, attrs);
    if (rfd_status & STATUS_OK) {
        s->statistics.rx_good_frames++;
    }
    if (s->mem[SCBFlow] && !e100_is_82557(s) && !type_frame) {
        /*
         * The early receive interrupt comes some quadwords before the end of a
         * frame with a length field (manual 6.3.7), so here with FR.  The
         * manual names no configure bit for its IP and IPX case.
         */
        eepro100_interrupt(s, 0x02);
    }
    eepro100_fr_interrupt(s);
    s->ru_offset = le32_to_cpu(rx.link);
    if (rbds_out) {
        s->mem[SCBStatus] |= RUS_NO_RBDS;
    }
    if ((rfd_command & COMMAND_EL) || rbds_out) {
        /* The last RFD, or the last RBD: no resources are left. */
        logout("receive: Running out of frames\n");
        set_ru_state(s, ru_no_resources);
        eepro100_rnr_interrupt(s);
    } else if (rfd_command & COMMAND_S) {
        /* Manual 6.4.3.3.3 step 2: only from the ready state. */
        set_ru_state(s, ru_suspended);
        eepro100_rnr_interrupt(s);
    }
    return true;
}

/*
 * Suspended or without resources, the 82558 and later fill their receive FIFO.
 * The first frame that does not fit is an overrun frame, and the frames after
 * it are lost (manual 6.4.3.4).
 */
static void e100_rx_fifo_put(EEPRO100State *s, const uint8_t *buf,
                             size_t size, uint16_t rfd_status)
{
    uint8_t *record = s->rx_fifo + s->rx_fifo_len;
    size_t room;

    if (s->rx_fifo_overrun) {
        if (get_ru_state(s) == ru_no_resources) {
            s->statistics.rx_resource_errors++;
        }
        return;
    }
    room = E100_RX_FIFO_SIZE - s->rx_fifo_len;
    if (size + E100_RX_FIFO_HEADER > room) {
        size = room > E100_RX_FIFO_HEADER ? room - E100_RX_FIFO_HEADER : 0;
        rfd_status = (rfd_status & ~STATUS_OK) | RFD_STATUS_OVERRUN;
        s->rx_fifo_overrun = true;
    }
    stw_le_p(record, size);
    stw_le_p(record + 2, rfd_status);
    memcpy(record + E100_RX_FIFO_HEADER, buf, size);
    s->rx_fifo_len += E100_RX_FIFO_HEADER + size;
    e100_fc_update(s);
}

static void e100_rx_fifo_drain(EEPRO100State *s)
{
    /* A copy, because the DMA of a frame can end in this device again. */
    size_t len = s->rx_fifo_len;
    g_autofree uint8_t *fifo = g_memdup2(s->rx_fifo, len);
    size_t pos = 0;

    s->rx_fifo_len = 0;
    while (pos < len && get_ru_state(s) == ru_ready) {
        const uint8_t *record = fifo + pos;
        size_t size = lduw_le_p(record);

        if (!e100_rx_frame(s, record + E100_RX_FIFO_HEADER, size,
                           lduw_le_p(record + 2))) {
            break;
        }
        pos += E100_RX_FIFO_HEADER + size;
    }
    if (pos < len) {
        s->rx_fifo_len = len - pos;
        memcpy(s->rx_fifo, fifo + pos, len - pos);
    } else {
        s->rx_fifo_overrun = false;
    }
    e100_fc_update(s);
}

static ssize_t e100_receive(EEPRO100State *s, const uint8_t *buf, size_t size)
{
    uint16_t rfd_status = STATUS_C | STATUS_OK;
    bool promiscuous = s->configuration[15] & BIT(0);
    /* Configure byte 15 bit 4: the IA match ignores the U/L bit. */
    uint8_t ul_bit = s->configuration[15] & BIT(4) ? 0x02 : 0;
#if defined(CONFIG_PAD_RECEIVED_FRAMES)
    uint8_t min_buf[60];
#endif
    static const uint8_t broadcast_macaddr[6] =
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    bool fc;
    ru_state_t state;

#if defined(CONFIG_PAD_RECEIVED_FRAMES)
    /* Pad to minimum Ethernet frame length */
    if (size < sizeof(min_buf)) {
        memcpy(min_buf, buf, size);
        memset(&min_buf[size], 0, sizeof(min_buf) - size);
        buf = min_buf;
        size = sizeof(min_buf);
    }
#endif

    fc = !(s->configuration[8] & 0x80) && e100_fc_receive(s, buf, size);
    if (fc && (s->configuration[19] & CONFIG19_FC_REJECT)) {
        return size;
    }

    if (s->configuration[8] & 0x80) {
        /* CSMA is disabled. */
        logout("%p received while CSMA is disabled\n", s);
        return -1;
#if !defined(CONFIG_PAD_RECEIVED_FRAMES)
    } else if (size < 64 && (s->configuration[7] & BIT(0))) {
        /* Short frame and configuration byte 7/0 (discard short receive) set:
         * Short frame is discarded */
        logout("%p received short frame (%zu byte)\n", s, size);
        s->statistics.rx_short_frame_errors++;
        return -1;
#endif
    } else if (size > MAX_ETH_FRAME_SIZE && !(s->configuration[18] & BIT(3))) {
        /*
         * More than 1500 bytes of data and configuration byte 18/3 (long
         * receive ok) not set: Long frames are discarded.
         */
        logout("%p received long frame (%zu byte), ignored\n", s, size);
        return -1;
    } else if (memcmp(buf, broadcast_macaddr, 6) == 0) {
        /* Broadcast frame. */
        TRACE(RXTX, logout("%p received broadcast, len=%zu\n", s, size));
        rfd_status |= 0x0002;
        if (s->configuration[15] & BIT(1)) {
            /* Broadcast disable, which the promiscuous mode overrides. */
            if (!promiscuous) {
                return size;
            }
            rfd_status |= 0x0004;
        }
    } else if (((buf[0] ^ s->individual_address[0]) & ~ul_bit) == 0 &&
               memcmp(buf + 1, s->individual_address + 1, 5) == 0) {
        /* Frame matches individual address. */
        TRACE(RXTX, logout("%p received frame for me, len=%zu\n", s, size));
    } else if (fc && !(s->configuration[19] & CONFIG19_FC_TX_OFF)) {
        /* The address of flow control frames has a filter of its own. */
        rfd_status |= 0x0002;
    } else if (buf[0] & 0x01) {
        /* Multicast frame. */
        TRACE(RXTX, logout("%p received multicast, len=%zu,%s\n", s, size, nic_dump(buf, size)));
        if (s->configuration[21] & BIT(3)) {
          /* Multicast all bit is set, receive all multicast frames. */
        } else {
          if (e100_hash_match(s, buf)) {
            /* Multicast frame is allowed in hash table. */
          } else if (promiscuous) {
              /* Promiscuous: receive all. */
              rfd_status |= 0x0004;
          } else {
              TRACE(RXTX, logout("%p multicast ignored\n", s));
              return -1;
          }
        }
        /* TODO: Next not for promiscuous mode? */
        rfd_status |= 0x0002;
    } else if ((s->configuration[20] & BIT(6)) &&
               e100_hash_match(s, buf)) {
        /* Multiple IA: the hash table filters individual addresses too. */
        TRACE(RXTX, logout("%p accepted, multiple IA bit set\n", s));
    } else if (promiscuous) {
        /* Promiscuous: receive all. */
        TRACE(RXTX, logout("%p received frame in promiscuous mode, len=%zu\n", s, size));
        rfd_status |= 0x0006;
    } else {
        TRACE(RXTX, logout("%p received frame, ignored, len=%zu,%s\n", s, size,
              nic_dump(buf, size)));
        return size;
    }

    if (e100_magic_packet(s, buf, size)) {
        e100_wake_event(s, PMDR_MAGIC_PACKET,
                        !(s->configuration[19] & BIT(1)));
    }
    if (e100_power_state(s) != 0) {
        return size;
    }

    state = get_ru_state(s);
    if (state == ru_ready && !s->rx_fifo_len) {
        if (e100_rx_frame(s, buf, size, rfd_status)) {
            return size;
        }
        state = get_ru_state(s);
    }
    if (state != ru_idle && !e100_is_82557(s)) {
        e100_rx_fifo_put(s, buf, size, rfd_status);
        return size;
    }
    /*
     * RNR comes once, when the RU leaves the ready state (manual Table 13,
     * 8.3), and only No Resources counts the frames it discards (6.5.4).
     */
    logout("frame discarded, state=%u\n", state);
    if (state == ru_no_resources) {
        s->statistics.rx_resource_errors++;
    }
    return size;
}

static void nic_link_status_changed(NetClientState *nc)
{
    EEPRO100State *s = qemu_get_nic_opaque(nc);

    eepro100_update_link_status(s, nc->link_down);
    e100_wake_event(s, PMDR_LINK_CHANGE, s->configuration[9] & BIT(5));
}

static bool e100_rx_fifo_valid(const EEPRO100State *s)
{
    size_t pos = 0;

    if (s->rx_fifo_len > sizeof(s->rx_fifo)) {
        return false;
    }
    while (pos + E100_RX_FIFO_HEADER <= s->rx_fifo_len) {
        pos += E100_RX_FIFO_HEADER + lduw_le_p(s->rx_fifo + pos);
    }
    return pos == s->rx_fifo_len;
}

static int eepro100_post_load(void *opaque, int version_id)
{
    EEPRO100State *s = opaque;
    E100PCIDeviceInfo *info = eepro100_get_class(s);

    if (version_id < 4) {
        cu_state_t legacy_state = get_cu_state(s);

        /* Older versions used one next offset and no queue-local state. */
        s->cu_hp.next_offset = s->cu_lp.next_offset;
        s->cu_lp.last_offset = 0;
        s->cu_hp.last_offset = 0;
        s->cu_lp.last_valid = false;
        s->cu_hp.last_valid = false;
        switch (legacy_state) {
        case cu_idle:
            s->cu_lp.state = cu_queue_idle;
            s->cu_hp.state = cu_queue_idle;
            break;
        case cu_suspended:
            /* The old stream cannot identify which queue was suspended. */
            s->cu_lp.state = cu_queue_suspended;
            s->cu_hp.state = info->has_priority_queues ?
                             cu_queue_suspended : cu_queue_idle;
            break;
        case cu_lpq_active:
            s->cu_lp.state = cu_queue_active;
            s->cu_hp.state = cu_queue_idle;
            break;
        case cu_hqp_active:
            if (info->has_priority_queues) {
                s->cu_lp.state = cu_queue_idle;
                s->cu_hp.state = cu_queue_active;
            } else {
                /* Version < 4 streams can encode HPQ-active i82557 state. */
                s->cu_lp.state = cu_queue_active;
                s->cu_hp.state = cu_queue_idle;
            }
            break;
        default:
            g_assert_not_reached();
        }
    } else if (s->cu_lp.state > cu_queue_active ||
               s->cu_hp.state > cu_queue_active ||
               (s->cu_lp.state == cu_queue_active &&
                s->cu_hp.state == cu_queue_active) ||
               (!info->has_priority_queues &&
                s->cu_hp.state != cu_queue_idle)) {
        return -EINVAL;
    }
    if (version_id < 8) {
        /* IA Setup wrote conf.macaddr, and a reset wrote it to the EEPROM. */
        memcpy(s->individual_address, s->conf.macaddr.a,
               sizeof(s->individual_address));
    }
    if (!e100_rx_fifo_valid(s) || s->fc_tx_state > fc_pause_low) {
        return -EINVAL;
    }
    eepro100_cu_sync_status(s);
    eepro100_update_stats_size(s);
    if (eepro100_cu_any_active(s)) {
        qemu_bh_schedule(s->cu_bh);
    }
    return 0;
}

static const VMStateDescription vmstate_eepro100 = {
    .version_id = 9,
    .minimum_version_id = 2,
    .post_load = eepro100_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(dev, EEPRO100State),
        VMSTATE_UNUSED(32),
        VMSTATE_BUFFER(mult, EEPRO100State),
        VMSTATE_BUFFER(mem, EEPRO100State),
        /* Save all members of struct between scb_stat and mem. */
        VMSTATE_UINT8(scb_stat, EEPRO100State),
        VMSTATE_UINT8(int_stat, EEPRO100State),
        VMSTATE_UNUSED(3*4),
        VMSTATE_MACADDR(conf.macaddr, EEPRO100State),
        VMSTATE_UNUSED(19*4),
        VMSTATE_UINT16_ARRAY(mdimem, EEPRO100State, 32),
        /* The eeprom should be saved and restored by its own routines. */
        VMSTATE_UINT32_EQUAL(device, EEPRO100State),
        VMSTATE_UINT32(cu_base, EEPRO100State),
        VMSTATE_UINT32(cu_lp.next_offset, EEPRO100State),
        VMSTATE_UINT32_V(cu_hp.next_offset, EEPRO100State, 4),
        VMSTATE_UINT32_V(cu_lp.last_offset, EEPRO100State, 4),
        VMSTATE_UINT32_V(cu_hp.last_offset, EEPRO100State, 4),
        VMSTATE_UINT8_V(cu_lp.state, EEPRO100State, 4),
        VMSTATE_UINT8_V(cu_hp.state, EEPRO100State, 4),
        VMSTATE_BOOL_V(cu_lp.last_valid, EEPRO100State, 4),
        VMSTATE_BOOL_V(cu_hp.last_valid, EEPRO100State, 4),
        VMSTATE_UINT32(ru_base, EEPRO100State),
        VMSTATE_UINT32(ru_offset, EEPRO100State),
        VMSTATE_UINT32_V(rbd_offset, EEPRO100State, 6),
        VMSTATE_UINT32_V(rbd_last, EEPRO100State, 7),
        VMSTATE_UINT32(statsaddr, EEPRO100State),
        /* Save eepro100_stats_t statistics. */
        VMSTATE_UINT32(statistics.tx_good_frames, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_max_collisions, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_late_collisions, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_underruns, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_lost_crs, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_deferred, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_single_collisions, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_multiple_collisions, EEPRO100State),
        VMSTATE_UINT32(statistics.tx_total_collisions, EEPRO100State),
        VMSTATE_UINT32(statistics.rx_good_frames, EEPRO100State),
        VMSTATE_UINT32(statistics.rx_crc_errors, EEPRO100State),
        VMSTATE_UINT32(statistics.rx_alignment_errors, EEPRO100State),
        VMSTATE_UINT32(statistics.rx_resource_errors, EEPRO100State),
        VMSTATE_UINT32(statistics.rx_overrun_errors, EEPRO100State),
        VMSTATE_UINT32(statistics.rx_cdt_errors, EEPRO100State),
        VMSTATE_UINT32(statistics.rx_short_frame_errors, EEPRO100State),
        VMSTATE_UINT32(statistics.fc_xmt_pause, EEPRO100State),
        VMSTATE_UINT32(statistics.fc_rcv_pause, EEPRO100State),
        VMSTATE_UINT32(statistics.fc_rcv_unsupported, EEPRO100State),
        VMSTATE_UINT16(statistics.xmt_tco_frames, EEPRO100State),
        VMSTATE_UINT16(statistics.rcv_tco_frames, EEPRO100State),
        /* Configuration bytes. */
        VMSTATE_PARTIAL_BUFFER(configuration, EEPRO100State, 22),
        VMSTATE_BUFFER_START_MIDDLE_V(configuration, EEPRO100State, 22, 5),
        VMSTATE_BUFFER_V(individual_address, EEPRO100State, 8),
        VMSTATE_UINT16_V(hds, EEPRO100State, 9),
        VMSTATE_BUFFER_V(rx_fifo, EEPRO100State, 9),
        VMSTATE_UINT32_V(rx_fifo_len, EEPRO100State, 9),
        VMSTATE_BOOL_V(rx_fifo_overrun, EEPRO100State, 9),
        VMSTATE_TIMER_V(cna_timer, EEPRO100State, 9),
        VMSTATE_UINT8_V(fc_tx_state, EEPRO100State, 9),
        VMSTATE_BOOL_V(fc_full, EEPRO100State, 9),
        VMSTATE_BOOL_V(fc_xoff, EEPRO100State, 9),
        VMSTATE_TIMER_V(fc_tx_timer, EEPRO100State, 9),
        VMSTATE_TIMER_V(fc_rx_timer, EEPRO100State, 9),
        VMSTATE_UINT8_V(pmdr, EEPRO100State, 9),
        VMSTATE_END_OF_LIST()
    }
};

static void pci_nic_uninit(PCIDevice *pci_dev)
{
    EEPRO100State *s = DO_UPCAST(EEPRO100State, dev, pci_dev);

    disable_interrupt(s);
    vmstate_unregister(VMSTATE_IF(&pci_dev->qdev), s->vmstate, s);
    g_free(s->vmstate);
    qemu_del_vm_change_state_handler(s->cu_vmstate);
    qemu_bh_delete(s->cu_bh);
    timer_del(&s->cna_timer);
    timer_del(&s->fc_tx_timer);
    timer_del(&s->fc_rx_timer);
    eeprom93xx_free(&pci_dev->qdev, s->eeprom);
    qemu_del_nic(s->nic);
}

static NetClientInfo net_eepro100_info = {
    .type = NET_CLIENT_DRIVER_NIC,
    .size = sizeof(NICState),
    .receive = nic_receive,
    .link_status_changed = nic_link_status_changed,
};

static void e100_nic_realize(PCIDevice *pci_dev, Error **errp)
{
    EEPRO100State *s = DO_UPCAST(EEPRO100State, dev, pci_dev);
    E100PCIDeviceInfo *info = eepro100_get_class(s);
    Error *local_err = NULL;

    TRACE(OTHER, logout("\n"));

    s->device = info->device;
    timer_init_ns(&s->cna_timer, QEMU_CLOCK_VIRTUAL, e100_cna_timer_cb, s);
    timer_init_ns(&s->fc_tx_timer, QEMU_CLOCK_VIRTUAL, e100_fc_tx_timer_cb,
                  s);
    timer_init_ns(&s->fc_rx_timer, QEMU_CLOCK_VIRTUAL, e100_fc_rx_timer_cb,
                  s);

    /* Apply machine-specific PCI identity overrides. */
    if (s->pci_revision_override != UINT8_MAX) {
        pci_config_set_revision(pci_dev->config,
                                s->pci_revision_override);
    }
    if (s->pci_subsystem_vendor_override != UINT16_MAX) {
        pci_set_word(pci_dev->config + PCI_SUBSYSTEM_VENDOR_ID,
                     s->pci_subsystem_vendor_override);
    }
    if (s->pci_subsystem_override != UINT16_MAX) {
        pci_set_word(pci_dev->config + PCI_SUBSYSTEM_ID,
                     s->pci_subsystem_override);
    }

    e100_pci_reset(s, &local_err);
    if (local_err) {
        error_propagate(errp, local_err);
        return;
    }

    /*
     * i82557 and i82558 support a 64 word EEPROM, i82559 and later 64 or
     * 256 words.
     */
    if (s->eeprom_words != EEPROM_SIZE &&
        (s->eeprom_words != 256 || !e100_is_82559_up(s))) {
        error_setg(errp, "eepro100: x-eeprom-words must be 64%s",
                   e100_is_82559_up(s) ? " or 256" : "");
        return;
    }
    s->eeprom = eeprom93xx_new(&pci_dev->qdev, s->eeprom_words);

    /* Handler for memory-mapped I/O */
    memory_region_init_io(&s->mmio_bar, OBJECT(s), &eepro100_ops, s,
                          "eepro100-mmio", PCI_MEM_SIZE);
    pci_register_bar(&s->dev, 0,
                     info->bar->mem_prefetch ?
                     PCI_BASE_ADDRESS_MEM_PREFETCH : 0,
                     &s->mmio_bar);
    memory_region_init_io(&s->io_bar, OBJECT(s), &eepro100_ops, s,
                          "eepro100-io", info->bar->io_size);
    pci_register_bar(&s->dev, 1, PCI_BASE_ADDRESS_SPACE_IO, &s->io_bar);
    if (info->bar->flash_size) {
        /* Flash storage is not implemented. */
        memory_region_init_io(&s->flash_bar, OBJECT(s),
                              &eepro100_flash_ops, s, "eepro100-flash",
                              info->bar->flash_size);
        pci_register_bar(&s->dev, 2, 0, &s->flash_bar);
    }

    qemu_macaddr_default_if_unset(&s->conf.macaddr);
    logout("macaddr: %s\n", nic_dump(&s->conf.macaddr.a[0], 6));

    e100_eeprom_init(s);

    s->nic = qemu_new_nic(&net_eepro100_info, &s->conf,
                          object_get_typename(OBJECT(pci_dev)),
                          pci_dev->qdev.id,
                          &pci_dev->qdev.mem_reentrancy_guard, s);
    s->cu_bh = qemu_bh_new_guarded(eepro100_cu_bh, s,
                                   &DEVICE(pci_dev)->mem_reentrancy_guard);
    s->cu_vmstate = qdev_add_vm_change_state_handler(
        DEVICE(pci_dev), eepro100_vm_state_change, NULL, s);

    qemu_format_nic_info_str(qemu_get_queue(s->nic), s->conf.macaddr.a);
    TRACE(OTHER, logout("%s\n", qemu_get_queue(s->nic)->info_str));

    s->vmstate = g_memdup(&vmstate_eepro100, sizeof(vmstate_eepro100));
    s->vmstate->name = qemu_get_queue(s->nic)->model;
    vmstate_register_any(VMSTATE_IF(&pci_dev->qdev), s->vmstate, s);
}

static void eepro100_instance_init(Object *obj)
{
    EEPRO100State *s = DO_UPCAST(EEPRO100State, dev, PCI_DEVICE(obj));
    device_add_bootindex_property(obj, &s->conf.bootindex,
                                  "bootindex", "/ethernet-phy@0",
                                  DEVICE(s));
}

static const E100PCIBarInfo e100_bar_prefetch_32_1m = {
    .io_size = 32,
    .flash_size = 1 * MiB,
    .mem_prefetch = true,
};

static const E100PCIBarInfo e100_bar_nonprefetch_64_1m = {
    .io_size = 64,
    .flash_size = 1 * MiB,
};

static const E100PCIBarInfo e100_bar_nonprefetch_64_128k = {
    .io_size = 64,
    .flash_size = 128 * KiB,
};

static const E100PCIBarInfo e100_bar_prefetch_64_128k = {
    .io_size = 64,
    .flash_size = 128 * KiB,
    .mem_prefetch = true,
};

static const E100PCIBarInfo e100_bar_nonprefetch_64 = {
    .io_size = 64,
};

static E100PCIDeviceInfo e100_devices[] = {
    {
        .name = "i82550",
        .desc = "Intel i82550 Ethernet",
        .device = i82550,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        /*
         * The 82550 reports 0Ch-0Eh (manual Table 2).  Server 2003's inbox
         * net557.inf installs 0Ch and 0Dh as an 82550 (D102SCNG, D102mG)
         * and has no 0Eh.
         */
        .revision = 0x0d,
        .bar = &e100_bar_nonprefetch_64_128k,
        /* TODO: check size of statistical counters. */
        .stats_size = 80,
        /* TODO: check extended tcb support. */
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
        /*
         * The rx2600's 82550: PCI PM 1.1, PME# from D3cold on auxiliary
         * power (rx2600 capture 2026-10-03, DEV-1).
         */
        .max_lat = 0x38,
        .pmc = 0xfe22,
    },{
        .name = "i82551",
        .desc = "Intel i82551 Ethernet",
        .device = i82551,
        .device_id = PCI_DEVICE_ID_INTEL_82551IT,
        /* Revision ID: 0x0f, 0x10. */
        .revision = 0x0f,
        .bar = &e100_bar_nonprefetch_64_128k,
        /* TODO: check size of statistical counters. */
        .stats_size = 80,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        .name = "i82557a",
        .desc = "Intel i82557A Ethernet",
        .device = i82557A,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x01,
        .bar = &e100_bar_prefetch_32_1m,
        .power_management = false,
    },{
        .name = "i82557b",
        .desc = "Intel i82557B Ethernet",
        .device = i82557B,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x02,
        .bar = &e100_bar_prefetch_32_1m,
        .power_management = false,
    },{
        .name = "i82557c",
        .desc = "Intel i82557C Ethernet",
        .device = i82557C,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x03,
        .bar = &e100_bar_prefetch_32_1m,
        .power_management = false,
    },{
        .name = "i82558a",
        .desc = "Intel i82558A Ethernet",
        .device = i82558A,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x04,
        .bar = &e100_bar_prefetch_32_1m,
        .stats_size = 76,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        .name = "i82558b",
        .desc = "Intel i82558B Ethernet",
        .device = i82558B,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x05,
        .bar = &e100_bar_prefetch_32_1m,
        .stats_size = 76,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        .name = "i82559a",
        .desc = "Intel i82559A Ethernet",
        .device = i82559A,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x06,
        .bar = &e100_bar_nonprefetch_64_1m,
        .stats_size = 80,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        .name = "i82559b",
        .desc = "Intel i82559B Ethernet",
        .device = i82559B,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x07,
        .bar = &e100_bar_nonprefetch_64_1m,
        .stats_size = 80,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        .name = "i82559c",
        .desc = "Intel i82559C Ethernet",
        .device = i82559C,
        .device_id = PCI_DEVICE_ID_INTEL_82557,
        .revision = 0x08,
        .bar = &e100_bar_nonprefetch_64_128k,
#if EEPROM_SIZE > 0
        .subsystem_vendor_id = PCI_VENDOR_ID_INTEL,
        .subsystem_id = 0x0040,
#endif
        .stats_size = 80,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        .name = "i82559er",
        .desc = "Intel i82559ER Ethernet",
        .device = i82559ER,
        .device_id = PCI_DEVICE_ID_INTEL_82551IT,
        .revision = 0x09,
        .bar = &e100_bar_prefetch_64_128k,
        .stats_size = 80,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        .name = "i82562",
        .desc = "Intel i82562 Ethernet",
        .device = i82562,
        /* TODO: check device id. */
        .device_id = PCI_DEVICE_ID_INTEL_82551IT,
        /* TODO: wrong revision id. */
        .revision = 0x0e,
        .bar = &e100_bar_nonprefetch_64,
        .stats_size = 80,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    },{
        /* Toshiba Tecra 8200. */
        .name = "i82801",
        .desc = "Intel i82801 Ethernet",
        .device = i82801,
        .device_id = 0x2449,
        .revision = 0x03,
        .bar = &e100_bar_nonprefetch_64,
        .stats_size = 80,
        .has_extended_tcb_support = true,
        .has_priority_queues = true,
        .has_static_resume = true,
        .power_management = true,
    }
};

static E100PCIDeviceInfo *eepro100_get_class_by_name(const char *typename)
{
    E100PCIDeviceInfo *info = NULL;
    int i;

    /* This is admittedly awkward but also temporary.  QOM allows for
     * parameterized typing and for subclassing both of which would suitable
     * handle what's going on here.  But class_data is already being used as
     * a stop-gap hack to allow incremental qdev conversion so we cannot use it
     * right now.  Once we merge the final QOM series, we can come back here and
     * do this in a much more elegant fashion.
     */
    for (i = 0; i < ARRAY_SIZE(e100_devices); i++) {
        if (strcmp(e100_devices[i].name, typename) == 0) {
            info = &e100_devices[i];
            break;
        }
    }
    assert(info != NULL);

    return info;
}

static E100PCIDeviceInfo *eepro100_get_class(EEPRO100State *s)
{
    return eepro100_get_class_by_name(object_get_typename(OBJECT(s)));
}

static const Property e100_properties[] = {
    DEFINE_NIC_PROPERTIES(EEPRO100State, conf),
    DEFINE_PROP_UINT8("x-pci-revision", EEPRO100State,
                      pci_revision_override, UINT8_MAX),
    DEFINE_PROP_UINT16("x-pci-subsystem-vendor-id", EEPRO100State,
                       pci_subsystem_vendor_override, UINT16_MAX),
    DEFINE_PROP_UINT16("x-pci-subsystem-id", EEPRO100State,
                       pci_subsystem_override, UINT16_MAX),
    DEFINE_PROP_UINT16("x-eeprom-compatibility", EEPRO100State,
                       eeprom_compatibility, 0x0203),
    DEFINE_PROP_UINT16("x-eeprom-words", EEPRO100State, eeprom_words,
                       EEPROM_SIZE),
    DEFINE_PROP_ARRAY("x-eeprom-image", EEPRO100State, eeprom_image_len,
                      eeprom_image, qdev_prop_uint32, uint32_t),
};

static void eepro100_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);
    E100PCIDeviceInfo *info;

    info = eepro100_get_class_by_name(object_class_get_name(klass));

    set_bit(DEVICE_CATEGORY_NETWORK, dc->categories);
    device_class_set_props(dc, e100_properties);
    dc->desc = info->desc;
    k->vendor_id = PCI_VENDOR_ID_INTEL;
    k->class_id = PCI_CLASS_NETWORK_ETHERNET;
    k->romfile = "pxe-eepro100.rom";
    k->realize = e100_nic_realize;
    k->config_write = e100_write_config;
    k->exit = pci_nic_uninit;
    k->device_id = info->device_id;
    k->revision = info->revision;
    k->subsystem_vendor_id = info->subsystem_vendor_id;
    k->subsystem_id = info->subsystem_id;
    rc->phases.hold = eepro100_reset_hold;
}

static void eepro100_register_types(void)
{
    size_t i;
    for (i = 0; i < ARRAY_SIZE(e100_devices); i++) {
        TypeInfo type_info = {};
        E100PCIDeviceInfo *info = &e100_devices[i];

        type_info.name = info->name;
        type_info.parent = TYPE_PCI_DEVICE;
        type_info.class_init = eepro100_class_init;
        type_info.instance_size = sizeof(EEPRO100State);
        type_info.instance_init = eepro100_instance_init;
        type_info.interfaces = (const InterfaceInfo[]) {
            { INTERFACE_CONVENTIONAL_PCI_DEVICE },
            { },
        };

        type_register_static(&type_info);
    }
}

type_init(eepro100_register_types)
