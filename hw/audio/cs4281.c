/*
 * Cirrus Logic CS4281 PCI audio controller with a CS4297A codec
 *
 * CS4281 data sheet DS308PP4 and CS4297A data sheet DS318PP3.
 *
 * Not modelled: FM synthesis, the Sound Blaster and legacy DMA interfaces,
 * the loopback modes, a secondary codec, the analog mixer's other inputs, and
 * the parts that a board may leave out: EEPROM, volume buttons, joystick and
 * MIDI equipment.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"

#include <math.h>

#include "hw/audio/cs4281.h"
#include "hw/audio/model.h"
#include "migration/vmstate.h"
#include "qemu/audio.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qom/object.h"
#include "trace.h"

#include "ac97.h"

#define CS4281_REG_WORDS (CS4281_BA0_SIZE / sizeof(uint32_t))
#define CS4281_CODEC_REGS 64
#define CS4281_CHANNELS   4
/* The FIFO RAM holds the left and right words of 128 frames. */
#define CS4281_FIFO_FRAMES 128
#define CS4281_SAMPLE_MASK 0xfffff000U
#define CS4281_RING_FRAMES 8192
#define CS4281_PRIME_MS    20
#define CS4281_STEP_NS     (5 * SCALE_MS)
#define CS4281_LATE_NS     (20 * SCALE_MS)
/* Ten bits, each of 393 cycles of the AC-link's 12.288 MHz clock */
#define CS4281_MIDI_BYTE_NS (3930 * 1000000LL / 12288)
#define CS4281_MIDI_FIFO   16

#define BA0_HISR       0x0000
#define BA0_HICR       0x0008
#define BA0_HIMR       0x000c
#define BA0_IIER       0x0010
#define BA0_HDSR(n)    (0x00f0 + (n) * 4)
#define BA0_DCA(n)     (0x0110 + (n) * 0x10)
#define BA0_DCC(n)     (0x0114 + (n) * 0x10)
#define BA0_DBA(n)     (0x0118 + (n) * 0x10)
#define BA0_DBC(n)     (0x011c + (n) * 0x10)
#define BA0_DMR(n)     (0x0150 + (n) * 8)
#define BA0_DCR(n)     (0x0154 + (n) * 8)
#define BA0_FCR(n)     (0x0180 + (n) * 4)
#define BA0_FPDR(n)    (0x0190 + (n) * 4)
#define BA0_FCHS       0x020c
#define BA0_FSIC(n)    (0x0210 + (n) * 4)
#define BA0_CONFIG     0x0300
#define BA0_PMCS       0x0344
#define BA0_CWPR       0x03e0
#define BA0_EPPMC      0x03e4
#define BA0_GPIOR      0x03e8
#define BA0_SPMC       0x03ec
#define BA0_CFLR       0x03f0
#define BA0_IISR       0x03f4
#define BA0_SSVID      0x03fc
#define BA0_CLKCR1     0x0400
#define BA0_SLT12O     0x041c
#define BA0_SERMC      0x0420
#define BA0_SERC1      0x0428
#define BA0_SERC2      0x042c
#define BA0_ACCTL      0x0460
#define BA0_ACSTS      0x0464
#define BA0_ACOSV      0x0468
#define BA0_ACCAD      0x046c
#define BA0_ACCDA      0x0470
#define BA0_ACISV      0x0474
#define BA0_ACSAD      0x0478
#define BA0_ACSDA      0x047c
#define BA0_JSPT       0x0480
#define BA0_JSCTL      0x0484
#define BA0_MIDCR      0x0490
#define BA0_MIDSR      0x0494
#define BA0_MIDWP      0x0498
#define BA0_MIDRP      0x049c
#define BA0_CFGI       0x04b0
#define BA0_SSPM       0x0740
#define BA0_DACSR      0x0744
#define BA0_ADCSR      0x0748
#define BA0_SSCR       0x074c
#define BA0_FMLVC      0x0754
#define BA0_FMRVC      0x0758
#define BA0_SRCSA      0x075c
#define BA0_PPLVC      0x0760
#define BA0_PPRVC      0x0764

#define HISR_INTENA    BIT(31)
#define HISR_MIDI      BIT(22)
#define HISR_FIFOI     BIT(20)
#define HISR_DMAI      BIT(18)
#define HISR_FIFO(n)   BIT(12 + (n))
#define HISR_FIFO_MASK (0xfU << 12)
#define HISR_DMA(n)    BIT(8 + (n))
#define HISR_DMA_MASK  (0xfU << 8)
#define HISR_GPIO_MASK 0x3fU

#define HICR_CHGM      BIT(1)
#define HICR_IEV       BIT(0)

#define HDSR_CH1P      BIT(25)
#define HDSR_DHTC      BIT(17)
#define HDSR_DTC       BIT(16)
#define HDSR_RQ        BIT(7)

#define DMR_DMA        BIT(29)
#define DMR_POLL       BIT(28)
#define DMR_TBC        BIT(25)
#define DMR_CBC        BIT(24)
#define DMR_SWAPC      BIT(22)
#define DMR_SIZE20     BIT(20)
#define DMR_USIGN      BIT(19)
#define DMR_BEND       BIT(18)
#define DMR_MONO       BIT(17)
#define DMR_SIZE8      BIT(16)
#define DMR_DEC        BIT(5)
#define DMR_AUTO       BIT(4)
#define DMR_TR_MASK    (3U << 2)
#define DMR_TR_WRITE   (1U << 2)
#define DMR_TR_READ    (2U << 2)
#define DMR_WMASK      0x335f00fcU

/* The interrupt enables are at the place of their HDSR status bits. */
#define DCR_MSK        BIT(0)
#define DCR_WMASK      (HDSR_DHTC | HDSR_DTC | DCR_MSK)

#define FCR_FEN        BIT(31)
#define FCR_DACZ       BIT(30)
#define FCR_RS(v)      extract32(v, 24, 5)
#define FCR_LS(v)      extract32(v, 16, 5)
#define FCR_SZ(v)      extract32(v, 8, 7)
#define FCR_OF(v)      extract32(v, 0, 7)
#define FCR_SIZE_MASK  0x7f7fU
#define FCR_WMASK      0xff1f7f7fU
#define FCR_DEFAULT    0x1f1f0000U

/* The interrupt enables are 16 bits above their status bits. */
#define FSIC_FIC(v)    extract32(v, 24, 7)
#define FSIC_FOR       BIT(7)
#define FSIC_FUR       BIT(6)
#define FSIC_FSCR      BIT(0)
#define FSIC_WMASK     0x7fc10000U

#define FCHS_LCO       BIT(6)
#define FCHS_FE        BIT(4)
#define FCHS_FF        BIT(3)
#define FCHS_LCI       BIT(0)

/*
 * Slots of the FIFOs and the rate converters: 0 to 9 are the AC-link's output
 * slots 3 to 12, 10 to 18 the primary codec's input slots 3 to 11.
 */
#define SLOT_OUT_LAST  9
#define SLOT_IN        10
#define SLOT_IN_LAST   18
#define SLOT_WAVE_L    29
#define SLOT_WAVE_R    30
#define SLOT_NONE      31

#define EPPMC_D3FPD    BIT(25)
#define EPPMC_PMD0D    BIT(15)
#define EPPMC_FPDN     BIT(14)
#define EPPMC_GWU      BIT(0)
#define EPPMC_WMASK    0xfefcc0fdU
/* What EPPMC switches off in a power state, as bits from its DnART up */
#define PM_ART         BIT(0)
#define PM_DLL         BIT(1)
#define PM_SWC         BIT(2)
#define PM_ALD         BIT(3)
#define PM_JSD         BIT(4)

#define GPIOR_STATUS   0x3fU
#define GPIOR_WMASK    0xffff0c00U

#define SPMC_RSTN      BIT(0)
#define SPMC_ASYN      BIT(1)
#define SPMC_WMASK     0xc383U

#define IISR_VAUXS     BIT(31)
#define IISR_WMASK     0xff8f0f0fU

#define CLKCR1_CLKON   BIT(25)
#define CLKCR1_DLLRDY  BIT(24)
#define CLKCR1_SWCE    BIT(5)
#define CLKCR1_DLLP    BIT(4)
#define CLKCR1_WMASK   0x0003007cU

#define ACCTL_TC       BIT(6)
#define ACCTL_CRW      BIT(4)
#define ACCTL_DCV      BIT(3)
#define ACCTL_VFRM     BIT(2)
#define ACCTL_ESYN     BIT(1)
#define ACCTL_WMASK    0x5eU
#define ACSTS_VSTS     BIT(1)
#define ACSTS_CRDY     BIT(0)

#define SSPM_MIXEN     BIT(6)
#define SSPM_CSRCEN    BIT(5)
#define SSPM_PSRCEN    BIT(4)
#define SSPM_JSEN      BIT(3)
#define SSPM_ACLEN     BIT(2)
#define SSPM_FMEN      BIT(1)

#define VOLUME_MUTE    BIT(7)

#define MIDCR_MRST     BIT(5)
#define MIDCR_MLB      BIT(4)
#define MIDCR_TIE      BIT(3)
#define MIDCR_RIE      BIT(2)
#define MIDCR_RXE      BIT(1)
#define MIDCR_TXE      BIT(0)
#define MIDSR_RDA      BIT(15)
#define MIDSR_TBE      BIT(14)
#define MIDSR_RBE      BIT(7)
#define MIDSR_TBF      BIT(6)

#define CFGI_EEN       BIT(2)
#define CFGI_DOUT      BIT(1)
#define CFGI_CLK       BIT(0)

#define CODEC_SLOT_MAP   0x5e
#define CODEC_SPDIF      0x68
#define CODEC_MUTE       BIT(15)
#define CODEC_MIC_20DB   BIT(6)
#define CODEC_PR0        BIT(8)
#define CODEC_PR1        BIT(9)
#define CODEC_PR2        BIT(10)
#define CODEC_PR3        BIT(11)
#define CODEC_PR4        BIT(12)
#define CODEC_PR5        BIT(13)
#define CODEC_REF        BIT(3)
#define CODEC_ANL        BIT(2)
#define CODEC_DAC        BIT(1)
#define CODEC_ADC        BIT(0)
#define CODEC_DDM        BIT(8)
#define CODEC_AMEN       BIT(7)

#define CS4281_PM_CAP    0x40
#define CS4281_PMC       0x7e21
#define CS4281_CFG_VAUX  (BA0_CWPR - BA0_CONFIG)

/*
 * A DMA engine, its FIFO and the voice for the AC-link slots of the FIFO.
 * @timer moves the samples between memory, the FIFO and @ring at the sample
 * rate.  The audio back end, which asks for more or less data at a time than
 * the channel's loop holds, is on the other side of @ring.
 */
