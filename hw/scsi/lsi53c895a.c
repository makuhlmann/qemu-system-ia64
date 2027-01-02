/*
 * QEMU LSI53C895A SCSI Host Bus Adapter emulation
 *
 * Copyright (c) 2006 CodeSourcery.
 * Written by Paul Brook
 *
 * This code is licensed under the LGPL.
 */

/* Note:
 * LSI53C810 emulation is incorrect, in the sense that it supports
 * features added in later evolutions. This should not be a problem,
 * as well-behaved operating systems will not try to use them.
 */

#include "qemu/osdep.h"

#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/pci/pci_device.h"
#include "hw/scsi/scsi.h"
#include "scsi/constants.h"
#include "migration/vmstate.h"
#include "system/dma.h"
#include "qemu/cutils.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "trace.h"
#include "qom/object.h"

static const char *names[] = {
    "SCNTL0", "SCNTL1", "SCNTL2", "SCNTL3", "SCID", "SXFER", "SDID", "GPREG",
    "SFBR", "SOCL", "SSID", "SBCL", "DSTAT", "SSTAT0", "SSTAT1", "SSTAT2",
    "DSA0", "DSA1", "DSA2", "DSA3", "ISTAT", "0x15", "0x16", "0x17",
    "CTEST0", "CTEST1", "CTEST2", "CTEST3", "TEMP0", "TEMP1", "TEMP2", "TEMP3",
    "DFIFO", "CTEST4", "CTEST5", "CTEST6", "DBC0", "DBC1", "DBC2", "DCMD",
    "DNAD0", "DNAD1", "DNAD2", "DNAD3", "DSP0", "DSP1", "DSP2", "DSP3",
    "DSPS0", "DSPS1", "DSPS2", "DSPS3", "SCRATCHA0", "SCRATCHA1", "SCRATCHA2", "SCRATCHA3",
    "DMODE", "DIEN", "SBR", "DCNTL", "ADDER0", "ADDER1", "ADDER2", "ADDER3",
    "SIEN0", "SIEN1", "SIST0", "SIST1", "SLPAR", "0x45", "MACNTL", "GPCNTL",
    "STIME0", "STIME1", "RESPID", "0x4b", "STEST0", "STEST1", "STEST2", "STEST3",
    "SIDL", "0x51", "0x52", "0x53", "SODL", "0x55", "0x56", "0x57",
    "SBDL", "0x59", "0x5a", "0x5b", "SCRATCHB0", "SCRATCHB1", "SCRATCHB2", "SCRATCHB3",
};

#define LSI_MAX_DEVS 7
#define LSI_MAX_TARGETS 16

#define LSI_SCNTL0_TRG    0x01
#define LSI_SCNTL0_AAP    0x02
#define LSI_SCNTL0_EPC    0x08
#define LSI_SCNTL0_WATN   0x10
#define LSI_SCNTL0_START  0x20

#define LSI_SCNTL1_SST    0x01
#define LSI_SCNTL1_IARB   0x02
#define LSI_SCNTL1_AESP   0x04
#define LSI_SCNTL1_RST    0x08
#define LSI_SCNTL1_CON    0x10
#define LSI_SCNTL1_DHP    0x20
#define LSI_SCNTL1_ADB    0x40
#define LSI_SCNTL1_EXC    0x80

#define LSI_SCNTL2_WSR    0x01
#define LSI_SCNTL2_VUE0   0x02
#define LSI_SCNTL2_VUE1   0x04
#define LSI_SCNTL2_WSS    0x08
#define LSI_SCNTL2_SLPHBEN 0x10
#define LSI_SCNTL2_SLPMD  0x20
#define LSI_SCNTL2_CHM    0x40
#define LSI_SCNTL2_SDU    0x80

#define LSI_ISTAT0_DIP    0x01
#define LSI_ISTAT0_SIP    0x02
#define LSI_ISTAT0_INTF   0x04
#define LSI_ISTAT0_CON    0x08
#define LSI_ISTAT0_SEM    0x10
#define LSI_ISTAT0_SIGP   0x20
#define LSI_ISTAT0_SRST   0x40
#define LSI_ISTAT0_ABRT   0x80

#define LSI_ISTAT1_SI     0x01
#define LSI_ISTAT1_SRUN   0x02
#define LSI_ISTAT1_FLSH   0x04

#define LSI_SSTAT0_SDP0   0x01
#define LSI_SSTAT0_RST    0x02
#define LSI_SSTAT0_WOA    0x04
#define LSI_SSTAT0_LOA    0x08
#define LSI_SSTAT0_AIP    0x10
#define LSI_SSTAT0_OLF    0x20
#define LSI_SSTAT0_ORF    0x40
#define LSI_SSTAT0_ILF    0x80

#define LSI_SIST0_PAR     0x01
#define LSI_SIST0_RST     0x02
#define LSI_SIST0_UDC     0x04
#define LSI_SIST0_SGE     0x08
#define LSI_SIST0_RSL     0x10
#define LSI_SIST0_SEL     0x20
#define LSI_SIST0_CMP     0x40
#define LSI_SIST0_MA      0x80

#define LSI_SIST1_HTH     0x01
#define LSI_SIST1_GEN     0x02
#define LSI_SIST1_STO     0x04
#define LSI_SIST1_SBMC    0x10

#define LSI_SOCL_IO       0x01
#define LSI_SOCL_CD       0x02
#define LSI_SOCL_MSG      0x04
#define LSI_SOCL_ATN      0x08
#define LSI_SOCL_SEL      0x10
#define LSI_SOCL_BSY      0x20
#define LSI_SOCL_ACK      0x40
#define LSI_SOCL_REQ      0x80

#define LSI_DSTAT_IID     0x01
#define LSI_DSTAT_SIR     0x04
#define LSI_DSTAT_SSI     0x08
#define LSI_DSTAT_ABRT    0x10
#define LSI_DSTAT_BF      0x20
#define LSI_DSTAT_MDPE    0x40
#define LSI_DSTAT_DFE     0x80

#define LSI_DCNTL_COM     0x01
#define LSI_DCNTL_IRQD    0x02
#define LSI_DCNTL_STD     0x04
#define LSI_DCNTL_IRQM    0x08
#define LSI_DCNTL_SSM     0x10
#define LSI_DCNTL_PFEN    0x20
#define LSI_DCNTL_PFF     0x40
#define LSI_DCNTL_CLSE    0x80

#define LSI_DMODE_MAN     0x01
#define LSI_DMODE_BOF     0x02
#define LSI_DMODE_ERMP    0x04
#define LSI_DMODE_ERL     0x08
#define LSI_DMODE_DIOM    0x10
#define LSI_DMODE_SIOM    0x20

#define LSI_CTEST2_DACK   0x01
#define LSI_CTEST2_DREQ   0x02
#define LSI_CTEST2_TEOP   0x04
#define LSI_CTEST2_PCICIE 0x08
#define LSI_CTEST2_CM     0x10
#define LSI_CTEST2_CIO    0x20
#define LSI_CTEST2_SIGP   0x40
#define LSI_CTEST2_DDIR   0x80

#define LSI_CTEST3_CLF    0x04

#define LSI_CTEST5_BL2    0x04
#define LSI_CTEST5_DDIR   0x08
#define LSI_CTEST5_MASR   0x10
#define LSI_CTEST5_DFSN   0x20
#define LSI_CTEST5_BBCK   0x40
#define LSI_CTEST5_ADCK   0x80

#define LSI_CCNTL0_DILS   0x01
#define LSI_CCNTL0_DISFC  0x10
#define LSI_CCNTL0_ENNDJ  0x20
#define LSI_CCNTL0_PMJCTL 0x40
#define LSI_CCNTL0_ENPMJ  0x80

#define LSI_CCNTL1_EN64DBMV  0x01
#define LSI_CCNTL1_EN64TIBMV 0x02
#define LSI_CCNTL1_64TIMOD   0x04
#define LSI_CCNTL1_DDAC      0x08
#define LSI_CCNTL1_ZMOD      0x80

#define LSI_STEST0_SOM       0x01
#define LSI_STEST0_SOZ       0x02

#define LSI_STIME1_HTHSF     0x10
#define LSI_STIME1_GENSF     0x20
#define LSI_STIME1_HTHBA     0x40

#define LSI_STEST1_QUAD      0x0c /* QEN and QSEL */
#define LSI_STEST1_SCLK      0x80

#define LSI_STEST2_ROF       0x40

#define LSI_STEST3_CSF       0x02
#define LSI_STEST3_TTM       0x04

#define LSI_SBCL_ATN         0x08
#define LSI_SBCL_SEL         0x10
#define LSI_SBCL_BSY         0x20
#define LSI_SBCL_ACK         0x40
#define LSI_SBCL_REQ         0x80

/* Enable Response to Reselection */
#define LSI_SCID_RRE      0x60

/* The SCSI interrupts that stop SCRIPTS only when enabled (2-45) */
#define LSI_SIST0_NONFATAL (LSI_SIST0_CMP | LSI_SIST0_SEL | LSI_SIST0_RSL)
#define LSI_SIST1_NONFATAL (LSI_SIST1_GEN | LSI_SIST1_HTH)

#define LSI_CCNTL1_40BIT (LSI_CCNTL1_EN64TIBMV|LSI_CCNTL1_64TIMOD)

#define PHASE_DO          0
#define PHASE_DI          1
#define PHASE_CMD         2
#define PHASE_ST          3
#define PHASE_MO          6
#define PHASE_MI          7
#define PHASE_MASK        7

/* Maximum length of MSG IN data.  */
#define LSI_MAX_MSGIN_LEN 8

/* Flag set if this is a tagged command.  */
#define LSI_TAG_VALID     (1 << 16)

#define LSI_SCLK_HZ       40000000
#define LSI_PCI_CLK_HZ    33333333

/* What a selection time-out takes beyond the time of STIME0 (4-86) */
#define LSI_SELECTION_ABORT_NS    (200 * SCALE_US)

/*
 * The timer test mode "greatly" reduces the periods (4-95).  No manual says by
 * how much; 1024 gives 0.14 us to 37 ms.
 */
#define LSI_TIMER_TEST_DIVISOR    1024

/*
 * The commands that a drive queues; it answers TASK SET FULL to more (Seagate
 * SCSI Interface Product Manual, Volume 2, 77738479 Rev. J, pages 33 and 48).
 */
#define LSI_TARGET_QUEUE_DEPTH    64

/* Maximum instructions to process. */
#define LSI_MAX_INSN    500

typedef struct lsi_request {
    SCSIRequest *req;
    uint32_t tag;
    uint32_t dma_len;
    uint8_t *dma_buf;
    uint32_t pending;
    bool out;
    bool orphan;
    bool complete; /* only the status is left to transfer */
    QTAILQ_ENTRY(lsi_request) next;
} lsi_request;

enum {
    LSI_NOWAIT, /* SCRIPTS are running or stopped */
    LSI_WAIT_RESELECT, /* Wait Reselect instruction has been issued */
    LSI_DMA_SCRIPTS, /* processing DMA from lsi_execute_script */
    LSI_DMA_IN_PROGRESS, /* DMA operation is in progress */
    LSI_WAIT_SCRIPTS, /* SCRIPTS stopped because of instruction count limit */
    LSI_WAIT_COMMAND, /* wait for an asynchronous command without data */
    LSI_WAIT_SELECTION, /* wait for the target that Select selects */
    LSI_WAIT_BUS_FREE, /* Select waits for the bus */
};

enum {
    LSI_MSG_ACTION_COMMAND = 0,
    LSI_MSG_ACTION_DISCONNECT = 1,
};

struct LSIState {
    /*< private >*/
    PCIDevice parent_obj;
    /*< public >*/

    qemu_irq ext_irq;
    MemoryRegion mmio_io;
    MemoryRegion ram_io;
    MemoryRegion io_io;
    AddressSpace pci_io_as;
    QEMUTimer *scripts_timer;
    QEMUTimer *gen_timer;
    QEMUTimer *hth_timer;
    QEMUTimer *sel_timer;
    QEMUBH *bus_reset_bh;
    unsigned int scsi_callbacks; /* nesting level */
    uint8_t bus_reset_scntl1; /* what bus_reset_bh writes, or 0 */

    int carry; /* ??? Should this be in a visible register somewhere?  */
    int status;
    int msg_action;
    int msg_len;
    uint8_t msg[LSI_MAX_MSGIN_LEN];
    int waiting;
    SCSIBus bus;
    int current_lun;
    /* The tag is a combination of the device ID and the SCSI tag.  */
    uint32_t select_tag;
    uint8_t select_attribute;   /* a SCSITaskAttribute */
    bool select_disconnect;     /* IDENTIFY granted the disconnect privilege */
    int command_complete;
    bool saved_current; /* the migration stream has a current request */
    uint32_t saved_tag; /* and this is its tag */
    QTAILQ_HEAD(, lsi_request) queue;
    lsi_request *current;
    /* The logical units of each target that gave CHECK CONDITION last */
    uint8_t contingent_allegiance[LSI_MAX_TARGETS];

    uint32_t dsa;
    uint32_t temp;
    uint32_t dnad;
    uint32_t dbc;
    uint8_t istat0;
    uint8_t istat1;
    uint8_t dcmd;
    uint8_t dstat;
    uint8_t dien;
    uint8_t sist0;
    uint8_t sist1;
    uint8_t sien0;
    uint8_t sien1;
    uint8_t mbox0;
    uint8_t mbox1;
    uint8_t dfifo;
    uint8_t ctest2;
    uint8_t ctest3;
    uint8_t ctest4;
    uint8_t ctest5;
    uint8_t ccntl0;
    uint8_t ccntl1;
    uint32_t dsp;
    uint32_t dsps;
    uint8_t dmode;
    uint8_t dcntl;
    uint8_t scntl0;
    uint8_t scntl1;
    uint8_t scntl2;
    uint8_t scntl3;
    uint8_t sstat0;
    uint8_t sstat1;
    uint8_t scid;
    uint8_t sxfer;
    uint8_t socl;
    uint8_t sdid;
    uint8_t ssid;
    uint8_t sfbr;
    uint8_t sbcl;
    uint8_t stest1;
    uint8_t stest2;
    uint8_t stest3;
    uint8_t sidl;
    uint8_t stime0;
    uint8_t respid0;
    uint8_t respid1;
    uint32_t mmrs;
    uint32_t mmws;
    uint32_t sfs;
    uint32_t drs;
    uint32_t sbms;
    uint32_t dbms;
    uint32_t dnad64;
    uint32_t pmjad1;
    uint32_t pmjad2;
    uint32_t rbc;
    uint32_t ua;
    uint32_t ia;
    uint32_t sbc;
    uint32_t csbc;
    uint32_t scratch[18]; /* SCRATCHA-SCRATCHR */
    uint8_t sbr;
    uint32_t adder;
    uint32_t esa;
    uint8_t macntl;
    uint8_t gpcntl0;
    uint8_t gpcntl1;
    uint8_t gpreg1;
    uint8_t swide;
    uint8_t stime1;
    uint8_t sodl[2];
    /* The conditions that hold IRQ/ asserted until they are serviced */
    uint8_t irq_istat0;
    uint8_t irq_dstat;
    uint8_t irq_sist0;
    uint8_t irq_sist1;
    /* The interrupts stacked behind DSTAT, SIST0 and SIST1 (2-47) */
    uint8_t stacked_dstat;
    uint8_t stacked_sist0;
    uint8_t stacked_sist1;
    bool selecting; /* no target has answered the selection */
    bool disconnect_on_data_wait;

    uint8_t script_ram[2048 * sizeof(uint32_t)];
};

#define TYPE_LSI53C810  "lsi53c810"
#define TYPE_LSI53C895A "lsi53c895a"

OBJECT_DECLARE_SIMPLE_TYPE(LSIState, LSI53C895A)

