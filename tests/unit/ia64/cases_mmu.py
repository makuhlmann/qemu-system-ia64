"""MMU, TLB, VHPT, and protection-key microprograms."""

from __future__ import annotations

from .case import (CaseMetadata, CaseObservation, bind_cases)
from .encoding import (
    DTR_PTE_NATPAGE,
    DTR_PTE_UC,
    DTR_PTE_WB,
    EIGHT_K_ITIR,
    HIGH_TR_BASE,
    IA64_ALT_DTLB_VECTOR,
    IA64_ALT_ITLB_VECTOR,
    IA64_BREAK_VECTOR,
    IA64_CR_SAPIC_IRR3,
    IA64_DATA_ACCESS_BIT_VECTOR,
    IA64_DATA_ACCESS_VECTOR,
    IA64_DATA_DIRTY_VECTOR,
    IA64_DATA_KEY_MISS_VECTOR,
    IA64_DATA_NESTED_TLB_VECTOR,
    IA64_DCR_BE,
    IA64_DCR_DA,
    IA64_DCR_DD,
    IA64_DEBUG_VECTOR,
    IA64_DCR_DK,
    IA64_DCR_DM,
    IA64_DTLB_VECTOR,
    IA64_ITLB_VECTOR,
    IA64_EXCP_ALT_DTLB,
    IA64_EXCP_DATA_ACCESS,
    IA64_EXCP_DATA_KEY_MISS,
    IA64_EXCP_ILLEGAL,
    IA64_EXCP_NAT_CONSUMPTION,
    IA64_EXCP_NONE,
    IA64_EXCP_PAGE_NOT_PRESENT,
    IA64_EXCP_RESERVED_REG_FIELD,
    IA64_EXCP_UNALIGNED,
    IA64_EXCP_UNIMPL_DATA_ADDR,
    IA64_FIRMWARE_IVT_BASE,
    IA64_FW_IDENTITY_BASE,
    IA64_GENERAL_VECTOR,
    IA64_GENEX_UNIMPL_DATA_ADDR,
    IA64_IMPL_PA_BITS,
    IA64_IMPL_VA_MSB,
    IA64_MERCED_IMPL_PA_BITS,
    IA64_INST_ACCESS_BIT_VECTOR,
    IA64_INST_ACCESS_VECTOR,
    IA64_INST_KEY_MISS_VECTOR,
    IA64_ISR_CODE_REG_NAT,
    IA64_ISR_ED,
    IA64_ISR_NA,
    IA64_ISR_NI,
    IA64_ISR_R,
    IA64_ISR_SP,
    IA64_ISR_W,
    IA64_ISR_X,
    IA64_KEY_PERMISSION_VECTOR,
    IA64_NAT_CONSUMPTION_VECTOR,
    IA64_PAGE_NOT_PRESENT_VECTOR,
    IA64_PHYS_UC_BIT,
    IA64_PKR_RD,
    IA64_PKR_VALID,
    IA64_PKR_WD,
    IA64_PSR_AC,
    IA64_PSR_BN,
    IA64_PSR_DB,
    IA64_PSR_CPL3,
    IA64_PSR_DT,
    IA64_PSR_ED,
    IA64_PSR_IC,
    IA64_PSR_IT,
    IA64_PSR_PK,
    IA64_TLB_MAX,
    IA64_TR_COUNT,
    IA64_UNALIGNED_VECTOR,
    KERNEL_TR_ITIR,
    KEY_TEST_KEY,
    LONG_VHPT_RID1_TAG,
    LONG_VHPT_RID2_TAG,
    LONG_VHPT_RID2_TAG_BYTE_SWAPPED,
    LOW_VECTOR_ITIR,
    LOW_VECTOR_TR_PTE,
    PTE_ED,
    UINT64_MAX,
    add,
    addl,
    adds,
    alloc,
    alloc_m,
    br_call,
    br_call_indirect,
    br_cloop,
    br_cond,
    br_indirect,
    br_ret,
    break_m,
    bsw1,
    bundle_words,
    cmp4_eq_imm,
    cmpxchg4,
    cmpxchg4_acq,
    cmp_eq_imm,
    cmpxchg_acq,
    dtr_setup_bundles,
    fc_i,
    fetchadd4_acq,
    getf_sig,
    itc_d,
    itc_i,
    itr_d,
    itr_i,
    ld1,
    ld2,
    ld2_bias,
    ld2_s,
    ld8,
    ld8_a,
    ld8_c_clr,
    ld8_fill_postinc,
    ld8_s,
    ldf8_s,
    lfetch,
    lfetch_fault,
    load_mem,
    mov_br_gr,
    mov_dbr_indexed_write,
    mov_gr_psr_full,
    mov_lc_gr,
    mov_m_ar_gr,
    mov_m_cr_gr,
    mov_m_gr_ar,
    mov_m_gr_cr,
    mov_m_gr_psrl,
    mov_m_imm_ar,
    mov_m_psr_gr,
    mov_pkr_indexed,
    mov_pkr_indexed_read,
    mov_rr_read,
    mov_rr_write,
    movl_mlx,
    nop_i,
    nop_m,
    or_reg,
    probe_r_fault,
    probe_r_fault_ignored,
    probe_r_imm,
    probe_r_reg,
    probe_rw_fault,
    probe_w_fault,
    probe_w_imm,
    probe_w_reg,
    ptc_e,
    ptc_g,
    ptc_l,
    ptr_d,
    ptr_d_alt,
    ptr_i,
    ptr_i_alt,
    raw_bundle,
    re,
    register_nat_consumption_test,
    require_exception,
    require_registers,
    require_uncollected_reserved_field,
    rfi_b,
    rfi_to_gr,
    rsm,
    run_program,
    run_program_jit,
    srlz_d,
    srlz_i,
    ssm,
    st1_postinc,
    st2,
    st4,
    st8,
    sub_reg,
    sync_i,
    tak,
    thash,
    tpa,
    ttag,
    xchg,
    IA64_DCR_DX,
    IA64_EXCP_KEY_PERMISSION,
    IA64_EXCP_DATA_ACCESS_BIT,
)

KERNEL_REGION5_RR = (5 << 8) | LOW_VECTOR_ITIR | 1
PERCPU_ADDR = 0xfffffffffffc0000
PERCPU_ITIR = 18 << 2
REGION7_GRANULE_RR = (7 << 8) | (24 << 2)
PERCPU_NEW_DATA = 0x2222222222222222
PERCPU_NEW_DATA_LOW, _ = bundle_words(0x00, PERCPU_NEW_DATA, 0, 0)
PTE_ACCESSED = 1 << 5
PTE_DIRTY = 1 << 6
REGION7_SCRATCH_VA = 0xe000000082fd00b0
REGION7_SCRATCH_PA = 0x4100b0
KEY_TEST_VA = 0x9000
KEY_TEST_RID = 0x123
KEY_TEST_RR = (KEY_TEST_RID << 8) | LOW_VECTOR_ITIR
KEY_TEST_ITIR = (KEY_TEST_KEY << 8) | LOW_VECTOR_ITIR
KEY_TEST_PSR = (1 << 13) | (1 << 17) | IA64_PSR_PK
KEY_TEST_PKR = IA64_PKR_VALID | (KEY_TEST_KEY << 8)

test_fetchadd4_alt_dtlb_sets_read_write_isr = require_registers(
    "fetchadd4_alt_dtlb_sets_read_write_isr", [
        (0x10, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 44))),
        (0x20, *movl_mlx(3, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x00, fetchadd4_acq(7, 3, 1), nop_i(),
         nop_i()),
        (0x1000, 0x00, mov_m_cr_gr(14, 20), nop_i(),
         nop_i()),
        (0x1010, 0x00, mov_m_cr_gr(15, 17), nop_i(),
         nop_i()),
        (0x1020, 0x10, nop_m(), nop_i(),
         br_cond(0x1020, 0x1020)),
    ], {
        "ip": 0x1020,
        "exception": IA64_EXCP_NONE,
        "r14": HIGH_TR_BASE + 0x20000,
        "r15": IA64_ISR_R | IA64_ISR_W,
    }, entry=0x10)

test_speculative_recovery_dcr_dm_defers_tlb_miss = require_registers(
    "speculative_recovery_dcr_dm_defers_tlb_miss", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 36))),
        (0x30, *movl_mlx(20, IA64_DCR_DM)),
        (0x40, *movl_mlx(2, 0xa000000100020000)),
        (0x50, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(20, 0), nop_i(),
         nop_i()),
        (0x80, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x90, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0xa0, 0x00, srlz_d(), adds(31, 0x430, 0),
         nop_i()),
        *rfi_to_gr(0xb0, 19, 31),
        (0x4000430, 0x00, ld8_s(31, 2), nop_i(),
         nop_i()),
        (0x4000440, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000450, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000460, 0x10, nop_m(), nop_i(),
         br_cond(0x4000460, 0x460)),
    ], {
        "ip": 0x460,
        "exception": IA64_EXCP_NONE,
        "r31_nat": 1,
    }, entry=0x10)

# PSR.it alone is not enough: without ITLB.ed on the code page, DCR.dm does
# not defer the miss (SDM Vol. 2 Table 5-4).
test_speculative_dcr_dm_needs_itlb_ed = require_registers(
    "speculative_dcr_dm_needs_itlb_ed", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_ED)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 36))),
        (0x30, *movl_mlx(20, IA64_DCR_DM)),
        (0x40, *movl_mlx(2, 0xa000000100020000)),
        (0x50, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(20, 0), nop_i(),
         nop_i()),
        (0x80, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x90, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0xa0, 0x00, srlz_d(), adds(31, 0x430, 0),
         nop_i()),
        *rfi_to_gr(0xb0, 19, 31),
        (0x4000430, 0x00, ld8_s(31, 2), nop_i(),
         nop_i()),
        (0x4000000 + IA64_ALT_DTLB_VECTOR, 0x00,
         mov_m_cr_gr(30, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_ALT_DTLB_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r30": IA64_ISR_R | IA64_ISR_SP,
    }, entry=0x10)

# A control-speculative load whose address is misaligned must defer the
# Unaligned Data Reference condition when PSR.it and the code page's ITLB.ed
# are both set (SDM Vol.2 rev 1.1, Table 5-4: "Unaligned Data Reference ...
# deferred if !PSR.ic || (PSR.it && ITLB.ed)").  Note this needs no DCR bit,
# unlike every other deferrable data condition.  Windows IA-64 relies on it:
# it runs with PSR.ac set and maps kernel code with ED, so ld.s off a wild
# (and therefore possibly misaligned) pointer must NaT rather than fault.
# Data translation is left off so the misalignment is the only condition.
test_speculative_unaligned_itlb_ed_defers = require_registers(
    "speculative_unaligned_itlb_ed_defers", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 36) | IA64_PSR_AC)),
        (0x30, 0x00, adds(2, 0x431, 0), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0x80, 0x00, srlz_d(), adds(31, 0x430, 0),
         nop_i()),
        *rfi_to_gr(0x90, 19, 31),
        (0x4000430, 0x00, ld8_s(31, 2), nop_i(),
         nop_i()),
        (0x4000440, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000450, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000460, 0x10, nop_m(), nop_i(),
         br_cond(0x4000460, 0x460)),
    ], {
        "ip": 0x460,
        "exception": IA64_EXCP_NONE,
        "r31_nat": 1,
    }, entry=0x10)

test_speculative_recovery_dcr_da_defers_access_bit = require_registers(
    "speculative_recovery_dcr_da_defers_access_bit", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, *movl_mlx(23, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x30, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 36))),
        (0x40, *movl_mlx(20, IA64_DCR_DA)),
        (0x50, *movl_mlx(2, 0x2000)),
        (0x60, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x70, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(20, 0), adds(6, 6, 0),
         nop_i()),
        (0x90, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0xa0, 0x00, itr_d(6, 23), nop_i(),
         nop_i()),
        (0xb0, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0xc0, 0x00, srlz_d(), adds(31, 0x430, 0),
         nop_i()),
        *rfi_to_gr(0xd0, 19, 31),
        (0x4000430, 0x00, ld8_s(31, 2), nop_i(),
         nop_i()),
        (0x4000440, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000450, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000460, 0x10, nop_m(), nop_i(),
         br_cond(0x4000460, 0x460)),
    ], {
        "ip": 0x460,
        "exception": IA64_EXCP_NONE,
        "r31_nat": 1,
    }, entry=0x10)

# Only Register NaT Consumption and Unimplemented Data Address preclude Data
# Debug (SDM Vol. 2 Table 5-3): with DCR.da deferring the Access Bit
# condition of ld.s, the DBR match still faults, as DCR.dd is 0.
test_speculative_deferred_access_bit_yields_to_data_debug = require_registers(
    "speculative_deferred_access_bit_yields_to_data_debug", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, *movl_mlx(23, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x30, *movl_mlx(
            19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IT | IA64_PSR_DB)),
        (0x40, *movl_mlx(20, IA64_DCR_DA)),
        (0x50, *movl_mlx(2, 0x2000)),
        (0x60, *movl_mlx(4, 0)),
        (0x70, *movl_mlx(5, 0x2000)),
        (0x80, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x90, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0xa0, *movl_mlx(5, 0x81ffffffffffffff)),
        (0xb0, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0xc0, 0x00, adds(7, 16 << 2, 0), adds(5, 5, 0), nop_i()),
        (0xd0, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20), nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(20, 0), adds(6, 6, 0), nop_i()),
        (0xf0, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0x100, 0x00, itr_d(6, 23), nop_i(), nop_i()),
        (0x110, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x120, 0x00, srlz_d(), adds(31, 0x430, 0), nop_i()),
        *rfi_to_gr(0x130, 19, 31),
        (0x4000430, 0x00, ld8_s(31, 2), nop_i(), nop_i()),
        (0x4000000 + IA64_DEBUG_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (0x4000000 + IA64_DEBUG_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 20), nop_i(), nop_i()),
        (0x4000000 + IA64_DEBUG_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_DEBUG_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_DEBUG_VECTOR + 0x30, IA64_DEBUG_VECTOR + 0x30)),
    ], {
        "ip": IA64_DEBUG_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r8": 0x430,
        "r9": 0x2000,
        "r10": IA64_ISR_R | IA64_ISR_SP | IA64_ISR_ED,
    }, entry=0x10)

# With PSR.it and ITLB.ed set, DCR.dd defers the Data Debug fault too.
test_speculative_dcr_dd_defers_data_debug = require_registers(
    "speculative_dcr_dd_defers_data_debug", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, *movl_mlx(23, LOW_VECTOR_TR_PTE)),
        (0x30, *movl_mlx(
            19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IT | IA64_PSR_DB)),
        (0x40, *movl_mlx(20, IA64_DCR_DD)),
        (0x50, *movl_mlx(2, 0x2000)),
        (0x60, *movl_mlx(4, 0)),
        (0x70, *movl_mlx(5, 0x2000)),
        (0x80, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x90, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0xa0, *movl_mlx(5, 0x81ffffffffffffff)),
        (0xb0, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0xc0, 0x00, adds(7, 16 << 2, 0), adds(5, 5, 0), nop_i()),
        (0xd0, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20), nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(20, 0), adds(6, 6, 0), nop_i()),
        (0xf0, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0x100, 0x00, itr_d(6, 23), nop_i(), nop_i()),
        (0x110, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x120, 0x00, srlz_d(), adds(31, 0x430, 0), nop_i()),
        *rfi_to_gr(0x130, 19, 31),
        (0x4000430, 0x00, ld8_s(31, 2), nop_i(), nop_i()),
        (0x4000440, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000450, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000460, 0x10, nop_m(), nop_i(),
         br_cond(0x4000460, 0x460)),
    ], {
        "ip": 0x460,
        "exception": IA64_EXCP_NONE,
        "r31_nat": 1,
    }, entry=0x10)

test_speculative_recovery_dcr_dk_defers_key_miss = require_registers(
    "speculative_recovery_dcr_dk_defers_key_miss", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, *movl_mlx(23, LOW_VECTOR_TR_PTE)),
        (0x30, *movl_mlx(19, (1 << 13) | (1 << 17) |
                         (1 << 36) | IA64_PSR_PK)),
        (0x40, *movl_mlx(20, IA64_DCR_DK)),
        (0x50, *movl_mlx(2, 0x2000)),
        (0x60, *movl_mlx(4, IA64_PKR_VALID)),
        (0x70, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x80, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x90, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(20, 0), adds(3, 0, 0),
         nop_i()),
        (0xb0, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(7, KEY_TEST_ITIR)),
        (0xd0, 0x00, mov_m_gr_cr(7, 21), adds(6, 6, 0),
         nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xf0, 0x00, itr_d(6, 23), nop_i(),
         nop_i()),
        (0x100, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0x110, 0x00, srlz_d(), adds(31, 0x430, 0),
         nop_i()),
        *rfi_to_gr(0x120, 19, 31),
        (0x4000430, 0x00, ld8_s(31, 2), nop_i(),
         nop_i()),
        (0x4000440, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000450, 0x00, nop_m(), nop_i(), nop_i()),
        (0x4000460, 0x10, nop_m(), nop_i(),
         br_cond(0x4000460, 0x460)),
    ], {
        "ip": 0x460,
        "exception": IA64_EXCP_NONE,
        "r31_nat": 1,
    }, entry=0x10)

test_cmpxchg4_region7_store = require_registers("cmpxchg4_region7_store", [
    *dtr_setup_bundles(0x10, REGION7_SCRATCH_VA, REGION7_SCRATCH_PA),
    (0x70, *movl_mlx(3, REGION7_SCRATCH_VA)),
    (0x80, *movl_mlx(4, 0xffffffff)),
    (0x90, *movl_mlx(6, 0xffffff7f)),
    (0xa0, 0x00, ssm(1 << 17), nop_i(),
     nop_i()),
    (0xb0, 0x00, st4(3, 4), nop_i(),
     nop_i()),
    (0xc0, 0x00, mov_m_gr_ar(4, 32), nop_i(),
     nop_i()),
    (0xd0, 0x00, cmpxchg4(5, 3, 6), nop_i(),
     nop_i()),
    (0xe0, 0x00, load_mem(0x02, 7, 3), nop_i(),
     nop_i()),
    (0xf0, 0x10, nop_m(), nop_i(),
     br_cond(0xf0, 0xf0)),
], {
    "ip": 0xf0,
    "exception": IA64_EXCP_NONE,
    "r5": 0xffffffff,
    "r7": 0xffffff7f,
}, entry=0x10)

# SDM Vol 2, section 4.4.8: instruction fetches, non-speculative loads,
# stores and semaphores to a page marked NaTPage raise a NaT Page
# Consumption fault; only control-speculative loads defer it.
def natpage_access_test(name, access_bundle, expected_isr):
    return require_registers(name, [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_NATPAGE),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(3, HIGH_TR_BASE + 0x200)),
        (0xb0, *movl_mlx(4, 0x1122334455667788)),
        (0xc0, 0x00, access_bundle, nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(16, 19), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x30,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "r14": HIGH_TR_BASE + 0x200,
        "r15": expected_isr,
        "r16": 0xc0,
    }, entry=0x10)

test_natpage_load_raises_nat_consumption = natpage_access_test(
    "natpage_load_raises_nat_consumption", ld8(8, 3),
    IA64_ISR_R | 0x20)

test_natpage_store_raises_nat_consumption = natpage_access_test(
    "natpage_store_raises_nat_consumption", st8(3, 4),
    IA64_ISR_W | 0x20)

test_natpage_xchg_raises_nat_consumption = natpage_access_test(
    "natpage_xchg_raises_nat_consumption", xchg(3, 8, 3, 4),
    IA64_ISR_R | IA64_ISR_W | 0x20)

# Unaligned Data Reference is the lowest-priority data fault: the access
# translates before the read or write reports misalignment, so a misaligned
# store to a NaTPage translation reports NaT Page Consumption even with
# PSR.ac forcing the alignment check.
test_natpage_unaligned_store_outranks_unaligned = require_registers(
    "natpage_unaligned_store_outranks_unaligned", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_NATPAGE),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_AC)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(3, HIGH_TR_BASE + 0x201)),
        (0xb0, *movl_mlx(4, 0x1122334455667788)),
        (0xc0, 0x00, st8(3, 4), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(16, 19), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x30,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "r14": HIGH_TR_BASE + 0x201,
        "r15": IA64_ISR_W | 0x20,
        "r16": 0xc0,
    }, entry=0x10)

# The control case: with a well-formed translation the same misaligned
# store still reports Unaligned Data Reference.
test_unaligned_store_reports_unaligned_when_mapped = require_registers(
    "unaligned_store_reports_unaligned_when_mapped", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_AC)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(3, HIGH_TR_BASE + 0x201)),
        (0xb0, *movl_mlx(4, 0x1122334455667788)),
        (0xc0, 0x00, st8(3, 4), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (IA64_UNALIGNED_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_UNALIGNED_VECTOR + 0x20,
                 IA64_UNALIGNED_VECTOR + 0x20)),
    ], {
        "ip": IA64_UNALIGNED_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_UNALIGNED,
        "r14": HIGH_TR_BASE + 0x201,
        "r15": IA64_ISR_W,
    }, entry=0x10)

# PSR.ac = 1 faults every unaligned Itanium reference, whatever the memory
# attribute is; only IA-32 port references are exempt (SDM Vol. 2 4.5, 10.7.1).
test_merced_unaligned_uc_store_faults_with_ac = require_registers(
    "merced_unaligned_uc_store_faults_with_ac", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_UC),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_AC)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(3, HIGH_TR_BASE + 0x201)),
        (0xb0, *movl_mlx(4, 0x1122334455667788)),
        (0xc0, 0x00, st8(3, 4), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (IA64_UNALIGNED_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_UNALIGNED_VECTOR + 0x10,
                 IA64_UNALIGNED_VECTOR + 0x10)),
    ], {
        "ip": IA64_UNALIGNED_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_UNALIGNED,
        "r14": HIGH_TR_BASE + 0x201,
    }, entry=0x10, cpu="merced")

# A control-speculative load defers instead of faulting, and the deferred
# exception indicator is written to the target register.
test_natpage_speculative_load_defers = require_registers(
    "natpage_speculative_load_defers", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_NATPAGE),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(3, HIGH_TR_BASE + 0x200)),
        (0xb0, 0x00, ld8_s(31, 3), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r31_nat": 1,
    }, entry=0x10)

# The same rule applies when the NaTPage translation arrives through a
# short-format VHPT walk rather than a pinned translation register.
test_natpage_short_vhpt_load_raises_nat_consumption = require_registers(
    "natpage_short_vhpt_load_raises_nat_consumption", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000661 | (7 << 2))),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0), nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0), nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(), nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm(IA64_PSR_IC | IA64_PSR_DT), nop_i(), nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x110, 0x00, ld8(8, 2), nop_i(), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(16, 19), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x30,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "r14": 0xa000000000000430,
        "r15": IA64_ISR_R | 0x20,
        "r16": 0x110,
    }, entry=0x10)

# An instruction fetch from a NaTPage reports the same vector with ISR.x
# set and no read/write bits.
test_natpage_instruction_fetch_raises_nat_consumption = require_registers(
    "natpage_instruction_fetch_raises_nat_consumption", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, 0x00, adds(7, 16 << 2, 0), adds(5, 5, 0), nop_i()),
        (0x30, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20), nop_i()),
        (0x40, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0x50, *movl_mlx(19, (LOW_VECTOR_TR_PTE + 0x10000) | (7 << 2))),
        (0x60, *movl_mlx(6, 0x10000)),
        (0x70, 0x00, mov_m_gr_cr(6, 20), adds(8, 6, 0), nop_i()),
        (0x80, 0x00, itr_i(8, 19), nop_i(), nop_i()),
        (0x90, *movl_mlx(20, IA64_PSR_IC | IA64_PSR_IT)),
        (0xa0, 0x00, srlz_i(), adds(31, 0x430, 0), nop_i()),
        *rfi_to_gr(0xb0, 20, 31),
        (0x4000430, *movl_mlx(9, 0x10000)),
        (0x4000440, 0x00, nop_m(), nop_i(), mov_br_gr(1, 9)),
        (0x4000450, 0x10, nop_m(), nop_i(), br_indirect(1)),
        (0x4000000 + IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (0x4000000 + IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x20,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "r14": 0x10000,
        "r15": IA64_ISR_X | 0x20,
    }, entry=0x10)

test_cmpxchg4_acq_region7_store = require_registers("cmpxchg4_acq_region7_store", [
    *dtr_setup_bundles(0x10, REGION7_SCRATCH_VA, REGION7_SCRATCH_PA),
    (0x70, *movl_mlx(3, REGION7_SCRATCH_VA)),
    (0x80, *movl_mlx(4, 0xffffffff)),
    (0x90, *movl_mlx(6, 0xffffff7f)),
    (0xa0, 0x00, ssm(1 << 17), nop_i(),
     nop_i()),
    (0xb0, 0x00, st4(3, 4), nop_i(),
     nop_i()),
    (0xc0, 0x00, mov_m_gr_ar(4, 32), nop_i(),
     nop_i()),
    (0xd0, 0x00, cmpxchg4_acq(5, 3, 6), nop_i(),
     nop_i()),
    (0xe0, 0x00, load_mem(0x02, 7, 3), nop_i(),
     nop_i()),
    (0xf0, 0x10, nop_m(), nop_i(),
     br_cond(0xf0, 0xf0)),
], {
    "ip": 0xf0,
    "exception": IA64_EXCP_NONE,
    "r5": 0xffffffff,
    "r7": 0xffffff7f,
}, entry=0x10)

test_probe_r_fault_ignored_fields_decode = require_registers(
    "probe_r_fault_ignored_fields_decode", [
        (0x10, *movl_mlx(24, HIGH_TR_BASE + 0x80000)),
        (0x20, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x08, probe_r_fault_ignored(24, 3, ignored5=0x0c,
                                            ignored7=0x45, bit36=1),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": HIGH_TR_BASE + 0x80000,
        "r31": IA64_ISR_NA | IA64_ISR_R | 5,
    }, entry=0x10)

test_probe_w_imm_decode = require_registers(
    "probe_w_imm_decode", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | (3 << 7))),
        (0x20, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, addl(3, 0x200, 0), nop_i(),
         nop_i()),
        (0x70, 0x08, probe_w_imm(7, 3, 1), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {"ip": 0x80, "r7": 1}, entry=0x10)

test_probe_result_clears_destination_nat = require_registers(
    "probe_result_clears_destination_nat", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | (3 << 7))),
        (0x20, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(9, 1 << 32)),
        (0x70, 0x00, mov_m_gr_ar(9, 36), addl(3, 0x100, 0),
         nop_i()),
        (0x80, 0x00, ld8_fill_postinc(17, 3, 0), nop_i(),
         nop_i()),
        (0x90, 0x08, probe_w_imm(17, 3, 0), nop_i(),
         nop_i()),
        (0xa0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xb0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r17": 1,
        "r17_nat": 0,
    }, entry=0x10)

test_probe_stacked_result_survives_call_return = require_registers(
    "probe_stacked_result_survives_call_return", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | (3 << 7))),
        (0x20, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(8, 2, 2, 0, 0),
         addl(3, 0x100, 0)),
        (0x70, 0x08, probe_w_imm(33, 3, 0), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x100)),
        (0x90, 0x00, nop_m(), adds(8, 0, 33),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x100, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 1,
        "r33": 1,
        "cfm_sof": 2,
        "cfm_sol": 2,
    }, entry=0x10)


def probe_register_level_nat_consumption_test(name, probe, isr_access):
    return require_registers(name, [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0),
         nop_i()),
        (0x20, 0x08, ld8_fill_postinc(2, 6, 0), addl(3, 0x100, 0),
         nop_i()),
        (0x30, 0x00, ssm(1 << 13), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x08, probe(7, 3, 2), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x20,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x20)),
        (0x200, 0x00, 0, 0, 0),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r14": 0,
        "r15": IA64_ISR_CODE_REG_NAT | IA64_ISR_NA | isr_access | 2,
    }, entry=0x10)


test_probe_r_register_level_nat_consumption = \
    probe_register_level_nat_consumption_test(
        "probe_r_register_level_nat_consumption", probe_r_reg, IA64_ISR_R)
test_probe_w_register_level_nat_consumption = \
    probe_register_level_nat_consumption_test(
        "probe_w_register_level_nat_consumption", probe_w_reg, IA64_ISR_W)

test_probe_w_dt_disabled_miss_raises_alt_dtlb = require_registers(
    "probe_w_dt_disabled_miss_raises_alt_dtlb", [
        (0x10, *movl_mlx(3, HIGH_TR_BASE + 0x80000)),
        (0x20, *movl_mlx(19, 1 << 13)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x08, probe_w_imm(7, 3, 1), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": HIGH_TR_BASE + 0x80000,
        "r31": IA64_ISR_NA | IA64_ISR_W | 2,
    }, entry=0x10)

# A data-translation miss taken with PSR.ic clear reports the Data Nested
# TLB vector in place of the Alternate Data TLB vector, exactly as an
# ordinary data reference does.
test_probe_w_dt_disabled_ic_clear_miss_raises_data_nested_tlb = \
    require_registers(
        "probe_w_dt_disabled_ic_clear_miss_raises_data_nested_tlb", [
            (0x10, *movl_mlx(3, HIGH_TR_BASE + 0x80000)),
            (0x20, *movl_mlx(19, 1 << 13)),
            (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
             nop_i()),
            (0x40, 0x00, srlz_d(), nop_i(),
             nop_i()),
            (0x50, 0x00, rsm(1 << 13), nop_i(),
             nop_i()),
            (0x60, 0x00, srlz_d(), nop_i(),
             nop_i()),
            (0x70, 0x08, probe_w_imm(7, 3, 1), nop_i(),
             nop_i()),
            (IA64_DATA_NESTED_TLB_VECTOR, 0x10, nop_m(), adds(31, 0x71, 0),
             br_cond(IA64_DATA_NESTED_TLB_VECTOR,
                     IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
            (IA64_DATA_NESTED_TLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
             br_cond(IA64_DATA_NESTED_TLB_VECTOR + 0x10,
                     IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
        ], {
            "ip": IA64_DATA_NESTED_TLB_VECTOR + 0x10,
            "exception": IA64_EXCP_NONE,
            "r31": 0x71,
        }, entry=0x10)

# With PSR.dt=1 the non-faulting probe still takes TLB-miss faults through
# tlb_grant_permission(); with the walker disabled for the region the miss
# reports through the Alternate Data TLB vector.
test_probe_w_dt_enabled_miss_raises_alt_dtlb = require_registers(
    "probe_w_dt_enabled_miss_raises_alt_dtlb", [
        (0x10, *movl_mlx(3, HIGH_TR_BASE + 0x80000)),
        (0x20, *movl_mlx(19, IA64_PSR_IC | (1 << 17))),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x08, probe_w_imm(7, 3, 1), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": HIGH_TR_BASE + 0x80000,
        "r31": IA64_ISR_NA | IA64_ISR_W | 2,
    }, entry=0x10)

# Maintenance conditions do not gate the granted access: a clean page still
# grants a write probe instead of reporting a Data Dirty Bit fault.
test_probe_w_clean_page_dirty_bit_not_checked = require_registers(
    "probe_w_clean_page_dirty_bit_not_checked", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_DIRTY)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, IA64_PSR_IC | (1 << 17))),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, 0x00, probe_w_imm(8, 2, 0), nop_i(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r8": 1,
    }, entry=0x10)

# Permission failures report through GR r1 without a fault: a privilege
# level 3 probe of a privilege level 0 page returns 0.
test_probe_r_insufficient_privilege_returns_zero = require_registers(
    "probe_r_insufficient_privilege_returns_zero", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, IA64_PSR_IC | (1 << 17))),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, 0x00, probe_r_imm(8, 2, 3), nop_i(),
         nop_i()),
        (0xb0, 0x00, probe_r_imm(9, 2, 0), nop_i(),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": 1,
    }, entry=0x10)

# Page access rights from the architecture manual, Volume 2, Table 4-4.
# Rows are indexed by AR, then PL; each tuple lists CPL 0 through 3.
PAGE_ACCESS_RIGHTS = (
    (("R", "", "", ""), ("R", "R", "", ""),
     ("R", "R", "R", ""), ("R", "R", "R", "R")),
    (("RX", "", "", ""), ("RX", "RX", "", ""),
     ("RX", "RX", "RX", ""), ("RX", "RX", "RX", "RX")),
    (("RW", "", "", ""), ("RW", "RW", "", ""),
     ("RW", "RW", "RW", ""), ("RW", "RW", "RW", "RW")),
    (("RWX", "", "", ""), ("RWX", "RWX", "", ""),
     ("RWX", "RWX", "RWX", ""), ("RWX", "RWX", "RWX", "RWX")),
    (("RW", "", "", ""), ("RW", "R", "", ""),
     ("RW", "RW", "R", ""), ("RW", "RW", "RW", "R")),
    (("RWX", "", "", ""), ("RWX", "RX", "", ""),
     ("RWX", "RX", "RX", ""), ("RWX", "RX", "RX", "RX")),
    (("RW", "", "", ""), ("RW", "RWX", "", ""),
     ("RW", "RW", "RWX", ""), ("RW", "RW", "RW", "RWX")),
    (("RX", "X", "X", "X"), ("RX", "X", "X", "X"),
     ("RX", "X", "X", "X"), ("RX", "X", "X", "X")),
)