typedef struct CS4281Stream {
    CS4281State *s;
    unsigned n;

    /* HDSR's DHTC and DTC */
    uint32_t hdsr;
    /* FSIC's FOR, FUR and FSCR */
    uint32_t fifo_status;
    uint32_t fifo_rd;
    uint32_t fifo_count;
    /* The last frame that left the FIFO */
    int32_t last_frame[2];
    /* A polled transfer by channel has passed the first channel, @half. */
    bool half_valid;
    int32_t half;

    /* The AC-link moves the FIFO's slots. */
    bool linked;
    bool capture;
    unsigned freq;
    /*
     * The link has moved @frames since the time @start, the last of them at
     * @last, and is @late against its sample rate.
     */
    int64_t start;
    int64_t last;
    int64_t late;
    uint64_t frames;
    QEMUTimer *timer;

    SWVoiceOut *voice_out;
    SWVoiceIn *voice_in;
    unsigned voice_freq;
    int32_t ring[CS4281_RING_FRAMES][2];
    unsigned rpos;
    unsigned used;
    /* The ring has had enough data to serve its reader. */
    bool primed;
    /*
     * From a side of the FIFO to a codec channel: the controller's part of
     * the gain, and the whole of it as a fixed-point number
     */
    double route[2][2];
    int64_t gain[2][2];
} CS4281Stream;

typedef struct CS4281Midi {
    /* MIDSR's RDA and TBE, and the command bits */
    uint32_t status;
    uint8_t tx;
    uint8_t shift;
    bool tx_full;
    bool shifting;
    uint8_t rx[CS4281_MIDI_FIFO];
    uint32_t rx_pos;
    uint32_t rx_count;
    QEMUTimer *timer;
} CS4281Midi;

struct CS4281State {
    PCIDevice parent_obj;

    MemoryRegion ba0;
    MemoryRegion ba1;
    AudioBackend *audio_be;

    uint32_t regs[CS4281_REG_WORDS];
    int32_t fifo[CS4281_FIFO_FRAMES][2];
    uint16_t codec_regs[CS4281_CODEC_REGS];
    bool irq_enabled;
    /* The AC-link has its clock. */
    bool link_on;
    /* AC-link frames with data slots pass. */
    bool frames_on;
    bool joystick_triggered;
    bool dma_active;
    CS4281Stream stream[CS4281_CHANNELS];
    CS4281Midi midi;
};

#define CS_REG(s, reg) ((s)->regs[(reg) >> 2])
#define CODEC_REG(s, reg) ((s)->codec_regs[((reg) & 0x7e) >> 1])

/* Registers that only hold what is written to them */
static const struct {
    uint16_t addr;
    uint32_t reset;
    uint32_t wmask;
} cs4281_regs[] = {
    { BA0_HIMR,   0x00f4ff3f, 0x00f4ff3f },
    { BA0_IIER,   0,          0x00000007 },
    { BA0_CLKCR1, 0,          CLKCR1_WMASK },
    { BA0_SLT12O, 0,          0x000ffffe },
    { BA0_SERMC,  0x00010003, 0x0b3b0030 },
    { BA0_SERC1,  0x00000003, 0 },
    { BA0_SERC2,  0x00000003, 0 },
    { BA0_ACCTL,  0,          ACCTL_WMASK },
    { BA0_ACOSV,  0,          0x000003ff },
    { BA0_ACCAD,  0,          0x0000007f },
    { BA0_ACCDA,  0,          0x0000ffff },
    { BA0_MIDCR,  0,          0x0000003f },
    { BA0_CFGI,   0,          CFGI_EEN | CFGI_DOUT | CFGI_CLK },
    { BA0_SSPM,   0,          0x0000007e },
    { BA0_DACSR,  0,          0x000000ff },
    { BA0_ADCSR,  0,          0x000000ff },
    { BA0_SSCR,   0,          0x008f01a8 },
    { BA0_FMLVC,  0,          0x000000bf },
    { BA0_FMRVC,  0,          0x000000bf },
    { BA0_SRCSA,  0x1f1f1f1f, 0x1f1f1f1f },
    { BA0_PPLVC,  0,          0x000000bf },
    { BA0_PPRVC,  0,          0x000000bf },
};


static uint32_t cs4281_power_state(CS4281State *s)
{
    return pci_get_word(s->parent_obj.config + CS4281_PM_CAP + PCI_PM_CTRL) &
           PCI_PM_CTRL_STATE_MASK;
}

/* The PM_ bits that EPPMC sets for the present power state */
static uint32_t cs4281_power_actions(CS4281State *s)
{
    static const uint8_t shift[] = { 0, 2, 18, 26 };
    uint32_t state = cs4281_power_state(s);

    return state ? extract32(CS_REG(s, BA0_EPPMC), shift[state], 6) : 0;
}

static bool cs4281_powered(CS4281State *s)
{
    uint32_t eppmc = CS_REG(s, BA0_EPPMC);

    return !(eppmc & EPPMC_FPDN) &&
           !((eppmc & EPPMC_D3FPD) && cs4281_power_state(s) == 3);
}

/*
 * GPIOR's status of the pins VOLDN, VOLUP, GPIO1 and GPIO3 as level inputs.
 * Nothing is on them, and they are high.
 */
static uint32_t cs4281_gpio_level(uint32_t gpior)
{
    uint32_t status = 0;
    unsigned i;

    for (i = 0; i < 4; i++) {
        uint32_t ctl = gpior >> (16 + i * 4);
        bool output = i >= 2 && (ctl & BIT(0));

        if (output ? gpior & BIT(8 + i) : ctl & BIT(1)) {
            status |= BIT(i);
        }
    }
    return status;
}

/* The pins whose status is the latch of an edge */
static uint32_t cs4281_gpio_sticky(uint32_t gpior)
{
    uint32_t sticky = 0;
    unsigned i;

    for (i = 0; i < 4; i++) {
        uint32_t ctl = gpior >> (16 + i * 4);

        if ((ctl & BIT(2)) && !(i >= 2 && (ctl & BIT(0)))) {
            sticky |= BIT(i);
        }
    }
    return sticky;
}

static uint32_t cs4281_hisr(CS4281State *s)
{
    uint32_t himr = CS_REG(s, BA0_HIMR);
    uint32_t gpior = CS_REG(s, BA0_GPIOR);
    uint32_t hisr = gpior & cs4281_gpio_sticky(gpior);
    unsigned n;

    for (n = 0; n < CS4281_CHANNELS; n++) {
        CS4281Stream *st = &s->stream[n];

        if (st->hdsr & CS_REG(s, BA0_DCR(n))) {
            hisr |= HISR_DMA(n);
        }
        if (st->fifo_status & (CS_REG(s, BA0_FSIC(n)) >> 16)) {
            hisr |= HISR_FIFO(n);
        }
    }
    if (hisr & ~himr & HISR_DMA_MASK) {
        hisr |= HISR_DMAI;
    }
    if (hisr & ~himr & HISR_FIFO_MASK) {
        hisr |= HISR_FIFOI;
    }
    if (s->midi.status & (MIDSR_RDA | MIDSR_TBE)) {
        hisr |= HISR_MIDI;
    }
    return hisr;
}

static void cs4281_update_irq(CS4281State *s)
{
    uint32_t active = cs4281_hisr(s) & ~CS_REG(s, BA0_HIMR) &
                      (HISR_MIDI | HISR_FIFOI | HISR_DMAI | HISR_GPIO_MASK);

    pci_set_irq(&s->parent_obj, s->irq_enabled && active);
}

/*
 * Serial port
 */

static void cs4281_codec_reset(CS4281State *s)
{
    memset(s->codec_regs, 0, sizeof(s->codec_regs));
    CODEC_REG(s, AC97_Reset) = 0x1990;
    CODEC_REG(s, AC97_Master_Volume_Mute) = 0x8000;
    CODEC_REG(s, AC97_Headphone_Volume_Mute) = 0x8000;
    CODEC_REG(s, AC97_Master_Volume_Mono_Mute) = 0x8000;
    CODEC_REG(s, AC97_Phone_Volume_Mute) = 0x8008;
    CODEC_REG(s, AC97_Mic_Volume_Mute) = 0x8008;
    CODEC_REG(s, AC97_Line_In_Volume_Mute) = 0x8808;
    CODEC_REG(s, AC97_CD_Volume_Mute) = 0x8808;
    CODEC_REG(s, AC97_Video_Volume_Mute) = 0x8808;
    CODEC_REG(s, AC97_Aux_Volume_Mute) = 0x8808;
    CODEC_REG(s, AC97_PCM_Out_Volume_Mute) = 0x8808;
    CODEC_REG(s, AC97_Record_Gain_Mute) = 0x8000;
    CODEC_REG(s, AC97_Powerdown_Ctrl_Stat) = 0x000f;
    CODEC_REG(s, AC97_Extended_Audio_ID) = 0x0200;
    CODEC_REG(s, AC97_PCM_Front_DAC_Rate) = 48000;
    CODEC_REG(s, AC97_PCM_LR_ADC_Rate) = 48000;
    CODEC_REG(s, CODEC_SLOT_MAP) = 0x0080;
    CODEC_REG(s, AC97_Vendor_ID1) = 0x4352;
    CODEC_REG(s, AC97_Vendor_ID2) = 0x5911;
}

/* Bit 5 of an attenuator with five bits sets them all (DS318PP3 Table 2). */
static uint16_t cs4281_codec_volume5(uint16_t value)
{
    uint16_t full = ((value & 0x2020) >> 5) * 0x1f;

    return (value | full) & 0x9f1f;
}

static void cs4281_codec_write(CS4281State *s, uint8_t reg, uint16_t value)
{
    switch (reg) {
    case AC97_Reset:
        cs4281_codec_reset(s);
        return;
    case AC97_Master_Volume_Mute:
        value &= 0xbf3f;
        break;
    case AC97_Headphone_Volume_Mute:
        value = cs4281_codec_volume5(value);
        break;
    case AC97_Master_Volume_Mono_Mute:
        value = cs4281_codec_volume5(value) & 0x801f;
        break;
    case AC97_PC_BEEP_Volume_Mute:
        value &= 0x801e;
        break;
    case AC97_Phone_Volume_Mute:
        value &= 0x801f;
        break;
    case AC97_Mic_Volume_Mute:
        value &= 0x805f;
        break;
    case AC97_Line_In_Volume_Mute:
    case AC97_CD_Volume_Mute:
    case AC97_Video_Volume_Mute:
    case AC97_Aux_Volume_Mute:
    case AC97_PCM_Out_Volume_Mute:
        value &= 0x9f1f;
        break;
    case AC97_Record_Select:
        value &= 0x0707;
        break;
    case AC97_Record_Gain_Mute:
        value &= 0x8f0f;
        break;
    case AC97_General_Purpose:
        value &= 0x2380;
        break;
    case AC97_3D_Control:
        value &= 0x000f;
        break;
    case AC97_Powerdown_Ctrl_Stat:
        value &= 0xff00;
        if (!(value & CODEC_PR3)) {
            value |= CODEC_REF;
            value |= value & CODEC_PR2 ? 0 : CODEC_ANL;
            value |= value & CODEC_PR1 ? 0 : CODEC_DAC;
            value |= value & CODEC_PR0 ? 0 : CODEC_ADC;
        }
        break;
    case CODEC_SLOT_MAP:
        value &= 0x01b0;
        CODEC_REG(s, AC97_Extended_Audio_ID) =
            value & CODEC_AMEN ? 0x0200 : 0;
        break;
    case CODEC_SPDIF:
        value &= 0xcfff;
        break;
    default:
        return;
    }
    CODEC_REG(s, reg) = value;
}