static const char *scsi_phases[] = {
    "DOUT",
    "DIN",
    "CMD",
    "STATUS",
    "RSVOUT",
    "RSVIN",
    "MSGOUT",
    "MSGIN"
};

static const char *scsi_phase_name(int phase)
{
    return scsi_phases[phase & PHASE_MASK];
}

static inline int lsi_irq_on_rsl(LSIState *s)
{
    return (s->sien0 & LSI_SIST0_RSL) && (s->scid & LSI_SCID_RRE);
}

static lsi_request *get_pending_req(LSIState *s)
{
    lsi_request *p;

    QTAILQ_FOREACH(p, &s->queue, next) {
        if (p->pending || p->complete) {
            return p;
        }
    }
    return NULL;
}

static bool lsi_is_895a(LSIState *s)
{
    return PCI_DEVICE_GET_CLASS(s)->device_id == PCI_DEVICE_ID_LSI_53C895A;
}

static void lsi_abort_script(LSIState *s);
static void lsi_cancel_requests(LSIState *s, uint32_t tag, uint32_t mask);

static void lsi_soft_reset(LSIState *s)
{
    trace_lsi_reset();
    lsi_abort_script(s);
    lsi_cancel_requests(s, 0, 0);
    memset(s->contingent_allegiance, 0, sizeof(s->contingent_allegiance));
    s->carry = 0;

    s->msg_action = LSI_MSG_ACTION_COMMAND;
    s->msg_len = 0;
    s->waiting = LSI_NOWAIT;
    s->dsa = 0;
    s->dnad = 0;
    s->dbc = 0;
    s->temp = 0;
    memset(s->scratch, 0, sizeof(s->scratch));
    s->istat0 = 0;
    s->istat1 = 0;
    s->dcmd = 0x40;
    s->dstat = 0;
    s->dien = 0;
    s->sist0 = 0;
    s->sist1 = 0;
    s->sien0 = 0;
    s->sien1 = 0;
    s->mbox0 = 0;
    s->mbox1 = 0;
    s->dfifo = 0;
    s->ctest2 = LSI_CTEST2_DACK;
    s->ctest3 = 0;
    s->ctest4 = 0;
    s->ctest5 = 0;
    s->ccntl0 = 0;
    s->ccntl1 = 0;
    s->dsp = 0;
    s->dsps = 0;
    s->dmode = 0;
    s->dcntl = 0;
    s->scntl0 = 0xc0;
    s->scntl1 = 0;
    s->scntl2 = 0;
    s->scntl3 = 0;
    s->sstat0 = 0;
    s->sstat1 = 0;
    s->scid = 0;
    s->sxfer = 0;
    s->socl = 0;
    s->sdid = 0;
    s->ssid = 0;
    s->sbcl = 0;
    s->stest1 = 0;
    s->stest2 = 0;
    s->stest3 = 0;
    s->sidl = 0;
    s->stime0 = 0;
    s->respid0 = 0x80;
    s->respid1 = 0;
    s->mmrs = 0;
    s->mmws = 0;
    s->sfs = 0;
    s->drs = 0;
    s->sbms = 0;
    s->dbms = 0;
    s->dnad64 = 0;
    s->pmjad1 = 0;
    s->pmjad2 = 0;
    s->rbc = 0;
    s->ua = 0;
    s->ia = 0;
    s->sbc = 0;
    s->csbc = 0;
    s->sbr = 0;
    s->sfbr = 0;
    s->esa = 0;
    /* The 53C895A's chip type, Fh, sends drivers to CTEST2's PCICIE. */
    s->macntl = lsi_is_895a(s) ? 0xf0 : 0x0f;
    s->gpcntl0 = 0x0f;
    s->gpcntl1 = 0x0f;
    s->gpreg1 = 0;
    s->swide = 0;
    s->stime1 = 0;
    memset(s->sodl, 0, sizeof(s->sodl));
    s->irq_istat0 = 0;
    s->irq_dstat = 0;
    s->irq_sist0 = 0;
    s->irq_sist1 = 0;
    s->stacked_dstat = 0;
    s->stacked_sist0 = 0;
    s->stacked_sist1 = 0;
    s->selecting = false;
    timer_del(s->gen_timer);
    timer_del(s->hth_timer);
    timer_del(s->sel_timer);
    qemu_bh_cancel(s->bus_reset_bh);
    s->bus_reset_scntl1 = 0;
}

static int lsi_dma_40bit(LSIState *s)
{
    if ((s->ccntl1 & LSI_CCNTL1_40BIT) == LSI_CCNTL1_40BIT)
        return 1;
    return 0;
}

static int lsi_dma_ti64bit(LSIState *s)
{
    if ((s->ccntl1 & LSI_CCNTL1_EN64TIBMV) == LSI_CCNTL1_EN64TIBMV)
        return 1;
    return 0;
}

static int lsi_dma_64bit(LSIState *s)
{
    if ((s->ccntl1 & LSI_CCNTL1_EN64DBMV) == LSI_CCNTL1_EN64DBMV)
        return 1;
    return 0;
}

static uint32_t lsi_reg_read(LSIState *s, int offset, int size);
static void lsi_reg_writeb(LSIState *s, int offset, uint8_t val);
static void lsi_execute_script(LSIState *s);
static void lsi_reselect(LSIState *s, lsi_request *p);

static inline void lsi_mem_read(LSIState *s, dma_addr_t addr,
                               void *buf, dma_addr_t len)
{
    if (s->dmode & LSI_DMODE_SIOM) {
        address_space_read(&s->pci_io_as, addr, MEMTXATTRS_UNSPECIFIED,
                           buf, len);
    } else {
        pci_dma_read(PCI_DEVICE(s), addr, buf, len);
    }
}

static inline void lsi_mem_write(LSIState *s, dma_addr_t addr,
                                const void *buf, dma_addr_t len)
{
    if (s->dmode & LSI_DMODE_DIOM) {
        address_space_write(&s->pci_io_as, addr, MEMTXATTRS_UNSPECIFIED,
                            buf, len);
    } else {
        pci_dma_write(PCI_DEVICE(s), addr, buf, len);
    }
}

/*
 * Address bits 63:32 of a SCRIPTS operation come from its selector register;
 * DDAC in CCNTL1 turns dual address cycles off (4-100, 4-104 to 4-106).
 */
static inline dma_addr_t lsi_select_addr(LSIState *s, uint32_t selector,
                                         uint32_t addr)
{
    if (s->ccntl1 & LSI_CCNTL1_DDAC) {
        return addr;
    }
    return addr | ((dma_addr_t)selector << 32);
}

static inline uint32_t read_dword(LSIState *s, dma_addr_t addr)
{
    uint32_t buf;

    pci_dma_read(PCI_DEVICE(s), addr, &buf, 4);
    return cpu_to_le32(buf);
}

/* SCRIPTS and indirect fetches; table indirect fetches use DRS instead. */
static inline uint32_t lsi_fetch_dword(LSIState *s, uint32_t dsp_addr)
{
    return read_dword(s, lsi_select_addr(s, s->sfs, dsp_addr));
}

/*
 * Compose the full 64-bit DMA address for the current data pointer (DNAD),
 * folding in the DAC upper-address bits the same way lsi_do_dma() does, so the
 * command/status/message phases reach above-4 GiB buffers too.
 */
static inline dma_addr_t lsi_dnad_addr(LSIState *s)
{
    /*
     * s->dnad64 holds the upper 32 address bits selected for the *current*
     * block move.  lsi_execute_script() computes it per move honouring
     * EN64DBMV / EN64TIBMV, the SBMS static fallback and DDAC (LSI53C895A
     * technical manual 4-100).  Composing from it directly avoids leaking a
     * stale Dynamic Block Move Selector (DBMS) — which is only meaningful for
     * the 64-bit direct move that loaded it — into an unrelated later
     * transfer (e.g. a 32-bit table-indirect or control move), which would
     * wrongly push a below-4GB transfer above 4GB.
     */
    return s->dnad | ((uint64_t)s->dnad64 << 32);
}

static void lsi_stop_script(LSIState *s)
{
    s->istat1 &= ~LSI_ISTAT1_SRUN;
}

static void lsi_set_irq(LSIState *s, int level)
{
    PCIDevice *d = PCI_DEVICE(s);

    if (s->ext_irq) {
        qemu_set_irq(s->ext_irq, level);
    } else {
        pci_set_irq(d, level);
    }
}

static bool lsi_interrupt_pending(LSIState *s)
{
    return s->istat0 & (LSI_ISTAT0_SIP | LSI_ISTAT0_DIP);
}

/* Update SIP, DIP and IRQ/ from the first level of interrupts. */
static int lsi_update_first_level(LSIState *s)
{
    int level;
    static int last_level;
    uint8_t intf = s->istat0 & LSI_ISTAT0_INTF;

    /* It's unclear whether the DIP/SIP bits should be cleared when the
       Interrupt Status Registers are cleared or when istat0 is read.
       We currently do the formwer, which seems to work.  */
    s->istat0 = deposit32(s->istat0, 0, 1, s->dstat != 0);
    /* A masked nonfatal condition is posted in SIST, but does not set SIP. */
    s->istat0 = deposit32(s->istat0, 1, 1,
                          (s->sist0 & (s->sien0 | ~LSI_SIST0_NONFATAL)) ||
                          (s->sist1 & (s->sien1 | ~LSI_SIST1_NONFATAL)));

    /*
     * Masking an interrupt, or setting SYNC_IRQD, does not deassert an IRQ/
     * that is already asserted (2-47, 4-52); IRQD acts at the pin (2-45).
     */
    if (!(s->istat1 & LSI_ISTAT1_SI)) {
        s->irq_istat0 |= intf;
        s->irq_dstat |= s->dien;
        s->irq_sist0 |= s->sien0;
        s->irq_sist1 |= s->sien1;
    }
    s->irq_istat0 &= intf;
    s->irq_dstat &= s->dstat;
    s->irq_sist0 &= s->sist0;
    s->irq_sist1 &= s->sist1;
    level = (s->irq_istat0 || s->irq_dstat || s->irq_sist0 || s->irq_sist1) &&
            !(s->dcntl & LSI_DCNTL_IRQD);

    if (level != last_level) {
        trace_lsi_update_irq(level, s->dstat, s->sist1, s->sist0);
        last_level = level;
    }
    lsi_set_irq(s, level);
    return level;
}

static void lsi_update_irq(LSIState *s)
{
    int level = lsi_update_first_level(s);

    if (!lsi_interrupt_pending(s) &&
        (s->stacked_dstat || s->stacked_sist0 || s->stacked_sist1)) {
        trace_lsi_update_irq_stacked(s->stacked_dstat, s->stacked_sist1,
                                     s->stacked_sist0);
        /* IRQ/ was deasserted above before it is asserted again (2-47). */
        s->dstat |= s->stacked_dstat;
        s->sist0 |= s->stacked_sist0;
        s->sist1 |= s->stacked_sist1;
        s->stacked_dstat = 0;
        s->stacked_sist0 = 0;
        s->stacked_sist1 = 0;
        level = lsi_update_first_level(s);
    }

    if (!s->current && !level && lsi_irq_on_rsl(s) && !(s->scntl1 & LSI_SCNTL1_CON)) {
        lsi_request *p;

        trace_lsi_update_irq_disconnected();
        p = get_pending_req(s);
        if (p) {
            lsi_reselect(s, p);
        }
    }
}

/* Stop SCRIPTS execution and raise a SCSI interrupt.  */
static void lsi_script_scsi_interrupt(LSIState *s, int stat0, int stat1)
{
    uint32_t mask0;
    uint32_t mask1;

    trace_lsi_script_scsi_interrupt(stat1, stat0, s->sist1, s->sist0);
    if (lsi_interrupt_pending(s)) {
        s->stacked_sist0 |= stat0;
        s->stacked_sist1 |= stat1;
    } else {
        s->sist0 |= stat0;
        s->sist1 |= stat1;
    }
    /* Stop processor on fatal or unmasked interrupt. */
    mask0 = s->sien0 | ~LSI_SIST0_NONFATAL;
    mask1 = s->sien1 | ~LSI_SIST1_NONFATAL;
    if (stat0 & mask0 || stat1 & mask1) {
        lsi_stop_script(s);
    }
    lsi_update_irq(s);
}

/* Stop SCRIPTS execution and raise a DMA interrupt.  */
static void lsi_script_dma_interrupt(LSIState *s, int stat)
{
    trace_lsi_script_dma_interrupt(stat, s->dstat);
    if (lsi_interrupt_pending(s)) {
        s->stacked_dstat |= stat;
    } else {
        s->dstat |= stat;
    }
    lsi_update_irq(s);
    lsi_stop_script(s);
}

static inline void lsi_set_phase(LSIState *s, int phase)
{
    s->sbcl &= ~PHASE_MASK;
    s->sbcl |= phase | LSI_SBCL_REQ;
    s->sstat1 = (s->sstat1 & ~PHASE_MASK) | phase;
}

/*
 * The block move for @move_phase met another phase: jump, or interrupt and
 * return 1 (CCNTL0, 4-98 and 4-99).
 */
static int lsi_phase_mismatch(LSIState *s, int move_phase)
{
    bool data = move_phase == PHASE_DO || move_phase == PHASE_DI;

    if ((s->ccntl0 & LSI_CCNTL0_ENPMJ) &&
        (data || (s->ccntl0 & LSI_CCNTL0_ENNDJ))) {
        if ((s->ccntl0 & LSI_CCNTL0_PMJCTL)) {
            /* I/O, phase bit 0, is clear for a transfer to the target. */
            s->dsp = move_phase & 1 ? s->pmjad2 : s->pmjad1;
        } else {
            s->dsp = (s->scntl2 & LSI_SCNTL2_WSR ? s->pmjad2 : s->pmjad1);
        }
        trace_lsi_bad_phase_jump(s->dsp);
        return 0;
    }
    trace_lsi_bad_phase_interrupt();
    lsi_script_scsi_interrupt(s, LSI_SIST0_MA, 0);
    lsi_stop_script(s);
    return 1;
}

static int lsi_bad_phase(LSIState *s, int out, int new_phase)
{
    int ret = lsi_phase_mismatch(s, out ? PHASE_DO : PHASE_DI);

    lsi_set_phase(s, new_phase);
    return ret;
}

/*
 * What a phase mismatch leaves for the SCRIPTS or the driver: the transferred
 * and the remaining byte count and the next address (4-109 to 4-112).  RBC
 * keeps the upper byte of the instruction or of the table entry.
 */
static void lsi_count_move(LSIState *s, uint32_t count)
{
    s->sbc += count;
    s->rbc = deposit32(s->rbc, 0, 24, extract32(s->rbc, 0, 24) - count);
    s->ua += count;
}

/*
 * The length of timer period @period (4-85 to 4-87) at the clock of the SCSI
 * core, SCLK or its quadrupled or PCI replacement (STEST1) divided by the
 * factor of SCNTL3.  The manual gives minimum times only: 100 us at 20 MHz for
 * period 1.  Linux' sym53c8xx, which measures SCLK with this timer, takes
 * 2^period * 4340 clocks of SCLK at a factor of 3.
 */
static int64_t lsi_timer_ns(LSIState *s, unsigned int period, bool scale)
{
    static const uint8_t twice_factor[8] = { 6, 2, 3, 4, 6, 8, 12, 16 };
    uint32_t hz = LSI_SCLK_HZ;
    uint64_t clocks;

    if (s->stest1 & LSI_STEST1_SCLK) {
        hz = LSI_PCI_CLK_HZ;
    } else if ((s->stest1 & LSI_STEST1_QUAD) == LSI_STEST1_QUAD) {
        hz *= 4;
    }
    clocks = (4340ULL << period) * twice_factor[s->scntl3 & 7];
    if (scale) {
        clocks *= 16;
    }
    if (s->stest3 & LSI_STEST3_TTM) {
        clocks /= LSI_TIMER_TEST_DIVISOR;
    }
    return muldiv64(clocks, NANOSECONDS_PER_SECOND, hz * 6);
}