def test_page_access_rights_data(qemu):
    for ar, rows in enumerate(PAGE_ACCESS_RIGHTS):
        for pl, rights in enumerate(rows):
            bundles = [
                *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                                   pte_flags=0x61 | (pl << 7) | (ar << 9)),
                (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
                (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
                (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
                (0xa0, *movl_mlx(2, HIGH_TR_BASE)),
            ]
            expected = {"ip": 0x130, "exception": IA64_EXCP_NONE}
            for cpl, access in enumerate(rights):
                address = 0xb0 + cpl * 0x20
                bundles.extend([
                    (address, 0x00, probe_r_imm(8 + cpl * 2, 2, cpl),
                     nop_i(), nop_i()),
                    (address + 0x10, 0x00,
                     probe_w_imm(9 + cpl * 2, 2, cpl), nop_i(), nop_i()),
                ])
                expected[f"r{8 + cpl * 2}"] = int("R" in access)
                expected[f"r{9 + cpl * 2}"] = int("W" in access)
            bundles.append((0x130, 0x10, nop_m(), nop_i(),
                            br_cond(0x130, 0x130)))
            run_program(qemu, bundles, expected=expected,
                        terminal_ip=0x130,
                        name=f"page_access_data_ar{ar}_pl{pl}")


def test_page_access_rights_instruction(qemu):
    for ar, rows in enumerate(PAGE_ACCESS_RIGHTS):
        for pl, rights in enumerate(rows):
            for cpl, access in enumerate(rights):
                terminal = (0x10440 if "X" in access else
                            IA64_INST_ACCESS_VECTOR + 0x10)
                run_program(qemu, [
                    # Keep the fault handler executable at CPL 0.
                    (0x10, *movl_mlx(18, 0x661)),
                    (0x20, 0x00, adds(7, 16 << 2, 0),
                     adds(5, 5, 0), nop_i()),
                    (0x30, 0x00, mov_m_gr_cr(0, 20), nop_i(), nop_i()),
                    (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
                    (0x50, 0x00, itr_i(5, 18), nop_i(), nop_i()),
                    (0x60, 0x00, srlz_i(), nop_i(), nop_i()),
                    (0x70, *movl_mlx(
                        18, 0x4000061 | (pl << 7) | (ar << 9))),
                    (0x80, *movl_mlx(
                        19, IA64_PSR_IC | IA64_PSR_IT | (cpl << 32))),
                    (0x90, 0x00, adds(7, LOW_VECTOR_ITIR, 0),
                     nop_i(), nop_i()),
                    (0xa0, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
                    (0xb0, *movl_mlx(31, 0x10430)),
                    (0xc0, 0x00, mov_m_gr_cr(31, 20), nop_i(), nop_i()),
                    (0xd0, 0x00, itc_i(18), nop_i(), nop_i()),
                    (0xe0, 0x00, srlz_i(), nop_i(), nop_i()),
                    *rfi_to_gr(0xf0, 19, 31),
                    (0x4000430, 0x10, nop_m(), adds(8, 1, 0),
                     br_cond(0x10430, 0x10440)),
                    (0x4000440, 0x10, nop_m(), nop_i(),
                     br_cond(0x10440, 0x10440)),
                    (IA64_INST_ACCESS_VECTOR, 0x00, nop_m(),
                     adds(9, 1, 0), nop_i()),
                    (IA64_INST_ACCESS_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
                     br_cond(IA64_INST_ACCESS_VECTOR + 0x10,
                             IA64_INST_ACCESS_VECTOR + 0x10)),
                ], terminal_ip=terminal, expected={
                    "ip": terminal,
                    "exception": IA64_EXCP_NONE,
                    "r8": int("X" in access),
                    "r9": int("X" not in access),
                }, name=f"page_access_instruction_ar{ar}_pl{pl}_cpl{cpl}")


# A NaTPage translation is in tlb_grant_permission()'s checked list, so the
# non-faulting probe raises Data NaT Page Consumption instead of granting.
test_probe_r_natpage_dtr_raises_nat_consumption = require_registers(
    "probe_r_natpage_dtr_raises_nat_consumption", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_NATPAGE),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(3, HIGH_TR_BASE + 0x208)),
        (0xb0, 0x00, probe_r_imm(8, 3, 0), nop_i(),
         nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x10,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x10)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "fault_ip": 0xb0,
        "r14": HIGH_TR_BASE + 0x208,
    }, entry=0x10)

# NaT Page Consumption outranks the Key Miss, Key Permission, Access Rights,
# Access Bit and Dirty Bit checks, so a NaTPage that also fails one of those
# still reports NaT Page Consumption.  The ISR carries the Data NaT Page
# Consumption class (code{5:4} = 2) above the non-access instruction code in
# code{3:0}, and reports ed and sp as 0.
def natpage_priority_probe_test(name, pte_flags, probe_insn, expected_isr,
                                psr_extra=0):
    return require_registers(name, [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, pte_flags)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, 0x00, mov_rr_write(16, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x90, 0x00, ssm(IA64_PSR_IC | IA64_PSR_DT | psr_extra), nop_i(),
         nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xb0, 0x00, probe_insn, nop_i(),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x20,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "fault_ip": 0xb0,
        "r14": KEY_TEST_VA,
        "r15": expected_isr,
    }, entry=0x10)


# PSR.pk is on and no PKR matches the page key, which alone would raise Data
# Key Miss.  NaTPage takes priority.
test_probe_natpage_outranks_key_miss = natpage_priority_probe_test(
    "probe_natpage_outranks_key_miss",
    LOW_VECTOR_TR_PTE | (7 << 2),
    probe_w_imm(8, 2, 0),
    IA64_ISR_NA | IA64_ISR_W | 0x22,
    psr_extra=IA64_PSR_PK)

# A probe at privilege level 3 against a privilege level 0 page would return
# 0 on its own.  NaTPage takes priority and faults instead.
test_probe_natpage_outranks_access_rights = natpage_priority_probe_test(
    "probe_natpage_outranks_access_rights",
    LOW_VECTOR_TR_PTE | (7 << 2),
    probe_r_imm(8, 2, 3),
    IA64_ISR_NA | IA64_ISR_R | 0x22)

# An unaccessed page grants the probe on its own; NaTPage still faults.
test_probe_natpage_outranks_access_bit = natpage_priority_probe_test(
    "probe_natpage_outranks_access_bit",
    (LOW_VECTOR_TR_PTE & ~PTE_ACCESSED) | (7 << 2),
    probe_r_imm(8, 2, 0),
    IA64_ISR_NA | IA64_ISR_R | 0x22)

# A clean page grants a write probe on its own; NaTPage still faults.
test_probe_natpage_outranks_dirty_bit = natpage_priority_probe_test(
    "probe_natpage_outranks_dirty_bit",
    (LOW_VECTOR_TR_PTE & ~PTE_DIRTY) | (7 << 2),
    probe_w_imm(8, 2, 0),
    IA64_ISR_NA | IA64_ISR_W | 0x22)

# Data NaT Page Consumption reports ISR.ed as 0 even while the executing
# code runs under an instruction translation whose PTE.ed is set, which
# would otherwise set ISR.ed (see ws2003_cmd646_unaligned_check_load_sets_ed).
test_probe_natpage_reports_isr_ed_zero = require_registers(
    "probe_natpage_reports_isr_ed_zero", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, 0x00, adds(7, 16 << 2, 0), adds(5, 5, 0),
         nop_i()),
        (0x30, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x40, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(2, KEY_TEST_VA)),
        (0x60, *movl_mlx(19, LOW_VECTOR_TR_PTE | (7 << 2))),
        (0x70, 0x00, adds(6, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(6, 21), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(19), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(20,
                         IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_DT)),
        (0xc0, 0x00, srlz_i(), adds(31, 0x430, 0),
         nop_i()),
        *rfi_to_gr(0xd0, 20, 31),
        (0x4000430, 0x00, probe_r_imm(8, 2, 0), nop_i(),
         nop_i()),
        (0x4000000 + IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (0x4000000 + IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x20,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "r14": KEY_TEST_VA,
        "r15": IA64_ISR_NA | IA64_ISR_R | 0x22,
    }, entry=0x10)


# tpa takes the Data TLB faults with the ed bit of its code page (SDM Vol. 2
# Table 8-2); an Unimplemented Data Address fault always reports ISR.ed = 0.
def _tpa_code_ed_case(name, address, vector, expected_isr):
    return require_registers(name, [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | PTE_ED)),
        (0x20, 0x00, adds(7, 16 << 2, 0), adds(5, 5, 0),
         nop_i()),
        (0x30, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x40, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(2, address)),
        (0x60, *movl_mlx(20,
                         IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_DT)),
        (0x70, 0x00, srlz_i(), adds(31, 0x430, 0),
         nop_i()),
        *rfi_to_gr(0x80, 20, 31),
        (0x4000430, 0x00, tpa(8, 2), nop_i(),
         nop_i()),
        (0x4000000 + vector, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (0x4000000 + vector + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (0x4000000 + vector + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(vector + 0x20, vector + 0x20)),
    ], {
        "ip": vector + 0x20,
        "exception": IA64_EXCP_NONE,
        "r14": address,
        "r15": expected_isr,
    }, entry=0x10, cpu="merced")


test_tpa_alt_dtlb_reports_code_page_ed = _tpa_code_ed_case(
    "tpa_alt_dtlb_reports_code_page_ed", KEY_TEST_VA, IA64_ALT_DTLB_VECTOR,
    IA64_ISR_NA | IA64_ISR_ED)
test_tpa_unimplemented_address_reports_ed_zero = _tpa_code_ed_case(
    "tpa_unimplemented_address_reports_ed_zero", 1 << 52,
    IA64_GENERAL_VECTOR, IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_NA)

# Page Not Present outranks NaT Page Consumption, so a non-present NaTPage
# reports the Page Not Present vector.
test_probe_not_present_outranks_natpage = require_registers(
    "probe_not_present_outranks_natpage", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(18,
                         (LOW_VECTOR_TR_PTE | (7 << 2)) & ~1)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, 0x00, ssm(IA64_PSR_IC | IA64_PSR_DT), nop_i(),
         nop_i()),
        (0x80, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x90, 0x00, probe_r_imm(8, 2, 0), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
                 IA64_PAGE_NOT_PRESENT_VECTOR + 0x20)),
    ], {
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_PAGE_NOT_PRESENT,
        "fault_ip": 0x90,
        "r14": KEY_TEST_VA,
        "r15": IA64_ISR_NA | IA64_ISR_R | 2,
    }, entry=0x10)

# The non-access subcode is preserved beside the NaT Page Consumption class
# for each non-access instruction that can reach a NaTPage translation.
test_probe_r_fault_natpage_isr_code = natpage_priority_probe_test(
    "probe_r_fault_natpage_isr_code",
    LOW_VECTOR_TR_PTE | (7 << 2),
    probe_r_fault(2, 0),
    IA64_ISR_NA | IA64_ISR_R | 0x25)

test_probe_rw_fault_natpage_isr_code = natpage_priority_probe_test(
    "probe_rw_fault_natpage_isr_code",
    LOW_VECTOR_TR_PTE | (7 << 2),
    probe_rw_fault(2, 0),
    IA64_ISR_NA | IA64_ISR_R | IA64_ISR_W | 0x25)

test_lfetch_fault_natpage_isr_code = natpage_priority_probe_test(
    "lfetch_fault_natpage_isr_code",
    LOW_VECTOR_TR_PTE | (7 << 2),
    lfetch_fault(2),
    IA64_ISR_NA | IA64_ISR_R | 0x24)


# ISR.code{3:0} names the non-access instruction on an Unimplemented Data
# Address fault too (SDM Vol. 2 Table 5-1).  Bit 52 is above Merced's VA.
def _nonaccess_unimplemented_address_test(name, insn, expected_isr):
    return require_registers(name, [
        (0x10, *movl_mlx(2, 1 << 52)),
        (0x20, 0x00, ssm(IA64_PSR_IC | IA64_PSR_DT), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x00, insn, nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(15, 17),
         nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20, IA64_GENERAL_VECTOR + 0x20)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r14": 1 << 52,
        "r15": expected_isr,
    }, entry=0x10, cpu="merced")

test_probe_r_fault_unimplemented_address_isr_code = (
    _nonaccess_unimplemented_address_test(
        "probe_r_fault_unimplemented_address_isr_code", probe_r_fault(2, 0),
        IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_NA | IA64_ISR_R | 5))

test_lfetch_fault_unimplemented_address_isr_code = (
    _nonaccess_unimplemented_address_test(
        "lfetch_fault_unimplemented_address_isr_code", lfetch_fault(2),
        IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_NA | IA64_ISR_R | 4))

# The faulting probe forms list Data NaT Page Consumption as well.
test_probe_r_fault_natpage_raises_nat_consumption = require_registers(
    "probe_r_fault_natpage_raises_nat_consumption", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_NATPAGE),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(3, HIGH_TR_BASE + 0x208)),
        (0xb0, 0x00, probe_r_fault_ignored(3, 0), nop_i(),
         nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x10,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x10)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "fault_ip": 0xb0,
        "r14": HIGH_TR_BASE + 0x208,
    }, entry=0x10)

# The same NaTPage rule applies when the translation arrives through a
# short-format VHPT walk rather than an already-cached entry.
test_probe_w_natpage_short_vhpt_walk_raises_nat_consumption = \
    require_registers(
        "probe_w_natpage_short_vhpt_walk_raises_nat_consumption", [
            (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
            (0x20, *movl_mlx(17, 0xa000000000000000)),
            (0x30, *movl_mlx(18, 0x539)),
            (0x40, *movl_mlx(19, 0xbffc000000000000)),
            (0x50, *movl_mlx(20, 0x0010000004009661)),
            (0x60, *movl_mlx(21, 0x0010000004000661 | (7 << 2))),
            (0x70, *movl_mlx(22, 0x4008000)),
            (0x80, 0x00, st8(22, 21), nop_i(),
             nop_i()),
            (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
             nop_i()),
            (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
             nop_i()),
            (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
             nop_i()),
            (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
             nop_i()),
            (0xd0, 0x00, itr_d(5, 20), nop_i(),
             nop_i()),
            (0xe0, *movl_mlx(2, 0xa000000000000430)),
            (0xf0, 0x00, ssm(IA64_PSR_IC | IA64_PSR_DT), nop_i(),
             nop_i()),
            (0x100, 0x00, srlz_d(), nop_i(),
             nop_i()),
            (0x110, 0x00, probe_w_imm(8, 2, 0), nop_i(),
             nop_i()),
            (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
             mov_m_cr_gr(14, 20), nop_i(), nop_i()),
            (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x10,
                     IA64_NAT_CONSUMPTION_VECTOR + 0x10)),
        ], {
            "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x10,
            "exception": IA64_EXCP_NONE,
            "fault_code": IA64_EXCP_NAT_CONSUMPTION,
            "fault_ip": 0x110,
            "r14": 0xa000000000000430,
        }, entry=0x10)

# The dt=0 probe queries the DTLB with a virtual address, so NaTPage
# translations raise Data NaT Page Consumption there as well.
test_probe_r_dt_disabled_natpage_raises_nat_consumption = require_registers(
    "probe_r_dt_disabled_natpage_raises_nat_consumption", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE | (7 << 2))),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, 0x00, ssm(IA64_PSR_IC), nop_i(),
         nop_i()),
        (0x80, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x90, 0x00, probe_r_imm(8, 2, 0), nop_i(),
         nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x10,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x10)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "fault_ip": 0x90,
        "r14": 0x9000,
    }, entry=0x10)

# Maintenance conditions do not gate the dt=0 probe either: an unaccessed
# page still grants a read and a clean page still grants a write.
test_probe_dt_disabled_maintenance_bits_grant = require_registers(
    "probe_dt_disabled_maintenance_bits_grant", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(3, 0xd000)),
        (0x80, *movl_mlx(19, LOW_VECTOR_TR_PTE & ~PTE_DIRTY)),
        (0x90, 0x00, mov_m_gr_cr(3, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(19), nop_i(),
         nop_i()),
        (0xb0, 0x00, probe_r_imm(8, 2, 0), nop_i(),
         nop_i()),
        (0xc0, 0x00, probe_w_imm(9, 3, 0), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r8": 1,
        "r9": 1,
    }, entry=0x10)

# Protection keys apply to the probe query whenever PSR.pk is 1, even with
# PSR.dt = 0: a missing PKR raises Data Key Miss.
test_probe_w_dt_disabled_key_miss_raises_data_key_miss = require_registers(
    "probe_w_dt_disabled_key_miss_raises_data_key_miss", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, 0x00, mov_rr_write(16, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x90, 0x00, ssm(IA64_PSR_IC | IA64_PSR_PK), nop_i(),
         nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xb0, 0x00, probe_w_imm(8, 2, 0), nop_i(),
         nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR, 0x00,
         mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_DATA_KEY_MISS_VECTOR + 0x10,
                 IA64_DATA_KEY_MISS_VECTOR + 0x10)),
    ], {
        "ip": IA64_DATA_KEY_MISS_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_DATA_KEY_MISS,
        "fault_ip": 0xb0,
        "r14": KEY_TEST_VA,
    }, entry=0x10)

# The read-disable bit is the symmetric case: probe.r reports 0 while the
# write side stays granted.
test_probe_r_dt_disabled_key_read_disable_returns_zero = require_registers(
    "probe_r_dt_disabled_key_read_disable_returns_zero", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(4, KEY_TEST_PKR | IA64_PKR_RD)),
        (0x60, 0x00, mov_rr_write(16, 0), adds(3, 0, 0),
         nop_i()),
        (0x70, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, 0x00, ssm(IA64_PSR_IC | IA64_PSR_PK), nop_i(),
         nop_i()),
        (0xc0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xd0, 0x00, probe_r_imm(8, 2, 0), nop_i(),
         nop_i()),
        (0xe0, 0x00, probe_w_imm(9, 2, 0), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": 1,
    }, entry=0x10)

# A matching PKR with the write-disable bit set reports through GR r1
# instead of faulting, and the read side stays granted.
test_probe_w_dt_disabled_key_write_disable_returns_zero = require_registers(
    "probe_w_dt_disabled_key_write_disable_returns_zero", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(4, KEY_TEST_PKR | IA64_PKR_WD)),
        (0x60, 0x00, mov_rr_write(16, 0), adds(3, 0, 0),
         nop_i()),
        (0x70, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, 0x00, ssm(IA64_PSR_IC | IA64_PSR_PK), nop_i(),
         nop_i()),
        (0xc0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xd0, 0x00, probe_w_imm(8, 2, 0), nop_i(),
         nop_i()),
        (0xe0, 0x00, probe_r_imm(9, 2, 0), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": 1,
    }, entry=0x10)

test_lfetch_nonfault_suppresses_translation_fault = require_registers(
    "lfetch_nonfault_suppresses_translation_fault", [
        (0x10, *movl_mlx(3, HIGH_TR_BASE + 0x80000)),
        (0x20, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x08, lfetch(3), nop_m(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_lfetch_fault_checks_translation = require_registers(
    "lfetch_fault_checks_translation", [
        (0x10, *movl_mlx(3, HIGH_TR_BASE + 0x80000)),
        (0x20, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x08, lfetch(3, 0x2e), nop_m(), nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": HIGH_TR_BASE + 0x80000,
        "r31": IA64_ISR_NA | IA64_ISR_R | 4,
    }, entry=0x10)

def test_high_ram_above_4g_physical_and_translated_access(qemu):
    # Match the physical address of the PFN accounting word from the crash
    # dump and cover it with a supported large CPU translation.  The word is
    # in the upper 4 KiB half of an 8 KiB guest page.  Keep a distinct value
    # at the corresponding address below 4 GiB so that a truncating physical
    # address path cannot pass merely by reading back its own aliased write.
    count_pa = 0x000000010368f84c
    low_count_pa = count_pa & 0xffffffff
    page_pa = 0x000000019b502000
    count_va = 0xe00001260268f84c
    page_va = 0xe00001269b502000
    run_program(qemu, [
        *dtr_setup_bundles(0x10, count_va, count_pa,
                           page_shift=24, slot=5),
        *dtr_setup_bundles(0x70, page_va, page_pa, slot=6),
        (0xd0, *movl_mlx(2, count_va)),
        (0xe0, *movl_mlx(3, page_va)),
        (0xf0, *movl_mlx(6, low_count_pa)),
        (0x100, *movl_mlx(7, 0xabcd)),
        (0x110, 0x00, st2(6, 7), nop_i(), nop_i()),
        (0x120, *movl_mlx(4, 0x1234)),
        (0x130, 0x00, ssm(IA64_PSR_DT), nop_i(), nop_i()),
        (0x140, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x150, 0x00, st2(2, 4), nop_i(), nop_i()),
        (0x160, 0x00, ld2_bias(8, 2), nop_i(), nop_i()),
        (0x170, 0x00, ld2_s(11, 2), nop_i(), nop_i()),
        # Exercise an atomic update in the same high physical PFN record;
        # it must neither alias nor overwrite the adjacent 16-bit count.
        (0x180, *movl_mlx(13, count_va - 0x14)),
        (0x190, *movl_mlx(14, 0x1020304050607080)),
        (0x1a0, 0x00, st8(13, 14), nop_i(), nop_i()),
        (0x1b0, *movl_mlx(14, 0x8877665544332211)),
        (0x1c0, 0x00, xchg(3, 15, 13, 14), nop_i(), nop_i()),
        (0x1d0, 0x00, ld8(16, 13), nop_i(), nop_i()),
        (0x1e0, *movl_mlx(5, 0x1122334455667788)),
        (0x1f0, 0x00, st8(3, 5), nop_i(), nop_i()),
        (0x200, *movl_mlx(6, 0x8877665544332211)),
        (0x210, 0x00, xchg(3, 9, 3, 6), nop_i(), nop_i()),
        (0x220, 0x00, ld8(10, 3), nop_i(), nop_i()),
        (0x230, 0x00, ld2(17, 2), nop_i(), nop_i()),
        (0x240, 0x00, rsm(IA64_PSR_DT), nop_i(), nop_i()),
        (0x250, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x260, *movl_mlx(6, low_count_pa)),
        (0x270, 0x00, ld2(12, 6), nop_i(), nop_i()),
        (0x280, 0x10, nop_m(), nop_i(), br_cond(0x280, 0x280)),
    ], entry=0x10, terminal_ip=0x280, memory="8G", expected={
        "r8": 0x1234,
        "r11": 0x1234,
        "r12": 0xabcd,
        "r15": 0x1020304050607080,
        "r16": 0x8877665544332211,
        "r17": 0x1234,
        "r9": 0x1122334455667788,
        "r10": 0x8877665544332211,
    }, name="high_ram_above_4g_physical_and_translated_access")


def test_long_vhpt_large_page_high_ram_subword_remap(qemu):
    # Reproduce the mapping which contained the corrupt PFN count in the
    # crash dump.  Unlike the pinned-DTR coverage above, install the 16 MiB
    # mapping through a long-format VHPT walk, update its leaf translation,
    # purge the old TC, and refill it at the same virtual address.
    page_shift = 24
    page_mask = (1 << page_shift) - 1
    rid = 7
    count_va = 0xe00001260268f84c
    count_a_pa = 0x000000010368f84c
    count_b_pa = 0x000000011368f84c
    low_count_pa = count_a_pa & 0xffffffff
    pta = 0x10013d
    pta_size = (pta >> 2) & 0x3f
    payload = count_va & ((1 << (IA64_IMPL_VA_MSB + 1)) - 1)
    hpn = payload >> page_shift
    entries = 1 << (pta_size - 5)
    vhpt_hash = (hpn ^ rid) & (entries - 1)
    entry_pa = (pta & ~((1 << pta_size) - 1)) | (vhpt_hash << 5)
    tag = hpn ^ (rid << 39)
    pte_a = (count_a_pa & ~page_mask) | DTR_PTE_WB
    pte_b = (count_b_pa & ~page_mask) | DTR_PTE_WB
    rr = (rid << 8) | (page_shift << 2) | 1
    itir = page_shift << 2

    run_program(qemu, [
        (0x10, *movl_mlx(2, count_a_pa)),
        (0x20, *movl_mlx(3, count_b_pa)),
        (0x30, *movl_mlx(4, low_count_pa)),
        (0x40, *movl_mlx(5, 0x1111)),
        (0x50, 0x00, st2(2, 5), nop_i(), nop_i()),
        (0x60, *movl_mlx(5, 0x2222)),
        (0x70, 0x00, st2(3, 5), nop_i(), nop_i()),
        (0x80, *movl_mlx(5, 0x5555)),
        (0x90, 0x00, st2(4, 5), nop_i(), nop_i()),
        (0xa0, *movl_mlx(15, entry_pa)),
        (0xb0, *movl_mlx(16, pte_a)),
        (0xc0, *movl_mlx(17, itir)),
        (0xd0, *movl_mlx(18, tag)),
        (0xe0, 0x00, st8(15, 16), adds(6, 8, 15), nop_i()),
        (0xf0, 0x00, st8(6, 17), adds(6, 16, 15), nop_i()),
        (0x100, 0x00, st8(6, 18), nop_i(), nop_i()),
        (0x110, *movl_mlx(19, pta)),
        (0x120, 0x00, mov_m_gr_cr(19, 8), nop_i(), nop_i()),
        (0x130, *movl_mlx(20, rr)),
        (0x140, *movl_mlx(21, count_va)),
        (0x150, 0x00, mov_rr_write(20, 21), nop_i(), nop_i()),
        (0x160, 0x00, ssm(IA64_PSR_DT), nop_i(), nop_i()),
        (0x170, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x180, 0x00, ld2(8, 21), nop_i(), nop_i()),
        (0x190, *movl_mlx(22, 0x3333)),
        (0x1a0, 0x00, st2(21, 22), nop_i(), nop_i()),
        (0x1b0, 0x00, ld2(9, 21), nop_i(), nop_i()),

        # Modify the VHPT leaf with translation disabled, then perform the
        # architected local purge/serialization before the second walk.
        (0x1c0, 0x00, rsm(IA64_PSR_DT), nop_i(), nop_i()),
        (0x1d0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x1e0, *movl_mlx(16, pte_b)),
        (0x1f0, 0x00, st8(15, 16), nop_i(), nop_i()),
        (0x200, 0x00, ptc_l(21, 17), nop_i(), nop_i()),
        (0x210, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x220, 0x00, ssm(IA64_PSR_DT), nop_i(), nop_i()),
        (0x230, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x240, 0x00, ld2(10, 21), nop_i(), nop_i()),
        (0x250, *movl_mlx(22, 0x4444)),
        (0x260, 0x00, st2(21, 22), nop_i(), nop_i()),
        (0x270, 0x00, ld2(11, 21), nop_i(), nop_i()),
        (0x280, 0x00, rsm(IA64_PSR_DT), nop_i(), nop_i()),
        (0x290, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x2a0, 0x00, ld2(12, 2), nop_i(), nop_i()),
        (0x2b0, 0x00, ld2(13, 3), nop_i(), nop_i()),
        (0x2c0, 0x00, ld2(14, 4), nop_i(), nop_i()),
        (0x2d0, 0x10, nop_m(), nop_i(), br_cond(0x2d0, 0x2d0)),
    ], entry=0x10, terminal_ip=0x2d0, memory="8G", expected={
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111,
        "r9": 0x3333,
        "r10": 0x2222,
        "r11": 0x4444,
        "r12": 0x3333,
        "r13": 0x4444,
        "r14": 0x5555,
    }, name="long_vhpt_large_page_high_ram_subword_remap")

test_itr_i_indexed_decode = require_registers("itr_i_indexed_decode", [
    (0x10, *movl_mlx(18, 0x0010000004000661)),
    (0x20, *movl_mlx(19, 1 << 36)),
    (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
     nop_i()),
    (0x60, 0x00, itr_i(5, 18), addl(31, 0x8430, 0),
     nop_i()),
    *rfi_to_gr(0x70, 19, 31),
    (0x4008430, 0x10, nop_m(), adds(31, 0x7b, 0),
     br_cond(0x4008430, 0x8440)),
    (0x4008440, 0x10, nop_m(), nop_i(),
     br_cond(0x4008440, 0x8440)),
], {"ip": 0x8440, "exception": IA64_EXCP_NONE, "r31": 0x7b}, entry=0x10)

test_itr_i_slot_uses_low_8_bits = require_registers(
    "itr_i_slot_uses_low_8_bits", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, *movl_mlx(19, 1 << 36)),
        (0x30, *movl_mlx(5, 0x1234000000000005)),
        (0x40, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x70, 0x00, itr_i(5, 18), addl(31, 0x8430, 0),
         nop_i()),
        *rfi_to_gr(0x80, 19, 31),
        (0x4008430, 0x10, nop_m(), adds(31, 0x7b, 0),
         br_cond(0x4008430, 0x8440)),
        (0x4008440, 0x10, nop_m(), nop_i(),
         br_cond(0x4008440, 0x8440)),
    ], {
        "ip": 0x8440,
        "exception": IA64_EXCP_NONE,
        "r31": 0x7b,
    }, entry=0x10)

test_itr_i_reserved_slot_faults = require_uncollected_reserved_field(
    "itr_i_reserved_slot_faults", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, adds(5, IA64_TR_COUNT, 0), nop_i(), nop_i()),
        (0x30, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
    ], fault_ip=0x30, fault_imm=itr_i(5, 18), entry=0x10)

test_itr_i_resumes_next_slot_after_tb_exit = require_registers(
    "itr_i_resumes_next_slot_after_tb_exit", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, itr_i(5, 18), adds(31, 1, 0),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r31": 1,
    }, entry=0x10)

test_itr_i_8k_translation_uses_unrounded_paddr = require_registers(
    "itr_i_8k_translation_uses_unrounded_paddr", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x2000)),
        (0x20, *movl_mlx(19, 1 << 36)),
        (0x30, 0x00, adds(7, EIGHT_K_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), adds(31, 0x430, 0),
         nop_i()),
        (0x70, 0x00, srlz_i(), nop_i(),
         nop_i()),
        *rfi_to_gr(0x80, 19, 31),
        (0x4000430, 0x10, nop_m(), adds(31, 0x16, 0),
         br_cond(0x4000430, 0x4000430)),
        (0x4002430, 0x10, nop_m(), adds(31, 0x2b, 0),
         br_cond(0x4002430, 0x4002440)),
        (0x4002440, 0x10, nop_m(), nop_i(),
         br_cond(0x4002440, 0x4002440)),
    ], {
        "ip": 0x440,
        "exception": IA64_EXCP_NONE,
        "r31": 0x2b,
    }, entry=0x10)

IT_ONLY_DATA_BUNDLE = (0x4009000, 0x10, nop_m(), nop_i(),
                       br_cond(0x4009000, 0x4009000))
IT_ONLY_DATA_LOW, _ = bundle_words(*IT_ONLY_DATA_BUNDLE[1:])

test_it_only_keeps_data_physical = require_registers("it_only_keeps_data_physical", [
    (0x10, *movl_mlx(18, 0x0010000004000661)),
    (0x20, *movl_mlx(19, 1 << 36)),
    (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
     nop_i()),
    (0x60, 0x00, itr_i(5, 18), addl(31, 0x8430, 0),
     nop_i()),
    *rfi_to_gr(0x70, 19, 31),
    (0x4008430, *movl_mlx(2, 0x4009000)),
    (0x4008440, 0x00, ld8(31, 2), nop_i(),
     nop_i()),
    (0x4008450, 0x10, nop_m(), nop_i(),
     br_cond(0x4008450, 0x8450)),
    IT_ONLY_DATA_BUNDLE,
], {"ip": 0x8450, "exception": IA64_EXCP_NONE, "r31": IT_ONLY_DATA_LOW}, entry=0x10)

test_itlb_uses_instruction_translation_after_data_fill = require_registers(
    "itlb_uses_instruction_translation_after_data_fill", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, DTR_PTE_WB | 0x5000000)),
        (0x30, *movl_mlx(20, DTR_PTE_WB | 0x5010000)),
        (0x40, *movl_mlx(21, 0x8000)),
        (0x50, *movl_mlx(
            23, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_DT)),
        (0x60, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x70, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x80, 0x00, itr_i(5, 18), adds(6, 6, 0),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
        (0xa0, 0x00, itr_d(6, 19), nop_i(), nop_i()),
        (0xb0, 0x00, itr_i(6, 20), nop_i(), nop_i()),
        (0xc0, 0x00, srlz_i(), nop_i(), nop_i()),
        (0xd0, 0x00, srlz_d(), adds(31, 0x430, 0), nop_i()),
        *rfi_to_gr(0xe0, 23, 31),

        # Populate the data soft-TLB at 0x8000 before fetching code there.
        (0x4000430, 0x00, ld8(8, 21), mov_br_gr(1, 21), nop_i()),
        (0x4000440, 0x10, nop_m(), nop_i(), br_indirect(1)),

        # The DTR and ITR deliberately map the same VA to different pages.
        (0x5000000, 0x10, nop_m(), adds(31, 0x11, 0),
         br_cond(0x8000, 0x8010)),
        (0x5000010, 0x10, nop_m(), nop_i(), br_cond(0x8010, 0x8010)),
        (0x5010000, 0x10, nop_m(), adds(31, 0x22, 0),
         br_cond(0x8000, 0x8010)),
        (0x5010010, 0x10, nop_m(), nop_i(), br_cond(0x8010, 0x8010)),
    ], {
        "ip": 0x8010,
        "exception": IA64_EXCP_NONE,
        "r31": 0x22,
    }, entry=0x10)

PHYSICAL_ALIAS_ADDR = 0x220000
PHYSICAL_ALIAS_UC_ADDR = IA64_PHYS_UC_BIT | PHYSICAL_ALIAS_ADDR
PHYSICAL_ALIAS_FIRST = 0x1122334455667788
PHYSICAL_ALIAS_SECOND = 0x8877665544332211

test_data_physical_uc_bit_aliases_wbl_space = require_registers(
    "data_physical_uc_bit_aliases_wbl_space", [
        (0x10, *movl_mlx(3, PHYSICAL_ALIAS_ADDR)),
        (0x20, *movl_mlx(4, PHYSICAL_ALIAS_UC_ADDR)),
        (0x30, *movl_mlx(5, PHYSICAL_ALIAS_FIRST)),
        (0x40, *movl_mlx(6, PHYSICAL_ALIAS_SECOND)),
        (0x50, 0x00, st8(3, 5), nop_i(), nop_i()),
        (0x60, 0x00, ld8(8, 4), nop_i(), nop_i()),
        (0x70, 0x00, st8(4, 6), nop_i(), nop_i()),
        (0x80, 0x00, ld8(9, 3), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x90)),
    ], {
        "ip": 0x90,
        "exception": IA64_EXCP_NONE,
        "r8": PHYSICAL_ALIAS_FIRST,
        "r9": PHYSICAL_ALIAS_SECOND,
    }, entry=0x10)

test_itr_i_uses_region_rid = require_registers("itr_i_uses_region_rid", [
    (0x10, *movl_mlx(18, 0x0010000004000661)),
    (0x20, *movl_mlx(19, (1 << 36) | (1 << 44))),
    (0x30, *movl_mlx(20, (0x12345 << 8) | 0x68)),
    (0x40, 0x00, mov_rr_write(20, 0), nop_i(),
     nop_i()),
    (0x50, 0x00, adds(7, 0x68, 0), nop_i(),
     nop_i()),
    (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
     nop_i()),
    (0x70, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
     nop_i()),
    (0x80, 0x00, itr_i(5, 18), addl(31, 0x8430, 0),
     nop_i()),
    *rfi_to_gr(0x90, 19, 31),
    (0x4008430, 0x10, nop_m(), adds(31, 0x7b, 0),
     br_cond(0x4008430, 0x8440)),
    (0x4008440, 0x10, nop_m(), nop_i(),
     br_cond(0x4008440, 0x8440)),
], {"ip": 0x8440, "exception": IA64_EXCP_NONE, "r31": 0x7b}, entry=0x10)

test_itr_i_survives_region_register_write = require_registers(
    "itr_i_survives_region_register_write", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, *movl_mlx(19, (1 << 36) | (1 << 44))),
        (0x30, *movl_mlx(20, (0x12345 << 8) | 0x68)),
        (0x40, 0x00, mov_rr_write(20, 0), nop_i(),
         nop_i()),
        (0x50, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
         nop_i()),
        (0x80, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_rr_write(20, 0), addl(31, 0x8430, 0),
         nop_i()),
        *rfi_to_gr(0xa0, 19, 31),
        (0x4008430, 0x10, nop_m(), adds(31, 0x7f, 0),
         br_cond(0x4008430, 0x8440)),
        (0x4008440, 0x10, nop_m(), nop_i(),
         br_cond(0x4008440, 0x8440)),
    ], {
        "ip": 0x8440,
        "exception": IA64_EXCP_NONE,
        "r31": 0x7f,
    }, entry=0x10)

test_itr_i_match_ignores_vrn = require_registers(
    "itr_i_match_ignores_vrn", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(2, 0xa000000000000430)),
        (0x30, *movl_mlx(19, (1 << 13) | (1 << 36))),
        (0x40, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x70, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x80, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0x90, 0x00, nop_m(), mov_br_gr(7, 2),
         nop_i()),
        *rfi_to_gr(0xa0, 19, 2),
        (0x4000430, 0x10, nop_m(), adds(31, 0x5a, 0),
         br_cond(0x4000430, 0x4000440)),
        (0x4000440, 0x10, nop_m(), nop_i(),
         br_cond(0x4000440, 0x4000440)),
    ], {
        "ip": 0xa000000000000440,
        "exception": IA64_EXCP_NONE,
        "r31": 0x5a,
    }, entry=0x10)