/* The first of the codec's two slots (DS318PP3 Tables 6 and 7), from 0 */
static unsigned cs4281_codec_slot(CS4281State *s)
{
    uint16_t map = CODEC_REG(s, CODEC_SLOT_MAP);

    return map & CODEC_AMEN ? 0 : extract32(map, 4, 2) * 2;
}

/* The bit clock, which the codec drives, and what hangs on it */
static void cs4281_update_link(CS4281State *s)
{
    uint32_t off = cs4281_power_actions(s);
    uint32_t sspm = CS_REG(s, BA0_SSPM);
    uint32_t clkcr1 = CS_REG(s, BA0_CLKCR1) & CLKCR1_WMASK;
    bool enabled = (sspm & SSPM_ACLEN) && !(off & PM_ALD);
    bool link, ready;

    if (!(CS_REG(s, BA0_SPMC) & SPMC_RSTN) || (off & PM_ART)) {
        cs4281_codec_reset(s);
    } else if (!(CODEC_REG(s, AC97_Powerdown_Ctrl_Stat) &
                 (CODEC_PR4 | CODEC_PR5))) {
        clkcr1 |= CLKCR1_CLKON;
        if ((clkcr1 & CLKCR1_DLLP) && !(off & PM_DLL)) {
            clkcr1 |= CLKCR1_DLLRDY;
        }
    }
    CS_REG(s, BA0_CLKCR1) = clkcr1;

    if (!enabled) {
        CS_REG(s, BA0_ACOSV) = 0;
        CS_REG(s, BA0_ACCAD) = 0;
        CS_REG(s, BA0_ACCDA) = 0;
        CS_REG(s, BA0_ACSAD) = 0;
        CS_REG(s, BA0_ACSDA) = 0;
        CS_REG(s, BA0_SLT12O) = 0;
    }
    link = enabled && (clkcr1 & CLKCR1_DLLRDY);
    if (s->link_on && !link) {
        /* XP's driver sets ESYN before the link is on, and that must hold. */
        CS_REG(s, BA0_ACCTL) = 0;
        CS_REG(s, BA0_ACSTS) = 0;
    }
    s->link_on = link;
    ready = link && (CS_REG(s, BA0_ACCTL) & ACCTL_ESYN);
    CS_REG(s, BA0_ACSTS) = (CS_REG(s, BA0_ACSTS) & ACSTS_VSTS) |
                           (ready ? ACSTS_CRDY : 0);
    CS_REG(s, BA0_ACISV) = 0;
    if (ready && (CODEC_REG(s, AC97_Powerdown_Ctrl_Stat) & CODEC_ADC)) {
        CS_REG(s, BA0_ACISV) = 3U << cs4281_codec_slot(s);
    }
    s->frames_on = ready && (clkcr1 & CLKCR1_SWCE) && !(off & PM_SWC);
}

static void cs4281_codec_command(CS4281State *s)
{
    uint32_t acctl = CS_REG(s, BA0_ACCTL);
    uint8_t reg = CS_REG(s, BA0_ACCAD) & 0x7e;

    if ((acctl & (ACCTL_DCV | ACCTL_VFRM)) != (ACCTL_DCV | ACCTL_VFRM) ||
        !(CS_REG(s, BA0_ACSTS) & ACSTS_CRDY)) {
        return;
    }
    CS_REG(s, BA0_ACCTL) &= ~(ACCTL_DCV | ACCTL_TC);
    if (acctl & ACCTL_TC) {
        return;
    }
    if (!(acctl & ACCTL_CRW)) {
        cs4281_codec_write(s, reg, CS_REG(s, BA0_ACCDA));
        cs4281_update_link(s);
    } else if (!(CS_REG(s, BA0_ACSTS) & ACSTS_VSTS)) {
        CS_REG(s, BA0_ACSAD) = reg;
        CS_REG(s, BA0_ACSDA) = CODEC_REG(s, reg);
        CS_REG(s, BA0_ACSTS) |= ACSTS_VSTS;
    }
}

/*
 * Gains
 */

static double cs4281_gain(double db)
{
    return pow(10, db / 20);
}

/* PPLVC, PPRVC, FMLVC and FMRVC: 1.5 dB a step, the last one is mute. */
static double cs4281_mixer_gain(uint32_t volume)
{
    unsigned steps = volume & 0x3f;

    return (volume & VOLUME_MUTE) || steps == 0x3f ? 0 :
           cs4281_gain(steps * -1.5);
}

/* From playback slot @slot to @dac, the number of a codec's output slot */
static double cs4281_slot_gain(CS4281State *s, unsigned slot, unsigned dac)
{
    uint32_t sspm = CS_REG(s, BA0_SSPM);
    uint32_t srcsa = CS_REG(s, BA0_SRCSA);
    double gain = 1;

    if (slot == SLOT_WAVE_L || slot == SLOT_WAVE_R) {
        unsigned right = slot - SLOT_WAVE_L;

        /* The mixer adds these to the converter's slots, instead of FM. */
        if (!(sspm & SSPM_MIXEN) || (sspm & SSPM_FMEN)) {
            return 0;
        }
        slot = extract32(srcsa, right * 8, 5);
        gain = cs4281_mixer_gain(CS_REG(s, BA0_FMLVC + right * 4));
    } else if (sspm & SSPM_MIXEN) {
        if (slot == extract32(srcsa, 0, 5)) {
            gain = cs4281_mixer_gain(CS_REG(s, BA0_PPLVC));
        } else if (slot == extract32(srcsa, 8, 5)) {
            gain = cs4281_mixer_gain(CS_REG(s, BA0_PPRVC));
        }
    }
    if (slot != dac || !(CS_REG(s, BA0_ACOSV) & BIT(slot)) ||
        !(CS_REG(s, BA0_ACCTL) & ACCTL_VFRM)) {
        return 0;
    }
    return gain;
}

static double cs4281_dac_gain(CS4281State *s, bool right)
{
    uint16_t power = CODEC_REG(s, AC97_Powerdown_Ctrl_Stat);
    uint16_t master = CODEC_REG(s, AC97_Master_Volume_Mute);
    uint16_t pcm = CODEC_REG(s, AC97_PCM_Out_Volume_Mute);
    unsigned shift = right ? 0 : 8;
    double db = extract32(master, shift, 6) * -1.5;

    if (!(power & CODEC_DAC) || (master & CODEC_MUTE)) {
        return 0;
    }
    if (!(CODEC_REG(s, CODEC_SLOT_MAP) & CODEC_DDM)) {
        if (!(power & CODEC_ANL) || (pcm & CODEC_MUTE)) {
            return 0;
        }
        db += 12 - extract32(pcm, shift, 5) * 1.5;
    }
    return cs4281_gain(db);
}

/* The host's input is on every input of the codec. */
static double cs4281_adc_gain(CS4281State *s, bool right)
{
    uint16_t record = CODEC_REG(s, AC97_Record_Gain_Mute);
    unsigned shift = right ? 0 : 8;
    double db = extract32(record, shift, 4) * 1.5;

    if (record & CODEC_MUTE) {
        return 0;
    }
    if (!extract32(CODEC_REG(s, AC97_Record_Select), shift, 3) &&
        (CODEC_REG(s, AC97_Mic_Volume_Mute) & CODEC_MIC_20DB)) {
        db += 20;
    }
    return cs4281_gain(db);
}

static void cs4281_stream_gain(CS4281Stream *st)
{
    CS4281State *s = st->s;
    uint32_t fcr = CS_REG(s, BA0_FCR(st->n));
    unsigned slot[2] = { FCR_LS(fcr), FCR_RS(fcr) };
    unsigned first = cs4281_codec_slot(s);
    unsigned side, ch;

    for (ch = 0; ch < 2; ch++) {
        double codec = st->capture ? cs4281_adc_gain(s, ch) :
                                     cs4281_dac_gain(s, ch);

        for (side = 0; side < 2; side++) {
            /* The ring's last samples keep the way that they had. */
            if (st->linked) {
                st->route[side][ch] = st->capture ?
                    slot[side] == SLOT_IN + first + ch :
                    cs4281_slot_gain(s, slot[side], first + ch);
            }
            st->gain[side][ch] = llrint(st->route[side][ch] * codec *
                                        (1 << 24));
        }
    }
}

static int32_t cs4281_mix(int32_t a, int64_t gain_a, int32_t b, int64_t gain_b)
{
    int64_t sum = (a * gain_a + b * gain_b) >> 24;

    return MIN(MAX(sum, INT32_MIN), INT32_MAX);
}

/* DACSR and ADCSR */
static unsigned cs4281_rate(uint32_t code)
{
    /*
     * The converter's dividers give 44122, 22061 and 11026 Hz for codes 1, 2
     * and 4.  With the nominal rates a back end at one of them has nothing to
     * convert.
     */
    static const unsigned fixed[] = {
        48000, 44100, 22050, 16000, 11025, 8000,
    };

    if (code < ARRAY_SIZE(fixed)) {
        return fixed[code];
    }
    return code < 32 ? 48000 : 1536000 / code;
}

static unsigned cs4281_stream_freq(CS4281Stream *st)
{
    CS4281State *s = st->s;
    uint32_t sspm = CS_REG(s, BA0_SSPM);
    uint32_t fcr = CS_REG(s, BA0_FCR(st->n));
    uint32_t srcsa = CS_REG(s, BA0_SRCSA) >> (st->capture ? 16 : 0);
    uint32_t enable = st->capture ? SSPM_CSRCEN : SSPM_MIXEN | SSPM_PSRCEN;

    if ((sspm & enable) == enable &&
        ((FCR_LS(fcr) != SLOT_NONE &&
          FCR_LS(fcr) == extract32(srcsa, 0, 5)) ||
         (FCR_RS(fcr) != SLOT_NONE &&
          FCR_RS(fcr) == extract32(srcsa, 8, 5)))) {
        return cs4281_rate(CS_REG(s, st->capture ? BA0_ADCSR : BA0_DACSR));
    }
    return 48000;
}