static void lsi_start_general_timer(LSIState *s)
{
    unsigned int period = s->stime1 & 0xf;

    if (period) {
        timer_mod(s->gen_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                  lsi_timer_ns(s, period, s->stime1 & LSI_STIME1_GENSF));
    }
}

static void lsi_start_handshake_timer(LSIState *s)
{
    unsigned int period = s->stime0 >> 4;

    if (period) {
        timer_mod(s->hth_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                  lsi_timer_ns(s, period, s->stime1 & LSI_STIME1_HTHSF));
    }
}

/* A SACK/ starts the handshake-to-handshake timer again (4-85). */
static void lsi_handshake(LSIState *s)
{
    if (s->scntl1 & LSI_SCNTL1_CON) {
        lsi_start_handshake_timer(s);
    }
}

/* HTHBA starts that timer with SBSY/, before the first handshake (4-87). */
static void lsi_bus_busy(LSIState *s)
{
    s->scntl1 |= LSI_SCNTL1_CON;
    s->sbcl |= LSI_SBCL_BSY;
    if (s->stime1 & LSI_STIME1_HTHBA) {
        lsi_handshake(s);
    }
}

static void lsi_bus_free(LSIState *s)
{
    s->scntl1 &= ~LSI_SCNTL1_CON;
    s->selecting = false;
    timer_del(s->hth_timer);
    timer_del(s->sel_timer);
}

/* With a period of zero the selection goes on until something ends it. */
static void lsi_start_selection_timer(LSIState *s)
{
    unsigned int period = s->stime0 & 0xf;

    if (period) {
        timer_mod(s->sel_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                  lsi_timer_ns(s, period, false) + LSI_SELECTION_ABORT_NS);
    } else {
        timer_del(s->sel_timer);
    }
}

/*
 * TTM starts all three timers (4-94).  The handshake-to-handshake timer needs
 * no target on the bus then, and the selection timer no selection.
 */
static void lsi_change_timer_test(LSIState *s)
{
    bool on = s->stest3 & LSI_STEST3_TTM;

    trace_lsi_timer_test(on);
    if (on) {
        lsi_start_general_timer(s);
        lsi_start_handshake_timer(s);
        lsi_start_selection_timer(s);
        return;
    }
    if (!(s->scntl1 & LSI_SCNTL1_CON)) {
        timer_del(s->hth_timer);
    }
    if (!s->selecting) {
        timer_del(s->sel_timer);
    }
}

/* An abort or a bus reset ends whatever the SCRIPTS wait for. */
static void lsi_abort_script(LSIState *s)
{
    timer_del(s->scripts_timer);
    s->waiting = LSI_NOWAIT;
    lsi_stop_script(s);
}

/*
 * An expired timer stops the SCRIPTS only if its interrupt is enabled or fatal
 * (2-45).  The wait for a command without data goes on: the target still has
 * the bus.
 */
static void lsi_timer_expired(LSIState *s, uint8_t stat1)
{
    lsi_script_scsi_interrupt(s, 0, stat1);
    if (((s->sien1 | ~LSI_SIST1_NONFATAL) & stat1) &&
        s->waiting != LSI_WAIT_COMMAND) {
        lsi_abort_script(s);
    }
}

static void lsi_gen_timer_cb(void *opaque)
{
    lsi_timer_expired(opaque, LSI_SIST1_GEN);
}

static void lsi_hth_timer_cb(void *opaque)
{
    lsi_timer_expired(opaque, LSI_SIST1_HTH);
}

/* Resume SCRIPTS execution after an asynchronous SCSI operation. */
static void lsi_resume_script(LSIState *s)
{
    if (s->selecting) {
        /* Another target's operation: the SCRIPTS still wait for this one. */
        return;
    }
    if (s->waiting == LSI_WAIT_BUS_FREE) {
        s->dsp -= 8;
    }
    if (!(s->istat1 & LSI_ISTAT1_SRUN)) {
        s->waiting = LSI_NOWAIT;
    } else if (s->waiting != LSI_DMA_SCRIPTS) {
        s->waiting = LSI_NOWAIT;
        lsi_execute_script(s);
    } else {
        s->waiting = LSI_NOWAIT;
    }
}

/* The driver starts the SCRIPTS. */
static void lsi_start_script(LSIState *s)
{
    if (s->waiting == LSI_WAIT_COMMAND) {
        s->istat1 |= LSI_ISTAT1_SRUN;
    } else {
        lsi_execute_script(s);
    }
}

static void lsi_disconnect(LSIState *s)
{
    lsi_bus_free(s);
    s->sstat1 &= ~PHASE_MASK;
    s->sbcl = 0;
    s->msg_len = 0;
    s->msg_action = LSI_MSG_ACTION_COMMAND;
    s->command_complete = 0;
}

/* The phase that the target asks for after a message or a command */
static int lsi_next_phase(LSIState *s)
{
    if (s->msg_len) {
        return PHASE_MI;
    }
    if (s->current) {
        return s->current->out ? PHASE_DO : PHASE_DI;
    }
    return s->command_complete == 2 ? PHASE_ST : PHASE_CMD;
}

/*
 * No target answers the selection.  WOA and CON (SCNTL1) report the bus that
 * the arbitration won, while CON (ISTAT0) waits for the target (4-25, 4-50).
 */
static void lsi_select_absent(LSIState *s, uint32_t id, bool atn)
{
    trace_lsi_select_absent(id, s->stime0 & 0xf);
    s->scntl1 |= LSI_SCNTL1_CON;
    s->selecting = true;
    s->sbcl = LSI_SBCL_SEL;
    if (atn) {
        s->socl |= LSI_SOCL_ATN;
        s->sbcl |= LSI_SBCL_ATN;
    }
    lsi_start_selection_timer(s);
}

/* The end of the selection is no expected disconnect: UDC (4-79). */
static void lsi_sel_timer_cb(void *opaque)
{
    LSIState *s = opaque;

    if (!s->selecting) {
        /* The timer test mode */
        lsi_timer_expired(s, LSI_SIST1_STO);
        return;
    }
    trace_lsi_bad_selection(s->sdid);
    lsi_abort_script(s);
    lsi_script_scsi_interrupt(s, LSI_SIST0_UDC, LSI_SIST1_STO);
    s->socl &= ~LSI_SOCL_ATN;
    lsi_disconnect(s);
}

/* Initiate a SCSI layer data transfer.  */
static void lsi_do_dma(LSIState *s)
{
    uint32_t count;
    dma_addr_t addr;
    SCSIRequest *req;
    lsi_request *p = s->current;
    uint8_t *buf;
    bool done;

    if (!p || !p->dma_len) {
        /* Wait until data is available.  */
        trace_lsi_do_dma_unavailable();
        return;
    }

    req = scsi_req_ref(p->req);
    count = MIN(s->dbc, p->dma_len);
    addr = lsi_dnad_addr(s);
    buf = p->dma_buf ?: scsi_req_get_buf(req);

    trace_lsi_do_dma(addr, count);
    lsi_handshake(s);
    if (s->ccntl0 & LSI_CCNTL0_ENPMJ) {
        s->csbc += count;
    }
    if (!p->out && s->sbc == 0) {
        s->sfbr = buf[0];
    }
    s->dnad += count;
    s->dbc -= count;
    lsi_count_move(s, count);
    p->dma_len -= count;
    done = !p->dma_len;
    p->dma_buf = done ? NULL : buf + count;

    /*
     * The move can go to the operating registers and so start another move or
     * end the request: nothing above may depend on the state after it.
     */
    if (p->out) {
        lsi_mem_read(s, addr, buf, count);
    } else {
        lsi_mem_write(s, addr, buf, count);
    }
    if (!p->orphan) {
        if (done) {
            scsi_req_continue(req);
        } else {
            lsi_resume_script(s);
        }
    }
    scsi_req_unref(req);
}


/* The target of the current command leaves the bus and reselects later. */
static void lsi_queue_command(LSIState *s)
{
    lsi_request *p = s->current;

    trace_lsi_queue_command(p->tag);
    QTAILQ_INSERT_TAIL(&s->queue, p, next);
    s->current = NULL;
    p->pending = p->dma_len;
    p->dma_len = 0;
}

/* Queue a byte for a MSG IN phase.  */
static void lsi_add_msg_byte(LSIState *s, uint8_t data)
{
    if (s->msg_len >= LSI_MAX_MSGIN_LEN) {
        trace_lsi_add_msg_byte_error();
    } else {
        trace_lsi_add_msg_byte(data);
        s->msg[s->msg_len++] = data;
    }
}

static void lsi_request_orphan(LSIState *s, lsi_request *p)
{
    p->orphan = true;
    if (p == s->current) {
        s->current = NULL;
    } else {
        QTAILQ_REMOVE(&s->queue, p, next);
    }
    scsi_req_unref(p->req);
}

/* The target of a command that is done goes to the status phase. */
static void lsi_present_status(LSIState *s, lsi_request *p)
{
    s->status = p->req->status;
    s->command_complete = 2;
    if (s->status == CHECK_CONDITION) {
        s->contingent_allegiance[(p->tag >> 8) & 0xf] |=
            1 << (p->req->lun & 7);
    }
    lsi_request_orphan(s, p);
}

/* Perform reselection to continue a command.  The bus must be free. */
static void lsi_reselect(LSIState *s, lsi_request *p)
{
    int id;

    QTAILQ_REMOVE(&s->queue, p, next);
    s->current = p;

    id = (p->tag >> 8) & 0xf;
    s->ssid = id | 0x80;
    /* LSI53C700 Family Compatibility, see LSI53C895A 4-73 */
    if (!(s->dcntl & LSI_DCNTL_COM)) {
        s->sfbr = 1 << (id & 0x7);
    }
    trace_lsi_reselect(id);
    lsi_bus_busy(s);
    lsi_set_phase(s, PHASE_MI);
    s->msg_action = LSI_MSG_ACTION_COMMAND;
    s->msg_len = 0;
    p->dma_len = p->pending;
    p->pending = 0;
    lsi_add_msg_byte(s, 0x80);
    if (p->tag & LSI_TAG_VALID) {
        lsi_add_msg_byte(s, 0x20);
        lsi_add_msg_byte(s, p->tag & 0xff);
    }
    if (p->complete) {
        lsi_present_status(s, p);
    }

    if (lsi_irq_on_rsl(s)) {
        lsi_script_scsi_interrupt(s, LSI_SIST0_RSL, 0);
    }
}

static lsi_request *lsi_find_by_tag(LSIState *s, uint32_t tag, uint32_t mask)
{
    lsi_request *p;

    if (s->current && (s->current->tag & mask) == (tag & mask)) {
        return s->current;
    }
    QTAILQ_FOREACH(p, &s->queue, next) {
        if ((p->tag & mask) == (tag & mask)) {
            return p;
        }
    }

    return NULL;
}

/*
 * scsi_req_cancel() can wait, and other requests can end meanwhile: the search
 * starts again after each one.
 */
static void lsi_cancel_requests(LSIState *s, uint32_t tag, uint32_t mask)
{
    lsi_request *p;

    while ((p = lsi_find_by_tag(s, tag, mask))) {
        if (p->complete) {
            lsi_request_orphan(s, p);
        } else {
            scsi_req_cancel(p->req);
        }
    }
}

static void lsi_free_request(SCSIBus *bus, void *priv)
{
    g_free(priv);
}

static void lsi_request_cancelled(SCSIRequest *req)
{
    LSIState *s = LSI53C895A(req->bus->qbus.parent);
    lsi_request *p = req->hba_private;

    lsi_request_orphan(s, p);
}

/*
 * A disconnected target has data or a status.  It reselects if the SCRIPTS wait
 * for it, or if reselection triggers an IRQ and the bus is free.
 */
static bool lsi_try_reselect(LSIState *s, lsi_request *p)
{
    if (s->current ||
        (s->waiting != LSI_WAIT_RESELECT &&
         (!lsi_irq_on_rsl(s) || (s->scntl1 & LSI_SCNTL1_CON)))) {
        trace_lsi_queue_req(p->tag);
        return false;
    }
    lsi_reselect(s, p);
    return true;
}

static void lsi_end_command(LSIState *s, SCSIRequest *req)
{
    lsi_request *p = req->hba_private;
    int phase = s->sstat1 & PHASE_MASK;
    int stop = 0;

    if (s->sstat0 & LSI_SSTAT0_RST) {
        lsi_request_orphan(s, p);
        return;
    }
    trace_lsi_command_complete(req->status);
    if (p != s->current) {
        p->complete = true;
        if (lsi_try_reselect(s, p) && s->waiting == LSI_WAIT_RESELECT) {
            lsi_resume_script(s);
        }
        return;
    }
    lsi_present_status(s, p);
    if ((s->waiting == LSI_DMA_SCRIPTS ||
         s->waiting == LSI_DMA_IN_PROGRESS) && s->dbc != 0) {
        /* Raise phase mismatch for short transfers.  */
        stop = lsi_bad_phase(s, phase == PHASE_DO, PHASE_ST);
        if (stop) {
            s->waiting = 0;
        }
    } else if (phase != PHASE_MO && phase != PHASE_MI) {
        lsi_set_phase(s, PHASE_ST);
    }

    if (!stop) {
        lsi_resume_script(s);
    }
}

 /* Callback to indicate that the SCSI layer has completed a command.  */
static void lsi_command_complete(SCSIRequest *req, size_t resid)
{
    LSIState *s = LSI53C895A(req->bus->qbus.parent);

    s->scsi_callbacks++;
    lsi_end_command(s, req);
    s->scsi_callbacks--;
}

static void lsi_continue_command(LSIState *s, SCSIRequest *req, uint32_t len)
{
    lsi_request *p = req->hba_private;

    assert(!p->orphan);
    if (s->sstat0 & LSI_SSTAT0_RST) {
        return;
    }
    if (p != s->current) {
        p->pending = len;
        if (!lsi_try_reselect(s, p)) {
            return;
        }
    }

    /* host adapter (re)connected */
    trace_lsi_transfer_data(req->tag, len);
    p->dma_len = len;
    s->command_complete = 1;
    switch (s->waiting) {
    case LSI_DMA_SCRIPTS:
    case LSI_DMA_IN_PROGRESS:
        if (s->dbc) {
            lsi_do_dma(s);
            break;
        }
        /* fall through */
    case LSI_WAIT_RESELECT:
    case LSI_WAIT_SCRIPTS:
        lsi_resume_script(s);
        break;
    }
}

 /* Callback to indicate that the SCSI layer has completed a transfer.  */
static void lsi_transfer_data(SCSIRequest *req, uint32_t len)
{
    LSIState *s = LSI53C895A(req->bus->qbus.parent);

    s->scsi_callbacks++;
    lsi_continue_command(s, req, len);
    s->scsi_callbacks--;
}

static int32_t lsi_overlapped_send(SCSIRequest *req, uint8_t *buf)
{
    scsi_req_complete(req, CHECK_CONDITION);
    return 0;
}

static const SCSIReqOps lsi_overlapped_ops = {
    .size         = sizeof(SCSIRequest),
    .send_command = lsi_overlapped_send,
};

/*
 * An initiator has one command without a tag at a logical unit, or commands
 * with different tags.  Only a contingent allegiance condition lets it add one
 * without a tag, to get the sense data (Seagate SCSI Interface Product Manual,
 * Volume 2, 77738479 Rev. J, sections 4.6.2 and 4.10).
 */
