#ifndef IA64_CPU_H
#define IA64_CPU_H

#include "cpu-qom.h"
#include "exec/cpu-common.h"
#include "exec/cpu-interrupt.h"
#include "fpu/softfloat.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "qemu/timer.h"
#include "qemu/host-utils.h"

#ifdef CONFIG_USER_ONLY
#error "IA-64 target currently supports system mode only"
#endif

#define CPU_RESOLVING_TYPE TYPE_IA64_CPU

#undef NB_MMU_MODES
#define MMU_PHYS_IDX       0
#define MMU_IDX_VIRT_CPL0  1
#define MMU_IDX_VIRT_CPL1  2
#define MMU_IDX_VIRT_CPL2  3
#define MMU_IDX_VIRT_CPL3  4
/*
 * PSR.rt = 1 RSE references, one index per RSC.pl: the level decides the
 * access rights, so a change of RSC.pl needs no TLB flush.
 */
#define MMU_IDX_RSE_PL0    5
#define MMU_IDX_RSE_PL1    6
#define MMU_IDX_RSE_PL2    7
#define MMU_IDX_RSE_PL3    8
/* PSR.rt = 0 RSE references: physical, but faults still set ISR.rs. */
#define MMU_IDX_RSE_PHYS   9
#define NB_MMU_MODES       10

#define MMU_IDX_VIRT_CPL(cpl) (MMU_IDX_VIRT_CPL0 + (cpl))
#define MMU_IDX_VIRT_MASK \
    (((1u << 4) - 1) << MMU_IDX_VIRT_CPL0)
#define MMU_IDX_RSE_PL(pl) (MMU_IDX_RSE_PL0 + (pl))
#define MMU_IDX_RSE_MASK \
    (((1u << 4) - 1) << MMU_IDX_RSE_PL0)
#define MMU_IDX_TRANSLATED_MASK \
    (MMU_IDX_VIRT_MASK | MMU_IDX_RSE_MASK)

#define IA64_GR_COUNT    128
#define IA64_STACKED_GR_BASE   32
#define IA64_STACKED_GR_COUNT  (IA64_GR_COUNT - IA64_STACKED_GR_BASE)
#define IA64_PR_COUNT    64
#define IA64_BR_COUNT    8
#define IA64_AR_COUNT    128
#define IA64_CR_COUNT    128
#define IA64_DBR_COUNT   16
/* Pairs the breakpoint logic compares; at least four (SDM Vol. 2 7.1.1). */
#define IA64_DBR_PAIRS   4
#define IA64_IBR_PAIRS   4
#define IA64_FR_COUNT    128
#define IA64_IBR_COUNT   16
#define IA64_PMC_COUNT   64
#define IA64_PMD_COUNT   64
#define IA64_PMC_PM      (1ULL << 6)
/* Generic counter configuration (SDM Vol. 2 Table 7-4) and PMC0.fr. */
#define IA64_PMC_PLM_MASK   0xfULL
#define IA64_PMC_OI         (1ULL << 5)
#define IA64_PMC_ES_SHIFT   8
#define IA64_PMC_ISM_SHIFT  24
#define IA64_PMC0_FR        1ULL
/*
 * The two events every model counts, as PAL_PERF_MON_INFO reports them
 * (245320-003 Table 6-24, 251110-003 Table 10-28): cycles on PMD4-7,
 * retired instructions on the counters of the PAL profile's retired mask.
 */
#define IA64_PMU_EVENT_CPU_CYCLES   0x12
#define IA64_PMU_EVENT_INST_RETIRED 0x08
#define IA64_PMU_CYCLE_COUNTERS     0xf0
#define IA64_PKR_COUNT   16
#define IA64_RR_COUNT    8
#define IA64_MSR_COUNT   1024
/* Maximum translation-register count implemented by a supported CPU model. */
#define IA64_TR_MAX      64
#define IA64_TLB_MAX     128

/*
 * CPUID register 4 general features/capability bits.  A model advertises
 * only what it implements, and the translator refuses the corresponding
 * instructions on models that do not.
 */
#define IA64_CPUID4_LB   (1ULL << 0)  /* brl, long branch */
#define IA64_CPUID4_SD   (1ULL << 1)  /* spontaneous deferral */
#define IA64_CPUID4_AO   (1ULL << 2)  /* ld16/st16/cmp8xchg16 atomics */
#define IA64_CPUID4_CZ   (1ULL << 32) /* clz */
#define IA64_CPUID4_X2   (1ULL << 33) /* mpy4, mpyshl4 */

/*
 * Direct-mapped lookup for modeled TR/TC entries.  IA-64's minimum page is
 * 4 KiB; hashing at that granularity lets separate softmmu pages covered by
 * one large architected translation retain independent hints.  Four buckets
 * per maximum modeled TR/TC entry keep collision misses low without adding
 * another comparison to the hit path.
 */
#define IA64_MICRO_TLB_PAGE_SHIFT 12
#define IA64_MICRO_TLB_SIZE 512
#define IA64_SUPPRESSED_TLB_MAX 4

#define IA64_REGION_BITS 3
/*
 * Implementation limits.  These are the Itanium 2 values (251110-003 table
 * 6-1: 50 physical address bits, 64 virtual address bits, and 8 region
 * registers and 16 protection keys of 24 bits each); the original Itanium
 * implements 44, 54, 18 and 21 respectively (245320-002 sec 3.2-3.4).  The
 * per-model values live in IA64CPUClass and are cached into CPUArchState;
 * these names remain as the Itanium 2 defaults and as the bound on anything
 * that has to be sized at compile time.
 */
#define IA64_IMPL_PA_BITS 50
/*
 * Itanium 2 exposes 64-bit virtual addressing: VA{60:0} plus the three
 * region bits VA{63:61}.
 */
#define IA64_IMPL_VA_MSB 60
#define IA64_IMPL_VA_BITS (IA64_IMPL_VA_MSB + 1 + IA64_REGION_BITS)
#define IA64_PAL_IMPL_VA_MSB IA64_IMPL_VA_MSB
#define IA64_IMPL_RID_BITS 24
#define IA64_IMPL_KEY_BITS 24

#define IA64_MERCED_IMPL_PA_BITS 44
#define IA64_MERCED_IMPL_VA_MSB 50
#define IA64_MERCED_IMPL_RID_BITS 18
#define IA64_MERCED_IMPL_KEY_BITS 21

#define IA64_PAL_DISPATCH_HALTED  (1U << 0)
#define IA64_PAL_DISPATCH_EXIT_TB (1U << 1)

#define IA64_FR_ONE      0x3ff0000000000000ULL
/* Architected FP status expected by IA-64 firmware and OS hand-off. */
#define IA64_FPSR_DEFAULT 0x0009804c0270033fULL

#define IA64_FP_CONTEXT_SF_MASK       0x3u
#define IA64_FP_CONTEXT_PREC_SHIFT    2
#define IA64_FP_CONTEXT(sf, precision) \
    (((sf) & IA64_FP_CONTEXT_SF_MASK) | \
     ((precision) << IA64_FP_CONTEXT_PREC_SHIFT))

/* ---- PSR bit definitions ---- */
#define IA64_PSR_BE      (1ULL << 1)
#define IA64_PSR_UP      (1ULL << 2)
#define IA64_PSR_AC      (1ULL << 3)
#define IA64_PSR_MFL     (1ULL << 4)
#define IA64_PSR_MFH     (1ULL << 5)
#define IA64_PSR_IC      (1ULL << 13)
#define IA64_PSR_I       (1ULL << 14)
#define IA64_PSR_PK      (1ULL << 15)
#define IA64_PSR_UM_MASK 0x3fULL
#define IA64_PSR_UM_WRITABLE_MASK 0x3eULL
#define IA64_PSR_DT      (1ULL << 17)
#define IA64_PSR_DFL     (1ULL << 18)
#define IA64_PSR_DFH     (1ULL << 19)
#define IA64_PSR_SP      (1ULL << 20)
#define IA64_PSR_PP      (1ULL << 21)
#define IA64_PSR_DI      (1ULL << 22)
#define IA64_PSR_SI      (1ULL << 23)
#define IA64_PSR_DB      (1ULL << 24)
#define IA64_PSR_LP      (1ULL << 25)
#define IA64_PSR_TB      (1ULL << 26)
#define IA64_PSR_RT      (1ULL << 27)
#define IA64_PSR_IS      (1ULL << 34)
#define IA64_PSR_MC      (1ULL << 35)
#define IA64_PSR_IT      (1ULL << 36)
#define IA64_PSR_ID      (1ULL << 37)
#define IA64_PSR_CPL_MASK (3ULL << 32)
#define IA64_PSR_CPL_SHIFT 32
#define IA64_PSR_BN      (1ULL << 44)
#define IA64_PSR_VM      (1ULL << 46)
#define IA64_PSR_ED      (1ULL << 43)
#define IA64_PSR_DA      (1ULL << 38)
#define IA64_PSR_DD      (1ULL << 39)
#define IA64_PSR_SS      (1ULL << 40)
#define IA64_PSR_IA      (1ULL << 45)
#define IA64_PSR_RI_MASK (3ULL << 41)
#define IA64_PSR_RI_SHIFT  41
#define IA64_PSR_FAULT_SUPPRESS_MASK \
    (IA64_PSR_DA | IA64_PSR_DD | IA64_PSR_ED | IA64_PSR_IA | IA64_PSR_ID)

#define IA64_REGION_SHIFT 61
#define IA64_REGION_MASK  ((1ULL << IA64_REGION_BITS) - 1)
#define IA64_BUNDLE_SIZE  16ULL
#define IA64_IP_BUNDLE_MASK (~(IA64_BUNDLE_SIZE - 1))
#define IA64_REGION7_PHYS_MASK ((1ULL << IA64_REGION_SHIFT) - 1)
#define IA64_PHYS_UC_BIT (1ULL << 63)
#define IA64_FW_BOOT_IDENTITY_LIMIT 0x0000010000000000ULL
#define IA64_LOCAL_SAPIC_PA   IA64_LOCAL_SAPIC_BASE
/*
 * The architected I/O block: the top 64 MB of the processor's *implemented*
 * physical address space, so it moves with the model -- FFF_FC00_0000 on
 * Merced's 44 bits, 3_FFFF_FC00_0000 on Itanium 2's 50.  The HP zx1 firmware
 * asks PAL_PLATFORM_ADDR for the Itanium 2 address (SAL_B, PAL call 0x10 with
 * 0x8003_FFFF_FC00_0000), and the machine decodes its I/O port window there as
 * well as at IA64_PCI_IO_BASE, which is the Merced address the project
 * firmware publishes as the EFI EfiMemoryMappedIOPortSpace descriptor.
 */
#define IA64_PAL_IO_BLOCK_PA(pa_bits) ((1ULL << (pa_bits)) - (64ULL << 20))
/* Merced implements 44 physical address bits, Itanium 2 implements 50. */
#define IA64_PAL_IO_BLOCK_MERCED \
    IA64_PAL_IO_BLOCK_PA(IA64_MERCED_IMPL_PA_BITS)
#define IA64_PAL_IO_BLOCK_ITANIUM2 \
    IA64_PAL_IO_BLOCK_PA(IA64_IMPL_PA_BITS)

#define IA64_SAPIC_LID_ID_SHIFT   24
#define IA64_SAPIC_LID_EID_SHIFT  16
#define IA64_SAPIC_LID_ID_MASK    (0xffULL << IA64_SAPIC_LID_ID_SHIFT)
#define IA64_SAPIC_LID_EID_MASK   (0xffULL << IA64_SAPIC_LID_EID_SHIFT)

static inline uint64_t ia64_sapic_lid(uint8_t id, uint8_t eid)
{
    return ((uint64_t)id << IA64_SAPIC_LID_ID_SHIFT) |
           ((uint64_t)eid << IA64_SAPIC_LID_EID_SHIFT);
}

#define IA64_RR_RID_MASK   (0xffffffULL << 8)
#define IA64_RR_RID_SHIFT  8
#define IA64_RR_VE         (1ULL << 0)

static inline uint32_t ia64_rr_rid(uint64_t rr)
{
    return (rr & IA64_RR_RID_MASK) >> IA64_RR_RID_SHIFT;
}

/*
 * What the project firmware told the PAL emulation about itself
 * (IA64_PAL_FIRMWARE_REGISTER, hw/ia64/ia64_vpc_abi.h), per processor.  All
 * zero until the firmware registers, and for any firmware that does not:
 * then none of the emulator's firmware assists applies.  Registration
 * flushes the translation caches, so translate-time use is safe.
 */