/*
 * FIFOs
 */

static int32_t *cs4281_fifo_frame(CS4281Stream *st, uint32_t index)
{
    uint32_t fcr = CS_REG(st->s, BA0_FCR(st->n));

    return st->s->fifo[(FCR_OF(fcr) + (st->fifo_rd + index) % FCR_SZ(fcr)) %
                       CS4281_FIFO_FRAMES];
}

static uint32_t cs4281_fifo_space(CS4281Stream *st)
{
    return FCR_SZ(CS_REG(st->s, BA0_FCR(st->n))) - st->fifo_count;
}

static void cs4281_fifo_put(CS4281Stream *st, int32_t left, int32_t right)
{
    int32_t *frame;

    if (!cs4281_fifo_space(st)) {
        st->fifo_status |= FSIC_FOR;
        return;
    }
    frame = cs4281_fifo_frame(st, st->fifo_count++);
    frame[0] = left & CS4281_SAMPLE_MASK;
    frame[1] = right & CS4281_SAMPLE_MASK;
}

/* The frame that a read of the FIFO gives */
static void cs4281_fifo_peek(CS4281Stream *st, int32_t frame[2])
{
    if (st->fifo_count) {
        memcpy(frame, cs4281_fifo_frame(st, 0), sizeof(st->last_frame));
    } else if (CS_REG(st->s, BA0_FCR(st->n)) & FCR_DACZ) {
        memset(frame, 0, sizeof(st->last_frame));
    } else {
        memcpy(frame, st->last_frame, sizeof(st->last_frame));
    }
}

static void cs4281_fifo_get(CS4281Stream *st, int32_t frame[2])
{
    cs4281_fifo_peek(st, frame);
    if (st->fifo_count) {
        memcpy(st->last_frame, frame, sizeof(st->last_frame));
        st->fifo_rd = (st->fifo_rd + 1) %
                      FCR_SZ(CS_REG(st->s, BA0_FCR(st->n)));
        st->fifo_count--;
    } else {
        st->fifo_status |= FSIC_FUR;
    }
}

static void cs4281_fifo_flush(CS4281Stream *st)
{
    st->fifo_rd = 0;
    st->fifo_count = 0;
    st->fifo_status = 0;
    st->half_valid = false;
    memset(st->last_frame, 0, sizeof(st->last_frame));
}

/* The FIFO's count has been at each value from @low to @high. */
static void cs4281_fifo_counted(CS4281Stream *st, uint32_t low, uint32_t high)
{
    uint32_t count = FSIC_FIC(CS_REG(st->s, BA0_FSIC(st->n)));

    if (count >= low && count <= high) {
        st->fifo_status |= FSIC_FSCR;
    }
}

/*
 * Formats of the samples in memory
 */

static unsigned cs4281_channel_bytes(uint32_t dmr)
{
    return dmr & DMR_SIZE8 ? 1 : dmr & DMR_SIZE20 ? 4 : 2;
}

static int32_t cs4281_decode(uint32_t dmr, const uint8_t *p)
{
    bool big = dmr & DMR_BEND;
    uint32_t value;

    if (dmr & DMR_SIZE8) {
        value = (uint32_t)*p << 24;
    } else if (dmr & DMR_SIZE20) {
        value = big ? ldl_be_p(p) : ldl_le_p(p);
    } else {
        value = (uint32_t)(big ? lduw_be_p(p) : lduw_le_p(p)) << 16;
    }
    return value ^ (dmr & DMR_USIGN ? BIT(31) : 0);
}

static void cs4281_encode(uint32_t dmr, uint8_t *p, uint32_t value)
{
    bool big = dmr & DMR_BEND;

    value ^= dmr & DMR_USIGN ? BIT(31) : 0;
    if (dmr & DMR_SIZE8) {
        *p = value >> 24;
    } else if (dmr & DMR_SIZE20) {
        big ? stl_be_p(p, value) : stl_le_p(p, value);
    } else {
        big ? stw_be_p(p, value >> 16) : stw_le_p(p, value >> 16);
    }
}

/*
 * DMA engines
 */

/* The engine can move data now. */
static bool cs4281_dma_on(CS4281Stream *st)
{
    CS4281State *s = st->s;
    uint32_t dmr = CS_REG(s, BA0_DMR(st->n));

    return st->linked && (dmr & DMR_DMA) &&
           !(CS_REG(s, BA0_DCR(st->n)) & DCR_MSK) &&
           (dmr & DMR_TR_MASK) == (st->capture ? DMR_TR_WRITE :
                                                 DMR_TR_READ) &&
           (pci_get_word(s->parent_obj.config + PCI_COMMAND) &
            PCI_COMMAND_MASTER);
}

/* The current count goes down by this for a frame. */
static unsigned cs4281_dma_step(uint32_t dmr)
{
    return (dmr & (DMR_CBC | DMR_MONO)) == DMR_CBC ? 2 : 1;
}

/* The frames up to the engine's next half or terminal count */
static uint64_t cs4281_dma_event_frames(CS4281Stream *st)
{
    uint64_t count = CS_REG(st->s, BA0_DCC(st->n));
    uint32_t half = CS_REG(st->s, BA0_DBC(st->n)) / 2;

    return DIV_ROUND_UP(count > half ? count - half : count + 1,
                        cs4281_dma_step(CS_REG(st->s, BA0_DMR(st->n))));
}

/* Returns true at a half or terminal count. */
static bool cs4281_dma_advance(CS4281Stream *st, uint32_t frames)
{
    CS4281State *s = st->s;
    uint32_t dmr = CS_REG(s, BA0_DMR(st->n));
    uint32_t base = CS_REG(s, BA0_DBC(st->n));
    uint32_t count = CS_REG(s, BA0_DCC(st->n));
    uint32_t moved = frames * cs4281_dma_step(dmr);
    uint32_t bytes = frames * cs4281_channel_bytes(dmr) *
                     (dmr & DMR_MONO ? 1 : 2);
    uint32_t status = 0;

    CS_REG(s, BA0_DCA(st->n)) += dmr & DMR_DEC ? -bytes : bytes;
    CS_REG(s, BA0_DCC(st->n)) = count - moved;
    if (count > base / 2 && (moved > count || count - moved <= base / 2)) {
        status |= HDSR_DHTC;
    }
    if (moved > count) {
        status |= HDSR_DTC;
        if (dmr & DMR_AUTO) {
            CS_REG(s, BA0_DCA(st->n)) = CS_REG(s, BA0_DBA(st->n));
            CS_REG(s, BA0_DCC(st->n)) = base;
        } else {
            CS_REG(s, BA0_DCR(st->n)) |= DCR_MSK;
        }
    }
    if (!status) {
        return false;
    }
    st->hdsr |= status;
    cs4281_update_irq(s);
    return true;
}

static bool cs4281_dma_transfer(CS4281Stream *st, uint32_t frames)
{
    CS4281State *s = st->s;
    PCIDevice *pdev = &s->parent_obj;
    uint32_t dmr = CS_REG(s, BA0_DMR(st->n));
    dma_addr_t address = CS_REG(s, BA0_DCA(st->n));
    unsigned bytes = cs4281_channel_bytes(dmr);
    unsigned stride = dmr & DMR_MONO ? bytes : bytes * 2;
    /* The offsets of the left and the right sample */
    unsigned at[2] = { 0, dmr & DMR_MONO ? 0 : bytes };
    uint8_t buffer[CS4281_FIFO_FRAMES * 8];
    MemTxResult result;
    unsigned i;

    /*
     * A decrement is by sample, or by channel for a frame that needs two
     * transactions: the second channel is then below the first one.
     */
    if ((dmr & (DMR_DEC | DMR_MONO)) == DMR_DEC &&
        ((dmr & DMR_TBC) || bytes == 4 ||
         (CS_REG(s, BA0_DBA(st->n)) & bytes))) {
        address = (uint32_t)(address - bytes);
        at[0] = bytes;
        at[1] = 0;
    }
    if ((dmr & DMR_SWAPC) && !(dmr & DMR_MONO)) {
        unsigned left = at[0];

        at[0] = at[1];
        at[1] = left;
    }

    if (st->capture) {
        bool swapped = (dmr & DMR_SWAPC) && (dmr & DMR_MONO);

        for (i = 0; i < frames; i++) {
            int32_t frame[2];

            cs4281_fifo_get(st, frame);
            cs4281_encode(dmr, buffer + i * stride + at[1], frame[1]);
            if (!swapped) {
                cs4281_encode(dmr, buffer + i * stride + at[0], frame[0]);
            }
        }
        result = pci_dma_write(pdev, address, buffer, frames * stride);
    } else {
        result = pci_dma_read(pdev, address, buffer, frames * stride);
        for (i = 0; i < frames && result == MEMTX_OK; i++) {
            cs4281_fifo_put(st, cs4281_decode(dmr, buffer + i * stride +
                                              at[0]),
                            cs4281_decode(dmr, buffer + i * stride + at[1]));
        }
    }
    if (result != MEMTX_OK) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "cs4281: channel %u PCI DMA transaction failed\n",
                      st->n);
        pci_word_test_and_set_mask(pdev->config + PCI_STATUS,
                                   PCI_STATUS_REC_MASTER_ABORT);
        CS_REG(s, BA0_DCR(st->n)) |= DCR_MSK;
        return false;
    }
    return true;
}

/*
 * Let the engine fill the FIFO, or empty it for a capture, but not past a half
 * or terminal count.
 */
static void cs4281_dma_move(CS4281Stream *st)
{
    MemReentrancyGuard *guard = &DEVICE(st->s)->mem_reentrancy_guard;
    bool engaged = guard->engaged_in_io;

    if (st->s->dma_active) {
        return;
    }
    /*
     * An engine cannot reach the controller's own registers, nor start another
     * transfer through the configuration space.
     */
    guard->engaged_in_io = true;
    st->s->dma_active = true;
    while (cs4281_dma_on(st)) {
        uint32_t frames = st->capture ? st->fifo_count :
                                        cs4281_fifo_space(st);

        frames = MIN(frames, cs4281_dma_event_frames(st));
        if (frames && (CS_REG(st->s, BA0_DMR(st->n)) & DMR_DEC)) {
            frames = 1;
        }
        if (!frames || !cs4281_dma_transfer(st, frames) ||
            cs4281_dma_advance(st, frames)) {
            break;
        }
    }
    st->s->dma_active = false;
    guard->engaged_in_io = engaged;
}