static bool lsi_command_overlaps(LSIState *s, bool allegiance,
                                 SCSISense *sense)
{
    bool tagged = s->select_tag & LSI_TAG_VALID;
    lsi_request *p;

    *sense = sense_code_OVERLAPPED_COMMANDS;
    QTAILQ_FOREACH(p, &s->queue, next) {
        if (((p->tag ^ s->select_tag) & 0xf00) ||
            p->req->lun != s->current_lun) {
            continue;
        }
        if (p->tag == s->select_tag) {
            if (tagged) {
                /* TAGGED OVERLAPPED COMMANDS */
                sense->asc = 0x4d;
                sense->ascq = s->select_tag & 0xff;
            }
            return true;
        }
        if (tagged ? !(p->tag & LSI_TAG_VALID) : !allegiance) {
            return true;
        }
    }
    return false;
}

static bool lsi_target_queue_full(LSIState *s, uint32_t id)
{
    unsigned int commands = 0;
    lsi_request *p;

    QTAILQ_FOREACH(p, &s->queue, next) {
        commands += ((p->tag >> 8) & 0xf) == id;
    }
    return commands >= LSI_TARGET_QUEUE_DEPTH;
}

static void lsi_do_command(LSIState *s)
{
    SCSIDevice *dev;
    SCSIRequest *req;
    SCSISense sense;
    lsi_request *p;
    uint8_t buf[16];
    uint32_t id;
    bool allegiance;
    bool overlaps;
    int n;

    trace_lsi_do_command(s->dbc);
    lsi_handshake(s);
    if (s->dbc > 16)
        s->dbc = 16;
    pci_dma_read(PCI_DEVICE(s), lsi_dnad_addr(s), buf, s->dbc);
    lsi_count_move(s, s->dbc);
    if (s->current) {
        /* The move read SIST0, and that let another target reselect. */
        return;
    }
    s->command_complete = 0;

    id = (s->select_tag >> 8) & 0xf;
    dev = scsi_device_find(&s->bus, 0, id, s->current_lun);
    if (!dev) {
        /* The target went away after it answered the selection. */
        lsi_script_scsi_interrupt(s, LSI_SIST0_UDC, 0);
        lsi_disconnect(s);
        return;
    }

    allegiance = s->contingent_allegiance[id] & (1 << s->current_lun);
    s->contingent_allegiance[id] &= ~(1 << s->current_lun);
    overlaps = lsi_command_overlaps(s, allegiance, &sense);
    if (overlaps) {
        trace_lsi_do_command_overlapped(s->select_tag);
        lsi_cancel_requests(s, s->select_tag, 0x0000ff00);
        if (s->current) {
            /* Another target reselected meanwhile. */
            return;
        }
    }
    if (lsi_target_queue_full(s, id)) {
        trace_lsi_do_command_queue_full(s->select_tag);
        s->status = TASK_SET_FULL;
        s->command_complete = 2;
        lsi_set_phase(s, PHASE_ST);
        return;
    }
    if (!overlaps && (s->select_tag & LSI_TAG_VALID) &&
        !s->select_disconnect) {
        /* A drive cannot queue it (Seagate 77738479 rev. J, 4.7.2). */
        s->status = BUSY;
        s->command_complete = 2;
        lsi_set_phase(s, PHASE_ST);
        return;
    }

    p = g_new0(lsi_request, 1);
    p->tag = s->select_tag;
    if (overlaps) {
        p->req = scsi_req_alloc(&lsi_overlapped_ops, dev, p->tag,
                                s->current_lun, p);
        scsi_req_build_sense(p->req, sense);
    } else {
        p->req = scsi_req_new(dev, p->tag, s->current_lun, buf, s->dbc, p);
        /* The queue waits while the initiator gets the sense data. */
        p->req->attribute = allegiance && !(s->select_tag & LSI_TAG_VALID) ?
                            SCSI_TASK_HEAD_OF_QUEUE : s->select_attribute;
    }
    s->current = p;

    /* The SCRIPTS can end this command and start the next one meanwhile. */
    req = scsi_req_ref(p->req);
    n = scsi_req_enqueue(req);
    if (n) {
        p->out = n < 0;
        lsi_set_phase(s, lsi_next_phase(s));
        scsi_req_continue(req);
    }
    if (p == s->current && !s->command_complete) {
        if (n || req->held) {
            /*
             * The IDENTIFY message can forbid the target to disconnect
             * (Seagate 77738479 rev. J, 3.5.3.1), and a target need not do it
             * while it prepares data: lsi_do_dma() then waits for the
             * callback of the SCSI layer.  But commands that wait for the bus
             * can hold this one.
             */
            if ((s->select_disconnect && s->disconnect_on_data_wait) ||
                req->held) {
                /* Command did not complete immediately so disconnect.  */
                lsi_add_msg_byte(s, 2); /* SAVE DATA POINTER */
                lsi_add_msg_byte(s, 4); /* DISCONNECT */
                /* wait data */
                lsi_set_phase(s, PHASE_MI);
                s->msg_action = LSI_MSG_ACTION_DISCONNECT;
                lsi_queue_command(s);
            }
        } else {
            /* Stop SCRIPTS until the no-data command completes. */
            lsi_set_phase(s, PHASE_DI);
            s->waiting = LSI_WAIT_COMMAND;
        }
    }
    scsi_req_unref(req);
}

/* The write to memory, which can go to the operating registers, comes last. */
static void lsi_do_status(LSIState *s)
{
    uint8_t status = s->status;
    dma_addr_t addr = lsi_dnad_addr(s);

    trace_lsi_do_status(s->dbc, status);
    lsi_handshake(s);
    if (s->dbc != 1) {
        trace_lsi_do_status_error();
    }
    s->dbc = 1;
    s->sfbr = status;
    lsi_count_move(s, 1);
    s->command_complete = 0;
    s->msg_action = LSI_MSG_ACTION_DISCONNECT;
    lsi_add_msg_byte(s, 0); /* COMMAND COMPLETE */
    lsi_set_phase(s, PHASE_MI);
    pci_dma_write(PCI_DEVICE(s), addr, &status, 1);
}

/* The write to memory, which can go to the operating registers, comes last. */
static void lsi_do_msgin(LSIState *s)
{
    uint8_t buf[LSI_MAX_MSGIN_LEN];
    uint32_t len = MIN(s->msg_len, s->dbc);
    dma_addr_t addr = lsi_dnad_addr(s);

    trace_lsi_do_msgin(s->dbc, s->msg_len);
    lsi_handshake(s);
    s->sfbr = s->msg[0];
    if (len) {
        memcpy(buf, s->msg, len);
        lsi_count_move(s, len);
        /* Linux drivers rely on the last byte being in the SIDL.  */
        s->sidl = s->msg[len - 1];
        s->msg_len -= len;
        memmove(s->msg, s->msg + len, s->msg_len);
    }

    if (!s->msg_len && s->msg_action == LSI_MSG_ACTION_DISCONNECT) {
        lsi_disconnect(s);
    } else {
        lsi_set_phase(s, lsi_next_phase(s));
    }
    pci_dma_write(PCI_DEVICE(s), addr, buf, len);
}

/* Read the next byte during a MSGOUT phase.  */
static uint8_t lsi_get_msgbyte(LSIState *s)
{
    uint8_t data;
    pci_dma_read(PCI_DEVICE(s), lsi_dnad_addr(s), &data, 1);
    lsi_count_move(s, 1);
    s->dnad++;
    s->dbc--;
    return data;
}

static void lsi_do_msgout(LSIState *s)
{
    uint8_t msg;
    int len;
    uint32_t current_tag = s->current ? s->current->tag : s->select_tag;
    lsi_request *p;

    trace_lsi_do_msgout(s->dbc);
    lsi_handshake(s);
    while (s->dbc) {
        msg = lsi_get_msgbyte(s);

        switch (msg) {
        case 0x04:
            trace_lsi_do_msgout_disconnect();
            if (s->current) {
                lsi_queue_command(s);
            }
            goto disconnect;
        case 0x08:
            trace_lsi_do_msgout_noop();
            break;
        case 0x01:
            if (s->dbc < 2) {
                goto bad;
            }
            len = lsi_get_msgbyte(s);
            msg = lsi_get_msgbyte(s);
            trace_lsi_do_msgout_extended(msg, len);
            switch (msg) {
            case 1: /* SDTR */
            {
                uint8_t period, offset;

                if (len != 3 || s->dbc < 2) {
                    goto bad;
                }

                period = lsi_get_msgbyte(s);
                offset = lsi_get_msgbyte(s);
                if (offset > 31) {
                    offset = 31;
                }
                if (!period) {
                    offset = 0;
                }

                lsi_add_msg_byte(s, 0x01);
                lsi_add_msg_byte(s, 0x03);
                lsi_add_msg_byte(s, 0x01);
                lsi_add_msg_byte(s, period);
                lsi_add_msg_byte(s, offset);
                break;
            }
            case 3: /* WDTR */
            {
                uint8_t width;

                if (len != 2 || s->dbc < 1) {
                    goto bad;
                }

                width = lsi_get_msgbyte(s);
                if (width > 1) {
                    width = 1;
                }

                lsi_add_msg_byte(s, 0x01);
                lsi_add_msg_byte(s, 0x02);
                lsi_add_msg_byte(s, 0x03);
                lsi_add_msg_byte(s, width);
                break;
            }
            case 4: /* PPR */
            {
                uint8_t period, offset, width;

                if (len != 6 || s->dbc < 5) {
                    goto bad;
                }

                period = lsi_get_msgbyte(s);
                lsi_get_msgbyte(s); /* flags */
                offset = lsi_get_msgbyte(s);
                width = lsi_get_msgbyte(s);
                lsi_get_msgbyte(s); /* options */

                if (offset > 31) {
                    offset = 31;
                }
                if (width > 1) {
                    width = 1;
                }
                if (!period) {
                    offset = 0;
                }

                lsi_add_msg_byte(s, 0x01);
                lsi_add_msg_byte(s, 0x06);
                lsi_add_msg_byte(s, 0x04);
                lsi_add_msg_byte(s, period);
                lsi_add_msg_byte(s, 0x00); /* flags */
                lsi_add_msg_byte(s, offset);
                lsi_add_msg_byte(s, width);
                lsi_add_msg_byte(s, 0x00); /* options */
                break;
            }
            default:
                goto bad;
            }
            break;
        case 0x20: /* SIMPLE queue */
        case 0x21: /* HEAD of queue */
        case 0x22: /* ORDERED queue */
            if (!s->dbc) {
                goto bad;
            }
            s->select_attribute = msg == 0x20 ? SCSI_TASK_SIMPLE :
                                  msg == 0x21 ? SCSI_TASK_HEAD_OF_QUEUE :
                                  SCSI_TASK_ORDERED;
            s->select_tag &= ~0xff;
            s->select_tag |= lsi_get_msgbyte(s) | LSI_TAG_VALID;
            trace_lsi_do_msgout_queue_tag(msg, s->select_tag & 0xff);
            break;
        case 0x0d:
            /* The ABORT TAG message clears the current I/O process only. */
            p = s->current ?: lsi_find_by_tag(s, s->select_tag, UINT32_MAX);
            trace_lsi_do_msgout_abort(p ? p->tag : s->select_tag);
            if (p) {
                lsi_cancel_requests(s, p->tag, UINT32_MAX);
            }
            goto disconnect;
        case 0x06:
        case 0x0e:
        case 0x0c:
            /* The ABORT message clears all I/O processes for the selecting
               initiator on the specified logical unit of the target. */
            if (msg == 0x06) {
                trace_lsi_do_msgout_abort(current_tag);
            }
            /* The CLEAR QUEUE message clears all I/O processes for all
               initiators on the specified logical unit of the target. */
            if (msg == 0x0e) {
                trace_lsi_do_msgout_clearqueue(current_tag);
            }
            /* The BUS DEVICE RESET message clears all I/O processes for all
               initiators on all logical units of the target. */
            if (msg == 0x0c) {
                trace_lsi_do_msgout_busdevicereset(current_tag);
            }

            /* As the current implemented devices scsi_disk and scsi_generic
               only support one LUN, we don't need to keep track of LUNs.
               Clearing I/O processes for other initiators could be possible
               for scsi_generic by sending a SG_SCSI_RESET to the /dev/sgX
               device, but this is currently not implemented (and seems not
               to be really necessary). So let's simply clear all queued
               commands for the current device: */
            lsi_cancel_requests(s, current_tag, 0x0000ff00);
            goto disconnect;
        default:
            if ((msg & 0x80) == 0) {
                goto bad;
            }
            s->current_lun = msg & 7;
            s->select_disconnect = msg & 0x40;
            trace_lsi_do_msgout_select(s->current_lun);
            break;
        }
    }
    /* The final handshake of the block move deasserts SATN/ (5-11). */
    s->socl &= ~LSI_SOCL_ATN;
    s->sbcl &= ~LSI_SBCL_ATN;
    lsi_set_phase(s, lsi_next_phase(s));
    return;
disconnect:
    if (s->dbc) {
        lsi_script_scsi_interrupt(s, LSI_SIST0_UDC, 0);
    }
    lsi_disconnect(s);
    return;
bad:
    qemu_log_mask(LOG_UNIMP, "Unimplemented message 0x%02x\n", msg);
    lsi_set_phase(s, PHASE_MI);
    lsi_add_msg_byte(s, 7); /* MESSAGE REJECT */
}

#define LSI_BUF_SIZE 4096
static void lsi_memcpy(LSIState *s, dma_addr_t dest, dma_addr_t src, int count)
{
    int n;
    QEMU_UNINITIALIZED uint8_t buf[LSI_BUF_SIZE];

    trace_lsi_memcpy(dest, src, count);
    while (count) {
        n = (count > LSI_BUF_SIZE) ? LSI_BUF_SIZE : count;
        lsi_mem_read(s, src, buf, n);
        lsi_mem_write(s, dest, buf, n);
        src += n;
        dest += n;
        count -= n;
    }
}

static void lsi_wait_reselect(LSIState *s)
{
    lsi_request *p;

    trace_lsi_wait_reselect();

    /* A target that reselected with a status has no request any more. */
    if (s->current || s->command_complete == 2) {
        return;
    }
    p = get_pending_req(s);
    if (p) {
        lsi_reselect(s, p);
    } else {
        s->waiting = LSI_WAIT_RESELECT;
    }
}

/*
 * The SCRIPTS go on after the arbitration, up to the first instruction that
 * needs a response from the target (5-16).
 */
static void lsi_wait_selection(LSIState *s)
{
    trace_lsi_wait_selection(s->dsp);
    s->waiting = LSI_WAIT_SELECTION;
}

static void lsi_scripts_timer_start(LSIState *s)
{
    trace_lsi_scripts_timer_start();
    timer_mod(s->scripts_timer, qemu_clock_get_us(QEMU_CLOCK_VIRTUAL) + 500);
}

/* Load and Store must not address the operating registers. */
static bool lsi_is_own_register(LSIState *s, dma_addr_t addr)
{
    pcibus_t bar = pci_get_bar_addr(PCI_DEVICE(s), 1);

    return bar != PCI_BAR_UNMAPPED && !(s->dmode & LSI_DMODE_SIOM) &&
           addr >= bar && addr - bar < memory_region_size(&s->mmio_io);
}