typedef struct IA64FirmwareRegistration {
    uint64_t image_base;    /* firmware identity window */
    uint64_t image_size;
    uint64_t ivt;           /* the firmware's IVT: SAL owns interruptions */
    uint64_t sal_entry;     /* break 0x100005 stub */
    uint64_t sal_return;    /* break 0x100006 stub */
    uint64_t sal_block;     /* dispatch block: entry, gp, stack, bstore */
    uint64_t assist_base;   /* CPU-assist region */
} IA64FirmwareRegistration;

static inline bool ia64_firmware_registered(const IA64FirmwareRegistration *fw)
{
    return fw->ivt != 0;
}

static inline bool ia64_firmware_in_image(const IA64FirmwareRegistration *fw,
                                          uint64_t address)
{
    return fw->image_size != 0 && address >= fw->image_base &&
           address - fw->image_base < fw->image_size;
}

static inline bool ia64_firmware_owns_iva(const IA64FirmwareRegistration *fw,
                                          uint64_t iva)
{
    return ia64_firmware_registered(fw) && (iva == 0 || iva == fw->ivt);
}

static inline bool ia64_firmware_identity_pa(const IA64FirmwareRegistration *fw,
                                             uint64_t iva, uint64_t ip,
                                             uint64_t psr, uint64_t va,
                                             uint64_t *pa)
{
    bool firmware_context =
        (psr & IA64_PSR_CPL_MASK) == 0 &&
        (ia64_firmware_owns_iva(fw, iva) || ia64_firmware_in_image(fw, ip));

    if (firmware_context && ia64_firmware_in_image(fw, va)) {
        *pa = va;
        return true;
    }

    return false;
}

static inline uint64_t ia64_physical_address(uint64_t addr)
{
    return addr & ~IA64_PHYS_UC_BIT;
}

static inline bool ia64_pa_bits_implemented(uint8_t pa_bits, uint64_t addr)
{
    uint64_t implemented_mask = (1ULL << pa_bits) - 1;

    return (addr & ~(IA64_PHYS_UC_BIT | implemented_mask)) == 0;
}

static inline uint64_t ia64_pa_bits_canonicalize(uint8_t pa_bits,
                                                 uint64_t addr)
{
    uint64_t implemented_mask = (1ULL << pa_bits) - 1;

    return addr & (IA64_PHYS_UC_BIT | implemented_mask);
}

static inline uint64_t ia64_ip_bundle_addr(uint64_t ip)
{
    return ip & IA64_IP_BUNDLE_MASK;
}

static inline bool ia64_va_msb_implemented(uint8_t va_msb, uint64_t va)
{
    if (va_msb >= 60) {
        return true;
    }

    {
        uint64_t count = 60 - va_msb;
        uint64_t mask = (1ULL << count) - 1;
        uint64_t unimplemented = (va >> (va_msb + 1)) & mask;
        uint64_t expected = (va & (1ULL << va_msb)) ? mask : 0;

        return unimplemented == expected;
    }
}

static inline uint64_t ia64_va_msb_canonicalize(uint8_t va_msb, uint64_t va)
{
    uint64_t region = va & (IA64_REGION_MASK << IA64_REGION_SHIFT);
    uint64_t implemented_mask = (1ULL << (va_msb + 1)) - 1;
    uint64_t payload = va & implemented_mask;

    if (va_msb < 60 && (payload & (1ULL << va_msb))) {
        payload |= ((1ULL << (60 - va_msb)) - 1) << (va_msb + 1);
    }

    return region | payload;
}

static inline uint8_t ia64_psr_cpl(uint64_t psr)
{
    return (psr & IA64_PSR_CPL_MASK) >> IA64_PSR_CPL_SHIFT;
}

#define IA64_RI_0        (0ULL << 41)
#define IA64_RI_1        (1ULL << 41)
#define IA64_RI_2        (2ULL << 41)

/* ---- RSC bit definitions ---- */
#define IA64_RSC_MODE    0x3ULL
#define IA64_RSC_PL      0xcULL
#define IA64_RSC_PL_SHIFT 2
#define IA64_RSC_BE      0x10ULL
#define IA64_RSC_LOADRS_SHIFT 16
#define IA64_RSC_LOADRS_MASK  0x3fffULL
#define IA64_RSC_WRITABLE_MASK \
    (0x1fULL | (IA64_RSC_LOADRS_MASK << IA64_RSC_LOADRS_SHIFT))

static inline uint8_t ia64_rsc_pl(uint64_t rsc)
{
    return (rsc & IA64_RSC_PL) >> IA64_RSC_PL_SHIFT;
}

/* ---- CFM mask definitions ---- */
#define IA64_CFM_SOF_MASK     0x7f
#define IA64_CFM_SOL_MASK     (0x7f << 7)
#define IA64_CFM_SOL_SHIFT    7
#define IA64_CFM_SOR_MASK     (0x0f << 14)
#define IA64_CFM_SOR_SHIFT    14
#define IA64_CFM_RRB_GR_MASK  (0x7f << 18)
#define IA64_CFM_RRB_GR_SHIFT 18
#define IA64_CFM_RRB_FR_MASK  (0x7fULL << 25)
#define IA64_CFM_RRB_FR_SHIFT 25
#define IA64_CFM_RRB_PR_MASK  (0x3fULL << 32)
#define IA64_CFM_RRB_PR_SHIFT 32
#define IA64_IFS_V            (1ULL << 63)
#define IA64_IFS_IFM_MASK     (IA64_CFM_SOF_MASK | IA64_CFM_SOL_MASK | \
                               IA64_CFM_SOR_MASK | IA64_CFM_RRB_GR_MASK | \
                               IA64_CFM_RRB_FR_MASK | IA64_CFM_RRB_PR_MASK)

/* ---- PFS field definitions ---- */
#define IA64_PFS_PFM_MASK     ((1ULL << 38) - 1)
#define IA64_PFS_PEC_SHIFT    52
#define IA64_PFS_PEC_MASK     (0x3fULL << IA64_PFS_PEC_SHIFT)
#define IA64_PFS_PPL_SHIFT    62
#define IA64_PFS_PPL_MASK     (0x3ULL << IA64_PFS_PPL_SHIFT)

/* ---- ISR fields ---- */
#define IA64_ISR_CODE_MASK   0xffff
#define IA64_ISR_VECTOR_MASK (0xffUL << 16)
#define IA64_ISR_VECTOR_SHIFT 16
#define IA64_ISR_X           (1ULL << 32)
#define IA64_ISR_W           (1ULL << 33)
#define IA64_ISR_R           (1ULL << 34)
#define IA64_ISR_NA          (1ULL << 35)
#define IA64_ISR_SP          (1ULL << 36)
#define IA64_ISR_RS          (1ULL << 37)
#define IA64_ISR_IR          (1ULL << 38)
#define IA64_ISR_NI          (1ULL << 39)
#define IA64_ISR_EI_MASK     (3ULL << 41)
#define IA64_ISR_EI_SHIFT    41
#define IA64_ISR_ED          (1ULL << 43)
#define IA64_ISR_CODE_REG_NAT  0x10
/* NaT Consumption ISR.code{5:4} = 2 for a NaTPage reference. */
#define IA64_ISR_CODE_NAT_PAGE 0x20
/* Concurrent trap conditions reported in ISR.code (SDM Vol. 2, Table 8-3). */
#define IA64_ISR_CODE_FP       (1ULL << 0)
#define IA64_ISR_CODE_LP       (1ULL << 1)
#define IA64_ISR_CODE_TB       (1ULL << 2)
#define IA64_ISR_CODE_SS       (1ULL << 3)
#define IA64_ISR_CODE_UI       (1ULL << 4)

/* ---- ITIR fields ---- */
#define IA64_ITIR_PS_MASK    0x3f
#define IA64_ITIR_PS_SHIFT   2
#define IA64_ITIR_KEY_MASK   (0xffffffULL << 8)
#define IA64_ITIR_KEY_SHIFT  8
/*
 * Architected page sizes an implementation may support, as a bit per log2
 * size.  Which of these a processor actually implements is model-specific and
 * lives in IA64CPUClass; these two names describe the Itanium 2 set, which is
 * every architected size from 4 KB to 4 GB for both insertion and purging
 * (251110-003 table 6-1 and sec 12.2).
 */
#define IA64_INSERTABLE_PAGE_SIZE_MASK \
    ((1ULL << 12) | (1ULL << 13) | (1ULL << 14) | (1ULL << 16) | \
     (1ULL << 18) | (1ULL << 20) | (1ULL << 22) | (1ULL << 24) | \
     (1ULL << 26) | (1ULL << 28) | (1ULL << 30) | (1ULL << 32))
#define IA64_PURGEABLE_PAGE_SIZE_MASK IA64_INSERTABLE_PAGE_SIZE_MASK

/*
 * The original Itanium implements 4 KB through 256 MB for insertion -- it has
 * neither 1 GB nor 4 GB pages -- and additionally accepts 4 GB for purges
 * (245473-002 sec 4.7: "Page sizes supported by both are: 4k, 8k, 16k, 64k,
 * 256k, 1M, 4M, 16M, 64M, and 256M.  Purges supported include all page sizes
 * and 4G").  245320-002 sec 3.1 gives the same list without 64 MB; the
 * microarchitecture reference is the more specific document about the TLBs
 * themselves, so 64 MB is included here.
 */
#define IA64_MERCED_INSERTABLE_PAGE_SIZE_MASK \
    ((1ULL << 12) | (1ULL << 13) | (1ULL << 14) | (1ULL << 16) | \
     (1ULL << 18) | (1ULL << 20) | (1ULL << 22) | (1ULL << 24) | \
     (1ULL << 26) | (1ULL << 28))
#define IA64_MERCED_PURGEABLE_PAGE_SIZE_MASK \
    (IA64_MERCED_INSERTABLE_PAGE_SIZE_MASK | (1ULL << 32))

/*
 * ISR.code of the unimplemented-address faults: code{7:4} = 3 on the General
 * Exception vector; the ui bit (4) on the Lower-Privilege Transfer Trap
 * vector (SDM Vol 2 chapter 8).
 */
#define IA64_GENEX_UNIMPL_DATA_ADDR (3 << 4)
#define IA64_GENEX_UNIMPL_INST_ADDR (1 << 4)

/* ---- Protection Key Register fields ---- */
#define IA64_PKR_VALID       (1ULL << 0)
#define IA64_PKR_WD          (1ULL << 1)
#define IA64_PKR_RD          (1ULL << 2)
#define IA64_PKR_XD          (1ULL << 3)
#define IA64_PKR_KEY_SHIFT   8
#define IA64_PKR_KEY_MASK \
    (((1ULL << IA64_IMPL_KEY_BITS) - 1) << IA64_PKR_KEY_SHIFT)
#define IA64_PKR_MASK        (IA64_PKR_VALID | IA64_PKR_WD | IA64_PKR_RD | \
                              IA64_PKR_XD | IA64_PKR_KEY_MASK)

/* ---- PTE fields ---- */
#define IA64_PTE_PRESENT  (1ULL << 0)
#define IA64_PTE_ACCESSED (1ULL << 5)
#define IA64_PTE_DIRTY    (1ULL << 6)
#define IA64_PTE_ED       (1ULL << 52)
#define IA64_PTE_MA_SHIFT 2
#define IA64_PTE_MA_MASK  (7ULL << IA64_PTE_MA_SHIFT)
#define IA64_PTE_MA_WB      0
#define IA64_PTE_MA_UC      4
#define IA64_PTE_MA_UCE     5
#define IA64_PTE_MA_WC      6
#define IA64_PTE_MA_NATPAGE 7

static inline uint8_t ia64_pte_ma(uint64_t pte)
{
    return (pte & IA64_PTE_MA_MASK) >> IA64_PTE_MA_SHIFT;
}

/* ---- PTA fields ---- */
#define IA64_PTA_VE          (1ULL << 0)
#define IA64_PTA_SIZE_MASK   (0x3fULL << 2)
#define IA64_PTA_SIZE_SHIFT  2
#define IA64_PTA_VF          (1ULL << 8)
#define IA64_PTA_BASE_MASK   (~0x7fffULL)
#define IA64_PTA_BASE_SHIFT  15