test_itr_i_cached_translation_survives_region_register_write = \
    require_registers(
        "itr_i_cached_translation_survives_region_register_write", [
            (0x10, *movl_mlx(18, 0x0010000004000661)),
            (0x20, *movl_mlx(19, 0x0010000004010661)),
            (0x30, *movl_mlx(20, (0x12345 << 8) | LOW_VECTOR_ITIR)),
            (0x40, *movl_mlx(21, 0x8000)),
            (0x50, *movl_mlx(22, 0x20000)),
            (0x60, *movl_mlx(23, (1 << 13) | (1 << 36) | (1 << 44))),
            (0x70, 0x00, mov_rr_write(20, 0), adds(7, LOW_VECTOR_ITIR, 0),
             adds(5, 5, 0)),
            (0x80, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
            (0x90, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (0xa0, 0x00, itr_i(5, 18), nop_i(), nop_i()),
            (0xb0, 0x00, mov_m_gr_cr(22, 20), nop_i(), nop_i()),
            (0xc0, 0x00, itr_i(5, 19), nop_i(), nop_i()),
            (0xd0, 0x00, mov_rr_write(20, 0), nop_i(), nop_i()),
            (0xe0, 0x00, srlz_i(), addl(31, 0x8430, 0), nop_i()),
            *rfi_to_gr(0xf0, 23, 31),
            (0x4000430, 0x10, nop_m(), adds(31, 0x73, 0),
             br_cond(0x8430, 0x8440)),
            (0x4000440, 0x10, nop_m(), nop_i(),
             br_cond(0x8440, 0x8440)),
        ], {
            "ip": 0x8440,
            "exception": IA64_EXCP_NONE,
            "r31": 0x73,
        }, entry=0x10)

ITC_DATA_BUNDLE = (0x4009000, 0x00, 0x123456789a, 0, 0)
ITC_DATA_LOW, _ = bundle_words(*ITC_DATA_BUNDLE[1:])
KEY_TEST_DATA_BUNDLE = (0x4001000, *ITC_DATA_BUNDLE[1:])

test_itc_d_uses_source_pte_and_cr_ifa = require_registers(
    "itc_d_uses_source_pte_and_cr_ifa", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(19, 0x9000)),
        (0x30, 0x00, adds(7, 0x38, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(2, 0x9000)),
        (0x80, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x90, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        ITC_DATA_BUNDLE,
    ], {"ip": 0xa0, "exception": IA64_EXCP_NONE, "r31": ITC_DATA_LOW},
    entry=0x10)

test_dtr_match_ignores_vrn = require_registers(
    "dtr_match_ignores_vrn", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(19, 0x9000)),
        (0x30, *movl_mlx(20, (0x12345 << 8) | LOW_VECTOR_ITIR)),
        (0x40, *movl_mlx(21, 0xe000000000000000)),
        (0x50, 0x00, mov_rr_write(20, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_rr_write(20, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(19, 20), adds(7, LOW_VECTOR_ITIR, 0),
         adds(5, 5, 0)),
        (0x90, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0xa0, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0xb0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(2, 0xe000000000009000)),
        (0xd0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0xe0, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        ITC_DATA_BUNDLE,
    ], {"ip": 0xf0, "exception": IA64_EXCP_NONE, "r31": ITC_DATA_LOW},
    entry=0x10)

test_itc_d_pl0_user_read_faults = require_registers(
    "itc_d_pl0_user_read_faults", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(19, 0x9000)),
        (0x30, 0x00, adds(7, 0x38, 0), adds(31, 0xb0, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(2, 0x9000)),
        (0x80, *movl_mlx(3, (1 << 13) | (1 << 17) |
                         (3 << 32) | (1 << 44))),
        *rfi_to_gr(0x90, 3, 31),
        (0xb0, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (IA64_DATA_ACCESS_VECTOR, 0x10, nop_m(), adds(31, 0x71, 0),
         br_cond(IA64_DATA_ACCESS_VECTOR,
                 IA64_DATA_ACCESS_VECTOR + 0x10)),
        (IA64_DATA_ACCESS_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_ACCESS_VECTOR + 0x10,
                 IA64_DATA_ACCESS_VECTOR + 0x10)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_ACCESS_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x71,
    }, entry=0x10)

test_br_ret_cpl_change_does_not_reuse_kernel_tlb = require_registers(
    "br_ret_cpl_change_does_not_reuse_kernel_tlb", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(19, 0x9000)),
        (0x30, 0x00, adds(7, 0x38, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(2, 0x9000)),
        (0x80, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x90, 0x00, ld8(28, 2), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(3, 3 << 62)),
        (0xb0, *movl_mlx(4, 0xe0)),
        (0xc0, 0x00, nop_m(), mov_m_gr_ar(3, 64),
         mov_br_gr(0, 4)),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0xe0, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        (IA64_DATA_ACCESS_VECTOR, 0x10, nop_m(), adds(31, 0x72, 0),
         br_cond(IA64_DATA_ACCESS_VECTOR,
                 IA64_DATA_ACCESS_VECTOR + 0x10)),
        (IA64_DATA_ACCESS_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_ACCESS_VECTOR + 0x10,
                 IA64_DATA_ACCESS_VECTOR + 0x10)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_ACCESS_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r28": ITC_DATA_LOW,
        "r31": 0x72,
    }, entry=0x10)

def test_itc_d_replaces_full_tc(qemu):
    tc_fill_count = IA64_TLB_MAX
    fill_base = 0x100000
    final_va = fill_base + (tc_fill_count + 1) * 0x4000 + 0x1000
    cursor = 0x40
    bundles = [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, 0x00, adds(7, 0x38, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
    ]

    for i in range(tc_fill_count):
        va = fill_base + i * 0x4000
        bundles.extend([
            (cursor, *movl_mlx(19, va)),
            (cursor + 0x10, 0x00, mov_m_gr_cr(19, 20), nop_i(),
             nop_i()),
            (cursor + 0x20, 0x00, itc_d(18), nop_i(),
             nop_i()),
        ])
        cursor += 0x30

    bundles.extend([
        (cursor, *movl_mlx(19, final_va)),
        (cursor + 0x10, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (cursor + 0x20, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (cursor + 0x30, *movl_mlx(2, final_va)),
        (cursor + 0x40, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (cursor + 0x50, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (cursor + 0x60, 0x10, nop_m(), nop_i(),
         br_cond(cursor + 0x60, cursor + 0x60)),
        ITC_DATA_BUNDLE,
    ])

    run_program(qemu, bundles, entry=0x10, expected={
        "ip": cursor + 0x60,
        "exception": IA64_EXCP_NONE,
        "r31": ITC_DATA_LOW,
    }, name="itc_d_replaces_full_tc")

def test_itc_d_full_tc_replacement_rotates(qemu):
    tc_fill_count = IA64_TLB_MAX
    fill_base = 0x100000
    first_va = fill_base + (tc_fill_count + 1) * 0x4000 + 0x1000
    second_va = first_va + 0x4000
    cursor = 0x40
    bundles = [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, 0x00, adds(7, 0x38, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
    ]

    for i in range(tc_fill_count):
        va = fill_base + i * 0x4000
        bundles.extend([
            (cursor, *movl_mlx(19, va)),
            (cursor + 0x10, 0x00, mov_m_gr_cr(19, 20), nop_i(),
             nop_i()),
            (cursor + 0x20, 0x00, itc_d(18), nop_i(),
             nop_i()),
        ])
        cursor += 0x30

    for va in (first_va, second_va):
        bundles.extend([
            (cursor, *movl_mlx(19, va)),
            (cursor + 0x10, 0x00, mov_m_gr_cr(19, 20), nop_i(),
             nop_i()),
            (cursor + 0x20, 0x00, itc_d(18), nop_i(),
             nop_i()),
        ])
        cursor += 0x30

    bundles.extend([
        (cursor, *movl_mlx(2, first_va)),
        (cursor + 0x10, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (cursor + 0x20, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (cursor + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(cursor + 0x30, cursor + 0x30)),
        ITC_DATA_BUNDLE,
    ])

    run_program(qemu, bundles, entry=0x10, expected={
        "ip": cursor + 0x30,
        "exception": IA64_EXCP_NONE,
        "r31": ITC_DATA_LOW,
    }, name="itc_d_full_tc_replacement_rotates")


def test_itc_d_evicted_refill_flushes_host_tlb(qemu):
    page_shift = 14
    page_size = 1 << page_shift
    itir = page_shift << 2
    target_va = 0x08000000
    fill_va = 0x10000000
    page_a = 0x05000000
    page_b = page_a + page_size
    value_a = 0x1122334455667788
    value_b = 0x8877665544332211
    cursor = 0x10
    bundles = []

    def append_itc(va, pa):
        nonlocal cursor

        bundles.extend([
            (cursor, *movl_mlx(18, pa | DTR_PTE_WB)),
            (cursor + 0x10, *movl_mlx(19, va)),
            (cursor + 0x20, 0x00, mov_m_gr_cr(19, 20),
             adds(7, itir, 0), nop_i()),
            (cursor + 0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (cursor + 0x40, 0x00, itc_d(18), nop_i(), nop_i()),
        ])
        cursor += 0x50

    # Warm QEMU's translated soft-TLB with A, then evict the modeled TC
    # entry without explicitly purging the address.  A later refill of the
    # same virtual page must not continue using the obsolete host mapping.
    append_itc(target_va, page_a)
    bundles.extend([
        (cursor, *movl_mlx(2, target_va)),
        (cursor + 0x10, 0x00, ssm(IA64_PSR_DT), nop_i(), nop_i()),
        (cursor + 0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (cursor + 0x30, 0x00, ld8(30, 2), nop_i(), nop_i()),
        (cursor + 0x40, 0x00, rsm(IA64_PSR_DT), nop_i(), nop_i()),
        (cursor + 0x50, 0x00, srlz_d(), nop_i(), nop_i()),
    ])
    cursor += 0x60

    for index in range(IA64_TLB_MAX):
        append_itc(fill_va + index * page_size, page_a)

    append_itc(target_va, page_b)
    terminal_ip = cursor + 0x40
    bundles.extend([
        (cursor, 0x00, ssm(IA64_PSR_DT), nop_i(), nop_i()),
        (cursor + 0x10, 0x00, srlz_d(), nop_i(), nop_i()),
        (cursor + 0x20, 0x00, ld8(31, 2), nop_i(), nop_i()),
        (cursor + 0x30, 0x00, rsm(IA64_PSR_DT), nop_i(), nop_i()),
        (terminal_ip, 0x10, nop_m(), nop_i(),
         br_cond(terminal_ip, terminal_ip)),
        raw_bundle(page_a, value_a, ~value_a & UINT64_MAX),
        raw_bundle(page_b, value_b, ~value_b & UINT64_MAX),
    ])

    run_program(qemu, bundles, entry=0x10, terminal_ip=terminal_ip,
                expected={
                    "exception": IA64_EXCP_NONE,
                    "r30": value_a,
                    "r31": value_b,
                }, name="itc_d_evicted_refill_flushes_host_tlb",
                timeout=5.0)


def _evicted_tc_purge_test(qemu, name, purge, refill_while_pending=False,
                           empty_tc_first=False, extra_expected=None):
    """
    A TC translation that later insertions displaced may still serve loads
    (the TC may keep a translation until it is purged), but no purge may leave
    it behind: after purge and srlz.d the load must miss.  With PSR.ic clear
    and the VHPT walker off, the miss is a Data Nested TLB fault.  IVA moves
    off the firmware, which keeps displaced translations only for an OS.
    With refill_while_pending, the translation is reloaded between the purge
    and srlz.d and then displaced with its purge pending.  With
    empty_tc_first, ptc.l removes the other entries a few at a time, so the
    final purge finds almost nothing in the TC itself.
    """
    page_shift = 14
    itir = page_shift << 2
    target_va = 0x08000000
    fill_va = 0x10000000
    page_a = 0x05000000
    value_a = 0x1122334455667788
    iva = 0x200000
    cursor = 0x100000
    bundles = [
        (cursor, *movl_mlx(3, iva)),
        (cursor + 0x10, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
        (cursor + 0x20, 0x01, srlz_i(), nop_i(), nop_i()),
    ]
    cursor += 0x30

    def append_itc(va):
        nonlocal cursor

        bundles.extend([
            (cursor, *movl_mlx(18, page_a | DTR_PTE_WB)),
            (cursor + 0x10, *movl_mlx(19, va)),
            (cursor + 0x20, 0x00, mov_m_gr_cr(19, 20),
             adds(7, itir, 0), nop_i()),
            (cursor + 0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (cursor + 0x40, 0x00, itc_d(18), nop_i(), nop_i()),
        ])
        cursor += 0x50

    def append_code(*code):
        nonlocal cursor

        for slot0 in code:
            bundles.append((cursor, 0x01, slot0, nop_i(), nop_i()))
            cursor += 0x10

    append_itc(target_va)
    bundles.extend([
        (cursor, *movl_mlx(2, target_va)),
        (cursor + 0x10, 0x01, adds(8, itir, 0), nop_i(), nop_i()),
    ])
    cursor += 0x20
    append_code(ssm(IA64_PSR_DT), srlz_d(), ld8(30, 2), rsm(IA64_PSR_DT),
                srlz_d())
    if refill_while_pending:
        append_code(ssm(IA64_PSR_DT), srlz_d(), purge, ld8(29, 2))
    for index in range(IA64_TLB_MAX):
        append_itc(fill_va + index * (1 << page_shift))
    if empty_tc_first:
        for index in range(IA64_TLB_MAX):
            bundles.append((cursor,
                            *movl_mlx(19, fill_va + index * (1 << page_shift))))
            cursor += 0x10
            append_code(ptc_l(19, 8))
            if index % 4 == 3:
                append_code(srlz_d())
    if not refill_while_pending:
        append_code(*(purge if isinstance(purge, tuple) else (purge,)))
    append_code(srlz_d(), ssm(IA64_PSR_DT), srlz_d(), ld8(31, 2))
    bundles.extend([
        (cursor, 0x10, nop_m(), nop_i(), br_cond(cursor, cursor)),
        (iva + IA64_DATA_NESTED_TLB_VECTOR, 0x00, nop_m(), nop_i(), nop_i()),
        (iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10,
                 iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
        raw_bundle(page_a, value_a, ~value_a & UINT64_MAX),
    ])
    expected = {
        "ip": iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r30": value_a,
        "r31": 0,
    }
    if refill_while_pending:
        expected["r29"] = value_a
    if extra_expected:
        expected.update(extra_expected)
    run_program(qemu, bundles, entry=0x100000, expected=expected, name=name,
                timeout=5.0)


def test_ptc_l_purges_displaced_tc_translation(qemu):
    _evicted_tc_purge_test(qemu, "ptc_l_purges_displaced_tc_translation",
                           ptc_l(2, 8))


def test_ptc_g_purges_displaced_tc_translation(qemu):
    _evicted_tc_purge_test(qemu, "ptc_g_purges_displaced_tc_translation",
                           ptc_g(2, 8))


def test_tak_miss_drops_displaced_tc_translation(qemu):
    """
    tak reports no translation (1) for a displaced TC entry, so the next load
    must miss as well: OpenVMS V8.4 retries tak after touching the page and
    loops when the load finds the translation tak did not.
    """
    _evicted_tc_purge_test(
        qemu, "tak_miss_drops_displaced_tc_translation",
        (ssm(IA64_PSR_DT), srlz_d(), tak(9, 2), rsm(IA64_PSR_DT)),
        extra_expected={"r9": 1})


def test_ptc_e_purges_displaced_tc_translation(qemu):
    _evicted_tc_purge_test(qemu, "ptc_e_purges_displaced_tc_translation",
                           ptc_e(2), empty_tc_first=True)


def test_ptr_d_purges_displaced_tc_translation(qemu):
    _evicted_tc_purge_test(qemu, "ptr_d_purges_displaced_tc_translation",
                           ptr_d(2, 8))


def test_displaced_tc_with_pending_purge_is_gone_after_srlz(qemu):
    _evicted_tc_purge_test(
        qemu, "displaced_tc_with_pending_purge_is_gone_after_srlz",
        ptc_l(2, 8), refill_while_pending=True)


def _large_page_purge_test(qemu, name, purge, probe_offset):
    """
    A 16 MiB data translation, loaded through at 19 of its 4 KiB pages and
    then displaced from the TC, must be gone after purge and srlz.d.  The
    range is longer than the softmmu table's span, so the softmmu tests each
    of its entries against it; the page at 1 MiB shares the first index of a
    256-entry table with the page at 0 and moves that one to the victim
    table.  The miss is a Data Nested TLB fault (PSR.ic clear, walker off).
    """
    target_va = 0x08000000
    fill_va = 0x10000000
    page_a = 0x05000000
    value_a = 0x1122334455667788
    iva = 0x200000
    cursor = 0x100000
    bundles = [
        (cursor, *movl_mlx(3, iva)),
        (cursor + 0x10, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
        (cursor + 0x20, 0x01, srlz_i(), nop_i(), nop_i()),
    ]
    cursor += 0x30

    def append_itc(va, page_shift):
        nonlocal cursor

        bundles.extend([
            (cursor, *movl_mlx(18, page_a | DTR_PTE_WB)),
            (cursor + 0x10, *movl_mlx(19, va)),
            (cursor + 0x20, 0x00, mov_m_gr_cr(19, 20),
             adds(7, page_shift << 2, 0), nop_i()),
            (cursor + 0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (cursor + 0x40, 0x00, itc_d(18), nop_i(), nop_i()),
        ])
        cursor += 0x50

    def append_code(*code):
        nonlocal cursor

        for slot0 in code:
            bundles.append((cursor, 0x01, slot0, nop_i(), nop_i()))
            cursor += 0x10

    append_itc(target_va, 24)
    bundles.extend([
        (cursor, *movl_mlx(2, target_va)),
        (cursor + 0x10, *movl_mlx(4, target_va + (1 << 20))),
        (cursor + 0x20, *movl_mlx(5, target_va + (1 << 24) - 0x1000)),
    ])
    cursor += 0x30
    append_code(adds(8, 24 << 2, 0), adds(3, 0, 2), ssm(IA64_PSR_DT),
                srlz_d(), ld8(30, 2))
    for _ in range(16):
        append_code(adds(3, 0x1000, 3), ld8(29, 3))
    append_code(ld8(29, 5), ld8(29, 4), rsm(IA64_PSR_DT), srlz_d())
    for index in range(IA64_TLB_MAX):
        append_itc(fill_va + index * (1 << 14), 14)
    # Eight pages outside the range: the table does not look empty to the
    # flushes of the other regions, which share the RID.
    bundles.append((cursor, *movl_mlx(3, fill_va + 8 * (1 << 14))))
    cursor += 0x10
    append_code(ssm(IA64_PSR_DT), srlz_d())
    for _ in range(8):
        append_code(ld8(28, 3), adds(3, 0x2000, 3), adds(3, 0x2000, 3))
    append_code(rsm(IA64_PSR_DT), srlz_d())
    bundles.append((cursor, *movl_mlx(3, target_va + probe_offset)))
    cursor += 0x10
    append_code(purge, srlz_d(), ssm(IA64_PSR_DT), srlz_d(), ld8(31, 3))
    bundles.extend([
        (cursor, 0x10, nop_m(), nop_i(), br_cond(cursor, cursor)),
        (iva + IA64_DATA_NESTED_TLB_VECTOR, 0x00, nop_m(), nop_i(), nop_i()),
        (iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10,
                 iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
        raw_bundle(page_a, value_a, ~value_a & UINT64_MAX),
    ])
    run_program(qemu, bundles, entry=0x100000, expected={
        "ip": iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r30": value_a,
        "r31": 0,
    }, name=name, timeout=5.0)


def test_ptc_l_16m_purges_displaced_translation_in_table(qemu):
    _large_page_purge_test(
        qemu, "ptc_l_16m_purges_displaced_translation_in_table",
        ptc_l(2, 8), 5 << 12)


def test_ptc_l_16m_purges_displaced_translation_in_victim(qemu):
    _large_page_purge_test(
        qemu, "ptc_l_16m_purges_displaced_translation_in_victim",
        ptc_l(2, 8), 0)


def test_ptc_g_16m_purges_displaced_translation_last_page(qemu):
    _large_page_purge_test(
        qemu, "ptc_g_16m_purges_displaced_translation_last_page",
        ptc_g(2, 8), (1 << 24) - 0x1000)


def _itc_i_purge_stops_translated_code_test(qemu, name, purge, page_shift):
    """
    Code reached through an ITC entry runs once, which leaves its translated
    block in the jump cache; after the purge and srlz.i the same indirect
    branch must take an Alternate Instruction TLB fault instead of running
    that block again.  An ITR maps the test code and the IVT one to one;
    only r1-r15 are used, since rfi changes the register bank.
    """
    code_va = 0x08000000
    code_pa = 0x05000000
    iva = 0x200000
    cursor = 0x100000
    bundles = [
        (cursor, *movl_mlx(3, iva)),
        (cursor + 0x10, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
        (cursor + 0x20, *movl_mlx(4, DTR_PTE_WB)),
        (cursor + 0x30, 0x00, mov_m_gr_cr(0, 20), adds(7, 24 << 2, 0),
         adds(5, 0, 0)),
        (cursor + 0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (cursor + 0x50, 0x00, itr_i(5, 4), nop_i(), nop_i()),
        (cursor + 0x60, 0x01, srlz_i(), nop_i(), nop_i()),
        (cursor + 0x70, *movl_mlx(15, IA64_PSR_IT)),
        (cursor + 0x80, *movl_mlx(11, cursor + 0xb0)),
        *rfi_to_gr(cursor + 0x90, 15, 11),
    ]
    cursor += 0xb0

    def append_code(*code):
        nonlocal cursor

        for slot0 in code:
            bundles.append((cursor, 0x01, slot0, nop_i(), nop_i()))
            cursor += 0x10

    bundles.extend([
        (cursor, *movl_mlx(4, code_pa | DTR_PTE_WB)),
        (cursor + 0x10, *movl_mlx(2, code_va)),
    ])
    cursor += 0x20
    append_code(mov_m_gr_cr(2, 20), adds(8, page_shift << 2, 0),
                mov_m_gr_cr(8, 21), itc_i(4), srlz_i())
    bundles.extend([
        (cursor, 0x01, nop_m(), nop_i(), mov_br_gr(1, 2)),
        (cursor + 0x10, *movl_mlx(10, cursor + 0x40)),
        (cursor + 0x20, 0x01, nop_m(), nop_i(), mov_br_gr(2, 10)),
        (cursor + 0x30, 0x10, nop_m(), nop_i(), br_indirect(1)),
    ])
    cursor += 0x40
    append_code(purge, srlz_d(), srlz_i())
    bundles.extend([
        (cursor, *movl_mlx(10, cursor + 0x30)),
        (cursor + 0x10, 0x01, nop_m(), nop_i(), mov_br_gr(2, 10)),
        (cursor + 0x20, 0x10, nop_m(), nop_i(), br_indirect(1)),
        (cursor + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(cursor + 0x30, cursor + 0x30)),
        (code_pa, 0x00, adds(14, 1, 14), nop_i(), nop_i()),
        (code_pa + 0x10, 0x10, nop_m(), nop_i(), br_indirect(2)),
        (iva + IA64_ALT_ITLB_VECTOR, 0x10, nop_m(), nop_i(),
         br_cond(iva + IA64_ALT_ITLB_VECTOR, iva + IA64_ALT_ITLB_VECTOR)),
    ])
    run_program(qemu, bundles, entry=0x100000, expected={
        "ip": iva + IA64_ALT_ITLB_VECTOR,
        "exception": IA64_EXCP_NONE,
        "r14": 1,
    }, name=name, timeout=5.0)


def test_ptc_l_stops_translated_code_4k(qemu):
    _itc_i_purge_stops_translated_code_test(
        qemu, "ptc_l_stops_translated_code_4k", ptc_l(2, 8), 12)


def test_ptc_l_stops_translated_code_16m(qemu):
    _itc_i_purge_stops_translated_code_test(
        qemu, "ptc_l_stops_translated_code_16m", ptc_l(2, 8), 24)


def test_ptc_g_stops_translated_code_16m(qemu):
    _itc_i_purge_stops_translated_code_test(
        qemu, "ptc_g_stops_translated_code_16m", ptc_g(2, 8), 24)


def test_exit_to_other_page_follows_new_translation(qemu):
    """
    A direct branch to a page that an ITC entry maps, taken three times
    before and three times after the page is purged and mapped to other
    memory.  The code at the new address adds 0x10 where the old adds 1.
    """
    start = 0xf00000
    target = 0x01000000
    old_pa, new_pa = 0x05000000, 0x05010000
    loop = start + 0x100
    end = start + 0x200
    bundles = [
        (start, *movl_mlx(4, DTR_PTE_WB)),
        (start + 0x10, 0x00, mov_m_gr_cr(0, 20), adds(7, 24 << 2, 0),
         adds(5, 0, 0)),
        (start + 0x20, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (start + 0x30, 0x00, itr_i(5, 4), nop_i(), nop_i()),
        (start + 0x40, 0x01, srlz_i(), nop_i(), nop_i()),
        (start + 0x50, *movl_mlx(2, target)),
        (start + 0x60, *movl_mlx(4, old_pa | DTR_PTE_WB)),
        (start + 0x70, *movl_mlx(15, IA64_PSR_IT)),
        (start + 0x80, *movl_mlx(11, start + 0xb0)),
        *rfi_to_gr(start + 0x90, 15, 11),
        # Map the target page with the PTE in r4.
        (start + 0xb0, 0x01, mov_m_gr_cr(2, 20), adds(8, 13 << 2, 0),
         adds(9, 0, 0)),
        (start + 0xc0, 0x01, mov_m_gr_cr(8, 21), nop_i(), nop_i()),
        (start + 0xd0, 0x01, itc_i(4), nop_i(), nop_i()),
        (start + 0xe0, 0x01, srlz_i(), nop_i(), nop_i()),
        (start + 0xf0, 0x01, adds(12, 1, 12), nop_i(), nop_i()),
        (loop, 0x10, nop_m(), nop_i(), br_cond(loop, target)),
        (loop + 0x10, 0x01, adds(9, 1, 9), nop_i(), nop_i()),
        (loop + 0x20, 0x01, cmp_eq_imm(6, 7, 3, 9),
         cmp_eq_imm(8, 0, 2, 12), nop_i()),
        (loop + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(loop + 0x30, loop, qp=7)),
        (loop + 0x40, 0x10, nop_m(), nop_i(),
         br_cond(loop + 0x40, end, qp=8)),
        (loop + 0x50, 0x01, ptc_l(2, 8), nop_i(), nop_i()),
        (loop + 0x60, 0x01, srlz_i(), nop_i(), nop_i()),
        (loop + 0x70, *movl_mlx(4, new_pa | DTR_PTE_WB)),
        (loop + 0x80, 0x10, nop_m(), nop_i(),
         br_cond(loop + 0x80, start + 0xb0)),
        (end, 0x10, nop_m(), nop_i(), br_cond(end, end)),
        (old_pa, 0x10, nop_m(), adds(14, 1, 14),
         br_cond(target, loop + 0x10)),
        (new_pa, 0x10, nop_m(), adds(14, 0x10, 14),
         br_cond(target, loop + 0x10)),
    ]
    run_program(qemu, bundles, entry=start, expected={
        "ip": end,
        "exception": IA64_EXCP_NONE,
        "r12": 2,
        "r14": 0x33,
    }, name="exit_to_other_page_follows_new_translation", timeout=5.0)


def _mixed_page_itc_test(qemu, name, first, second, expect_fault):
    """
    Insert data translations of different page sizes over one VA and load
    through it after each.  An insertion must purge every overlapping TC entry
    of any size (SDM Vol 2, Translation Cache): a larger page over smaller
    ones, or a smaller page inside a larger one, after which the rest of the
    larger page misses (a Data Nested TLB fault with PSR.ic clear).
    first and second are (page shift, physical address) pairs.
    """
    va = 0x08000000
    iva = 0x200000
    value_a = 0x1122334455667788
    value_b = 0x8877665544332211
    cursor = 0x100000
    bundles = [
        (cursor, *movl_mlx(3, iva)),
        (cursor + 0x10, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
        (cursor + 0x20, 0x01, srlz_i(), nop_i(), nop_i()),
        (cursor + 0x30, *movl_mlx(2, va)),
    ]
    cursor += 0x40

    def append_itc(page_shift, pa, insert_va):
        nonlocal cursor

        bundles.extend([
            (cursor, *movl_mlx(18, pa | DTR_PTE_WB)),
            (cursor + 0x10, *movl_mlx(19, insert_va)),
            (cursor + 0x20, 0x00, mov_m_gr_cr(19, 20),
             adds(7, page_shift << 2, 0), nop_i()),
            (cursor + 0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (cursor + 0x40, 0x00, itc_d(18), nop_i(), nop_i()),
        ])
        cursor += 0x50

    def append_load(reg):
        nonlocal cursor

        for slot0 in (ssm(IA64_PSR_DT), srlz_d(), ld8(reg, 2),
                      rsm(IA64_PSR_DT), srlz_d()):
            bundles.append((cursor, 0x01, slot0, nop_i(), nop_i()))
            cursor += 0x10

    first_shift, first_pa = first
    second_shift, second_pa = second
    append_itc(first_shift, first_pa, va)
    if first_shift < second_shift:
        # A second small entry inside the coming large page.
        append_itc(first_shift, first_pa, va + (1 << first_shift))
    append_load(30)
    append_itc(second_shift, second_pa,
               va + (2 << second_shift if second_shift < first_shift else 0))
    append_load(31)
    bundles.extend([
        (cursor, 0x10, nop_m(), nop_i(), br_cond(cursor, cursor)),
        (iva + IA64_DATA_NESTED_TLB_VECTOR, 0x00, nop_m(), nop_i(),
         nop_i()),
        (iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10,
                 iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
        raw_bundle(first_pa, value_a, ~value_a & UINT64_MAX),
        raw_bundle(second_pa, value_b, ~value_b & UINT64_MAX),
    ])
    expected = {
        "exception": IA64_EXCP_NONE,
        "r30": value_a,
        "r31": 0 if expect_fault else value_b,
    }
    if expect_fault:
        expected["ip"] = iva + IA64_DATA_NESTED_TLB_VECTOR + 0x10
    else:
        expected["ip"] = cursor
    run_program(qemu, bundles, entry=0x100000, expected=expected, name=name,
                timeout=5.0)


def test_itc_d_64k_page_purges_4k_entries_inside(qemu):
    _mixed_page_itc_test(qemu, "itc_d_64k_page_purges_4k_entries_inside",
                         (12, 0x05000000), (16, 0x06000000), False)


def test_itc_d_16m_page_purges_4k_entries_inside(qemu):
    _mixed_page_itc_test(qemu, "itc_d_16m_page_purges_4k_entries_inside",
                         (12, 0x05000000), (24, 0x06000000), False)


def test_itc_d_4k_page_purges_containing_64k_entry(qemu):
    _mixed_page_itc_test(qemu, "itc_d_4k_page_purges_containing_64k_entry",
                         (16, 0x05000000), (12, 0x06000000), True)


def test_itr_d_all_tr_slots_survive_tc_churn(qemu):
    page_shift = 14
    page_size = 1 << page_shift
    tr_va_base = 0x01000000
    tr_pa_base = 0x02000000
    tc_va_base = 0x10000000
    target_tc_va = tc_va_base - page_size
    target_tc_pa_a = 0x04000000
    target_tc_pa_b = target_tc_pa_a + page_size
    target_tc_value_a = 0x0123456789abcdef
    target_tc_value_b = 0xfedcba9876543210
    tc_fill_count = IA64_TLB_MAX + IA64_TR_COUNT
    cursor = 0x10
    bundles = []
    data_bundles = []
    mappings = []

    for slot in range(IA64_TR_COUNT):
        va = tr_va_base + slot * page_size
        pa = tr_pa_base + slot * page_size
        value = 0xa5a5000000000000 | (slot << 8) | (slot ^ 0x5a)

        mappings.append((va, value))
        data_bundles.append(raw_bundle(pa, value, ~value))
        bundles.extend(dtr_setup_bundles(
            cursor, va, pa, page_shift=page_shift, slot=slot))
        cursor += 0x60

    bundles.extend([
        (cursor, 0x00, srlz_d(), nop_i(), nop_i()),
        (cursor + 0x10, 0x00, ssm(1 << 17), adds(31, 0, 0), nop_i()),
        (cursor + 0x20, 0x00, srlz_d(), nop_i(), nop_i()),
    ])
    cursor += 0x30

    def append_mapping_checks():
        nonlocal cursor

        for va, value in mappings:
            bundles.extend([
                (cursor, *movl_mlx(2, va)),
                (cursor + 0x10, *movl_mlx(4, value)),
                (cursor + 0x20, 0x01, ld8(3, 2), nop_i(), nop_i()),
                (cursor + 0x30, 0x01, nop_m(), nop_i(),
                 sub_reg(3, 3, 4)),
                (cursor + 0x40, 0x01, nop_m(), or_reg(31, 31, 3),
                 nop_i()),
            ])
            cursor += 0x50

    # Warm the translated host cache as well as checking the model entries.
    append_mapping_checks()

    tc_pte = target_tc_pa_a | DTR_PTE_WB
    bundles.extend([
        (cursor, *movl_mlx(18, tc_pte)),
        (cursor + 0x10, 0x00, adds(7, page_shift << 2, 0), nop_i(),
         nop_i()),
        (cursor + 0x20, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
    ])
    cursor += 0x30

    # Keep one ordinary TC alongside every DTR and warm its translated
    # host entry before the replacement churn.  The later refill must not
    # retain this first physical mapping.
    bundles.extend([
        (cursor, *movl_mlx(19, target_tc_va)),
        (cursor + 0x10, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (cursor + 0x20, 0x00, itc_d(18), nop_i(), nop_i()),
        (cursor + 0x30, *movl_mlx(2, target_tc_va)),
        (cursor + 0x40, 0x00, ld8(12, 2), nop_i(), nop_i()),
    ])
    cursor += 0x50

    # The DTRs share the TLB array with the TC, so IA64_TR_COUNT
    # pinned entries leave IA64_TLB_MAX minus that many ordinary data-TC
    # slots.  Insert enough unique translations to fill those slots and
    # rotate through replacement.
    for index in range(tc_fill_count):
        va = tc_va_base + index * page_size
        bundles.extend([
            (cursor, *movl_mlx(19, va)),
            (cursor + 0x10, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
            (cursor + 0x20, 0x00, itc_d(18), nop_i(), nop_i()),
        ])
        cursor += 0x30

    bundles.extend([
        (cursor, *movl_mlx(18, target_tc_pa_b | DTR_PTE_WB)),
        (cursor + 0x10, *movl_mlx(19, target_tc_va)),
        (cursor + 0x20, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (cursor + 0x30, 0x00, itc_d(18), nop_i(), nop_i()),
        (cursor + 0x40, 0x00, ld8(13, 2), nop_i(), nop_i()),
    ])
    cursor += 0x50

    bundles.append((cursor, 0x00, srlz_d(), nop_i(), nop_i()))
    cursor += 0x10
    append_mapping_checks()
    terminal_ip = cursor
    bundles.extend([
        (terminal_ip, 0x10, nop_m(), nop_i(),
         br_cond(terminal_ip, terminal_ip)),
        *data_bundles,
        raw_bundle(target_tc_pa_a, target_tc_value_a,
                   ~target_tc_value_a & UINT64_MAX),
        raw_bundle(target_tc_pa_b, target_tc_value_b,
                   ~target_tc_value_b & UINT64_MAX),
    ])

    run_program(qemu, bundles, entry=0x10, expected={
        "ip": terminal_ip,
        "exception": IA64_EXCP_NONE,
        "r31": 0,
        "r12": target_tc_value_a,
        "r13": target_tc_value_b,
    }, name="itr_d_all_tr_slots_survive_tc_churn", timeout=5.0)

test_itc_d_preserves_24bit_key = require_registers(
    "itc_d_preserves_24bit_key", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, *movl_mlx(7, (0x12345 << 8) | LOW_VECTOR_ITIR)),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, 0x00, tak(31, 19), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r31": 0x12345 << 8,
    }, entry=0x10)

# A 4 GiB (2**32) page is an architected insertable page size, so itc.d/itr.d
# with ITIR.ps == 32 completes without a Reserved Register/Field fault and
# execution falls through to the terminal spin loop.
test_itc_d_4g_page_size_is_insertable = require_registers(
    "itc_d_4g_page_size_is_insertable", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, adds(7, 32 << 2, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {"ip": 0x70}, entry=0x10)

test_itr_d_4g_page_size_is_insertable = require_registers(
    "itr_d_4g_page_size_is_insertable", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, adds(7, 32 << 2, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), adds(5, 5, 0), nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {"ip": 0x70}, entry=0x10)

test_itc_d_present_reserved_pte_field_fault = \
    require_uncollected_reserved_field(
    "itc_d_present_reserved_pte_field_fault", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | (1 << 1))),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
    ], fault_ip=0x60, fault_imm=itc_d(18), entry=0x10)

test_itc_d_present_reserved_itir_field_fault = \
    require_uncollected_reserved_field(
    "itc_d_present_reserved_itir_field_fault", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, *movl_mlx(7, LOW_VECTOR_ITIR | (1 << 63))),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
    ], fault_ip=0x60, fault_imm=itc_d(18), entry=0x10)

test_itc_d_present_reserved_ma_field_fault = \
    require_uncollected_reserved_field(
    "itc_d_present_reserved_ma_field_fault", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | (1 << 2))),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
    ], fault_ip=0x60, fault_imm=itc_d(18), entry=0x10)

test_itc_i_present_reserved_pte_field_fault = \
    require_uncollected_reserved_field(
    "itc_i_present_reserved_pte_field_fault", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | (1 << 1))),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_i(18), nop_i(), nop_i()),
    ], fault_ip=0x60, fault_imm=itc_i(18), entry=0x10)

test_itc_d_not_present_rejects_low_itir_reserved_field = \
    require_uncollected_reserved_field(
    "itc_d_not_present_rejects_low_itir_reserved_field", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~1)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR | 1, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
    ], fault_ip=0x60, fault_imm=itc_d(18), entry=0x10)

test_itc_d_not_present_raises_page_fault = require_registers(
    "itc_d_not_present_raises_page_fault", [
        (0x10, *movl_mlx(2, 0xa000000000000430)),
        (0x20, *movl_mlx(18, 0x0010000004000660)),
        (0x30, *movl_mlx(7, LOW_VECTOR_ITIR | (1 << 63))),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x80, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x80, 0x90)),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR,
                 IA64_PAGE_NOT_PRESENT_VECTOR)),
    ], {
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_R,
    }, entry=0x10)

test_tak_key_one_is_distinct_from_miss = require_registers(
    "tak_key_one_is_distinct_from_miss", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, *movl_mlx(7, (1 << 8) | LOW_VECTOR_ITIR)),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, 0x00, tak(30, 19), nop_i(), nop_i()),
        (0x90, *movl_mlx(20, HIGH_TR_BASE + 0x40000)),
        (0xa0, 0x00, tak(31, 20), nop_i(), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r30": 0x100,
        "r31": 1,
    }, entry=0x10)

test_tak_not_present_dtlb_returns_one = require_registers(
    "tak_not_present_dtlb_returns_one", [
        (0x10, *movl_mlx(18, 0x0010000004000660)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
        (0x30, *movl_mlx(7, (0x12345 << 8) | LOW_VECTOR_ITIR)),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, 0x00, tak(31, 19), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r31": 1,
    }, entry=0x10)

test_tak_unimplemented_va_does_not_alias_short_vhpt = require_registers(
    "tak_unimplemented_va_does_not_alias_short_vhpt", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000661)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0), nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0), nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(), nop_i()),
        (0xe0, *movl_mlx(2, 0xa008000000000430)),
        (0xf0, 0x00, ssm(1 << 17), nop_i(), nop_i()),
        (0x100, 0x00, tak(31, 2), nop_i(), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0x110)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r31": 1,
    }, entry=0x10, cpu="montecito")

test_mov_cr_ifa_uda_merced = require_exception(
    "mov_cr_ifa_uda_merced", [
        # PSR.ic clear so the write reaches the IFA check, not the ic+16..25
        # Illegal-Operation guard.  1<<51 is above Merced's implemented VA.
        (0x10, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, *movl_mlx(16, 1 << 51)),
        (0x40, 0x00, mov_m_gr_cr(16, 20), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], IA64_EXCP_UNIMPL_DATA_ADDR, fault_ip=0x40, cpu="merced")

test_itr_d_not_present_raises_page_fault = require_registers(
    "itr_d_not_present_raises_page_fault", [
        (0x10, *movl_mlx(2, 0xa000000000000430)),
        (0x20, *movl_mlx(18, 0x0010000004000660)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x80, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x80, 0x90)),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR,
                 IA64_PAGE_NOT_PRESENT_VECTOR)),
    ], {
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_R,
    }, entry=0x10)

test_itc_d_clear_accessed_raises_data_access_bit = require_registers(
    "itc_d_clear_accessed_raises_data_access_bit", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x80, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x80, 0x90)),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_DATA_ACCESS_BIT_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DATA_ACCESS_BIT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_BIT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_ACCESS_BIT_VECTOR + 0x20,
                 IA64_DATA_ACCESS_BIT_VECTOR + 0x20)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_ACCESS_BIT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x9000,
        "r31": IA64_ISR_R,
    }, entry=0x10)