static void lsi_execute_script(LSIState *s)
{
    PCIDevice *pci_dev = PCI_DEVICE(s);
    uint32_t insn;
    uint32_t addr, addr_high;
    int opcode;
    int insn_processed = 0;
    bool illegal;
    static int reentrancy_level;

    if (s->waiting == LSI_WAIT_SCRIPTS) {
        timer_del(s->scripts_timer);
        s->waiting = LSI_NOWAIT;
    }

    object_ref(s);
    reentrancy_level++;

    s->istat1 |= LSI_ISTAT1_SRUN;
again:
    /*
     * Some windows drivers make the device spin waiting for a memory location
     * to change. If we have executed more than LSI_MAX_INSN instructions then
     * assume this is the case and start a timer. Until the timer fires, the
     * host CPU has a chance to run and change the memory location.
     *
     * Another issue (CVE-2023-0330) can occur if the script is programmed to
     * trigger itself again and again. Avoid this problem by stopping after
     * being called multiple times in a reentrant way (8 is an arbitrary value
     * which should be enough for all valid use cases).
     */
    if (++insn_processed > LSI_MAX_INSN || reentrancy_level > 8) {
        s->waiting = LSI_WAIT_SCRIPTS;
        lsi_scripts_timer_start(s);
        reentrancy_level--;
        object_unref(s);
        return;
    }
    insn = lsi_fetch_dword(s, s->dsp);
    if (!insn) {
        /* If we receive an empty opcode increment the DSP by 4 bytes
           instead of 8 and execute the next opcode at that location */
        s->dsp += 4;
        goto again;
    }
    addr = lsi_fetch_dword(s, s->dsp + 4);
    addr_high = 0;
    trace_lsi_execute_script(s->dsp, insn, addr);
    s->dsps = addr;
    s->dcmd = insn >> 24;
    s->dsp += 8;
    illegal = false;
    switch (insn >> 30) {
    case 0: /* Block move.  */
        s->dbc = insn & 0xffffff;
        s->rbc = insn;
        s->ia = s->dsp - 8;
        s->esa = s->ia;
        if (insn & (1 << 29)) {
            /* Indirect addressing.  */
            addr = lsi_fetch_dword(s, addr);
            /*
             * An indirect move carries no per-move upper address dword, so
             * bits [63:32] come from the static selector (or none under DDAC).
             */
            addr_high = s->sbms;
        } else if (insn & (1 << 28)) {
            uint32_t buf[2];
            int32_t offset;
            /* Table indirect addressing.  */

            /* 32-bit Table indirect */
            offset = sextract32(addr, 0, 24);
            s->esa = s->dsa + offset;
            pci_dma_read(pci_dev, lsi_select_addr(s, s->drs, s->esa), buf, 8);
            /* byte count is stored in bits 0:23 only */
            s->dbc = cpu_to_le32(buf[0]) & 0xffffff;
            s->rbc = cpu_to_le32(buf[0]);
            addr = cpu_to_le32(buf[1]);

            /* 40-bit DMA, upper addr bits [39:32] stored in first DWORD of
             * table, bits [31:24] */
            if (lsi_dma_40bit(s))
                addr_high = cpu_to_le32(buf[0]) >> 24;
            else if (lsi_dma_ti64bit(s)) {
                int selector = (cpu_to_le32(buf[0]) >> 24) & 0x1f;
                switch (selector) {
                case 0 ... 0x0f:
                    /* offset index into scratch registers since
                     * TI64 mode can use registers C to R */
                    addr_high = s->scratch[2 + selector];
                    break;
                case 0x10:
                    addr_high = s->mmrs;
                    break;
                case 0x11:
                    addr_high = s->mmws;
                    break;
                case 0x12:
                    addr_high = s->sfs;
                    break;
                case 0x13:
                    addr_high = s->drs;
                    break;
                case 0x14:
                    addr_high = s->sbms;
                    break;
                case 0x15:
                    addr_high = s->dbms;
                    break;
                default:
                    qemu_log_mask(LOG_GUEST_ERROR,
                          "lsi_scsi: Illegal selector specified (0x%x > 0x15) "
                          "for 64-bit DMA block move", selector);
                    /* The interrupt comes above 16h only (4-42). */
                    illegal = selector > 0x16;
                    break;
                }
            } else {
                /*
                 * EN64TIBMV clear: table indirect BMOVs take bits [63:32]
                 * from the Static Block Move Selector (LSI53C895A 4-100).
                 */
                addr_high = s->sbms;
            }
        } else if (lsi_dma_64bit(s)) {
            /* fetch a 3rd dword if 64-bit direct move is enabled and
               only if we're not doing table indirect or indirect addressing */
            s->dbms = lsi_fetch_dword(s, s->dsp);
            s->dsp += 4;
            s->ia = s->dsp - 12;
            /*
             * EN64DBMV: this direct move's upper 32 bits come from the
             * Dynamic Block Move Selector just loaded from the instruction.
             */
            addr_high = s->dbms;
        } else {
            /*
             * Plain 32-bit direct BMOV (EN64DBMV clear): bits [63:32] come
             * from the Static Block Move Selector, never a stale dynamic one.
             */
            addr_high = s->sbms;
        }
        /* DDAC disables all dual-address cycles: force a 32-bit address. */
        if (s->ccntl1 & LSI_CCNTL1_DDAC) {
            addr_high = 0;
        }
        s->dnad = addr;
        s->dnad64 = addr_high;
        s->sbc = 0;
        s->ua = addr;
        if (illegal || s->dbc == 0) {
            lsi_script_dma_interrupt(s, LSI_DSTAT_IID);
            break;
        }
        if (s->selecting) {
            lsi_wait_selection(s);
            break;
        }
        if ((s->sstat1 & PHASE_MASK) != ((insn >> 24) & 7)) {
            trace_lsi_execute_script_blockmove_badphase(
                    scsi_phase_name(s->sstat1),
                    scsi_phase_name(insn >> 24));
            lsi_phase_mismatch(s, (insn >> 24) & 7);
            break;
        }
        switch (s->sstat1 & 0x7) {
        case PHASE_DO:
        case PHASE_DI:
            s->waiting = LSI_DMA_SCRIPTS;
            lsi_do_dma(s);
            if (s->waiting == LSI_DMA_SCRIPTS) {
                s->waiting = LSI_DMA_IN_PROGRESS;
            }
            break;
        case PHASE_CMD:
            lsi_do_command(s);
            break;
        case PHASE_ST:
            lsi_do_status(s);
            break;
        case PHASE_MO:
            lsi_do_msgout(s);
            break;
        case PHASE_MI:
            lsi_do_msgin(s);
            break;
        default:
            qemu_log_mask(LOG_UNIMP, "lsi_scsi: Unimplemented phase %s\n",
                          scsi_phase_name(s->sstat1));
        }
        s->dfifo = s->dbc & 0xff;
        s->ctest5 = (s->ctest5 & 0xfc) | ((s->dbc >> 8) & 3);
        break;

    case 1: /* IO or Read/Write instruction.  */
        opcode = (insn >> 27) & 7;
        if (opcode < 5) {
            uint32_t id;

            if (opcode != 0 && (insn & (1 << 24))) {
                /* Only Select can assert SATN/ (4-42). */
                lsi_script_dma_interrupt(s, LSI_DSTAT_IID);
                break;
            }
            if (insn & (1 << 25)) {
                id = read_dword(s, lsi_select_addr(s, s->drs, s->dsa +
                                                   sextract32(insn, 0, 24)));
                if (opcode == 0) {
                    /* The entry also holds SCNTL3 and SXFER (5-18). */
                    s->scntl3 = id >> 24;
                    s->sxfer = id >> 8;
                }
            } else {
                id = insn;
            }
            id = (id >> 16) & 0xf;
            if (insn & (1 << 26)) {
                addr = s->dsp + sextract32(addr, 0, 24);
            }
            s->dnad = addr;
            if (s->selecting && opcode < 3) {
                lsi_wait_selection(s);
                break;
            }
            switch (opcode) {
            case 0: /* Select */
                s->sdid = id;
                if (s->scntl1 & LSI_SCNTL1_CON) {
                    trace_lsi_execute_script_io_alreadyreselected();
                    s->dsp = s->dnad;
                    break;
                }
                if (s->current) {
                    /* The CPU cleared CON, but the target has the bus. */
                    s->waiting = LSI_WAIT_BUS_FREE;
                    break;
                }
                s->sstat0 |= LSI_SSTAT0_WOA;
                s->scntl1 &= ~LSI_SCNTL1_IARB;
                lsi_disconnect(s);
                if ((s->sstat0 & LSI_SSTAT0_RST) ||
                    !scsi_device_find(&s->bus, 0, id, 0)) {
                    lsi_select_absent(s, id, insn & (1 << 24));
                    break;
                }
                trace_lsi_execute_script_io_selected(id,
                                             insn & (1 << 24) ? " ATN" : "");
                /* ??? Linux drivers complain when this is set.  Maybe
                   it only applies in low-level mode (unimplemented).
                lsi_script_scsi_interrupt(s, LSI_SIST0_CMP, 0); */
                s->select_tag = id << 8;
                s->select_attribute = SCSI_TASK_SIMPLE;
                s->select_disconnect = false;
                lsi_bus_busy(s);
                if (insn & (1 << 24)) {
                    s->socl |= LSI_SOCL_ATN;
                    s->sbcl |= LSI_SBCL_ATN;
                }
                lsi_set_phase(s, PHASE_MO);
                s->waiting = LSI_NOWAIT;
                break;
            case 1: /* Disconnect */
                trace_lsi_execute_script_io_disconnect();
                lsi_bus_free(s);
                /* FIXME: this is not entirely correct; the target need not ask
                 * for reselection until it has to send data, while here we force a
                 * reselection as soon as the bus is free.  The correct flow would
                 * reselect before lsi_transfer_data and disconnect as soon as
                 * DMA ends.
                 */
                if (!s->current) {
                    lsi_request *p = get_pending_req(s);
                    if (p) {
                        lsi_reselect(s, p);
                    }
                }
                break;
            case 2: /* Wait Reselect */
                if (s->istat0 & LSI_ISTAT0_SIGP) {
                    s->dsp = s->dnad;
                } else if (!lsi_irq_on_rsl(s)) {
                        lsi_wait_reselect(s);
                }
                break;
            case 3: /* Set */
                trace_lsi_execute_script_io_set(
                        insn & (1 << 3) ? " ATN" : "",
                        insn & (1 << 6) ? " ACK" : "",
                        insn & (1 << 9) ? " TM" : "",
                        insn & (1 << 10) ? " CC" : "");
                if (insn & (1 << 3)) {
                    s->socl |= LSI_SOCL_ATN;
                    s->sbcl |= LSI_SBCL_ATN;
                    if (s->sbcl & LSI_SBCL_BSY) {
                        lsi_set_phase(s, PHASE_MO);
                    }
                }

                if (insn & (1 << 6)) {
                    s->sbcl |= LSI_SBCL_ACK;
                }

                if (insn & (1 << 9)) {
                    qemu_log_mask(LOG_UNIMP,
                        "lsi_scsi: Target mode not implemented\n");
                }
                if (insn & (1 << 10))
                    s->carry = 1;
                break;
            case 4: /* Clear */
                trace_lsi_execute_script_io_clear(
                        insn & (1 << 3) ? " ATN" : "",
                        insn & (1 << 6) ? " ACK" : "",
                        insn & (1 << 9) ? " TM" : "",
                        insn & (1 << 10) ? " CC" : "");
                if (insn & (1 << 3)) {
                    s->socl &= ~LSI_SOCL_ATN;
                    s->sbcl &= ~LSI_SBCL_ATN;
                }

                if (insn & (1 << 6)) {
                    s->sbcl &= ~LSI_SBCL_ACK;
                }

                if (insn & (1 << 10))
                    s->carry = 0;
                break;
            }
        } else {
            uint8_t op0;
            uint8_t op1;
            uint8_t data8;
            int reg;
            int operator;

            static const char *opcode_names[3] =
                {"Write", "Read", "Read-Modify-Write"};
            static const char *operator_names[8] =
                {"MOV", "SHL", "OR", "XOR", "AND", "SHR", "ADD", "ADC"};

            reg = ((insn >> 16) & 0x7f) | (insn & 0x80);
            data8 = (insn >> 8) & 0xff;
            opcode = (insn >> 27) & 7;
            operator = (insn >> 24) & 7;
            trace_lsi_execute_script_io_opcode(
                    opcode_names[opcode - 5], reg,
                    operator_names[operator], data8, s->sfbr,
                    (insn & (1 << 23)) ? " SFBR" : "");
            op0 = op1 = 0;
            switch (opcode) {
            case 5: /* From SFBR */
                op0 = s->sfbr;
                op1 = data8;
                break;
            case 6: /* To SFBR */
                if (operator)
                    op0 = lsi_reg_read(s, reg, 1);
                op1 = data8;
                break;
            case 7: /* Read-modify-write */
                if (operator)
                    op0 = lsi_reg_read(s, reg, 1);
                if (insn & (1 << 23)) {
                    op1 = s->sfbr;
                } else {
                    op1 = data8;
                }
                break;
            }

            switch (operator) {
            case 0: /* move */
                op0 = op1;
                break;
            case 1: /* Shift left */
                op1 = op0 >> 7;
                op0 = (op0 << 1) | s->carry;
                s->carry = op1;
                break;
            case 2: /* OR */
                op0 |= op1;
                break;
            case 3: /* XOR */
                op0 ^= op1;
                break;
            case 4: /* AND */
                op0 &= op1;
                break;
            case 5: /* SHR */
                op1 = op0 & 1;
                op0 = (op0 >> 1) | (s->carry << 7);
                s->carry = op1;
                break;
            case 6: /* ADD */
                op0 += op1;
                s->carry = op0 < op1;
                break;
            case 7: /* ADC */
                op0 += op1 + s->carry;
                if (s->carry)
                    s->carry = op0 <= op1;
                else
                    s->carry = op0 < op1;
                break;
            }

            switch (opcode) {
            case 5: /* From SFBR */
            case 7: /* Read-modify-write */
                lsi_reg_writeb(s, reg, op0);
                break;
            case 6: /* To SFBR */
                s->sfbr = op0;
                break;
            }
        }
        break;

    case 2: /* Transfer Control.  */
        {
            int cond;
            int jmp;

            if ((insn & (1 << 29)) || (insn & (1 << 22)) ||
                ((insn & (1 << 21)) && (insn & (3 << 17)))) {
                /* Reserved opcode or bit, or carry with a compare (4-42) */
                trace_lsi_execute_script_tc_illegal();
                lsi_script_dma_interrupt(s, LSI_DSTAT_IID);
                break;
            }
            if ((insn & 0x002e0000) == 0) {
                trace_lsi_execute_script_tc_nop();
                break;
            }
            if (s->selecting && (insn & (1 << 16))) {
                lsi_wait_selection(s);
                break;
            }
            cond = jmp = (insn & (1 << 19)) != 0;
            if (cond == jmp && (insn & (1 << 21))) {
                trace_lsi_execute_script_tc_compc(s->carry == jmp);
                cond = s->carry != 0;
            }
            if (cond == jmp && (insn & (1 << 17))) {
                trace_lsi_execute_script_tc_compp(scsi_phase_name(s->sstat1),
                        jmp ? '=' : '!', scsi_phase_name(insn >> 24));
                cond = (s->sstat1 & PHASE_MASK) == ((insn >> 24) & 7);
            }
            if (cond == jmp && (insn & (1 << 18))) {
                uint8_t mask;

                mask = (~insn >> 8) & 0xff;
                trace_lsi_execute_script_tc_compd(
                        s->sfbr, mask, jmp ? '=' : '!', insn & mask);
                cond = (s->sfbr & mask) == (insn & mask);
            }
            if (cond == jmp) {
                if (insn & (1 << 23)) {
                    /* Relative address.  */
                    addr = s->dsp + sextract32(addr, 0, 24);
                }
                switch ((insn >> 27) & 7) {
                case 0: /* Jump */
                    trace_lsi_execute_script_tc_jump(addr);
                    s->adder = addr;
                    s->dsp = addr;
                    break;
                case 1: /* Call */
                    trace_lsi_execute_script_tc_call(addr);
                    s->temp = s->dsp;
                    s->dsp = addr;
                    break;
                case 2: /* Return */
                    trace_lsi_execute_script_tc_return(s->temp);
                    s->dsp = s->temp;
                    break;
                case 3: /* Interrupt */
                    trace_lsi_execute_script_tc_interrupt(s->dsps);
                    if ((insn & (1 << 20)) != 0) {
                        s->istat0 |= LSI_ISTAT0_INTF;
                        lsi_update_irq(s);
                    } else {
                        lsi_script_dma_interrupt(s, LSI_DSTAT_SIR);
                    }
                    break;
                }
            } else {
                trace_lsi_execute_script_tc_cc_failed();
            }
        }
        break;

    case 3:
        if ((insn & (1 << 29)) == 0) {
            /* Memory move.  */
            uint32_t dest;
            dma_addr_t src64, dest64;
            /* ??? The docs imply the destination address is loaded into
               the TEMP register.  However the Linux drivers rely on
               the value being presrved.  */
            dest = lsi_fetch_dword(s, s->dsp);
            s->dsp += 4;
            if ((insn & 0x1e000000) || ((addr ^ dest) & 3)) {
                /* Reserved bits, or different alignment (5-32, 5-33) */
                lsi_script_dma_interrupt(s, LSI_DSTAT_IID);
                break;
            }
            /*
             * A 64-bit MOVE MEMORY takes bits [63:32] of the source from the
             * Memory Move Read Selector (MMRS) and of the destination from the
             * Memory Move Write Selector (MMWS); DDAC forces a 32-bit address
             * (LSI53C895A 4-103/4-104).  Without this the copy truncates to 32
             * bits, so an above-4GB memory move -- e.g. the sym53c8xx cache
             * snoop test on a >4GB Linux guest -- silently hits the wrong page.
             */
            src64 = lsi_select_addr(s, s->mmrs, addr);
            dest64 = lsi_select_addr(s, s->mmws, dest);
            lsi_memcpy(s, dest64, src64, insn & 0xffffff);
        } else {
            uint8_t data[4];
            uint32_t selector, val;
            dma_addr_t addr64;
            int reg;
            int n;
            int i;

            if (insn & (1 << 28)) {
                addr = s->dsa + sextract32(addr, 0, 24);
                selector = s->drs;
            } else {
                selector = insn & (1 << 24) ? s->mmrs : s->mmws;
            }
            addr64 = lsi_select_addr(s, selector, addr);
            n = (insn & 7);
            reg = (insn >> 16) & 0xff;
            if (n == 0 || (reg & 3) != (addr & 3) || (addr & 3) + n > 4 ||
                (insn & 0x0c000000) || lsi_is_own_register(s, addr64)) {
                /* 4-42 and 5-35 */
                lsi_script_dma_interrupt(s, LSI_DSTAT_IID);
                break;
            }
            if (insn & (1 << 24)) {
                lsi_mem_read(s, addr64, data, n);
                trace_lsi_execute_script_mm_load(reg, n, addr, data[0]);
                for (i = 0; i < n; i++) {
                    lsi_reg_writeb(s, reg + i, data[i]);
                }
            } else {
                trace_lsi_execute_script_mm_store(reg, n, addr);
                val = cpu_to_le32(lsi_reg_read(s, reg, n));
                lsi_mem_write(s, addr64, &val, n);
            }
        }
    }
    if (s->istat1 & LSI_ISTAT1_SRUN && s->waiting == LSI_NOWAIT) {
        if (s->dcntl & LSI_DCNTL_SSM) {
            lsi_script_dma_interrupt(s, LSI_DSTAT_SSI);
        } else {
            goto again;
        }
    }
    trace_lsi_execute_script_stop();

    reentrancy_level--;
    object_unref(s);
}