/*
 * Polled transfers through FPDR.  Data of a stereo format that go by channel
 * come in two accesses.
 */
static bool cs4281_polled(CS4281Stream *st, uint32_t direction)
{
    uint32_t dmr = CS_REG(st->s, BA0_DMR(st->n));

    return (dmr & (DMR_DMA | DMR_POLL)) == DMR_POLL &&
           (dmr & DMR_TR_MASK) == direction &&
           (CS_REG(st->s, BA0_FCR(st->n)) & FCR_FEN);
}

static bool cs4281_by_channel(uint32_t dmr)
{
    return !(dmr & DMR_MONO) &&
           ((dmr & DMR_TBC) || cs4281_channel_bytes(dmr) == 4);
}

static void cs4281_polled_write(CS4281Stream *st, uint32_t value)
{
    uint32_t dmr = CS_REG(st->s, BA0_DMR(st->n));
    int32_t first, second;
    uint8_t data[4];

    if (!cs4281_polled(st, DMR_TR_READ)) {
        return;
    }
    stl_le_p(data, value);
    first = cs4281_decode(dmr, data);
    second = first;
    if (cs4281_by_channel(dmr)) {
        st->half_valid = !st->half_valid;
        if (st->half_valid) {
            st->half = first;
            return;
        }
        first = st->half;
    } else if (!(dmr & DMR_MONO)) {
        second = cs4281_decode(dmr, data + cs4281_channel_bytes(dmr));
    }
    if (dmr & DMR_SWAPC) {
        cs4281_fifo_put(st, second, first);
    } else {
        cs4281_fifo_put(st, first, second);
    }
    cs4281_fifo_counted(st, st->fifo_count, st->fifo_count);
}

static uint32_t cs4281_polled_read(CS4281Stream *st)
{
    uint32_t dmr = CS_REG(st->s, BA0_DMR(st->n));
    unsigned first = dmr & DMR_SWAPC ? 1 : 0;
    uint8_t data[4] = { 0 };
    int32_t frame[2];

    if (!cs4281_polled(st, DMR_TR_WRITE)) {
        return 0;
    }
    if (cs4281_by_channel(dmr)) {
        st->half_valid = !st->half_valid;
        if (st->half_valid) {
            cs4281_fifo_peek(st, frame);
            cs4281_encode(dmr, data, frame[first]);
            return ldl_le_p(data);
        }
        cs4281_fifo_get(st, frame);
        cs4281_encode(dmr, data, frame[!first]);
    } else {
        cs4281_fifo_get(st, frame);
        cs4281_encode(dmr, data, frame[first]);
        if (!(dmr & DMR_MONO)) {
            cs4281_encode(dmr, data + cs4281_channel_bytes(dmr),
                          frame[!first]);
        }
    }
    cs4281_fifo_counted(st, st->fifo_count, st->fifo_count);
    return ldl_le_p(data);
}

/*
 * Streams
 */

/* Samples pass, or come soon. */
static bool cs4281_stream_busy(CS4281Stream *st)
{
    return st->linked &&
           (cs4281_dma_on(st) || (!st->capture && st->fifo_count) ||
            cs4281_polled(st, st->capture ? DMR_TR_WRITE : DMR_TR_READ));
}

/* A ring that ran empty first collects some data again. */
static bool cs4281_ring_ready(CS4281Stream *st)
{
    if (!st->used) {
        st->primed = false;
    } else if (!cs4281_stream_busy(st) ||
               st->used >= st->voice_freq * CS4281_PRIME_MS / 1000) {
        st->primed = true;
    }
    return st->primed;
}

static void cs4281_ring_put(CS4281Stream *st, const int32_t frame[2])
{
    if (st->used < CS4281_RING_FRAMES) {
        memcpy(st->ring[(st->rpos + st->used++) % CS4281_RING_FRAMES], frame,
               sizeof(st->ring[0]));
    }
}

static void cs4281_ring_drop(CS4281Stream *st, unsigned frames)
{
    st->rpos = (st->rpos + frames) % CS4281_RING_FRAMES;
    st->used -= frames;
}

static int64_t cs4281_stream_time(CS4281Stream *st, uint64_t frames)
{
    return st->start + muldiv64_round_up(frames, NANOSECONDS_PER_SECOND,
                                         st->freq);
}

/* The frames that the link can move before the FIFO overruns or underruns */
static uint32_t cs4281_link_frames(CS4281Stream *st)
{
    return st->capture ? cs4281_fifo_space(st) : st->fifo_count;
}

/* The frames of the link up to the next event of the DMA engine or the FIFO */
static uint64_t cs4281_event_frames(CS4281Stream *st)
{
    uint32_t fsic = CS_REG(st->s, BA0_FSIC(st->n));
    uint32_t ahead = cs4281_link_frames(st);

    if (cs4281_dma_on(st)) {
        uint32_t ready = st->capture ? st->fifo_count : cs4281_fifo_space(st);
        uint64_t frames = cs4281_dma_event_frames(st);

        return frames > ready ? frames - ready : 1;
    }
    if (fsic & (FSIC_FSCR << 16)) {
        uint32_t frames = st->capture ? FSIC_FIC(fsic) - st->fifo_count :
                                        st->fifo_count - FSIC_FIC(fsic);

        if (frames && frames <= ahead) {
            return frames;
        }
    }
    return ahead + 1;
}

/* Move @frames over the AC-link. */
static void cs4281_link_move(CS4281Stream *st, uint32_t frames)
{
    bool ready = st->capture && cs4281_ring_ready(st);

    while (frames--) {
        int32_t frame[2] = { 0 };

        if (!st->capture) {
            cs4281_fifo_get(st, frame);
            cs4281_ring_put(st, frame);
            continue;
        }
        if (ready && st->used) {
            const int32_t *in = st->ring[st->rpos];

            frame[0] = cs4281_mix(in[0], st->gain[0][0],
                                  in[1], st->gain[0][1]);
            frame[1] = cs4281_mix(in[0], st->gain[1][0],
                                  in[1], st->gain[1][1]);
            cs4281_ring_drop(st, 1);
        }
        cs4281_fifo_put(st, frame[0], frame[1]);
    }
}

/*
 * Move the samples of the time up to now, but not past an event.  The event is
 * at the time of its interrupt, and the samples behind it are later by the
 * time that the host was late: a driver with a loop of 20 ms has them ready
 * only after that interrupt.  The link then runs faster by an eighth until it
 * has made up for the delay.
 */
static void cs4281_stream_run(CS4281Stream *st)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint64_t due, todo, event;
    int64_t gain;

    if (!st->linked || now <= st->last) {
        return;
    }
    gain = MIN(st->late, (now - st->last) / 8);
    st->late -= gain;
    st->start -= gain;
    st->last = now;

    cs4281_dma_move(st);
    due = muldiv64(now - st->start, st->freq, NANOSECONDS_PER_SECOND);
    if (due <= st->frames) {
        return;
    }
    if (!cs4281_link_frames(st) && !cs4281_dma_on(st)) {
        st->fifo_status |= st->capture ? FSIC_FOR : FSIC_FUR;
        st->frames = due;
        cs4281_update_irq(st->s);
        return;
    }
    event = cs4281_event_frames(st);
    todo = MIN(due - st->frames, event);
    st->frames += todo;
    event -= todo;
    while (todo) {
        uint32_t before = st->fifo_count;
        uint32_t frames = MIN(todo, MAX(cs4281_link_frames(st), 1));
        bool dma = cs4281_dma_on(st);

        cs4281_link_move(st, frames);
        todo -= frames;
        /* A running engine makes good for each frame at once. */
        if (st->capture) {
            cs4281_fifo_counted(st, before + 1,
                                dma ? before + 1 : st->fifo_count);
        } else if (before) {
            cs4281_fifo_counted(st, dma ? before - 1 : st->fifo_count,
                                before - 1);
        }
        if (dma) {
            cs4281_dma_move(st);
            cs4281_fifo_counted(st, st->fifo_count, st->fifo_count);
        }
    }
    cs4281_update_irq(st->s);
    if (!event) {
        int64_t late = now - cs4281_stream_time(st, st->frames);

        if (late > 0) {
            st->start += late;
            st->late = MIN(st->late + late, CS4281_LATE_NS);
        }
    }
}

/* Set the timer to the next event. */
static void cs4281_stream_arm(CS4281Stream *st)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t wait;

    if (st->linked && !cs4281_link_frames(st) && !cs4281_dma_on(st)) {
        uint32_t flag = st->capture ? FSIC_FOR : FSIC_FUR;

        /* Nothing more happens than that the flag is set again and again. */
        if ((st->fifo_status & flag) ||
            !(CS_REG(st->s, BA0_FSIC(st->n)) & (flag << 16))) {
            timer_del(st->timer);
            return;
        }
    } else if (!st->linked) {
        timer_del(st->timer);
        return;
    }
    wait = cs4281_stream_time(st, st->frames + cs4281_event_frames(st)) - now;
    wait -= MIN(st->late, wait / 9);
    timer_mod(st->timer, now + MIN(wait + 1, CS4281_STEP_NS));
}

static void cs4281_playback_callback(void *opaque, int free)
{
    CS4281Stream *st = opaque;
    int32_t buffer[512][2];

    while (free >= sizeof(buffer[0]) && cs4281_ring_ready(st)) {
        unsigned frames = MIN(MIN(st->used, ARRAY_SIZE(buffer)),
                              free / sizeof(buffer[0]));
        unsigned i, ch;
        size_t bytes;

        for (i = 0; i < frames; i++) {
            const int32_t *in = st->ring[(st->rpos + i) % CS4281_RING_FRAMES];

            for (ch = 0; ch < 2; ch++) {
                buffer[i][ch] = cs4281_mix(in[0], st->gain[0][ch],
                                           in[1], st->gain[1][ch]);
            }
        }
        bytes = audio_be_write(st->s->audio_be, st->voice_out, buffer,
                               frames * sizeof(buffer[0]));
        if (!bytes) {
            return;
        }
        cs4281_ring_drop(st, bytes / sizeof(buffer[0]));
        free -= bytes;
    }
    if (!st->used && !cs4281_stream_busy(st)) {
        audio_be_set_active_out(st->s->audio_be, st->voice_out, false);
    }
}

static void cs4281_capture_callback(void *opaque, int avail)
{
    CS4281Stream *st = opaque;
    int32_t buffer[512][2];

    while (avail > 0) {
        size_t bytes = audio_be_read(st->s->audio_be, st->voice_in, buffer,
                                     MIN((size_t)avail, sizeof(buffer)));
        unsigned i;

        if (!bytes) {
            break;
        }
        for (i = 0; i < bytes / sizeof(buffer[0]); i++) {
            cs4281_ring_put(st, buffer[i]);
        }
        avail -= bytes;
    }
}