/* ---- DCR fields ---- */
#define IA64_DCR_PP          (1ULL << 0)
#define IA64_DCR_BE          (1ULL << 1)
#define IA64_DCR_LC          (1ULL << 2)
#define IA64_DCR_DM          (1ULL << 8)
#define IA64_DCR_DP          (1ULL << 9)
#define IA64_DCR_DK          (1ULL << 10)
#define IA64_DCR_DX          (1ULL << 11)
#define IA64_DCR_DR          (1ULL << 12)
#define IA64_DCR_DA          (1ULL << 13)
#define IA64_DCR_DD          (1ULL << 14)

/*
 * Architecturally and software-convention-defined register indices.
 * See IA-64 SDM volume 2, section 11.8.2.5, and the FPSWA interface.
 */
typedef enum IA64GeneralRegisterIndex {
    IA64_GR_ZERO = 0,
    IA64_GR_GLOBAL_POINTER = 1,
    /*
     * Scratch t0/t1.  NT's DebugPrint/DebugPrompt breaks pass their
     * output buffer address and length here (WSRV03 rtl/ia64).
     */
    IA64_GR_NT_DEBUG_BUFFER = 2,
    IA64_GR_NT_DEBUG_LENGTH = 3,
    IA64_GR_RETURN0 = 8,
    IA64_GR_RETURN1 = 9,
    IA64_GR_RETURN2 = 10,
    IA64_GR_RETURN3 = 11,
    IA64_GR_STACK_POINTER = 12,
    IA64_GR_THREAD_POINTER = 13,
    /* r16-r31 have two banks, selected by PSR.bn (SDM Vol 2 3.3.7). */
    IA64_GR_BANKED_BASE = 16,
    /*
     * IA-32 execution model mapping (SDM volume 1, section 6.2): GR8-GR15
     * hold the IA-32 general registers, GR16/GR17 the packed data- and
     * code-side segment selectors, and GR24-GR31 the unscrambled segment
     * descriptors (CSD/SSD in GR25/GR26 mirror AR.CSD/AR.SSD).  jmpe
     * leaves the address of its next IA-32 instruction in GR1.
     */
    IA64_GR_IA32_JMPE_RETURN = 1,
    IA64_GR_IA32_GPR_BASE = 8,
    IA64_GR_IA32_DATA_SELECTORS = 16,
    IA64_GR_IA32_CODE_SELECTORS = 17,
    IA64_GR_IA32_ESD = 24,
    IA64_GR_IA32_CSD = 25,
    IA64_GR_IA32_SSD = 26,
    IA64_GR_IA32_DSD = 27,
    IA64_GR_IA32_FSD = 28,
    IA64_GR_IA32_GSD = 29,
    IA64_GR_IA32_LDTD = 30,
    IA64_GR_IA32_GDTD = 31,
} IA64GeneralRegisterIndex;

typedef enum IA64PredicateRegisterIndex {
    IA64_PR_TRUE = 0,
    IA64_PR_ROTATING_BASE = 16,
    IA64_PR_ROTATING_NEXT = 17,
    IA64_PR_LAST = 63,
} IA64PredicateRegisterIndex;

typedef enum IA64BranchRegisterIndex {
    IA64_BR_RETURN_LINK = 0,
    /* The second branch register the min-state save area keeps. */
    IA64_BR_MINSTATE_SCRATCH = 1,
} IA64BranchRegisterIndex;

typedef enum IA64FloatingRegisterIndex {
    IA64_FR_ZERO_INDEX = 0,
    IA64_FR_ONE_INDEX = 1,
} IA64FloatingRegisterIndex;

typedef enum IA64RegionRegisterIndex {
    IA64_RR_REGION0 = 0,
    IA64_RR_REGION1 = 1,
    IA64_RR_REGION2 = 2,
    IA64_RR_REGION3 = 3,
    IA64_RR_REGION4 = 4,
    IA64_RR_REGION5 = 5,
    IA64_RR_REGION6 = 6,
    IA64_RR_REGION7 = 7,
} IA64RegionRegisterIndex;

typedef enum IA64ProtectionKeyRegisterIndex {
    IA64_PKR_0 = 0,
    IA64_PKR_1 = 1,
    IA64_PKR_2 = 2,
    IA64_PKR_3 = 3,
} IA64ProtectionKeyRegisterIndex;

typedef enum IA64PalGeneralRegisterIndex {
    IA64_PAL_GR_STATUS = IA64_GR_RETURN0,
    IA64_PAL_GR_RESULT1 = IA64_GR_RETURN1,
    IA64_PAL_GR_RESULT2 = IA64_GR_RETURN2,
    IA64_PAL_GR_RESULT3 = IA64_GR_RETURN3,
    IA64_PAL_GR_INDEX = 28,
    IA64_PAL_GR_ARG1 = 29,
    IA64_PAL_GR_ARG2 = 30,
    IA64_PAL_GR_ARG3 = 31,
} IA64PalGeneralRegisterIndex;

/*
 * PALE_RESET exit state registers seen by SALE_ENTRY (SDM Vol.2 rev 1.1
 * sec 11.2.2): the first stacked registers carry the hand-off values.
 */
typedef enum IA64SaleEntryRegisterIndex {
    IA64_SALE_GR_FROM_PAL = 32,   /* 0 = entered from PALE_RESET */
    IA64_SALE_GR_PROC_ID = 33,    /* geographically significant id */
    IA64_SALE_GR_PAL_PROC = 34,   /* PAL procedure call address */
    IA64_SALE_GR_SELF_TEST = 35,  /* self-test state parameter */
    IA64_SALE_GR_PAL_RETURN = 36, /* PAL return / auth proc address */
    IA64_SALE_GR_SELF_TEST_CONTROL = 37, /* self-test control word */
} IA64SaleEntryRegisterIndex;

/*
 * SALE_ENTRY state parameter (bank-1 GR20, SDM vol. 2 11.2.2.1): function in
 * bits 7:0, status in bits 15:8.  PALE_RESET calls SALE_ENTRY twice: first
 * RECOVERY_CHECK, and after SAL returns to GR36, RESET.
 */
#define IA64_SALE_GR_STATE              20
/* The rest of what PALE_INIT hands over in bank 0 (SDM Vol. 2 11.4.2). */
#define IA64_SALE_GR_MINSTATE_FREE      16
#define IA64_SALE_GR_MINSTATE           17
#define IA64_SALE_GR_PROC_STATE         18
#define IA64_SALE_GR_RENDEZ_RETURN      19
#define IA64_SALE_FUNCTION_RESET        0
#define IA64_SALE_FUNCTION_INIT         2
#define IA64_SALE_FUNCTION_RECOVERY_CHECK 3
/* What PALE_PMI hands SALE_PMI in bank 0 (SDM Vol. 2 11.5.2). */
#define IA64_SALE_PMI_GR_VECTOR         24
#define IA64_SALE_PMI_GR_MINSTATE       25
#define IA64_SALE_PMI_GR_RSC            26
#define IA64_SALE_PMI_GR_B0             27
#define IA64_SALE_PMI_GR_B1             28
#define IA64_SALE_PMI_GR_PR             29
/* Vectors 0-3 are SAL's, 4-15 PAL's; the PMI pin is vector 0 (11.5.1). */
#define IA64_PMI_VECTORS                16
#define IA64_PMI_SAL_VECTORS            4
#define IA64_PMI_VECTOR_PIN             0

typedef enum IA64FirmwareDebugRegisterIndex {
    IA64_FW_DEBUG_GR_HANDLER = 16,
    IA64_FW_DEBUG_GR_EXCEPTION = 16,
    IA64_FW_DEBUG_GR_CONTEXT = 17,
    IA64_FW_DEBUG_GR_CPU = 18,
} IA64FirmwareDebugRegisterIndex;

typedef enum IA64FpswaGeneralRegisterIndex {
    IA64_FPSWA_GR_TRAP_TYPE = 32,
    IA64_FPSWA_GR_BUNDLE = 33,
    IA64_FPSWA_GR_IPSR_PTR = 34,
    IA64_FPSWA_GR_FPSR_PTR = 35,
    IA64_FPSWA_GR_ISR_PTR = 36,
    IA64_FPSWA_GR_PREDS_PTR = 37,
    IA64_FPSWA_GR_IFS_PTR = 38,
    IA64_FPSWA_GR_STATE = 39,
} IA64FpswaGeneralRegisterIndex;

typedef enum IA64ControlRegisterIndex {
    IA64_CR_DCR = 0,
    IA64_CR_ITM = 1,
    IA64_CR_IVA = 2,
    IA64_CR_PTA = 8,
    IA64_CR_IPSR = 16,
    IA64_CR_ISR = 17,
    IA64_CR_IIP = 19,
    IA64_CR_IFA = 20,
    IA64_CR_ITIR = 21,
    IA64_CR_IIPA = 22,
    IA64_CR_IFS = 23,
    IA64_CR_IIM = 24,
    IA64_CR_IHA = 25,
    IA64_CR_SAPIC_LID = 64,
    IA64_CR_SAPIC_IVR = 65,
    IA64_CR_SAPIC_TPR = 66,
    IA64_CR_SAPIC_EOI = 67,
    IA64_CR_SAPIC_IRR0 = 68,
    IA64_CR_SAPIC_IRR1 = 69,
    IA64_CR_SAPIC_IRR2 = 70,
    IA64_CR_SAPIC_IRR3 = 71,
    IA64_CR_ITV = 72,
    IA64_CR_PMV = 73,
    IA64_CR_CMCV = 74,
    IA64_CR_LRR0 = 80,
    IA64_CR_LRR1 = 81,
} IA64ControlRegisterIndex;

typedef enum IA64ApplicationRegisterIndex {
    IA64_AR_KR0 = 0,
    IA64_AR_KR7 = 7,
    IA64_AR_RSC = 16,
    IA64_AR_BSP = 17,
    IA64_AR_BSPSTORE = 18,
    IA64_AR_RNAT = 19,
    IA64_AR_FCR = 21,
    IA64_AR_EFLAG = 24,
    IA64_AR_CSD = 25,
    IA64_AR_SSD = 26,
    IA64_AR_CFLG = 27,
    IA64_AR_FSR = 28,
    IA64_AR_FIR = 29,
    IA64_AR_FDR = 30,
    IA64_AR_CCV = 32,
    IA64_AR_UNAT = 36,
    IA64_AR_FPSR = 40,
    IA64_AR_ITC = 44,
    IA64_AR_PFS = 64,
    IA64_AR_LC = 65,
    IA64_AR_EC = 66,
} IA64ApplicationRegisterIndex;

#define IA64_SPURIOUS_VECTOR      0x0F
#define IA64_VECTOR_MASKED        (1ULL << 16)
#define IA64_TPR_MIC_MASK         0x00000000000000f0ULL
#define IA64_TPR_MMI              (1ULL << 16)
#define IA64_TPR_WRITABLE_MASK    (IA64_TPR_MIC_MASK | IA64_TPR_MMI)

/* ---- TLB permissions ---- */
#define IA64_TLB_R           1
#define IA64_TLB_W           2
#define IA64_TLB_X           4
#define IA64_TLB_ALL         7

static inline uint8_t ia64_tlb_effective_perm(uint8_t ar, uint8_t pl,
                                              uint8_t access_level)
{
    if (access_level > 3 || pl > 3) {
        return 0;
    }

    switch (ar & 7) {
    case 0:
        return access_level <= pl ? IA64_TLB_R : 0;
    case 1:
        return access_level <= pl ? (IA64_TLB_R | IA64_TLB_X) : 0;
    case 2:
        return access_level <= pl ? (IA64_TLB_R | IA64_TLB_W) : 0;
    case 3:
        return access_level <= pl ? IA64_TLB_ALL : 0;
    /*
     * SDM Vol 2 Table 4-4: AR 4-6 give level 0 its own rights (RW, RWX, RW)
     * whatever the PL; AR 6 adds X only at CPL == PL != 0.
     */
    case 4:
        if (access_level > pl) {
            return 0;
        }
        return access_level == pl && pl != 0 ?
               IA64_TLB_R : (IA64_TLB_R | IA64_TLB_W);
    case 5:
        if (access_level > pl) {
            return 0;
        }
        return access_level == 0 ? IA64_TLB_ALL : (IA64_TLB_R | IA64_TLB_X);
    case 6:
        if (access_level > pl) {
            return 0;
        }
        return access_level == pl && pl != 0 ?
               IA64_TLB_ALL : (IA64_TLB_R | IA64_TLB_W);
    case 7:
        return access_level == 0 ? (IA64_TLB_R | IA64_TLB_X) : IA64_TLB_X;
    default:
        return 0;
    }
}