/*
 * With CTEST2's PCICIE set, SCRATCHA, SCRATCHB, MMRS, MMWS and SFS read as
 * the PCI base addresses and the device and revision ID (4-55, 4-104).
 */
static bool lsi_read_pci_shadow(LSIState *s, int offset, uint8_t *ret)
{
    const uint8_t *pci_conf = PCI_DEVICE(s)->config;
    uint32_t val;

    if (!(s->ctest2 & LSI_CTEST2_PCICIE)) {
        return false;
    }
    switch (offset & ~3) {
    case 0x34: /* SCRATCHA */
        val = pci_get_long(pci_conf + PCI_BASE_ADDRESS_1) & ~0x3ffU;
        break;
    case 0x5c: /* SCRATCHB */
        val = pci_get_long(pci_conf + PCI_BASE_ADDRESS_2) & ~0x1fffU;
        break;
    case 0xa0: /* MMRS */
    case 0xa4: /* MMWS */
        val = 0;
        break;
    case 0xa8: /* SFS */
        val = pci_conf[PCI_REVISION_ID] << 16 |
              pci_get_word(pci_conf + PCI_DEVICE_ID);
        break;
    default:
        return false;
    }
    *ret = val >> ((offset & 3) * 8);
    return true;
}

static uint8_t lsi_reg_readb(LSIState *s, int offset)
{
    const uint8_t *pci_conf = PCI_DEVICE(s)->config;
    uint8_t ret;

    if (lsi_read_pci_shadow(s, offset, &ret)) {
        goto done;
    }

#define CASE_GET_REG24(name, addr) \
    case addr: ret = s->name & 0xff; break; \
    case addr + 1: ret = (s->name >> 8) & 0xff; break; \
    case addr + 2: ret = (s->name >> 16) & 0xff; break;

#define CASE_GET_REG32(name, addr) \
    case addr: ret = s->name & 0xff; break; \
    case addr + 1: ret = (s->name >> 8) & 0xff; break; \
    case addr + 2: ret = (s->name >> 16) & 0xff; break; \
    case addr + 3: ret = (s->name >> 24) & 0xff; break;

    switch (offset) {
    case 0x00: /* SCNTL0 */
        ret = s->scntl0;
        break;
    case 0x01: /* SCNTL1 */
        ret = s->scntl1;
        break;
    case 0x02: /* SCNTL2 */
        ret = s->scntl2;
        break;
    case 0x03: /* SCNTL3 */
        ret = s->scntl3;
        break;
    case 0x04: /* SCID */
        ret = s->scid;
        break;
    case 0x05: /* SXFER */
        ret = s->sxfer;
        break;
    case 0x06: /* SDID */
        ret = s->sdid;
        break;
    case 0x07: /* GPREG0 */
        ret = 0x7f;
        break;
    case 0x08: /* SFBR */
        ret = s->sfbr;
        break;
    case 0x09: /* SOCL */
        ret = s->socl;
        break;
    case 0xa: /* SSID */
        ret = s->ssid;
        break;
    case 0xb: /* SBCL */
        ret = s->sbcl;
        break;
    case 0xc: /* DSTAT */
        ret = s->dstat | LSI_DSTAT_DFE;
        s->dstat = 0;
        break;
    case 0x0d: /* SSTAT0 */
        ret = s->sstat0;
        break;
    case 0x0e: /* SSTAT1 */
        ret = s->sstat1;
        break;
    case 0x0f: /* SSTAT2 */
        ret = s->scntl1 & LSI_SCNTL1_CON ? 0 : 2;
        break;
    CASE_GET_REG32(dsa, 0x10)
    case 0x14: /* ISTAT0 */
        ret = s->istat0;
        if ((s->scntl1 & LSI_SCNTL1_CON) && !s->selecting) {
            ret |= LSI_ISTAT0_CON;
        }
        break;
    case 0x15: /* ISTAT1 */
        ret = s->istat1;
        break;
    case 0x16: /* MBOX0 */
        ret = s->mbox0;
        break;
    case 0x17: /* MBOX1 */
        ret = s->mbox1;
        break;
    case 0x18: /* CTEST0 */
        ret = 0xff;
        break;
    case 0x19: /* CTEST1 */
        ret = 0;
        break;
    case 0x1a: /* CTEST2 */
        ret = s->ctest2 | LSI_CTEST2_DACK;
        if (pci_conf[PCI_COMMAND] & PCI_COMMAND_IO) {
            ret |= LSI_CTEST2_CIO;
        }
        if (pci_conf[PCI_COMMAND] & PCI_COMMAND_MEMORY) {
            ret |= LSI_CTEST2_CM;
        }
        if (s->istat0 & LSI_ISTAT0_SIGP) {
            s->istat0 &= ~LSI_ISTAT0_SIGP;
            ret |= LSI_CTEST2_SIGP;
        }
        break;
    case 0x1b: /* CTEST3 */
        ret = s->ctest3;
        break;
    CASE_GET_REG32(temp, 0x1c)
    case 0x20: /* DFIFO */
        ret = s->dfifo;
        break;
    case 0x21: /* CTEST4 */
        ret = s->ctest4;
        break;
    case 0x22: /* CTEST5 */
        ret = s->ctest5;
        break;
    case 0x23: /* CTEST6 */
        ret = 0;
        break;
    CASE_GET_REG24(dbc, 0x24)
    case 0x27: /* DCMD */
        ret = s->dcmd;
        break;
    CASE_GET_REG32(dnad, 0x28)
    CASE_GET_REG32(dsp, 0x2c)
    CASE_GET_REG32(dsps, 0x30)
    CASE_GET_REG32(scratch[0], 0x34)
    case 0x38: /* DMODE */
        ret = s->dmode;
        break;
    case 0x39: /* DIEN */
        ret = s->dien;
        break;
    case 0x3a: /* SBR */
        ret = s->sbr;
        break;
    case 0x3b: /* DCNTL */
        ret = s->dcntl;
        break;
    /* ADDER Output (Debug of relative jump address) */
    CASE_GET_REG32(adder, 0x3c)
    case 0x40: /* SIEN0 */
        ret = s->sien0;
        break;
    case 0x41: /* SIEN1 */
        ret = s->sien1;
        break;
    case 0x42: /* SIST0 */
        ret = s->sist0;
        s->sist0 = 0;
        break;
    case 0x43: /* SIST1 */
        ret = s->sist1;
        s->sist1 = 0;
        break;
    case 0x44: /* SLPAR */
        /* The parity of the transferred data is not computed. */
        ret = 0;
        break;
    case 0x45: /* SWIDE */
        ret = s->swide;
        break;
    case 0x46: /* MACNTL */
        ret = s->macntl;
        break;
    case 0x47: /* GPCNTL0 */
        ret = s->gpcntl0;
        break;
    case 0x48: /* STIME0 */
        ret = s->stime0;
        break;
    case 0x49: /* STIME1 */
        ret = s->stime1;
        break;
    case 0x4a: /* RESPID0 */
        ret = s->respid0;
        break;
    case 0x4b: /* RESPID1 */
        ret = s->respid1;
        break;
    case 0x4c: /* STEST0 */
        ret = LSI_STEST0_SOZ | LSI_STEST0_SOM;
        break;
    case 0x4d: /* STEST1 */
        ret = s->stest1;
        break;
    case 0x4e: /* STEST2 */
        ret = s->stest2;
        break;
    case 0x4f: /* STEST3 */
        ret = s->stest3;
        break;
    case 0x50: /* SIDL */
        /* This is needed by the linux drivers.  We currently only update it
           during the MSG IN phase.  */
        ret = s->sidl;
        break;
    case 0x52: /* STEST4 */
        ret = 0xe0;
        break;
    case 0x54: case 0x55: /* SODL */
        ret = s->sodl[offset - 0x54];
        break;
    case 0x56: /* CCNTL0 */
        ret = s->ccntl0;
        break;
    case 0x57: /* CCNTL1 */
        ret = s->ccntl1;
        break;
    case 0x58: /* SBDL */
        /* Some drivers peek at the data bus during the MSG IN phase.  */
        if ((s->sstat1 & PHASE_MASK) == PHASE_MI) {
            return s->msg[0];
        }
        ret = 0;
        break;
    case 0x59: /* SBDL high */
        ret = 0;
        break;
    case 0x5a: /* GPCNTL1 */
        ret = s->gpcntl1;
        break;
    case 0x5b: /* GPREG1 */
        /* Pins set as inputs are pulled down. */
        ret = s->gpreg1 & ~s->gpcntl1;
        break;
    CASE_GET_REG32(mmrs, 0xa0)
    CASE_GET_REG32(mmws, 0xa4)
    CASE_GET_REG32(sfs, 0xa8)
    CASE_GET_REG32(drs, 0xac)
    CASE_GET_REG32(sbms, 0xb0)
    CASE_GET_REG32(dbms, 0xb4)
    CASE_GET_REG32(dnad64, 0xb8)
    CASE_GET_REG32(pmjad1, 0xc0)
    CASE_GET_REG32(pmjad2, 0xc4)
    CASE_GET_REG32(rbc, 0xc8)
    CASE_GET_REG32(ua, 0xcc)
    CASE_GET_REG32(esa, 0xd0)
    CASE_GET_REG32(ia, 0xd4)
    CASE_GET_REG32(sbc, 0xd8)
    CASE_GET_REG32(csbc, 0xdc)
    case 0x5c ... 0x9f:
    {
        int n;
        int shift;
        n = (offset - 0x58) >> 2;
        shift = (offset & 3) * 8;
        ret = (s->scratch[n] >> shift) & 0xff;
        break;
    }
    default:
    {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "lsi_scsi: invalid read from reg %s %x\n",
                      offset < ARRAY_SIZE(names) ? names[offset] : "???",
                      offset);
        ret = 0xff;
        break;
    }
    }
#undef CASE_GET_REG24
#undef CASE_GET_REG32

done:
    trace_lsi_reg_read(offset < ARRAY_SIZE(names) ? names[offset] : "???",
                       offset, ret);

    return ret;
}

/*
 * One read cycle.  The stacked interrupts move up after it, so a 16-bit read of
 * SIST0 and SIST1 returns one level only.
 */
static uint32_t lsi_reg_read(LSIState *s, int offset, int size)
{
    uint32_t val = 0;
    bool cleared = false;
    int i;

    for (i = 0; i < size; i++) {
        int reg = (offset + i) & 0xff;

        val |= (uint32_t)lsi_reg_readb(s, reg) << (i * 8);
        cleared |= reg == 0x0c || reg == 0x42 || reg == 0x43;
    }
    if (cleared) {
        lsi_update_irq(s);
    }
    return val;
}

/*
 * SRST clears the operating registers, but not DCNTL's COM bit, and does not
 * assert SCSI RST/.  The bit stays set until software clears it (4-49).
 */
static void lsi_software_reset(LSIState *s)
{
    uint8_t com = s->dcntl & LSI_DCNTL_COM;
    BusChild *kid;

    lsi_abort_script(s);
    if (!s->scsi_callbacks) {
        /* Ends the requests at once; lsi_soft_reset() waits for each one. */
        QTAILQ_FOREACH(kid, &BUS(&s->bus)->children, sibling) {
            scsi_device_purge_requests(SCSI_DEVICE(kid->child),
                                       SENSE_CODE(NO_SENSE));
        }
    }
    lsi_soft_reset(s);
    s->dcntl = com;
    s->istat0 = LSI_ISTAT0_SRST;
    lsi_update_irq(s);
}

/*
 * The reset of the targets waits until their requests have ended, which must
 * not happen in the callback of one of them.  If the SCRIPTS that go on there
 * set RST, they stop, and the write follows.
 */
static bool lsi_defer_bus_reset(LSIState *s, uint8_t val)
{
    if (!s->scsi_callbacks) {
        return false;
    }
    lsi_abort_script(s);
    s->bus_reset_scntl1 = val;
    qemu_bh_schedule(s->bus_reset_bh);
    return true;
}

static void lsi_bus_reset_bh(void *opaque)
{
    LSIState *s = opaque;
    uint8_t val = s->bus_reset_scntl1;

    s->bus_reset_scntl1 = 0;
    lsi_reg_writeb(s, 0x01, val);
}