static void cs4281_open_voice(CS4281Stream *st)
{
    AudioBackend *be = st->s->audio_be;
    struct audsettings settings = {
        .freq = st->freq,
        .nchannels = 2,
        .fmt = AUDIO_FORMAT_S32,
        .big_endian = HOST_BIG_ENDIAN,
    };

    if (st->voice_freq == st->freq &&
        (st->capture ? st->voice_in != NULL : st->voice_out != NULL)) {
        return;
    }
    if (st->capture) {
        audio_be_close_out(be, st->voice_out);
        st->voice_out = NULL;
        st->voice_in = audio_be_open_in(be, st->voice_in, "cs4281.capture",
                                        st, cs4281_capture_callback,
                                        &settings);
    } else {
        audio_be_close_in(be, st->voice_in);
        st->voice_in = NULL;
        st->voice_out = audio_be_open_out(be, st->voice_out,
                                          "cs4281.playback", st,
                                          cs4281_playback_callback,
                                          &settings);
    }
    st->voice_freq = st->freq;
    st->rpos = 0;
    st->used = 0;
    st->primed = false;
}

/* Playback goes to any output slot, a capture needs the codec's data. */
static bool cs4281_slot_linked(CS4281State *s, unsigned slot, bool capture)
{
    if (slot == SLOT_NONE) {
        return true;
    }
    if (capture) {
        return slot >= SLOT_IN && slot <= SLOT_IN_LAST &&
               (CS_REG(s, BA0_ACISV) & BIT(slot - SLOT_IN));
    }
    return slot <= SLOT_OUT_LAST || slot == SLOT_WAVE_L ||
           slot == SLOT_WAVE_R;
}

static void cs4281_stream_update(CS4281Stream *st)
{
    CS4281State *s = st->s;
    uint32_t fcr = CS_REG(s, BA0_FCR(st->n));
    unsigned left = FCR_LS(fcr);
    unsigned right = FCR_RS(fcr);
    unsigned slot = left == SLOT_NONE ? right : left;
    bool capture = slot >= SLOT_IN && slot < SLOT_WAVE_L;
    bool linked = s->frames_on && (fcr & FCR_FEN) && slot != SLOT_NONE &&
                  cs4281_slot_linked(s, left, capture) &&
                  cs4281_slot_linked(s, right, capture);
    bool busy;

    if (linked) {
        bool restart = !st->linked || st->capture != capture;
        unsigned freq = st->freq;

        st->capture = capture;
        st->freq = cs4281_stream_freq(st);
        if (restart || st->freq != freq) {
            st->start = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            st->last = st->start;
            st->late = 0;
            st->frames = 0;
        }
        if (restart && capture) {
            st->used = 0;
        }
    }
    st->linked = linked;
    cs4281_stream_gain(st);
    cs4281_dma_move(st);

    busy = cs4281_stream_busy(st);
    if (busy) {
        cs4281_open_voice(st);
    }
    if (st->voice_out) {
        /* The callback stops the voice behind the last samples. */
        audio_be_set_active_out(s->audio_be, st->voice_out,
                                busy || st->used);
    }
    if (st->voice_in) {
        audio_be_set_active_in(s->audio_be, st->voice_in, busy);
    }
    cs4281_stream_arm(st);
}

static void cs4281_stream_timer(void *opaque)
{
    CS4281Stream *st = opaque;

    cs4281_stream_run(st);
    cs4281_stream_update(st);
    cs4281_update_irq(st->s);
}

/*
 * MIDI port
 */

static void cs4281_midi_receive(CS4281Midi *midi, uint32_t midcr,
                                uint8_t data)
{
    if (!(midcr & MIDCR_RXE)) {
        return;
    }
    if (midi->rx_count == CS4281_MIDI_FIFO) {
        midi->rx_count--;
    } else if (!midi->rx_count && (midcr & MIDCR_RIE)) {
        midi->status |= MIDSR_RDA;
    }
    midi->rx[(midi->rx_pos + midi->rx_count++) % CS4281_MIDI_FIFO] = data;
}

static void cs4281_midi_update(CS4281State *s)
{
    CS4281Midi *midi = &s->midi;
    uint32_t midcr = CS_REG(s, BA0_MIDCR);

    if ((midcr & MIDCR_MRST) || !(midcr & (MIDCR_RXE | MIDCR_TXE))) {
        midi->status &= ~(MIDSR_RDA | MIDSR_TBE);
        midi->tx_full = false;
        midi->shifting = false;
        midi->rx_count = 0;
        timer_del(midi->timer);
        return;
    }
    if (!(midcr & MIDCR_RIE)) {
        midi->status &= ~MIDSR_RDA;
    }
    if (!(midcr & MIDCR_TIE)) {
        midi->status &= ~MIDSR_TBE;
    }
    if (midi->tx_full && !midi->shifting && (midcr & MIDCR_TXE) &&
        (CS_REG(s, BA0_CLKCR1) & CLKCR1_CLKON)) {
        midi->shift = midi->tx;
        midi->tx_full = false;
        midi->shifting = true;
        if (midcr & MIDCR_TIE) {
            midi->status |= MIDSR_TBE;
        }
        timer_mod(midi->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                               CS4281_MIDI_BYTE_NS);
    }
}

static void cs4281_midi_timer(void *opaque)
{
    CS4281State *s = opaque;
    uint32_t midcr = CS_REG(s, BA0_MIDCR);

    s->midi.shifting = false;
    if (midcr & MIDCR_MLB) {
        cs4281_midi_receive(&s->midi, midcr, s->midi.shift);
    }
    cs4281_midi_update(s);
    cs4281_update_irq(s);
}

static uint32_t cs4281_midi_status(CS4281Midi *midi)
{
    return midi->status | (midi->rx_count ? 0 : MIDSR_RBE) |
           (midi->tx_full ? MIDSR_TBF : 0);
}

/*
 * Registers
 */

static void cs4281_core_reset(CS4281State *s)
{
    unsigned i;

    memset(s->regs, 0, BA0_CONFIG);
    memset(&CS_REG(s, BA0_CLKCR1), 0, CS4281_BA0_SIZE - BA0_CLKCR1);
    for (i = 0; i < ARRAY_SIZE(cs4281_regs); i++) {
        CS_REG(s, cs4281_regs[i].addr) = cs4281_regs[i].reset;
    }
    for (i = 0; i < CS4281_CHANNELS; i++) {
        CS_REG(s, BA0_FCR(i)) = FCR_DEFAULT;
        s->stream[i].hdsr = 0;
        cs4281_fifo_flush(&s->stream[i]);
    }
    s->irq_enabled = false;
    s->joystick_triggered = false;
    s->midi.status = 0;
}

/* The state that follows from the registers */
static void cs4281_update(CS4281State *s)
{
    uint8_t *config = s->parent_obj.config;
    uint32_t iisr = CS_REG(s, BA0_IISR);
    unsigned n;

    /* PMC shows the auxiliary power that the BIOS set in IISR. */
    pci_set_word(config + CS4281_PM_CAP + PCI_PM_PMC,
                 CS4281_PMC | (iisr & IISR_VAUXS ? BIT(15) : 0) |
                 extract32(iisr, 28, 3) << 6 | extract32(iisr, 27, 1) << 4);
    if (!(pci_get_word(config + CS4281_PM_CAP + PCI_PM_CTRL) &
          PCI_PM_CTRL_PME_STATUS)) {
        CS_REG(s, BA0_EPPMC) &= ~EPPMC_GWU;
    }
    if (!cs4281_powered(s)) {
        cs4281_core_reset(s);
    }
    if (!(CS_REG(s, BA0_SSPM) & SSPM_JSEN) ||
        (cs4281_power_actions(s) & PM_JSD)) {
        CS_REG(s, BA0_JSCTL) = 0;
        s->joystick_triggered = false;
    }
    cs4281_update_link(s);
    cs4281_codec_command(s);
    cs4281_midi_update(s);
    for (n = 0; n < CS4281_CHANNELS; n++) {
        cs4281_stream_update(&s->stream[n]);
    }
    cs4281_update_irq(s);
}

/* The registers on auxiliary power, which are also in configuration space */
static uint32_t cs4281_vaux_value(CS4281State *s, hwaddr addr)
{
    uint32_t value = CS_REG(s, addr);

    switch (addr) {
    case BA0_EPPMC:
        return value | cs4281_power_state(s) << 8;
    case BA0_GPIOR:
        return (value & (GPIOR_WMASK | cs4281_gpio_sticky(value))) |
               (cs4281_gpio_level(value) & ~cs4281_gpio_sticky(value));
    default:
        return value;
    }
}

static void cs4281_vaux_write(CS4281State *s, hwaddr addr, uint32_t value,
                              uint32_t mask)
{
    uint8_t *config = s->parent_obj.config;
    uint32_t old = CS_REG(s, addr);

    value = (value & mask) | (cs4281_vaux_value(s, addr) & ~mask);
    switch (addr) {
    case BA0_CWPR:
        value &= 0xffff;
        break;
    case BA0_EPPMC:
        value = (value & EPPMC_WMASK) | (old & EPPMC_GWU);
        if (value & ~old & EPPMC_GWU) {
            pci_word_test_and_set_mask(config + CS4281_PM_CAP + PCI_PM_CTRL,
                                       PCI_PM_CTRL_PME_STATUS);
        }
        break;
    case BA0_GPIOR:
        /* A write of 0 clears a latch, and the pin's active edge sets it. */
        value = (value & GPIOR_WMASK) | (old & value & GPIOR_STATUS);
        value |= cs4281_gpio_level(value) & ~cs4281_gpio_level(old) &
                 cs4281_gpio_sticky(value);
        break;
    case BA0_SPMC:
        value &= SPMC_WMASK;
        if ((old & ~value & SPMC_ASYN) &&
            !(CODEC_REG(s, AC97_Powerdown_Ctrl_Stat) & CODEC_PR5)) {
            /* Warm reset of the codec */
            CODEC_REG(s, AC97_Powerdown_Ctrl_Stat) &= ~CODEC_PR4;
        }
        break;
    case BA0_CFLR:
        break;
    case BA0_IISR:
        value &= IISR_WMASK;
        break;
    case BA0_SSVID:
        pci_set_long(config + PCI_SUBSYSTEM_VENDOR_ID, value);
        break;
    default:
        return;
    }
    CS_REG(s, addr) = value;
}