test_itc_d_clear_dirty_raises_dirty_bit = require_registers(
    "itc_d_clear_dirty_raises_dirty_bit", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_DIRTY)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(29, 0x1122334455667788)),
        (0x80, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x90, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x90, 0xa0)),
        (0xa0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xb0, 0x00, st8(2, 29), nop_i(),
         nop_i()),
        (IA64_DATA_DIRTY_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_DIRTY_VECTOR + 0x20,
                 IA64_DATA_DIRTY_VECTOR + 0x20)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_DIRTY_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x9000,
        "r31": IA64_ISR_W,
    }, entry=0x10)

test_itc_d_clean_page_read_fill_store_raises_dirty_bit = require_registers(
    "itc_d_clean_page_read_fill_store_raises_dirty_bit", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, 0x0010000004009661 & ~PTE_DIRTY)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x80, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x80, 0x90)),
        (0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xa0, 0x00, ld8(28, 2), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(29, 0x1122334455667788)),
        (0xc0, 0x00, st8(2, 29), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (IA64_DATA_DIRTY_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_DIRTY_VECTOR + 0x20,
                 IA64_DATA_DIRTY_VECTOR + 0x20)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_DIRTY_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r28": ITC_DATA_LOW,
        "r30": 0x9000,
        "r31": IA64_ISR_W,
    }, entry=0x10)

test_data_dirty_rfi_retries_word_store_once = require_registers(
    "data_dirty_rfi_retries_word_store_once", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18,
                         0x0010000004009661 & ~PTE_DIRTY)),
        (0x30, *movl_mlx(23, 0x0010000004009661)),
        (0x40, *movl_mlx(29, 0x1234)),
        (0x50, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_gr_cr(2, 20), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x90, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0xa0, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0xb0, 0x08, st2(2, 29), adds(16, 1, 16),
         adds(17, 1, 17)),
        (0xc0, 0x00, ld2(31, 2), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (IA64_DATA_DIRTY_VECTOR, 0x00, mov_m_gr_cr(7, 21),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x10, 0x00, itc_d(23),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x20, 0x00, nop_m(),
         adds(30, 1, 30), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x30, 0x10, nop_m(), nop_i(), rfi_b()),
        ITC_DATA_BUNDLE,
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r16": 1,
        "r17": 1,
        "r30": 1,
        "r31": 0x1234,
    }, entry=0x10)

test_data_dirty_rfi_preserves_bank1_word_store = require_registers(
    "data_dirty_rfi_preserves_bank1_word_store", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18,
                         0x0010000004009661 & ~PTE_DIRTY)),
        (0x30, 0x00, adds(6, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(6, 21), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x70, *movl_mlx(7, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_BN)),
        (0x80, 0x10, nop_m(), nop_i(), bsw1()),
        (0x90, 0x08, mov_gr_psr_full(7), srlz_d(), nop_i()),
        (0xa0, 0x00, nop_m(), adds(22, 0, 2),
         adds(19, 0x1234, 0)),
        (0xb0, 0x08, st2(22, 19), adds(10, 1, 10), nop_i()),
        (0xc0, 0x00, ld2(8, 2), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (IA64_DATA_DIRTY_VECTOR, *movl_mlx(18, 0x0010000004009661)),
        (IA64_DATA_DIRTY_VECTOR + 0x10, 0x00, mov_m_gr_cr(6, 21),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x20, 0x00, itc_d(18),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x30, 0x00, nop_m(),
         adds(19, 0x55, 0), adds(22, 0x66, 0)),
        (IA64_DATA_DIRTY_VECTOR + 0x40, 0x00, nop_m(),
         adds(9, 1, 9), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(), rfi_b()),
        ITC_DATA_BUNDLE,
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "psr": IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_BN,
        "r8": 0x1234,
        "r9": 1,
        "r10": 1,
        "r19": 0x1234,
        "r22": 0x9000,
    }, entry=0x10)

# A store to a page with both A and D clear reports the Data Dirty Bit
# fault: it outranks the Data Access Bit fault, which is what lets one
# handler set both bits instead of faulting twice.
test_itc_d_clear_accessed_store_precedes_access_bit = require_registers(
    "itc_d_clear_accessed_store_precedes_access_bit", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE &
                         ~(PTE_ACCESSED | PTE_DIRTY))),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(29, 0x1122334455667788)),
        (0x80, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x90, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x90, 0xa0)),
        (0xa0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xb0, 0x00, st8(2, 29), nop_i(),
         nop_i()),
        (IA64_DATA_DIRTY_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_DATA_DIRTY_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_DIRTY_VECTOR + 0x20,
                 IA64_DATA_DIRTY_VECTOR + 0x20)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_DIRTY_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x9000,
        "r31": IA64_ISR_W,
    }, entry=0x10)

test_itc_d_psr_da_suppresses_one_data_access_bit = require_registers(
    "itc_d_psr_da_suppresses_one_data_access_bit", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 38))),
        (0x80, *movl_mlx(20, 0x100)),
        (0x90, 0x00, mov_m_gr_cr(19, 16), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x100, 0x00, ld8(28, 2), nop_i(),
         nop_i()),
        (0x110, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_DATA_ACCESS_BIT_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DATA_ACCESS_BIT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_BIT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_ACCESS_BIT_VECTOR + 0x20,
                 IA64_DATA_ACCESS_BIT_VECTOR + 0x20)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_ACCESS_BIT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r28": 0,
        "r30": 0x9000,
        "r31": IA64_ISR_R,
    }, entry=0x10)

test_itc_d_data_key_miss_raises_key_vector = require_registers(
    "itc_d_data_key_miss_raises_key_vector", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(20, 0x123456789abc0000)),
        (0x60, 0x00, mov_rr_write(16, 0), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x90, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(20, 25), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(19, KEY_TEST_PSR)),
        (0xc0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xc0, 0xd0)),
        (0xd0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xe0, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x20, 0x00, mov_m_cr_gr(28, 21),
         nop_i(), nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x30, 0x00, mov_m_cr_gr(27, 25),
         nop_i(), nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_KEY_MISS_VECTOR + 0x40,
                 IA64_DATA_KEY_MISS_VECTOR + 0x40)),
    ], {
        "ip": IA64_DATA_KEY_MISS_VECTOR + 0x40,
        "exception": IA64_EXCP_NONE,
        "r30": KEY_TEST_VA,
        "r31": IA64_ISR_R,
        "r28": KEY_TEST_RR,
        "r27": 0x123456789abc0000,
    }, entry=0x10)

test_itc_d_key_permission_store_raises_permission_vector = require_registers(
    "itc_d_key_permission_store_raises_permission_vector", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(4, KEY_TEST_PKR | IA64_PKR_WD)),
        (0x60, 0x00, mov_rr_write(16, 0), adds(3, 0, 0),
         nop_i()),
        (0x70, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(29, 0x1122334455667788)),
        (0xc0, *movl_mlx(19, KEY_TEST_PSR)),
        (0xd0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xd0, 0xe0)),
        (0xe0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xf0, 0x00, st8(2, 29), nop_i(),
         nop_i()),
        (IA64_KEY_PERMISSION_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x20, 0x00, mov_m_cr_gr(28, 21),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_KEY_PERMISSION_VECTOR + 0x30,
                 IA64_KEY_PERMISSION_VECTOR + 0x30)),
    ], {
        "ip": IA64_KEY_PERMISSION_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r30": KEY_TEST_VA,
        "r31": IA64_ISR_W,
        "r28": KEY_TEST_RR,
    }, entry=0x10)

# The TB at 0xb0 runs twice with the same key (PSR.ic, entered by a branch):
# mov psr.l sets PSR.dt to 1, then to 0, and its srlz.d leaves the TB.  The
# load after it must use the new PSR.dt each time, so that exit cannot keep
# a link to the TB chosen on the first pass.
SRLZ_DT_SWITCH_VIRT = bundle_words(0x00, 0x1111, 0, 0)[0]
SRLZ_DT_SWITCH_PHYS = bundle_words(0x00, 0x2222, 0, 0)[0]
test_srlz_d_after_mov_psr_rechooses_next_tb = require_registers(
    "srlz_d_after_mov_psr_rechooses_next_tb", [
        *dtr_setup_bundles(0x10, 0x0, 0x400000),
        (0x70, *movl_mlx(6, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, *movl_mlx(3, IA64_PSR_IC)),
        (0x90, 0x00, adds(11, 0, 0), addl(4, 0x9000, 0), adds(2, 0, 6)),
        (0xa0, 0x18, mov_gr_psr_full(3), srlz_d(), br_cond(0xa0, 0xb0)),
        (0xb0, 0x08, mov_gr_psr_full(2), srlz_d(), nop_i()),
        (0xc0, 0x00, ld8(5, 4), nop_i(), nop_i()),
        (0xd0, 0x00, nop_m(), cmp_eq_imm(6, 7, 0, 11), nop_i()),
        (0xe0, 0x00, adds(7, 0, 5, qp=6), adds(2, 0, 3, qp=6),
         adds(11, 1, 0, qp=6)),
        (0xf0, 0x08, mov_gr_psr_full(3, qp=6), srlz_d(), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(), br_cond(0x100, 0xb0, qp=6)),
        (0x110, 0x00, adds(8, 0, 5), nop_i(), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
        (0x9000, 0x00, 0x2222, 0, 0),
        (0x409000, 0x00, 0x1111, 0, 0),
    ], {
        "ip": 0x120,
        "r7": SRLZ_DT_SWITCH_VIRT,
        "r8": SRLZ_DT_SWITCH_PHYS,
    }, entry=0x10)

# As above, but mov psr.l ends its own bundle (and TB) and srlz.d runs in the
# next TB.  The mov psr.l exit must not link either: a TB entered through a
# stale link would keep the first pass's PSR.dt past the srlz.d.
test_srlz_d_after_mov_psr_bundle_rechooses_next_tb = require_registers(
    "srlz_d_after_mov_psr_bundle_rechooses_next_tb", [
        *dtr_setup_bundles(0x10, 0x0, 0x400000),
        (0x70, *movl_mlx(6, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, *movl_mlx(3, IA64_PSR_IC)),
        (0x90, 0x00, adds(11, 0, 0), addl(4, 0x9000, 0), adds(2, 0, 6)),
        (0xa0, 0x18, mov_gr_psr_full(3), srlz_d(), br_cond(0xa0, 0xb0)),
        (0xb0, 0x01, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xc0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xd0, 0x00, ld8(5, 4), nop_i(), nop_i()),
        (0xe0, 0x00, nop_m(), cmp_eq_imm(6, 7, 0, 11), nop_i()),
        (0xf0, 0x00, adds(7, 0, 5, qp=6), adds(2, 0, 3, qp=6),
         adds(11, 1, 0, qp=6)),
        (0x100, 0x18, mov_gr_psr_full(3, qp=6), srlz_d(),
         br_cond(0x100, 0xb0, qp=6)),
        (0x110, 0x00, adds(8, 0, 5), nop_i(), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
        (0x9000, 0x00, 0x2222, 0, 0),
        (0x409000, 0x00, 0x1111, 0, 0),
    ], {
        "ip": 0x120,
        "r7": SRLZ_DT_SWITCH_VIRT,
        "r8": SRLZ_DT_SWITCH_PHYS,
    }, entry=0x10)

test_itc_d_key_write_disable_survives_load_fill = require_registers(
    "itc_d_key_write_disable_survives_load_fill", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(4, KEY_TEST_PKR | IA64_PKR_WD)),
        (0x60, 0x00, mov_rr_write(16, 0), adds(3, 0, 0),
         nop_i()),
        (0x70, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(29, 0x1122334455667788)),
        (0xc0, *movl_mlx(19, KEY_TEST_PSR)),
        (0xd0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xd0, 0xe0)),
        (0xe0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xf0, 0x00, ld8(5, 2), nop_i(),
         nop_i()),
        (0x100, 0x00, st8(2, 29), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
        (IA64_KEY_PERMISSION_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x20, 0x00, mov_m_cr_gr(28, 21),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_KEY_PERMISSION_VECTOR + 0x30,
                 IA64_KEY_PERMISSION_VECTOR + 0x30)),
    ], {
        "ip": IA64_KEY_PERMISSION_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r30": KEY_TEST_VA,
        "r31": IA64_ISR_W,
        "r28": KEY_TEST_RR,
    }, entry=0x10)

test_itc_d_key_read_disable_survives_store_fill = require_registers(
    "itc_d_key_read_disable_survives_store_fill", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(4, KEY_TEST_PKR | IA64_PKR_RD)),
        (0x60, 0x00, mov_rr_write(16, 0), adds(3, 0, 0),
         nop_i()),
        (0x70, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(29, 0x1122334455667788)),
        (0xc0, *movl_mlx(19, KEY_TEST_PSR)),
        (0xd0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xd0, 0xe0)),
        (0xe0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xf0, 0x00, st8(2, 29), nop_i(),
         nop_i()),
        (0x100, 0x00, ld8(5, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
        (IA64_KEY_PERMISSION_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x20, 0x00, mov_m_cr_gr(28, 21),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_KEY_PERMISSION_VECTOR + 0x30,
                 IA64_KEY_PERMISSION_VECTOR + 0x30)),
    ], {
        "ip": IA64_KEY_PERMISSION_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r30": KEY_TEST_VA,
        "r31": IA64_ISR_R,
        "r28": KEY_TEST_RR,
    }, entry=0x10)

test_itc_d_key_read_disable_faults_cmpxchg = require_registers(
    "itc_d_key_read_disable_faults_cmpxchg", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(4, KEY_TEST_PKR | IA64_PKR_RD)),
        (0x60, 0x00, mov_rr_write(16, 0), adds(3, 0, 0),
         nop_i()),
        (0x70, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(29, 0x1122334455667788)),
        (0xc0, *movl_mlx(19, KEY_TEST_PSR)),
        (0xd0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xd0, 0xe0)),
        (0xe0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xf0, 0x00, st8(2, 29), nop_i(),
         nop_i()),
        (0x100, 0x00, cmpxchg_acq(3, 5, 2, 29), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
        (IA64_KEY_PERMISSION_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x20, 0x00, mov_m_cr_gr(28, 21),
         nop_i(), nop_i()),
        (IA64_KEY_PERMISSION_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_KEY_PERMISSION_VECTOR + 0x30,
                 IA64_KEY_PERMISSION_VECTOR + 0x30)),
    ], {
        "ip": IA64_KEY_PERMISSION_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r30": KEY_TEST_VA,
        "r31": IA64_ISR_R | IA64_ISR_W,
        "r28": KEY_TEST_RR,
    }, entry=0x10)

test_itc_d_matching_pkr_allows_keyed_load = require_registers(
    "itc_d_matching_pkr_allows_keyed_load", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, *movl_mlx(4, KEY_TEST_PKR)),
        (0x60, 0x00, mov_rr_write(16, 0), adds(3, 0, 0),
         nop_i()),
        (0x70, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(19, KEY_TEST_PSR)),
        (0xc0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xc0, 0xd0)),
        (0xd0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xe0, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        KEY_TEST_DATA_BUNDLE,
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        "r31": ITC_DATA_LOW,
    }, entry=0x10)

test_ssm_pk_invalidates_cached_keyless_access = require_registers(
    "ssm_pk_invalidates_cached_keyless_access", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, 0x00, mov_rr_write(16, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x90, 0x00, ssm(IA64_PSR_IC | IA64_PSR_DT), nop_i(),
         nop_i()),
        (0xa0, 0x00, ld8(28, 2), nop_i(),
         nop_i()),
        (0xb0, 0x00, ssm(IA64_PSR_PK), nop_i(),
         nop_i()),
        (0xc0, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (IA64_DATA_KEY_MISS_VECTOR, 0x00, nop_m(), adds(31, 0x74, 0),
         nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_KEY_MISS_VECTOR + 0x10,
                 IA64_DATA_KEY_MISS_VECTOR + 0x10)),
        KEY_TEST_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_KEY_MISS_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r28": ITC_DATA_LOW,
        "r31": 0x74,
    }, entry=0x10)

test_tpa_ignores_key_and_access_bit = require_registers(
    "tpa_ignores_key_and_access_bit", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, 0x00, mov_rr_write(16, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(19, KEY_TEST_PSR)),
        (0xa0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xa0, 0xb0)),
        (0xb0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xc0, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4001000,
    }, entry=0x10)

test_tpa_natpage_reports_nonaccess_without_read = require_registers(
    "tpa_natpage_reports_nonaccess_without_read", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_NATPAGE),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(2, HIGH_TR_BASE + 0x208)),
        (0xb0, 0x00, tpa(31, 2), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x20,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "fault_ip": 0xb0,
        "r30": HIGH_TR_BASE + 0x208,
        "r31": IA64_ISR_NA | 0x20,
    }, entry=0x10)

# The non-faulting probe forms evaluate the address with the architected
# tlb_grant_permission() function, which raises Key Miss faults like a
# normal reference; only permission failures report through GR r1.
test_probe_w_key_miss_raises_data_key_miss = require_registers(
    "probe_w_key_miss_raises_data_key_miss", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, 0x00, mov_rr_write(16, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(19, KEY_TEST_PSR)),
        (0xa0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xa0, 0xb0)),
        (0xb0, 0x00, srlz_d(), adds(31, 0x55, 0),
         nop_i()),
        (0xc0, 0x08, probe_w_imm(7, 2, 0), nop_i(),
         nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_DATA_KEY_MISS_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_KEY_MISS_VECTOR + 0x20,
                 IA64_DATA_KEY_MISS_VECTOR + 0x20)),
    ], {
        "ip": IA64_DATA_KEY_MISS_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": KEY_TEST_VA,
        "r31": IA64_ISR_NA | IA64_ISR_W | 2,
    }, entry=0x10)

test_itr_i_instruction_key_miss_raises_key_vector = require_registers(
    "itr_i_instruction_key_miss_raises_key_vector", [
        (0x10, *movl_mlx(16, KEY_TEST_RR)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(19, (1 << 13) | (1 << 36) | IA64_PSR_PK)),
        (0x50, 0x00, mov_rr_write(16, 17), nop_i(),
         nop_i()),
        (0x60, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x70, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20),
         nop_i()),
        (0x80, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(2, 0xa000000000000430)),
        (0xa0, *movl_mlx(7, KEY_TEST_ITIR)),
        (0xb0, 0x00, mov_m_gr_cr(7, 21), adds(6, 6, 0),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(2, 20), nop_i(),
         nop_i()),
        (0xd0, 0x00, itr_i(6, 18), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(4, IA64_PKR_VALID)),
        (0xf0, 0x00, adds(3, 0, 0), mov_br_gr(7, 2),
         nop_i()),
        (0x100, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        *rfi_to_gr(0x110, 19, 2),
        (0x4000000 + IA64_INST_KEY_MISS_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (0x4000000 + IA64_INST_KEY_MISS_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_INST_KEY_MISS_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(28, 21), nop_i(), nop_i()),
        (0x4000000 + IA64_INST_KEY_MISS_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_INST_KEY_MISS_VECTOR + 0x30,
                 IA64_INST_KEY_MISS_VECTOR + 0x30)),
    ], {
        "ip": IA64_INST_KEY_MISS_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_X,
        "r28": KEY_TEST_RR,
    }, entry=0x10)

test_itr_d_8k_translation_uses_unrounded_paddr = require_registers(
    "itr_d_8k_translation_uses_unrounded_paddr", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x2000)),
        (0x20, *movl_mlx(2, 0x4000430)),
        (0x30, *movl_mlx(3, 0x1111111111111111)),
        (0x40, *movl_mlx(4, 0x4002430)),
        (0x50, *movl_mlx(5, 0x2222222222222222)),
        (0x60, 0x00, st8(2, 3), nop_i(),
         nop_i()),
        (0x70, 0x00, st8(4, 5), nop_i(),
         nop_i()),
        (0x80, 0x00, adds(7, EIGHT_K_ITIR, 0), adds(6, 5, 0),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0xb0, 0x00, itr_d(6, 18), nop_i(),
         nop_i()),
        (0xc0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xd0, *movl_mlx(19, 1 << 17)),
        (0xe0, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0xf0, *movl_mlx(2, 0x430)),
        (0x100, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r31": 0x2222222222222222,
    }, entry=0x10)

test_itr_d_8k_odd_subpage_store_visible_across_call = require_registers(
    "itr_d_8k_odd_subpage_store_visible_across_call", [
        *dtr_setup_bundles(0x10, 0xe0000106014cdcf0, 0x4101cf0,
                           page_shift=13),
        (0x70, *movl_mlx(3, 0xe0000106014cdcf0)),
        (0x80, *movl_mlx(4, 0x1122334455667788)),
        (0x90, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0xa0, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xb0, 0x100)),
        (0x100, 0x00, ld8(31, 3), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r31": 0x1122334455667788,
    }, entry=0x10)

test_itc_d_virtual_stack_local_passed_as_high_sol_output = require_registers(
    "itc_d_virtual_stack_local_passed_as_high_sol_output", [
        (0x10, *movl_mlx(18, 0x001000000a096461)),
        (0x20, *movl_mlx(19, 0xe0000106014cdcf0)),
        (0x30, *movl_mlx(21, (1 << 8) | EIGHT_K_ITIR)),
        (0x40, 0x00, mov_rr_write(21, 19), nop_i(),
         nop_i()),
        (0x50, 0x08, mov_m_gr_cr(19, 20), mov_m_gr_cr(21, 21),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(12, 0xe0000106014cdcf0)),
        (0x80, 0x00, nop_m(), alloc(35, 4, 0, 0, 0),
         nop_i()),
        (0x90, *movl_mlx(32, 0x1ec50000)),
        (0xa0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xb0, 0x200)),
        (0x200, 0x00, alloc_m(41, 19, 11, 0, 0),
         adds(12, -16, 12), nop_i()),
        (0x210, 0x00, nop_m(), adds(14, 16, 12),
         nop_i()),
        (0x220, 0x00, st8(14, 32), adds(43, 16, 12),
         nop_i()),
        (0x230, 0x10, nop_m(), nop_i(),
         br_call(0, 0x230, 0x300)),
        (0x300, 0x00, alloc_m(36, 8, 7, 0, 0), nop_i(),
         nop_i()),
        (0x310, 0x00, ld8(8, 32), adds(9, 0, 32),
         nop_i()),
        (0x320, 0x10, nop_m(), nop_i(),
         br_cond(0x320, 0x320)),
    ], {
        "ip": 0x320,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1ec50000,
        "r9": 0xe0000106014cdcf0,
    }, entry=0x10)

test_itc_i_m_unit_decode = require_registers("itc_i_m_unit_decode", [
    (0x10, *movl_mlx(18, 0x0010000004000661)),
    (0x20, *movl_mlx(19, 1 << 36)),
    (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_m_gr_cr(0, 20), nop_i(),
     nop_i()),
    (0x60, 0x08, itc_i(18), addl(31, 0x8430, 0),
     nop_i()),
    *rfi_to_gr(0x70, 19, 31),
    (0x4008430, 0x10, nop_m(), adds(31, 0x7b, 0),
     br_cond(0x4008430, 0x8440)),
    (0x4008440, 0x10, nop_m(), nop_i(),
     br_cond(0x4008440, 0x8440)),
], {"ip": 0x8440, "exception": IA64_EXCP_NONE, "r31": 0x7b},
   entry=0x10)

test_itc_i_resumes_next_slot_after_tb_exit = require_registers(
    "itc_i_resumes_next_slot_after_tb_exit", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x50, 0x08, itc_i(18), adds(31, 1, 0),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r31": 1,
    }, entry=0x10)

test_ptc_g_source_purge_precedes_same_bundle_srlz_d = require_registers(
    "ptc_g_source_purge_precedes_same_bundle_srlz_d", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(20, 20), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, *movl_mlx(2, HIGH_TR_BASE + 0x9000)),
        (0x90, *movl_mlx(19, IA64_PSR_DT)),
        (0xa0, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        # Warm the source vCPU's data soft-TLB before the global purge.
        (0xb0, 0x00, ld8(30, 2), nop_i(), nop_i()),
        # MMI template 0x0a has a stop after slot 0.  The following srlz.d
        # is therefore a legal later instruction group in the same bundle.
        (0xc0, 0x08, ptc_g(20, 7), srlz_d(), nop_i()),
        (0xd0, 0x00, tak(31, 20), nop_i(), nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(), br_cond(0xe0, 0xe0)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": 0xe0,
        "exception": IA64_EXCP_NONE,
        "r30": ITC_DATA_LOW,
        # TAK returns one when the completed source purge removed the TC.
        "r31": 1,
    }, entry=0x10, alat=None, smp="2")

test_ptc_l_4g_page_size_is_purgeable = require_registers(
    "ptc_l_4g_page_size_is_purgeable", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(20, 0x9000)),
        (0x30, 0x00, adds(7, 0x38, 0), adds(24, 32 << 2, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(), nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x70, 0x08, nop_m(), ptc_l(20, 24), nop_i()),
        (0x80, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x90, *movl_mlx(22, IA64_PSR_IC | IA64_PSR_DT)),
        (0xa0, 0x00, mov_gr_psr_full(22), nop_i(), nop_i()),
        (0xb0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xc0, 0x00, ld8(29, 20), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x9000,
        "r31": IA64_ISR_R,
    }, entry=0x10)

PTC_SURVIVOR_BUNDLE = (0x4010000, 0x00, 0xfeedfacecafebeef, 0, 0)
PTC_SURVIVOR_LOW, _ = bundle_words(*PTC_SURVIVOR_BUNDLE[1:])

test_ptc_l_keeps_nonoverlapping_tc = require_registers(
    "ptc_l_keeps_nonoverlapping_tc", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(19, 0x4010661)),
        (0x30, *movl_mlx(20, 0x9000)),
        (0x40, *movl_mlx(21, 0x20000)),
        (0x50, 0x00, adds(7, 0x38, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(20, 20), nop_i(), nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
        (0xa0, 0x00, itc_d(19), nop_i(), nop_i()),
        (0xb0, 0x00, ssm(IA64_PSR_IC | IA64_PSR_DT), nop_i(), nop_i()),
        (0xc0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xd0, 0x00, ld8(28, 20), nop_i(), nop_i()),
        (0xe0, 0x08, nop_m(), ptc_l(20, 7), nop_i()),
        (0xf0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x100, 0x00, ld8(31, 21), nop_i(), nop_i()),
        (0x110, 0x00, ld8(29, 20), nop_i(), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (0x1000, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (0x1010, 0x10, nop_m(), nop_i(),
         br_cond(0x1010, 0x1010)),
        ITC_DATA_BUNDLE,
        PTC_SURVIVOR_BUNDLE,
    ], {
        "ip": 0x1010,
        "exception": IA64_EXCP_NONE,
        "r30": 0x9000,
        "r28": ITC_DATA_LOW,
        "r31": PTC_SURVIVOR_LOW,
    }, entry=0x10)

test_ptc_l_does_not_clear_local_alat = require_registers(
    "ptc_l_does_not_clear_local_alat", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(19, 0x9000)),
        (0x90, 0x00, adds(7, 0x38, 0), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0xc0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xd0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(22, (1 << 13) | (1 << 17))),
        (0xf0, 0x00, mov_gr_psr_full(22), nop_i(),
         nop_i()),
        (0x100, *movl_mlx(2, HIGH_TR_BASE + 0x9000)),
        (0x110, 0x00, ld8_a(31, 2), nop_i(),
         nop_i()),
        (0x120, *movl_mlx(31, 0x55)),
        (0x130, 0x00, ptc_l(19, 7), nop_i(),
         nop_i()),
        (0x140, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x150, 0x00, ld8_c_clr(31, 2), nop_i(),
         nop_i()),
        (0x160, 0x10, nop_m(), nop_i(),
         br_cond(0x160, 0x160)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": 0x160,
        "exception": IA64_EXCP_NONE,
        "r31": 0x55,
    }, entry=0x10)

test_ptr_i_preserves_non_overlapping_itr = require_registers(
    "ptr_i_preserves_non_overlapping_itr", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 36) | (1 << 44))),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), adds(5, 0, 0),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(3, 0x10000)),
        (0x80, 0x00, ptr_i(3, 7), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(20, HIGH_TR_BASE + 0x20000)),
        *rfi_to_gr(0xa0, 19, 20),
        (0x4000c00, 0x10, nop_m(), adds(31, 0x68, 0),
         br_cond(0x4000c00, 0x0c10)),
        (0x4000c10, 0x10, nop_m(), nop_i(),
         br_cond(0x4000c10, 0x0c10)),
    ], {
        "ip": 0x0c10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x68,
    }, entry=0x10)

test_ptr_i_purges_matching_itr_by_address = require_registers(
    "ptr_i_purges_matching_itr_by_address", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 36) | (1 << 44))),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), adds(5, 0, 0),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x10000)),
        (0x80, *movl_mlx(20, 0x10000)),
        (0x90, 0x00, mov_m_gr_cr(20, 20), adds(5, 5, 0),
         nop_i()),
        (0xa0, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(3, 0x10000)),
        (0xc0, 0x00, ptr_i(3, 7), nop_i(),
         nop_i()),
        (0xd0, 0x00, srlz_i(), nop_i(),
         nop_i()),
        *rfi_to_gr(0xe0, 19, 20),
        (0x4000c00, 0x10, nop_m(), adds(31, 0x69, 0),
         br_cond(0x4000c00, 0x0c10)),
        (0x4000c10, 0x10, nop_m(), nop_i(),
         br_cond(0x4000c10, 0x0c10)),
        (0x4010000, 0x10, nop_m(), adds(31, 0x44, 0),
         br_cond(0x4010000, 0x10000)),
    ], {
        "ip": 0x0c10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x69,
    }, entry=0x10)

test_ptr_alt_decode = require_registers("ptr_alt_decode", [
    (0x10, 0x00, adds(2, 0x10000, 0), adds(3, LOW_VECTOR_ITIR, 0),
     nop_i()),
    (0x20, 0x00, ptr_d_alt(2, 3), nop_i(),
     nop_i()),
    (0x30, 0x00, ptr_i_alt(2, 3), nop_i(),
     nop_i()),
    (0x40, 0x10, nop_m(), adds(31, 0x6a, 0),
     br_cond(0x40, 0x50)),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {
    "ip": 0x50,
    "exception": IA64_EXCP_NONE,
    "r31": 0x6a,
}, entry=0x10)

test_alt_itlb_when_vhpt_disabled = require_registers(
    "alt_itlb_when_vhpt_disabled", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 36) | (1 << 44))),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(20, HIGH_TR_BASE + 0x20000)),
        *rfi_to_gr(0x80, 19, 20),
        (0x4000c00, 0x10, nop_m(), adds(31, 0x7d, 0),
         br_cond(0x4000c00, 0x0c10)),
        (0x4000c10, 0x10, nop_m(), nop_i(),
         br_cond(0x4000c10, 0x0c10)),
    ], {
        "ip": 0x0c10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x7d,
    }, entry=0x10)

test_alt_dtlb_when_vhpt_disabled = require_registers(
    "alt_dtlb_when_vhpt_disabled", [
        (0x10, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 44))),
        (0x20, *movl_mlx(2, HIGH_TR_BASE + 0x20000)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x00, ld8(8, 2), nop_i(),
         nop_i()),
        (0x1000, 0x10, nop_m(), adds(31, 0x7e, 0),
         br_cond(0x1000, 0x1010)),
        (0x1010, 0x10, nop_m(), nop_i(),
         br_cond(0x1010, 0x1010)),
    ], {
        "ip": 0x1010,
        "exception": IA64_EXCP_NONE,
        "r31": 0x7e,
    }, entry=0x10)

test_alt_dtlb_preserves_iha = require_registers(
    "alt_dtlb_preserves_iha", [
        (0x10, *movl_mlx(16, 0x123456789abc0000)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 44))),
        (0x30, *movl_mlx(2, HIGH_TR_BASE + 0x21000)),
        (0x40, 0x00, mov_m_gr_cr(16, 25), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x60, 0x00, ld8(8, 2), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 25), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 20),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x123456789abc0000,
        "r31": HIGH_TR_BASE + 0x21000,
    }, entry=0x10)

test_alt_itlb_preserves_iha = require_registers(
    "alt_itlb_preserves_iha", [
        (0x10, *movl_mlx(16, 0x123456789abc0000)),
        (0x20, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x30, *movl_mlx(19, (1 << 13) | (1 << 36) | (1 << 44))),
        (0x40, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
         nop_i()),
        (0x70, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(20, HIGH_TR_BASE + 0x22000)),
        (0x90, 0x00, mov_m_gr_cr(16, 25), mov_br_gr(7, 20),
         nop_i()),
        *rfi_to_gr(0xa0, 19, 20),
        (0x4000c00, 0x00, mov_m_cr_gr(30, 25), nop_i(),
         nop_i()),
        (0x4000c10, 0x00, mov_m_cr_gr(31, 20), nop_i(),
         nop_i()),
        (0x4000c20, 0x10, nop_m(), nop_i(),
         br_cond(0x4000c20, 0x0c20)),
    ], {
        "ip": 0x0c20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x123456789abc0000,
        "r31": HIGH_TR_BASE + 0x22000,
    }, entry=0x10)

test_dtlb_miss_slot1_resumes_without_replaying_slot0 = require_registers(
    "dtlb_miss_slot1_resumes_without_replaying_slot0", [
        (0x10, *movl_mlx(2, HIGH_TR_BASE + 0x20000)),
        (0x20, *movl_mlx(4, 0x12345678)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x40, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x50, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x60, 0x08, adds(16, 1, 16), st8(2, 4),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x1000, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x1010, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x1020, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x1030, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r16": 1,
    }, entry=0x10)

test_dtlb_fault_itir_uses_region_rid = require_registers(
    "dtlb_fault_itir_uses_region_rid", [
        (0x10, *movl_mlx(17, 0xe000010000020000)),
        (0x20, *movl_mlx(18, (0x123 << 8) | (13 << 2))),
        (0x30, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x50, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x60, 0x00, ld8(8, 17), nop_i(),
         nop_i()),
        (0x1000, 0x10, mov_m_cr_gr(31, 21), nop_i(),
         br_cond(0x1000, 0x1010)),
        (0x1010, 0x10, nop_m(), nop_i(),
         br_cond(0x1010, 0x1010)),
    ], {
        "ip": 0x1010,
        "exception": IA64_EXCP_NONE,
        "r31": (0x123 << 8) | (13 << 2),
    }, entry=0x10)

test_alt_itlb_when_vhpt_ic_disabled = require_registers(
    "alt_itlb_when_vhpt_ic_disabled", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, HIGH_TR_BASE)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, (1 << 17) | (1 << 36) | (1 << 44))),
        (0x50, *movl_mlx(20, LOW_VECTOR_TR_PTE)),
        (0x60, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
         nop_i()),
        (0x90, 0x00, itr_i(5, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(20, HIGH_TR_BASE + 0x30000)),
        *rfi_to_gr(0xd0, 19, 20),
        (0x4000c00, 0x10, nop_m(), adds(31, 0x6c, 0),
         br_cond(0x4000c00, 0x0c10)),
        (0x4000c10, 0x10, nop_m(), nop_i(),
         br_cond(0x4000c10, 0x0c10)),
    ], {
        "ip": 0x0c10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x6c,
    }, entry=0x10)

test_data_nested_tlb_when_vhpt_ic_disabled = require_registers(
    "data_nested_tlb_when_vhpt_ic_disabled", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, HIGH_TR_BASE)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, (1 << 17) | (1 << 44))),
        (0x50, *movl_mlx(2, HIGH_TR_BASE + 0x40000)),
        (0x60, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x08, ld8(8, 2), nop_i(),
         nop_i()),
        (0x1400, 0x10, nop_m(), adds(31, 0x6e, 0),
         br_cond(0x1400, 0x1410)),
        (0x1410, 0x10, nop_m(), nop_i(),
         br_cond(0x1410, 0x1410)),
    ], {
        "ip": 0x1410,
        "exception": IA64_EXCP_NONE,
        "r31": 0x6e,
    }, entry=0x10)