static void lsi_reg_writeb(LSIState *s, int offset, uint8_t val)
{
#define CASE_SET_REG24(name, addr) \
    case addr    : s->name &= 0xffffff00; s->name |= val;       break; \
    case addr + 1: s->name &= 0xffff00ff; s->name |= val << 8;  break; \
    case addr + 2: s->name &= 0xff00ffff; s->name |= val << 16; break;

#define CASE_SET_REG32(name, addr) \
    case addr    : s->name &= 0xffffff00; s->name |= val;       break; \
    case addr + 1: s->name &= 0xffff00ff; s->name |= val << 8;  break; \
    case addr + 2: s->name &= 0xff00ffff; s->name |= val << 16; break; \
    case addr + 3: s->name &= 0x00ffffff; s->name |= val << 24; break;

    trace_lsi_reg_write(offset < ARRAY_SIZE(names) ? names[offset] : "???",
                        offset, val);

    switch (offset) {
    case 0x00: /* SCNTL0 */
        s->scntl0 = val;
        if (val & LSI_SCNTL0_START) {
            qemu_log_mask(LOG_UNIMP,
                          "lsi_scsi: Start sequence not implemented\n");
        }
        break;
    case 0x01: /* SCNTL1 */
        if ((val & LSI_SCNTL1_RST) && !(s->sstat0 & LSI_SSTAT0_RST) &&
            lsi_defer_bus_reset(s, val)) {
            break;
        }
        s->scntl1 = val & ~LSI_SCNTL1_SST;
        if (!(val & LSI_SCNTL1_CON)) {
            lsi_bus_free(s);
        }
        if (val & LSI_SCNTL1_IARB) {
            qemu_log_mask(LOG_UNIMP,
                      "lsi_scsi: Immediate Arbritration not implemented\n");
        }
        if (val & LSI_SCNTL1_RST) {
            if (!(s->sstat0 & LSI_SSTAT0_RST)) {
                s->sstat0 |= LSI_SSTAT0_RST;
                lsi_abort_script(s);
                lsi_disconnect(s);
                bus_cold_reset(BUS(&s->bus));
                lsi_cancel_requests(s, 0, 0);
                lsi_script_scsi_interrupt(s, LSI_SIST0_RST, 0);
            }
        } else {
            s->sstat0 &= ~LSI_SSTAT0_RST;
        }
        break;
    case 0x02: /* SCNTL2 */
        val &= ~(LSI_SCNTL2_WSR | LSI_SCNTL2_WSS);
        s->scntl2 = val;
        break;
    case 0x03: /* SCNTL3 */
        s->scntl3 = val;
        break;
    case 0x04: /* SCID */
        s->scid = val;
        break;
    case 0x05: /* SXFER */
        s->sxfer = val;
        break;
    case 0x06: /* SDID */
        if ((s->ssid & 0x80) && (val & 0xf) != (s->ssid & 0xf)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "lsi_scsi: Destination ID does not match SSID\n");
        }
        s->sdid = val & 0xf;
        break;
    case 0x07: /* GPREG0 */
        break;
    case 0x08: /* SFBR */
        /* The CPU is not allowed to write to this register.  However the
           SCRIPTS register move instructions are.  */
        s->sfbr = val;
        break;
    case 0x0a: case 0x0b:
        /* Openserver writes to these readonly registers on startup */
        return;
    case 0x0c: case 0x0d: case 0x0e: case 0x0f:
        /* Linux writes to these readonly registers on startup.  */
        return;
    CASE_SET_REG32(dsa, 0x10)
    case 0x14: /* ISTAT0 */
        if (val & LSI_ISTAT0_SRST) {
            lsi_software_reset(s);
            return;
        }
        s->istat0 = (s->istat0 & 0x0f) | (val & 0xf0);
        if (val & LSI_ISTAT0_ABRT) {
            lsi_abort_script(s);
            if (s->selecting) {
                lsi_disconnect(s);
            }
            lsi_script_dma_interrupt(s, LSI_DSTAT_ABRT);
        }
        if (val & LSI_ISTAT0_INTF) {
            s->istat0 &= ~LSI_ISTAT0_INTF;
            lsi_update_irq(s);
        }
        if (s->waiting == LSI_WAIT_RESELECT && val & LSI_ISTAT0_SIGP) {
            trace_lsi_awoken();
            s->waiting = LSI_NOWAIT;
            s->dsp = s->dnad;
            lsi_execute_script(s);
        }
        break;
    case 0x15: /* ISTAT1 */
        s->istat1 = (s->istat1 & ~LSI_ISTAT1_SI) | (val & LSI_ISTAT1_SI);
        lsi_update_irq(s);
        break;
    case 0x16: /* MBOX0 */
        s->mbox0 = val;
        break;
    case 0x17: /* MBOX1 */
        s->mbox1 = val;
        break;
    case 0x18: /* CTEST0 */
        /* nothing to do */
        break;
    case 0x1a: /* CTEST2 */
        s->ctest2 = val & LSI_CTEST2_PCICIE;
        break;
    case 0x1b: /* CTEST3 */
        s->ctest3 = val & 0x0f & ~LSI_CTEST3_CLF;
        break;
    CASE_SET_REG32(temp, 0x1c)
    case 0x21: /* CTEST4 */
        if (val & 7) {
            qemu_log_mask(LOG_UNIMP,
                          "lsi_scsi: Unimplemented CTEST4-FBL 0x%x\n", val);
        }
        s->ctest4 = val;
        break;
    case 0x22: /* CTEST5 */
        if (val & (LSI_CTEST5_ADCK | LSI_CTEST5_BBCK)) {
            qemu_log_mask(LOG_UNIMP,
                          "lsi_scsi: CTEST5 DMA increment not implemented\n");
        }
        s->ctest5 = val & ~(LSI_CTEST5_ADCK | LSI_CTEST5_BBCK);
        break;
    CASE_SET_REG24(dbc, 0x24)
    CASE_SET_REG32(dnad, 0x28)
    case 0x2c: /* DSP[0:7] */
        s->dsp &= 0xffffff00;
        s->dsp |= val;
        break;
    case 0x2d: /* DSP[8:15] */
        s->dsp &= 0xffff00ff;
        s->dsp |= val << 8;
        break;
    case 0x2e: /* DSP[16:23] */
        s->dsp &= 0xff00ffff;
        s->dsp |= val << 16;
        break;
    case 0x2f: /* DSP[24:31] */
        s->dsp &= 0x00ffffff;
        s->dsp |= val << 24;
        /*
         * FIXME: if s->waiting != LSI_NOWAIT, this will only execute one
         * instruction.  Is this correct?
         */
        if ((s->dmode & LSI_DMODE_MAN) == 0
            && (s->istat1 & LSI_ISTAT1_SRUN) == 0)
            lsi_start_script(s);
        break;
    CASE_SET_REG32(dsps, 0x30)
    CASE_SET_REG32(scratch[0], 0x34)
    case 0x38: /* DMODE */
        s->dmode = val;
        break;
    case 0x39: /* DIEN */
        s->dien = val;
        lsi_update_irq(s);
        break;
    case 0x3a: /* SBR */
        s->sbr = val;
        break;
    case 0x3b: /* DCNTL */
        s->dcntl = val & ~(LSI_DCNTL_PFF | LSI_DCNTL_STD);
        lsi_update_irq(s);
        /*
         * FIXME: if s->waiting != LSI_NOWAIT, this will only execute one
         * instruction.  Is this correct?
         */
        if ((val & LSI_DCNTL_STD) && (s->istat1 & LSI_ISTAT1_SRUN) == 0)
            lsi_start_script(s);
        break;
    case 0x40: /* SIEN0 */
        s->sien0 = val;
        lsi_update_irq(s);
        break;
    case 0x41: /* SIEN1 */
        s->sien1 = val;
        lsi_update_irq(s);
        break;
    case 0x44: /* SLPAR */
        break;
    case 0x45: /* SWIDE */
        s->swide = val;
        break;
    case 0x46: /* MACNTL */
        s->macntl = (s->macntl & 0xf0) | (val & 0x0f);
        break;
    case 0x47: /* GPCNTL0 */
        s->gpcntl0 = val;
        break;
    case 0x48: /* STIME0 */
        s->stime0 = val;
        if (!(val >> 4)) {
            timer_del(s->hth_timer);
        }
        if (s->selecting || !(val & 0xf)) {
            lsi_start_selection_timer(s);
        }
        break;
    case 0x49: /* STIME1 */
    {
        bool stopped = !(s->stime1 & 0xf);

        /* A new period needs a write of zero first (4-87). */
        s->stime1 = val & 0x7f;
        if (!(val & 0xf)) {
            timer_del(s->gen_timer);
        } else if (stopped) {
            lsi_start_general_timer(s);
        }
        break;
    }
    case 0x4a: /* RESPID0 */
        s->respid0 = val;
        break;
    case 0x4b: /* RESPID1 */
        s->respid1 = val;
        break;
    case 0x4d: /* STEST1 */
        s->stest1 = val;
        break;
    case 0x4e: /* STEST2 */
        if (val & 1) {
            qemu_log_mask(LOG_UNIMP,
                          "lsi_scsi: Low level mode not implemented\n");
        }
        s->stest2 = val & ~LSI_STEST2_ROF;
        break;
    case 0x4f: /* STEST3 */
    {
        bool change = (s->stest3 ^ val) & LSI_STEST3_TTM;

        if (val & 0x41) {
            qemu_log_mask(LOG_UNIMP,
                          "lsi_scsi: SCSI FIFO test mode not implemented\n");
        }
        s->stest3 = val & ~LSI_STEST3_CSF;
        if (change) {
            lsi_change_timer_test(s);
        }
        break;
    }
    case 0x54: case 0x55: /* SODL */
        s->sodl[offset - 0x54] = val;
        break;
    case 0x56: /* CCNTL0 */
        s->ccntl0 = val;
        break;
    case 0x57: /* CCNTL1 */
        s->ccntl1 = val;
        break;
    case 0x5a: /* GPCNTL1 */
        s->gpcntl1 = val & 0x0f;
        break;
    case 0x5b: /* GPREG1 */
        s->gpreg1 = val & 0x0f;
        break;
    CASE_SET_REG32(mmrs, 0xa0)
    CASE_SET_REG32(mmws, 0xa4)
    CASE_SET_REG32(sfs, 0xa8)
    CASE_SET_REG32(drs, 0xac)
    CASE_SET_REG32(sbms, 0xb0)
    CASE_SET_REG32(dbms, 0xb4)
    CASE_SET_REG32(dnad64, 0xb8)
    CASE_SET_REG32(pmjad1, 0xc0)
    CASE_SET_REG32(pmjad2, 0xc4)
    CASE_SET_REG32(rbc, 0xc8)
    CASE_SET_REG32(ua, 0xcc)
    CASE_SET_REG32(esa, 0xd0)
    CASE_SET_REG32(ia, 0xd4)
    CASE_SET_REG32(csbc, 0xdc)
    default:
        if (offset >= 0x5c && offset < 0xa0) {
            int n;
            int shift;
            n = (offset - 0x58) >> 2;
            shift = (offset & 3) * 8;
            s->scratch[n] = deposit32(s->scratch[n], shift, 8, val);
        } else {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "lsi_scsi: invalid write to reg %s %x (0x%02x)\n",
                          offset < ARRAY_SIZE(names) ? names[offset] : "???",
                          offset, val);
        }
    }
#undef CASE_SET_REG24
#undef CASE_SET_REG32
}

static void lsi_mmio_write(void *opaque, hwaddr addr,
                           uint64_t val, unsigned size)
{
    LSIState *s = opaque;
    unsigned i;

    for (i = 0; i < size; i++) {
        lsi_reg_writeb(s, (addr + i) & 0xff, val >> (i * 8));
    }
}

static uint64_t lsi_mmio_read(void *opaque, hwaddr addr,
                              unsigned size)
{
    LSIState *s = opaque;
    return lsi_reg_read(s, addr & 0xff, size);
}

static const MemoryRegionOps lsi_mmio_ops = {
    .read = lsi_mmio_read,
    .write = lsi_mmio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void lsi_ram_write(void *opaque, hwaddr addr,
                          uint64_t val, unsigned size)
{
    LSIState *s = opaque;
    stn_le_p(s->script_ram + addr, size, val);
}

static uint64_t lsi_ram_read(void *opaque, hwaddr addr,
                             unsigned size)
{
    LSIState *s = opaque;
    return ldn_le_p(s->script_ram + addr, size);
}

static const MemoryRegionOps lsi_ram_ops = {
    .read = lsi_ram_read,
    .write = lsi_ram_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static uint64_t lsi_io_read(void *opaque, hwaddr addr,
                            unsigned size)
{
    LSIState *s = opaque;
    return lsi_reg_read(s, addr & 0xff, size);
}

static void lsi_io_write(void *opaque, hwaddr addr,
                         uint64_t val, unsigned size)
{
    lsi_mmio_write(opaque, addr, val, size);
}

static const MemoryRegionOps lsi_io_ops = {
    .read = lsi_io_read,
    .write = lsi_io_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void lsi_scsi_reset(DeviceState *dev)
{
    LSIState *s = LSI53C895A(dev);

    lsi_soft_reset(s);
}

/*
 * The SCSI layer saves the requests that it will start again, but not the ones
 * that wait for the SCRIPTS with data or a status.
 */
static bool lsi_pre_save(void *opaque, Error **errp)
{
    LSIState *s = opaque;
    lsi_request *p;
    bool busy = s->bus_reset_scntl1 || (s->current && s->current->dma_len);

    QTAILQ_FOREACH(p, &s->queue, next) {
        busy |= p->pending || p->complete;
    }
    if (busy) {
        error_setg(errp, "a SCSI command waits for the guest's SCRIPTS");
        return false;
    }
    s->saved_current = s->current;
    s->saved_tag = s->current ? s->current->tag : 0;
    return true;
}

/* A stream without the "registers" subsection has the reset values. */
static int lsi_pre_load(void *opaque)
{
    LSIState *s = opaque;

    s->esa = 0;
    s->macntl = lsi_is_895a(s) ? 0xf0 : 0x0f;
    s->gpcntl0 = 0x0f;
    s->gpcntl1 = 0x0f;
    s->gpreg1 = 0;
    s->swide = 0;
    s->stime1 = 0;
    memset(s->sodl, 0, sizeof(s->sodl));
    s->irq_istat0 = LSI_ISTAT0_INTF;
    s->irq_dstat = 0xff;
    s->irq_sist0 = 0xff;
    s->irq_sist1 = 0xff;
    s->stacked_dstat = 0;
    s->stacked_sist0 = 0;
    s->stacked_sist1 = 0;
    s->selecting = false;
    s->current_lun = 0;
    s->select_tag = 0;
    s->select_attribute = SCSI_TASK_SIMPLE;
    s->select_disconnect = false;
    s->command_complete = 0;
    s->saved_current = false;
    memset(s->contingent_allegiance, 0, sizeof(s->contingent_allegiance));
    timer_del(s->gen_timer);
    timer_del(s->hth_timer);
    timer_del(s->sel_timer);
    return 0;
}

static int lsi_post_load(void *opaque, int version_id)
{
    LSIState *s = opaque;

    if (s->msg_len < 0 || s->msg_len > LSI_MAX_MSGIN_LEN ||
        s->current_lun < 0 || s->current_lun > 7) {
        return -EINVAL;
    }
    if (s->irq_dstat == 0xff && s->irq_sist0 == 0xff && s->irq_sist1 == 0xff) {
        s->irq_istat0 = s->istat0 & LSI_ISTAT0_INTF;
        s->irq_dstat = s->dstat & s->dien;
        s->irq_sist0 = s->sist0 & s->sien0;
        s->irq_sist1 = s->sist1 & s->sien1;
    }

    if (s->waiting == LSI_WAIT_SCRIPTS) {
        lsi_scripts_timer_start(s);
    }
    return 0;
}

static bool lsi_registers_needed(void *opaque)
{
    LSIState *s = opaque;

    return s->esa || (s->macntl & 0x0f) != (lsi_is_895a(s) ? 0 : 0x0f) ||
           s->gpcntl0 != 0x0f || s->gpcntl1 != 0x0f || s->gpreg1 ||
           s->swide || s->stime1 || s->sodl[0] || s->sodl[1] ||
           s->irq_istat0 != (s->istat0 & LSI_ISTAT0_INTF) ||
           s->irq_dstat != (s->dstat & s->dien) ||
           s->irq_sist0 != (s->sist0 & s->sien0) ||
           s->irq_sist1 != (s->sist1 & s->sien1);
}

static const VMStateDescription vmstate_lsi_registers = {
    .name = "lsiscsi/registers",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = lsi_registers_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(esa, LSIState),
        VMSTATE_UINT8(macntl, LSIState),
        VMSTATE_UINT8(gpcntl0, LSIState),
        VMSTATE_UINT8(gpcntl1, LSIState),
        VMSTATE_UINT8(gpreg1, LSIState),
        VMSTATE_UINT8(swide, LSIState),
        VMSTATE_UINT8(stime1, LSIState),
        VMSTATE_UINT8_ARRAY(sodl, LSIState, 2),
        VMSTATE_UINT8(irq_istat0, LSIState),
        VMSTATE_UINT8(irq_dstat, LSIState),
        VMSTATE_UINT8(irq_sist0, LSIState),
        VMSTATE_UINT8(irq_sist1, LSIState),
        VMSTATE_END_OF_LIST()
    }
};

static bool lsi_stacked_needed(void *opaque)
{
    LSIState *s = opaque;

    return s->stacked_dstat || s->stacked_sist0 || s->stacked_sist1;
}

static const VMStateDescription vmstate_lsi_stacked = {
    .name = "lsiscsi/stacked-interrupts",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = lsi_stacked_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(stacked_dstat, LSIState),
        VMSTATE_UINT8(stacked_sist0, LSIState),
        VMSTATE_UINT8(stacked_sist1, LSIState),
        VMSTATE_END_OF_LIST()
    }
};

static bool lsi_timers_needed(void *opaque)
{
    LSIState *s = opaque;

    return timer_pending(s->gen_timer) || timer_pending(s->hth_timer);
}

static const VMStateDescription vmstate_lsi_timers = {
    .name = "lsiscsi/timers",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = lsi_timers_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_TIMER_PTR(gen_timer, LSIState),
        VMSTATE_TIMER_PTR(hth_timer, LSIState),
        VMSTATE_END_OF_LIST()
    }
};