static uint32_t cs4281_config_read(PCIDevice *pdev, uint32_t address,
                                   int length)
{
    CS4281State *s = CS4281(pdev);
    unsigned offset;

    for (offset = CS4281_CFG_VAUX; offset < PCI_CONFIG_SPACE_SIZE;
         offset += 4) {
        pci_set_long(pdev->config + offset,
                     cs4281_vaux_value(s, BA0_CONFIG + offset));
    }
    return pci_default_read_config(pdev, address, length);
}

static void cs4281_config_write(PCIDevice *pdev, uint32_t address,
                                uint32_t value, int length)
{
    CS4281State *s = CS4281(pdev);
    uint32_t offset = address & ~3;
    unsigned shift = (address & 3) * 8;
    unsigned n;

    trace_cs4281_config_write(address, value, length);
    for (n = 0; n < CS4281_CHANNELS; n++) {
        cs4281_stream_run(&s->stream[n]);
    }
    pci_default_write_config(pdev, address, value, length);
    if (offset == CS4281_CFG_VAUX ||
        (offset > CS4281_CFG_VAUX && CS_REG(s, BA0_CWPR) == 0x4281)) {
        cs4281_vaux_write(s, BA0_CONFIG + offset, value << shift,
                          MAKE_64BIT_MASK(shift, length * 8));
    }
    cs4281_update(s);
}

static uint32_t cs4281_fchs(CS4281State *s)
{
    uint32_t value = 0;
    unsigned n;

    for (n = 0; n < CS4281_CHANNELS; n++) {
        CS4281Stream *st = &s->stream[n];
        uint32_t dmr = CS_REG(s, BA0_DMR(n));
        uint32_t status = 0;

        if (!st->fifo_count) {
            status |= FCHS_FE;
        }
        if (!cs4281_fifo_space(st) ||
            !(CS_REG(s, BA0_FCR(n)) & FCR_FEN)) {
            status |= FCHS_FF;
        }
        if (st->half_valid) {
            /* The right channel's flag is above the left one's. */
            status |= ((dmr & DMR_TR_MASK) == DMR_TR_READ ? FCHS_LCI :
                                                            FCHS_LCO) <<
                      (dmr & DMR_SWAPC ? 1 : 0);
        }
        value |= status << (n * 8);
    }
    return value;
}

static uint32_t cs4281_hdsr(CS4281Stream *st)
{
    uint32_t dmr = CS_REG(st->s, BA0_DMR(st->n));
    uint32_t dcr = CS_REG(st->s, BA0_DCR(st->n));

    /* A request stays pending only while the bus is not granted. */
    if (st->linked && (dmr & DMR_DMA) && !(dcr & DCR_MSK) &&
        !cs4281_dma_on(st)) {
        return st->hdsr | HDSR_CH1P | HDSR_RQ;
    }
    return st->hdsr;
}

/* The value of the register at @addr without the effects of a read */
static uint32_t cs4281_reg_value(CS4281State *s, hwaddr addr)
{
    unsigned n = extract32(addr, 2, 2);

    if (addr >= BA0_CWPR && addr <= BA0_SSVID) {
        return cs4281_vaux_value(s, addr);
    }
    if (addr >= BA0_CONFIG && addr < BA0_CWPR) {
        return pci_get_long(s->parent_obj.config + addr - BA0_CONFIG);
    }
    switch (addr) {
    case BA0_HISR:
        return cs4281_hisr(s) | (s->irq_enabled ? HISR_INTENA : 0);
    case BA0_HICR:
        return s->irq_enabled ? HICR_IEV : 0;
    case BA0_HDSR(0) ... BA0_HDSR(3):
        return cs4281_hdsr(&s->stream[n]);
    case BA0_FCHS:
        return cs4281_fchs(s);
    case BA0_FSIC(0) ... BA0_FSIC(3):
        return CS_REG(s, addr) | s->stream[n].fifo_count << 8 |
               s->stream[n].fifo_status;
    case BA0_JSPT:
        /* A capacitor without a joystick does not reach its trip point. */
        return !(CS_REG(s, BA0_SSPM) & SSPM_JSEN) ? 0 :
               s->joystick_triggered ? 0xff : 0xf0;
    case BA0_MIDSR:
        return cs4281_midi_status(&s->midi);
    case BA0_MIDRP:
        return s->midi.rx_count ? s->midi.rx[s->midi.rx_pos] : 0;
    case BA0_CFGI:
        /* The pull-up of the EEPROM's data line, when it is driven at all */
        return (CS_REG(s, addr) & (CFGI_DOUT | CFGI_CLK)) |
               ((CS_REG(s, addr) & (CFGI_EEN | CFGI_DOUT)) ==
                (CFGI_EEN | CFGI_DOUT) ? CFGI_EEN : 0);
    default:
        return CS_REG(s, addr);
    }
}

static void cs4281_run_streams(CS4281State *s)
{
    unsigned n;

    for (n = 0; n < CS4281_CHANNELS; n++) {
        cs4281_stream_run(&s->stream[n]);
    }
}

static uint64_t cs4281_ba0_read(void *opaque, hwaddr addr, unsigned size)
{
    CS4281State *s = opaque;
    hwaddr reg = addr & ~3;
    unsigned shift = (addr & 3) * 8;
    uint32_t mask = MAKE_64BIT_MASK(shift, size * 8);
    unsigned n = extract32(reg, 2, 2);
    uint32_t value;

    cs4281_run_streams(s);
    value = cs4281_reg_value(s, reg);
    switch (reg) {
    case BA0_HISR:
        if (value & ~HISR_INTENA) {
            s->irq_enabled = false;
        }
        break;
    case BA0_HDSR(0) ... BA0_HDSR(3):
        s->stream[n].hdsr &= ~mask;
        break;
    case BA0_FSIC(0) ... BA0_FSIC(3):
        s->stream[n].fifo_status &= ~mask;
        cs4281_stream_arm(&s->stream[n]);
        break;
    case BA0_FPDR(0) ... BA0_FPDR(3):
        value = cs4281_polled_read(&s->stream[n]) << shift;
        cs4281_stream_arm(&s->stream[n]);
        break;
    case BA0_ACSDA:
        CS_REG(s, BA0_ACSTS) &= ~ACSTS_VSTS;
        break;
    case BA0_MIDSR:
        s->midi.status &= ~(MIDSR_RDA | MIDSR_TBE);
        break;
    case BA0_MIDRP:
        if (s->midi.rx_count) {
            s->midi.rx_pos = (s->midi.rx_pos + 1) % CS4281_MIDI_FIFO;
            s->midi.rx_count--;
        }
        break;
    default:
        break;
    }
    cs4281_update_irq(s);
    value = (value & mask) >> shift;
    trace_cs4281_reg_access(0, false, addr, value, size);
    return value;
}

static void cs4281_channel_write(CS4281State *s, hwaddr reg, uint32_t value,
                                 uint32_t mask)
{
    unsigned n = reg < BA0_DMR(0) ? extract32(reg - BA0_DCA(0), 4, 2) :
                 reg < BA0_FCR(0) ? extract32(reg - BA0_DMR(0), 3, 2) :
                                    extract32(reg, 2, 2);
    CS4281Stream *st = &s->stream[n];
    uint32_t old = CS_REG(s, reg);
    uint32_t new = (old & ~mask) | (value & mask);

    if (reg == BA0_DBA(n) || reg == BA0_DBC(n)) {
        /* The current register takes the same bytes. */
        CS_REG(s, reg - 8) = (CS_REG(s, reg - 8) & ~mask) | (value & mask);
    } else if (reg == BA0_DMR(n)) {
        new &= DMR_WMASK;
        if (new & ~old & (DMR_DMA | DMR_POLL)) {
            st->half_valid = false;
        }
        if (!(new & DMR_DMA)) {
            st->hdsr = 0;
        }
    } else if (reg == BA0_DCR(n)) {
        new &= DCR_WMASK;
    } else if (reg == BA0_FCR(n)) {
        new &= FCR_WMASK;
        if (!(new & FCR_FEN)) {
            cs4281_fifo_flush(st);
        } else if (old & FCR_FEN) {
            /* The size and the offset change only while the FIFO is off. */
            new = (new & ~FCR_SIZE_MASK) | (old & FCR_SIZE_MASK);
        }
    } else if (reg == BA0_FSIC(n)) {
        new &= FSIC_WMASK;
    }
    CS_REG(s, reg) = new;
    if (reg == BA0_FSIC(n) && (CS_REG(s, BA0_FCR(n)) & FCR_FEN)) {
        cs4281_fifo_counted(st, st->fifo_count, st->fifo_count);
    }
}

static void cs4281_reg_write(CS4281State *s, hwaddr reg, uint32_t value,
                             uint32_t mask)
{
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(cs4281_regs); i++) {
        if (cs4281_regs[i].addr == reg) {
            mask &= cs4281_regs[i].wmask;
            CS_REG(s, reg) = (CS_REG(s, reg) & ~mask) | (value & mask);
            return;
        }
    }
    switch (reg) {
    case BA0_HICR:
        if (value & mask & HICR_CHGM) {
            s->irq_enabled = value & HICR_IEV;
        }
        break;
    case BA0_DCA(0) ... BA0_DCR(3):
    case BA0_FCR(0) ... BA0_FCR(3):
    case BA0_FSIC(0) ... BA0_FSIC(3):
        cs4281_channel_write(s, reg, value, mask);
        break;
    case BA0_FPDR(0) ... BA0_FPDR(3):
        cs4281_polled_write(&s->stream[extract32(reg, 2, 2)],
                            (value & mask) >> ctz32(mask));
        break;
    case BA0_JSPT:
        s->joystick_triggered = true;
        break;
    case BA0_JSCTL:
        CS_REG(s, reg) = value & mask & 3;
        break;
    case BA0_MIDSR:
        /* A command does nothing but show here. */
        if (mask & 0xff) {
            s->midi.status = (s->midi.status & ~0x3f) | (value & 0x3f);
        }
        break;
    case BA0_MIDWP:
        if (mask & 0xff) {
            CS_REG(s, reg) = value & 0xff;
            s->midi.tx = value;
            s->midi.tx_full = true;
        }
        break;
    default:
        break;
    }
}

static void cs4281_ba0_write(void *opaque, hwaddr addr, uint64_t data,
                             unsigned size)
{
    CS4281State *s = opaque;
    hwaddr reg = addr & ~3;
    unsigned shift = (addr & 3) * 8;
    uint32_t mask = MAKE_64BIT_MASK(shift, size * 8);
    uint32_t value = data << shift;

    trace_cs4281_reg_access(0, true, addr, data, size);
    if (reg == BA0_PMCS) {
        cs4281_config_write(&s->parent_obj, addr - BA0_CONFIG, data, size);
        return;
    }
    cs4281_run_streams(s);
    if (reg >= BA0_CONFIG && reg < BA0_CLKCR1) {
        cs4281_vaux_write(s, reg, value, mask);
    } else if (cs4281_powered(s)) {
        cs4281_reg_write(s, reg, value, mask);
    }
    cs4281_update(s);
}