test_ssm_ic_inflight_dtlb_sets_ni = require_registers(
    "ssm_ic_inflight_dtlb_sets_ni", [
        (0x10, *movl_mlx(2, HIGH_TR_BASE + 0x50000)),
        (0x20, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x40, 0x00, ssm(1 << 13), nop_i(),
         nop_i()),
        (0x50, 0x00, ld8(8, 2), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        (IA64_DATA_NESTED_TLB_VECTOR, 0x10, nop_m(), adds(30, 1, 0),
         br_cond(IA64_DATA_NESTED_TLB_VECTOR,
                 IA64_DATA_NESTED_TLB_VECTOR)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": IA64_ISR_R | IA64_ISR_NI,
    }, entry=0x10)

test_rsm_ic_inflight_dtlb_not_data_nested = require_registers(
    "rsm_ic_inflight_dtlb_not_data_nested", [
        (0x10, *movl_mlx(2, HIGH_TR_BASE + 0x60000)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x00, rsm(1 << 13), nop_i(),
         nop_i()),
        (0x60, 0x00, ld8(8, 2), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        (IA64_DATA_NESTED_TLB_VECTOR, 0x10, nop_m(), adds(30, 1, 0),
         br_cond(IA64_DATA_NESTED_TLB_VECTOR,
                 IA64_DATA_NESTED_TLB_VECTOR)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": IA64_ISR_R | IA64_ISR_NI,
    }, entry=0x10)

test_rsm_ic_serialized_data_nested_tlb = require_registers(
    "rsm_ic_serialized_data_nested_tlb", [
        (0x10, *movl_mlx(2, HIGH_TR_BASE + 0x70000)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x00, rsm(1 << 13), nop_i(),
         nop_i()),
        (0x60, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x70, 0x00, ld8(8, 2), nop_i(),
         nop_i()),
        (IA64_DATA_NESTED_TLB_VECTOR, 0x10, nop_m(), adds(31, 0x6f, 0),
         br_cond(IA64_DATA_NESTED_TLB_VECTOR,
                 IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
        (IA64_DATA_NESTED_TLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_NESTED_TLB_VECTOR + 0x10,
                 IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
    ], {
        "ip": IA64_DATA_NESTED_TLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x6f,
    }, entry=0x10)

test_exception_preserves_translation_bits = require_registers(
    "exception_preserves_translation_bits", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, *movl_mlx(19, (1 << 13) | (1 << 17) |
                         (1 << 27) | (1 << 36))),
        (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), adds(31, 0x80, 0),
         nop_i()),
        *rfi_to_gr(0x70, 19, 31),
        (0x4000080, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x4000000 + IA64_BREAK_VECTOR, 0x10, nop_m(), adds(31, 0x7c, 0),
         br_cond(IA64_BREAK_VECTOR, IA64_BREAK_VECTOR + 0x10)),
        (0x4000000 + IA64_BREAK_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x10,
                 IA64_BREAK_VECTOR + 0x10)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x7c,
        "psr": (1 << 17) | (1 << 27) | (1 << 36),
    }, entry=0x10)

test_tpa_indexed_decode = require_registers("tpa_indexed_decode", [
    (0x10, *movl_mlx(18, 0x0010000004000661)),
    (0x20, 0x00, adds(7, 0x68, 0), nop_i(),
     nop_i()),
    (0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_m_gr_cr(0, 20), adds(5, 5, 0),
     nop_i()),
    (0x50, 0x00, itr_d(5, 18), nop_i(),
     nop_i()),
    (0x60, 0x00, addl(2, 0x8430, 0), nop_i(),
     nop_i()),
    (0x70, 0x00, ssm(1 << 17), nop_i(),
     nop_i()),
    (0x80, 0x00, tpa(31, 2), nop_i(),
     nop_i()),
    (0x90, 0x10, nop_m(), nop_i(),
     br_cond(0x90, 0x90)),
], {"ip": 0x90, "exception": IA64_EXCP_NONE, "r31": 0x4008430}, entry=0x10)

test_itr_d_slot_uses_low_8_bits = require_registers(
    "itr_d_slot_uses_low_8_bits", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, *movl_mlx(5, 0x1234000000000005)),
        (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, addl(2, 0x8430, 0), nop_i(),
         nop_i()),
        (0x80, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x90, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4008430,
    }, entry=0x10)

# 245473-002 sec 4.7: the original Itanium has no 1 GB page.  An itc.d whose
# ITIR names one must be refused as a reserved field; Itanium 2 implements it
# (251110-003 table 6-1) and takes the same insertion without faulting.
ONE_GIGABYTE_ITIR = 30 << 2

# The insert runs with PSR.ic = 0, as itc requires, so the fault is not
# collected and stops at the faulting bundle.
ONE_GIGABYTE_ITC_PROGRAM = (
    (0x10, *movl_mlx(2, KEY_TEST_VA)),
    (0x20, *movl_mlx(16, KEY_TEST_RR)),
    (0x30, *movl_mlx(18, 0x0010000004000661)),
    (0x40, *movl_mlx(7, ONE_GIGABYTE_ITIR)),
    (0x50, 0x00, mov_rr_write(16, 0), nop_i(), nop_i()),
    (0x60, 0x00, srlz_d(), nop_i(), nop_i()),
    (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
    (0x80, 0x00, mov_m_gr_cr(2, 20), nop_i(), nop_i()),
    (0x90, 0x00, itc_d(18), nop_i(), nop_i()),
)

test_itc_d_merced_rejects_1gb_page = require_registers(
    "itc_d_merced_rejects_1gb_page", list(ONE_GIGABYTE_ITC_PROGRAM), {
        "ip": 0x90,
        "fault_ip": 0x90,
        "fault_imm": itc_d(18),
        "exception": IA64_EXCP_RESERVED_REG_FIELD,
        "fault_code": IA64_EXCP_RESERVED_REG_FIELD,
    }, entry=0x10, cpu="merced")

# 245318-001 sec 4.3.1 (p.4-26): a present translation whose PPN sets an
# unimplemented physical address bit makes itc and itr take an Unimplemented
# Data Address fault.  PPN{49:12} exceeds only Merced's 44 bits
# (245320-002 sec 3.2), so the same PTE inserts on Itanium 2.
MERCED_UNIMPLEMENTED_PPN_PTE = LOW_VECTOR_TR_PTE | (1 << IA64_MERCED_IMPL_PA_BITS)

UNIMPLEMENTED_PPN_ITC_PROGRAM = (
    (0x10, *movl_mlx(18, MERCED_UNIMPLEMENTED_PPN_PTE)),
    (0x20, *movl_mlx(19, HIGH_TR_BASE + 0x20000)),
    (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
    (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
    (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
    (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
)

# The insert runs with PSR.ic = 0, so the fault is not collected (ISR.ni).
UNIMPLEMENTED_PPN_HANDLER = (
    (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(9, 17), nop_i(), nop_i()),
    (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(10, 20),
     nop_i(), nop_i()),
    (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
     br_cond(IA64_GENERAL_VECTOR + 0x20, IA64_GENERAL_VECTOR + 0x20)),
)

UNIMPLEMENTED_PPN_FAULT_STATE = {
    "ip": IA64_GENERAL_VECTOR + 0x20,
    "exception": IA64_EXCP_NONE,
    "r9": IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_NI,
    "r10": HIGH_TR_BASE + 0x20000,
}

test_itc_d_merced_unimplemented_ppn_faults = require_registers(
    "itc_d_merced_unimplemented_ppn_faults", [
        *UNIMPLEMENTED_PPN_ITC_PROGRAM,
        *UNIMPLEMENTED_PPN_HANDLER,
    ], UNIMPLEMENTED_PPN_FAULT_STATE, entry=0x10, cpu="merced")

test_itr_d_merced_unimplemented_ppn_faults = require_registers(
    "itr_d_merced_unimplemented_ppn_faults", [
        *UNIMPLEMENTED_PPN_ITC_PROGRAM[:-1],
        (0x60, 0x00, adds(5, 5, 0), nop_i(), nop_i()),
        (0x70, 0x00, itr_d(5, 18), nop_i(), nop_i()),
        *UNIMPLEMENTED_PPN_HANDLER,
    ], UNIMPLEMENTED_PPN_FAULT_STATE, entry=0x10, cpu="merced")



# The purges and mov to IFA are not in the list of the non-access instructions
# (SDM Vol 2 5.5.2) either: ISR.na = 0.
def _merced_unimplemented_va_case(name, insn):
    return require_registers(name, [
        (0x10, *movl_mlx(18, 1 << 51)),
        (0x20, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x30, 0x09, insn, nop_m(), nop_i()),
        *UNIMPLEMENTED_PPN_HANDLER,
    ], {**UNIMPLEMENTED_PPN_FAULT_STATE, "r10": 1 << 51}, entry=0x10,
        cpu="merced")


test_ptc_l_merced_unimplemented_va_isr = _merced_unimplemented_va_case(
    "ptc_l_merced_unimplemented_va_isr", ptc_l(18, 7))
test_ptr_d_merced_unimplemented_va_isr = _merced_unimplemented_va_case(
    "ptr_d_merced_unimplemented_va_isr", ptr_d(18, 7))
test_mov_cr_ifa_merced_unimplemented_va_isr = _merced_unimplemented_va_case(
    "mov_cr_ifa_merced_unimplemented_va_isr", mov_m_gr_cr(18, 20))

test_itc_d_madison_accepts_ppn_bit_44 = require_registers(
    "itc_d_madison_accepts_ppn_bit_44", [
        *UNIMPLEMENTED_PPN_ITC_PROGRAM,
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {"ip": 0x70, "exception": IA64_EXCP_NONE}, entry=0x10, cpu="madison")

test_itc_d_madison_accepts_1gb_page = require_registers(
    "itc_d_madison_accepts_1gb_page", [
        *ONE_GIGABYTE_ITC_PROGRAM,
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0xa0)),
    ], {"ip": 0xa0, "exception": IA64_EXCP_NONE}, entry=0x10, cpu="madison")


def _itc_d_mii_slot0_without_stop_is_illegal(name, template):
    # int() drops the EndGroupInsn type so that bundle_words() keeps the raw
    # template: MI;;I and MI;;I;; have no stop after slot 0 (SDM Vol 1
    # Table 3-10), so the must-end-group itc.d there is illegal.  A nop after
    # it would be legal (ptc_g_before_trailing_nop_and_stop_is_legal), so
    # slot 1 holds an adds.
    return require_registers(name, [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(2, 0x9000)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(2, 20), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x60, template, int(itc_d(18)), adds(9, 1, 0), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "exception": IA64_EXCP_ILLEGAL,
        "fault_ip": 0x60,
    }, entry=0x10)


# Itanium 2 runs a must-end-group instruction that only nops follow up to
# the stop: OpenVMS V8.4 issues "ptc.g r32,r8 ; nop.i ;;" in an M;;MI;;
# bundle.  The SDM leaves any other follower undefined (Illegal Operation
# "depending on the processor").
test_ptc_g_before_trailing_nop_and_stop_is_legal = require_registers(
    "ptc_g_before_trailing_nop_and_stop_is_legal", [
        (0x10, *movl_mlx(2, 0x9000)),
        (0x20, 0x00, nop_m(), adds(8, 12 << 2, 0), nop_i()),
        (0x30, 0x0b, nop_m(), int(ptc_g(2, 8)), nop_i()),
        (0x40, 0x10, nop_m(), adds(31, 0x5c, 0), br_cond(0x40, 0x50)),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "exception": IA64_EXCP_NONE,
        "r31": 0x5c,
    }, entry=0x10)

test_itc_d_mii_02_slot0_without_stop_is_illegal = \
    _itc_d_mii_slot0_without_stop_is_illegal(
        "itc_d_mii_02_slot0_without_stop_is_illegal", 0x02)

test_itc_d_mii_03_slot0_without_stop_is_illegal = \
    _itc_d_mii_slot0_without_stop_is_illegal(
        "itc_d_mii_03_slot0_without_stop_is_illegal", 0x03)

test_itr_d_reserved_slot_faults = require_uncollected_reserved_field(
    "itr_d_reserved_slot_faults", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, adds(5, IA64_TR_COUNT, 0), nop_i(), nop_i()),
        (0x30, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
    ], fault_ip=0x30, fault_imm=itr_d(5, 18), entry=0x10)

# 245319-001 itc (p.2-122) and itr (p.2-124): with PSR.ic = 1 the insert is
# an Illegal Operation fault, tested before privilege, NaT and reserved
# fields; require_exception() sets PSR.ic before the program runs.
test_itc_d_psr_ic_raises_illegal_operation = require_exception(
    "itc_d_psr_ic_raises_illegal_operation", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, itc_d(18), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x20, entry=0x10)

test_itc_i_psr_ic_raises_illegal_operation = require_exception(
    "itc_i_psr_ic_raises_illegal_operation", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, itc_i(18), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x20, entry=0x10)

test_itr_i_psr_ic_raises_illegal_operation = require_exception(
    "itr_i_psr_ic_raises_illegal_operation", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, adds(5, 5, 0), nop_i(), nop_i()),
        (0x30, 0x00, itr_i(5, 18), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x30, entry=0x10)

test_itr_d_psr_ic_precedes_reserved_slot = require_exception(
    "itr_d_psr_ic_precedes_reserved_slot", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, 0x00, adds(5, IA64_TR_COUNT, 0), nop_i(), nop_i()),
        (0x30, 0x00, itr_d(5, 18), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x30, entry=0x10)

test_tpa_dt_disabled_uses_dtlb_entry = require_registers(
    "tpa_dt_disabled_uses_dtlb_entry", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x50, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, addl(2, 0x8430, 0), nop_i(),
         nop_i()),
        (0x70, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4008430,
    }, entry=0x10)

test_tpa_region5_kernel_dtr_large_page = require_registers(
    "tpa_region5_kernel_dtr_large_page", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE)),
        (0x30, *movl_mlx(20, KERNEL_REGION5_RR)),
        (0x40, 0x00, mov_rr_write(20, 19), nop_i(),
         nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x60, 0x00, adds(7, KERNEL_TR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x90, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(2, HIGH_TR_BASE + 0x12c0000)),
        (0xc0, *movl_mlx(21, IA64_PSR_DT)),
        (0xd0, 0x00, mov_gr_psr_full(21), nop_i(),
         nop_i()),
        (0xe0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xf0, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0x100, 0x10, nop_m(), nop_i(),
         br_cond(0x100, 0x100)),
    ], {
        "ip": 0x100,
        "exception": IA64_EXCP_NONE,
        "r31": 0x52c0000,
    }, entry=0x10)

test_tpa_dt_disabled_unimplemented_address_faults = require_registers(
    "tpa_dt_disabled_unimplemented_address_faults", [
        (0x10, *movl_mlx(2, 1 << 52)),
        (0x20, *movl_mlx(19, IA64_PSR_IC)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x00, tpa(31, 2), nop_i(), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20, IA64_GENERAL_VECTOR + 0x20)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x20,
        "r30": 1 << 52,
        "r31": IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_NA,
    }, entry=0x10, cpu="merced")

test_tpa_dt_disabled_miss_raises_alt_dtlb = require_registers(
    "tpa_dt_disabled_miss_raises_alt_dtlb", [
        (0x10, *movl_mlx(2, HIGH_TR_BASE + 0x90000)),
        (0x20, *movl_mlx(19, 1 << 13)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": HIGH_TR_BASE + 0x90000,
        "r31": IA64_ISR_NA,
    }, entry=0x10)

# SDM Vol. 3 tpa: with PSR.dt = 0 and PSR.ic = 0 a DTLB miss is a Data
# Nested TLB fault.
test_tpa_dt_disabled_miss_with_ic_clear_raises_data_nested_tlb = (
    require_registers(
        "tpa_dt_disabled_miss_with_ic_clear_raises_data_nested_tlb", [
            (0x10, *movl_mlx(2, HIGH_TR_BASE + 0x90000)),
            (0x20, 0x00, adds(19, 0, 0), nop_i(), nop_i()),
            (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
            (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
            (0x50, 0x00, tpa(31, 2), nop_i(), nop_i()),
            (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
            (IA64_DATA_NESTED_TLB_VECTOR, 0x10, nop_m(), nop_i(),
             br_cond(IA64_DATA_NESTED_TLB_VECTOR,
                     IA64_DATA_NESTED_TLB_VECTOR)),
        ], {
            "ip": IA64_DATA_NESTED_TLB_VECTOR,
            "exception": IA64_EXCP_NONE,
        }, entry=0x10))

test_tpa_uses_short_vhpt_walk = require_registers(
    "tpa_uses_short_vhpt_walk", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000661)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x100, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x00, tak(30, 2), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4000430,
        "r30": 5 << 8,
    }, entry=0x10)

test_short_vhpt_walker_rejects_pending_table_purge = require_registers(
    "short_vhpt_walker_rejects_pending_table_purge", [
        (0x200, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x210, *movl_mlx(17, 0xa000000000000000)),
        (0x220, *movl_mlx(18, 0x539)),
        (0x230, *movl_mlx(19, 0xbffc000000000000)),
        (0x240, *movl_mlx(20, 0x0010000004009661)),
        (0x250, *movl_mlx(21, 0x0010000004000661)),
        (0x260, *movl_mlx(22, 0x4008000)),
        (0x270, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x280, *movl_mlx(23, 0x4000430)),
        (0x290, *movl_mlx(24, 0x1122334455667788)),
        (0x2a0, 0x00, st8(23, 24), nop_i(),
         nop_i()),
        (0x2b0, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0x2c0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x2d0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x2e0, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x2f0, 0x00, itc_d(20), nop_i(),
         nop_i()),
        (0x300, *movl_mlx(2, 0xa000000000000430)),
        (0x310, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x320, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x330, 0x00, ptr_d(19, 7), nop_i(),
         nop_i()),
        (0x340, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (0x350, 0x10, nop_m(), adds(28, 0x66, 0),
         br_cond(0x350, 0x350)),
        (0x000, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (0x010, 0x00, mov_m_cr_gr(31, 25),
         nop_i(), nop_i()),
        (0x020, 0x10, nop_m(), nop_i(),
         br_cond(0x020, 0x020)),
    ], {
        "ip": 0x020,
        "exception": IA64_EXCP_NONE,
        "r28": 0,
        "r29": 0,
        "r30": 0xa000000000000430,
        "r31": 0xbffc000000000000,
    }, entry=0x200)

test_short_vhpt_walk_uses_dcr_byte_order = require_registers(
    "short_vhpt_walk_uses_dcr_byte_order", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x6106000400001000)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, *movl_mlx(23, IA64_DCR_BE)),
        (0x90, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(23, 0), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xc0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xd0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xf0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0x100, *movl_mlx(2, 0xa000000000000430)),
        (0x110, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x120, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0x130, 0x10, nop_m(), nop_i(),
         br_cond(0x130, 0x130)),
    ], {
        "ip": 0x130,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4000430,
    }, entry=0x10)

test_short_vhpt_reserved_pte_aborts_to_dtlb_miss = require_registers(
    "short_vhpt_reserved_pte_aborts_to_dtlb_miss", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000663)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x110, 0x00, tpa(29, 2), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 25), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x20,
                 IA64_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": 0xbffc000000000000,
    }, entry=0x10)

# The VHPT walker aborts on a PTE with unimplemented PPN bits (245318-001
# sec 4.3.1), so the short-format walk for the tpa ends in a Data TLB fault on
# Merced; the control walk with an implemented PPN translates.
def short_vhpt_tpa_program(pte):
    return [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, pte)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0), nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0), nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(), nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(), nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x110, 0x00, tpa(29, 2), nop_i(), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x10, IA64_DTLB_VECTOR + 0x10)),
    ]

test_short_vhpt_merced_walk_translates = require_registers(
    "short_vhpt_merced_walk_translates",
    short_vhpt_tpa_program(0x0010000004000661), {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r29": 0x4000430,
    }, entry=0x10, cpu="merced")

test_short_vhpt_merced_unimplemented_ppn_aborts_to_dtlb_miss = \
    require_registers(
    "short_vhpt_merced_unimplemented_ppn_aborts_to_dtlb_miss",
    short_vhpt_tpa_program(
        0x0010000004000661 | (1 << IA64_MERCED_IMPL_PA_BITS)), {
        "ip": IA64_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r29": 0,
        "r30": 0xa000000000000430,
    }, entry=0x10, cpu="merced")

test_short_vhpt_walker_ignores_uncacheable_mapping = require_registers(
    "short_vhpt_walker_ignores_uncacheable_mapping", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009671)),
        (0x60, *movl_mlx(21, 0x0010000004000661)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x110, 0x00, tpa(29, 2), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 25), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x20,
                 IA64_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": 0xbffc000000000000,
    }, entry=0x10)

test_tak_uses_short_vhpt_walk = require_registers(
    "tak_uses_short_vhpt_walk", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000661)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x100, 0x00, tak(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r31": 5 << 8,
    }, entry=0x10)

test_short_vhpt_not_present_raises_page_fault = require_registers(
    "short_vhpt_not_present_raises_page_fault", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000660)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x110, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR,
                 IA64_PAGE_NOT_PRESENT_VECTOR)),
    ], {
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_R,
    }, entry=0x10)

def test_short_vhpt_not_present_entry_is_cached(qemu):
    result = run_program(qemu, [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000660)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x110, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR,
                 IA64_PAGE_NOT_PRESENT_VECTOR)),
    ], entry=0x10, expected={
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_R,
    }, name="short_vhpt_not_present_entry_is_cached")
    missing = []
    if not re.search(
        r"DTLB\[[0-9]+\] TC va=0xa000000000000000 .*"
        r"rid=0x000005 .* perm=0x0",
        result.register_output,
    ):
        missing.append("not-present VHPT entry was not installed as a data TC")
    if missing:
        raise RuntimeError(
            "short_vhpt_not_present_entry_is_cached failed: "
            f"{', '.join(missing)}\n{result.register_output}")

test_short_vhpt_entry_not_present_aborts_to_dtlb_miss = require_registers(
    "short_vhpt_entry_not_present_aborts_to_dtlb_miss", [
        (0x000, 0x10, nop_m(), adds(28, 0x55, 0),
         br_cond(0x000, 0x1f0)),
        (0x1f0, 0x10, nop_m(), nop_i(),
         br_cond(0x1f0, 0x1f0)),
        (0x200, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x210, *movl_mlx(17, 0xa000000000000000)),
        (0x220, *movl_mlx(18, 0x539)),
        (0x230, *movl_mlx(19, 0xbffc000000000000)),
        (0x240, *movl_mlx(20, 0x0010000004009660)),
        (0x250, *movl_mlx(2, 0xa000000000000430)),
        (0x260, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0x270, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x280, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x290, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x2a0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0x2b0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x2c0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x2d0, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 25),
         nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x20, 0x00, mov_m_cr_gr(29, 17),
         nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x30,
                 IA64_DTLB_VECTOR + 0x30)),
    ], {
        "ip": IA64_DTLB_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r29": IA64_ISR_R,
        "r30": 0xa000000000000430,
        "r31": 0xbffc000000000000,
    }, entry=0x200)

test_ssm_ic_inflight_short_vhpt_entry_miss_raises_vhpt = require_registers(
    "ssm_ic_inflight_short_vhpt_entry_miss_raises_vhpt", [
        (0x000, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (0x010, 0x00, mov_m_cr_gr(31, 17), nop_i(),
         nop_i()),
        (0x020, 0x00, mov_m_cr_gr(28, 25), nop_i(),
         nop_i()),
        (0x030, 0x10, nop_m(), nop_i(),
         br_cond(0x030, 0x030)),
        (0x200, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x210, *movl_mlx(17, 0xa000000000000000)),
        (0x220, *movl_mlx(18, 0x539)),
        (0x230, *movl_mlx(2, 0xa000000000000430)),
        (0x240, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0x250, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x260, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x270, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x280, 0x00, ssm(1 << 13), nop_i(),
         nop_i()),
        (0x290, 0x00, ld8(28, 2), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR, 0x10, nop_m(), adds(29, 0x55, 0),
         br_cond(IA64_DTLB_VECTOR, IA64_DTLB_VECTOR)),
    ], {
        "ip": 0x030,
        "exception": IA64_EXCP_NONE,
        "r29": 0,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_R | IA64_ISR_NI,
        "r28": 0xbffc000000000000,
    }, entry=0x200)

test_probe_fault_short_vhpt_not_present_raises_page_fault = require_registers(
    "probe_fault_short_vhpt_not_present_raises_page_fault", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000660)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x110, 0x08, probe_w_fault(2, 3), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR,
                 IA64_PAGE_NOT_PRESENT_VECTOR)),
    ], {
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_NA | IA64_ISR_W | 5,
    }, entry=0x10)

test_short_vhpt_walker_reads_table_at_pl0 = require_registers(
    "short_vhpt_walker_reads_table_at_pl0", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x00100000040007e1)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xa000000000000430)),
        (0xf0, 0x00, nop_m(), mov_br_gr(7, 2),
         nop_i()),
        (0x100, *movl_mlx(19, (1 << 13) | (1 << 17) |
                          (1 << 36) | (3 << 32))),
        *rfi_to_gr(0x110, 19, 2),
        (0x4000430, 0x10, nop_m(), adds(31, 0x73, 0),
         br_cond(0x4000430, 0x4000440)),
        (0x4000440, 0x10, nop_m(), nop_i(),
         br_cond(0x4000440, 0x4000440)),
    ], {
        "ip": 0xa000000000000440,
        "exception": IA64_EXCP_NONE,
        "r31": 0x73,
    }, entry=0x10)

test_short_vhpt_ifetch_read_only_raises_inst_access = require_registers(
    "short_vhpt_ifetch_read_only_raises_inst_access", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x00100000040001e1)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, *movl_mlx(23, LOW_VECTOR_TR_PTE)),
        (0x90, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xb0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xd0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xe0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xf0, 0x00, adds(7, 16 << 2, 0), nop_i(),
         nop_i()),
        (0x100, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x110, 0x00, mov_m_gr_cr(0, 20), adds(5, 6, 0),
         nop_i()),
        (0x120, 0x00, itr_i(5, 23), nop_i(),
         nop_i()),
        (0x130, *movl_mlx(2, 0xa000000000000430)),
        (0x140, *movl_mlx(19, (1 << 13) | (1 << 17) |
                          (1 << 36) | (3 << 32))),
        (0x150, 0x00, nop_m(), mov_br_gr(7, 2),
         nop_i()),
        *rfi_to_gr(0x160, 19, 2),
        (0x4000000 + IA64_INST_ACCESS_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (0x4000000 + IA64_INST_ACCESS_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_INST_ACCESS_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_INST_ACCESS_VECTOR + 0x20,
                 IA64_INST_ACCESS_VECTOR + 0x20)),
    ], {
        "ip": IA64_INST_ACCESS_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_X,
    }, entry=0x10)

test_itr_i_clear_accessed_raises_inst_access_bit = require_registers(
    "itr_i_clear_accessed_raises_inst_access_bit", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(23, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x30, *movl_mlx(2, 0xa000000000000430)),
        (0x40, *movl_mlx(24, KERNEL_REGION5_RR)),
        (0x50, *movl_mlx(19, (1 << 13) | (1 << 36))),
        (0x60, 0x00, mov_rr_write(24, 2), nop_i(),
         nop_i()),
        (0x70, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(2, 20), adds(5, 6, 0),
         nop_i()),
        (0xc0, 0x00, itr_i(5, 23), nop_i(),
         nop_i()),
        (0xd0, 0x00, nop_m(), mov_br_gr(7, 2),
         nop_i()),
        *rfi_to_gr(0xe0, 19, 2),
        (0x4000000 + IA64_INST_ACCESS_BIT_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (0x4000000 + IA64_INST_ACCESS_BIT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_INST_ACCESS_BIT_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_INST_ACCESS_BIT_VECTOR + 0x20,
                 IA64_INST_ACCESS_BIT_VECTOR + 0x20)),
        (0x4000430, 0x10, nop_m(), adds(31, 0x55, 0),
         br_cond(0x4000430, 0x4000430)),
    ], {
        "ip": IA64_INST_ACCESS_BIT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0xa000000000000430,
        "r31": IA64_ISR_X,
    }, entry=0x10)

# PSR.ia lets the first restart instruction run from a page without its
# access bit, and no further one (SDM Vol. 2 Table 3-2).
def _psr_ia_one_instruction(name, ri, expected):
    vector = IA64_INST_ACCESS_BIT_VECTOR
    return require_registers(name, [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(23, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x30, *movl_mlx(2, 0xa000000000000430)),
        (0x40, *movl_mlx(24, KERNEL_REGION5_RR)),
        (0x50, *movl_mlx(19, IA64_PSR_IC | (1 << 36) | (1 << 45) |
                         (ri << 41))),
        (0x60, 0x00, mov_rr_write(24, 2), nop_i(), nop_i()),
        (0x70, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0), nop_i()),
        (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(0, 20), nop_i(), nop_i()),
        (0xa0, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(2, 20), adds(5, 6, 0), nop_i()),
        (0xc0, 0x00, itr_i(5, 23), nop_i(), nop_i()),
        *rfi_to_gr(0xd0, 19, 2),
        (0x4000430, 0x00, adds(8, 1, 0), adds(9, 1, 0), adds(10, 1, 0)),
        (0x4000440, 0x00, adds(11, 1, 0), nop_i(), nop_i()),
        (0x4000450, 0x10, nop_m(), nop_i(), br_cond(0x450, 0x450)),
        (0x4000000 + vector, 0x00, mov_m_cr_gr(30, 19), nop_i(), nop_i()),
        (0x4000000 + vector + 0x10, 0x00, mov_m_cr_gr(31, 17), nop_i(),
         nop_i()),
        (0x4000000 + vector + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(vector + 0x20, vector + 0x20)),
    ], {"ip": vector + 0x20, "r11": 0, **expected}, entry=0x10)


test_psr_ia_serves_slot0_only = _psr_ia_one_instruction(
    "psr_ia_serves_slot0_only", 0,
    {"r8": 1, "r9": 0, "r10": 0, "r30": 0xa000000000000430,
     "r31": IA64_ISR_X | (1 << 41)})

test_psr_ia_serves_slot2_only = _psr_ia_one_instruction(
    "psr_ia_serves_slot2_only", 2,
    {"r8": 0, "r9": 0, "r10": 1, "r30": 0xa000000000000440,
     "r31": IA64_ISR_X})

test_ifetch_page_not_present_after_branch_restarts_slot0 = require_registers(
    "ifetch_page_not_present_after_branch_restarts_slot0", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000660)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, *movl_mlx(23, LOW_VECTOR_TR_PTE)),
        (0x90, *movl_mlx(24, 0x00100000040007e1)),
        (0xa0, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xc0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xd0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xf0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0x100, 0x00, adds(7, 16 << 2, 0), nop_i(),
         nop_i()),
        (0x110, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x120, 0x00, mov_m_gr_cr(0, 20), adds(5, 6, 0),
         nop_i()),
        (0x130, 0x00, itr_i(5, 23), nop_i(),
         nop_i()),
        (0x140, *movl_mlx(2, 0xa000000000000430)),
        (0x150, *movl_mlx(19, (1 << 13) | (1 << 17) |
                          (1 << 36) | (3 << 32))),
        (0x160, 0x00, nop_m(), mov_br_gr(7, 2),
         nop_i()),
        *rfi_to_gr(0x170, 19, 2),
        (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR, 0x00,
         mov_m_cr_gr(25, 25), nop_i(), nop_i()),
        (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00,
         st8(25, 24), nop_i(), nop_i()),
        (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x00,
         itc_i(24), nop_i(), nop_i()),
        (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR + 0x30, 0x10,
         srlz_i(), nop_i(), rfi_b()),
        (0x4000430, 0x10, alloc_m(2, 8, 5, 0, 0), nop_i(),
         br_cond(0xa000000000000430, 0xa000000000000440)),
        (0x4000440, 0x10, nop_m(), nop_i(),
         br_cond(0xa000000000000440, 0xa000000000000440)),
    ], {
        "ip": 0xa000000000000440,
        "exception": IA64_EXCP_NONE,
        "cfm_sof": 8,
        "cfm_sol": 5,
    }, entry=0x10)

IFETCH_PNP_BASE = 0xa000000000000000
IFETCH_PNP_NEXT_PAGE = IFETCH_PNP_BASE + 0x2000
IFETCH_PNP_TARGET = IFETCH_PNP_BASE + 0x1ff0
IFETCH_PNP_CODE_PTE = 0x0010000004002660

test_ifetch_page_not_present_fallthrough_records_faulting_iip = \
    require_registers(
        "ifetch_page_not_present_fallthrough_records_faulting_iip", [
            (0x10, *movl_mlx(16, IFETCH_PNP_BASE)),
            (0x20, *movl_mlx(17, (5 << 8) | EIGHT_K_ITIR | 1)),
            (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
            (0x40, *movl_mlx(19, LOW_VECTOR_TR_PTE)),
            (0x50, *movl_mlx(20, IFETCH_PNP_CODE_PTE)),
            (0x60, *movl_mlx(21, IFETCH_PNP_BASE)),
            (0x70, *movl_mlx(22, IFETCH_PNP_NEXT_PAGE)),
            (0x80, *movl_mlx(23, IFETCH_PNP_TARGET)),
            (0x90, *movl_mlx(24, IA64_PSR_IC | IA64_PSR_IT)),
            (0xa0, 0x00, mov_rr_write(17, 16), adds(7, 16 << 2, 0),
             adds(5, 5, 0)),
            (0xb0, 0x00, mov_m_gr_cr(0, 20), nop_i(), nop_i()),
            (0xc0, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (0xd0, 0x00, itr_i(5, 18), nop_i(), nop_i()),
            (0xe0, 0x00, mov_m_gr_cr(21, 20), adds(7, 13 << 2, 0),
             adds(5, 6, 0)),
            (0xf0, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (0x100, 0x00, itr_i(5, 19), nop_i(), nop_i()),
            (0x110, 0x00, mov_m_gr_cr(22, 20), adds(7, 13 << 2, 0),
             adds(5, 7, 0)),
            (0x120, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (0x130, 0x00, itr_i(5, 20), adds(25, 0x150, 0), nop_i()),
            *rfi_to_gr(0x140, 24, 25),
            (0x4000150, 0x00, srlz_i(), nop_i(), nop_i()),
            (0x4000160, 0x00, nop_m(), mov_br_gr(7, 23), nop_i()),
            (0x4000170, 0x10, nop_m(), nop_i(), br_call_indirect(6, 7)),
            (0x4001ff0, 0x00, nop_m(), adds(28, 0x5a, 0), nop_i()),
            (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR, 0x00,
             mov_m_cr_gr(30, 19), nop_i(), nop_i()),
            (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(31, 20), nop_i(), nop_i()),
            (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(29, 17), nop_i(), nop_i()),
            (0x4000000 + IA64_PAGE_NOT_PRESENT_VECTOR + 0x30, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_PAGE_NOT_PRESENT_VECTOR + 0x30,
                     IA64_PAGE_NOT_PRESENT_VECTOR + 0x30)),
        ], {
            "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x30,
            "exception": IA64_EXCP_NONE,
            "r28": 0x5a,
            "r29": IA64_ISR_X,
            "r30": IFETCH_PNP_NEXT_PAGE,
            "r31": IFETCH_PNP_NEXT_PAGE,
        }, entry=0x10)

def _short_vhpt_dbr_setup(target_pte):
    return [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, target_pte)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0), nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0), nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(), nop_i()),
        (0xe0, 0x00, nop_m(), adds(23, 0, 0), nop_i()),
        (0xf0, *movl_mlx(24, 0xbffc000000000000)),
        (0x100, 0x00, mov_dbr_indexed_write(23, 24), nop_i(), nop_i()),
        (0x110, 0x00, nop_m(), adds(23, 1, 0), nop_i()),
        (0x120, *movl_mlx(24, 0x81ffffffffffffff)),
        (0x130, 0x00, mov_dbr_indexed_write(23, 24), nop_i(), nop_i()),
        (0x140, *movl_mlx(2, 0xa000000000000430)),
    ]


# tak is the explicit exception to the VHPT DBR.r rule.  With a breakpoint
# on the short VHPT entry active, it must consume the entry and return its
# key.
test_tak_vhpt_access_ignores_dbr_read_match = require_registers(
    "tak_vhpt_access_ignores_dbr_read_match",
    _short_vhpt_dbr_setup(0x0010000004000661) + [
        (0x150, *movl_mlx(24, IA64_PSR_DT | IA64_PSR_DB)),
        (0x160, 0x00, mov_gr_psr_full(24), nop_i(), nop_i()),
        (0x170, 0x00, tak(31, 2), nop_i(), nop_i()),
        (0x180, 0x10, nop_m(), nop_i(), br_cond(0x180, 0x180)),
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "r31": 5 << 8,
    }, entry=0x10)

def _short_vhpt_dbr_dtlb_handler():
    return [
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(29, 17), nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x20, 0x00, mov_m_cr_gr(31, 25),
         nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x30, IA64_DTLB_VECTOR + 0x30)),
    ]


def _short_vhpt_dbr_load(psr):
    return [
        (0x150, *movl_mlx(24, psr)),
        (0x160, 0x00, mov_gr_psr_full(24), nop_i(), nop_i()),
        (0x170, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x180, 0x00, ld8(28, 2), nop_i(), nop_i()),
        (0x190, 0x10, nop_m(), nop_i(), br_cond(0x190, 0x190)),
    ]


_SHORT_VHPT_DBR_DTLB_MISS = {
    "ip": IA64_DTLB_VECTOR + 0x30,
    "exception": IA64_EXCP_NONE,
    "r29": IA64_ISR_R,
    "r30": 0xa000000000000430,
    "r31": 0xbffc000000000000,
}

# A walker read that matches a DBR.r pair aborts the walk to the TLB Miss
# fault (SDM Vol. 2 4.1.7, 7.1.1 DBR.r); the walker reads at PL0.
test_short_vhpt_dbr_read_match_aborts_to_dtlb_miss = require_registers(
    "short_vhpt_dbr_read_match_aborts_to_dtlb_miss",
    _short_vhpt_dbr_setup(0x0010000004000661) +
    _short_vhpt_dbr_load(IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_DB) +
    _short_vhpt_dbr_dtlb_handler(),
    _SHORT_VHPT_DBR_DTLB_MISS, entry=0x10)

# The abort comes before the entry is read, so a not-present entry does not
# give Page Not Present.
test_short_vhpt_dbr_read_match_precedes_not_present = require_registers(
    "short_vhpt_dbr_read_match_precedes_not_present",
    _short_vhpt_dbr_setup(0x0010000004000660) +
    _short_vhpt_dbr_load(IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_DB) +
    _short_vhpt_dbr_dtlb_handler(),
    _SHORT_VHPT_DBR_DTLB_MISS, entry=0x10)