/* ---- ALAT (Advanced Load Address Table) ---- */
#define IA64_ALAT_ENTRIES    32

typedef struct IA64AlatEntry {
    uint64_t phys_addr;
    uint8_t  size;
    uint8_t  reg;
    bool     fp;
    bool     valid;
} IA64AlatEntry;

/* ---- Exception type enum (internal IDs, not IVT vectors) ---- */
typedef enum IA64Exception {
    IA64_EXCP_NONE = 0,
    IA64_EXCP_BREAK = 1,
    IA64_EXCP_ILLEGAL = 2,
    IA64_EXCP_RESERVED_TEMPLATE = 3,
    IA64_EXCP_VHPT_FAULT = 4,
    IA64_EXCP_ITLB_FAULT = 5,
    IA64_EXCP_DTLB_FAULT = 6,
    IA64_EXCP_ALT_ITLB = 7,
    IA64_EXCP_ALT_DTLB = 8,
    IA64_EXCP_DATA_NESTED_TLB = 9,
    IA64_EXCP_DATA_ACCESS = 10,
    IA64_EXCP_GENERAL = 11,
    IA64_EXCP_NAT_CONSUMPTION = 12,
    IA64_EXCP_EXTINT = 13,
    IA64_EXCP_UNALIGNED = 14,
    IA64_EXCP_PAGE_NOT_PRESENT = 15,
    IA64_EXCP_INST_ACCESS = 16,
    IA64_EXCP_DATA_DIRTY = 17,
    IA64_EXCP_INST_ACCESS_BIT = 18,
    IA64_EXCP_DATA_ACCESS_BIT = 19,
    IA64_EXCP_INST_KEY_MISS = 20,
    IA64_EXCP_DATA_KEY_MISS = 21,
    IA64_EXCP_KEY_PERMISSION = 22,
    IA64_EXCP_UNIMPL_DATA_ADDR = 23,
    IA64_EXCP_UNIMPL_INST_ADDR = 24,
    IA64_EXCP_PRIVILEGED_OP = 25,
    IA64_EXCP_PRIVILEGED_REG = 26,
    IA64_EXCP_RESERVED_REG_FIELD = 27,
    IA64_EXCP_FP_FAULT = 28,
    IA64_EXCP_FP_TRAP = 29,
    IA64_EXCP_DISABLED_ISA_TRANSITION = 30,
    IA64_EXCP_DISABLED_FP = 31,
    IA64_EXCP_UNSUPPORTED_DATA_REFERENCE = 32,
    IA64_EXCP_VIRTUALIZATION = 33,
    IA64_EXCP_IA32_EXCEPTION = 34,
    IA64_EXCP_IA32_INTERCEPT = 35,
    IA64_EXCP_IA32_INTERRUPT = 36,
    IA64_EXCP_TAKEN_BRANCH = 37,
    IA64_EXCP_SINGLE_STEP = 38,
    IA64_EXCP_LOWER_PRIV_TRANSFER = 39,
    IA64_EXCP_DEBUG = 40,
    IA64_EXCP_MAX,
} IA64Exception;

/*
 * The instruction that just completed owes a Lower-Privilege Transfer, Taken
 * Branch or Single Step trap (IA64ExceptionState.completion_trap_*).
 */
#define IA64_INTERRUPT_COMPLETION_TRAP CPU_INTERRUPT_TGT_INT_0
/* An INIT is pending; it waits while PSR.mc is 1 (SDM Vol. 2 11.4.1). */
#define IA64_INTERRUPT_INIT CPU_INTERRUPT_TGT_EXT_0
/* A PMI vector is pending; PMIs wait while PSR.ic is 0 (Table 5-8). */
#define IA64_INTERRUPT_PMI CPU_INTERRUPT_TGT_EXT_1
/* A probe for an idle loop is due (idle.c). */
#define IA64_INTERRUPT_IDLE CPU_INTERRUPT_TGT_EXT_2

/* ---- IVT vector mapping table ---- */
extern const uint16_t ia64_ivt_vectors[IA64_EXCP_MAX];

/*
 * @deferred holds a bit (1 << exception) for each condition that a
 * speculative load has deferred: the check goes on to the next lower one
 * (SDM Vol 2 5.5.5, Tables 5-3 and 5-4).
 */
static inline IA64Exception
ia64_pte_exception_for_access_masked(uint64_t pte, uint8_t perm,
                                     uint8_t needed, bool is_ifetch,
                                     bool is_write, uint64_t psr,
                                     uint64_t deferred)
{
    const IA64Exception rights = is_ifetch ? IA64_EXCP_INST_ACCESS :
                                             IA64_EXCP_DATA_ACCESS;
    const IA64Exception access_bit = is_ifetch ? IA64_EXCP_INST_ACCESS_BIT :
                                                 IA64_EXCP_DATA_ACCESS_BIT;

    if (!(pte & IA64_PTE_PRESENT)) {
        return IA64_EXCP_PAGE_NOT_PRESENT;
    }

    if ((perm & needed) != needed && !(deferred & (1ULL << rights))) {
        return rights;
    }

    /*
     * The Data Dirty Bit fault outranks the Data Access Bit fault, so a
     * store to a page with both bits clear reports the dirty-bit vector.
     * That is what lets an operating system resolve both bits from the one
     * handler (Linux's dirty_bit vector sets _PAGE_D|_PAGE_A) instead of
     * taking a second fault.
     */
    if (is_ifetch) {
        if (!(pte & IA64_PTE_ACCESSED) && !(psr & IA64_PSR_IA) &&
            !(deferred & (1ULL << access_bit))) {
            return access_bit;
        }
    } else {
        if (is_write && !(pte & IA64_PTE_DIRTY) &&
            !(psr & IA64_PSR_DA) &&
            !(deferred & (1ULL << IA64_EXCP_DATA_DIRTY))) {
            return IA64_EXCP_DATA_DIRTY;
        }
        if (!(pte & IA64_PTE_ACCESSED) && !(psr & IA64_PSR_DA) &&
            !(deferred & (1ULL << access_bit))) {
            return access_bit;
        }
    }

    return IA64_EXCP_NONE;
}

static inline IA64Exception
ia64_pte_exception_for_access(uint64_t pte, uint8_t perm, uint8_t needed,
                              bool is_ifetch, bool is_write, uint64_t psr)
{
    return ia64_pte_exception_for_access_masked(pte, perm, needed, is_ifetch,
                                                is_write, psr, 0);
}

/* ---- TLB entry ---- */
typedef struct IA64TlbEntry {
    uint64_t va;
    uint64_t pa;
    uint64_t ps;
    uint64_t page_mask;
    uint64_t pte;
    uint8_t  perm;
    uint8_t  ar;
    uint8_t  pl;
    uint8_t  valid;
    uint8_t  is_tr;
    uint8_t  pending_purge;
    uint32_t rid;
    uint32_t key;
    uint16_t slot;
    /*
     * Derived version for micro-TLB validation.  This occupies existing
     * tail padding and is deliberately omitted from migration state.
     */
    uint32_t micro_generation;
} IA64TlbEntry;

typedef struct IA64MicroTlbEntry {
    uint64_t va;
    uint64_t page_mask;
    uint32_t rid;
    uint32_t generation;
    uint32_t slot_generation;
    uint16_t slot;
    bool valid;
} IA64MicroTlbEntry;

typedef struct IA64CodeTlbEdCache {
    uint64_t va;
    uint64_t page_mask;
    uint32_t rid;
    uint32_t generation;
    uint32_t slot_generation;
    uint16_t slot;
    bool ed;
    bool valid;
} IA64CodeTlbEdCache;

/*
 * The EFI 1.10 native debug-support ABI uses a fixed 1192-byte IA-64
 * context record.  Firmware places one record per vCPU in the fixed
 * CPU-assist area (see hw/ia64/ia64_vpc_abi.h).  The emulator retains only
 * the RSE bookkeeping that is needed while a registered callback runs;
 * architected state is carried in the guest-visible context record itself.
 */
typedef struct IA64FirmwareDebugRseState {
    uint64_t pgr[IA64_STACKED_GR_COUNT];
    uint64_t pgr_nat[2];
    uint64_t bsp;
    uint64_t bspstore;
    uint64_t rnat;
    uint64_t rnat_low;
    uint32_t bol;
    int32_t dirty;
    int32_t dirty_nat;
    int32_t clean;
    int32_t clean_nat;
    int32_t invalid;
    uint8_t cfm_sof;
    uint8_t cfm_sol;
    uint8_t cfm_sor;
    uint8_t cfm_rrb_gr;
    uint8_t cfm_rrb_fr;
    uint8_t cfm_rrb_pr;
    bool cfle;
} IA64FirmwareDebugRseState;

typedef enum IA64MemorySpeculation {
    IA64_MEM_NON_SPECULATIVE,
    IA64_MEM_LIMITED_SPECULATION,
    IA64_MEM_SPECULATIVE,
} IA64MemorySpeculation;

static inline IA64MemorySpeculation
ia64_pte_memory_speculation(uint64_t pte)
{
    switch ((pte >> 2) & 7) {
    case 0: /* WB */
    case 6: /* WC */
    case 7: /* NaTPage */
        return IA64_MEM_SPECULATIVE;
    case 4: /* UC */
    case 5: /* UCE */
    default:
        return IA64_MEM_NON_SPECULATIVE;
    }
}

static inline bool ia64_tlb_entry_present(const IA64TlbEntry *entry)
{
    return entry->pte & IA64_PTE_PRESENT;
}

static inline void ia64_tlb_entry_translate(const IA64TlbEntry *entry,
                                            uint64_t va,
                                            uint8_t access_level,
                                            uint64_t *pa, uint8_t *perm)
{
    uint64_t page_offset = va & (entry->ps - 1);

    *pa = (entry->pa & ~(entry->ps - 1)) | page_offset;
    *perm = ia64_tlb_entry_present(entry) ?
            ia64_tlb_effective_perm(entry->ar, entry->pl, access_level) : 0;
}

#include "internals.h"
#include "ia32/compat.h"

/* ---- CPU architectural state ---- */
/*
 * floor(v * mul / div) for the ITC: mul/div is itc_hz/1e9 or its inverse in
 * lowest terms, and div_inv = floor(2^64 / div) turns the division into a
 * multiply and one correction (ia64_itc_scale()).
 */
typedef struct IA64ItcScale {
    uint64_t mul;
    uint64_t div;
    uint64_t div_inv;
    uint64_t max_in;        /* largest v with v * mul < 2^64 */
} IA64ItcScale;