static bool lsi_selection_needed(void *opaque)
{
    LSIState *s = opaque;

    return s->selecting || timer_pending(s->sel_timer);
}

static const VMStateDescription vmstate_lsi_selection = {
    .name = "lsiscsi/selection",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = lsi_selection_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(selecting, LSIState),
        VMSTATE_TIMER_PTR(sel_timer, LSIState),
        VMSTATE_END_OF_LIST()
    }
};

static bool lsi_command_needed(void *opaque)
{
    LSIState *s = opaque;

    return s->saved_current || s->command_complete ||
           (s->scntl1 & LSI_SCNTL1_CON) ||
           !buffer_is_zero(s->contingent_allegiance,
                           sizeof(s->contingent_allegiance));
}

static const VMStateDescription vmstate_lsi_command = {
    .name = "lsiscsi/command",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = lsi_command_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_INT32(current_lun, LSIState),
        VMSTATE_UINT32(select_tag, LSIState),
        VMSTATE_INT32(command_complete, LSIState),
        VMSTATE_BOOL(saved_current, LSIState),
        VMSTATE_UINT32(saved_tag, LSIState),
        VMSTATE_UINT8_ARRAY(contingent_allegiance, LSIState, LSI_MAX_TARGETS),
        VMSTATE_END_OF_LIST()
    }
};

static bool lsi_queue_tag_needed(void *opaque)
{
    LSIState *s = opaque;

    return s->select_attribute != SCSI_TASK_SIMPLE || s->select_disconnect;
}

static const VMStateDescription vmstate_lsi_queue_tag = {
    .name = "lsiscsi/queue-tag",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = lsi_queue_tag_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(select_attribute, LSIState),
        VMSTATE_BOOL(select_disconnect, LSIState),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_lsi_scsi = {
    .name = "lsiscsi",
    .version_id = 1,
    .minimum_version_id = 0,
    .pre_save_errp = lsi_pre_save,
    .pre_load = lsi_pre_load,
    .post_load = lsi_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(parent_obj, LSIState),

        VMSTATE_INT32(carry, LSIState),
        VMSTATE_INT32(status, LSIState),
        VMSTATE_INT32(msg_action, LSIState),
        VMSTATE_INT32(msg_len, LSIState),
        VMSTATE_BUFFER(msg, LSIState),
        VMSTATE_INT32(waiting, LSIState),

        VMSTATE_UINT32(dsa, LSIState),
        VMSTATE_UINT32(temp, LSIState),
        VMSTATE_UINT32(dnad, LSIState),
        VMSTATE_UINT32(dbc, LSIState),
        VMSTATE_UINT8(istat0, LSIState),
        VMSTATE_UINT8(istat1, LSIState),
        VMSTATE_UINT8(dcmd, LSIState),
        VMSTATE_UINT8(dstat, LSIState),
        VMSTATE_UINT8(dien, LSIState),
        VMSTATE_UINT8(sist0, LSIState),
        VMSTATE_UINT8(sist1, LSIState),
        VMSTATE_UINT8(sien0, LSIState),
        VMSTATE_UINT8(sien1, LSIState),
        VMSTATE_UINT8(mbox0, LSIState),
        VMSTATE_UINT8(mbox1, LSIState),
        VMSTATE_UINT8(dfifo, LSIState),
        VMSTATE_UINT8(ctest2, LSIState),
        VMSTATE_UINT8(ctest3, LSIState),
        VMSTATE_UINT8(ctest4, LSIState),
        VMSTATE_UINT8(ctest5, LSIState),
        VMSTATE_UINT8(ccntl0, LSIState),
        VMSTATE_UINT8(ccntl1, LSIState),
        VMSTATE_UINT32(dsp, LSIState),
        VMSTATE_UINT32(dsps, LSIState),
        VMSTATE_UINT8(dmode, LSIState),
        VMSTATE_UINT8(dcntl, LSIState),
        VMSTATE_UINT8(scntl0, LSIState),
        VMSTATE_UINT8(scntl1, LSIState),
        VMSTATE_UINT8(scntl2, LSIState),
        VMSTATE_UINT8(scntl3, LSIState),
        VMSTATE_UINT8(sstat0, LSIState),
        VMSTATE_UINT8(sstat1, LSIState),
        VMSTATE_UINT8(scid, LSIState),
        VMSTATE_UINT8(sxfer, LSIState),
        VMSTATE_UINT8(socl, LSIState),
        VMSTATE_UINT8(sdid, LSIState),
        VMSTATE_UINT8(ssid, LSIState),
        VMSTATE_UINT8(sfbr, LSIState),
        VMSTATE_UINT8(stest1, LSIState),
        VMSTATE_UINT8(stest2, LSIState),
        VMSTATE_UINT8(stest3, LSIState),
        VMSTATE_UINT8(sidl, LSIState),
        VMSTATE_UINT8(stime0, LSIState),
        VMSTATE_UINT8(respid0, LSIState),
        VMSTATE_UINT8(respid1, LSIState),
        VMSTATE_UINT8_V(sbcl, LSIState, 1),
        VMSTATE_UINT32(mmrs, LSIState),
        VMSTATE_UINT32(mmws, LSIState),
        VMSTATE_UINT32(sfs, LSIState),
        VMSTATE_UINT32(drs, LSIState),
        VMSTATE_UINT32(sbms, LSIState),
        VMSTATE_UINT32(dbms, LSIState),
        VMSTATE_UINT32(dnad64, LSIState),
        VMSTATE_UINT32(pmjad1, LSIState),
        VMSTATE_UINT32(pmjad2, LSIState),
        VMSTATE_UINT32(rbc, LSIState),
        VMSTATE_UINT32(ua, LSIState),
        VMSTATE_UINT32(ia, LSIState),
        VMSTATE_UINT32(sbc, LSIState),
        VMSTATE_UINT32(csbc, LSIState),
        VMSTATE_BUFFER_UNSAFE(scratch, LSIState, 0, 18 * sizeof(uint32_t)),
        VMSTATE_UINT8(sbr, LSIState),

        VMSTATE_BUFFER_UNSAFE(script_ram, LSIState, 0, 8192),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_lsi_registers,
        &vmstate_lsi_stacked,
        &vmstate_lsi_timers,
        &vmstate_lsi_selection,
        &vmstate_lsi_command,
        &vmstate_lsi_queue_tag,
        NULL
    }
};

/* The targets load after the adapter. */
static void *lsi_load_request(QEMUFile *f, SCSIRequest *req)
{
    LSIState *s = LSI53C895A(req->bus->qbus.parent);
    lsi_request *p = g_new0(lsi_request, 1);

    p->req = scsi_req_ref(req);
    p->tag = req->tag;
    p->out = req->cmd.mode == SCSI_XFER_TO_DEV;
    if (s->saved_current && s->saved_tag == p->tag) {
        s->saved_current = false;
        s->current = p;
    } else {
        QTAILQ_INSERT_TAIL(&s->queue, p, next);
    }
    return p;
}

static const struct SCSIBusInfo lsi_scsi_info = {
    .tcq = true,
    .wide_parallel = true,
    .max_target = LSI_MAX_DEVS,
    .max_lun = 0,  /* LUN support is buggy */

    .transfer_data = lsi_transfer_data,
    .complete = lsi_command_complete,
    .cancel = lsi_request_cancelled,
    .free_request = lsi_free_request,
    .load_request = lsi_load_request,
};

static void scripts_timer_cb(void *opaque)
{
    LSIState *s = opaque;

    trace_lsi_scripts_timer_triggered();
    if (s->waiting != LSI_WAIT_SCRIPTS) {
        return;
    }
    s->waiting = LSI_NOWAIT;
    if (s->istat1 & LSI_ISTAT1_SRUN) {
        lsi_execute_script(s);
    }
}

static void lsi_scsi_realize(PCIDevice *dev, Error **errp)
{
    LSIState *s = LSI53C895A(dev);
    DeviceState *d = DEVICE(dev);
    uint8_t *pci_conf;

    pci_conf = dev->config;

    /* Interrupt pin A */
    pci_conf[PCI_INTERRUPT_PIN] = 0x01;
    if (lsi_is_895a(s)) {
        /*
         * The command and status registers and the latency timer (4-3 to
         * 4-7), MIN_GNT, MAX_LAT and power management at 40h: PCI PM 1.1 with
         * D1 and D2, only the power state writable (4-14 to 4-17).
         */
        pci_init_pci22_config(dev, PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                              PCI_COMMAND_MASTER | PCI_COMMAND_INVALIDATE |
                              PCI_COMMAND_PARITY | PCI_COMMAND_SERR, 0xff);
        pci_set_word(pci_conf + PCI_STATUS, PCI_STATUS_DEVSEL_MEDIUM);
        pci_conf[PCI_MIN_GNT] = 0x11;
        pci_conf[PCI_MAX_LAT] = 0x40;
        if (pci_pm_init(dev, 0x40, errp) < 0) {
            return;
        }
        pci_set_word(pci_conf + 0x40 + PCI_PM_PMC,
                     PCI_PM_CAP_D1 | PCI_PM_CAP_D2 | 2);
        pci_set_word(dev->wmask + 0x40 + PCI_PM_CTRL, PCI_PM_CTRL_STATE_MASK);
    } else {
        pci_init_pci22_config(dev, PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                              PCI_COMMAND_MASTER | PCI_COMMAND_PARITY |
                              PCI_COMMAND_SERR, 0xff);
    }

    memory_region_init_io(&s->mmio_io, OBJECT(s), &lsi_mmio_ops, s,
                          "lsi-mmio", 0x400);
    memory_region_init_io(&s->ram_io, OBJECT(s), &lsi_ram_ops, s,
                          "lsi-ram", 0x2000);
    memory_region_init_io(&s->io_io, OBJECT(s), &lsi_io_ops, s,
                          "lsi-io", 256);
    s->scripts_timer = timer_new_us(QEMU_CLOCK_VIRTUAL, scripts_timer_cb, s);
    s->gen_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, lsi_gen_timer_cb, s);
    s->hth_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, lsi_hth_timer_cb, s);
    s->sel_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, lsi_sel_timer_cb, s);
    s->bus_reset_bh = qemu_bh_new_guarded(lsi_bus_reset_bh, s,
                                          &d->mem_reentrancy_guard);

    /*
     * Since we use the address-space API to interact with ram_io, disable the
     * re-entrancy guard.
     */
    s->ram_io.disable_reentrancy_guard = true;
    s->mmio_io.disable_reentrancy_guard = true;

    address_space_init(&s->pci_io_as, pci_address_space_io(dev), "lsi-pci-io");
    qdev_init_gpio_out(d, &s->ext_irq, 1);

    pci_register_bar(dev, 0, PCI_BASE_ADDRESS_SPACE_IO, &s->io_io);
    pci_register_bar(dev, 1, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->mmio_io);
    pci_register_bar(dev, 2, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->ram_io);
    QTAILQ_INIT(&s->queue);

    scsi_bus_init(&s->bus, sizeof(s->bus), d, &lsi_scsi_info);
}

static void lsi_scsi_exit(PCIDevice *dev)
{
    LSIState *s = LSI53C895A(dev);

    address_space_destroy(&s->pci_io_as);
    timer_free(s->scripts_timer);
    timer_free(s->gen_timer);
    timer_free(s->hth_timer);
    timer_free(s->sel_timer);
    qemu_bh_delete(s->bus_reset_bh);
}

static const Property lsi_properties[] = {
    DEFINE_PROP_BOOL("disconnect-on-data-wait", LSIState,
                     disconnect_on_data_wait, true),
};

static void lsi_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);

    k->realize = lsi_scsi_realize;
    k->exit = lsi_scsi_exit;
    k->vendor_id = PCI_VENDOR_ID_LSI_LOGIC;
    k->device_id = PCI_DEVICE_ID_LSI_53C895A;
    k->class_id = PCI_CLASS_STORAGE_SCSI;
    k->subsystem_vendor_id = PCI_VENDOR_ID_LSI_LOGIC;
    k->subsystem_id = 0x1000;
    device_class_set_legacy_reset(dc, lsi_scsi_reset);
    device_class_set_props(dc, lsi_properties);
    dc->vmsd = &vmstate_lsi_scsi;
    set_bit(DEVICE_CATEGORY_STORAGE, dc->categories);
}

static const TypeInfo lsi_info = {
    .name          = TYPE_LSI53C895A,
    .parent        = TYPE_PCI_DEVICE,
    .instance_size = sizeof(LSIState),
    .class_init    = lsi_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

static void lsi53c810_class_init(ObjectClass *klass, const void *data)
{
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);

    k->device_id = PCI_DEVICE_ID_LSI_53C810;
}

static const TypeInfo lsi53c810_info = {
    .name          = TYPE_LSI53C810,
    .parent        = TYPE_LSI53C895A,
    .class_init    = lsi53c810_class_init,
};

static void lsi53c895a_register_types(void)
{
    type_register_static(&lsi_info);
    type_register_static(&lsi53c810_info);
}

type_init(lsi53c895a_register_types)

void lsi53c8xx_handle_legacy_cmdline(DeviceState *lsi_dev)
{
    LSIState *s = LSI53C895A(lsi_dev);

    scsi_bus_legacy_handle_cmdline(&s->bus);
}