test_short_vhpt_dbr_needs_psr_db = require_registers(
    "short_vhpt_dbr_needs_psr_db",
    _short_vhpt_dbr_setup(0x0010000004000661) +
    _short_vhpt_dbr_load(IA64_PSR_IC | IA64_PSR_DT) +
    _short_vhpt_dbr_dtlb_handler(),
    {"ip": 0x190, "exception": IA64_EXCP_NONE, "r28": 0}, entry=0x10)

# An instruction fetch at CPL 3 walks at PL0 too: a PL0-only pair aborts it.
test_short_vhpt_dbr_read_match_aborts_to_itlb_miss = require_registers(
    "short_vhpt_dbr_read_match_aborts_to_itlb_miss", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x00100000050007e1)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, *movl_mlx(23, LOW_VECTOR_TR_PTE)),
        (0x90, 0x00, st8(22, 21), nop_i(), nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0), nop_i()),
        (0xb0, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0xd0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0), nop_i()),
        (0xe0, 0x00, itr_d(5, 20), nop_i(), nop_i()),
        (0xf0, 0x00, adds(7, 16 << 2, 0), adds(5, 6, 0), nop_i()),
        (0x100, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x110, 0x00, mov_m_gr_cr(0, 20), nop_i(), nop_i()),
        (0x120, 0x00, itr_i(5, 23), nop_i(), nop_i()),
        (0x130, 0x00, nop_m(), adds(24, 0, 0), nop_i()),
        (0x140, *movl_mlx(25, 0xbffc000000000000)),
        (0x150, 0x00, mov_dbr_indexed_write(24, 25), nop_i(), nop_i()),
        (0x160, 0x00, nop_m(), adds(24, 1, 0), nop_i()),
        (0x170, *movl_mlx(25, 0x81ffffffffffffff)),
        (0x180, 0x00, mov_dbr_indexed_write(24, 25), nop_i(), nop_i()),
        (0x190, *movl_mlx(2, 0xa000000000000430)),
        (0x1a0, *movl_mlx(
            19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IT | IA64_PSR_DB |
            IA64_PSR_CPL3)),
        (0x1b0, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x1c0, 0x00, srlz_d(), nop_i(), nop_i()),
        *rfi_to_gr(0x1d0, 19, 2),
        (0x4000000 + IA64_ITLB_VECTOR, 0x00,
         mov_m_cr_gr(28, 19), nop_i(), nop_i()),
        (0x4000000 + IA64_ITLB_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(29, 20), nop_i(), nop_i()),
        (0x4000000 + IA64_ITLB_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(30, 25), nop_i(), nop_i()),
        (0x4000000 + IA64_ITLB_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (0x4000000 + IA64_ITLB_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_ITLB_VECTOR + 0x40, IA64_ITLB_VECTOR + 0x40)),
    ], {
        "ip": IA64_ITLB_VECTOR + 0x40,
        "exception": IA64_EXCP_NONE,
        "r28": 0xa000000000000430,
        "r29": 0xa000000000000430,
        "r30": 0xbffc000000000000,
        "r31": IA64_ISR_X,
    }, entry=0x10)

test_speculative_load_walks_short_vhpt_with_ic_clear = require_registers(
    "speculative_load_walks_short_vhpt_with_ic_clear", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xbffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000661)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(23, 0x4000430)),
        (0xa0, *movl_mlx(24, 0x123456789abcdef0)),
        (0xb0, 0x00, st8(23, 24), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xd0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xf0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0x100, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0x110, *movl_mlx(2, 0xa000000000000430)),
        (0x120, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x130, 0x00, ld8_s(31, 2), nop_i(),
         nop_i()),
        (0x140, 0x00, tak(30, 2), nop_i(),
         nop_i()),
        (0x150, 0x00, nop_m(), nop_i(), nop_i()),
        (0x160, 0x00, nop_m(), nop_i(), nop_i()),
        (0x170, 0x10, nop_m(), nop_i(),
         br_cond(0x170, 0x170)),
    ], {
        "ip": 0x170,
        "exception": IA64_EXCP_NONE,
        "r31": 0x123456789abcdef0,
        "r31_nat": 0,
        "r30": 5 << 8,
    }, entry=0x10)

test_speculative_load_defers_region6_vhpt_not_present = require_registers(
    "speculative_load_defers_region6_vhpt_not_present", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xc000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xdffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000660)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xc000000000000430)),
        (0xf0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x100, 0x00, ld8_s(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x00, nop_m(), nop_i(), nop_i()),
        (0x120, 0x00, nop_m(), nop_i(), nop_i()),
        (0x130, 0x10, nop_m(), nop_i(),
         br_cond(0x130, 0x130)),
    ], {
        "ip": 0x130,
        "exception": IA64_EXCP_NONE,
        "r31_nat": 1,
    }, entry=0x10)

test_region6_short_vhpt_controls_data_mapping = require_registers(
    "region6_short_vhpt_controls_data_mapping", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xc000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xdffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000661)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xc000000000000430)),
        (0xf0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x100, 0x08, ld8(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
        (0x430, 0x00, 0xfedcba9876543210, 0,
         0),
        (0x4000430, 0x00, 0x123456789a, 0,
         0),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r31": bundle_words(0x00, 0x123456789a, 0, 0)[0],
    }, entry=0x10)

test_region6_tpa_uses_short_vhpt_mapping = require_registers(
    "region6_tpa_uses_short_vhpt_mapping", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xc000000000000000)),
        (0x30, *movl_mlx(18, 0x539)),
        (0x40, *movl_mlx(19, 0xdffc000000000000)),
        (0x50, *movl_mlx(20, 0x0010000004009661)),
        (0x60, *movl_mlx(21, 0x0010000004000661)),
        (0x70, *movl_mlx(22, 0x4008000)),
        (0x80, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 8), adds(7, 0x38, 0),
         nop_i()),
        (0xa0, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0),
         nop_i()),
        (0xd0, 0x00, itr_d(5, 20), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0xc000000000000430)),
        (0xf0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x100, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4000430,
    }, entry=0x10)

test_translation_hash_m_unit_decode = require_registers(
    "translation_hash_m_unit_decode", [
        (0x10, *movl_mlx(16, 0x12345000)),
        (0x20, 0x00, tak(17, 16), nop_i(),
         nop_i()),
        (0x30, 0x00, thash(18, 16), nop_i(),
         nop_i()),
        (0x40, 0x00, ttag(19, 16), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "r17": 1,
        "r18": 0x12345000,
        "r19": 0x12345,
    }, entry=0x10)

test_translation_hash_m46_ignored_bits_decode = require_registers(
    "translation_hash_m46_ignored_bits_decode", [
        (0x10, *movl_mlx(16, 0x12345000)),
        (0x20, 0x00, tak(17, 16, bit36=1, ignored=0x0b), nop_i(),
         nop_i()),
        (0x30, 0x00, thash(18, 16, bit36=1, ignored=0x01), nop_i(),
         nop_i()),
        (0x40, 0x00, ttag(19, 16, bit36=1, ignored=0x01), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "exception": IA64_EXCP_NONE,
        "r17": 1,
        "r18": 0x12345000,
        "r19": 0x12345,
    }, entry=0x10)

test_translation_hash_ops_clear_dest_nat = require_registers(
    "translation_hash_ops_clear_dest_nat", [
        (0x10, *movl_mlx(16, IA64_PSR_ED)),
        (0x20, *movl_mlx(17, 0x12345000)),
        (0x30, 0x00, mov_gr_psr_full(16), addl(3, 0x100, 0),
         nop_i()),
        (0x40, 0x00, ld8_s(20, 3), nop_i(),
         nop_i()),
        (0x50, 0x00, ld8_s(21, 3), nop_i(),
         nop_i()),
        (0x60, 0x00, ld8_s(22, 3), nop_i(),
         nop_i()),
        (0x70, 0x00, tak(20, 17), nop_i(),
         nop_i()),
        (0x80, 0x00, thash(21, 17), nop_i(),
         nop_i()),
        (0x90, 0x00, ttag(22, 17), nop_i(),
         nop_i()),
        (0xa0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xb0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xc0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xd0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xe0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xf0, 0x00, nop_m(), nop_i(), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(),
         br_cond(0x100, 0x100)),
    ], {
        "ip": 0x100,
        "exception": IA64_EXCP_NONE,
        "r20_nat": 0,
        "r21_nat": 0,
        "r22_nat": 0,
    }, entry=0x10)

test_translation_hash_nat_source_rules = require_registers(
    "translation_hash_nat_source_rules", [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0),
         nop_i()),
        (0x20, 0x08, ld8_fill_postinc(16, 6, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, thash(17, 16), nop_i(),
         nop_i()),
        (0x40, 0x00, ttag(18, 16), nop_i(),
         nop_i()),
        (0x50, 0x00, nop_m(), nop_i(), nop_i()),
        (0x60, 0x00, nop_m(), nop_i(), nop_i()),
        (0x70, 0x00, nop_m(), nop_i(), nop_i()),
        (0x80, 0x00, nop_m(), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
        (0x200, 0x00, 0, 0,
         0),
    ], {
        "ip": 0x90,
        "exception": IA64_EXCP_NONE,
        "r17_nat": 1,
        "r18_nat": 1,
    }, entry=0x10)

test_tak_nat_source_consumes_non_access = require_registers(
    "tak_nat_source_consumes_non_access", [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0),
         nop_i()),
        (0x20, 0x08, ld8_fill_postinc(16, 6, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, ssm(1 << 13), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x00, tak(17, 16), nop_i(),
         nop_i()),
        (0x5600, 0x00, mov_m_cr_gr(14, 20), nop_i(),
         nop_i()),
        (0x5610, 0x00, mov_m_cr_gr(15, 17), nop_i(),
         nop_i()),
        (0x5620, 0x10, nop_m(), nop_i(),
         br_cond(0x5620, 0x5620)),
        (0x200, 0x00, 0, 0,
         0),
    ], {
        "ip": 0x5620,
        "exception": IA64_EXCP_NONE,
        "r14": 0,
        "r15": IA64_ISR_CODE_REG_NAT | IA64_ISR_NA | 3,
    }, entry=0x10)

test_tpa_nat_source_consumes_non_access = require_registers(
    "tpa_nat_source_consumes_non_access", [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0),
         nop_i()),
        (0x20, 0x08, ld8_fill_postinc(16, 6, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, ssm(1 << 13), nop_i(),
         nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x50, 0x00, tpa(17, 16), nop_i(),
         nop_i()),
        (0x5600, 0x00, mov_m_cr_gr(14, 20), nop_i(),
         nop_i()),
        (0x5610, 0x00, mov_m_cr_gr(15, 17), nop_i(),
         nop_i()),
        (0x5620, 0x10, nop_m(), nop_i(),
         br_cond(0x5620, 0x5620)),
        (0x200, 0x00, 0, 0,
         0),
    ], {
        "ip": 0x5620,
        "exception": IA64_EXCP_NONE,
        "r14": 0,
        "r15": IA64_ISR_CODE_REG_NAT | IA64_ISR_NA,
    }, entry=0x10)

test_itc_d_nat_pte_consumes = register_nat_consumption_test(
    "itc_d_nat_pte_consumes",
    (0x00, itc_d(16), nop_i(), nop_i()),
    IA64_ISR_NI, enable_ic=False)

test_itr_d_nat_slot_consumes = register_nat_consumption_test(
    "itr_d_nat_slot_consumes",
    (0x00, itr_d(16, 17), nop_i(), nop_i()),
    IA64_ISR_NI, enable_ic=False)

test_ptc_l_nat_addr_consumes = register_nat_consumption_test(
    "ptc_l_nat_addr_consumes",
    (0x00, ptc_l(16, 17), nop_i(), nop_i()))

test_ptr_d_nat_size_consumes = register_nat_consumption_test(
    "ptr_d_nat_size_consumes",
    (0x00, ptr_d(17, 16), nop_i(), nop_i()))

test_ptc_e_nat_addr_consumes = register_nat_consumption_test(
    "ptc_e_nat_addr_consumes",
    (0x00, ptc_e(16), nop_i(), nop_i()))

test_ptc_e_skips_uda_on_merced = require_registers(
    "ptc_e_skips_uda_on_merced", [
        (0x10, *movl_mlx(16, 1 << 51)),
        (0x20, 0x00, ptc_e(16), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "exception": IA64_EXCP_NONE}, entry=0x10,
    cpu="merced")

test_short_vhpt_thash_decode = require_registers(
    "short_vhpt_thash_decode", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c9)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(19, 0xa0007fffff90c010)),
        (0x40, 0x00, mov_m_gr_cr(16, 8), adds(18, 0x539, 0),
         nop_i()),
        (0x50, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x60, 0x00, thash(20, 19), nop_i(),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "r20": 0xbffc000ffffff218,
    }, entry=0x10)