typedef struct CPUArchState {
    /*
     * Keep the private IA-32 backing state at offset zero.  The x86 TCG
     * translator addresses CPUX86State fields relative to tcg_env; placing
     * this view first lets those offsets be reused without a second CPU
     * object or a fork of the x86 decoder.
     */
    CPUX86State ia32;

    /* General / Predicate / Branch registers */
    uint64_t gr[IA64_GR_COUNT];
    uint64_t pr[IA64_PR_COUNT];
    uint64_t br[IA64_BR_COUNT];
    uint64_t ip;
    uint64_t last_successful_bundle;
    uint64_t psr;

    /* NaT bits for GRs (2x64 bits, little-endian bit numbering) */
    uint64_t nat[2];

    /* Inactive bank for GR16-GR31 selected by PSR.bn/bsw. */
    uint64_t banked_gr[16];
    uint16_t banked_nat;

    IA64ExceptionState exception_state;

    /* Control Registers */
    uint64_t cr[IA64_CR_COUNT];
#define cr_dcr    cr[IA64_CR_DCR]
#define cr_itm    cr[IA64_CR_ITM]
#define cr_iva    cr[IA64_CR_IVA]
#define cr_pta    cr[IA64_CR_PTA]
#define cr_ipsr   cr[IA64_CR_IPSR]
#define cr_isr    cr[IA64_CR_ISR]
#define cr_iip    cr[IA64_CR_IIP]
#define cr_ifa    cr[IA64_CR_IFA]
#define cr_itir   cr[IA64_CR_ITIR]
#define cr_iipa   cr[IA64_CR_IIPA]
#define cr_ifs    cr[IA64_CR_IFS]
#define cr_iim    cr[IA64_CR_IIM]
#define cr_iha    cr[IA64_CR_IHA]

    /* Model-specific registers */
    uint64_t msr[IA64_MSR_COUNT];
    uint64_t pmc[IA64_PMC_COUNT];
    uint64_t pmd[IA64_PMD_COUNT];
    /* Generic counters: bit i stands for PMC/PMD[i] (arch/pmu.c). */
    struct {
        int64_t sync_ns;        /* virtual time the counts stand at */
        uint8_t configured;     /* PMC selects an event it counts */
        uint8_t counting;       /* enabled since sync_ns */
    } pmu;
    uint64_t pkr[IA64_PKR_COUNT];

    /* Debug and instruction break registers */
    uint64_t dbr[IA64_DBR_COUNT];
    uint64_t ibr[IA64_IBR_COUNT];
    uint8_t ia32_data_breakpoints;

    /* Rollback state for precise IA-32 Streaming SIMD exceptions. */
    bool ia32_sse_instruction_active;
    uint16_t ia32_sse_old_flags;
    target_ulong ia32_sse_old_cc_dst;
    target_ulong ia32_sse_old_cc_src;
    target_ulong ia32_sse_old_cc_src2;
    uint32_t ia32_sse_old_cc_op;
    FPReg ia32_sse_old_fpregs[8];
    uint64_t ia32_sse_old_xmm[8][2];

    /* Region Registers */
    uint64_t rr[IA64_RR_COUNT];

    /* Application Registers */
    uint64_t ar[IA64_AR_COUNT];
    uint64_t itc_hz;          /* ITC ticks per second, from the PAL profile */
    IA64ItcScale itc_to_ticks;  /* ns -> ITC ticks */
    IA64ItcScale itc_to_ns;     /* ITC ticks -> ns */
#define ar_kr0    ar[IA64_AR_KR0]
#define ar_kr7    ar[IA64_AR_KR7]
#define ar_rsc    ar[IA64_AR_RSC]
#define ar_bsp    ar[IA64_AR_BSP]
#define ar_bspstore ar[IA64_AR_BSPSTORE]
#define ar_rnat   ar[IA64_AR_RNAT]
#define ar_fcr    ar[IA64_AR_FCR]
#define ar_eflag  ar[IA64_AR_EFLAG]
#define ar_csd    ar[IA64_AR_CSD]
#define ar_ssd    ar[IA64_AR_SSD]
#define ar_cflg   ar[IA64_AR_CFLG]
#define ar_fsr    ar[IA64_AR_FSR]
#define ar_fir    ar[IA64_AR_FIR]
#define ar_fdr    ar[IA64_AR_FDR]
#define ar_ccv    ar[IA64_AR_CCV]
#define ar_unat   ar[IA64_AR_UNAT]
#define ar_fpsr   ar[IA64_AR_FPSR]
#define ar_itc    ar[IA64_AR_ITC]
#define ar_pfs    ar[IA64_AR_PFS]
#define ar_lc     ar[IA64_AR_LC]
#define ar_ec     ar[IA64_AR_EC]
    /* Current Frame Marker (derived from pfs bits) */
    uint8_t cfm_sof;
    uint8_t cfm_sol;
    uint8_t cfm_sor;
    uint8_t cfm_rrb_gr;
    uint8_t cfm_rrb_fr;
    uint8_t cfm_rrb_pr;

    IA64MMUState mmu;
    IA64SalBridgeState sal_bridge;
    IA64InterruptState interrupt;
    IA64PalState pal;

    /*
     * Register Stack Engine state (SDM Vol.2 ch.6).  The register
     * stack backing store in guest memory is the authoritative home of
     * stacked register values; the emulator keeps the architecture's
     * physical stacked register file and its four partitions
     * explicitly.  rse_pgr[]/rse_pgr_nat[] form the circular physical
     * file and rse_bol is RSE.BOF, the physical index of the current
     * frame's GR32.  env->gr[32..127] hold the virtual
     * (renamed/rotated) view of the current frame.  The physical
     * registers of the frame may be stale: they are written when the
     * frame mapping changes.
     *
     * Partition counters follow SDM Vol.2 6.3 (all counts in
     * registers; the intervening NaT collection words of a partition
     * are counted separately by the *_nat fields):
     *   cfm_sof + rse_dirty + rse_clean + rse_invalid == 96
     *   AR.BSPSTORE == AR.BSP - 8*(rse_dirty + rse_dirty_nat)
     * rse_dirty/rse_dirty_nat go negative while the current frame is
     * incomplete (mandatory RSE loads pending after br.ret/rfi,
     * SDM Vol.2 6.8).  rse_cfle is RSE.CFLE (SDM Vol.2 table 6-1): it
     * is set while a br.ret/rfi mandatory load sequence is in
     * progress and cleared by interruption delivery or by completing
     * the sequence.
     */
    IA64RSEState rse;

    bool instruction_group_start;  /* next instruction starts a new group */

    IA64AlatState alat_state;

    /* Performance counter */
    uint64_t bundles_retired;

    IA64FPState fp;

    /*
     * Implemented page sizes, copied from the CPU model at realize time so
     * the MMU and VHPT paths do not have to reach the class on every check.
     */
    uint64_t insertable_page_mask;
    uint64_t purgeable_page_mask;

    /* Implementation limits, likewise copied out of the model. */
    uint8_t impl_pa_bits;
    uint8_t impl_va_msb;
    uint8_t impl_rid_bits;
    uint8_t impl_key_bits;

    /* The firmware's registration with the PAL emulation; zero = none. */
    IA64FirmwareRegistration firmware;

} CPUIA64State;

static inline bool ia64_pa_is_implemented(const CPUIA64State *env,
                                          uint64_t addr)
{
    return ia64_pa_bits_implemented(env->impl_pa_bits, addr);
}

static inline uint64_t ia64_pa_canonicalize(const CPUIA64State *env,
                                            uint64_t addr)
{
    return ia64_pa_bits_canonicalize(env->impl_pa_bits, addr);
}

static inline bool ia64_va_is_implemented(const CPUIA64State *env,
                                          uint64_t va)
{
    return ia64_va_msb_implemented(env->impl_va_msb, va);
}

static inline uint64_t ia64_va_canonicalize(const CPUIA64State *env,
                                            uint64_t va)
{
    return ia64_va_msb_canonicalize(env->impl_va_msb, va);
}

/* Physical page-number field of a PTE, bounded by the implemented width. */
static inline uint64_t ia64_pte_ppn_mask(const CPUIA64State *env)
{
    return (((1ULL << env->impl_pa_bits) - 1) & ~0xfffULL);
}

static inline uint64_t ia64_rid_mask(const CPUIA64State *env)
{
    return (1ULL << env->impl_rid_bits) - 1;
}

static inline uint64_t ia64_pkr_key_mask(const CPUIA64State *env)
{
    return ((1ULL << env->impl_key_bits) - 1) << IA64_PKR_KEY_SHIFT;
}

static inline uint64_t ia64_pkr_mask(const CPUIA64State *env)
{
    return IA64_PKR_VALID | IA64_PKR_WD | IA64_PKR_RD | IA64_PKR_XD |
           ia64_pkr_key_mask(env);
}

void ia64_tlb_bump_generation(CPUIA64State *env, bool is_ifetch);
void ia64_tlb_index_rebuild(CPUIA64State *env);
void ia64_tlb_bump_slot_generation(CPUIA64State *env, bool is_ifetch,
                                   uint16_t slot);
const IA64TlbEntry *ia64_tlb_find_slow(CPUIA64State *env, uint64_t va,
                                       uint32_t rid, bool is_ifetch);

void ia64_set_cfm_rrb_fr(CPUIA64State *env, uint32_t new_rrb);
void ia64_settle_rotating_fr(CPUIA64State *env);
void ia64_set_cfm_rrb_pr(CPUIA64State *env, uint32_t new_rrb);
void ia64_flush_suppressed_tlb(CPUIA64State *env);
void ia64_firmware_debug_capture(CPUIA64State *env, uint16_t vector,
                                 bool collected);

static inline bool ia64_key_check_enabled(const CPUIA64State *env,
                                          bool is_ifetch, bool is_rse)
{
    uint64_t translation_bit;

    if (!(env->psr & IA64_PSR_PK)) {
        return false;
    }

    translation_bit = is_ifetch ? IA64_PSR_IT :
                      (is_rse ? IA64_PSR_RT : IA64_PSR_DT);
    return env->psr & translation_bit;
}

/*
 * Raw protection-key lookup, gated only by the caller.  Used directly by
 * probe, whose key checks depend on PSR.pk alone: the probe query is a
 * virtual DTLB lookup even while PSR.dt is 0.
 */
static inline IA64Exception
ia64_key_exception_for_key(const CPUIA64State *env, uint32_t key,
                           uint8_t needed, bool is_ifetch)
{
    const uint64_t pkr_key = (uint64_t)key << IA64_PKR_KEY_SHIFT;
    uint64_t disable_bits = 0;
    bool matched = false;

    for (uint32_t i = 0; i < IA64_PKR_COUNT; i++) {
        uint64_t pkr = env->pkr[i];

        if ((pkr & IA64_PKR_VALID) &&
            (pkr & ia64_pkr_key_mask(env)) == pkr_key) {
            matched = true;
            disable_bits = pkr;
            break;
        }
    }

    if (!matched) {
        return is_ifetch ? IA64_EXCP_INST_KEY_MISS :
                           IA64_EXCP_DATA_KEY_MISS;
    }

    if (((needed & IA64_TLB_R) && (disable_bits & IA64_PKR_RD)) ||
        ((needed & IA64_TLB_W) && (disable_bits & IA64_PKR_WD)) ||
        ((needed & IA64_TLB_X) && (disable_bits & IA64_PKR_XD))) {
        return IA64_EXCP_KEY_PERMISSION;
    }

    return IA64_EXCP_NONE;
}

static inline IA64Exception
ia64_key_exception_for_access(const CPUIA64State *env, uint32_t key,
                              uint8_t needed, bool is_ifetch, bool is_rse)
{
    if (!ia64_key_check_enabled(env, is_ifetch, is_rse)) {
        return IA64_EXCP_NONE;
    }

    return ia64_key_exception_for_key(env, key, needed, is_ifetch);
}

/*
 * The rights that the PKR of @key disables.  A softmmu fill caches every
 * right of the page, not only the one it checked, so a load fill must not
 * leave a store to a write-disabled key without its Key Permission fault.
 */
static inline uint8_t
ia64_key_disabled_perm(const CPUIA64State *env, uint32_t key,
                       bool is_ifetch, bool is_rse)
{
    const uint64_t pkr_key = (uint64_t)key << IA64_PKR_KEY_SHIFT;

    if (!ia64_key_check_enabled(env, is_ifetch, is_rse)) {
        return 0;
    }
    for (uint32_t i = 0; i < IA64_PKR_COUNT; i++) {
        uint64_t pkr = env->pkr[i];

        if ((pkr & IA64_PKR_VALID) &&
            (pkr & ia64_pkr_key_mask(env)) == pkr_key) {
            return (pkr & IA64_PKR_RD ? IA64_TLB_R : 0) |
                   (pkr & IA64_PKR_WD ? IA64_TLB_W : 0) |
                   (pkr & IA64_PKR_XD ? IA64_TLB_X : 0);
        }
    }
    return IA64_TLB_R | IA64_TLB_W | IA64_TLB_X;
}

static inline IA64Exception
ia64_translation_exception_for_access_masked(const CPUIA64State *env,
                                             uint64_t pte, uint32_t key,
                                             uint8_t perm, uint8_t needed,
                                             bool is_ifetch, bool is_write,
                                             bool is_rse, uint64_t deferred)
{
    IA64Exception excp;

    /*
     * Once a translation is found the remaining faults are checked in the
     * architected order: Page Not Present, NaT Page Consumption, Key Miss,
     * Key Permission, Access Rights, Dirty Bit, Access Bit.
     */
    if (!(pte & IA64_PTE_PRESENT)) {
        return IA64_EXCP_PAGE_NOT_PRESENT;
    }

    /*
     * A NaTPage translation prevents every non-speculative reference:
     * instruction fetches, loads, stores and semaphores all raise NaT Page
     * Consumption.  Control-speculative loads instead defer the fault, which
     * the speculative probe helper decides before the access is attempted;
     * a deferred NaT Page precludes none of the key, rights and access-bit
     * conditions (SDM Vol 2 Table 5-3).
     */
    if (ia64_pte_ma(pte) == IA64_PTE_MA_NATPAGE &&
        !(deferred & (1ULL << IA64_EXCP_NAT_CONSUMPTION))) {
        return IA64_EXCP_NAT_CONSUMPTION;
    }

    excp = ia64_key_exception_for_access(env, key, needed, is_ifetch, is_rse);
    if (excp != IA64_EXCP_NONE && !(deferred & (1ULL << excp))) {
        return excp;
    }

    return ia64_pte_exception_for_access_masked(pte, perm, needed, is_ifetch,
                                                is_write, env->psr, deferred);
}