static uint64_t cs4281_ba1_read(void *opaque, hwaddr addr, unsigned size)
{
    CS4281State *s = opaque;
    uint32_t value = 0;

    if (addr < sizeof(s->fifo)) {
        value = s->fifo[addr / 8][extract32(addr, 2, 1)];
        value = extract32(value, (addr & 3) * 8, size * 8);
    }
    trace_cs4281_reg_access(1, false, addr, value, size);
    return value;
}

static void cs4281_ba1_write(void *opaque, hwaddr addr, uint64_t value,
                             unsigned size)
{
    CS4281State *s = opaque;

    trace_cs4281_reg_access(1, true, addr, value, size);
    if (addr < sizeof(s->fifo)) {
        int32_t *word = &s->fifo[addr / 8][extract32(addr, 2, 1)];

        *word = deposit32(*word, (addr & 3) * 8, size * 8, value) &
                CS4281_SAMPLE_MASK;
    }
}

static const MemoryRegionOps cs4281_ba0_ops = {
    .read = cs4281_ba0_read,
    .write = cs4281_ba0_write,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static const MemoryRegionOps cs4281_ba1_ops = {
    .read = cs4281_ba1_read,
    .write = cs4281_ba1_write,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .endianness = DEVICE_LITTLE_ENDIAN,
};

/* PCI RST#, which leaves the registers on auxiliary power alone */
static void cs4281_reset(DeviceState *dev)
{
    CS4281State *s = CS4281(dev);
    uint8_t *pmcs = s->parent_obj.config + CS4281_PM_CAP + PCI_PM_CTRL;
    unsigned n;

    CS_REG(s, BA0_EPPMC) &= ~(EPPMC_FPDN | EPPMC_PMD0D);
    pci_word_test_and_clear_mask(pmcs, PCI_PM_CTRL_STATE_MASK);
    if (!(CS_REG(s, BA0_IISR) & IISR_VAUXS)) {
        pci_word_test_and_clear_mask(pmcs, PCI_PM_CTRL_PME_ENABLE |
                                           PCI_PM_CTRL_PME_STATUS);
    }
    for (n = 0; n < CS4281_CHANNELS; n++) {
        s->stream[n].linked = false;
        s->stream[n].used = 0;
    }
    s->link_on = false;
    memset(s->fifo, 0, sizeof(s->fifo));
    cs4281_codec_reset(s);
    cs4281_core_reset(s);
    cs4281_update(s);
    pci_irq_deassert(&s->parent_obj);
}

static bool cs4281_is_version_1(void *opaque, int version_id)
{
    return version_id == 1;
}

static int cs4281_post_load(void *opaque, int version_id)
{
    CS4281State *s = opaque;
    unsigned n;

    for (n = 0; n < CS4281_CHANNELS; n++) {
        CS4281Stream *st = &s->stream[n];
        uint32_t size = FCR_SZ(CS_REG(s, BA0_FCR(n)));

        if (st->fifo_count > size || (st->fifo_rd && st->fifo_rd >= size)) {
            return -EINVAL;
        }
        st->linked = false;
        st->used = 0;
    }
    if (s->midi.rx_count > CS4281_MIDI_FIFO ||
        s->midi.rx_pos >= CS4281_MIDI_FIFO) {
        return -EINVAL;
    }
    s->link_on = false;
    cs4281_update(s);
    return 0;
}

static const VMStateDescription vmstate_cs4281_dma = {
    .name = "cs4281/dma",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(hdsr, CS4281Stream),
        VMSTATE_UNUSED(1),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_cs4281_fifo = {
    .name = "cs4281/fifo",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(fifo_status, CS4281Stream),
        VMSTATE_UINT32(fifo_rd, CS4281Stream),
        VMSTATE_UINT32(fifo_count, CS4281Stream),
        VMSTATE_INT32_ARRAY(last_frame, CS4281Stream, 2),
        VMSTATE_BOOL(half_valid, CS4281Stream),
        VMSTATE_INT32(half, CS4281Stream),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_cs4281_midi = {
    .name = "cs4281/midi",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(status, CS4281Midi),
        VMSTATE_UINT8(tx, CS4281Midi),
        VMSTATE_UINT8(shift, CS4281Midi),
        VMSTATE_BOOL(tx_full, CS4281Midi),
        VMSTATE_BOOL(shifting, CS4281Midi),
        VMSTATE_UINT8_ARRAY(rx, CS4281Midi, CS4281_MIDI_FIFO),
        VMSTATE_UINT32(rx_pos, CS4281Midi),
        VMSTATE_UINT32(rx_count, CS4281Midi),
        VMSTATE_TIMER_PTR(timer, CS4281Midi),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_cs4281 = {
    .name = "cs4281",
    .version_id = 2,
    .minimum_version_id = 1,
    .post_load = cs4281_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(parent_obj, CS4281State),
        VMSTATE_UINT32_ARRAY(regs, CS4281State, CS4281_REG_WORDS),
        VMSTATE_UNUSED_TEST(cs4281_is_version_1, CS4281_BA1_SIZE),
        VMSTATE_UINT16_ARRAY(codec_regs, CS4281State, CS4281_CODEC_REGS),
        VMSTATE_STRUCT_ARRAY(stream, CS4281State, CS4281_CHANNELS, 1,
                             vmstate_cs4281_dma, CS4281Stream),
        VMSTATE_UNUSED_TEST(cs4281_is_version_1, 4),
        VMSTATE_BOOL(irq_enabled, CS4281State),
        VMSTATE_2DARRAY(fifo, CS4281State, CS4281_FIFO_FRAMES, 2, 2,
                        vmstate_info_int32, int32_t),
        VMSTATE_BOOL_V(joystick_triggered, CS4281State, 2),
        VMSTATE_STRUCT_ARRAY(stream, CS4281State, CS4281_CHANNELS, 2,
                             vmstate_cs4281_fifo, CS4281Stream),
        VMSTATE_STRUCT(midi, CS4281State, 2, vmstate_cs4281_midi, CS4281Midi),
        VMSTATE_END_OF_LIST()
    },
};

static void cs4281_realize(PCIDevice *pdev, Error **errp)
{
    CS4281State *s = CS4281(pdev);
    int pm_cap;
    unsigned n;

    if (!audio_be_check(&s->audio_be, errp)) {
        return;
    }

    pci_set_word(pdev->config + PCI_STATUS,
                 PCI_STATUS_CAP_LIST | PCI_STATUS_DEVSEL_MEDIUM);
    pdev->config[PCI_INTERRUPT_PIN] = 1;
    pdev->config[PCI_MIN_GNT] = 0x04;
    pdev->config[PCI_MAX_LAT] = 0x18;
    pci_set_word(pdev->wmask + PCI_COMMAND,
                 PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER |
                 PCI_COMMAND_PARITY);
    pdev->wmask[PCI_CACHE_LINE_SIZE] = 0;
    pdev->wmask[PCI_LATENCY_TIMER] = 0xf8;

    pm_cap = pci_pm_init(pdev, CS4281_PM_CAP, errp);
    if (pm_cap < 0) {
        return;
    }
    pci_set_word(pdev->wmask + pm_cap + PCI_PM_CTRL,
                 PCI_PM_CTRL_STATE_MASK | PCI_PM_CTRL_PME_ENABLE);
    pci_set_word(pdev->w1cmask + pm_cap + PCI_PM_CTRL,
                 PCI_PM_CTRL_PME_STATUS);
    /* A guest changes PMC through IISR. */
    pci_set_word(pdev->cmask + pm_cap + PCI_PM_PMC, 0);
    /* cs4281_config_write() has these registers. */
    memset(pdev->wmask + CS4281_CFG_VAUX, 0,
           PCI_CONFIG_SPACE_SIZE - CS4281_CFG_VAUX);

    memory_region_init_io(&s->ba0, OBJECT(s), &cs4281_ba0_ops, s,
                          "cs4281.ba0", CS4281_BA0_SIZE);
    memory_region_init_io(&s->ba1, OBJECT(s), &cs4281_ba1_ops, s,
                          "cs4281.ba1", CS4281_BA1_SIZE);
    pci_register_bar(pdev, 0, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->ba0);
    pci_register_bar(pdev, 1, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->ba1);

    pdev->config_read = cs4281_config_read;
    pdev->config_write = cs4281_config_write;
    for (n = 0; n < CS4281_CHANNELS; n++) {
        CS4281Stream *st = &s->stream[n];

        st->s = s;
        st->n = n;
        st->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, cs4281_stream_timer, st);
    }
    s->midi.timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, cs4281_midi_timer, s);

    /* Power-on reset of the registers on auxiliary power */
    CS_REG(s, BA0_CFLR) = 1;
    CS_REG(s, BA0_SSVID) = pci_get_long(pdev->config +
                                        PCI_SUBSYSTEM_VENDOR_ID);
    cs4281_reset(DEVICE(s));
}

static void cs4281_exit(PCIDevice *pdev)
{
    CS4281State *s = CS4281(pdev);
    unsigned n;

    for (n = 0; n < CS4281_CHANNELS; n++) {
        timer_free(s->stream[n].timer);
        audio_be_close_out(s->audio_be, s->stream[n].voice_out);
        audio_be_close_in(s->audio_be, s->stream[n].voice_in);
    }
    timer_free(s->midi.timer);
}

static const Property cs4281_properties[] = {
    DEFINE_AUDIO_PROPERTIES(CS4281State, audio_be),
};

static void cs4281_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *pc = PCI_DEVICE_CLASS(klass);

    pc->realize = cs4281_realize;
    pc->exit = cs4281_exit;
    pc->vendor_id = 0x1013;
    pc->device_id = 0x6005;
    pc->revision = 0x01;
    pc->class_id = PCI_CLASS_MULTIMEDIA_AUDIO;
    pc->subsystem_vendor_id = 0x8086;
    pc->subsystem_id = 0x4253;
    dc->desc = "Cirrus Logic Crystal CS4281 PCI Audio";
    dc->vmsd = &vmstate_cs4281;
    device_class_set_props(dc, cs4281_properties);
    device_class_set_legacy_reset(dc, cs4281_reset);
    set_bit(DEVICE_CATEGORY_SOUND, dc->categories);
}

static const TypeInfo cs4281_info = {
    .name = TYPE_CS4281,
    .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(CS4281State),
    .class_init = cs4281_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

static void cs4281_register_types(void)
{
    type_register_static(&cs4281_info);
    audio_register_model("cs4281", "Cirrus Logic CS4281", TYPE_CS4281);
}

type_init(cs4281_register_types)