test_thash_uses_pta_with_walker_disabled = require_registers(
    "thash_uses_pta_with_walker_disabled", [
        (0x10, *movl_mlx(16, 0x1ffc0000000000c8)),
        (0x20, *movl_mlx(17, 0xa000000000000000)),
        (0x30, *movl_mlx(19, 0xa0007fffff90c010)),
        (0x40, 0x00, mov_m_gr_cr(16, 8), adds(18, 0x539, 0),
         nop_i()),
        (0x50, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x60, 0x00, thash(20, 19), nop_i(),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "r20": 0xbffc000ffffff218,
    }, entry=0x10)

test_short_vhpt_thash_uses_implemented_va_bits = require_registers(
    "short_vhpt_thash_uses_implemented_va_bits", [
        (0x10, *movl_mlx(16, 0x1ffffe00000000d1)),
        (0x20, *movl_mlx(17, 0xe000000000000000)),
        (0x30, *movl_mlx(18, 0x135)),
        (0x40, *movl_mlx(19, 0xfffffe00003fe800)),
        (0x50, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x70, 0x00, thash(20, 19), nop_i(),
         nop_i()),
        (0x80, 0x00, ttag(21, 19), nop_i(),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
    ], {
        "ip": 0x90,
        "r20": 0xfff7ffff80000ff8,
        "r21": 0xff7ff00001ff,
    }, entry=0x10)

test_thash_same_reg_unimplemented_va_sets_nat = require_registers(
    "thash_same_reg_unimplemented_va_sets_nat", [
        # bit 55 is above Merced's implemented VA MSB (50) -> unimplemented VA.
        (0x10, *movl_mlx(19, 1 << 55)),
        (0x20, 0x00, thash(19, 19), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {
        # The result NaT must come from the original (unimplemented) input,
        # even though thash names the same GR for source and destination.
        "ip": 0x30,
        "r19_nat": 1,
    }, entry=0x10, cpu="merced")

# 245320-002 sec 5.4 and 5.5 publish the original Itanium's long-format VHPT
# hash and tag exactly:
#   Hash_Index  = HPN ^ (zero{63:18} || rid{17:0}),  HPN = VA{50:0} >> RR.ps
#   VHPT_Offset = Hash_Index << 5
#   tag         = (VA{50:0} >> RR.ps) ^ ((zero{5:0} || RR.RID{17:0}) << 39)
# with no folded copy of HPN in the index and no RID above 18 bits.  The
# expected values below were computed from that pseudo-code by hand for
# PTA base 0x80000000, size 20, vf=1; RR rid 0x2ab, ps 12; VA 0x12345000.
MERCED_VHPT_PTA = 0x80000000 | (1 << 8) | (20 << 2) | 1
MERCED_VHPT_RR = (0x2ab << 8) | (12 << 2) | 1
MERCED_VHPT_VA = 0x12345000
MERCED_VHPT_THASH = 0x80043dc0
MERCED_VHPT_TTAG = 0x1558000012345

test_long_vhpt_thash_ttag_merced = require_registers(
    "long_vhpt_thash_ttag_merced", [
        (0x10, *movl_mlx(16, MERCED_VHPT_PTA)),
        (0x20, *movl_mlx(17, 0x0000000000000000)),
        (0x30, *movl_mlx(18, MERCED_VHPT_RR)),
        (0x40, *movl_mlx(19, MERCED_VHPT_VA)),
        (0x50, 0x00, mov_m_gr_cr(16, 8), nop_i(), nop_i()),
        (0x60, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0x70, 0x00, thash(20, 19), nop_i(), nop_i()),
        (0x80, 0x00, ttag(21, 19), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x90)),
    ], {
        "ip": 0x90,
        "r20": MERCED_VHPT_THASH,
        "r21": MERCED_VHPT_TTAG,
    }, entry=0x10, cpu="merced")

# ttag keeps ti (bit 63) clear and uses every RID bit (SDM Vol 2 Table 4-9,
# Vol 3 ttag).  HP-UX 11i v2 hashes its 4 KiB kernel pages under RID 0xdead.
test_long_vhpt_ttag_keeps_ti_clear_for_wide_rid = require_registers(
    "long_vhpt_ttag_keeps_ti_clear_for_wide_rid", [
        (0x10, *movl_mlx(17, 0xe000000000000000)),
        (0x20, *movl_mlx(18, (0xdead << 8) | (12 << 2) | 1)),
        (0x30, *movl_mlx(19, 0xe00000010b400000)),
        (0x40, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0x50, 0x00, ttag(21, 19), nop_i(), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "r21": 0x6f56800010b400,
    }, entry=0x10)

test_short_vhpt_thash_high_region_self_map = require_registers(
    "short_vhpt_thash_high_region_self_map", [
        (0x10, *movl_mlx(16, 0x1ffff000000000b1)),
        (0x20, *movl_mlx(17, 0xe000000000000000)),
        (0x30, *movl_mlx(18, 0x135)),
        (0x40, *movl_mlx(19, 0xfffffffc00000ff8)),
        (0x50, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x70, 0x00, thash(20, 19), nop_i(),
         nop_i()),
        (0x80, 0x00, ttag(21, 19), nop_i(),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
    ], {
        "ip": 0x90,
        "r20": 0xffffffffff000000,
        "r21": 0xff7fffe00000,
    }, entry=0x10)

test_long_vhpt_walk_uses_standard_entry_layout = require_registers(
    "long_vhpt_walk_uses_standard_entry_layout", [
        (0x10, *movl_mlx(16, 0x10013d)),
        (0x20, *movl_mlx(17, 0x231)),
        (0x30, *movl_mlx(18, 0x0010000004000661)),
        (0x40, *movl_mlx(19, 0x230)),
        (0x50, *movl_mlx(20, LONG_VHPT_RID2_TAG)),
        (0x60, *movl_mlx(21, 0x100040)),
        (0x70, 0x00, st8(21, 18), adds(22, 8, 21),
         nop_i()),
        (0x80, 0x00, st8(22, 19), adds(23, 16, 21),
         nop_i()),
        (0x90, 0x00, st8(23, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(2, 0x430)),
        (0xd0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0xe0, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0xf0, 0x00, tak(30, 2), nop_i(),
         nop_i()),
        (0x100, 0x10, nop_m(), nop_i(),
         br_cond(0x100, 0x100)),
    ], {
        "ip": 0x100,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4000430,
        "r30": 2 << 8,
    }, entry=0x10)

test_long_vhpt_walk_uses_dcr_byte_order = require_registers(
    "long_vhpt_walk_uses_dcr_byte_order", [
        (0x10, *movl_mlx(16, 0x10013d)),
        (0x20, *movl_mlx(17, 0x231)),
        (0x30, *movl_mlx(18, 0x6106000400001000)),
        (0x40, *movl_mlx(19, 0x3002000000000000)),
        (0x50, *movl_mlx(20, LONG_VHPT_RID2_TAG_BYTE_SWAPPED)),
        (0x60, *movl_mlx(21, 0x100040)),
        (0x70, *movl_mlx(22, IA64_DCR_BE)),
        (0x80, 0x00, st8(21, 18), adds(23, 8, 21),
         nop_i()),
        (0x90, 0x00, st8(23, 19), adds(24, 16, 21),
         nop_i()),
        (0xa0, 0x00, st8(24, 20), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(22, 0), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0xd0, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(2, 0x430)),
        (0xf0, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x100, 0x00, tpa(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x00, tak(30, 2), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r31": 0x4000430,
        "r30": 2 << 8,
    }, entry=0x10)

LONG_VHPT_RID1_DATA_BUNDLE = (0x4000430, 0x00, 0x1111222233334444, 0, 0)
LONG_VHPT_RID2_DATA_BUNDLE = (0x4010430, 0x00, 0x5555666677778888, 0, 0)
LONG_VHPT_RID1_DATA_LOW, _ = bundle_words(*LONG_VHPT_RID1_DATA_BUNDLE[1:])
LONG_VHPT_RID2_DATA_LOW, _ = bundle_words(*LONG_VHPT_RID2_DATA_BUNDLE[1:])

test_long_vhpt_same_va_different_rids_refills = require_registers(
    "long_vhpt_same_va_different_rids_refills", [
        (0x10, *movl_mlx(16, 0x10013d)),
        (0x20, *movl_mlx(17, 0x131)),
        (0x30, *movl_mlx(18, 0x231)),
        (0x40, *movl_mlx(19, 0x0010000004000661)),
        (0x50, *movl_mlx(20, 0x0010000004010661)),
        (0x60, *movl_mlx(21, 0x230)),
        (0x70, *movl_mlx(22, LONG_VHPT_RID1_TAG)),
        (0x80, *movl_mlx(23, LONG_VHPT_RID2_TAG)),
        (0x90, *movl_mlx(24, 0x100020)),
        (0xa0, *movl_mlx(25, 0x100040)),
        (0xb0, 0x00, st8(24, 19), adds(26, 8, 24),
         nop_i()),
        (0xc0, 0x00, st8(26, 21), adds(27, 16, 24),
         nop_i()),
        (0xd0, 0x00, st8(27, 22), nop_i(),
         nop_i()),
        (0xe0, 0x00, st8(25, 20), adds(26, 8, 25),
         nop_i()),
        (0xf0, 0x00, st8(26, 21), adds(27, 16, 25),
         nop_i()),
        (0x100, 0x00, st8(27, 23), nop_i(),
         nop_i()),
        (0x110, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0x120, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0x130, *movl_mlx(2, 0x430)),
        (0x140, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x150, 0x00, ld8(28, 2), nop_i(),
         nop_i()),
        (0x160, 0x00, mov_rr_write(18, 0), nop_i(),
         nop_i()),
        (0x170, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x180, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (0x190, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0x1a0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x1b0, 0x00, ld8(30, 2), nop_i(),
         nop_i()),
        (0x1c0, 0x10, nop_m(), nop_i(),
         br_cond(0x1c0, 0x1c0)),
        LONG_VHPT_RID1_DATA_BUNDLE,
        LONG_VHPT_RID2_DATA_BUNDLE,
    ], {
        "ip": 0x1c0,
        "exception": IA64_EXCP_NONE,
        "r28": LONG_VHPT_RID1_DATA_LOW,
        "r29": LONG_VHPT_RID2_DATA_LOW,
        "r30": LONG_VHPT_RID1_DATA_LOW,
    }, entry=0x10)

test_long_vhpt_not_present_ignores_software_fields = require_registers(
    "long_vhpt_not_present_ignores_software_fields", [
        (0x10, *movl_mlx(16, 0x10013d)),
        (0x20, *movl_mlx(17, 0x231)),
        (0x30, *movl_mlx(18, 0xfffffffffffffffe)),
        (0x40, *movl_mlx(19, 0xdeadbeef00000030)),
        (0x50, *movl_mlx(20, LONG_VHPT_RID2_TAG)),
        (0x60, *movl_mlx(21, 0x100040)),
        (0x70, 0x00, st8(21, 18), adds(22, 8, 21),
         nop_i()),
        (0x80, 0x00, st8(22, 19), adds(23, 16, 21),
         nop_i()),
        (0x90, 0x00, st8(23, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(2, 0x430)),
        (0xd0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0xe0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xf0, 0x00, ld8(29, 2), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR,
                 IA64_PAGE_NOT_PRESENT_VECTOR)),
    ], {
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x430,
        "r31": IA64_ISR_R,
    }, entry=0x10)

test_long_vhpt_unsupported_page_size_aborts_to_dtlb_miss = require_registers(
    "long_vhpt_unsupported_page_size_aborts_to_dtlb_miss", [
        (0x10, *movl_mlx(16, 0x10013d)),
        (0x20, *movl_mlx(17, 0x231)),
        (0x30, *movl_mlx(18, 0x0010000004000661)),
        (0x40, *movl_mlx(19, 0x23c)),
        (0x50, *movl_mlx(20, LONG_VHPT_RID2_TAG)),
        (0x60, *movl_mlx(21, 0x100040)),
        (0x70, 0x00, st8(21, 18), adds(22, 8, 21),
         nop_i()),
        (0x80, 0x00, st8(22, 19), adds(23, 16, 21),
         nop_i()),
        (0x90, 0x00, st8(23, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(2, 0x430)),
        (0xd0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0xe0, 0x00, tpa(29, 2), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 25), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x20,
                 IA64_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x430,
        "r31": 0x100040,
    }, entry=0x10)

test_long_vhpt_walker_does_not_search_collision_chain = require_registers(
    "long_vhpt_walker_does_not_search_collision_chain", [
        (0x10, *movl_mlx(16, 0x10013d)),
        (0x20, *movl_mlx(17, 0x231)),
        (0x30, *movl_mlx(18, 0x0010000004000661)),
        (0x40, *movl_mlx(19, 0x230)),
        (0x50, *movl_mlx(20, LONG_VHPT_RID2_TAG)),
        (0x60, *movl_mlx(21, 0x100060)),
        (0x70, 0x00, st8(21, 18), adds(22, 8, 21),
         nop_i()),
        (0x80, 0x00, st8(22, 19), adds(23, 16, 21),
         nop_i()),
        (0x90, 0x00, st8(23, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(2, 0x430)),
        (0xd0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0xe0, 0x00, tpa(29, 2), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 25), nop_i(),
         nop_i()),
        (IA64_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x20,
                 IA64_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x430,
        "r31": 0x100040,
    }, entry=0x10)

# The long-format table lives at an unmapped region 6 address, so the
# walker's own reference to the VHPT misses the TLB and raises a VHPT
# Translation fault (the handler at offset 0 records IFA and IHA).
test_long_vhpt_table_tlb_miss_raises_vhpt_translation = require_registers(
    "long_vhpt_table_tlb_miss_raises_vhpt_translation", [
        (0x000, 0x00, mov_m_cr_gr(30, 20), nop_i(),
         nop_i()),
        (0x010, 0x00, mov_m_cr_gr(31, 25), nop_i(),
         nop_i()),
        (0x020, 0x10, nop_m(), nop_i(),
         br_cond(0x020, 0x020)),
        (0x200, *movl_mlx(16, 0xc00000000010013d)),
        (0x210, *movl_mlx(17, 0x231)),
        (0x220, *movl_mlx(18, 0x0010000004000661)),
        (0x230, *movl_mlx(19, 0x230)),
        (0x240, *movl_mlx(20, LONG_VHPT_RID2_TAG)),
        (0x250, *movl_mlx(21, 0x100040)),
        (0x260, 0x00, st8(21, 18), adds(22, 8, 21),
         nop_i()),
        (0x270, 0x00, st8(22, 19), adds(23, 16, 21),
         nop_i()),
        (0x280, 0x00, st8(23, 20), nop_i(),
         nop_i()),
        (0x290, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0x2a0, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0x2b0, *movl_mlx(2, 0x430)),
        (0x2c0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x2d0, 0x00, tpa(29, 2), nop_i(),
         nop_i()),
        (0x2e0, 0x10, nop_m(), nop_i(),
         br_cond(0x2e0, 0x2e0)),
        (IA64_DTLB_VECTOR, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR, IA64_DTLB_VECTOR)),
    ], {
        "ip": 0x020,
        "exception": IA64_EXCP_NONE,
        "r30": 0x430,
        "r31": 0xc000000000100040,
    }, entry=0x200)

# When the table itself is reachable only through a non-cacheable
# translation, the VHPT is not referenced at all and the walker aborts to a
# Data TLB Miss fault instead of raising a VHPT Translation fault.
test_long_vhpt_uncacheable_table_aborts_to_dtlb_miss = require_registers(
    "long_vhpt_uncacheable_table_aborts_to_dtlb_miss", [
        (0x10, *movl_mlx(16, 0xc00000000010013d)),
        (0x20, *movl_mlx(17, 0x231)),
        (0x30, *movl_mlx(18, 0x0010000004000661)),
        (0x40, *movl_mlx(19, 0x230)),
        (0x50, *movl_mlx(20, LONG_VHPT_RID2_TAG)),
        (0x60, *movl_mlx(21, 0x100040)),
        (0x70, 0x00, st8(21, 18), adds(22, 8, 21),
         nop_i()),
        (0x80, 0x00, st8(22, 19), adds(23, 16, 21),
         nop_i()),
        (0x90, 0x00, st8(23, 20), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(24, 0xc000000000100000)),
        (0xb0, *movl_mlx(25, 0x100671)),
        (0xc0, 0x00, adds(7, 0x38, 0), nop_i(),
         nop_i()),
        (0xd0, 0x00, mov_m_gr_cr(24, 20), nop_i(),
         nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0xf0, 0x00, itc_d(25), nop_i(),
         nop_i()),
        (0x100, 0x00, mov_m_gr_cr(16, 8), nop_i(),
         nop_i()),
        (0x110, 0x00, mov_rr_write(17, 0), nop_i(),
         nop_i()),
        (0x120, *movl_mlx(2, 0x430)),
        (0x130, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0x140, 0x00, tpa(29, 2), nop_i(),
         nop_i()),
        (0x150, 0x10, nop_m(), nop_i(),
         br_cond(0x150, 0x150)),
        (IA64_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(31, 25),
         nop_i(), nop_i()),
        (IA64_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DTLB_VECTOR + 0x20,
                 IA64_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 0x430,
        "r31": 0xc000000000100040,
    }, entry=0x10)

test_itr_d_uses_slot_register_value = require_registers(
    "itr_d_uses_slot_register_value", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, *movl_mlx(19, 0x4000000)),
        (0x30, 0x00, mov_m_gr_cr(19, 20), adds(21, 0x58, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(21, 21), adds(10, 7, 0),
         nop_i()),
        (0x50, 0x00, itr_d(10, 18, bit36=1), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(18, 0x0010000001000661)),
        (0x70, *movl_mlx(19, 0xe000000081000000)),
        (0x80, 0x00, mov_m_gr_cr(19, 20), adds(21, 0x60, 0),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(21, 21), adds(10, 2, 0),
         nop_i()),
        (0xa0, 0x00, itr_d(10, 18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(2, 0x4092158)),
        (0xc0, 0x00, ssm(1 << 17), adds(27, 1, 0),
         nop_i()),
        (0xd0, 0x10, st4(2, 27), nop_i(),
         br_cond(0xd0, 0xe0)),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_cond(0xe0, 0xe0)),
    ], {"ip": 0xe0, "exception": IA64_EXCP_NONE}, entry=0x10)

test_itr_d_slot_replacement_keeps_old_translation_cached = require_registers(
    "itr_d_slot_replacement_keeps_old_translation_cached", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(19, 0x4010661)),
        (0x30, *movl_mlx(20, 0x9000)),
        (0x40, *movl_mlx(21, 0x20000)),
        (0x50, 0x00, adds(7, 0x38, 0), adds(10, 4, 0),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(20, 20), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x80, 0x00, itr_d(10, 18), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
        (0xa0, 0x00, itr_d(10, 19), nop_i(), nop_i()),
        (0xb0, *movl_mlx(22, (1 << 13) | (1 << 17))),
        (0xc0, 0x00, mov_gr_psr_full(22), nop_i(), nop_i()),
        (0xd0, 0x00, ld8(31, 20), nop_i(), nop_i()),
        (0xe0, 0x00, ld8(30, 21), nop_i(), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
        ITC_DATA_BUNDLE,
        PTC_SURVIVOR_BUNDLE,
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        "r30": PTC_SURVIVOR_LOW,
        "r31": ITC_DATA_LOW,
    }, entry=0x10)

# A purged TR that itr.d overwrites takes no TC slot: more of them than there
# are slots leave the translation of itc.d resident.
test_itr_d_over_purged_tr_keeps_tc = require_registers(
    "itr_d_over_purged_tr_keeps_tc", [
        (0x10, *movl_mlx(18, 0x4009661)),
        (0x20, *movl_mlx(19, 0x4010661)),
        (0x30, *movl_mlx(20, 0x9000)),
        (0x40, *movl_mlx(21, 0x100000)),
        (0x50, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(10, 4, 0),
         addl(11, 300, 0)),
        (0x60, 0x00, mov_m_gr_cr(20, 20), nop_i(), mov_lc_gr(11)),
        (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
        (0xa0, 0x00, itr_d(10, 19), nop_i(), nop_i()),
        (0xb0, *movl_mlx(23, 0x4000)),
        (0xc0, 0x00, ptr_d(21, 7), add(21, 21, 23), nop_i()),
        (0xd0, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
        (0xe0, 0x10, itr_d(10, 19), nop_i(), br_cloop(0xe0, 0xc0)),
        (0xf0, *movl_mlx(22, (1 << 13) | (1 << 17))),
        (0x100, 0x00, mov_gr_psr_full(22), nop_i(), nop_i()),
        (0x110, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x120, 0x00, ld8(31, 20), nop_i(), nop_i()),
        (0x130, 0x00, ld8(30, 21), nop_i(), nop_i()),
        (0x140, 0x10, nop_m(), nop_i(), br_cond(0x140, 0x140)),
        ITC_DATA_BUNDLE,
        PTC_SURVIVOR_BUNDLE,
    ], {
        "ip": 0x140,
        "exception": IA64_EXCP_NONE,
        "r30": PTC_SURVIVOR_LOW,
        "r31": ITC_DATA_LOW,
    }, entry=0x10)

test_itr_d_cached_translation_survives_region_register_write = \
    require_registers(
        "itr_d_cached_translation_survives_region_register_write", [
            (0x10, *movl_mlx(18, 0x4009661)),
            (0x20, *movl_mlx(19, 0x4010661)),
            (0x30, *movl_mlx(20, 0x9000)),
            (0x40, *movl_mlx(21, 0x20000)),
            (0x50, *movl_mlx(23, (0x12345 << 8) | LOW_VECTOR_ITIR)),
            (0x60, 0x00, mov_rr_write(23, 0), adds(7, LOW_VECTOR_ITIR, 0),
             adds(10, 4, 0)),
            (0x70, 0x00, mov_m_gr_cr(20, 20), nop_i(), nop_i()),
            (0x80, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (0x90, 0x00, itr_d(10, 18), nop_i(), nop_i()),
            (0xa0, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
            (0xb0, 0x00, itr_d(10, 19), nop_i(), nop_i()),
            (0xc0, 0x00, mov_rr_write(23, 0), nop_i(), nop_i()),
            (0xd0, 0x00, srlz_d(), nop_i(), nop_i()),
            (0xe0, *movl_mlx(22, (1 << 13) | (1 << 17))),
            (0xf0, 0x00, mov_gr_psr_full(22), nop_i(), nop_i()),
            (0x100, 0x00, ld8(31, 20), nop_i(), nop_i()),
            (0x110, 0x00, ld8(30, 21), nop_i(), nop_i()),
            (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
            ITC_DATA_BUNDLE,
            PTC_SURVIVOR_BUNDLE,
        ], {
            "ip": 0x120,
            "exception": IA64_EXCP_NONE,
            "r30": PTC_SURVIVOR_LOW,
            "r31": ITC_DATA_LOW,
        }, entry=0x10)

# Region 1 has data and a function under two RIDs, region 2 has data.  Each
# round changes rr1 between them: every load and every call must then go to
# the pages of the new RID, and those of region 2 stay.
def _region_switch_test(name, pages):
    code = []
    phys = {"a": 0x1000000, "b": 0x2000000, "c": 0x3000000}
    first = {"a": 1000, "b": 3000, "c": 7000}
    total = {"a": 24, "b": 25, "c": 26}
    itir = 24 << 2
    function = 0xf00000
    # Pages that share no softmmu slot with those of region 1.
    other = (2 << 61) + 700 * 0x1000

    def emit(template, *slots):
        code.append((0x10 * (len(code) + 1), template, *slots))

    def here():
        return 0x10 * (len(code) + 1)

    def movl(reg, value):
        code.append((here(), *movl_mlx(reg, value)))

    def select(space):
        if space != "c":
            emit(0x01, mov_rr_write({"a": 15, "b": 16}[space], 18), nop_i(),
                 nop_i())
            emit(0x01, srlz_d(), nop_i(), nop_i())
            emit(0x01, srlz_i(), nop_i(), nop_i())

    def loop(space, body):
        select(space)
        emit(0x01, nop_m(), adds(20, 0, 19 if space == "c" else 18),
             mov_lc_gr(14))
        top = here()
        body()
        emit(0x11, nop_m(), nop_i(), br_cloop(here(), top))

    def store():
        emit(0x01, st8(20, 21), add(20, 20, 22), adds(21, 1, 21))

    def load(space):
        emit(0x01, ld8(23, 20), add(20, 20, 22), nop_i())
        emit(0x01, nop_m(), add(total[space], total[space], 23), nop_i())

    movl(18, 1 << 61)
    movl(19, other)
    movl(15, (0x1111 << 8) | itir)
    movl(16, (0x2222 << 8) | itir)
    movl(17, (0x3333 << 8) | itir)
    emit(0x01, mov_rr_write(17, 19), adds(7, itir, 0), nop_i())
    emit(0x01, mov_rr_write(17, 0), nop_i(), nop_i())
    emit(0x01, mov_m_gr_cr(7, 21), nop_i(), nop_i())
    movl(8, 0x0010000000000661)
    emit(0x01, mov_m_gr_cr(0, 20), adds(5, 4, 0), nop_i())
    emit(0x01, itr_i(5, 8), nop_i(), nop_i())
    for slot, space in enumerate("abc", 5):
        select(space)
        movl(8, 0x0010000000000661 | phys[space])
        emit(0x01, mov_m_gr_cr(19 if space == "c" else 18, 20),
             adds(5, slot, 0), nop_i())
        emit(0x01, itr_d(5, 8), nop_i(), nop_i())
        emit(0x01, itr_i(5, 8), nop_i(), nop_i())
    movl(8, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IT | (1 << 44))
    movl(9, here() + 0x10 + 0x10 * len(rfi_to_gr(0, 8, 9)))
    code.extend(rfi_to_gr(here(), 8, 9))
    # The rfi selected bank 1.
    movl(18, 1 << 61)
    movl(19, other)
    movl(15, (0x1111 << 8) | itir)
    movl(16, (0x2222 << 8) | itir)
    movl(22, 0x1000)
    movl(9, (1 << 61) + function)
    emit(0x01, nop_m(), mov_br_gr(6, 9), addl(14, pages - 1, 0))
    for reg in (24, 25, 26, 28):
        emit(0x01, adds(reg, 0, 0), nop_i(), nop_i())
    for space in "abc":
        emit(0x01, nop_m(), addl(21, first[space], 0), nop_i())
        loop(space, store)
    for space in "acbc" * 3:
        loop(space, lambda: load(space))
        if space != "c":
            emit(0x11, nop_m(), nop_i(), br_call_indirect(0, 6))
    end = here()
    emit(0x10, nop_m(), nop_i(), br_cond(end, end))
    for space, step in (("a", 1), ("b", 100)):
        code.append((phys[space] + function, 0x11, nop_m(),
                     adds(28, step, 28), br_ret(0)))

    def summed(space):
        return sum(first[space] + n for n in range(pages))

    return require_registers(name, code, {
        "ip": end,
        "exception": IA64_EXCP_NONE,
        "r24": 3 * summed("a"),
        "r25": 3 * summed("b"),
        "r26": 6 * summed("c"),
        "r28": 3 * 101,
    }, entry=0x10)


test_mov_rr_changes_one_region = _region_switch_test(
    "mov_rr_changes_one_region", 4)
# More pages than the list of a region in the softmmu holds.
test_mov_rr_changes_a_region_of_many_pages = _region_switch_test(
    "mov_rr_changes_a_region_of_many_pages", 600)

test_ptr_d_purge_completes_on_srlz_d = require_registers(
    "ptr_d_purge_completes_on_srlz_d", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(3, HIGH_TR_BASE)),
        (0x90, 0x00, ptr_d(3, 7), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(2, HIGH_TR_BASE + 0x9000)),
        (0xb0, 0x00, ssm((1 << 13) | (1 << 17)), nop_i(),
         nop_i()),
        (0xc0, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xd0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xe0, 0x00, ld8(30, 2), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        (IA64_ALT_DTLB_VECTOR, 0x10, nop_m(), adds(29, 0x72, 0),
         br_cond(IA64_ALT_DTLB_VECTOR,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r29": 0x72,
        "r31": ITC_DATA_LOW,
    }, entry=0x10)

test_ptr_d_purge_invalidates_advanced_load = require_registers(
    "ptr_d_purge_invalidates_advanced_load", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(2, HIGH_TR_BASE + 0x9000)),
        (0x90, *movl_mlx(3, HIGH_TR_BASE)),
        (0xa0, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0xb0, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0xc0, 0x00, ld8_a(31, 2), nop_i(),
         nop_i()),
        (0xd0, *movl_mlx(31, 0x55)),
        (0xe0, 0x00, ptr_d(3, 7), nop_i(),
         nop_i()),
        (0xf0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x100, 0x00, ld8_c_clr(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
        (IA64_ALT_DTLB_VECTOR, 0x10, nop_m(), adds(29, 0x73, 0),
         br_cond(IA64_ALT_DTLB_VECTOR,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r29": 0x73,
    }, entry=0x10)

test_interruption_serializes_pending_ptr_d = require_registers(
    "interruption_serializes_pending_ptr_d", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(2, HIGH_TR_BASE + 0x9000)),
        (0x90, *movl_mlx(3, HIGH_TR_BASE)),
        (0xa0, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0xb0, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0xc0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xd0, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0xe0, 0x00, ptr_d(3, 7), nop_i(),
         nop_i()),
        (0xf0, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR, 0x00, ld8(30, 2), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), adds(29, 0x74, 0),
         br_cond(IA64_BREAK_VECTOR + 0x10,
                 IA64_BREAK_VECTOR + 0x10)),
        (IA64_DATA_NESTED_TLB_VECTOR, 0x10, nop_m(), adds(29, 0x75, 0),
         br_cond(IA64_DATA_NESTED_TLB_VECTOR,
                 IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
        (IA64_DATA_NESTED_TLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_NESTED_TLB_VECTOR + 0x10,
                 IA64_DATA_NESTED_TLB_VECTOR + 0x10)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_DATA_NESTED_TLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r29": 0x75,
        "r31": ITC_DATA_LOW,
    }, entry=0x10)

test_rfi_serializes_pending_ptr_d = require_registers(
    "rfi_serializes_pending_ptr_d", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), adds(5, 5, 0),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(2, HIGH_TR_BASE + 0x9000)),
        (0x90, *movl_mlx(3, HIGH_TR_BASE)),
        (0xa0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0xb0, *movl_mlx(21, 0x100)),
        (0xc0, 0x00, ptr_d(3, 7), nop_i(),
         nop_i()),
        *rfi_to_gr(0xd0, 19, 21),
        (0x100, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), adds(29, 0x76, 0),
         br_cond(0x110, 0x120)),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (IA64_ALT_DTLB_VECTOR, 0x10, nop_m(), adds(29, 0x77, 0),
         br_cond(IA64_ALT_DTLB_VECTOR,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        ITC_DATA_BUNDLE,
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r29": 0x77,
    }, entry=0x10)

test_rfi_serializes_pending_ptr_i = require_registers(
    "rfi_serializes_pending_ptr_i", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_BN)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), adds(5, 0, 0),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x10000)),
        (0x80, *movl_mlx(20, 0x10000)),
        (0x90, 0x00, mov_m_gr_cr(20, 20), adds(5, 5, 0),
         nop_i()),
        (0xa0, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(3, 0x10000)),
        (0xc0, 0x00, ptr_i(3, 7), nop_i(),
         nop_i()),
        *rfi_to_gr(0xd0, 19, 20),
        (0x4000c00, 0x10, nop_m(), adds(31, 0x78, 0),
         br_cond(0x4000c00, 0x0c10)),
        (0x4000c10, 0x10, nop_m(), nop_i(),
         br_cond(0x4000c10, 0x0c10)),
        (0x4010000, 0x10, nop_m(), adds(31, 0x44, 0),
         br_cond(0x4010000, 0x10010)),
        (0x4010010, 0x10, nop_m(), nop_i(),
         br_cond(0x4010010, 0x10010)),
    ], {
        "ip": 0x0c10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x78,
    }, entry=0x10)

test_mov_pkr_indexed_decode = require_registers("mov_pkr_indexed_decode", [
    (0x10, 0x00, addl(2, 0x5501, 0), adds(3, 0x103, 0),
     nop_i()),
    (0x20, 0x00, mov_pkr_indexed(3, 2, bit36=1), nop_i(),
     nop_i()),
    (0x30, 0x09, mov_m_cr_gr(4, 19), mov_pkr_indexed_read(5, 3, bit36=1),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {
    "ip": 0x40,
    "exception": IA64_EXCP_NONE,
    "r4": 0,
    "r5": 0x5501,
}, entry=0x10)

test_mov_pkr_duplicate_key_invalidates_old_slot = require_registers(
    "mov_pkr_duplicate_key_invalidates_old_slot", [
        (0x10, 0x00, addl(2, 0x101, 0), addl(3, 0x101, 0),
         nop_i()),
        (0x20, 0x00, mov_pkr_indexed(3, 2, bit36=1), nop_i(),
         nop_i()),
        (0x30, 0x00, addl(3, 0x102, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_pkr_indexed(3, 2, bit36=1), nop_i(),
         nop_i()),
        (0x50, 0x00, addl(3, 0x101, 0), nop_i(),
         nop_i()),
        (0x60, 0x09, mov_pkr_indexed_read(5, 3, bit36=1), addl(3, 0x102, 0),
         nop_i()),
        (0x70, 0x09, mov_pkr_indexed_read(6, 3, bit36=1), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r5": 0x100,
        "r6": 0x101,
    }, entry=0x10)

REGION7_DATA = bundle_words(0x00, 0x123456789a, 0, 0)[0]
FW_IDENTITY_DATA = bundle_words(0x00, 0x1122334455667788, 0, 0)[0]
REGION7_SCRATCH_DATA = 0x1122334455667788

test_region7_untranslated_data_faults = require_registers(
    "region7_untranslated_data_faults", [
    (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
    (0x20, *movl_mlx(3, 0xe000000000000300)),
    (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
     nop_i()),
    (0x40, 0x08, ld8(31, 3), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
    (IA64_ALT_DTLB_VECTOR, 0x10, nop_m(), adds(31, 0x68, 0),
     br_cond(IA64_ALT_DTLB_VECTOR,
             IA64_ALT_DTLB_VECTOR + 0x10)),
    (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
     br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
             IA64_ALT_DTLB_VECTOR + 0x10)),
    (0x300, 0x00, 0x123456789a, 0,
     0),
], {
    "ip": IA64_ALT_DTLB_VECTOR + 0x10,
    "exception": IA64_EXCP_NONE,
    "r31": 0x68,
}, entry=0x10)

test_region7_untranslated_user_data_faults = require_registers(
    "region7_untranslated_user_data_faults", [
        (0x10, *movl_mlx(19, (1 << 13) | (1 << 17) |
                         (3 << 32) | (1 << 44))),
        (0x20, *movl_mlx(3, 0xe000000000000300)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x08, ld8(31, 3), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
        (0x1000, 0x10, nop_m(), adds(31, 0x6e, 0),
         br_cond(0x1000, 0x1010)),
        (0x1010, 0x10, nop_m(), nop_i(),
         br_cond(0x1010, 0x1010)),
        (0x300, 0x00, 0x123456789a, 0,
         0),
    ], {
        "ip": 0x1010,
        "exception": IA64_EXCP_NONE,
        "r31": 0x6e,
    }, entry=0x10)

test_region7_loader_scratch_store_load = require_registers("region7_loader_scratch_store_load", [
    *dtr_setup_bundles(0x10, REGION7_SCRATCH_VA, REGION7_SCRATCH_PA),
    (0x70, *movl_mlx(3, REGION7_SCRATCH_VA)),
    (0x80, *movl_mlx(4, REGION7_SCRATCH_DATA)),
    (0x90, 0x00, ssm(1 << 17), nop_i(),
     nop_i()),
    (0xa0, 0x08, st8(3, 4), ld8(31, 3),
     nop_i()),
    (0xb0, 0x10, nop_m(), nop_i(),
     br_cond(0xb0, 0xb0)),
], {
    "ip": 0xb0,
    "exception": IA64_EXCP_NONE,
    "r31": REGION7_SCRATCH_DATA,
}, entry=0x10)

test_region7_dtr_controls_data_mapping = require_registers(
    "region7_dtr_controls_data_mapping", [
        *dtr_setup_bundles(0x10, 0xe000000081000430, 0x1000430,
                           page_shift=22, slot=2),
        (0x70, *movl_mlx(3, 0xe000000081000430)),
        (0x80, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x90, 0x08, ld8(31, 3), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x1000430, 0x00, 0x123456789abcdef0, 0,
         0),
        (0x81000430, 0x00, 0xfedcba9876543210, 0,
         0),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r31": bundle_words(0x00, 0x123456789abcdef0, 0, 0)[0],
    }, entry=0x10)

test_region7_nonzero_rid_requires_translation = require_registers(
    "region7_nonzero_rid_requires_translation", [
        (0x10, *movl_mlx(17, 0xe000000000000300)),
        (0x20, *movl_mlx(18, (1 << 8) | (13 << 2))),
        (0x30, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x50, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x60, 0x08, ld8(31, 17), nop_i(),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x1000, 0x10, mov_m_cr_gr(31, 21), nop_i(),
         br_cond(0x1000, 0x1010)),
        (0x1010, 0x10, nop_m(), nop_i(),
         br_cond(0x1010, 0x1010)),
        (0x300, 0x00, 0x123456789a, 0,
         0),
    ], {
        "ip": 0x1010,
        "exception": IA64_EXCP_NONE,
        "r31": (1 << 8) | (13 << 2),
    }, entry=0x10)

test_sal_boot_identity_handles_nonzero_region7_rid = require_registers(
    "sal_boot_identity_handles_nonzero_region7_rid", [
        (0x10, *movl_mlx(17, 0xe000000000000300)),
        (0x20, *movl_mlx(18, (1 << 8) | (13 << 2))),
        (0x30, *movl_mlx(2, IA64_FIRMWARE_IVT_BASE)),
        (0x40, 0x00, mov_m_gr_cr(2, 2), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_rr_write(18, 17), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x70, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x80, 0x08, ld8(31, 17), nop_i(),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
        (0x300, 0x00, 0x123456789a, 0,
         0),
    ], {
        "ip": 0x90,
        "exception": IA64_EXCP_NONE,
        "r31": REGION7_DATA,
    }, entry=0x10)

test_sal_boot_identity_does_not_override_explicit_rid_miss = \
    require_registers(
        "sal_boot_identity_does_not_override_explicit_rid_miss", [
            (0x10, *movl_mlx(17, 0xe000000083009af8)),
            (0x20, *movl_mlx(18, (1 << 8) | (24 << 2))),
            (0x30, 0x00, mov_rr_write(18, 17), nop_i(),
             nop_i()),
            *dtr_setup_bundles(0x40, 0xe000000083000000,
                               0x03000000, page_shift=24, slot=1),
            (0xa0, *movl_mlx(18, 0x100730)),
            (0xb0, *movl_mlx(2, IA64_FIRMWARE_IVT_BASE)),
            (0xc0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
            (0xd0, 0x00, mov_m_gr_cr(2, 2), nop_i(),
             nop_i()),
            (0xe0, 0x00, mov_rr_write(18, 17), nop_i(),
             nop_i()),
            (0xf0, 0x00, mov_gr_psr_full(19), nop_i(),
             nop_i()),
            (0x100, 0x08, ld8(31, 17), nop_i(),
             nop_i()),
            (0x110, 0x10, nop_m(), nop_i(),
             br_cond(0x110, 0x110)),
            (IA64_FIRMWARE_IVT_BASE + IA64_ALT_DTLB_VECTOR, 0x10,
             nop_m(), adds(31, 0x6f, 0),
             br_cond(IA64_FIRMWARE_IVT_BASE + IA64_ALT_DTLB_VECTOR,
                     IA64_FIRMWARE_IVT_BASE + IA64_ALT_DTLB_VECTOR + 0x10)),
            (IA64_FIRMWARE_IVT_BASE + IA64_ALT_DTLB_VECTOR + 0x10, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_FIRMWARE_IVT_BASE + IA64_ALT_DTLB_VECTOR + 0x10,
                     IA64_FIRMWARE_IVT_BASE + IA64_ALT_DTLB_VECTOR + 0x10)),
        ], {
            "ip": IA64_FIRMWARE_IVT_BASE + IA64_ALT_DTLB_VECTOR + 0x10,
            "exception": IA64_EXCP_NONE,
            "r31": 0x6f,
        }, entry=0x10)

test_region7_untranslated_high_va_faults = require_registers(
    "region7_untranslated_high_va_faults", [
    (0x10, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 44))),
    (0x20, *movl_mlx(3, 0xfffffffffffc0000)),
    (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
     nop_i()),
    (0x40, 0x08, ld8(31, 3), nop_i(),
     nop_i()),
    (0x1000, 0x10, nop_m(), adds(31, 0x6d, 0),
     br_cond(0x1000, 0x1010)),
    (0x1010, 0x10, nop_m(), nop_i(),
     br_cond(0x1010, 0x1010)),
], {
    "ip": 0x1010,
    "exception": IA64_EXCP_NONE,
    "r31": 0x6d,
}, entry=0x10)

test_region6_untranslated_data_faults = require_registers(
    "region6_untranslated_data_faults", [
    (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
    (0x20, *movl_mlx(3, 0xc000000000000300)),
    (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
     nop_i()),
    (0x40, 0x08, ld8(31, 3), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
    (IA64_ALT_DTLB_VECTOR, 0x10, nop_m(), adds(31, 0x69, 0),
     br_cond(IA64_ALT_DTLB_VECTOR,
             IA64_ALT_DTLB_VECTOR + 0x10)),
    (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
     br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
             IA64_ALT_DTLB_VECTOR + 0x10)),
    (0x300, 0x00, 0x123456789a, 0,
     0),
], {
    "ip": IA64_ALT_DTLB_VECTOR + 0x10,
    "exception": IA64_EXCP_NONE,
    "r31": 0x69,
}, entry=0x10)

test_region6_untranslated_user_data_faults = require_registers(
    "region6_untranslated_user_data_faults", [
        (0x10, *movl_mlx(19, (1 << 13) | (1 << 17) |
                         (3 << 32) | (1 << 44))),
        (0x20, *movl_mlx(3, 0xc000000000000300)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x40, 0x08, ld8(31, 3), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
        (0x1000, 0x10, nop_m(), adds(31, 0x6f, 0),
         br_cond(0x1000, 0x1010)),
        (0x1010, 0x10, nop_m(), nop_i(),
         br_cond(0x1010, 0x1010)),
        (0x300, 0x00, 0x123456789a, 0,
         0),
    ], {
        "ip": 0x1010,
        "exception": IA64_EXCP_NONE,
        "r31": 0x6f,
    }, entry=0x10)

test_region6_high_dtr_tpa_decode = require_registers(
    "region6_high_dtr_tpa_decode", [
        *dtr_setup_bundles(0x10, 0xc00080000ff280a1, 0x5080a1),
        (0x70, *movl_mlx(3, 0xc00080000ff280a1)),
        (0x80, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x90, 0x00, tpa(31, 3, bit36=1), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r31": 0x5080a1,
    }, entry=0x10)

test_region6_local_sapic_store = require_registers("region6_local_sapic_store", [
    *dtr_setup_bundles(0x10, 0xc0000000fee00000, 0xfee00000,
                       pte_flags=DTR_PTE_UC),
    (0x70, *movl_mlx(3, 0xc0000000fee00000)),
    (0x80, *movl_mlx(4, 0xef)),
    (0x90, 0x10, ssm(1 << 17), nop_i(),
     br_cond(0x90, 0xa0)),
    (0xa0, 0x00, st8(3, 4), nop_i(),
     nop_i()),
    (0xb0, 0x00, mov_m_cr_gr(30, IA64_CR_SAPIC_IRR3), nop_i(),
     nop_i()),
    (0xc0, 0x10, nop_m(), nop_i(),
     br_cond(0xc0, 0xc0)),
], {
    "ip": 0xc0,
    "exception": IA64_EXCP_NONE,
    "r30": 1 << 47,
}, entry=0x10)

test_region6_processor_interrupt_block_inta_read = require_registers(
    "region6_processor_interrupt_block_inta_read", [
        *dtr_setup_bundles(0x10, 0xc0000000fefe0000, 0xfefe0000,
                           pte_flags=DTR_PTE_UC),
        (0x70, *movl_mlx(3, 0xc0000000fefe0000)),
        (0x80, 0x10, ssm(1 << 17), nop_i(),
         br_cond(0x80, 0x90)),
        (0x90, 0x00, ld1(31, 3), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r31": 0,
    }, entry=0x10)

test_region6_processor_interrupt_block_xtp_store = require_registers(
    "region6_processor_interrupt_block_xtp_store", [
        *dtr_setup_bundles(0x10, 0xc0000000fefe0008, 0xfefe0008,
                           pte_flags=DTR_PTE_UC),
        (0x70, *movl_mlx(3, 0xc0000000fefe0008)),
        (0x80, *movl_mlx(4, 0xd0)),
        (0x90, 0x10, ssm(1 << 17), nop_i(),
         br_cond(0x90, 0xa0)),
        (0xa0, 0x00, st1_postinc(3, 4, 0), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_cr_gr(30, IA64_CR_SAPIC_IRR3), nop_i(),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r30": 0,
    }, entry=0x10)

test_firmware_identity_under_translation = require_registers(
    "firmware_identity_under_translation", [
        (0x10, *movl_mlx(2, 0x130000)),
        (0x20, *movl_mlx(3, IA64_FIRMWARE_IVT_BASE)),
        (0x30, 0x00, mov_m_gr_cr(3, 2), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(19, (1 << 17) | (1 << 36))),
        (0x50, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x50, 0x100000)),
        (0x100000, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0x100010, 0x10, nop_m(), nop_i(),
         br_cond(0x100010, 0x100010)),
        (0x130000, 0x00, 0x1122334455667788, 0,
         0),
    ], {
        "ip": 0x100010,
        "exception": IA64_EXCP_NONE,
        "r31": FW_IDENTITY_DATA,
    }, entry=0x10)

test_firmware_identity_ends_after_iva_handoff = require_registers(
    "firmware_identity_ends_after_iva_handoff", [
        *dtr_setup_bundles(0x10, 0x130000, 0x4130000),
        (0x70, *movl_mlx(3, 0x130000)),
        (0x80, 0x00, ssm(1 << 17), nop_i(),
         nop_i()),
        (0x90, 0x08, ld8(30, 3), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(2, 0x4000000)),
        (0xb0, 0x00, mov_m_gr_cr(2, 2), nop_i(),
         nop_i()),
        (0xc0, 0x08, ld8(31, 3), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (0x130000, 0x00, 0x1122334455667788, 0,
         0),
        (0x4130000, 0x00, 0x8877665544332211, 0,
         0),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r30": bundle_words(0x00, 0x1122334455667788, 0, 0)[0],
        "r31": bundle_words(0x00, 0x8877665544332211, 0, 0)[0],
    }, entry=0x10)

test_firmware_runtime_identity_after_iva_handoff = require_registers(
    "firmware_runtime_identity_after_iva_handoff", [
        (0x10, *movl_mlx(2, 0x130000)),
        (0x20, *movl_mlx(3, 0x4000000)),
        (0x30, 0x00, mov_m_gr_cr(3, 2), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(19, (1 << 17) | (1 << 36))),
        (0x50, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x50, 0x100000)),
        (0x100000, 0x00, ld8(31, 2), nop_i(),
         nop_i()),
        (0x100010, 0x10, nop_m(), nop_i(),
         br_cond(0x100010, 0x100010)),
        (0x130000, 0x00, 0x1122334455667788, 0,
         0),
    ], {
        "ip": 0x100010,
        "exception": IA64_EXCP_NONE,
        "r31": FW_IDENTITY_DATA,
    }, entry=0x10)

test_firmware_identity_does_not_override_user_mapping = require_registers(
    "firmware_identity_does_not_override_user_mapping", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE | (3 << 7))),
        (0x20, *movl_mlx(19, (1 << 36) | IA64_PSR_CPL3)),
        (0x30, *movl_mlx(20, IA64_FW_IDENTITY_BASE)),
        (0x40, *movl_mlx(21, 0x4000000)),
        (0x50, 0x00, adds(7, LOW_VECTOR_ITIR, 0), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x80, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(21, 2), nop_i(),
         nop_i()),
        (0xa0, 0x00, srlz_i(), nop_i(),
         nop_i()),
        *rfi_to_gr(0xb0, 19, 20),
        (IA64_FW_IDENTITY_BASE, 0x10, nop_m(), adds(31, 0x66, 0),
         br_cond(IA64_FW_IDENTITY_BASE,
                 IA64_FW_IDENTITY_BASE + 0x10)),
        (IA64_FW_IDENTITY_BASE + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_FW_IDENTITY_BASE + 0x10,
                 IA64_FW_IDENTITY_BASE + 0x10)),
        (0x4000000, 0x10, nop_m(), adds(31, 0x55, 0),
         br_cond(IA64_FW_IDENTITY_BASE,
                 IA64_FW_IDENTITY_BASE + 0x10)),
        (0x4000010, 0x10, nop_m(), nop_i(),
         br_cond(IA64_FW_IDENTITY_BASE + 0x10,
                 IA64_FW_IDENTITY_BASE + 0x10)),
    ], {
        "ip": IA64_FW_IDENTITY_BASE + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x55,
    }, entry=0x10)


test_rfi_restores_translation_bits = require_registers(
    "rfi_restores_translation_bits", [
        (0x10, *movl_mlx(19, (1 << 17) | (1 << 27) | (1 << 36))),
        (0x20, *movl_mlx(20, 0x70)),
        (0x30, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x30, 0x100000)),
        (0x100000, 0x00, mov_m_gr_cr(0, 16), nop_i(),
         nop_i()),
        (0x100010, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x100020, 0x10, mov_m_gr_cr(0, 23), nop_i(),
         rfi_b()),
        (0x70, 0x00, mov_m_psr_gr(31), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {"ip": 0x80, "exception": IA64_EXCP_NONE, "r31": 0}, entry=0x10)

test_mov_rr_indexed_decode = require_registers("mov_rr_indexed_decode", [
    (0x10, *movl_mlx(17, 0xa000000000000000)),
    (0x20, 0x00, adds(16, 0x539, 0), nop_i(),
     nop_i()),
    (0x30, 0x00, mov_rr_write(16, 17, ignored36=1), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_rr_read(29, 17, ignored36=1), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r29": 0x539}, entry=0x10)

test_ptc_e_purges_data_tc_on_srlz_i = require_registers(
    "ptc_e_purges_data_tc_on_srlz_i", [
        (0x10, *movl_mlx(17, PERCPU_ADDR)),
        (0x20, *movl_mlx(18, 0x00100000052c0661)),
        (0x30, *movl_mlx(19, REGION7_GRANULE_RR)),
        (0x40, 0x00, mov_rr_write(19, 17), nop_i(),
         nop_i()),
        (0x50, 0x00, adds(7, PERCPU_ITIR, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(17, 20), nop_i(),
         nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x90, 0x00, ptc_e(17), nop_i(),
         nop_i()),
        (0xa0, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0xc0, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0xd0, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0xe0, 0x00, ld8(31, 17), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        (IA64_ALT_DTLB_VECTOR, 0x10, nop_m(), adds(31, 0x6e, 0),
         br_cond(IA64_ALT_DTLB_VECTOR,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
        (0x52c0000, 0x00, 0x123456789abcdef0, 0,
         0),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x6e,
    }, entry=0x10)

test_percpu_alt_dtlb_uses_updated_kr3_after_ptc_e = require_registers(
    "percpu_alt_dtlb_uses_updated_kr3_after_ptc_e", [
        (0x10, *movl_mlx(17, PERCPU_ADDR + 0x4b8)),
        (0x20, *movl_mlx(18, 0x00100000052c0661)),
        (0x30, *movl_mlx(19, REGION7_GRANULE_RR)),
        (0x40, 0x00, mov_rr_write(19, 17), nop_i(),
         nop_i()),
        (0x50, 0x00, adds(7, PERCPU_ITIR, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(16, PERCPU_ADDR)),
        (0x80, 0x00, mov_m_gr_cr(16, 20), nop_i(),
         nop_i()),
        (0x90, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xa0, 0x00, ptc_e(17), nop_i(),
         nop_i()),
        (0xb0, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(20, 0x1140000)),
        (0xd0, 0x00, mov_m_gr_ar(20, 3), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0xf0, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x110, 0x00, ld8(31, 17), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(16, 20), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_ar_gr(19, 3), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, *movl_mlx(26, 0x40000)),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00, sub_reg(19, 19, 26), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x00, adds(21, 0x661, 0), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x50, 0x00, or_reg(19, 19, 21), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x60, 0x00, adds(25, PERCPU_ITIR, 0),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x70, 0x00, mov_m_gr_cr(25, 21), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x80, 0x00, itc_d(19), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x90, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x52c04b8, 0x00, 0x1111111111111111, 0,
         0),
        (0x11004b8, 0x00, PERCPU_NEW_DATA, 0,
         0),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r31": PERCPU_NEW_DATA_LOW,
    }, entry=0x10)

def test_srlz_i_without_pending_itlb_change_keeps_tb_cache(qemu):
    # The srlz.i loop is not the entry bundle: the harness stops polling when
    # it sees the loop's address, and at the entry address it could see that
    # before the vCPU had translated anything ("TB count" 0).
    stats, output = run_program_jit(qemu, [
        (0x10, 0x00, nop_m(), nop_i(), nop_i()),
        (0x20, 0x10, nop_m(), srlz_i(),
         br_cond(0x20, 0x20)),
    ], entry=0x10)
    if stats.get("TB count", 0) < 1:
        raise AssertionError(f"missing translated TB:\n{output}")
    if stats.get("TB flush count") != 0:
        raise AssertionError(f"srlz.i caused TB flush:\n{output}")


def test_itlb_mapping_change_keeps_reusable_tb_cache(qemu):
    stats, output = run_program_jit(qemu, [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(19, 0x8000)),
        (0x30, 0x00, adds(7, LOW_VECTOR_ITIR, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(19, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], entry=0x10)
    if stats.get("TB count", 0) < 1:
        raise AssertionError(f"missing translated TB:\n{output}")
    if stats.get("TB flush count") != 0:
        raise AssertionError(
            f"instruction mapping change discarded reusable TBs:\n{output}")

_fc_patch_low, _fc_patch_high = bundle_words(
    0x11, nop_m(), adds(31, 2, 0), br_cond(0x100, 0x150)
)

test_fc_i_invalidates_translated_target = require_registers(
    "fc_i_invalidates_translated_target", [
        (0x10, 0x10, nop_m(), nop_i(),
         br_cond(0x10, 0x100)),
        (0x40, *movl_mlx(16, 0x100)),
        (0x50, *movl_mlx(17, _fc_patch_low)),
        (0x60, *movl_mlx(18, _fc_patch_high)),
        (0x70, 0x00, st8(16, 17), adds(19, 8, 16),
         nop_i()),
        (0x80, 0x00, st8(19, 18), nop_i(),
         nop_i()),
        (0x90, 0x10, fc_i(16), nop_i(),
         br_cond(0x90, 0xa0)),
        (0xa0, 0x00, sync_i(), nop_i(),
         nop_i()),
        (0xb0, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0x100)),
        (0x100, 0x11, nop_m(), adds(30, 1, 0),
         br_cond(0x100, 0x40)),
        (0x150, 0x10, nop_m(), nop_i(),
         br_cond(0x150, 0x150)),
    ], {
        "ip": 0x150,
        "exception": IA64_EXCP_NONE,
        "r30": 1,
        "r31": 2,
    }, entry=0x10)

_fc_line_patch_low, _fc_line_patch_high = bundle_words(
    0x11, nop_m(), adds(31, 2, 0), br_cond(0x120, 0x180)
)

test_fc_i_invalidates_translated_cache_line = require_registers(
    "fc_i_invalidates_translated_cache_line", [
        (0x10, 0x10, nop_m(), nop_i(),
         br_cond(0x10, 0x120)),
        (0x40, *movl_mlx(16, 0x120)),
        (0x50, *movl_mlx(17, _fc_line_patch_low)),
        (0x60, *movl_mlx(18, _fc_line_patch_high)),
        (0x70, *movl_mlx(20, 0x100)),
        (0x80, 0x00, cmp4_eq_imm(6, 7, 1, 30), nop_i(),
         br_cond(0x80, 0x190, qp=7)),
        (0x90, 0x00, st8(16, 17), adds(19, 8, 16),
         nop_i()),
        (0xa0, 0x00, st8(19, 18), nop_i(),
         nop_i()),
        (0xb0, 0x10, fc_i(20), nop_i(),
         br_cond(0xb0, 0xc0)),
        (0xc0, 0x00, sync_i(), nop_i(),
         nop_i()),
        (0xd0, 0x00, srlz_i(), nop_i(),
         nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_cond(0xe0, 0x120)),
        (0x120, 0x11, nop_m(), adds(30, 1, 30),
         br_cond(0x120, 0x40)),
        (0x180, 0x10, nop_m(), nop_i(),
         br_cond(0x180, 0x180)),
        (0x190, 0x10, nop_m(), nop_i(),
         br_cond(0x190, 0x190)),
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "r30": 1,
        "r31": 2,
    }, entry=0x10)

test_fc_i_unimplemented_physical_address_faults = require_registers(
    "fc_i_unimplemented_physical_address_faults", [
        (0x10, *movl_mlx(16, 1 << IA64_IMPL_PA_BITS)),
        (0x20, *movl_mlx(19, IA64_PSR_IC)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x01, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x00, fc_i(16), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 20), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x30,
                 IA64_GENERAL_VECTOR + 0x30)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r8": 0x50,
        "r9": (IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_R |
               IA64_ISR_NA | 1),
        "r10": 1 << IA64_IMPL_PA_BITS,
    }, entry=0x10)

test_fc_i_translation_miss_raises_nonaccess_alt_dtlb = require_registers(
    "fc_i_translation_miss_raises_nonaccess_alt_dtlb", [
        (0x10, *movl_mlx(16, HIGH_TR_BASE + 0x90000)),
        (0x20, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x00, fc_i(16), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_ALT_DTLB,
        "fault_ip": 0x50,
        "r30": HIGH_TR_BASE + 0x90000,
        "r31": IA64_ISR_NA | IA64_ISR_R | 1,
    }, entry=0x10)

test_fc_i_cpl0_ignores_key_and_access_bit = require_registers(
    "fc_i_cpl0_ignores_key_and_access_bit", [
        (0x10, *movl_mlx(2, KEY_TEST_VA)),
        (0x20, *movl_mlx(16, KEY_TEST_RR)),
        (0x30, *movl_mlx(18, LOW_VECTOR_TR_PTE & ~PTE_ACCESSED)),
        (0x40, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x50, 0x00, mov_rr_write(16, 0), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(2, 20), nop_i(), nop_i()),
        (0x80, 0x00, itc_d(18), nop_i(), nop_i()),
        (0x90, *movl_mlx(19, KEY_TEST_PSR)),
        (0xa0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xa0, 0xb0)),
        (0xb0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xc0, 0x00, fc_i(2), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_fc_i_page_not_present_is_not_silently_ignored = require_registers(
    "fc_i_page_not_present_is_not_silently_ignored", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_WB & ~1),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(16, HIGH_TR_BASE + 0x208)),
        (0xb0, 0x00, fc_i(16), nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_PAGE_NOT_PRESENT_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
                 IA64_PAGE_NOT_PRESENT_VECTOR + 0x20)),
    ], {
        "ip": IA64_PAGE_NOT_PRESENT_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_PAGE_NOT_PRESENT,
        "fault_ip": 0xb0,
        "r30": HIGH_TR_BASE + 0x208,
        "r31": IA64_ISR_NA | IA64_ISR_R | 1,
    }, entry=0x10)

test_fc_i_natpage_reports_fc_nonaccess_code = require_registers(
    "fc_i_natpage_reports_fc_nonaccess_code", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000,
                           pte_flags=DTR_PTE_NATPAGE),
        (0x70, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(16, HIGH_TR_BASE + 0x208)),
        (0xb0, 0x00, fc_i(16), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_NAT_CONSUMPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_NAT_CONSUMPTION_VECTOR + 0x20,
                 IA64_NAT_CONSUMPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_NAT_CONSUMPTION_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_NAT_CONSUMPTION,
        "fault_ip": 0xb0,
        "r30": HIGH_TR_BASE + 0x208,
        "r31": IA64_ISR_NA | IA64_ISR_R | 0x21,
    }, entry=0x10)

test_fc_i_cpl3_access_rights_fault_is_nonaccess = require_registers(
    "fc_i_cpl3_access_rights_fault_is_nonaccess", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, *movl_mlx(
            19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_CPL3)),
        (0x80, *movl_mlx(20, 0xb0)),
        *rfi_to_gr(0x90, 19, 20),
        (0xb0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xc0, *movl_mlx(16, HIGH_TR_BASE + 0x208)),
        (0xd0, 0x00, fc_i(16), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR, 0x00,
         mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_DATA_ACCESS_VECTOR + 0x20,
                 IA64_DATA_ACCESS_VECTOR + 0x20)),
    ], {
        "ip": IA64_DATA_ACCESS_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_DATA_ACCESS,
        "fault_ip": 0xd0,
        "r30": HIGH_TR_BASE + 0x208,
        "r31": IA64_ISR_NA | IA64_ISR_R | 1,
    }, entry=0x10)



# zx1 Memory1: DRAM that the machine aliases from backing offset 1 GiB.
FC_HIGH_RAM_TARGET = 0x4040210000
FC_ABOVE_4G_RAM_TARGET = 0x100100000


def test_fc_i_high_ram_invalidates_translated_target(qemu):
    stats, output = run_program_jit(qemu, [
        (0x10, *movl_mlx(16, FC_HIGH_RAM_TARGET)),
        (0x20, *movl_mlx(17, 0x60)),
        (0x30, 0x00, nop_m(), mov_br_gr(1, 17),
         mov_br_gr(2, 16)),
        (0x40, 0x10, nop_m(), nop_i(), br_indirect(2)),
        (0x60, 0x10, fc_i(16), nop_i(), br_cond(0x60, 0x70)),
        (0x70, 0x01, sync_i(), nop_i(), nop_i()),
        (0x80, 0x01, srlz_i(), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x90)),
        (FC_HIGH_RAM_TARGET, 0x10, nop_m(), adds(30, 1, 0),
         br_indirect(1)),
    ], entry=0x10, terminal_ip=0x90, memory="2G")
    if stats.get("TB invalidate count", 0) < 1:
        raise AssertionError(
            "fc.i did not invalidate code in aliased high RAM:\n" + output)


def test_fc_i_above_4g_ram_invalidates_translated_target(qemu):
    stats, output = run_program_jit(qemu, [
        (0x10, *movl_mlx(16, FC_ABOVE_4G_RAM_TARGET)),
        (0x20, *movl_mlx(17, 0x60)),
        (0x30, 0x00, nop_m(), mov_br_gr(1, 17),
         mov_br_gr(2, 16)),
        (0x40, 0x10, nop_m(), nop_i(), br_indirect(2)),
        (0x60, 0x10, fc_i(16), nop_i(), br_cond(0x60, 0x70)),
        (0x70, 0x01, sync_i(), nop_i(), nop_i()),
        (0x80, 0x01, srlz_i(), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x90)),
        (FC_ABOVE_4G_RAM_TARGET, 0x10, nop_m(), adds(30, 1, 0),
         br_indirect(1)),
    ], entry=0x10, terminal_ip=0x90, memory="8G")
    if stats.get("TB invalidate count", 0) < 1:
        raise AssertionError(
            "fc.i did not invalidate code above 4 GiB RAM:\n" + output)

test_no_ic_data_access_enters_vector_with_ni = require_registers(
    "no_ic_data_access_enters_vector_with_ni",
    [
        (0x10, *movl_mlx(16, 0x40000)),
        (0x20, *movl_mlx(17, 12 << 2)),
        (0x30, *movl_mlx(18, 0x40201)),
        (0x40, *movl_mlx(20, 0x1111222233334444)),
        (0x50, *movl_mlx(21, 0x5555666677778888)),
        (0x60, 0x00, mov_m_gr_cr(16, 20), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(17, 21), adds(5, 0, 0), nop_i()),
        (0x80, 0x00, itr_d(5, 18), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
        (0xb0, 0x00, ssm(1 << 17), nop_i(), nop_i()),
        (0xc0, 0x00, st8(16, 0), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR, 0x00, mov_m_cr_gr(8, 17), nop_i(),
         nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x10, 0x00, mov_m_cr_gr(9, 19),
         nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x20, 0x00, mov_m_cr_gr(10, 20),
         nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DATA_ACCESS_VECTOR + 0x30,
                 IA64_DATA_ACCESS_VECTOR + 0x30)),
    ],
    {
        "ip": IA64_DATA_ACCESS_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r8": IA64_ISR_W | IA64_ISR_NI,
        "r9": 0x1111222233334444,
        "r10": 0x5555666677778888,
    },
)


# ld.s deferral by qualification (SDM Vol 2 5.5.5): conditions that Table 5-3
# does not preclude defer one by one under Table 5-4, and the highest that
# does not defer faults.  From upstream ce10bcd0.
def speculative_translation_fault_case(name, pte, pkr, dcr, fault, vector,
                                       *, recovery=True, collect=True,
                                       load=ld8_s):
    psr = IA64_PSR_DT | IA64_PSR_IT | IA64_PSR_PK | IA64_PSR_CPL3
    if collect:
        psr |= IA64_PSR_IC
    code_pte = (LOW_VECTOR_TR_PTE & ~PTE_ED) | (3 << 7)
    if recovery:
        code_pte |= PTE_ED
    bundles = [
        (0x10, *movl_mlx(18, code_pte)),
        (0x20, *movl_mlx(23, pte)),
        (0x30, *movl_mlx(19, psr)),
        (0x40, *movl_mlx(20, dcr)),
        (0x50, *movl_mlx(2, 0x20000)),
        (0x60, *movl_mlx(4, IA64_PKR_VALID)),
        (0x70, 0x00, adds(7, 16 << 2, 0), adds(5, 5, 0), nop_i()),
        (0x80, 0x08, mov_m_gr_cr(7, 21), mov_m_gr_cr(0, 20), nop_i()),
        (0x90, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(20, 0), adds(3, 0, 0), nop_i()),
        (0xb0, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(), nop_i()),
        (0xc0, *movl_mlx(4, pkr)),
        (0xd0, 0x00, nop_m(), adds(3, 1, 0), nop_i()),
        (0xe0, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(), nop_i()),
        (0xf0, *movl_mlx(7, KEY_TEST_ITIR)),
        (0x100, 0x00, mov_m_gr_cr(7, 21), adds(6, 6, 0), nop_i()),
        (0x110, 0x00, mov_m_gr_cr(2, 20), nop_i(), nop_i()),
        (0x120, 0x00, itr_d(6, 23), nop_i(), nop_i()),
        (0x130, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x140, 0x00, srlz_d(), adds(31, 0x430, 0), nop_i()),
        *rfi_to_gr(0x150, 19, 31),
        (0x4000430, 0x00, load(31, 2), nop_i(), nop_i()),
        (0x4000440, 0x10, nop_m(), nop_i(), br_cond(0x440, 0x440)),
    ]
    if fault is None:
        expected = {"ip": 0x440, "exception": IA64_EXCP_NONE, "r31_nat": 1}
    else:
        bundles += [
            (0x4000000 + vector, 0x00, mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (0x4000000 + vector + 0x10, 0x00, mov_m_cr_gr(9, 20), nop_i(), nop_i()),
            (0x4000000 + vector + 0x20, 0x00, mov_m_cr_gr(10, 17), nop_i(), nop_i()),
            (0x4000000 + vector + 0x30, 0x10, nop_m(), nop_i(),
             br_cond(vector + 0x30, vector + 0x30)),
        ]
        isr = IA64_ISR_R
        if load is ld8_s:
            isr |= IA64_ISR_SP
        if recovery:
            isr |= IA64_ISR_ED
        expected = {"ip": vector + 0x30, "exception": IA64_EXCP_NONE,
                    "fault_code": fault, "r8": 0x430, "r9": 0x20000,
                    "r10": isr}
    return require_registers(name, bundles, expected, entry=0x10)


_DEF_READABLE = LOW_VECTOR_TR_PTE | (3 << 7)
_DEF_NO_RIGHTS = LOW_VECTOR_TR_PTE
_DEF_DR = 1 << 12
_DEF_DP = 1 << 9
_DEFER_SCENARIOS = [
    ("key_miss_then_rights", _DEF_NO_RIGHTS, 0, IA64_DCR_DK, IA64_EXCP_DATA_ACCESS, IA64_DATA_ACCESS_VECTOR, {}),
    ("key_miss_then_access_bit", _DEF_READABLE & ~PTE_ACCESSED, 0, IA64_DCR_DK, IA64_EXCP_DATA_ACCESS_BIT, IA64_DATA_ACCESS_BIT_VECTOR, {}),
    ("key_permission_then_rights", _DEF_NO_RIGHTS, KEY_TEST_PKR | IA64_PKR_RD, IA64_DCR_DX, IA64_EXCP_DATA_ACCESS, IA64_DATA_ACCESS_VECTOR, {}),
    ("key_permission_then_access_bit", _DEF_READABLE & ~PTE_ACCESSED, KEY_TEST_PKR | IA64_PKR_RD, IA64_DCR_DX, IA64_EXCP_DATA_ACCESS_BIT, IA64_DATA_ACCESS_BIT_VECTOR, {}),
    ("rights_then_access_bit", _DEF_NO_RIGHTS & ~PTE_ACCESSED, KEY_TEST_PKR, _DEF_DR, IA64_EXCP_DATA_ACCESS_BIT, IA64_DATA_ACCESS_BIT_VECTOR, {}),
    ("natpage_then_key_miss", _DEF_READABLE | (7 << 2), 0, 0, IA64_EXCP_DATA_KEY_MISS, IA64_DATA_KEY_MISS_VECTOR, {}),
    ("natpage_then_key_permission", _DEF_READABLE | (7 << 2), KEY_TEST_PKR | IA64_PKR_RD, 0, IA64_EXCP_KEY_PERMISSION, IA64_KEY_PERMISSION_VECTOR, {}),
    ("natpage_then_rights", _DEF_NO_RIGHTS | (7 << 2), KEY_TEST_PKR, 0, IA64_EXCP_DATA_ACCESS, IA64_DATA_ACCESS_VECTOR, {}),
    ("natpage_then_access_bit", (_DEF_READABLE | (7 << 2)) & ~PTE_ACCESSED, KEY_TEST_PKR, 0, IA64_EXCP_DATA_ACCESS_BIT, IA64_DATA_ACCESS_BIT_VECTOR, {}),
    ("natpage_key_miss_rights_then_access_bit", (_DEF_NO_RIGHTS | (7 << 2)) & ~PTE_ACCESSED, 0, IA64_DCR_DK | _DEF_DR, IA64_EXCP_DATA_ACCESS_BIT, IA64_DATA_ACCESS_BIT_VECTOR, {}),
    ("not_present_precludes_lower_faults", (_DEF_NO_RIGHTS | (7 << 2)) & ~(1 | PTE_ACCESSED), 0, _DEF_DP, None, None, {}),
    ("all_conditions_defer", (_DEF_NO_RIGHTS | (7 << 2)) & ~PTE_ACCESSED, 0, IA64_DCR_DK | _DEF_DR | IA64_DCR_DA, None, None, {}),
    ("no_recovery", _DEF_NO_RIGHTS & ~PTE_ACCESSED, 0, IA64_DCR_DK | _DEF_DR | IA64_DCR_DA, IA64_EXCP_DATA_KEY_MISS, IA64_DATA_KEY_MISS_VECTOR, {"recovery": False}),
    ("non_speculative", _DEF_NO_RIGHTS & ~PTE_ACCESSED, 0, IA64_DCR_DK | _DEF_DR | IA64_DCR_DA, IA64_EXCP_DATA_KEY_MISS, IA64_DATA_KEY_MISS_VECTOR, {"load": ld8}),
    ("no_collection", (_DEF_NO_RIGHTS | (7 << 2)) & ~PTE_ACCESSED, 0, 0, None, None, {"collect": False}),
]
for _n, _pte, _pkr, _dcr, _f, _v, _kw in _DEFER_SCENARIOS:
    globals()["test_speculative_deferral_" + _n] = speculative_translation_fault_case(
        "speculative_deferral_" + _n, _pte, _pkr, _dcr, _f, _v, **_kw)
DEFER_CASE_NAMES = tuple("speculative_deferral_" + _n for _n, *_ in _DEFER_SCENARIOS)

# A speculative load that hits the TLB may proceed without a walk, but only on
# a speculative page and with PSR.ed and PSR.db clear.  r2 maps the data
# write-back and r3 the same data uncacheable; a plain load of each fills the
# softmmu TLB before the speculative loads.
_SPEC_HIT_WB = 0x2000000000010000
_SPEC_HIT_UC = 0x2000000000014000


def _speculative_hit_case(name, tail, expected):
    bundles = [
        (0x10, *movl_mlx(2, _SPEC_HIT_WB)),
        (0x20, *movl_mlx(3, _SPEC_HIT_UC)),
        (0x30, 0x00, nop_m(), addl(4, 0x10661, 0), adds(6, 14 << 2, 0)),
        (0x40, 0x00, mov_m_gr_cr(6, 21), adds(5, 0x10, 4), adds(7, 1, 0)),
        (0x50, 0x00, mov_m_gr_cr(2, 20), nop_i(), nop_i()),
        (0x60, 0x00, itr_d(0, 4), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(3, 20), nop_i(), nop_i()),
        (0x80, 0x00, itr_d(7, 5), nop_i(), nop_i()),
        (0x90, 0x00, ssm(IA64_PSR_DT), nop_i(), nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xb0, 0x08, ld8(8, 2), ld8(9, 3), nop_i()),
        (0x10000, 0x00, 0x123456789, 0, 0),
    ]
    return require_registers(name, bundles + tail, {
        "exception": IA64_EXCP_NONE, **expected}, entry=0x10)


test_speculative_load_hit_needs_speculative_page = _speculative_hit_case(
    "speculative_load_hit_needs_speculative_page", [
        (0xc0, 0x08, ld8_s(20, 2), ld8_s(21, 3), nop_i()),
        (0xd0, 0x08, ldf8_s(6, 2), ldf8_s(7, 3), nop_i()),
        (0xe0, 0x08, getf_sig(22, 6), getf_sig(23, 7), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
    ], {"ip": 0xf0, "r8": 0x123456789 << 5, "r20": 0x123456789 << 5,
        "r22": 0x123456789 << 5, "r20_nat": 0, "r21_nat": 1, "r22_nat": 0,
        "r23_nat": 1})

# PSR.ed covers one instruction: the load at the return address defers, the
# next one on the same page does not.
test_speculative_load_hit_defers_with_psr_ed = _speculative_hit_case(
    "speculative_load_hit_defers_with_psr_ed", [
        (0xc0, *movl_mlx(19, IA64_PSR_DT | IA64_PSR_ED)),
        (0xd0, 0x00, nop_m(), addl(31, 0x200, 0), nop_i()),
        *rfi_to_gr(0xe0, 19, 31),
        (0x200, 0x08, ld8_s(20, 2), ld8_s(21, 2), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_cond(0x210, 0x210)),
    ], {"ip": 0x210, "r20_nat": 1, "r21_nat": 0})

test_speculative_load_hit_takes_data_debug = _speculative_hit_case(
    "speculative_load_hit_takes_data_debug", [
        (0xc0, *movl_mlx(10, (1 << 63) | (1 << 56) | ((1 << 56) - 1))),
        (0xd0, 0x00, mov_dbr_indexed_write(0, 2), nop_i(), nop_i()),
        (0xe0, 0x00, mov_dbr_indexed_write(7, 10), nop_i(), nop_i()),
        (0xf0, *movl_mlx(11, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_DB)),
        (0x100, 0x00, mov_m_gr_psrl(11), nop_i(), nop_i()),
        (0x110, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x120, 0x00, ld8_s(20, 2), nop_i(), nop_i()),
        (0x130, 0x10, nop_m(), nop_i(), br_cond(0x130, 0x130)),
        (IA64_DEBUG_VECTOR, 0x00, mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (IA64_DEBUG_VECTOR + 0x10, 0x00, mov_m_cr_gr(15, 17), nop_i(),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_DEBUG_VECTOR + 0x20, IA64_DEBUG_VECTOR + 0x20)),
    ], {"ip": IA64_DEBUG_VECTOR + 0x20, "r14": _SPEC_HIT_WB,
        "r15": IA64_ISR_R | IA64_ISR_SP})

GROUP = 'mmu'
# While the firmware IVT serves TLB misses, SAL inserts identity TCs: VA = PA
# with the region bits removed and no bias (SAL 245359-007 3.3.1; the i2000
# SAL_B data-miss handler).  tpa of offset 0x8000_1240 gives 0x8000_1240 in
# region 7 and in region 1 (tpa, because the harness has no RAM at 2 GiB).
test_sal_boot_identity_has_no_bias = require_registers(
    "sal_boot_identity_has_no_bias", [
        (0x10, *movl_mlx(17, 0xe000000080001240)),
        (0x20, *movl_mlx(16, 0x2000000080001240)),
        (0x30, *movl_mlx(18, (1 << 8) | (13 << 2))),
        (0x40, *movl_mlx(2, IA64_FIRMWARE_IVT_BASE)),
        (0x50, 0x00, mov_m_gr_cr(2, 2), nop_i(), nop_i()),
        (0x60, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0x70, 0x00, mov_rr_write(18, 16), nop_i(), nop_i()),
        (0x80, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x90, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0xa0, 0x00, tpa(31, 17), nop_i(), nop_i()),
        (0xb0, 0x00, tpa(30, 16), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r30": 0x80001240,
        "r31": 0x80001240,
    }, entry=0x10)

# SAL's identity TCs serve misses only: a TR the loader inserts while the
# firmware IVT is still active translates its range (SDM Vol 2 4.1.1).  The
# OpenVMS V8.4 loader maps VA 0x2000_0000 to PA 0x400_0000 with an ITR and a
# DTR before it branches to IPB.
test_sal_boot_identity_yields_to_data_tr = require_registers(
    "sal_boot_identity_yields_to_data_tr", [
        (0x10, *movl_mlx(2, IA64_FIRMWARE_IVT_BASE)),
        (0x20, 0x00, mov_m_gr_cr(2, 2), nop_i(), nop_i()),
        *dtr_setup_bundles(0x30, 0x2000000, 0x1000000, page_shift=24,
                           slot=2),
        (0x90, *movl_mlx(3, 0x2000430)),
        (0xa0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0xb0, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0xc0, 0x08, ld8(31, 3), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        (0x1000430, 0x00, 0x123456789abcdef0, 0, 0),
        (0x2000430, 0x00, 0xfedcba9876543210, 0, 0),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r31": bundle_words(0x00, 0x123456789abcdef0, 0, 0)[0],
    }, entry=0x10)

test_sal_boot_identity_yields_to_instruction_tr = require_registers(
    "sal_boot_identity_yields_to_instruction_tr", [
        (0x10, *movl_mlx(2, IA64_FIRMWARE_IVT_BASE)),
        (0x20, 0x00, mov_m_gr_cr(2, 2), nop_i(), nop_i()),
        (0x30, *movl_mlx(18, 0x1000000 | DTR_PTE_WB)),
        (0x40, *movl_mlx(19, 0x2000000)),
        (0x50, 0x00, mov_m_gr_cr(19, 20), adds(21, 24 << 2, 0), nop_i()),
        (0x60, 0x00, mov_m_gr_cr(21, 21), adds(10, 2, 0), nop_i()),
        (0x70, 0x00, itr_i(10, 18), nop_i(), nop_i()),
        (0x80, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x90, *movl_mlx(20, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IT)),
        (0xa0, *movl_mlx(31, 0x2000400)),
        *rfi_to_gr(0xb0, 20, 31),
        (0x1000400, 0x10, nop_m(), adds(30, 0x5a, 0),
         br_cond(0x1000400, 0x1000410)),
        (0x1000410, 0x10, nop_m(), nop_i(), br_cond(0x1000410, 0x1000410)),
        (0x2000400, 0x10, nop_m(), adds(30, 0x77, 0),
         br_cond(0x2000400, 0x2000410)),
        (0x2000410, 0x10, nop_m(), nop_i(), br_cond(0x2000410, 0x2000410)),
    ], {
        "ip": 0x2000410,
        "exception": IA64_EXCP_NONE,
        "r30": 0x5a,
    }, entry=0x10)

# Region 7 has no alias of low memory once the OS owns the IVT: a region-7
# access with no TR, TC or VHPT translation takes an Alternate Data TLB fault
# (SDM Vol 2 5.1.1), whatever its offset.  SAL's identity TCs exist only while
# the firmware IVT serves the misses (SAL 3.3.1).
test_region7_miss_without_sal_takes_alt_dtlb = require_registers(
    "region7_miss_without_sal_takes_alt_dtlb", [
        (0x10, *movl_mlx(17, 0xe000000080001240)),
        (0x20, *movl_mlx(18, (1 << 8) | (13 << 2))),
        (0x30, 0x00, mov_rr_write(18, 17), nop_i(), nop_i()),
        (0x40, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x50, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x60, 0x08, ld8(31, 17), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(30, 20), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10, IA64_ALT_DTLB_VECTOR + 0x10)),
        (0x1240, 0x00, 0x00c0ffee1234abcd, 0, 0),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r30": 0xe000000080001240,
        "r31": 0,
    }, entry=0x10)

CASE_NAMES = DEFER_CASE_NAMES + (
    'ptc_l_merced_unimplemented_va_isr',
    'ptr_d_merced_unimplemented_va_isr',
    'mov_cr_ifa_merced_unimplemented_va_isr',

    'alt_dtlb_preserves_iha',
    'alt_dtlb_when_vhpt_disabled',
    'alt_itlb_preserves_iha',
    'alt_itlb_when_vhpt_disabled',
    'alt_itlb_when_vhpt_ic_disabled',
    'br_ret_cpl_change_does_not_reuse_kernel_tlb',
    'cmpxchg4_acq_region7_store',
    'cmpxchg4_region7_store',
    'data_dirty_rfi_retries_word_store_once',
    'data_dirty_rfi_preserves_bank1_word_store',
    'data_nested_tlb_when_vhpt_ic_disabled',
    'data_physical_uc_bit_aliases_wbl_space',
    'dtlb_fault_itir_uses_region_rid',
    'dtlb_miss_slot1_resumes_without_replaying_slot0',
    'dtr_match_ignores_vrn',
    'exception_preserves_translation_bits',
    'fc_i_above_4g_ram_invalidates_translated_target',
    'fc_i_high_ram_invalidates_translated_target',
    'fc_i_invalidates_translated_cache_line',
    'fc_i_cpl0_ignores_key_and_access_bit',
    'fc_i_cpl3_access_rights_fault_is_nonaccess',
    'fc_i_invalidates_translated_target',
    'fc_i_natpage_reports_fc_nonaccess_code',
    'fc_i_page_not_present_is_not_silently_ignored',
    'fc_i_translation_miss_raises_nonaccess_alt_dtlb',
    'fc_i_unimplemented_physical_address_faults',
    'fetchadd4_alt_dtlb_sets_read_write_isr',
    'firmware_identity_ends_after_iva_handoff',
    'firmware_identity_does_not_override_user_mapping',
    'firmware_identity_under_translation',
    'firmware_runtime_identity_after_iva_handoff',
    'high_ram_above_4g_physical_and_translated_access',
    'ifetch_page_not_present_after_branch_restarts_slot0',
    'ifetch_page_not_present_fallthrough_records_faulting_iip',
    'interruption_serializes_pending_ptr_d',
    'it_only_keeps_data_physical',
    'itlb_uses_instruction_translation_after_data_fill',
    'itc_d_4g_page_size_is_insertable',
    'itc_d_clean_page_read_fill_store_raises_dirty_bit',
    'itc_d_clear_accessed_raises_data_access_bit',
    'itc_d_clear_accessed_store_precedes_access_bit',
    'itc_d_clear_dirty_raises_dirty_bit',
    'itc_d_data_key_miss_raises_key_vector',
    'itc_d_full_tc_replacement_rotates',
    'itc_d_evicted_refill_flushes_host_tlb',
    'ptc_l_purges_displaced_tc_translation',
    'ptc_g_purges_displaced_tc_translation',
    'ptc_e_purges_displaced_tc_translation',
    'tak_miss_drops_displaced_tc_translation',
    'ptr_d_purges_displaced_tc_translation',
    'displaced_tc_with_pending_purge_is_gone_after_srlz',
    'itc_d_64k_page_purges_4k_entries_inside',
    'itc_d_16m_page_purges_4k_entries_inside',
    'itc_d_4k_page_purges_containing_64k_entry',
    'ptc_l_16m_purges_displaced_translation_in_table',
    'ptc_l_16m_purges_displaced_translation_in_victim',
    'ptc_g_16m_purges_displaced_translation_last_page',
    'ptc_l_stops_translated_code_4k',
    'ptc_l_stops_translated_code_16m',
    'ptc_g_before_trailing_nop_and_stop_is_legal',
    'ptc_g_stops_translated_code_16m',
    'exit_to_other_page_follows_new_translation',
    'itc_d_key_permission_store_raises_permission_vector',
    'srlz_d_after_mov_psr_rechooses_next_tb',
    'srlz_d_after_mov_psr_bundle_rechooses_next_tb',
    'itc_d_key_write_disable_survives_load_fill',
    'itc_d_key_read_disable_survives_store_fill',
    'itc_d_key_read_disable_faults_cmpxchg',
    'itc_d_matching_pkr_allows_keyed_load',
    'itc_d_mii_02_slot0_without_stop_is_illegal',
    'itc_d_mii_03_slot0_without_stop_is_illegal',
    'itc_d_nat_pte_consumes',
    'itc_d_not_present_raises_page_fault',
    'itc_d_not_present_rejects_low_itir_reserved_field',
    'itc_d_pl0_user_read_faults',
    'itc_d_present_reserved_itir_field_fault',
    'itc_d_present_reserved_ma_field_fault',
    'itc_d_present_reserved_pte_field_fault',
    'itc_d_preserves_24bit_key',
    'itc_d_psr_da_suppresses_one_data_access_bit',
    'itc_d_replaces_full_tc',
    'itc_d_uses_source_pte_and_cr_ifa',
    'itc_d_virtual_stack_local_passed_as_high_sol_output',
    'itc_i_m_unit_decode',
    'itc_i_present_reserved_pte_field_fault',
    'itc_i_resumes_next_slot_after_tb_exit',
    'itlb_mapping_change_keeps_reusable_tb_cache',
    'itr_d_4g_page_size_is_insertable',
    'itr_d_8k_odd_subpage_store_visible_across_call',
    'itr_d_8k_translation_uses_unrounded_paddr',
    'itr_d_all_tr_slots_survive_tc_churn',
    'itr_d_cached_translation_survives_region_register_write',
    'itr_d_nat_slot_consumes',
    'itr_d_not_present_raises_page_fault',
    'itc_d_madison_accepts_1gb_page',
    'itc_d_merced_rejects_1gb_page',
    'itc_d_merced_unimplemented_ppn_faults',
    'itr_d_merced_unimplemented_ppn_faults',
    'itc_d_madison_accepts_ppn_bit_44',
    'itr_d_reserved_slot_faults',
    'itc_d_psr_ic_raises_illegal_operation',
    'itc_i_psr_ic_raises_illegal_operation',
    'itr_i_psr_ic_raises_illegal_operation',
    'itr_d_psr_ic_precedes_reserved_slot',
    'itr_d_over_purged_tr_keeps_tc',
    'itr_d_slot_replacement_keeps_old_translation_cached',
    'itr_d_slot_uses_low_8_bits',
    'itr_d_uses_slot_register_value',
    'itr_i_8k_translation_uses_unrounded_paddr',
    'itr_i_cached_translation_survives_region_register_write',
    'itr_i_clear_accessed_raises_inst_access_bit',
    'psr_ia_serves_slot0_only',
    'psr_ia_serves_slot2_only',
    'itr_i_indexed_decode',
    'itr_i_instruction_key_miss_raises_key_vector',
    'itr_i_match_ignores_vrn',
    'itr_i_reserved_slot_faults',
    'itr_i_resumes_next_slot_after_tb_exit',
    'itr_i_slot_uses_low_8_bits',
    'itr_i_survives_region_register_write',
    'mov_rr_changes_one_region',
    'mov_rr_changes_a_region_of_many_pages',
    'itr_i_uses_region_rid',
    'lfetch_fault_checks_translation',
    'lfetch_nonfault_suppresses_translation_fault',
    'long_vhpt_not_present_ignores_software_fields',
    'long_vhpt_large_page_high_ram_subword_remap',
    'long_vhpt_same_va_different_rids_refills',
    'long_vhpt_table_tlb_miss_raises_vhpt_translation',
    'long_vhpt_uncacheable_table_aborts_to_dtlb_miss',
    'long_vhpt_unsupported_page_size_aborts_to_dtlb_miss',
    'long_vhpt_thash_ttag_merced',
    'long_vhpt_ttag_keeps_ti_clear_for_wide_rid',
    'long_vhpt_walk_uses_dcr_byte_order',
    'long_vhpt_walk_uses_standard_entry_layout',
    'long_vhpt_walker_does_not_search_collision_chain',
    'natpage_instruction_fetch_raises_nat_consumption',
    'natpage_load_raises_nat_consumption',
    'natpage_short_vhpt_load_raises_nat_consumption',
    'natpage_speculative_load_defers',
    'speculative_load_hit_needs_speculative_page',
    'speculative_load_hit_defers_with_psr_ed',
    'speculative_load_hit_takes_data_debug',
    'speculative_unaligned_itlb_ed_defers',
    'natpage_store_raises_nat_consumption',
    'natpage_unaligned_store_outranks_unaligned',
    'natpage_xchg_raises_nat_consumption',
    'unaligned_store_reports_unaligned_when_mapped',
    'merced_unaligned_uc_store_faults_with_ac',
    'mov_cr_ifa_uda_merced',
    'mov_pkr_duplicate_key_invalidates_old_slot',
    'mov_pkr_indexed_decode',
    'mov_rr_indexed_decode',
    'no_ic_data_access_enters_vector_with_ni',
    'page_access_rights_data',
    'page_access_rights_instruction',
    'percpu_alt_dtlb_uses_updated_kr3_after_ptc_e',
    'probe_dt_disabled_maintenance_bits_grant',
    'lfetch_fault_natpage_isr_code',
    'lfetch_fault_unimplemented_address_isr_code',
    'probe_fault_short_vhpt_not_present_raises_page_fault',
    'probe_natpage_outranks_access_bit',
    'probe_natpage_outranks_access_rights',
    'probe_natpage_outranks_dirty_bit',
    'probe_natpage_outranks_key_miss',
    'probe_natpage_reports_isr_ed_zero',
    'tpa_alt_dtlb_reports_code_page_ed',
    'tpa_unimplemented_address_reports_ed_zero',
    'probe_not_present_outranks_natpage',
    'probe_r_dt_disabled_natpage_raises_nat_consumption',
    'probe_r_fault_ignored_fields_decode',
    'probe_r_dt_disabled_key_read_disable_returns_zero',
    'probe_r_fault_natpage_isr_code',
    'probe_r_fault_unimplemented_address_isr_code',
    'probe_r_fault_natpage_raises_nat_consumption',
    'probe_r_insufficient_privilege_returns_zero',
    'probe_r_natpage_dtr_raises_nat_consumption',
    'probe_r_register_level_nat_consumption',
    'probe_result_clears_destination_nat',
    'probe_rw_fault_natpage_isr_code',
    'probe_stacked_result_survives_call_return',
    'probe_w_clean_page_dirty_bit_not_checked',
    'probe_w_dt_disabled_key_miss_raises_data_key_miss',
    'probe_w_dt_disabled_key_write_disable_returns_zero',
    'probe_w_dt_disabled_ic_clear_miss_raises_data_nested_tlb',
    'probe_w_dt_disabled_miss_raises_alt_dtlb',
    'probe_w_dt_enabled_miss_raises_alt_dtlb',
    'probe_w_imm_decode',
    'probe_w_key_miss_raises_data_key_miss',
    'probe_w_natpage_short_vhpt_walk_raises_nat_consumption',
    'probe_w_register_level_nat_consumption',
    'ptc_e_nat_addr_consumes',
    'ptc_e_purges_data_tc_on_srlz_i',
    'ptc_e_skips_uda_on_merced',
    'ptc_g_source_purge_precedes_same_bundle_srlz_d',
    'ptc_l_4g_page_size_is_purgeable',
    'ptc_l_does_not_clear_local_alat',
    'ptc_l_keeps_nonoverlapping_tc',
    'ptc_l_nat_addr_consumes',
    'ptr_alt_decode',
    'ptr_d_nat_size_consumes',
    'ptr_d_purge_completes_on_srlz_d',
    'ptr_d_purge_invalidates_advanced_load',
    'ptr_i_preserves_non_overlapping_itr',
    'ptr_i_purges_matching_itr_by_address',
    'region6_high_dtr_tpa_decode',
    'region6_local_sapic_store',
    'region6_processor_interrupt_block_inta_read',
    'region6_processor_interrupt_block_xtp_store',
    'region6_short_vhpt_controls_data_mapping',
    'region6_tpa_uses_short_vhpt_mapping',
    'region6_untranslated_data_faults',
    'region6_untranslated_user_data_faults',
    'region7_dtr_controls_data_mapping',
    'region7_loader_scratch_store_load',
    'region7_nonzero_rid_requires_translation',
    'region7_untranslated_data_faults',
    'region7_untranslated_high_va_faults',
    'region7_untranslated_user_data_faults',
    'rfi_restores_translation_bits',
    'rfi_serializes_pending_ptr_d',
    'rfi_serializes_pending_ptr_i',
    'rsm_ic_inflight_dtlb_not_data_nested',
    'rsm_ic_serialized_data_nested_tlb',
    'region7_miss_without_sal_takes_alt_dtlb',
    'sal_boot_identity_does_not_override_explicit_rid_miss',
    'sal_boot_identity_handles_nonzero_region7_rid',
    'sal_boot_identity_has_no_bias',
    'sal_boot_identity_yields_to_data_tr',
    'sal_boot_identity_yields_to_instruction_tr',
    'short_vhpt_entry_not_present_aborts_to_dtlb_miss',
    'short_vhpt_ifetch_read_only_raises_inst_access',
    'short_vhpt_not_present_entry_is_cached',
    'short_vhpt_not_present_raises_page_fault',
    'short_vhpt_reserved_pte_aborts_to_dtlb_miss',
    'short_vhpt_merced_walk_translates',
    'short_vhpt_merced_unimplemented_ppn_aborts_to_dtlb_miss',
    'short_vhpt_thash_decode',
    'short_vhpt_thash_high_region_self_map',
    'short_vhpt_thash_uses_implemented_va_bits',
    'short_vhpt_walk_uses_dcr_byte_order',
    'short_vhpt_walker_ignores_uncacheable_mapping',
    'short_vhpt_walker_reads_table_at_pl0',
    'short_vhpt_walker_rejects_pending_table_purge',
    'speculative_load_defers_region6_vhpt_not_present',
    'speculative_load_walks_short_vhpt_with_ic_clear',
    'speculative_recovery_dcr_da_defers_access_bit',
    'speculative_deferred_access_bit_yields_to_data_debug',
    'speculative_dcr_dd_defers_data_debug',
    'speculative_recovery_dcr_dk_defers_key_miss',
    'speculative_recovery_dcr_dm_defers_tlb_miss',
    'speculative_dcr_dm_needs_itlb_ed',
    'srlz_i_without_pending_itlb_change_keeps_tb_cache',
    'ssm_ic_inflight_dtlb_sets_ni',
    'ssm_ic_inflight_short_vhpt_entry_miss_raises_vhpt',
    'ssm_pk_invalidates_cached_keyless_access',
    'tak_key_one_is_distinct_from_miss',
    'tak_nat_source_consumes_non_access',
    'tak_not_present_dtlb_returns_one',
    'tak_unimplemented_va_does_not_alias_short_vhpt',
    'tak_uses_short_vhpt_walk',
    'tak_vhpt_access_ignores_dbr_read_match',
    'short_vhpt_dbr_read_match_aborts_to_dtlb_miss',
    'short_vhpt_dbr_read_match_precedes_not_present',
    'short_vhpt_dbr_needs_psr_db',
    'short_vhpt_dbr_read_match_aborts_to_itlb_miss',
    'thash_same_reg_unimplemented_va_sets_nat',
    'thash_uses_pta_with_walker_disabled',
    'tpa_dt_disabled_unimplemented_address_faults',
    'tpa_dt_disabled_miss_raises_alt_dtlb',
    'tpa_dt_disabled_miss_with_ic_clear_raises_data_nested_tlb',
    'tpa_dt_disabled_uses_dtlb_entry',
    'tpa_indexed_decode',
    'tpa_ignores_key_and_access_bit',
    'tpa_natpage_reports_nonaccess_without_read',
    'tpa_nat_source_consumes_non_access',
    'tpa_region5_kernel_dtr_large_page',
    'tpa_uses_short_vhpt_walk',
    'translation_hash_m46_ignored_bits_decode',
    'translation_hash_m_unit_decode',
    'translation_hash_nat_source_rules',
    'translation_hash_ops_clear_dest_nat',
)

CASE_METADATA = {
    'interruption_serializes_pending_ptr_d': CaseMetadata(nonterminal_effect_loop=True),
    'itc_d_not_present_rejects_low_itir_reserved_field': CaseMetadata(terminal_is_fault_ip=True),
    'itc_d_present_reserved_itir_field_fault': CaseMetadata(terminal_is_fault_ip=True),
    'itc_d_present_reserved_ma_field_fault': CaseMetadata(terminal_is_fault_ip=True),
    'itc_d_present_reserved_pte_field_fault': CaseMetadata(terminal_is_fault_ip=True),
    'itc_d_merced_rejects_1gb_page': CaseMetadata(terminal_is_fault_ip=True),
    'itr_d_reserved_slot_faults': CaseMetadata(terminal_is_fault_ip=True),
    'itr_i_reserved_slot_faults': CaseMetadata(terminal_is_fault_ip=True),
    'itc_i_present_reserved_pte_field_fault': CaseMetadata(terminal_is_fault_ip=True),
    'itr_i_8k_translation_uses_unrounded_paddr': CaseMetadata(nonterminal_effect_loop=True),
    'itr_i_clear_accessed_raises_inst_access_bit': CaseMetadata(nonterminal_effect_loop=True),
    'ptr_i_purges_matching_itr_by_address': CaseMetadata(nonterminal_effect_loop=True),
    'rsm_ic_inflight_dtlb_not_data_nested': CaseMetadata(nonterminal_effect_loop=True),
    'short_vhpt_walker_rejects_pending_table_purge': CaseMetadata(nonterminal_effect_loop=True),
    'ssm_ic_inflight_dtlb_sets_ni': CaseMetadata(nonterminal_effect_loop=True),
    'ssm_ic_inflight_short_vhpt_entry_miss_raises_vhpt': CaseMetadata(nonterminal_effect_loop=True),
}

CASE_ALIASES = {
}

CASES = bind_cases(GROUP, CASE_NAMES, globals(),
                   aliases=CASE_ALIASES,
                   metadata=CASE_METADATA)