static inline IA64Exception
ia64_translation_exception_for_access(const CPUIA64State *env, uint64_t pte,
                                      uint32_t key, uint8_t perm,
                                      uint8_t needed, bool is_ifetch,
                                      bool is_write, bool is_rse)
{
    return ia64_translation_exception_for_access_masked(
        env, pte, key, perm, needed, is_ifetch, is_write, is_rse, 0);
}

static inline IA64Exception
ia64_tlb_exception_for_access(const CPUIA64State *env,
                              const IA64TlbEntry *entry, uint8_t perm,
                              uint8_t needed, bool is_ifetch,
                              bool is_write, bool is_rse)
{
    return ia64_translation_exception_for_access(env, entry->pte, entry->key,
                                                perm, needed, is_ifetch,
                                                is_write, is_rse);
}

static inline uint8_t ia64_rr_index(uint64_t va)
{
    return (va >> IA64_REGION_SHIFT) & IA64_REGION_MASK;
}

static inline uint64_t ia64_va_vpn_mask(uint64_t ps)
{
    return IA64_REGION7_PHYS_MASK & ~(ps - 1);
}

static inline uint64_t ia64_va_page_base(uint64_t va, uint64_t ps)
{
    return va & ia64_va_vpn_mask(ps);
}

static inline bool ia64_tlb_match(const IA64TlbEntry *entry, uint64_t va,
                                  uint32_t rid)
{
    if (!entry->valid || entry->ps == 0 || entry->rid != rid) {
        return false;
    }

    return ((va ^ entry->va) & entry->page_mask) == 0;
}

static inline unsigned ia64_tlb_index_bucket(uint64_t va, uint32_t rid,
                                             unsigned shift)
{
    uint64_t key = ((va & IA64_REGION7_PHYS_MASK) >> shift) ^
                   ((uint64_t)rid << 40) ^ shift;

    return (key * 0x9e3779b97f4a7c15ULL) >> (64 - IA64_TLB_INDEX_BITS);
}

/* The lowest slot whose entry maps va under rid, or -1: as a scan finds it. */
static inline int ia64_tlb_index_find(const IA64TlbIndex *index,
                                      const IA64TlbEntry *tlb, uint64_t va,
                                      uint32_t rid)
{
    uint64_t shifts = index->shift_mask;
    int best = -1;

    while (shifts != 0) {
        unsigned shift = ctz64(shifts);
        unsigned link = index->head[ia64_tlb_index_bucket(va, rid, shift)];

        shifts &= shifts - 1;
        while (link != 0) {
            int slot = link - 1;

            if ((best < 0 || slot < best) &&
                ia64_tlb_match(&tlb[slot], va, rid)) {
                best = slot;
            }
            link = index->next[slot];
        }
    }
    return best;
}

static inline QEMU_ALWAYS_INLINE uint16_t
ia64_micro_tlb_index(uint64_t va, uint32_t rid)
{
    uint64_t page = va >> IA64_MICRO_TLB_PAGE_SHIFT;

    return (page ^ (page >> 17) ^ (page >> 32) ^ rid) &
           (IA64_MICRO_TLB_SIZE - 1);
}

static inline QEMU_ALWAYS_INLINE const IA64TlbEntry *
ia64_tlb_find_cached(CPUIA64State *env, uint64_t va, uint32_t rid,
                     bool is_ifetch)
{
    IA64TlbEntry *tlb = is_ifetch ? env->mmu.tlb_inst : env->mmu.tlb_data;
    IA64MicroTlbEntry *micro = is_ifetch ? env->mmu.tlb_inst_micro :
                                           env->mmu.tlb_data_micro;
    IA64MicroTlbEntry *cached = &micro[ia64_micro_tlb_index(va, rid)];
    uint32_t generation = is_ifetch ? env->mmu.tlb_inst_generation :
                                      env->mmu.tlb_data_generation;

    if (cached->valid && cached->generation == generation &&
        cached->rid == rid &&
        ((va ^ cached->va) & cached->page_mask) == 0 &&
        cached->slot_generation == tlb[cached->slot].micro_generation) {
        return &tlb[cached->slot];
    }

    return ia64_tlb_find_slow(env, va, rid, is_ifetch);
}

static inline bool ia64_tlb_entry_covers_va_any_rid(const IA64TlbEntry *entry,
                                                    uint64_t va)
{
    if (!entry->valid || entry->ps == 0) {
        return false;
    }
    if (ia64_rr_index(entry->va) != ia64_rr_index(va)) {
        return false;
    }
    return ((entry->va ^ va) & entry->page_mask) == 0;
}

static inline bool ia64_tlb_has_explicit_va_mapping(const IA64TlbEntry *tlb,
                                                    uint16_t tlb_count,
                                                    uint64_t va)
{
    uint16_t i;

    for (i = 0; i < tlb_count; i++) {
        if (ia64_tlb_entry_covers_va_any_rid(&tlb[i], va)) {
            return true;
        }
    }
    return false;
}

static inline bool ia64_page_shift_insertable(const CPUIA64State *env,
                                              uint8_t page_shift)
{
    return (env->insertable_page_mask >> page_shift) & 1;
}

static inline uint32_t ia64_region_rid(const CPUIA64State *env, uint64_t va)
{
    return ia64_rr_rid(env->rr[ia64_rr_index(va)]);
}

static inline bool ia64_current_code_tlb_ed(CPUIA64State *env)
{
    IA64CodeTlbEdCache *cached = &env->mmu.code_tlb_ed;
    const IA64TlbEntry *entry;
    uint32_t generation;
    uint32_t rid;

    if (!(env->psr & IA64_PSR_IT)) {
        return false;
    }

    rid = ia64_region_rid(env, env->ip);
    generation = env->mmu.tlb_inst_generation;
    if (cached->valid && cached->generation == generation &&
        cached->rid == rid &&
        ((env->ip ^ cached->va) & cached->page_mask) == 0 &&
        cached->slot_generation ==
            env->mmu.tlb_inst[cached->slot].micro_generation) {
        return cached->ed;
    }

    entry = ia64_tlb_find_cached(env, env->ip, rid, true);
    if (!entry) {
        cached->valid = false;
        return false;
    }

    *cached = (IA64CodeTlbEdCache) {
        .va = entry->va,
        .page_mask = entry->page_mask,
        .rid = entry->rid,
        .generation = generation,
        .slot_generation = entry->micro_generation,
        .slot = entry->slot,
        .ed = (entry->pte & IA64_PTE_ED) != 0,
        .valid = true,
    };
    return cached->ed;
}

static inline uint64_t ia64_region_itir(const CPUIA64State *env, uint64_t va)
{
    uint64_t rr = env->rr[ia64_rr_index(va)];

    return (rr & (IA64_ITIR_PS_MASK << IA64_ITIR_PS_SHIFT)) |
           (((rr & IA64_RR_RID_MASK) >> IA64_RR_RID_SHIFT) <<
            IA64_ITIR_KEY_SHIFT);
}

static inline bool ia64_sal_boot_environment_active(const CPUIA64State *env)
{
    return ia64_firmware_registered(&env->firmware) &&
           env->cr_iva == env->firmware.ivt &&
           (env->psr & IA64_PSR_IC) != 0;
}

static inline bool ia64_data_nested_tlb_active(const CPUIA64State *env)
{
    return !(env->psr & IA64_PSR_IC) && !env->exception_state.psr_ic_inflight;
}

static inline bool ia64_sal_boot_virtual_pa(const CPUIA64State *env,
                                            uint64_t va, uint64_t *pa)
{
    /*
     * Before ExitBootServices(), IA-64 OS loaders execute under the SAL
     * environment and may run in virtual mode while SAL still owns IVA and
     * translation faults.  Model SAL's boot-time identity mappings when the
     * firmware IVT is still active.
     */
    if (!ia64_sal_boot_environment_active(env)) {
        return false;
    }

    if (ia64_rr_index(va) != 0 || va >= IA64_FW_BOOT_IDENTITY_LIMIT) {
        return false;
    }

    /*
     * SAL's identity TCs serve misses only.  A TR or TC that the loader put
     * over the address translates it (SDM Vol 2 4.1.1): the OpenVMS loader
     * maps VA 0x2000_0000 to PA 0x400_0000 before it branches to IPB.  The
     * lookup that follows handles that range.
     */
    if (ia64_tlb_has_explicit_va_mapping(env->mmu.tlb_inst,
                                         env->mmu.tlb_inst_count, va) ||
        ia64_tlb_has_explicit_va_mapping(env->mmu.tlb_data,
                                         env->mmu.tlb_data_count, va)) {
        return false;
    }

    *pa = va;
    return true;
}

static inline bool ia64_sal_boot_identity_pa_type(const CPUIA64State *env,
                                                  uint64_t va, uint64_t *pa,
                                                  bool is_inst)
{
    uint64_t phys = va & IA64_REGION7_PHYS_MASK;

    /*
     * This models SAL's boot-time TLB miss handler, which exists only while
     * SAL still owns the IVT (until ExitBootServices() completes); it is a
     * miss fallback only.  It inserts VA = PA with the region bits removed
     * (SAL 245359-007 3.3.1; the i2000 SAL_B data-miss handler drops the
     * region bits with dep r29=0,r29,61,3).  Most calls are ordinary kernel
     * misses, so reject them before the linear scan of the TR/TC table.
     */
    if (!ia64_sal_boot_environment_active(env) ||
        phys >= IA64_FW_BOOT_IDENTITY_LIMIT) {
        return false;
    }

    /*
     * An explicit TR/TC for the same virtual range always wins: a RID
     * mismatch there must remain an architectural TLB miss rather than
     * silently falling back to a different identity physical address.  (This
     * is only reached after the cached TLB/TR lookup has already missed.)
     *
     * ITRs and DTRs are independent translation resources (SDM Vol.2 4.1.1):
     * a data reference must only defer to data TRs and an instruction fetch
     * only to instruction TRs.  The XP-era loader installs a 4th ITR for its
     * [64-80MB] decompression range but no matching DTR.
     */
    if (is_inst) {
        if (ia64_tlb_has_explicit_va_mapping(
                env->mmu.tlb_inst, env->mmu.tlb_inst_count, va)) {
            return false;
        }
    } else {
        if (ia64_tlb_has_explicit_va_mapping(
                env->mmu.tlb_data, env->mmu.tlb_data_count, va)) {
            return false;
        }
    }

    *pa = phys;
    return true;
}

/* Data-reference default: defers only to data TRs. */
static inline bool ia64_sal_boot_identity_pa(const CPUIA64State *env,
                                             uint64_t va, uint64_t *pa)
{
    return ia64_sal_boot_identity_pa_type(env, va, pa, false);
}

static inline bool ia64_vhpt_config_valid(const CPUIA64State *env,
                                          uint8_t *size,
                                          bool *long_format)
{
    uint64_t pta = env->cr_pta;

    /*
     * PTA.ve gates only the hardware VHPT walker.  Software-visible thash and
     * IHA still use the configured PTA base, size, and format.
     */
    *size = (pta & IA64_PTA_SIZE_MASK) >> IA64_PTA_SIZE_SHIFT;
    *long_format = pta & IA64_PTA_VF;
    if (*size < 15 || *size > (*long_format ? 61 : 52)) {
        return false;
    }
    return true;
}

static inline bool ia64_vhpt_walker_enabled(const CPUIA64State *env,
                                            uint64_t va, bool is_ifetch,
                                            bool is_rse,
                                            uint8_t *size,
                                            bool *long_format)
{
    if (!(env->cr_pta & IA64_PTA_VE)) {
        return false;
    }
    if (!ia64_vhpt_config_valid(env, size, long_format)) {
        return false;
    }
    if (!(env->rr[ia64_rr_index(va)] & IA64_RR_VE)) {
        return false;
    }
    if (!(env->psr & IA64_PSR_DT) ||
        (is_rse && !(env->psr & IA64_PSR_RT))) {
        return false;
    }
    if (is_ifetch &&
        (env->psr & (IA64_PSR_IT | IA64_PSR_IC)) !=
        (IA64_PSR_IT | IA64_PSR_IC)) {
        return false;
    }
    return true;
}

static inline bool ia64_exception_initializes_iha(int excp)
{
    return excp != IA64_EXCP_ALT_ITLB &&
           excp != IA64_EXCP_ALT_DTLB &&
           excp != IA64_EXCP_DATA_NESTED_TLB &&
           excp != IA64_EXCP_INST_KEY_MISS &&
           excp != IA64_EXCP_DATA_KEY_MISS &&
           excp != IA64_EXCP_KEY_PERMISSION;
}

bool ia64_vhpt_walk(CPUIA64State *env, uint64_t va, uint32_t rid,
                    bool is_ifetch, bool is_rse, uint8_t access_level,
                    uint64_t *pa, uint8_t *perm);
bool ia64_vhpt_walk_full(CPUIA64State *env, uint64_t va, uint32_t rid,
                         bool is_ifetch, bool is_rse, uint8_t access_level,
                         uint64_t *pa, uint8_t *perm, uint64_t *pte,
                         uint32_t *key,
                         const IA64TlbEntry **installed_entry);
bool ia64_vhpt_pte_not_present(CPUIA64State *env, uint64_t va,
                               bool is_ifetch, bool is_rse,
                               uint64_t *entry_va);
bool ia64_vhpt_entry_accessible(CPUIA64State *env, uint64_t va,
                                bool is_ifetch, bool is_rse,
                                uint64_t *entry_va);
uint64_t ia64_vhpt_hash_address(CPUIA64State *env, uint64_t va);
bool ia64_translate_data_access(CPUIA64State *env, uint64_t va,
                                bool is_write, uint64_t *pa);

void ia64_set_psr(CPUIA64State *env, uint64_t value);
void ia64_set_psr_bn(CPUIA64State *env, bool bank1);
void ia64_pmu_sync(CPUIA64State *env);
void ia64_pmu_configure(CPUIA64State *env);
void ia64_pmu_reset(CPUIA64State *env);
void ia64_pmu_timer_cb(void *opaque);
void ia64_rse_delivery_check(CPUIA64State *env, int excp);

CPUState *ia64_cpu_by_sapic_id(uint8_t id, uint8_t eid);
void ia64_sapic_set_irq(CPUState *cs, uint8_t vector);
void ia64_cpu_raise_init(CPUState *cs);
void ia64_cpu_raise_pmi(CPUState *cs, unsigned vector);
void ia64_interrupt_transaction(uint64_t address, uint64_t data);
void ia64_cpu_set_pmi_pin(CPUState *cs, int level);
void ia64_cpu_set_lint(CPUState *cs, int pin, int level);
void ia64_lint_lrr_written(CPUIA64State *env, int pin);
void ia64_sapic_update_interrupt(CPUIA64State *env);
bool ia64_sapic_has_pending(CPUIA64State *env);
int  ia64_sapic_accept(CPUIA64State *env);
void ia64_sapic_eoi(CPUIA64State *env);
int  ia64_sapic_get_ivr(CPUIA64State *env);
void ia64_itm_update(CPUIA64State *env, uint64_t itm_value);
void ia64_itc_sync(CPUIA64State *env);

extern const VMStateDescription vmstate_ia64_cpu;
void ia64_itc_advance_pending_itm(CPUIA64State *env);
void ia64_itc_check_timer(CPUIA64State *env);
void ia64_itc_enter_halt(CPUIA64State *env);

/*
 * The value muldiv64(v, mul, div) computes, without a division: every ITC
 * read converts the virtual clock.  floor(x * div_inv / 2^64) is at most 1
 * below floor(x / div), so the remainder test corrects it exactly.
 */
static inline uint64_t ia64_itc_scale(const IA64ItcScale *s, uint64_t v)
{
    if (likely(v <= s->max_in)) {
        uint64_t x = v * s->mul;
        uint64_t q = ((unsigned __int128)x * s->div_inv) >> 64;
        uint64_t r = x - q * s->div;

        while (r >= s->div) {
            q++;
            r -= s->div;
        }
        return q;
    }
    return muldiv64(v, s->mul, s->div);
}

/*
 * ITC rate.  On real parts the interval time counter runs at the processor
 * clock (PAL_FREQ_RATIOS reports the same ratio for both), and firmware
 * written for them stalls on ar.itc scaled by that frequency: the HP i2000's
 * splash countdown ran 4x slow while the ITC ticked at a fixed 200 MHz.
 * The rate is cached per CPU from its PAL profile at reset.
 */
static inline uint64_t ia64_itc_ns_to_ticks(const CPUIA64State *env, int64_t ns)
{
    return ia64_itc_scale(&env->itc_to_ticks, ns);
}

/*
 * The fewest nanoseconds in which ITC advances by @ticks: the inverse of
 * ia64_itc_ns_to_ticks() rounds up, so a deadline computed with it does not
 * expire while ITC is still short of its match value.  @ticks must not
 * exceed ia64_itc_ns_to_ticks(env, INT64_MAX).
 */
static inline int64_t ia64_itc_ticks_to_ns(const CPUIA64State *env, uint64_t ticks)
{
    uint64_t ns = ia64_itc_scale(&env->itc_to_ns, ticks);

    return ns + (ia64_itc_ns_to_ticks(env, ns) < ticks);
}

static inline bool ia64_external_interrupt_vector_valid(uint8_t vector)
{
    return vector == 0 || vector == 2 || vector >= 16;
}

static inline int64_t ia64_itc_clock_ns(void)
{
    return qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
}

static inline uint64_t ia64_itc_read(CPUIA64State *env)
{
    ia64_itc_advance_pending_itm(env);
    return env->ar_itc;
}

static inline void ia64_itc_write(CPUIA64State *env, uint64_t value)
{
    env->ar_itc = value;
    env->interrupt.itc_base = value;
    env->interrupt.itc_base_ns = ia64_itc_clock_ns();
    env->interrupt.itm_last_match_valid = false;
}

typedef struct IA64BootInfo {
    uint64_t firmware_base;
    uint64_t firmware_entry;
    uint64_t global_pointer;
    uint64_t iva;
    uint64_t bsp;
    uint64_t stack_pointer;
    uint64_t rsc;
    /*
     * The no-firmware entry state (microprogram battery, qtests) stands in
     * for a firmware that has already registered; a real firmware entry
     * leaves this zero and registers itself.
     */
    IA64FirmwareRegistration firmware;
    bool powered_off;
    /*
     * Real-firmware entry (machine realfw mode): instead of the project
     * firmware's synthetic entry state, enter at firmware_entry with the
     * architected PALE_RESET exit state for a healthy normal cold boot
     * (SDM Vol.2 rev 1.1 sec 11.2.2), twice: GR20 = SALE_ENTRY state
     * parameter (function RECOVERY_CHECK = 3, then RESET = 0), GR32 = 0
     * (entered from PALE_RESET), GR33 = geographic processor id, GR34 =
     * PAL_PROC call address, GR35 = self-test state (0 = healthy), GR36 =
     * raw_pal_reset_return on the first call and the PAL authentication
     * procedure on the second, GR37 = 0 (no self-test control), CFM.sof = 96,
     * AR.RSC = 0, PSR = {bn=1}, DCR = 0, cr.iva = 0 on the first call and
     * iva on the second.
     */
    bool raw_entry;
    /* GR33 is the processor's geographic id: ia64_cpu_geographic_id(). */
    uint64_t raw_pal_proc;  /* GR34 */
    uint64_t raw_pal_auth;  /* GR36, RESET call */
    /*
     * GR36 on the RECOVERY_CHECK call: PAL_RESET's return address.  Its
     * break 0x100007 makes the second SALE_ENTRY call.
     */
    uint64_t raw_pal_reset_return;
    /*
     * PALE_PMI's return address in BR0 before PAL_COPY_PAL moves PAL: its
     * break 0x100008 resumes the interrupted context.
     */
    uint64_t raw_pal_pmi_return;
} IA64BootInfo;

/* The same return point in PAL_COPY_PAL's copy, from its PAL_PROC entry. */
#define IA64_PAL_COPY_PMI_RETURN_OFFSET 0x20

/* A purge that another processor broadcast with ptc.g or ptc.ga. */
typedef struct IA64GlobalPurge {
    uint64_t va;
    uint64_t ps;
    uint32_t rid;
    bool alat;
} IA64GlobalPurge;

#define IA64_GLOBAL_PURGE_MAX 16

/*
 * The global purges that this processor must do before its next translation
 * block, so one that sleeps need not wake for them.
 */
typedef struct IA64GlobalPurges {
    QemuSpin lock;
    uint32_t count;     /* one more than the maximum: purge the whole TC */
    bool alat;
    IA64GlobalPurge purge[IA64_GLOBAL_PURGE_MAX];
} IA64GlobalPurges;

struct ArchCPU {
    CPUState parent_obj;
    CPUIA64State env;
    QEMUTimer *itm_timer;
    QEMUTimer *pmu_timer;
    struct IA64IdleState *idle;     /* NULL: no idle sleep */
    IA64GlobalPurges global_purges;
    IA64BootInfo boot_info;
    IA64FirmwareDebugState firmware_debug;
    bool boot_info_valid;
    bool boot_info_pending;
    /*
     * Set only between SAL's return to PAL_RESET and the reset that makes
     * the second SALE_ENTRY call (function RESET); never migrated.
     */
    bool sale_reset_call;
    /*
     * The chipset asserted this agent's A[31:28]# signal at the last RESET#:
     * the outputs are tristated and the processor does not begin execution
     * (251109-001 Table 5-1 and A.1.51).
     */
    bool outputs_tristated;
    bool alat_full;
    /* The board's bus clock, the input clock of PAL_FREQ_RATIOS, in Hz. */
    uint64_t input_clock_hz;
    /*
     * The processor's geographic id on its bus ("geographic-id"): the board
     * sets it per socket; UINT32_MAX (unset) means the CPU index.
     */
    uint32_t geographic_id;
    bool idle_sleep;
    uint32_t socket_id;
    uint32_t core_id;
    uint32_t thread_id;
    uint32_t cores_per_socket;
    uint32_t threads_per_core;
    uint32_t package_base;
    uint32_t package_cpus;
};

/*
 * The processor's geographic id: PALE_RESET hands it to SAL in GR33, and
 * PAL_FIXED_ADDR returns the same value (SDM vol. 2 11.2.2).
 */
static inline uint64_t ia64_cpu_geographic_id(const IA64CPU *cpu)
{
    return cpu->geographic_id != UINT32_MAX ? cpu->geographic_id :
           (uint64_t)MAX(CPU(cpu)->cpu_index, 0);
}

void ia64_cpu_set_boot_info(IA64CPU *cpu, const IA64BootInfo *info);
void ia64_cpu_reset_to_boot_info(IA64CPU *cpu);
G_NORETURN void ia64_cpu_pal_reset_return(CPUIA64State *env);

/*
 * Model-dependent PAL response data.  Rather than sprinkling is_montecito /
 * is_merced conditionals through the PAL dispatcher, each CPU model points at
 * one profile carrying the values that differ between generations.  Values that
 * are still identical across every supported model (PAL_VERSION words, cache
 * geometry, PA/VA widths) stay shared in arch/pal.c and are not duplicated
 * here; add them to the profile when a model needs to differ.
 */
/*
 * One cache level as PAL_CACHE_INFO reports it.  Fields map directly onto the
 * cache_info_1/cache_info_2 layouts of SDM Vol. 2 figures 11-6 and 11-7.
 * A level is described once per cache type (1 = instruction, 2 = data or
 * unified); an absent (level, type) pair has size == 0 and is rejected.
 */
typedef struct IA64PalCacheLevel {
    uint32_t size;            /* bytes; 0 marks the pair as not implemented */
    uint8_t  associativity;
    uint8_t  line_shift;      /* log2 of the line size in bytes */
    uint8_t  stride_shift;
    /* 0 = write-through, 1 = write-back; the rx2600's L1I reports 3. */
    uint8_t  attribute;
    uint8_t  store_latency;
    uint8_t  load_latency;
    uint8_t  tag_lsb;
    /*
     * config_info_2{39:32}, log2 of the minimum separation of aliased
     * addresses; 0 reports the way span, tag_lsb.
     */
    uint8_t  alias_boundary;
    uint8_t  store_hints;     /* SDM Vol. 2 Table 11-68 */
    uint8_t  load_hints;      /* SDM Vol. 2 Table 11-69 */
    bool     unified;
    /*
     * PAL_CACHE_PROT_INFO cache_protection[0] and [1] (SDM Vol. 2 figure
     * 11-7); both zero report data and tag as unprotected.
     */
    uint32_t protection[2];
} IA64PalCacheLevel;

/* PAL_HALT_INFO power states (SDM Vol. 2 PAL_HALT_INFO). */
#define IA64_PAL_HALT_STATES      8
#define IA64_PAL_HALT_IMPLEMENTED (1ULL << 60)
#define IA64_PAL_HALT_COHERENT    (1ULL << 61)

#define IA64_PAL_CACHE_LEVELS 3
#define IA64_PAL_CACHE_TYPES  2   /* index 0 = instruction, 1 = data/unified */

/*
 * One translation cache as PAL_VM_INFO reports it, indexed the same way.
 * num_entries == 0 marks a (level, type) pair the processor does not
 * implement, for which PAL_VM_INFO must return an invalid-argument status.
 */
typedef struct IA64PalTcLevel {
    uint16_t num_entries;
    uint8_t  num_ways;        /* equals num_entries when fully associative */
    uint8_t  num_sets;        /* 1 when fully associative */
    bool     unified;
    bool     preferred_page_size_optimized;
    bool     reduced_by_trs;  /* installed TRs consume entries in this TC */
    uint64_t page_mask;       /* page sizes usable by this TC */
} IA64PalTcLevel;

/* features_avail, features_status at reset and features_control. */
typedef struct IA64PalFeatures {
    uint64_t avail;
    uint64_t status;
    uint64_t control;
} IA64PalFeatures;

typedef struct IA64PalProfile {
    /*
     * The address PAL_PLATFORM_ADDR takes for the I/O port block: the top
     * 64 MB of the processor's implemented physical address space (see
     * ia64_pal_io_block_pa).
     */
    uint64_t io_block_pa;
    /*
     * PAL_PROC_GET/SET_FEATURES implementation-specific feature sets: bit n
     * stands for set 16 + n, described by impl_features[n].  The architected
     * sets 1-15 answer -2 and set 0 is always there (SDM Vol. 2,
     * PAL_PROC_GET_FEATURES).  A set above the last one answers -8, or -2
     * with feature_set_beyond_invalid.
     */
    uint32_t impl_feature_sets;
    IA64PalFeatures proc_features;
    IA64PalFeatures impl_features[IA64_PAL_IMPL_FEATURE_SETS];
    bool feature_set_beyond_invalid;
    IA64PalFeatures bus_features;
    /* PAL_FREQ_RATIOS: each ratio is reported as (num << 32) | den. */
    uint32_t proc_ratio_num, proc_ratio_den;   /* processor / base */
    uint32_t bus_ratio_num, bus_ratio_den;      /* system bus / base */
    uint32_t itc_ratio_num, itc_ratio_den;      /* interval timer / base */
    /*
     * PAL procedures that post-date the original Itanium (Merced).  When false,
     * these indices return PAL_STATUS_NOT_IMPLEMENTED so the merced model
     * reports the Merced-era PAL surface (245318-001/-002 §11.8).
     */
    bool has_post_merced_pal;

    /* PAL_VERSION: PAL_B/PAL_A model and revision, BCD (SDM Vol. 2 11.8). */
    uint8_t pal_b_model, pal_b_revision;
    uint8_t pal_vendor;
    uint8_t pal_a_model, pal_a_revision;
    /*
     * The minimum version PAL_VERSION reports first; all zero means the
     * current one.
     */
    uint8_t pal_min_b_model, pal_min_b_revision;
    uint8_t pal_min_a_model, pal_min_a_revision;
    /* PAL_BRAND_INFO exists, which it does from Montecito on. */
    bool has_brand_info;
    /*
     * PAL_MC_ERROR_INFO info_index 1 answers the processor state parameter
     * of a corrected event with all state valid even when no machine check
     * occurred, while info_index 0 has no error map.
     */
    bool mc_error_info_corrected_psp;
    /*
     * PAL_PREFETCH_VISIBILITY answers 1, "not necessary on remote
     * processors", instead of 0.
     */
    bool prefetch_vis_not_needed;

    /*
     * PAL_MEM_ATTRIB: bit n set for each implemented memory-attribute
     * encoding n (SDM Vol. 2 figure 11-34 and section 4.4).
     */
    uint64_t memory_attributes;

    /* PAL_CACHE_INFO / PAL_CACHE_PROT_INFO geometry, and the summary counts. */
    IA64PalCacheLevel cache[IA64_PAL_CACHE_LEVELS][IA64_PAL_CACHE_TYPES];
    uint8_t cache_levels;
    uint8_t unique_caches;

    /* PAL_VM_INFO geometry, and the PAL_VM_SUMMARY counts derived from it. */
    IA64PalTcLevel tc[IA64_PAL_CACHE_LEVELS][IA64_PAL_CACHE_TYPES];
    uint8_t tc_levels;
    uint8_t unique_tcs;
    /* PAL_VM_SUMMARY hash_tag_id: the thash/ttag algorithm. */
    uint8_t hash_tag_id;
    /*
     * PAL_VM_TR_READ reports the fixed TR_valid tr_read_valid[tr_type] for
     * every TR, returns 0 in the PTE fields it marks invalid and no page
     * size in the RR word.  Otherwise every field of an inserted TR is valid.
     */
    bool tr_read_fixed_valid;
    uint8_t tr_read_valid[2];

    /*
     * PAL_PERF_MON_INFO: PAL_WIDTH, the low words of PAL_PMC_MASK and
     * PAL_RETIRED_MASK.
     */
    uint8_t perf_counter_width;
    uint64_t perf_pmc_mask;
    uint64_t perf_retired_mask;
    /* PAL_REGISTER_INFO request 2, CR0-63. */
    uint64_t cr_implemented_low;
    /*
     * PAL_HALT_INFO pal_power_mgmt_info per state; PAL_HALT enters a state
     * from 1 up that is implemented here.
     */
    uint64_t halt_info[IA64_PAL_HALT_STATES];
    /*
     * The region registers as PALE_RESET hands them over; the SDM leaves
     * them undefined (Vol. 2 11.2.2, PALE_RESET Exit State).
     */
    uint64_t rr_reset;
    /*
     * PAL_MEM_FOR_TEST (PAL_TEST_INFO in later SDMs): the bytes and the
     * alignment of the buffer that PAL_TEST_PROC needs.
     */
    uint64_t test_bytes_needed;
    uint64_t test_alignment;
    bool test_info_phase;     /* PAL_TEST_INFO's test_phase argument */
    /*
     * PAL_COPY_INFO: the bytes of copy type 0, and the fixed part of the
     * IA-32 buffer of copy type 1 (target/ia64/arch/pal.c).
     */
    uint64_t copy_bytes;
    uint64_t copy_ia32_bytes;
} IA64PalProfile;

/*
 * One PMC or PMD of a model's PMU.  Bits outside mask are ignored: writes
 * drop them and reads return 0 (SDM Vol. 1 3.1.1), so a register with no
 * mask reads 0 like an unimplemented one.  Reads return bit sext_bit in the
 * bits of sext_mask.
 */
typedef struct IA64PmuRegister {
    uint64_t mask;
    uint64_t sext_mask;
    uint8_t sext_bit;
    /* The value after hardware reset and PAL's PMU setup. */
    uint64_t reset;
} IA64PmuRegister;

typedef struct IA64PmuLayout {
    IA64PmuRegister pmc[IA64_PMC_COUNT];
    IA64PmuRegister pmd[IA64_PMD_COUNT];
    /* Generic counters: count bits, and whether the bit above records a carry. */
    uint8_t count_bits;
    bool overflow_bit;
    /* Implemented bits of the event select field. */
    uint8_t es_mask;
    /* PMC4's PMU enable bit, or 0 where the model has none. */
    uint64_t pmc4_enable;
} IA64PmuLayout;

/* The value a PMC or PMD holds after a write, per the model's layout. */
static inline uint64_t ia64_pmu_register_value(const IA64PmuRegister *reg,
                                               uint64_t value)
{
    value &= reg->mask;
    if (reg->sext_mask && (value >> reg->sext_bit) & 1) {
        value |= reg->sext_mask;
    }
    return value;
}

struct IA64CPUClass {
    CPUClass parent_class;

    DeviceRealize parent_realize;
    ResettablePhases parent_phases;

    /* Guest-visible processor-model data. */
    uint64_t cpuid_version;
    uint64_t cpuid_features;
    /*
     * IA-32 CPUID(1) EAX reported by the hardware IA-32 engine.  x86
     * family 7 is the assignment for the original Itanium's engine (Intel
     * AP-485 processor-identification tables); Madison's reads 0x00100F15.
     */
    uint32_t ia32_cpuid_version;
    /* IA-32 CPUID(2) cache and TLB descriptors: EAX, EBX, ECX, EDX. */
    uint32_t ia32_cpuid_leaf2[4];
    /*
     * The engine reports PAE in CPUID(1) EDX, and a leaf above the highest
     * one returns that leaf's data, as the IA-32 SDM describes for CPUID.
     */
    bool ia32_cpuid_pae;
    bool ia32_cpuid_high_leaf_repeats;
    /*
     * Translation-register file sizes.  These are asymmetric on the original
     * Itanium (8 ITR / 48 DTR, 248701-002 §2.5.6); Madison/Montecito use 64 of
     * each in this model.  Bounds-checked separately for itr.i vs itr.d.
     */
    uint8_t itr_count;
    uint8_t dtr_count;
    /* Page sizes accepted by itr/itc/mov-to-RR, and by ptc/ptr. */
    uint64_t insertable_page_mask;
    uint64_t purgeable_page_mask;
    /* Implemented physical/virtual address, region-ID and key widths. */
    uint8_t impl_pa_bits;
    uint8_t impl_va_msb;
    uint8_t impl_rid_bits;
    uint8_t impl_key_bits;
    bool has_native_ia32;
    bool has_virtualization;
    bool is_montecito;
    /*
     * With PSR.ac = 0 the model decides which unaligned references fault
     * (SDM Vol. 2 4.5).  unaligned_windows: an integer reference must stay
     * in an 8-byte window, an FP one in a 16-byte window, FP pairs and
     * spill/fill are naturally aligned, and a UC or WC reference faults when
     * it crosses 8 bytes (251110-003 sec 5.5).  Otherwise only a 4 KiB
     * crossing faults.
     */
    bool unaligned_windows;
    /*
     * Without unaligned_windows: an integer reference faults when it leaves
     * its naturally aligned block of this many bytes; 0 leaves only the 4 KiB
     * rule.  The Itanium processor handles misaligned integer accesses
     * within 16-byte blocks (251110-003 sec 2.4.2); no document here gives
     * its FP rule.
     */
    uint8_t unaligned_int_block;
    /*
     * No Unaligned Data Reference fault on a non-writeback target, even with
     * PSR.ac = 1.  The SDM exempts only IA-32 port references (Vol. 2
     * 10.7.1); the SDV firmware issues an unaligned 4-byte store to a port
     * with PSR.ac = 1 during POST (82c8344), so Merced keeps the exemption
     * until that firmware runs against the SDM rule.
     */
    bool unaligned_uc_exempt;
    /* Data Debug on every access across 16 bytes (251110-003 12.3). */
    bool dbr_cross16;
    const IA64PalProfile *pal;
    /* NULL keeps all IA64_PMC_COUNT/IA64_PMD_COUNT registers as storage. */
    const IA64PmuLayout *pmu;
};

static inline IA64CPU *ia64_cpu_from_cpu_state(CPUState *cs)
{
    return container_of(cs, IA64CPU, parent_obj);
}

static inline IA64FirmwareDebugState *
ia64_firmware_debug_state(CPUIA64State *env)
{
    return &ia64_cpu_from_cpu_state(env_cpu(env))->firmware_debug;
}

static inline const IA64FirmwareDebugState *
ia64_firmware_debug_state_const(const CPUIA64State *env)
{
    return &ia64_cpu_from_cpu_state(env_cpu((CPUIA64State *)env))
            ->firmware_debug;
}

/* Base of the firmware's RAM-top CPU-assist region for this machine. */
static inline uint64_t ia64_fw_cpu_assist_base(CPUIA64State *env)
{
    return env->firmware.assist_base;
}

static inline IA64CPUClass *ia64_env_cpu_class(CPUIA64State *env)
{
    /*
     * CPUState caches CPUClass during its parent instance initialization
     * specifically so hot paths do not repeat QOM's dynamic type lookup.
     * That initialization precedes every IA64CPU instance callback.
     */
    return container_of(env_cpu(env)->cc, IA64CPUClass, parent_class);
}

#endif
