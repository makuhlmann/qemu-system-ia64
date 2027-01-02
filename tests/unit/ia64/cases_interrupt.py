"""Interrupt, timer, and interruption-delivery microprograms."""

from __future__ import annotations

from .case import (CaseMetadata, CaseObservation, bind_cases)
from .encoding import (
    DTR_PTE_UC,
    DTR_PTE_WB,
    HIGH_TR_BASE,
    IA32_TEST_CSD,
    IA32_TEST_DSD,
    IA32_TEST_GDTD,
    IA64_ALT_DTLB_VECTOR,
    IA64_ALT_ITLB_VECTOR,
    IA64_BREAK_VECTOR,
    IA64_CR_ITM,
    IA64_CR_ITV,
    IA64_LRR_DM_EXTINT,
    IA64_LRR_IPP,
    IA64_LRR_TM,
    IA64_CR_LRR0,
    IA64_CR_SAPIC_EOI,
    IA64_CR_SAPIC_IRR0,
    IA64_CR_SAPIC_IRR3,
    IA64_CR_SAPIC_IVR,
    IA64_CR_SAPIC_TPR,
    IA64_DATA_NESTED_TLB_VECTOR,
    IA64_DCR_BE,
    IA64_DCR_LC,
    IA64_DCR_PP,
    IA64_DATA_ACCESS_VECTOR,
    IA64_DISABLED_FP_VECTOR,
    IA64_EXCP_BREAK,
    IA64_EXCP_DISABLED_ISA_TRANSITION,
    IA64_EXCP_ILLEGAL,
    IA64_EXCP_NONE,
    IA64_EXCP_RESERVED_REG_FIELD,
    IA64_EXCP_RESERVED_TEMPLATE,
    IA64_EXCP_UNALIGNED,
    IA64_GENERAL_VECTOR,
    IA64_IMPL_PA_BITS,
    IA64_IA32_EXCEPTION_VECTOR,
    IA64_IA32_INTERRUPT_VECTOR,
    IA64_IA32_INTERCEPT_VECTOR,
    IA64_ISR_EI_SHIFT,
    IA64_ISR_CODE_SS,
    IA64_ISR_CODE_TB,
    IA64_ISR_CODE_UI,
    IA64_ISR_IR,
    IA64_ISR_NI,
    IA64_ISR_R,
    IA64_ISR_W,
    IA64_ISR_RS,
    IA64_ISR_X,
    IA64_ITC_TICKS_PER_MILLISECOND,
    IA64_LOWER_PRIV_TRANSFER_VECTOR,
    IA64_PSR_AC,
    IA64_PSR_BE,
    IA64_PSR_BN,
    IA64_PSR_CPL3,
    IA64_PSR_DB,
    IA64_PSR_DFH,
    IA64_PSR_DFL,
    IA64_PSR_DI,
    IA64_PSR_DT,
    IA64_PSR_I,
    IA64_PSR_IC,
    IA64_PSR_IS,
    IA64_PSR_IT,
    IA64_PSR_MC,
    IA64_PSR_MFH,
    IA64_PSR_MFL,
    IA64_PSR_PK,
    IA64_PSR_PP,
    IA64_PSR_RT,
    IA64_PSR_SI,
    IA64_PSR_SP,
    IA64_PSR_SS,
    IA64_PSR_TB,
    IA64_PSR_UP,
    IA64_TPR_MMI,
    IA64_TAKEN_BRANCH_VECTOR,
    IA64_SINGLE_STEP_VECTOR,
    IA64_UNALIGNED_VECTOR,
    IA64_DEBUG_VECTOR,
    IA64_PSR_ID,
    IA64_PSR_DD,
    IA64_DCR_DD,
    IA64_ISR_NA,
    IA64_ISR_SP,
    ld8_s,
    ldfe,
    xchg,
    probe_w_fault,
    lfetch,
    lfetch_fault,
    IA64_VECTOR_MASKED,
    LOW_VECTOR_TR_PTE,
    PAL_COPY_BUFFER_SIZE,
    PAL_COPY_PAL,
    PAL_COPY_PROC,
    PAL_COPY_TARGET,
    PAL_HALT_LIGHT,
    PAL_PROC_ENTRY,
    add,
    addl,
    adds,
    alloc,
    br_call,
    br_cloop,
    br_cond,
    br_indirect,
    br_ret,
    break_b,
    break_f,
    break_m,
    break_x_mlx,
    bsw0,
    bsw1,
    cmp4_eq_imm,
    cmp4_eq_unc_imm,
    cmp4_ltu_imm,
    cmp_eq_and,
    cmp_eq_imm,
    cmp_ltu_unc,
    cover_b,
    dep,
    dtr_setup_bundles,
    extr_u,
    getf_sig,
    illegal_m,
    ia32_bundle,
    ia32_environment_bundles,
    itc_d,
    itr_i,
    ld2,
    ld2_bias,
    ld2_c_clr,
    ld2_sa,
    ld8,
    mov_ar,
    mov_ar_lc,
    mov_br_gr,
    mov_pfs_gr,
    mov_gr_psr_full,
    mov_lc_gr,
    mov_m_ar_gr,
    mov_m_cr_gr,
    mov_i_imm_ar,
    mov_m_gr_ar,
    mov_m_gr_cr,
    mov_m_psr_gr,
    mov_dbr_indexed_write,
    mov_ibr_indexed_write,
    mov_pkr_indexed,
    mov_pkr_indexed_read,
    movl_mlx,
    nop_b,
    nop_i,
    nop_m,
    or_reg,
    mov_m_gr_psrl,
    pal_break,
    raw_bundle,
    require_exception,
    require_registers,
    rfi_b,
    rfi_to_gr,
    rsm,
    run_program,
    srlz_d,
    srlz_i,
    ssm,
    setf_sig,
    st1_postinc,
    sub_reg,
    tbit_z,
    ld1,
    st2,
    st4,
    ld4,
    st8,
    st8_postinc,
    IA64_EXCP_LOWER_PRIV_TRANSFER,
    IA64_EXCP_UNIMPL_INST_ADDR,
    IA64_EXCP_SINGLE_STEP,
    IA64_EXCP_TAKEN_BRANCH,
    IA64_ISR_CODE_LP,
    IA64_PSR_LP,
    IA64_EXCP_DISABLED_FP,
    IA64_EXCP_PRIVILEGED_REG,
    ExpectedBits,
    brl_cond_mlx,
    fclass_m,
    fcmp,
    mov_gr_pr,
)

FOUR_K_ITIR = 12 << 2

# addl has a signed 22-bit immediate.  Five model milliseconds stay within that
# range for our 200 ktick/ms model ITC while leaving enough setup margin for a
# test to reach a steady translated loop before the interrupt fires.
IA64_ITC_ADDL_DELAY_TICKS = 5 * IA64_ITC_TICKS_PER_MILLISECOND

test_rfi_target_rse_fill_fault_uses_restored_psr = require_registers(
    "rfi_target_rse_fill_fault_uses_restored_psr", [
        (0x10, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, *movl_mlx(20, (1 << 63) | 1)),
        (0x40, 0x00, mov_m_gr_cr(20, 23), nop_i(), nop_i()),
        (0x50, *movl_mlx(20, 0x200)),
        (0x60, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (0x70, *movl_mlx(20, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_RT)),
        (0x80, 0x00, mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), rfi_b()),
        (IA64_ALT_DTLB_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x20,
                 IA64_ALT_DTLB_VECTOR + 0x20)),
        (IA64_DATA_NESTED_TLB_VECTOR, 0x10, nop_m(), adds(29, 1, 0),
         br_cond(IA64_DATA_NESTED_TLB_VECTOR,
                 IA64_DATA_NESTED_TLB_VECTOR)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r29": 0,
        "r30": HIGH_TR_BASE + 0xfff8,
        "r31": IA64_ISR_R | IA64_ISR_RS | IA64_ISR_IR,
    }, entry=0x10)

# An rfi with IPSR.ri = 2 into an MLX bundle: Illegal Operation, with IPSR.ri
# and ISR.ei 2 (SDM Vol. 2 p. 2:192).
test_rfi_to_mlx_slot2_illegal_operation = require_registers(
    "rfi_to_mlx_slot2_illegal_operation", [
        (0x10, *movl_mlx(20, 0x200)),
        (0x20, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (0x30, *movl_mlx(20, IA64_PSR_IC | (2 << 41))),
        (0x40, 0x00, mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, 23), nop_i(), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), rfi_b()),
        (0x200, *break_x_mlx(0x1234)),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 16), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x00, mov_m_cr_gr(29, 19), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x30, IA64_GENERAL_VECTOR + 0x30)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r29": 0x200,
        "r30": IA64_PSR_IC | (2 << 41),
        # ISR.code 0 (Illegal Operation) and ISR.ei 2.
        "r31": 2 << 41,
    }, entry=0x10)

# A br.ret whose frame restore faults: the fault belongs to the target
# instruction, so the Taken Branch trap of the br.ret comes first, with ISR.ir
# for the incomplete frame (SDM Vol. 2 6.6, 6.8).
test_br_ret_taken_branch_trap_precedes_frame_restore_fault = require_registers(
    "br_ret_taken_branch_trap_precedes_frame_restore_fault", [
        (0x10, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), addl(20, 0x81, 0), nop_i()),
        (0x40, 0x00, nop_m(), mov_pfs_gr(20), nop_i()),
        (0x50, 0x00, nop_m(), addl(21, 0x300, 0), nop_i()),
        (0x60, 0x00, nop_m(), mov_br_gr(0, 21), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(0, 23), nop_i(), nop_i()),
        (0x80, *movl_mlx(20, 0x200)),
        (0x90, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (0xa0, *movl_mlx(20, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_RT |
                         IA64_PSR_TB)),
        (0xb0, 0x00, mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), rfi_b()),
        (0x200, 0x11, nop_m(), nop_i(), br_ret(0)),
        (IA64_TAKEN_BRANCH_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(),
         nop_i()),
        (IA64_TAKEN_BRANCH_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 19),
         nop_i(), nop_i()),
        (IA64_TAKEN_BRANCH_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_TAKEN_BRANCH_VECTOR + 0x20,
                 IA64_TAKEN_BRANCH_VECTOR + 0x20)),
        (IA64_ALT_DTLB_VECTOR, 0x10, nop_m(), adds(29, 1, 0),
         br_cond(IA64_ALT_DTLB_VECTOR, IA64_ALT_DTLB_VECTOR)),
    ], {
        "ip": IA64_TAKEN_BRANCH_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r29": 0,
        "r30": 0x300,
        # ISR.ei = 2: the slot of the br.ret.
        "r31": IA64_ISR_CODE_TB | IA64_ISR_IR | (2 << 41),
    }, entry=0x10)

test_rfi_retries_interrupted_current_frame_fill = require_registers(
    "rfi_retries_interrupted_current_frame_fill", [
        (0x10, *movl_mlx(3, 0x4000fe8)),
        (0x20, *movl_mlx(4, 0x1122334455667788)),
        (0x30, 0x00, st8(3, 4), nop_i(), nop_i()),
        (0x40, *movl_mlx(3, 0x4000ff0)),
        (0x50, *movl_mlx(4, 0x8877665544332211)),
        (0x60, 0x00, st8(3, 4), nop_i(), nop_i()),
        (0x70, *movl_mlx(3, 0x4000ff8)),
        (0x80, 0x00, st8(3, 0), nop_i(), nop_i()),
        (0x90, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0xa0, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0xb0, *movl_mlx(20, (1 << 63) | 2)),
        (0xc0, 0x00, mov_m_gr_cr(20, 23), nop_i(), nop_i()),
        (0xd0, *movl_mlx(20, 0x200)),
        (0xe0, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (0xf0, *movl_mlx(20, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_RT)),
        (0x100, 0x00, mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), rfi_b()),
        (0x200, 0x00, nop_m(), adds(8, 0, 32), nop_i()),
        (0x210, 0x00, nop_m(), adds(9, 0, 33), nop_i()),
        (0x220, 0x10, nop_m(), nop_i(), br_cond(0x220, 0x220)),
        (IA64_ALT_DTLB_VECTOR, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, nop_m(),
         adds(7, FOUR_K_ITIR, 0), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00, mov_m_gr_cr(7, 21),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00, itc_d(18), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x10, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0x220,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1122334455667788,
        "r9": 0x8877665544332211,
        "cfm_sof": 2,
        "cfm_sol": 0,
    }, entry=0x10)

test_unimplemented_physical_instruction_traps = require_registers(
    "unimplemented_physical_instruction_traps", [
        (0x10, *movl_mlx(3, 1 << IA64_IMPL_PA_BITS)),
        (0x20, *movl_mlx(19, IA64_PSR_IC)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 3), nop_i()),
        (0x60, 0x11, nop_m(), nop_i(), br_indirect(7)),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x20,
                 IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x20)),
    ], {
        "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": IA64_ISR_CODE_UI | (2 << IA64_ISR_EI_SHIFT),
    }, entry=0x10)

# A QMP stop freezes QEMU_CLOCK_VIRTUAL (system/cpus.c do_vm_stop:
# cpu_disable_ticks) before it kicks the vCPU, and the vCPU sees the kick only
# at a TB entry.  Both ITC reads and the counted loop between them are one TB,
# so if the vCPU enters it in that window (the battery's first poll landing as
# the vCPU starts the program), both reads return the same value.  So repeat
# the counted loop and the second read while ITC has not advanced: each retry
# enters a new TB, the vCPU pauses there, and cont enables the clock again
# before the vCPU resumes.  A retry is legitimate only across such a stop, so
# it must come with a second poll.  At about 13 us per attempt the budget
# outlasts a ~200 ms window; an ITC that never advances still exhausts it and
# fails.
ITC_ADVANCE_ATTEMPTS = 0x4000

def test_ar_itc_advances_in_guest_loop(qemu):
    result = run_program(qemu, [
        (0x10, 0x02, mov_m_ar_gr(16, 44), nop_i(),
         addl(8, 4095, 0)),
        (0x20, *movl_mlx(9, ITC_ADVANCE_ATTEMPTS)),
        (0x30, 0x02, nop_m(), mov_lc_gr(8),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cloop(0x40, 0x40)),
        (0x50, 0x02, mov_m_ar_gr(17, 44), nop_i(),
         adds(9, -1, 9)),
        (0x60, 0x01, nop_m(), cmp_ltu_unc(6, 7, 16, 17),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0xa0, qp=6)),
        (0x80, 0x01, nop_m(), cmp_eq_imm(6, 7, 0, 9),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x30, qp=7)),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
    ], entry=0x10, terminal_ip=0xa0)
    state = result.state
    attempts = ITC_ADVANCE_ATTEMPTS - state.gr[9]
    if state.gr[17] <= state.gr[16] or (attempts > 1 and result.polls < 2):
        raise RuntimeError(
            "ar_itc_advances_in_guest_loop failed: "
            f"r16={state.gr[16]!r} r17={state.gr[17]!r} "
            f"attempts={attempts!r} polls={result.polls!r}\n"
            f"{result.register_output}")

# ITC must be a function of elapsed QEMU_CLOCK_VIRTUAL time only.  These cases
# run under -icount, where virtual time is the executed instruction count: the
# stop/cont polls of the harness do not move it, and two reads in one TB see
# the same clock.  An ITC sync that added the ticks since the last sync but
# moved its base on by their rounded-down length gained up to a tick per read:
# at 1.6 GHz a nanosecond is 1.6 ticks and one tick rounds down to 0 ns, at
# 800 MHz three nanoseconds are 2 ticks and 2 ticks round down to 2 ns.
ITC_ICOUNT = "shift=0"
ITC_STORM_PASSES = 4095
ITC_SAME_CLOCK_PAIRS = 1000

def _require_itc_read_storm_keeps_virtual_time_rate(qemu, name, cpu):
    """One counted loop runs twice: it reads ITC, then the read is suppressed.

    The loop is the same code in both passes, so the passes execute the same
    TBs and take the same virtual time.  A predicate turns the read off: a
    second loop without the read would end its TBs elsewhere (an ITC read
    under icount ends its TB), and so take a different instruction count.
    """
    result = run_program(qemu, [
        (0x10, 0x02, mov_m_ar_gr(16, 44), nop_i(),
         addl(8, ITC_STORM_PASSES, 0)),
        (0x20, 0x00, nop_m(), cmp_eq_imm(6, 7, 0, 0), nop_i()),
        (0x30, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0x40, 0x10, mov_m_ar_gr(18, 44, qp=6), nop_i(),
         br_cloop(0x40, 0x40)),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x70, qp=7)),
        (0x60, 0x10, mov_m_ar_gr(17, 44), cmp_eq_imm(6, 7, 1, 0),
         br_cond(0x60, 0x30)),
        (0x70, 0x02, mov_m_ar_gr(19, 44), nop_i(), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
    ], entry=0x10, terminal_ip=0x80, cpu=cpu, icount=ITC_ICOUNT,
        timeout=8.0)
    state = result.state
    mask = (1 << 64) - 1
    reading = (state.gr[17] - state.gr[16]) & mask
    quiet = (state.gr[19] - state.gr[17]) & mask
    # Both passes advanced ITC by the same count when this was written.  The
    # margin allows a few bundles of difference if TB ends move; the defect
    # added more than 800 ticks at either rate.
    if quiet < ITC_STORM_PASSES // 2 or abs(reading - quiet) > 16:
        raise RuntimeError(
            f"{name} failed: ITC advanced {reading} ticks over the pass "
            f"that reads it and {quiet} over the pass that does not\n"
            f"{result.register_output}")

def test_itc_read_storm_keeps_virtual_time_rate(qemu):
    _require_itc_read_storm_keeps_virtual_time_rate(
        qemu, "itc_read_storm_keeps_virtual_time_rate", None)

def test_itc_read_storm_keeps_virtual_time_rate_merced(qemu):
    _require_itc_read_storm_keeps_virtual_time_rate(
        qemu, "itc_read_storm_keeps_virtual_time_rate_merced", "merced")

def _require_itc_reads_at_one_virtual_instant_agree(qemu, name, cpu):
    """Two ITC reads in one bundle, repeated: every pair must be equal.

    Both reads are in one TB, and icount charges a TB's instructions when
    the TB starts, so both see the same virtual time.  r20 sums the
    differences; r21 and the last r17 show that ITC advanced over the loop.
    """
    result = run_program(qemu, [
        (0x10, 0x00, mov_m_ar_gr(21, 44), addl(8, ITC_SAME_CLOCK_PAIRS, 0),
         adds(20, 0, 0)),
        (0x20, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0x30, 0x09, mov_m_ar_gr(17, 44), mov_m_ar_gr(18, 44), nop_i()),
        (0x40, 0x03, nop_m(), sub_reg(19, 18, 17), add(20, 20, 19)),
        (0x50, 0x10, nop_m(), nop_i(), br_cloop(0x50, 0x30)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], entry=0x10, terminal_ip=0x60, cpu=cpu, icount=ITC_ICOUNT,
        timeout=8.0)
    state = result.state
    if state.gr[20] != 0 or state.gr[17] <= state.gr[21]:
        raise RuntimeError(
            f"{name} failed: pair differences sum to {state.gr[20]:#x}, "
            f"ITC {state.gr[21]:#x} before the loop and {state.gr[17]:#x} "
            f"in its last pass\n{result.register_output}")

def test_itc_reads_at_one_virtual_instant_agree(qemu):
    _require_itc_reads_at_one_virtual_instant_agree(
        qemu, "itc_reads_at_one_virtual_instant_agree", None)

def test_itc_reads_at_one_virtual_instant_agree_merced(qemu):
    _require_itc_reads_at_one_virtual_instant_agree(
        qemu, "itc_reads_at_one_virtual_instant_agree_merced", "merced")

def test_sapic_ivr_irr_reads_under_icount(qemu):
    """IVR and IRR reads pend a reached ITM deadline, so they read the clock.

    Under icount only the last bundle of a TB may read it: the reads must end
    their TB, else QEMU exits with "Bad icount read".  Each read here has
    bundles after it that would share its TB.
    """
    run_program(qemu, [
        (0x10, 0x01, mov_m_cr_gr(8, IA64_CR_SAPIC_IVR), nop_i(), nop_i()),
        (0x20, 0x01, mov_m_cr_gr(9, IA64_CR_SAPIC_IRR0), nop_i(), nop_i()),
        (0x30, 0x01, mov_m_cr_gr(10, IA64_CR_SAPIC_IRR3), nop_i(), nop_i()),
        (0x40, 0x01, nop_m(), adds(11, 1, 0), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], entry=0x10, expected={
        "ip": 0x50,
        "exception": IA64_EXCP_NONE,
        "r8": 15,  # the spurious vector
        "r9": 0,
        "r10": 0,
        "r11": 1,
    }, icount=ITC_ICOUNT, name="sapic_ivr_irr_reads_under_icount")

def test_cloop_zero_st1_timer_interrupts_batched_loop(qemu):
    result = run_program(qemu, [
        (0x10, *movl_mlx(2, 0x8000)),
        (0x20, *movl_mlx(8, 0x100000000)),
        (0x30, 0x02, nop_m(), mov_lc_gr(8),
         nop_i()),
        (0x40, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no
        # longer in the future.
        (0x60, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x70, 0x00, addl(4, 10 * IA64_ITC_TICKS_PER_MILLISECOND, 3),
         nop_i(), nop_i()),
        (0x80, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x90, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0xa0, 0x01, nop_m(), cmp_ltu_unc(6, 7, 3, 4),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0x60, qp=7)),
        (0xc0, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0xd0, 0x08, mov_gr_psr_full(19), srlz_d(),
         nop_i()),
        (0xe0, 0x10, st1_postinc(2, 0, 1), nop_i(),
         br_cloop(0xe0, 0xe0)),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
        (0x3000, 0x02, nop_m(), mov_ar_lc(9),
         nop_i()),
        (0x3010, 0x00, nop_m(), adds(8, 0, 2),
         nop_i()),
        (0x3020, *movl_mlx(10, 0x8000)),
        (0x3030, 0x01, nop_m(), cmp_ltu_unc(6, 7, 10, 8),
         nop_i()),
        (0x3040, 0x10, nop_m(), nop_i(),
         br_cond(0x3040, 0x30f0, qp=6)),
        # A host that stalls the vCPU past the deadline before the loop's
        # first bundle takes the interrupt with nothing to check: take it
        # as an OS would and re-arm the timer for the loop.
        (0x3050, 0x01, mov_m_cr_gr(11, IA64_CR_SAPIC_IVR), nop_i(),
         nop_i()),
        (0x3060, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x3070, 0x01, addl(4, 10 * IA64_ITC_TICKS_PER_MILLISECOND, 3),
         nop_i(), nop_i()),
        (0x3080, 0x01, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x3090, 0x09, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), srlz_d(),
         nop_i()),
        (0x30a0, 0x11, nop_m(), nop_i(), rfi_b()),
        (0x30f0, 0x10, nop_m(), nop_i(),
         br_cond(0x30f0, 0x30f0)),
    ], entry=0x10, terminal_ip=0x30f0, timeout=8.0)
    state = result.state
    advanced = state.gr[8] - 0x8000
    if (state.ip != 0x30f0 or
        state.exception != IA64_EXCP_NONE or
        advanced <= 0 or
        state.gr[9] >= 0x100000000):
        raise RuntimeError(
            "cloop_zero_st1_timer_interrupts_batched_loop failed: "
            f"advanced={advanced!r} lc={state.gr[9]!r} "
            f"ip={state.ip!r} exception={state.exception!r}\n"
            f"{result.register_output}")

test_mov_to_ivr_illegal = require_exception(
    "mov_to_ivr_illegal", [
        (0x10, 0x00, mov_m_gr_cr(0, IA64_CR_SAPIC_IVR), nop_i(),
         nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_mov_to_irr_illegal = require_exception(
    "mov_to_irr_illegal", [
        (0x10, 0x00, mov_m_gr_cr(0, IA64_CR_SAPIC_IRR3), nop_i(),
         nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# TPR bits 15:8 are reserved: writing one is a Reserved Register/Field
# fault, even though the value would be masked.
test_mov_to_tpr_reserved_bits_fault = require_exception(
    "mov_to_tpr_reserved_bits_fault", [
        (0x10, 0x00, adds(3, 0x100, 0), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_SAPIC_TPR), nop_i(),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x20)

test_mov_to_read_only_cr_predicate_false = require_registers(
    "mov_to_read_only_cr_predicate_false", [
        (0x10, 0x00, mov_m_gr_cr(0, IA64_CR_SAPIC_IVR, qp=1),
         nop_i(), nop_i()),
        (0x20, 0x00, mov_m_gr_cr(0, IA64_CR_SAPIC_IRR3, qp=1),
         nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_async_timer_interrupt_enters_ivt = require_registers(
    "async_timer_interrupt_enters_ivt", [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x60, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x60, 0x60)),
        (0x3000, 0x10, nop_m(), adds(31, 0x55, 0),
         br_cond(0x3000, 0x3010)),
        (0x3010, 0x10, nop_m(), nop_i(),
         br_cond(0x3010, 0x3010)),
    ], {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r31": 0x55,
    }, entry=0x10)

test_async_timer_interrupt_records_boundary_ri = require_registers(
    "async_timer_interrupt_records_boundary_ri", [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x60, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x60, 0x60)),
        (0x3000, 0x00, mov_m_cr_gr(31, 16), nop_i(),
         nop_i()),
        (0x3010, 0x10, mov_m_cr_gr(30, 19), nop_i(),
         br_cond(0x3010, 0x3020)),
        (0x3020, 0x10, nop_m(), nop_i(),
         br_cond(0x3020, 0x3020)),
    ], {
        "ip": 0x3020,
        "exception": IA64_EXCP_NONE,
        "r30": 0x60,
        "r31": (1 << 13) | (1 << 14),
    }, entry=0x10)

def _pending_interrupt_unmask_program(unmask):
    """A timer vector pends while PSR.i is 0, then `unmask` sets PSR.i.

    XP's KeTryToAcquireQueuedSpinLock retry loop (rsm psr.i, lock busy,
    ssm psr.i) wedged SMP guests: an IPI whose kick the TCG loop saw while
    PSR.i was 0 stayed pending after the ssm.  Only a warm path shows it:
    the first pass through new code leaves each TB through the main loop,
    which checks interrupts anyway, so three passes without a pending
    interrupt link the TBs first.  On the last pass the timer pends during
    a PSR.i = 0 wait loop; the interrupt must be taken before the first
    instruction after the unmask, so the counting loop behind it must not
    have run (r8 == 0 and IIP == loop in the handler).  A late delivery
    (at the harness' next stop/cont poll) leaves r8 above 0.

    If TB linking changes (upstream TCG, or this translator's TB ends),
    these cases can pass without testing anything.  After such a change,
    run them on a binary without the PSR.i kick in ia64_set_psr(): they
    must fail there.

    The ssm_ic_srlz variant starts with PSR.ic = 0 and sets PSR.ic, PSR.i and
    PSR.dt with one ssm, with the srlz.d in the next bundle, as HP-UX 11i
    v3's fcachephys does.  The PSR.dt change ends the TB after the ssm, so
    the interrupt comes before the srlz.d (IIP 0x130, IPSR.ri 0), while
    PSR.ic is still in flight: it must read PSR.ic as set (ISR.ni 0).
    Every variant checks ISR.ni.

    The tpr_srlz variant keeps PSR.i = 1 and masks the vector with
    TPR.mmi instead; `mov cr.tpr = r0;; srlz.d` unmasks it, and the
    interrupt must be taken right after the srlz.d (IIP the unmask bundle,
    IPSR.ri 2).  The TPR write kicks the vCPU; srlz.d leaves its TB through
    a direct TB lookup when no request was pending at the serialisation, so
    this guards that the kick still ends the next TB at its entry.
    """
    warm_passes = 3
    unmask_ip = 0x120
    # rfi writes CR.IPSR/IIP/IFS, which PSR.ic = 1 does not allow.
    initial_psr = 0 if unmask in ("rfi", "ssm_ic_srlz") else IA64_PSR_IC
    remask = {"rfi": IA64_PSR_IC | IA64_PSR_I,
              "ssm_ic_srlz": IA64_PSR_IC | IA64_PSR_I | IA64_PSR_DT}.get(
                  unmask, IA64_PSR_I)
    if unmask == "tpr_srlz":
        initial_psr = IA64_PSR_IC | IA64_PSR_I
    program = [
        (0x10, *movl_mlx(19, initial_psr)),
        (0x20, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0x30, 0x00, adds(3, 0xef, 0), adds(9, warm_passes, 0),
         adds(10, 4, 0)),
        (0x40, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), adds(8, 0, 0), nop_i()),
        # Pass start: warm passes (r9 != 0) go straight to the unmask.
        (0x50, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 9), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, unmask_ip, qp=7)),
        (0x70, *movl_mlx(10, 1 << 40)),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no
        # longer in the future.
        (0x80, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x90, 0x00, addl(4, IA64_ITC_TICKS_PER_MILLISECOND, 3),
         nop_i(), nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0xb0, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0xc0, 0x01, nop_m(), cmp_ltu_unc(6, 7, 3, 4), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0x80, qp=7)),
        # Wait with PSR.i = 0 until vector 0xef is in IRR3 (bit 47).  Leave
        # through a taken branch: the translator continues a TB through a
        # branch that is not taken, and the unmask must run in the TB (and
        # through the exits) the warm passes linked.
        (0xe0, 0x01, mov_m_cr_gr(5, IA64_CR_SAPIC_IRR3), nop_i(), nop_i()),
        (0xf0, 0x01, nop_m(), tbit_z(6, 7, 5, 47), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(), br_cond(0x100, unmask_ip, qp=7)),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0xe0)),
    ]
    # The unmask TB holds nothing else (srlz.d, for one, would leave the TB
    # through the main loop), and the counting loop follows it.
    if unmask == "ssm":
        loop = 0x130
        program += [
            (0x120, 0x00, ssm(IA64_PSR_I), nop_i(), nop_i()),
        ]
    elif unmask == "ssm_ic_srlz":
        loop = 0x140
        program += [
            (0x120, 0x01, ssm(IA64_PSR_IC | IA64_PSR_I | IA64_PSR_DT),
             nop_i(), nop_i()),
            (0x130, 0x08, srlz_d(), nop_m(), nop_i()),
        ]
    elif unmask == "mov_psr_l":
        loop = 0x140
        program += [
            (0x120, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I)),
            (0x130, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        ]
    elif unmask == "tpr_srlz":
        loop = 0x130
        program += [
            (0x120, 0x0a, mov_m_gr_cr(0, IA64_CR_SAPIC_TPR), srlz_d(),
             nop_i()),
        ]
    elif unmask == "rfi":
        loop = 0x200
        program += [
            (0x120, *movl_mlx(20, IA64_PSR_IC | IA64_PSR_I)),
            (0x130, 0x00, mov_m_gr_cr(20, 16), nop_i(), nop_i()),
            (0x140, *movl_mlx(20, loop)),
            (0x150, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
            (0x160, 0x00, mov_m_gr_cr(0, 23), nop_i(), nop_i()),
            (0x170, 0x10, nop_m(), nop_i(), rfi_b()),
        ]
    else:
        raise ValueError(unmask)
    program += [
        (loop, 0x01, nop_m(), adds(8, 1, 8), nop_i()),
        (loop + 0x10, 0x01, nop_m(), cmp_ltu_unc(6, 7, 8, 10), nop_i()),
        (loop + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(loop + 0x20, loop, qp=6)),
        # Warm pass done: mask again and start the next pass.
        (loop + 0x30, 0x00,
         mov_m_gr_cr(21, IA64_CR_SAPIC_TPR) if unmask == "tpr_srlz"
         else rsm(remask), adds(8, 0, 0), adds(9, -1, 9)),
        (loop + 0x40, 0x08, srlz_d(), nop_m(), nop_i()),
        (loop + 0x50, 0x10, nop_m(), nop_i(), br_cond(loop + 0x50, 0x50)),
        (0x3000, 0x00, mov_m_cr_gr(31, 19), adds(30, 0, 8), adds(29, 0, 9)),
        (0x3010, 0x08, mov_m_cr_gr(28, 16), mov_m_cr_gr(27, 17), nop_i()),
        (0x3020, 0x10, nop_m(), nop_i(), br_cond(0x3020, 0x3020)),
    ]
    if unmask == "tpr_srlz":
        program += [
            (0x3100, *movl_mlx(21, IA64_TPR_MMI)),
            (0x3110, 0x10, mov_m_gr_cr(21, IA64_CR_SAPIC_TPR), nop_i(),
             br_cond(0x3110, 0x10)),
        ]
    return program, loop


def _require_pending_interrupt_taken_after_unmask(qemu, unmask):
    name = f"pending_interrupt_taken_after_{unmask}"
    program, loop = _pending_interrupt_unmask_program(unmask)
    # tpr_srlz enters at 0x3100 to mask the vector with TPR.mmi first.
    entry = 0x3100 if unmask == "tpr_srlz" else 0x10
    iip, ri = {"tpr_srlz": (0x120, 2), "ssm_ic_srlz": (0x130, 0)}.get(
        unmask, (loop, 0))
    result = run_program(qemu, program, entry=entry, terminal_ip=0x3020,
                         timeout=4.0)
    state = result.state
    if (state.exception != IA64_EXCP_NONE or state.gr[29] != 0 or
            state.gr[30] != 0 or state.gr[31] != iip or
            (state.gr[28] >> 41) & 3 != ri or state.gr[27] & IA64_ISR_NI):
        raise RuntimeError(
            f"{name} failed: warm passes left r29={state.gr[29]:#x} "
            f"loop passes before delivery r30={state.gr[30]:#x} "
            f"iip={state.gr[31]:#x} ipsr={state.gr[28]:#x} "
            f"isr={state.gr[27]:#x} ip={state.ip:#x} "
            f"exception={state.exception!r}\n{result.register_output}")


def test_pending_interrupt_taken_after_ssm(qemu):
    _require_pending_interrupt_taken_after_unmask(qemu, "ssm")


def test_pending_interrupt_taken_after_ssm_ic_srlz(qemu):
    _require_pending_interrupt_taken_after_unmask(qemu, "ssm_ic_srlz")


def test_pending_interrupt_taken_after_mov_psr_l(qemu):
    _require_pending_interrupt_taken_after_unmask(qemu, "mov_psr_l")


def test_pending_interrupt_taken_after_rfi(qemu):
    _require_pending_interrupt_taken_after_unmask(qemu, "rfi")


def test_pending_interrupt_taken_after_tpr_srlz(qemu):
    _require_pending_interrupt_taken_after_unmask(qemu, "tpr_srlz")


def test_async_timer_interrupt_never_resumes_mlx_slot2(qemu):
    program = [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(), nop_i()),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no
        # longer in the future.
        (0x30, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x40, 0x00,
         addl(4, 10 * IA64_ITC_TICKS_PER_MILLISECOND, 3),
         nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0x60, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x70, 0x01, nop_m(), cmp_ltu_unc(6, 7, 3, 4), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x30, qp=7)),
        (0x90, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0xa0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
    ]
    mlx_addresses = set()
    loop_addresses = set()
    loop_start = 0xb0
    address = loop_start

    # Alternate fully occupied bundles with MLX bundles.  A host timer kick
    # at a bundle boundary must never combine the following MLX address with
    # the completed preceding bundle's slot-2 restart state.
    for index in range(32):
        loop_addresses.add(address)
        program.append((address, 0x01,
                        adds(22, index, 0),
                        adds(23, index + 1, 0),
                        adds(24, index + 2, 0)))
        address += 0x10
        mlx_addresses.add(address)
        loop_addresses.add(address)
        program.append((address, *movl_mlx(25, index)))
        address += 0x10

    loop_addresses.add(address)
    program.extend([
        (address, 0x10, nop_m(), nop_i(),
         br_cond(address, loop_start)),
        (0x3000, 0x00, mov_m_cr_gr(30, 19), nop_i(), nop_i()),
        (0x3010, 0x10, mov_m_cr_gr(31, 16), nop_i(),
         br_cond(0x3010, 0x3010)),
    ])

    # Without -icount the ITC follows host time.  A host stall longer than
    # the 10 ms deadline between the arm and the unmask at 0xa0 leaves the
    # interrupt pending there; taking it at 0xa0 is correct but never reaches
    # the loop, so such a run proves nothing and is repeated.
    attempts = 4
    for attempt in range(1, attempts + 1):
        result = run_program(qemu, program, entry=0x10, terminal_ip=0x3010,
                             timeout=8.0)
        state = result.state
        interrupted_ip = state.gr[30]
        interrupted_ri = (state.gr[31] >> 41) & 3
        if (state.ip == 0x3010 and state.exception == IA64_EXCP_NONE and
                interrupted_ip == 0xa0 and attempt < attempts):
            continue
        break
    if (state.ip != 0x3010 or
        state.exception != IA64_EXCP_NONE or
        interrupted_ip not in loop_addresses or
        (interrupted_ip in mlx_addresses and interrupted_ri not in (0, 1))):
        raise RuntimeError(
            "async_timer_interrupt_never_resumes_mlx_slot2 failed: "
            f"iip={interrupted_ip:#x} ri={interrupted_ri} "
            f"ip={state.ip!r} exception={state.exception!r} "
            f"attempts={attempt}\n"
            f"{result.register_output}")


def test_repeated_timer_rfi_preserves_word_rmw(qemu):
    iterations = 0x100001
    result = run_program(qemu, [
        (0x10, *movl_mlx(2, 0x8000)),
        (0x20, 0x00, st2(2, 0), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, 0x8010)),
        (0x40, 0x00, st8(3, 0), nop_i(), nop_i()),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): restart
        # from the ITC rebase if the deadline stopped being in the future
        # during a host stall -- a missed ITC==ITM equality never fires.
        (0x50, 0x00, mov_m_gr_ar(0, 44), nop_i(), nop_i()),
        (0x60, *movl_mlx(4, IA64_ITC_TICKS_PER_MILLISECOND)),
        (0x70, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0x80, 0x00, adds(9, 0xef, 0), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(9, IA64_CR_ITV), nop_i(), nop_i()),
        (0xa0, 0x02, mov_m_ar_gr(10, 44), nop_i(), nop_i()),
        (0xb0, 0x01, nop_m(), cmp_ltu_unc(6, 7, 10, 4), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0x50, qp=7)),
        (0xd0, *movl_mlx(8, iterations - 1)),
        (0xe0, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0xf0, *movl_mlx(19, (1 << 13) | (1 << 14) | (1 << 44))),
        (0x100, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0x110, 0x00, ld2(4, 2), nop_i(), nop_i()),
        (0x120, 0x00, nop_m(), adds(4, 1, 4), nop_i()),
        (0x130, 0x10, st2(2, 4), nop_i(), br_cloop(0x130, 0x110)),
        # The counted loop is a wall-clock deadline the iothread-serviced
        # ITM cannot promise to meet under host load; hold PSR.i until the
        # two required handler runs have actually happened.
        (0x140, 0x00, ld8(10, 3), nop_i(), nop_i()),
        (0x150, 0x01, nop_m(), cmp4_ltu_imm(6, 7, 1, 10), nop_i()),
        (0x160, 0x10, nop_m(), nop_i(), br_cond(0x160, 0x140, qp=7)),
        (0x170, 0x00, rsm(1 << 14), nop_i(), nop_i()),
        (0x180, 0x00, ld2(8, 2), nop_i(), nop_i()),
        (0x190, 0x00, ld8(9, 3), nop_i(), nop_i()),
        (0x1a0, 0x10, nop_m(), nop_i(), br_cond(0x1a0, 0x1a0)),

        (0x3000, 0x00, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR),
         nop_i(), nop_i()),
        # The second required interrupt exists only if this re-arm lands in
        # the future too; retry like the initial arm.  p8/p9 and r21 stay
        # clear of the interrupted flow's p6/p7 spin.
        (0x3010, 0x00, mov_m_ar_gr(17, 44), nop_i(), nop_i()),
        (0x3020, *movl_mlx(20, IA64_ITC_TICKS_PER_MILLISECOND)),
        (0x3030, 0x00, nop_m(), add(17, 17, 20), nop_i()),
        (0x3040, 0x00, mov_m_gr_cr(17, IA64_CR_ITM), nop_i(), nop_i()),
        (0x3050, 0x02, mov_m_ar_gr(21, 44), nop_i(), nop_i()),
        (0x3060, 0x01, nop_m(), cmp_ltu_unc(8, 9, 21, 17), nop_i()),
        (0x3070, 0x10, nop_m(), nop_i(), br_cond(0x3070, 0x3010, qp=9)),
        (0x3080, *movl_mlx(18, 0x8010)),
        (0x3090, 0x00, ld8(19, 18), nop_i(), nop_i()),
        (0x30a0, 0x00, nop_m(), adds(19, 1, 19), nop_i()),
        (0x30b0, 0x00, st8(18, 19), nop_i(), nop_i()),
        (0x30c0, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         rfi_b()),
    ], entry=0x10, terminal_ip=0x1a0, timeout=8.0)
    state = result.state
    expected = iterations & 0xffff
    if (state.ip != 0x1a0 or
        state.exception != IA64_EXCP_NONE or
        state.gr[8] != expected or
        state.gr[9] < 2):
        raise RuntimeError(
            "repeated_timer_rfi_preserves_word_rmw failed: "
            f"counter={state.gr[8]!r} expected={expected!r} "
            f"interrupts={state.gr[9]!r} ip={state.ip!r} "
            f"exception={state.exception!r}\n{result.register_output}")


def test_timer_interrupt_preserves_banked_word_rmw(qemu):
    iterations = 0x100001
    result = run_program(qemu, [
        (0x10, *movl_mlx(2, 0x8000)),
        (0x20, 0x00, st2(2, 0), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, 0x8010)),
        (0x40, 0x00, st8(3, 0), nop_i(), nop_i()),
        (0x50, 0x00, adds(4, 0xef, 0), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_gr_cr(4, IA64_CR_ITV), nop_i(), nop_i()),
        (0x70, *movl_mlx(5, IA64_ITC_TICKS_PER_MILLISECOND)),
        # Arm the way the HAL does (WSRV03 halia64 i64itm.s retry_itm_read):
        # re-read ITC after the ITM write and retry while the deadline is no
        # longer in the future.  The ITC==ITM equality is an edge; a value
        # that went stale during a host stall would otherwise never fire.
        (0x80, 0x02, mov_m_ar_gr(4, 44), nop_i(), nop_i()),
        (0x90, 0x00, nop_m(), add(4, 4, 5), nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0xb0, 0x02, mov_m_ar_gr(6, 44), nop_i(), nop_i()),
        (0xc0, 0x01, nop_m(), cmp_ltu_unc(6, 7, 6, 4), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0x80, qp=7)),
        (0xe0, *movl_mlx(8, iterations - 1)),
        (0xf0, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0x100, *movl_mlx(7, IA64_PSR_IC | IA64_PSR_I | IA64_PSR_BN)),
        (0x110, 0x10, nop_m(), nop_i(), bsw1()),
        (0x120, 0x08, mov_gr_psr_full(7), srlz_d(), nop_i()),
        (0x130, 0x10, nop_m(), nop_i(), br_cond(0x130, 0x1fe0)),
        (0x1fe0, 0x00, nop_m(), adds(22, 0, 2), nop_i()),
        # Match the page-table accounting sequence: a banked address and
        # loaded value survive an interruptible host-TB boundary before the
        # 16-bit store.  Splitting the two bundles across an 8 KiB page makes
        # that boundary deterministic; the handler clobbers the other bank.
        (0x1ff0, 0x08, ld2_bias(21, 22), adds(19, 1, 21), nop_i()),
        (0x2000, 0x10, st2(22, 19), nop_i(),
         br_cloop(0x2000, 0x1ff0)),
        # The counted loop is a wall-clock deadline the iothread-serviced
        # ITM cannot promise to meet under host load; hold PSR.i until the
        # handler has actually run once.
        (0x2010, 0x00, ld8(10, 3), nop_i(), nop_i()),
        (0x2020, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 10), nop_i()),
        (0x2030, 0x10, nop_m(), nop_i(), br_cond(0x2030, 0x2010, qp=6)),
        (0x2040, 0x00, rsm(IA64_PSR_I), nop_i(), nop_i()),
        (0x2050, 0x00, ld2(8, 2), nop_i(), nop_i()),
        (0x2060, 0x00, ld8(9, 3), nop_i(), nop_i()),
        (0x2070, 0x10, nop_m(), nop_i(), br_cond(0x2070, 0x2070)),

        (0x3000, 0x00, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR),
         nop_i(), nop_i()),
        (0x3010, 0x02, mov_m_ar_gr(17, 44), nop_i(), nop_i()),
        (0x3020, *movl_mlx(20, IA64_ITC_TICKS_PER_MILLISECOND)),
        (0x3030, 0x00, nop_m(), add(17, 17, 20), nop_i()),
        (0x3040, 0x00, mov_m_gr_cr(17, IA64_CR_ITM), nop_i(), nop_i()),
        (0x3050, *movl_mlx(18, 0x8010)),
        (0x3060, 0x00, ld8(19, 18), nop_i(), nop_i()),
        (0x3070, 0x00, nop_m(), adds(19, 1, 19), nop_i()),
        (0x3080, 0x00, st8(18, 19), adds(21, 0x55, 0),
         adds(22, 0x66, 0)),
        (0x3090, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         rfi_b()),
    ], entry=0x10, terminal_ip=0x2070, timeout=8.0)
    state = result.state
    expected = iterations & 0xffff
    if (state.ip != 0x2070 or
        state.exception != IA64_EXCP_NONE or
        state.psr != IA64_PSR_IC | IA64_PSR_BN or
        state.gr[8] != expected or
        state.gr[9] < 1):
        raise RuntimeError(
            "timer_interrupt_preserves_banked_word_rmw failed: "
            f"counter={state.gr[8]!r} expected={expected!r} "
            f"interrupts={state.gr[9]!r} ip={state.ip!r} "
            f"exception={state.exception!r}\n{result.register_output}")


def test_timer_cover_rfi_preserves_large_frame_halfword_rmw(qemu):
    result = run_program(qemu, [
        # Place a 73-register frame beside an RNAT collection boundary.
        # Derive r91 from a movl temporary exactly as the page-table mapping
        # helper derives its PFN-database bias.  Recompute r44 from that high
        # local for every interrupted RMW so an RSE restore cannot silently
        # preserve the cached address while corrupting the bias itself.
        (0x10, *movl_mlx(2, 0x1001e8)),
        (0x20, 0x00, mov_ar(2, 18), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), alloc(100, 73, 70, 0, 0), nop_i()),
        (0x40, *movl_mlx(80, 0x7ff8)),
        (0x50, 0x01, nop_m(), adds(91, 8, 80), nop_i()),
        (0x60, 0x00, st2(91, 0), nop_i(), nop_i()),
        (0x70, *movl_mlx(13, 0x8010)),
        (0x80, 0x00, st8(13, 0), nop_i(), nop_i()),
        (0x90, *movl_mlx(5, 0x8020)),
        (0xa0, 0x00, st8(5, 0), nop_i(), nop_i()),
        (0xb0, 0x00, adds(3, 0xef, 0), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(), nop_i()),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no longer
        # in the future -- a missed ITC==ITM equality never fires.
        (0xd0, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0xe0, 0x00,
         addl(4, 10 * IA64_ITC_TICKS_PER_MILLISECOND, 3),
         nop_i(), nop_i()),
        (0xf0, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0x100, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x110, 0x01, nop_m(), cmp_ltu_unc(6, 7, 3, 4), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0xd0, qp=7)),
        (0x130, *movl_mlx(7, IA64_PSR_IC | IA64_PSR_I | IA64_PSR_BN)),
        (0x140, 0x10, nop_m(), nop_i(), bsw1()),
        (0x150, 0x08, mov_gr_psr_full(7), srlz_d(), nop_i()),
        (0x160, 0x00, nop_m(), adds(47, 0, 0), nop_i()),
        (0x170, 0x10, nop_m(), nop_i(), br_cond(0x170, 0x1fb0)),

        # Match the non-atomic page-table entry accounting sequence.  The
        # unfinished instruction group crosses an 8 KiB boundary between
        # the checked load/add and store, making an interrupt there
        # deterministic once the timer is due.
        (0x1fb0, 0x01, nop_m(), adds(44, 0, 91), nop_i()),
        (0x1fc0, 0x03, ld2_sa(29, 44), nop_i(), nop_i()),
        (0x1fd0, 0x01, nop_m(), nop_i(), nop_i()),
        (0x1fe0, 0x01, nop_m(), nop_i(), nop_i()),
        (0x1ff0, 0x00, ld2_c_clr(29, 44), adds(31, 1, 29),
         addl(52, 2, 0)),
        (0x2000, 0x0b, adds(47, 1, 47), st2(44, 31), nop_i()),
        (0x2010, 0x00, ld8(9, 13), nop_i(), nop_i()),
        (0x2020, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 9), nop_i()),
        (0x2030, 0x10, nop_m(), nop_i(),
         br_cond(0x2030, 0x1fb0, qp=6)),
        (0x2040, 0x00, rsm(IA64_PSR_I), nop_i(), nop_i()),
        (0x2050, 0x00, ld2(8, 44), adds(10, 0, 44),
         adds(11, 0, 47)),
        (0x2060, 0x00, ld8(12, 5), adds(14, 0, 91), nop_i()),
        (0x2070, 0x10, nop_m(), nop_i(), br_cond(0x2070, 0x2070)),

        # A realistic low-level handler covers the interrupted frame, calls
        # code with a full-size nested frame (forcing RSE spill/reload),
        # unwinds to the vector's zero frame, and only then executes rfi.
        (0x3000, 0x18, nop_m(), nop_m(), cover_b()),
        (0x3010, 0x00, mov_m_ar_gr(20, 64), nop_i(), nop_i()),
        (0x3020, 0x10, nop_m(), nop_i(),
         br_call(0, 0x3020, 0x4000)),
        (0x3030, 0x00, mov_m_gr_ar(20, 64), nop_i(), nop_i()),
        (0x3040, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         rfi_b()),

        (0x4000, 0x00, nop_m(), alloc(36, 96, 88, 0, 0), nop_i()),
        (0x4010, 0x00, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR), nop_i(),
         nop_i()),
        (0x4020, 0x00, mov_m_cr_gr(21, 19), nop_i(), nop_i()),
        (0x4030, *movl_mlx(23, 0x2000)),
        (0x4040, 0x01, nop_m(), cmp4_eq_unc_imm(6, 7, 0, 0),
         nop_i()),
        (0x4050, 0x01, nop_m(), cmp_eq_and(6, 7, 23, 21), nop_i()),
        (0x4060, 0x02, mov_m_ar_gr(17, 44), nop_i(), nop_i()),
        (0x4070, *movl_mlx(24, 10 * IA64_ITC_TICKS_PER_MILLISECOND)),
        (0x4080, 0x00, nop_m(), add(17, 17, 24), nop_i()),
        (0x4090, 0x00, mov_m_gr_cr(17, IA64_CR_ITM), nop_i(), nop_i()),
        (0x40a0, *movl_mlx(22, 0x8020)),
        (0x40b0, 0x00, st8(22, 21, qp=6), nop_i(), nop_i()),
        (0x40c0, *movl_mlx(18, 0x8010)),
        (0x40d0, 0x00, ld8(19, 18, qp=6), nop_i(), nop_i()),
        (0x40e0, 0x00, nop_m(), adds(19, 1, 19, qp=6), nop_i()),
        (0x40f0, 0x00, st8(18, 19, qp=6), nop_i(), nop_i()),
        (0x4100, 0x00, mov_m_gr_ar(36, 64), nop_i(), nop_i()),
        (0x4110, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], entry=0x10, terminal_ip=0x2070, timeout=10.0,
       alat=None, smp="4")
    state = result.state
    expected = state.gr[11] & 0xffff
    if (state.ip != 0x2070 or
        state.exception != IA64_EXCP_NONE or
        state.psr != IA64_PSR_IC | IA64_PSR_BN or
        state.gr[8] != expected or
        state.gr[9] < 1 or
        state.gr[10] != 0x8000 or
        state.gr[14] != 0x8000 or
        state.gr[12] != 0x2000 or
        state.cfm.get("sof") != 73 or
        state.cfm.get("sol") != 70):
        raise RuntimeError(
            "timer_cover_rfi_preserves_large_frame_halfword_rmw failed: "
            f"counter={state.gr[8]!r} expected={expected!r} "
            f"interrupts={state.gr[9]!r} address={state.gr[10]!r} "
            f"bias={state.gr[14]!r} "
            f"iip={state.gr[12]!r} "
            f"sof={state.cfm.get('sof')!r} sol={state.cfm.get('sol')!r} "
            f"ip={state.ip!r} exception={state.exception!r}\n"
            f"{result.register_output}")


def test_rse_large_frame_timer_rfi_preserves_high_caller_local(qemu):
    sentinels = {
        53: 0x1111111111111153,
        54: 0x2222222222222254,
        55: 0x3333333333333355,
        76: 0x4444444444444476,
        91: 0x5555555555555591,
        98: 0x6666666666666698,
    }
    iterations = 0x100001
    result = run_program(qemu, [
        (0x10, *movl_mlx(2, 0x100000)),
        (0x20, 0x00, mov_ar(2, 18), nop_i(), nop_i()),
        # Shift the caller's bottom-of-frame before constructing the exact
        # 73-register kernel frame.  Its high locals then wrap around the
        # 96-entry physical stacked-register file.
        (0x30, 0x00, nop_m(), alloc(40, 45, 41, 0, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x100)),

        (0x100, 0x00, nop_m(), alloc(100, 73, 70, 0, 0), nop_i()),
        (0x110, *movl_mlx(53, sentinels[53])),
        (0x120, *movl_mlx(54, sentinels[54])),
        (0x130, *movl_mlx(55, sentinels[55])),
        (0x140, *movl_mlx(76, sentinels[76])),
        (0x150, *movl_mlx(91, sentinels[91])),
        (0x160, *movl_mlx(98, sentinels[98])),
        (0x170, *movl_mlx(3, 0x8010)),
        (0x180, 0x00, st8(3, 0), nop_i(), nop_i()),
        (0x190, 0x00, nop_m(), nop_i(), nop_i()),
        (0x1a0, 0x10, nop_m(), nop_i(), br_call(0, 0x1a0, 0x300)),
        (0x1b0, 0x00, ld8(2, 3), adds(8, 0, 53), adds(9, 0, 54)),
        (0x1c0, 0x00, nop_m(), adds(10, 0, 55), adds(11, 0, 76)),
        (0x1d0, 0x00, nop_m(), adds(14, 0, 91), adds(15, 0, 98)),
        (0x1e0, 0x10, nop_m(), nop_i(), br_cond(0x1e0, 0x1e0)),

        (0x300, 0x00, nop_m(), alloc(36, 96, 88, 0, 0), nop_i()),
        (0x310, 0x00, adds(4, 0xef, 0), nop_i(), nop_i()),
        (0x320, 0x00, mov_m_gr_cr(4, IA64_CR_ITV), nop_i(), nop_i()),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no longer
        # in the future -- a missed ITC==ITM equality never fires.
        (0x330, 0x02, mov_m_ar_gr(2, 44), nop_i(), nop_i()),
        (0x340, 0x00,
         addl(4, IA64_ITC_TICKS_PER_MILLISECOND, 2), nop_i(), nop_i()),
        (0x350, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0x360, 0x02, mov_m_ar_gr(2, 44), nop_i(), nop_i()),
        (0x370, 0x01, nop_m(), cmp_ltu_unc(6, 7, 2, 4), nop_i()),
        (0x380, 0x10, nop_m(), nop_i(), br_cond(0x380, 0x330, qp=7)),
        (0x390, *movl_mlx(8, iterations - 1)),
        (0x3a0, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0x3b0, *movl_mlx(7, (1 << 13) | (1 << 14) | (1 << 44))),
        (0x3c0, 0x08, mov_gr_psr_full(7), srlz_d(), nop_i()),
        (0x3d0, 0x10, nop_m(), adds(10, 1, 10),
         br_cloop(0x3d0, 0x3d0)),
        # The ITM deadline is serviced by the iothread and delivered via
        # async_run_on_cpu, so under host load it can lag well past the
        # counted loop.  Keep the large frame open with PSR.i set until
        # the handler has run at least once; a fixed iteration count is
        # a wall-clock deadline no emulated timer can promise to meet.
        (0x3e0, *movl_mlx(25, 0x8010)),
        (0x3f0, 0x00, ld8(26, 25), nop_i(), nop_i()),
        (0x400, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 26), nop_i()),
        (0x410, 0x10, nop_m(), nop_i(), br_cond(0x410, 0x3f0, qp=6)),
        (0x420, 0x00, rsm(1 << 14), nop_i(), nop_i()),
        (0x430, 0x00, mov_m_gr_ar(36, 64), nop_i(), nop_i()),
        (0x440, 0x10, nop_m(), nop_i(), br_ret(0)),

        (0x3000, 0x00, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR),
         nop_i(), nop_i()),
        (0x3010, 0x02, mov_m_ar_gr(17, 44), nop_i(), nop_i()),
        (0x3020, *movl_mlx(20, IA64_ITC_TICKS_PER_MILLISECOND)),
        (0x3030, 0x00, nop_m(), add(17, 17, 20), nop_i()),
        (0x3040, 0x00, mov_m_gr_cr(17, IA64_CR_ITM), nop_i(), nop_i()),
        (0x3050, *movl_mlx(18, 0x8010)),
        (0x3060, 0x00, ld8(19, 18), nop_i(), nop_i()),
        (0x3070, 0x00, nop_m(), adds(19, 1, 19), nop_i()),
        (0x3080, 0x00, st8(18, 19), nop_i(), nop_i()),
        (0x3090, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         rfi_b()),
    ], entry=0x10, terminal_ip=0x1e0, timeout=8.0)
    state = result.state
    observed = {
        53: state.gr[8],
        54: state.gr[9],
        55: state.gr[10],
        76: state.gr[11],
        91: state.gr[14],
        98: state.gr[15],
    }
    if (state.ip != 0x1e0 or
        state.exception != IA64_EXCP_NONE or
        observed != sentinels or
        state.gr[2] < 1 or
        state.cfm.get("sof") != 73 or
        state.cfm.get("sol") != 70):
        raise RuntimeError(
            "rse_large_frame_timer_rfi_preserves_high_caller_local failed: "
            f"caller_locals={observed!r} expected={sentinels!r} "
            f"interrupts={state.gr[2]!r} sof={state.cfm.get('sof')!r} "
            f"sol={state.cfm.get('sol')!r} ip={state.ip!r} "
            f"exception={state.exception!r}\n{result.register_output}")

def test_timer_interrupt_exits_chained_loop_after_virtual_deadline(qemu):
    program = [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no
        # longer in the future.
        (0x30, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, addl(4, 10 * IA64_ITC_TICKS_PER_MILLISECOND, 3),
         nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x60, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x70, 0x01, nop_m(), cmp_ltu_unc(6, 7, 3, 4),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x30, qp=7)),
        (0x90, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0xa0, 0x08, mov_gr_psr_full(19), srlz_d(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x3000, 0x02, mov_m_cr_gr(30, IA64_CR_ITM),
         nop_i(), nop_i()),
        (0x3010, 0x02, mov_m_ar_gr(31, 44),
         nop_i(), nop_i()),
        (0x3020, 0x10, nop_m(), nop_i(),
         br_cond(0x3020, 0x3020)),
    ]
    # The host can stop QEMU past the 10 ms between the ITM write and the ITC
    # read.  The interrupt of that deadline stays pending (SDM vol. 2, 5.8.3.6)
    # while the loop arms the next one, and is taken at the unmask with ITC
    # before the new ITM.  Such a run proves nothing and is repeated.
    for _ in range(4):
        result = run_program(qemu, program, entry=0x10, terminal_ip=0x3020,
                             timeout=8.0, poll_initial_s=0.100,
                             poll_max_s=0.100)
        state = result.state
        if (state.ip != 0x3020 or state.exception != IA64_EXCP_NONE or
                state.gr[31] >= state.gr[30]):
            break
    # No polls== or upper-latency bound: delivery lag under host load is
    # unbounded.  The regression this guards -- a TB-chained loop that
    # never yields to the timer -- still fails as a runner timeout.
    if (state.ip != 0x3020 or
        state.exception != IA64_EXCP_NONE or
        state.gr[31] < state.gr[30]):
        raise RuntimeError(
            "timer_interrupt_exits_chained_loop_after_virtual_deadline "
            f"failed: itm={state.gr[30]!r} itc={state.gr[31]!r} "
            f"polls={result.polls} ip={state.ip!r} "
            f"exception={state.exception!r}\n{result.register_output}")

test_async_timer_interrupt_preserves_bank1_grs = require_registers(
    "async_timer_interrupt_preserves_bank1_grs", [
        (0x10, *movl_mlx(16, 0x1116)),
        (0x20, *movl_mlx(27, 0x1127)),
        (0x30, 0x10, nop_m(), nop_i(),
         bsw1()),
        (0x40, *movl_mlx(16, 0x2216)),
        (0x50, *movl_mlx(27, 0x2227)),
        (0x60, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x80, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(0, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(19, (1 << 13) | (1 << 14) | (1 << 44))),
        (0xb0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x3000, 0x00, mov_m_cr_gr(5, IA64_CR_SAPIC_IVR), nop_i(),
         nop_i()),
        (0x3010, *movl_mlx(16, 0xa016)),
        (0x3020, *movl_mlx(27, 0xa027)),
        (0x3030, 0x10, nop_m(), nop_i(),
         bsw1()),
        (0x3040, 0x00, nop_m(), adds(2, 0, 16),
         nop_i()),
        (0x3050, 0x00, nop_m(), adds(3, 0, 27),
         nop_i()),
        (0x3060, 0x10, nop_m(), nop_i(),
         bsw0()),
        (0x3070, *movl_mlx(4, 0x100)),
        (0x3080, 0x00, mov_m_gr_cr(4, 19), nop_i(),
         nop_i()),
        (0x3090, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         rfi_b()),
        (0x100, 0x00, nop_m(), adds(8, 0, 16),
         nop_i()),
        (0x110, 0x00, nop_m(), adds(9, 0, 27),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "psr": (1 << 13) | (1 << 14) | (1 << 44),
        "r2": 0x2216,
        "r3": 0x2227,
        "r8": 0x2216,
        "r9": 0x2227,
        "r16": 0x2216,
        "r27": 0x2227,
    }, entry=0x10)

test_tpr_preserves_mmi_and_mic = require_registers(
    "tpr_preserves_mmi_and_mic", [
        (0x10, *movl_mlx(3, 0x12345678900100ff)),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_SAPIC_TPR), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_cr_gr(31, IA64_CR_SAPIC_TPR), nop_i(),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "exception": IA64_EXCP_NONE,
        "r31": IA64_TPR_MMI | 0xf0,
    }, entry=0x10)

test_tpr_mmi_masks_timer_until_cleared = require_registers(
    "tpr_mmi_masks_timer_until_cleared", [
        (0x10, *movl_mlx(3, IA64_TPR_MMI)),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_SAPIC_TPR), nop_i(),
         nop_i()),
        (0x30, 0x00, adds(4, 0xef, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(4, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(0, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x00, nop_m(), adds(8, 0x2a, 0),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(0, IA64_CR_SAPIC_TPR), nop_i(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x3000, 0x10, nop_m(), adds(31, 0x63, 0),
         br_cond(0x3000, 0x3010)),
        (0x3010, 0x10, nop_m(), nop_i(),
         br_cond(0x3010, 0x3010)),
    ], {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r8": 0x2a,
        "r31": 0x63,
    }, entry=0x10)

# A TPR write that unmasks a pending timer interrupt must have it
# delivered once srlz.d completes, before the next instruction group
# (SDM Vol 2 serialization requirements).  The write may deliver it
# earlier; r8 shows whether the instruction after srlz.d ran first.
test_tpr_unmask_delivers_by_srlz_d = require_registers(
    "tpr_unmask_delivers_by_srlz_d", [
        (0x10, *movl_mlx(3, IA64_TPR_MMI)),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_SAPIC_TPR), nop_i(),
         nop_i()),
        (0x30, 0x00, adds(4, 0xef, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(4, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(0, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x80, 0x01, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_TPR), nop_i(),
         nop_i()),
        (0xa0, 0x01, srlz_d(), nop_i(),
         nop_i()),
        (0xb0, 0x01, nop_m(), adds(8, 0x2a, 0),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (0x3000, 0x10, nop_m(), adds(31, 0x63, 0),
         br_cond(0x3000, 0x3010)),
        (0x3010, 0x10, nop_m(), nop_i(),
         br_cond(0x3010, 0x3010)),
    ], {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r31": 0x63,
    }, entry=0x10)

def sapic_nested_timer_priority_program(first_vector, second_vector):
    psr_ic_i = (1 << 13) | (1 << 14)

    return [
        (0x10, *movl_mlx(3, first_vector)),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no
        # longer in the future.
        (0x30, 0x02, mov_m_ar_gr(4, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, adds(4, 0x1000, 4), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x60, 0x02, mov_m_ar_gr(6, 44), nop_i(),
         nop_i()),
        (0x70, 0x01, nop_m(), cmp_ltu_unc(6, 7, 6, 4),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x30, qp=7)),
        (0x90, *movl_mlx(19, psr_ic_i)),
        (0xa0, 0x08, mov_gr_psr_full(19), srlz_d(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x3000, 0x00, mov_m_cr_gr(5, IA64_CR_SAPIC_IVR),
         adds(31, 1, 31), nop_i()),
        (0x3010, 0x00, nop_m(), cmp4_eq_imm(6, 7, 1, 31),
         nop_i()),
        (0x3020, 0x10, nop_m(), nop_i(),
         br_cond(0x3020, 0x3100, qp=7)),
        (0x3030, *movl_mlx(3, second_vector)),
        (0x3040, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x3050, 0x02, mov_m_ar_gr(4, 44), nop_i(),
         nop_i()),
        (0x3060, 0x00, adds(4, 0x1000, 4), nop_i(),
         nop_i()),
        (0x3070, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x3080, 0x02, mov_m_ar_gr(6, 44), nop_i(),
         nop_i()),
        (0x3090, 0x01, nop_m(), cmp_ltu_unc(6, 7, 6, 4),
         nop_i()),
        (0x30a0, 0x10, nop_m(), nop_i(),
         br_cond(0x30a0, 0x3050, qp=7)),
        (0x30b0, *movl_mlx(19, psr_ic_i)),
        (0x30c0, 0x08, mov_gr_psr_full(19), srlz_d(),
         nop_i()),
        (0x30d0, 0x10, nop_m(), nop_i(),
         br_cond(0x30d0, 0x30d0)),
        (0x3100, 0x00, nop_m(), adds(8, 0x5a, 0),
         nop_i()),
        (0x3110, 0x10, nop_m(), nop_i(),
         br_cond(0x3110, 0x3110)),
    ]

test_sapic_extint_masks_external_until_eoi = require_registers(
    "sapic_extint_masks_external_until_eoi",
    sapic_nested_timer_priority_program(0x00, 0xf0),
    {
        "ip": 0x30d0,
        "exception": IA64_EXCP_NONE,
        "r5": 0x00,
        "r8": 0,
        "r31": 1,
    }, entry=0x10)

test_sapic_same_class_higher_vector_preempts = require_registers(
    "sapic_same_class_higher_vector_preempts",
    sapic_nested_timer_priority_program(0xf0, 0xf1),
    {
        "ip": 0x3110,
        "exception": IA64_EXCP_NONE,
        "r5": 0xf1,
        "r8": 0x5a,
        "r31": 2,
    }, entry=0x10)


# 460GX: the south bridge's 8259 drives the processor's LINT0 pin, steered by
# LRR0.  The pin must do nothing while LRR0 keeps its masked reset value, pend
# ExtINT (vector 0, level) once LRR0 is programmed the way the SDV firmware
# does (0x8700), withdraw it when masked again and re-pend it when unmasked;
# the INTA byte then fetches the PIC's vector.  Ports are reached through the
# sparse legacy I/O window in physical mode.
def _sparse_port(port):
    return (0x8000000000000000 | 0xffffc000000 |
            ((port >> 2) << 12) | (port & 0xfff))


# LRR.ipp = 1 makes a LINT pin active low (SDM Vol. 2 Table 5-14).  The zx1
# board leaves LINT0 unconnected and low: level-triggered and active low it
# is asserted and pends its vector, active high it withdraws it.
test_lrr_active_low_pin_asserted_when_low = require_registers(
    "lrr_active_low_pin_asserted_when_low", [
        (0x10, *movl_mlx(3, IA64_LRR_IPP | IA64_LRR_TM | 0x20)),
        (0x20, 0x01, mov_m_gr_cr(3, IA64_CR_LRR0), nop_i(), nop_i()),
        (0x30, 0x01, mov_m_cr_gr(8, IA64_CR_SAPIC_IRR0), nop_i(), nop_i()),
        (0x40, *movl_mlx(3, IA64_LRR_TM | 0x20)),
        (0x50, 0x01, mov_m_gr_cr(3, IA64_CR_LRR0), nop_i(), nop_i()),
        (0x60, 0x01, mov_m_cr_gr(9, IA64_CR_SAPIC_IRR0), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r8": 1 << 0x20,
        "r9": 0,
    }, entry=0x10)


# 460GX: a lowest-priority I/O interrupt goes to the processor with the
# lowest enabled XTPR, not to the entry's destination (SSDM 3.7).  Each
# processor's XTP byte store loads its agent's XTPR in the SAC (CBN 00:0
# C0h-C7h, read-only to configuration writes, 80h = disabled out of reset;
# SSDM 2.6.1.1).  Processor 0 stores 08h, processor 1 02h; processor 0 aims
# IRQ 0 (the 8254's counter 0) at itself with delivery mode 001, and
# processor 1 takes it.  r20 is the vector processor 1 took, r21-r23 the
# XTPR dwords before and after a configuration write of 0.
_XTP_BYTE = (1 << 63) | 0xfee00000 + 0x1e0008
_XTP_PID = (1 << 63) | 0xfec00000
_XTP_READY = 0x8000
_XTP_VECTOR = 0x8010
_XTP_IVA = 0x200000
_XTP_SAC_XTPRS = 0x80ff00c0
_XTP_PROCESSOR_1 = [
    (_XTP_IVA + 0x3000, 0x01, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR),
     nop_i(), nop_i()),
    (_XTP_IVA + 0x3010, *movl_mlx(18, _XTP_VECTOR)),
    (_XTP_IVA + 0x3020, 0x01, st8(18, 16), nop_i(), nop_i()),
    (_XTP_IVA + 0x3030, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI),
     nop_i(), nop_i()),
    (_XTP_IVA + 0x3040, 0x01, srlz_d(), nop_i(), nop_i()),
    (_XTP_IVA + 0x3050, 0x11, nop_m(), nop_i(), rfi_b()),

    # Processor 1, woken at the image base.
    (0x100000, *movl_mlx(3, _XTP_IVA)),
    (0x100010, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
    (0x100020, 0x01, srlz_i(), nop_i(), nop_i()),
    (0x100030, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_TPR), nop_i(), nop_i()),
    (0x100040, 0x01, srlz_d(), nop_i(), nop_i()),
    (0x100050, *movl_mlx(2, _XTP_BYTE)),
    (0x100060, 0x01, adds(4, 0x02, 0), nop_i(), nop_i()),
    (0x100070, 0x01, st1_postinc(2, 4, 0), nop_i(), nop_i()),
    (0x100080, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I | IA64_PSR_BN)),
    (0x100090, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
    (0x1000a0, *movl_mlx(4, _XTP_READY)),
    (0x1000b0, 0x01, adds(5, 1, 0), nop_i(), nop_i()),
    (0x1000c0, 0x01, st8(4, 5), nop_i(), nop_i()),
    (0x1000d0, *movl_mlx(8, 0x1000000)),
    (0x1000e0, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
    (0x1000f0, *movl_mlx(9, _XTP_VECTOR)),
    # The wake-up IPI (vector F0h) is taken first.
    (0x100100, 0x01, ld8(20, 9), nop_i(), nop_i()),
    (0x100110, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0x40, 20), nop_i()),
    (0x100120, 0x10, nop_m(), nop_i(),
     br_cloop(0x100120, 0x100100, qp=7)),
    (0x100130, *movl_mlx(2, _sparse_port(0xcf8))),
    (0x100140, *movl_mlx(3, _sparse_port(0xcfc))),
    (0x100150, *movl_mlx(4, _XTP_SAC_XTPRS)),
    (0x100160, 0x01, st4(2, 4), nop_i(), nop_i()),
    (0x100170, 0x01, ld4(21, 3), nop_i(), nop_i()),
    (0x100180, 0x01, st4(3, 0), nop_i(), nop_i()),
    (0x100190, 0x01, ld4(22, 3), nop_i(), nop_i()),
    (0x1001a0, 0x01, adds(4, 4, 4), nop_i(), nop_i()),
    (0x1001b0, 0x01, st4(2, 4), nop_i(), nop_i()),
    (0x1001c0, 0x01, ld4(23, 3), nop_i(), nop_i()),
    (0x1001d0, 0x10, nop_m(), nop_i(), br_cond(0x1001d0, 0x1001d0)),
]
test_xtpr_redirects_lowest_priority_interrupt = require_registers(
    "xtpr_redirects_lowest_priority_interrupt", [
        (0x10, *movl_mlx(2, _XTP_BYTE)),
        (0x20, 0x01, adds(4, 0x08, 0), nop_i(), nop_i()),
        (0x30, 0x01, st1_postinc(2, 4, 0), nop_i(), nop_i()),
        (0x40, *movl_mlx(2, (1 << 63) | 0xfee01000)),
        (0x50, 0x01, adds(3, 0xf0, 0), nop_i(), nop_i()),
        (0x60, 0x01, st8(2, 3), nop_i(), nop_i()),  # wake processor 1
        (0x70, *movl_mlx(4, _XTP_READY)),
        (0x80, 0x01, ld8(5, 4), nop_i(), nop_i()),
        (0x90, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 5), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0x80, qp=6)),
        # PID entry 0: destination 00.00, lowest priority, vector 40h.
        (0xb0, *movl_mlx(2, _XTP_PID)),
        (0xc0, 0x01, adds(3, 0x11, 0), adds(8, 0x10, 2), nop_i()),
        (0xd0, 0x01, st4(2, 3), nop_i(), nop_i()),
        (0xe0, 0x01, st4(8, 0), nop_i(), nop_i()),
        (0xf0, 0x01, adds(3, 0x10, 0), nop_i(), nop_i()),
        (0x100, 0x01, st4(2, 3), nop_i(), nop_i()),
        (0x110, 0x01, adds(3, 0x140, 0), nop_i(), nop_i()),
        (0x120, 0x01, st4(8, 3), nop_i(), nop_i()),
        # 8254 counter 0: mode 0, count 10h; OUT rises at terminal count.
        (0x130, *movl_mlx(2, _sparse_port(0x43))),
        (0x140, *movl_mlx(3, _sparse_port(0x40))),
        (0x150, 0x01, adds(4, 0x30, 0), nop_i(), nop_i()),
        (0x160, 0x01, st1_postinc(2, 4, 0), nop_i(), nop_i()),
        (0x170, 0x01, adds(4, 0x10, 0), nop_i(), nop_i()),
        (0x180, 0x01, st1_postinc(3, 4, 0), nop_i(), nop_i()),
        (0x190, 0x01, st1_postinc(3, 0, 0), nop_i(), nop_i()),
        (0x1a0, 0x10, nop_m(), nop_i(), br_cond(0x1a0, 0x1a0)),
    ] + _XTP_PROCESSOR_1, {
        "ip": 0x1001d0,
        "exception": IA64_EXCP_NONE,
        "r20": 0x40,
        "r21": 0x80800208,
        "r22": 0x80800208,
        "r23": 0x80808080,
    }, entry=0x10, cpu="merced", machine="460gx", alat=None, smp="2",
    state_cpu=1)


# An IPI with the redirection hint, address bit 3, follows the same rule:
# "both I/O interrupts and inter-processor interrupts are delivered in this
# manner" (SSDM 3.7).  Processor 0 aims it at itself, processor 1 takes it.
test_xtpr_redirects_interprocessor_interrupt = require_registers(
    "xtpr_redirects_interprocessor_interrupt", [
        (0x10, *movl_mlx(2, _XTP_BYTE)),
        (0x20, 0x01, adds(4, 0x08, 0), nop_i(), nop_i()),
        (0x30, 0x01, st1_postinc(2, 4, 0), nop_i(), nop_i()),
        (0x40, *movl_mlx(2, (1 << 63) | 0xfee01000)),
        (0x50, 0x01, adds(3, 0xf0, 0), nop_i(), nop_i()),
        (0x60, 0x01, st8(2, 3), nop_i(), nop_i()),  # wake processor 1
        (0x70, *movl_mlx(4, _XTP_READY)),
        (0x80, 0x01, ld8(5, 4), nop_i(), nop_i()),
        (0x90, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 5), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0x80, qp=6)),
        (0xb0, *movl_mlx(2, (1 << 63) | 0xfee00008)),
        (0xc0, 0x01, adds(3, 0x40, 0), nop_i(), nop_i()),
        (0xd0, 0x01, st8(2, 3), nop_i(), nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(), br_cond(0xe0, 0xe0)),
    ] + _XTP_PROCESSOR_1, {
        "ip": 0x1001d0,
        "exception": IA64_EXCP_NONE,
        "r20": 0x40,
        "r21": 0x80800208,
        "r22": 0x80800208,
        "r23": 0x80808080,
    }, entry=0x10, cpu="merced", machine="460gx", alat=None, smp="2",
    state_cpu=1)


def _msi_program(address, data):
    """Processor 0 has an 8254x at 00:05.0 send one message."""
    bar = 0xee040000
    stores = [
        (_sparse_port(0xcf8), 0x80002810), (_sparse_port(0xcfc), bar),
        (_sparse_port(0xcf8), 0x80002804), (_sparse_port(0xcfc), 6),
        (_sparse_port(0xcf8), 0x800028f4), (_sparse_port(0xcfc), address),
        (_sparse_port(0xcf8), 0x800028fc), (_sparse_port(0xcfc), data),
        (_sparse_port(0xcf8), 0x800028f0), (_sparse_port(0xcfc), 1 << 16),
        ((1 << 63) | bar + 0xd0, 1),        # IMS: TXDW
        ((1 << 63) | bar + 0xc8, 1),        # ICS
    ]
    bundles = []
    ip = 0xb0
    for target, value in stores:
        bundles += [
            (ip, *movl_mlx(2, target)),
            (ip + 0x10, *movl_mlx(3, value)),
            (ip + 0x20, 0x01, st4(2, 3), nop_i(), nop_i()),
        ]
        ip += 0x30
    return bundles + [(ip, 0x10, nop_m(), nop_i(), br_cond(ip, ip))]


# A PCI card's message is an inbound interrupt transaction (SSDM 4.1.3), so
# it follows the rule as well: with delivery mode 001, or with the
# redirection hint, processor 1 takes what names processor 0.
def _xtpr_redirects_message(name, address, data):
    return require_registers(name, [
        (0x10, *movl_mlx(2, _XTP_BYTE)),
        (0x20, 0x01, adds(4, 0x08, 0), nop_i(), nop_i()),
        (0x30, 0x01, st1_postinc(2, 4, 0), nop_i(), nop_i()),
        (0x40, *movl_mlx(2, (1 << 63) | 0xfee01000)),
        (0x50, 0x01, adds(3, 0xf0, 0), nop_i(), nop_i()),
        (0x60, 0x01, st8(2, 3), nop_i(), nop_i()),  # wake processor 1
        (0x70, *movl_mlx(4, _XTP_READY)),
        (0x80, 0x01, ld8(5, 4), nop_i(), nop_i()),
        (0x90, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 5), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0x80, qp=6)),
    ] + _msi_program(address, data) + _XTP_PROCESSOR_1, {
        "ip": 0x1001d0,
        "exception": IA64_EXCP_NONE,
        "r20": 0x40,
        "r21": 0x80800208,
        "r22": 0x80800208,
        "r23": 0x80808080,
    }, entry=0x10, cpu="merced", machine="460gx", alat=None, smp="2",
        extra_args=("-nic", "none", "-device", "e1000,bus=pci,addr=5"),
        state_cpu=1)


test_xtpr_redirects_lowest_priority_message = _xtpr_redirects_message(
    "xtpr_redirects_lowest_priority_message", 0xfee00000, 0x140)
test_xtpr_redirects_hinted_message = _xtpr_redirects_message(
    "xtpr_redirects_hinted_message", 0xfee00008, 0x40)


def lint0_extint_program():
    psr_ic = 1 << 13
    ivr_spurious = 0x0f
    lrr0_extint_level = IA64_LRR_TM | IA64_LRR_DM_EXTINT

    return [
        # 8259 master: ICW1-4 with vector base 8, then unmask IRQ 0 only.
        (0x10, *movl_mlx(2, _sparse_port(0x20))),
        (0x20, *movl_mlx(3, _sparse_port(0x21))),
        (0x30, 0x00, adds(4, 0x11, 0), nop_i(), nop_i()),
        (0x40, 0x00, st1_postinc(2, 4, 0), nop_i(), nop_i()),
        (0x50, 0x00, adds(4, 0x08, 0), nop_i(), nop_i()),
        (0x60, 0x00, st1_postinc(3, 4, 0), nop_i(), nop_i()),
        (0x70, 0x00, adds(4, 0x04, 0), nop_i(), nop_i()),
        (0x80, 0x00, st1_postinc(3, 4, 0), nop_i(), nop_i()),
        (0x90, 0x00, adds(4, 0x01, 0), nop_i(), nop_i()),
        (0xa0, 0x00, st1_postinc(3, 4, 0), nop_i(), nop_i()),
        (0xb0, 0x00, adds(4, 0xfe, 0), nop_i(), nop_i()),
        (0xc0, 0x00, st1_postinc(3, 4, 0), nop_i(), nop_i()),
        # 8254 counter 0: mode 0, count 0x0010 -> OUT rises at terminal count
        # within microseconds and stays high, so IRQ 0 stays requested until
        # the INTA cycle however late it comes.  Not mode 2: its OUT drops
        # for one clock every period, and the 8259 withdraws an edge request
        # whose input drops before the acknowledge (spurious IR7 = 0x0f).
        (0xd0, *movl_mlx(2, _sparse_port(0x43))),
        (0xe0, *movl_mlx(3, _sparse_port(0x40))),
        (0xf0, 0x00, adds(4, 0x30, 0), nop_i(), nop_i()),
        (0x100, 0x00, st1_postinc(2, 4, 0), nop_i(), nop_i()),
        (0x110, 0x00, adds(4, 0x10, 0), nop_i(), nop_i()),
        (0x120, 0x00, st1_postinc(3, 4, 0), nop_i(), nop_i()),
        (0x130, 0x00, st1_postinc(3, 0, 0), nop_i(), nop_i()),
        # psr.ic on so IVR is readable; interrupts stay off (psr.i = 0).
        (0x140, *movl_mlx(19, psr_ic)),
        (0x150, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        # Wait for the tick: poll the master's IRR (OCW3 read IRR) until
        # bit 0 is set, bounded by lc.
        (0x160, *movl_mlx(2, _sparse_port(0x20))),
        (0x170, *movl_mlx(8, 0x100000)),
        (0x180, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0x190, 0x00, adds(4, 0x0a, 0), nop_i(), nop_i()),
        (0x1a0, 0x00, st1_postinc(2, 4, 0), nop_i(), nop_i()),
        (0x1b0, 0x00, ld1(5, 2), nop_i(), nop_i()),
        (0x1c0, 0x00, nop_m(), tbit_z(6, 7, 5, 0), nop_i()),
        (0x1d0, 0x10, nop_m(), nop_i(), br_cloop(0x1d0, 0x1b0, qp=6)),
        # LRR0 still holds its masked reset value: nothing pended.
        (0x1e0, 0x00, mov_m_cr_gr(9, IA64_CR_SAPIC_IVR), nop_i(), nop_i()),
        # Program LRR0 for a level ExtINT as the firmware does; the asserted
        # INTR line now pends vector 0 (IRR0 shows it without acknowledging).
        (0x1f0, *movl_mlx(3, lrr0_extint_level)),
        (0x200, 0x00, mov_m_gr_cr(3, IA64_CR_LRR0), nop_i(), nop_i()),
        (0x210, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x220, 0x00, mov_m_cr_gr(13, IA64_CR_SAPIC_IRR0), nop_i(), nop_i()),
        # Masking the pin withdraws the pending level indication while the
        # INTR line is still asserted: IVR is spurious.
        (0x230, *movl_mlx(14, IA64_VECTOR_MASKED | lrr0_extint_level)),
        (0x240, 0x00, mov_m_gr_cr(14, IA64_CR_LRR0), nop_i(), nop_i()),
        (0x250, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x260, 0x00, mov_m_cr_gr(12, IA64_CR_SAPIC_IVR), nop_i(), nop_i()),
        # Unmasking pends vector 0 again, so the line was live all along.
        (0x270, 0x00, mov_m_gr_cr(3, IA64_CR_LRR0), nop_i(), nop_i()),
        (0x280, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x290, 0x00, mov_m_cr_gr(10, IA64_CR_SAPIC_IVR), nop_i(), nop_i()),
        # The INTA byte in the processor interrupt block runs the 8259 cycle.
        (0x2a0, *movl_mlx(2, 0x80000000fefe0000)),
        (0x2b0, 0x00, ld1(11, 2), nop_i(), nop_i()),
        (0x2c0, 0x00, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(), nop_i()),
        (0x2d0, 0x10, nop_m(), nop_i(), br_cond(0x2d0, 0x2d0)),
    ]


test_lint0_follows_lrr0_mask_and_extint = require_registers(
    "lint0_follows_lrr0_mask_and_extint",
    lint0_extint_program(),
    {
        "ip": 0x2d0,
        "exception": IA64_EXCP_NONE,
        "r9": 0x0f,
        "r10": 0x00,
        "r11": 0x08,
        "r12": 0x0f,
        "r13": 0x01,
    }, entry=0x10, cpu="merced", machine="460gx")

test_masked_itv_discards_due_timer = require_registers(
    "masked_itv_discards_due_timer", [
        (0x10, *movl_mlx(3, IA64_VECTOR_MASKED | 0xef)),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(4, 0x1000)),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(8, 0x10000)),
        (0x70, 0x02, nop_m(), mov_lc_gr(8),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cloop(0x80, 0x80)),
        (0x90, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0xc0, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (0x3000, 0x10, nop_m(), adds(31, 0x64, 0),
         br_cond(0x3000, 0x3000)),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r31": 0,
    }, entry=0x10)

test_invalid_itv_vector_is_ignored = require_registers(
    "invalid_itv_vector_is_ignored", [
        (0x10, *movl_mlx(3, 1)),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(4, 0x1000)),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(8, 0x10000)),
        (0x70, 0x02, nop_m(), mov_lc_gr(8),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cloop(0x80, 0x80)),
        (0x90, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0xa0, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x3000, 0x10, nop_m(), adds(31, 0x66, 0),
         br_cond(0x3000, 0x3000)),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r31": 0,
    }, entry=0x10)

test_past_itm_does_not_fire = require_registers(
    "past_itm_does_not_fire", [
        (0x10, *movl_mlx(4, 0x200000)),
        (0x20, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(4, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(0, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x70, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x70, 0x80)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        (0x3000, 0x10, nop_m(), adds(31, 0x55, 0),
         br_cond(0x3000, 0x3000)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_past_rearmed_itm_does_not_interrupt = require_registers(
    "past_rearmed_itm_does_not_interrupt", [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(0, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(0, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x60, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x60, 0x70)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x3000, 0x00, mov_m_cr_gr(5, IA64_CR_SAPIC_IVR),
         adds(31, 1, 31),
         nop_i()),
        (0x3010, 0x00, nop_m(), cmp4_eq_imm(6, 7, 1, 31),
         nop_i()),
        (0x3020, 0x10, nop_m(), nop_i(),
         br_cond(0x3020, 0x3080, qp=7)),
        (0x3030, *movl_mlx(4, 0x200000)),
        (0x3040, 0x00, mov_m_gr_ar(4, 44), nop_i(),
         nop_i()),
        (0x3050, *movl_mlx(6, 0x100)),
        (0x3060, 0x00, mov_m_gr_cr(6, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x3070, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         rfi_b()),
        (0x3080, 0x00, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI),
         adds(8, 0x2a, 0),
         nop_i()),
        (0x3090, 0x10, nop_m(), nop_i(),
         br_cond(0x3090, 0x3090)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r31": 1,
    }, entry=0x10)

test_future_itm_rearm_preserves_pended_timer_irr = require_registers(
    "future_itm_rearm_preserves_pended_timer_irr", [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(4, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(5, 0x100000000)),
        (0x60, 0x00, add(5, 4, 5), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(5, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x90, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), adds(8, 0x2a, 0),
         br_cond(0xa0, 0xa0)),
        (0x3000, 0x10, nop_m(), adds(31, 0x66, 0),
         br_cond(0x3000, 0x3010)),
        (0x3010, 0x10, nop_m(), nop_i(),
         br_cond(0x3010, 0x3010)),
    ], {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r31": 0x66,
    }, entry=0x10)

test_masking_itv_preserves_pended_timer_irr = require_registers(
    "masking_itv_preserves_pended_timer_irr", [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, 0x00, mov_m_gr_ar(4, 44), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(3, IA64_VECTOR_MASKED | 0xef)),
        (0x60, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, 0x10, nop_m(), adds(8, 0x2a, 0),
         br_cond(0x90, 0x90)),
        (0x3000, 0x10, nop_m(), adds(31, 0x67, 0),
         br_cond(0x3000, 0x3010)),
        (0x3010, 0x10, nop_m(), nop_i(),
         br_cond(0x3010, 0x3010)),
    ], {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r31": 0x67,
    }, entry=0x10)


# The ITM deadline cases below need one write to land before ITC reaches the
# deadline in r4, and a loaded host can stop the vCPU for longer than the
# deadline is ahead.  r10 reads ITC after that write: a run in which it has
# already reached r4 tests nothing, so it runs again.  The reprogram cases
# replace a deadline 5 ms ahead with a second write; if that write comes late,
# the first deadline matches first, and the interrupt it pends is right.
ITM_DEADLINE_ATTEMPTS = 5


def _run_itm_deadline_case(qemu, name, bundles, terminal_ip):
    for _ in range(ITM_DEADLINE_ATTEMPTS):
        result = run_program(qemu, bundles, entry=0x10,
                             terminal_ip=terminal_ip)
        if result.state.gr[10] < result.state.gr[4]:
            return result
    raise RuntimeError(
        f"{name} failed: ITC reached the deadline before the ITM write "
        f"in all {ITM_DEADLINE_ATTEMPTS} runs\n"
        f"{result.register_output}")


def test_future_itm_rearm_uses_latest_deadline(qemu):
    result = _run_itm_deadline_case(
        qemu, "future_itm_rearm_uses_latest_deadline", [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(), nop_i()),
        (0x30, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x40, 0x00, addl(4, IA64_ITC_ADDL_DELAY_TICKS, 3),
         nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0x60, *movl_mlx(6, IA64_ITC_ADDL_DELAY_TICKS)),
        (0x70, 0x00, nop_m(), add(5, 4, 6), nop_i()),
        (0x80, 0x00, mov_m_gr_cr(5, IA64_CR_ITM), nop_i(), nop_i()),
        (0x90, 0x02, mov_m_ar_gr(10, 44), nop_i(), nop_i()),
        (0xa0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I)),
        (0xb0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
        (0x3000, 0x00, mov_m_cr_gr(6, IA64_CR_SAPIC_IVR),
         nop_i(), nop_i()),
        (0x3010, 0x02, mov_m_ar_gr(8, 44), nop_i(), nop_i()),
        (0x3020, 0x00, mov_m_cr_gr(9, IA64_CR_ITM), nop_i(), nop_i()),
        (0x3030, 0x10, nop_m(), nop_i(), br_cond(0x3030, 0x3030)),
    ], terminal_ip=0x3030)
    state = result.state
    if (state.exception != IA64_EXCP_NONE or
        state.gr[6] != 0xef or
        state.gr[8] < state.gr[5] or
        state.gr[9] != state.gr[5]):
        raise RuntimeError(
            "future_itm_rearm_uses_latest_deadline failed: "
            f"exception={state.exception!r} vector={state.gr[6]!r} "
            f"old_itm={state.gr[4]!r} "
            f"new_itm={state.gr[5]!r} fired_itc={state.gr[8]!r} "
            f"fired_itm={state.gr[9]!r}\n{result.register_output}")


def test_past_itm_reprogram_cancels_future_deadline(qemu):
    result = _run_itm_deadline_case(
        qemu, "past_itm_reprogram_cancels_future_deadline", [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(), nop_i()),
        (0x30, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x40, 0x00, addl(4, IA64_ITC_ADDL_DELAY_TICKS, 3),
         nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0x60, 0x00, adds(5, -1, 3), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_gr_cr(5, IA64_CR_ITM), nop_i(), nop_i()),
        (0x80, 0x02, mov_m_ar_gr(10, 44), nop_i(), nop_i()),
        (0x90, *movl_mlx(7, IA64_ITC_ADDL_DELAY_TICKS)),
        (0xa0, 0x00, nop_m(), add(7, 4, 7), nop_i()),
        (0xb0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I)),
        (0xc0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0xd0, 0x02, mov_m_ar_gr(6, 44), nop_i(), nop_i()),
        (0xe0, 0x00, nop_m(), cmp_ltu_unc(6, 7, 6, 7), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xd0, qp=6)),
        (0x100, 0x10, nop_m(), nop_i(), br_cond(0x100, 0x100)),
        (0x3000, 0x00, mov_m_cr_gr(9, IA64_CR_SAPIC_IVR),
         nop_i(), nop_i()),
        (0x3010, 0x00, nop_m(), adds(8, 1, 8), nop_i()),
        (0x3020, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(), rfi_b()),
    ], terminal_ip=0x100)
    state = result.state
    if (state.exception != IA64_EXCP_NONE or
        state.gr[6] < state.gr[7] or state.gr[8] != 0):
        raise RuntimeError(
            "past_itm_reprogram_cancels_future_deadline failed: "
            f"exception={state.exception!r} old_itm={state.gr[4]!r} "
            f"cancel_itm={state.gr[5]!r} "
            f"wait_itc={state.gr[7]!r} final_itc={state.gr[6]!r} "
            f"interrupts={state.gr[8]!r}\n"
            f"{result.register_output}")


# ITC equal to ITM raises an Interval Timer interrupt (SDM Vol 2 3.3.4.2), and
# with ITV.m clear the occurrence is pended (5.8.3.6, Table 5-12), whatever the
# guest writes to ITM or ITV afterwards.  The model pends it from a QEMU timer
# whose callback reaches the vCPU later, so a write or a read in between must
# pend it first (ia64_itc_check_timer()).  Each case arms ITM 1 ms ahead, reads ITC
# after the arm (r10), and waits with PSR.i = 0 until an ITC read (r11) is at
# the deadline; the steps after the wait start at 0xa0.
def _itm_match_program(after_wait):
    return [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(), nop_i()),
        (0x30, 0x02, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x40, 0x00, addl(4, IA64_ITC_TICKS_PER_MILLISECOND, 3),
         nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
        (0x60, 0x02, mov_m_ar_gr(10, 44), nop_i(), nop_i()),
        (0x70, 0x02, mov_m_ar_gr(11, 44), nop_i(), nop_i()),
        (0x80, 0x00, nop_m(), cmp_ltu_unc(6, 7, 11, 4), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x70, qp=6)),
        *after_wait,
    ]


ITV_VECTOR_IRR3_BIT = 1 << (0xef - 192)


def test_armed_itm_match_pends_before_past_itm_write(qemu):
    result = _run_itm_deadline_case(
        qemu, "armed_itm_match_pends_before_past_itm_write",
        _itm_match_program([
            (0xa0, 0x00, adds(5, -1, 3), nop_i(), nop_i()),
            (0xb0, 0x00, mov_m_gr_cr(5, IA64_CR_ITM), nop_i(), nop_i()),
            (0xc0, *movl_mlx(7, IA64_ITC_TICKS_PER_MILLISECOND)),
            (0xd0, 0x00, nop_m(), add(7, 4, 7), nop_i()),
            (0xe0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I)),
            (0xf0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
            (0x100, 0x02, mov_m_ar_gr(6, 44), nop_i(), nop_i()),
            (0x110, 0x00, nop_m(), cmp_ltu_unc(6, 7, 6, 7), nop_i()),
            (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x100, qp=6)),
            (0x130, 0x10, nop_m(), nop_i(), br_cond(0x130, 0x130)),
            (0x3000, 0x00, mov_m_cr_gr(9, IA64_CR_SAPIC_IVR),
             nop_i(), nop_i()),
            (0x3010, 0x00, nop_m(), adds(8, 1, 8), nop_i()),
            (0x3020, 0x10, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
             rfi_b()),
        ]), terminal_ip=0x130)
    state = result.state
    if (state.exception != IA64_EXCP_NONE or
        state.gr[8] != 1 or state.gr[9] != 0xef):
        raise RuntimeError(
            "armed_itm_match_pends_before_past_itm_write failed: "
            f"exception={state.exception!r} itm={state.gr[4]!r} "
            f"wait_itc={state.gr[11]!r} interrupts={state.gr[8]!r} "
            f"vector={state.gr[9]!r}\n{result.register_output}")


def test_armed_itm_match_shows_in_irr(qemu):
    result = _run_itm_deadline_case(
        qemu, "armed_itm_match_shows_in_irr",
        _itm_match_program([
            (0xa0, 0x00, mov_m_cr_gr(12, IA64_CR_SAPIC_IRR3),
             nop_i(), nop_i()),
            (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
        ]), terminal_ip=0xb0)
    state = result.state
    if (state.exception != IA64_EXCP_NONE or
        not state.gr[12] & ITV_VECTOR_IRR3_BIT):
        raise RuntimeError(
            "armed_itm_match_shows_in_irr failed: "
            f"exception={state.exception!r} itm={state.gr[4]!r} "
            f"wait_itc={state.gr[11]!r} irr3={state.gr[12]:#x}\n"
            f"{result.register_output}")


def test_armed_itm_match_survives_itv_mask(qemu):
    result = _run_itm_deadline_case(
        qemu, "armed_itm_match_survives_itv_mask",
        _itm_match_program([
            (0xa0, *movl_mlx(13, IA64_VECTOR_MASKED | 0xef)),
            (0xb0, 0x00, mov_m_gr_cr(13, IA64_CR_ITV), nop_i(), nop_i()),
            (0xc0, 0x00, mov_m_cr_gr(12, IA64_CR_SAPIC_IRR3),
             nop_i(), nop_i()),
            (0xd0, 0x10, nop_m(), nop_i(), br_cond(0xd0, 0xd0)),
        ]), terminal_ip=0xd0)
    state = result.state
    if (state.exception != IA64_EXCP_NONE or
        not state.gr[12] & ITV_VECTOR_IRR3_BIT):
        raise RuntimeError(
            "armed_itm_match_survives_itv_mask failed: "
            f"exception={state.exception!r} itm={state.gr[4]!r} "
            f"wait_itc={state.gr[11]!r} irr3={state.gr[12]:#x}\n"
            f"{result.register_output}")



def test_armed_itm_match_survives_itc_write_back(qemu):
    result = _run_itm_deadline_case(
        qemu, "armed_itm_match_survives_itc_write_back",
        _itm_match_program([
            (0xa0, 0x00, mov_m_gr_ar(3, 44), nop_i(), nop_i()),
            (0xb0, 0x00, mov_m_cr_gr(12, IA64_CR_SAPIC_IRR3),
             nop_i(), nop_i()),
            (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
        ]), terminal_ip=0xc0)
    state = result.state
    if (state.exception != IA64_EXCP_NONE or
        not state.gr[12] & ITV_VECTOR_IRR3_BIT):
        raise RuntimeError(
            "armed_itm_match_survives_itc_write_back failed: "
            f"exception={state.exception!r} itm={state.gr[4]!r} "
            f"wait_itc={state.gr[11]!r} irr3={state.gr[12]:#x}\n"
            f"{result.register_output}")


INTERRUPTION_PSR_INPUT = (
    IA64_PSR_UP | IA64_PSR_MFL | IA64_PSR_MFH |
    IA64_PSR_AC | IA64_PSR_IC | IA64_PSR_I | IA64_PSR_PK |
    IA64_PSR_DFL | IA64_PSR_DFH | IA64_PSR_SP |
    IA64_PSR_DI | IA64_PSR_SI | IA64_PSR_DT | IA64_PSR_RT |
    IA64_PSR_MC
)

INTERRUPTION_PSR_EXPECTED = (
    IA64_PSR_BE | IA64_PSR_UP | IA64_PSR_MFL | IA64_PSR_MFH |
    IA64_PSR_PK | IA64_PSR_DT | IA64_PSR_PP | IA64_PSR_RT |
    IA64_PSR_MC
)

test_exception_entry_initializes_psr = require_registers(
    "exception_entry_initializes_psr", [
        (0x10, *movl_mlx(16, IA64_DCR_BE | IA64_DCR_PP)),
        (0x20, *movl_mlx(19, INTERRUPTION_PSR_INPUT)),
        (0x30, 0x00, mov_m_gr_cr(16, 0), adds(31, 0x60, 0),
         nop_i()),
        *rfi_to_gr(0x40, 19, 31),
        (0x60, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x70, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_psr_gr(29), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 16),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x20, IA64_BREAK_VECTOR + 0x20)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r29": INTERRUPTION_PSR_EXPECTED,
        "r30": INTERRUPTION_PSR_INPUT,
    }, entry=0x10)

test_mov_pkr_does_not_alias_interruption_crs = require_registers(
    "mov_pkr_does_not_alias_interruption_crs", [
        (0x10, 0x00, addl(2, 0x1234, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(2, 19), nop_i(),
         nop_i()),
        (0x30, 0x00, addl(3, 0x103, 0), addl(4, 0x5601, 0),
         nop_i()),
        (0x40, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(),
         nop_i()),
        (0x50, 0x09, mov_m_cr_gr(5, 19), mov_pkr_indexed_read(6, 3, bit36=1),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r5": 0x1234,
        "r6": 0x5601,
    }, entry=0x10)

test_rfi_resumes_at_ipsr_ri_slot = require_registers(
    "rfi_resumes_at_ipsr_ri_slot", [
        (0x10, *movl_mlx(19, 1 << 41)),
        (0x20, *movl_mlx(20, 0x60)),
        (0x30, 0x00, mov_m_gr_cr(19, 16), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x60, 0x10, adds(30, 0x11, 0), adds(31, 0x22, 0),
         br_cond(0x60, 0x70)),
        (0x70, 0x00, mov_m_psr_gr(29), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r29": 0,
        "r30": 0,
        "r31": 0x22,
    }, entry=0x10)

test_mov_from_psr_does_not_copy_execution_slot_to_rfi = require_registers(
    "mov_from_psr_does_not_copy_execution_slot_to_rfi", [
        (0x10, *movl_mlx(20, 0x60)),
        (0x20, 0x08, nop_m(), mov_m_psr_gr(19), nop_i()),
        (0x30, 0x08, mov_m_gr_cr(19, 16), mov_m_gr_cr(20, 19),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), rfi_b()),
        (0x60, 0x10, adds(30, 0x11, 0), adds(31, 0x22, 0),
         br_cond(0x60, 0x70)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r19": 0,
        "r30": 0x11,
        "r31": 0x22,
    }, entry=0x10)

test_rfi_ignores_iip_low_bits = require_registers(
    "rfi_ignores_iip_low_bits", [
        (0x10, *movl_mlx(19, 1 << 41)),
        (0x20, *movl_mlx(20, 0x6f)),
        (0x30, 0x00, mov_m_gr_cr(19, 16), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x60, 0x10, adds(30, 0x11, 0), adds(31, 0x22, 0),
         br_cond(0x60, 0x70)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r30": 0,
        "r31": 0x22,
    }, entry=0x10)

# ── Exception tests ──

test_exception_break = require_exception("exception_break", [
    (0x10, 0x11, nop_m(), break_m(0x42), nop_m()),
], IA64_EXCP_BREAK, fault_ip=0x10, fault_imm=0x42)

test_exception_syscall_break = require_exception("exception_syscall_break", [
    (0x10, 0x11, nop_m(), pal_break(), nop_m()),
], IA64_EXCP_BREAK, fault_ip=0x10, fault_imm=0x100000)

test_exception_break_f = require_exception("exception_break_f", [
    (0x10, 0x0d, nop_m(), break_f(0x42), nop_i()),
], IA64_EXCP_BREAK, fault_ip=0x10, fault_imm=0x42)

# break.x places only the low 21 bits of imm62 in IIM (SDM Vol 3 break).
test_exception_break_x = require_registers("exception_break_x", [
    (0x100000, *movl_mlx(2, 1 << 13)),
    (0x100010, 0x10, mov_gr_psr_full(2), nop_i(),
     br_cond(0x100010, 0x10)),
    (0x10, *break_x_mlx(0x34b630b4b820032b)),
    (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(8, 24), nop_i(), nop_i()),
    (IA64_BREAK_VECTOR + 0x10, 0x00, nop_m(), nop_i(), nop_i()),
    (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
     br_cond(IA64_BREAK_VECTOR + 0x20, IA64_BREAK_VECTOR + 0x20)),
], {
    "ip": IA64_BREAK_VECTOR + 0x20,
    "exception": IA64_EXCP_NONE,
    "fault_ip": 0x10,
    "fault_imm": 0x32b,
    "r8": 0x32b,
}, entry=0x100000)

# break.b ignores imm21 and places 0 in IIM (SDM Vol 3 break).
test_exception_break_b_iim_zero = require_registers(
    "exception_break_b_iim_zero", [
        (0x100000, *movl_mlx(2, 1 << 13)),
        (0x100010, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x100010, 0x10)),
        (0x10, 0x11, nop_m(), nop_i(), break_b(0x1abcde)),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(8, 24), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, nop_m(), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x20, IA64_BREAK_VECTOR + 0x20)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "fault_ip": 0x10,
        "fault_imm": 0,
        "r8": 0,
    }, entry=0x100000)

test_exception_records_slot_ri = require_registers(
    "exception_records_slot_ri", [
        (0x10, *movl_mlx(19, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x20, 0x30)),
        (0x30, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x40, 0x11, nop_m(), break_m(0x42), nop_m()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(16, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_m_cr_gr(17, 17), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_psr_gr(18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x30, IA64_BREAK_VECTOR + 0x30)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r16": (1 << 13) | (1 << 41),
        "r17": (1 << 41),
        "r18": 0,
    }, entry=0x10)

test_break_preserves_ifa_and_records_iim_isr = require_registers(
    "break_preserves_ifa_and_records_iim_isr", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, *movl_mlx(20, 0x1111222233334444)),
        (0x30, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x40, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x40, 0x50)),
        (0x50, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x60, 0x11, nop_m(), break_m(0x42), nop_m()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(8, 20), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_m_cr_gr(9, 24), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_cr_gr(10, 17), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x30, IA64_BREAK_VECTOR + 0x30)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111222233334444,
        "r9": 0x42,
        "r10": (1 << 41),
    }, entry=0x10)

test_iipa_reports_previous_successful_bundle_for_slot0_fault = require_registers(
    "iipa_reports_previous_successful_bundle_for_slot0_fault", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, 0x00, nop_m(), nop_i(), nop_i()),
        (0x50, 0x00, break_m(0x42), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(8, 22), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x10, IA64_BREAK_VECTOR + 0x10)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r8": 0x40,
    }, entry=0x10)

test_iipa_reports_current_bundle_after_prior_slot_success = require_registers(
    "iipa_reports_current_bundle_after_prior_slot_success", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, 0x11, nop_m(), break_m(0x42), nop_m()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(8, 22), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x10, IA64_BREAK_VECTOR + 0x10)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r8": 0x40,
    }, entry=0x10)

test_mov_to_iipa_establishes_last_ip_for_rfi_to_fault = require_registers(
    "mov_to_iipa_establishes_last_ip_for_rfi_to_fault", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, 0x00, nop_m(), nop_i(), nop_i()),
        (0x50, 0x00, break_m(0x42), nop_i(), nop_i()),
        (0x90, 0x00, break_m(0x43), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(9, 24), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x00,
         cmp4_eq_unc_imm(6, 7, 0x42, 9), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x20, IA64_BREAK_VECTOR + 0x50, qp=6)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_cr_gr(8, 22), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x40, IA64_BREAK_VECTOR + 0x40)),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(19, 1 << 13)),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(20, 0x90)),
        (IA64_BREAK_VECTOR + 0x70, *movl_mlx(21, 0x1230)),
        (IA64_BREAK_VECTOR + 0x80, 0x00, mov_m_gr_cr(21, 22), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x90, 0x00, mov_m_gr_cr(19, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0xa0, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0xb0, 0x10, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x40,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1230,
    }, entry=0x10)

test_iipa_preserved_for_rfi_to_fault = require_registers(
    "iipa_preserved_for_rfi_to_fault", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, 0x00, nop_m(), nop_i(), nop_i()),
        (0x50, 0x00, break_m(0x42), nop_i(), nop_i()),
        (0x90, 0x00, break_m(0x43), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(9, 24), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x00,
         cmp4_eq_unc_imm(6, 7, 0x42, 9), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x20, IA64_BREAK_VECTOR + 0x50, qp=6)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_cr_gr(8, 22), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x40, IA64_BREAK_VECTOR + 0x40)),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(19, 1 << 13)),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(20, 0x90)),
        (IA64_BREAK_VECTOR + 0x70, 0x00, mov_m_gr_cr(19, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x80, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x90, 0x10, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x40,
        "exception": IA64_EXCP_NONE,
        "r8": 0x40,
    }, entry=0x10)

test_exception_clears_ifs_keeps_cfm = require_registers(
    "exception_clears_ifs_keeps_cfm", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, 0x00, alloc(38, 7, 4, 0, 0), nop_i(),
         nop_i()),
        (0x50, 0x11, nop_m(), break_m(0x42), nop_m()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(8, 23), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x10, IA64_BREAK_VECTOR + 0x10)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "cfm_sof": 7,
        "cfm_sol": 4,
    }, entry=0x10)

test_cover_saves_interrupted_cfm_to_ifs = require_registers(
    "cover_saves_interrupted_cfm_to_ifs", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, 0x00, alloc(38, 7, 4, 0, 0), nop_i(),
         nop_i()),
        (0x50, 0x11, nop_m(), break_m(0x42), nop_m()),
        (IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(8, 23), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_cr_gr(9, 23), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x30, IA64_BREAK_VECTOR + 0x30)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": (1 << 63) | 0x207,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x10)

test_rfi_restores_interrupted_bsp_after_cover = require_registers(
    "rfi_restores_interrupted_bsp_after_cover", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(38, 7, 4, 0, 0), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0x80, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_ar_gr(9, 17), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (IA64_BREAK_VECTOR, 0x10, nop_m(), nop_i(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, 0x90)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x100000,
        "r9": 0x100000,
        "cfm_sof": 7,
        "cfm_sol": 4,
    }, entry=0x10)

test_nested_exception_keeps_handler_return_state = require_registers(
    "nested_exception_keeps_handler_return_state", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, *movl_mlx(3, IA64_BREAK_VECTOR + 0x50)),
        (0x30, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x30, 0x40)),
        (0x40, 0x11, nop_m(), break_m(0x42), nop_m()),
        (IA64_BREAK_VECTOR, 0x08, nop_m(), cmp4_eq_imm(1, 2, 0, 6),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x10, IA64_BREAK_VECTOR + 0x30, qp=1)),
        (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x20, IA64_BREAK_VECTOR + 0x70, qp=2)),
        (IA64_BREAK_VECTOR + 0x30, 0x10, mov_gr_psr_full(2), adds(6, 1, 0),
         br_cond(IA64_BREAK_VECTOR + 0x30, IA64_BREAK_VECTOR + 0x40)),
        (IA64_BREAK_VECTOR + 0x40, 0x11, nop_m(), break_m(0x43), nop_m()),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_cr_gr(4, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, mov_m_cr_gr(5, 19), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x60, IA64_BREAK_VECTOR + 0xa0)),
        (IA64_BREAK_VECTOR + 0xa0, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0xa0, IA64_BREAK_VECTOR + 0xa0)),
        (IA64_BREAK_VECTOR + 0x70, 0x00, mov_m_gr_cr(0, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x80, 0x00, mov_m_gr_cr(3, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x90, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": IA64_BREAK_VECTOR + 0xa0,
        "exception": IA64_EXCP_NONE,
        "r4": 0,
        "r5": IA64_BREAK_VECTOR + 0x50,
        "r6": 1,
    }, entry=0x10)

test_nested_exception_keeps_handler_interruption_state = require_registers(
    "nested_exception_keeps_handler_interruption_state", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, *movl_mlx(3, IA64_BREAK_VECTOR + 0x180)),
        (0x30, *movl_mlx(20, 1 << 41)),
        (0x40, 0x00, mov_m_gr_cr(20, 17), nop_i(), nop_i()),
        (0x50, *movl_mlx(20, 0x12345600 | (16 << 2))),
        (0x60, 0x00, mov_m_gr_cr(20, 21), nop_i(), nop_i()),
        (0x70, *movl_mlx(20, 0x9999aaaabbbbcccc)),
        (0x80, 0x00, mov_m_gr_cr(20, 25), nop_i(), nop_i()),
        (0x90, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x90, 0xa0)),
        (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xb0, 0x11, nop_m(), break_m(0x42), nop_m()),
        (IA64_BREAK_VECTOR, 0x08, nop_m(), cmp4_eq_imm(1, 2, 0, 31),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x10, IA64_BREAK_VECTOR + 0x30, qp=1)),
        (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x20, IA64_BREAK_VECTOR + 0x100, qp=2)),
        (IA64_BREAK_VECTOR + 0x30, 0x10, mov_gr_psr_full(2), adds(31, 1, 0),
         br_cond(IA64_BREAK_VECTOR + 0x30, IA64_BREAK_VECTOR + 0x40)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x50, 0x11, nop_m(), break_m(0x43), nop_m()),
        (IA64_BREAK_VECTOR + 0x100, *movl_mlx(20, 1 << 42)),
        (IA64_BREAK_VECTOR + 0x110, 0x00, mov_m_gr_cr(20, 17), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x120,
         *movl_mlx(20, 0x87654300 | (20 << 2))),
        (IA64_BREAK_VECTOR + 0x130, 0x00, mov_m_gr_cr(20, 21), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x140, *movl_mlx(20, 0xdeadbeef10002500)),
        (IA64_BREAK_VECTOR + 0x150, 0x00, mov_m_gr_cr(20, 25), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x160, 0x00, mov_m_gr_cr(0, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x170, 0x10, mov_m_gr_cr(3, 19), nop_i(),
         rfi_b()),
        (IA64_BREAK_VECTOR + 0x180, 0x00, mov_m_cr_gr(4, 17), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x190, 0x00, mov_m_cr_gr(5, 21), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x1a0, 0x00, mov_m_cr_gr(6, 25), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x1b0, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x1b0, IA64_BREAK_VECTOR + 0x1b0)),
    ], {
        "ip": IA64_BREAK_VECTOR + 0x1b0,
        "exception": IA64_EXCP_NONE,
        "r4": (1 << 42),
        "r5": 0x87654300 | (20 << 2),
        "r6": 0xdeadbeef10002500,
    }, entry=0x10)

test_exception_illegal = require_exception("exception_illegal", [
    (0x10, 0x11, nop_m(),
     illegal_m(), nop_m()),
], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_exception_illegal_enters_general_vector = require_registers(
        "exception_illegal_enters_general_vector", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x30)),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x11, nop_m(), illegal_m(), nop_m()),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(8, 17), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x10,
                 IA64_GENERAL_VECTOR + 0x10)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r8": (1 << 41),
    }, entry=0x10)

test_exception_reserved_template = require_exception(
    "exception_reserved_template",
    [(0x10, 0x1f, nop_m(), nop_m(), nop_m())],
    IA64_EXCP_RESERVED_TEMPLATE, fault_ip=0x10,
)

test_exception_unaligned = require_exception(
    "exception_unaligned",
    [
        (0x10, 0x00, nop_m(), adds(3, 0xff9, 0), nop_i()),
        (0x20, 0x00, ld8(4, 3), nop_i(), nop_i()),
    ],
    IA64_EXCP_UNALIGNED, fault_ip=0x20,
)

test_exception_unaligned_sets_ifa_isr = require_registers(
    "exception_unaligned_sets_ifa_isr",
    [
        (0x10, 0x00, nop_m(), adds(3, 0xff9, 0), nop_i()),
        (0x20, 0x00, ssm(1 << 13), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x00, ld8(4, 3), nop_i(), nop_i()),
        (0x5a00, 0x00, mov_m_cr_gr(14, 20), nop_i(), nop_i()),
        (0x5a10, 0x00, mov_m_cr_gr(15, 17), nop_i(), nop_i()),
        (0x5a20, 0x10, nop_m(), nop_i(), br_cond(0x5a20, 0x5a20)),
    ],
    {"ip": 0x5a20, "r14": 0xff9, "r15": IA64_ISR_R},
)

# SDM Vol. 2 Table 8-1 specifies no CR.IFA write when PSR.ic is clear.
test_exception_unaligned_ic0_preserves_ifa = require_registers(
    "exception_unaligned_ic0_preserves_ifa",
    [
        (0x10, *movl_mlx(19, 0x1122334455667788)),
        (0x20, 0x00, mov_m_gr_cr(19, 20), adds(3, 0xff9, 0), nop_i()),
        (0x30, 0x00, ld8(4, 3), nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR, 0x00, mov_m_cr_gr(14, 20),
         nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x10, 0x00, mov_m_cr_gr(15, 17),
         nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_UNALIGNED_VECTOR + 0x20,
                 IA64_UNALIGNED_VECTOR + 0x20)),
    ],
    {
        "ip": IA64_UNALIGNED_VECTOR + 0x20,
        "r14": 0x1122334455667788,
        "r15": IA64_ISR_R | IA64_ISR_NI,
    },
)

test_exception_unaligned_slot1_uses_psr_ri = require_registers(
    "exception_unaligned_slot1_uses_psr_ri",
    [
        (0x10, 0x00, nop_m(), adds(3, 0xff9, 0), nop_i()),
        (0x20, 0x00, ssm(1 << 13), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x08, nop_m(), ld8(4, 3), nop_i()),
        (IA64_UNALIGNED_VECTOR, 0x00, mov_m_cr_gr(14, 20),
         nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x10, 0x00, mov_m_cr_gr(15, 17),
         nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x20, 0x00, mov_m_cr_gr(16, 19),
         nop_i(), nop_i()),
        (IA64_UNALIGNED_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_UNALIGNED_VECTOR + 0x30,
                 IA64_UNALIGNED_VECTOR + 0x30)),
    ],
    {
        "ip": IA64_UNALIGNED_VECTOR + 0x30,
        "r14": 0xff9,
        "r15": IA64_ISR_R | (1 << IA64_ISR_EI_SHIFT),
        "r16": 0x40,
    },
)

# A misaligned access with PSR.ac clear that stays within a 4 KiB page must
# NOT fault (SDM Vol.2 5.5.4): r3 = 0x301 (misaligned for ld8, 0x301+8 = 0x309
# does not cross the page), so the ld8 completes and reads the 8 bytes at
# 0x301.  Reset PSR is 0 (physical mode, PSR.ac clear), so this exercises the
# translation-time PSR.ac-clear alignment path directly.
test_unaligned_ac_clear_no_page_cross_loads = require_registers(
    "unaligned_ac_clear_no_page_cross_loads",
    [
        (0x10, 0x00, addl(3, 0x301, 0), nop_i(), nop_i()),
        (0x20, 0x00, ld8(9, 3), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
        raw_bundle(0x300, 0x0807060504030201, 0x1817161514131211),
    ],
    {"ip": 0x30, "r9": 0x1108070605040302},
)

# The same misaligned, non-page-crossing access DOES fault when PSR.ac is set.
test_unaligned_ac_set_no_page_cross_faults = require_exception(
    "unaligned_ac_set_no_page_cross_faults",
    [
        (0x10, 0x00, ssm(IA64_PSR_AC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, 0x00, addl(3, 0x301, 0), nop_i(), nop_i()),
        (0x40, 0x00, ld8(4, 3), nop_i(), nop_i()),
        raw_bundle(0x300, 0x00, 0x00),
    ],
    IA64_EXCP_UNALIGNED, fault_ip=0x40,
)

# PSR.ri is stored only before code that can observe it.  Each case takes a
# data TLB fault, which reports the slot from PSR.ri, after slots that do not
# observe it, and reads the slot back from IPSR.ri and ISR.ei (SDM Vol.2
# 3.3.5).
_RI_DTLB_SETUP = [
    *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
    (0x70, *movl_mlx(3, HIGH_TR_BASE)),
    (0x80, *movl_mlx(5, HIGH_TR_BASE + 0x100000)),
    (0x90, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DT)),
    (0xa0, 0x01, mov_gr_psr_full(2), nop_i(), nop_i()),
    # srlz resumes at slot 1; the branch starts the tested TB at slot 0.
    (0xb0, 0x11, srlz_d(), nop_i(), br_cond(0xb0, 0xc0)),
]
_RI_DTLB_HANDLER = [
    (IA64_ALT_DTLB_VECTOR, 0x09, mov_m_cr_gr(31, 16),
     mov_m_cr_gr(30, 17), nop_i()),
    (IA64_ALT_DTLB_VECTOR + 0x10, 0x09, mov_m_cr_gr(29, 19),
     nop_m(), extr_u(31, 31, 41, 2)),
    (IA64_ALT_DTLB_VECTOR + 0x20, 0x01, nop_m(),
     extr_u(30, 30, 41, 2), nop_i()),
    (IA64_ALT_DTLB_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
     br_cond(IA64_ALT_DTLB_VECTOR + 0x30,
             IA64_ALT_DTLB_VECTOR + 0x30)),
]

test_ri_fault_in_slot1_after_unobserving_slot = require_registers(
    "ri_fault_in_slot1_after_unobserving_slot", [
        *_RI_DTLB_SETUP,
        (0xc0, 0x00, ld8(9, 3), adds(10, 1, 0), adds(11, 2, 0)),
        (0xd0, 0x08, adds(12, 3, 0), ld8(14, 5), nop_i()),
        *_RI_DTLB_HANDLER,
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r12": 3,
        "r29": 0xd0,
        "r30": 1,
        "r31": 1,
    }, entry=0x10)

# Slot 1 of the first bundle leaves PSR.ri at 1; the faulting slot 1 of the
# next bundle may reuse it, but only because it is the same slot.
test_ri_fault_in_slot1_reuses_stored_slot = require_registers(
    "ri_fault_in_slot1_reuses_stored_slot", [
        *_RI_DTLB_SETUP,
        (0xc0, 0x08, ld8(9, 3), ld8(10, 3), adds(11, 2, 0)),
        (0xd0, 0x08, adds(12, 3, 0), ld8(14, 5), nop_i()),
        *_RI_DTLB_HANDLER,
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r12": 3,
        "r29": 0xd0,
        "r30": 1,
        "r31": 1,
    }, entry=0x10)

# The counted self-loop's back edge stores RI 0 on the path that loops; the
# path that leaves the loop still holds the br.cloop slot, so a fault in slot
# 0 of the next bundle must store its own slot.
test_ri_fault_after_counted_self_loop_exit = require_registers(
    "ri_fault_after_counted_self_loop_exit", [
        *_RI_DTLB_SETUP,
        (0xc0, 0x01, nop_m(), mov_i_imm_ar(65, 3), nop_i()),
        (0xd0, 0x11, nop_m(), adds(8, 1, 8), br_cloop(0xd0, 0xd0)),
        (0xe0, 0x00, ld8(14, 5), nop_i(), nop_i()),
        *_RI_DTLB_HANDLER,
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r8": 4,
        "r29": 0xe0,
        "r30": 0,
        "r31": 0,
    }, entry=0x10)

test_counted_self_loop_fault_has_slot1_ri = require_registers(
    "counted_self_loop_fault_has_slot1_ri", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, *movl_mlx(3, HIGH_TR_BASE + 0xfff8)),
        (0x80, 0x00, adds(8, 1, 0), nop_i(), nop_i()),
        (0x90, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0xa0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0xb0, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0xc0, 0x19, nop_m(), st8_postinc(3, 0, 8),
         br_cloop(0xc0, 0xc0)),
        (IA64_ALT_DTLB_VECTOR, 0x02, mov_m_cr_gr(31, 16),
         extr_u(31, 31, 41, 2), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 1,
    }, entry=0x10)

test_ia32_instruction_intercept_records_prefix_and_opcode = \
    require_registers(
        "ia32_instruction_intercept_records_prefix_and_opcode", [
            *ia32_environment_bundles(0x700, 0x10),
            (0x10, *movl_mlx(2, IA64_PSR_IC)),
            (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
            (0x40, *movl_mlx(8, 0x100)),
            (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0x60, 0x10, nop_m(), nop_i(),
             br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex("66 0f 06")),
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 17), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 24), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
             mov_m_cr_gr(11, 22), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                     IA64_IA32_INTERCEPT_VECTOR + 0x40)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
            "r8": 0x100,
            "r9": 0x1002,
            "r10": 0x060f,
            "r11": 0x100,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

# INT1 is an instruction intercept too: IIP is the opcode's address (SDM Vol. 2,
# 9.2).
test_ia32_int1_intercept_records_opcode = require_registers(
    "ia32_int1_intercept_records_opcode", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("90 f1 b8 44 33 22 11")),
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x30,
                 IA64_IA32_INTERCEPT_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x30,
        "r8": 0x101,
        "r9": 0,
        "r10": 0xf1,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# An intercept raised from a helper reports the intercepted instruction, not an
# earlier one of the same translation block, and keeps the work before it.
test_ia32_rdmsr_intercept_after_other_instructions = require_registers(
    "ia32_rdmsr_intercept_after_other_instructions", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("40 40 0f 32")),
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x10,
                 IA64_IA32_INTERCEPT_VECTOR + 0x10)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x10,
        "r8": 0x102,
        "r20": 0x102,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# The same for a data TLB fault on the port access of an IN instruction.
test_ia32_in_port_tlb_fault_after_other_instructions = require_registers(
    "ia32_in_port_tlb_fault_after_other_instructions", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DT)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, *movl_mlx(3, 0x10000000)),
        (0x70, 0x00, mov_m_gr_ar(3, 0), adds(10, 0x70, 0), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("40 40 ec")),
        (IA64_ALT_DTLB_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x10,
                 IA64_ALT_DTLB_VECTOR + 0x10)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x10,
        "r8": 0x102,
        "r20": 0x102,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_illegal_x87_opcode_intercepts_with_cr0_em = require_registers(
    "ia32_illegal_x87_opcode_intercepts_with_cr0_em", [
        *ia32_environment_bundles(0x700, 0x10),
        # CFLG.em must not hide an illegal x87 opcode behind DNA.
        (0x10, *movl_mlx(3, 1 << 2)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(2, IA64_PSR_IC)),
        (0x40, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, *movl_mlx(8, 0x100)),
        (0x70, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("d9 d1")),  # illegal D9 /2, rm=1
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                 IA64_IA32_INTERCEPT_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
        "r8": 0x100,
        "r9": 0,
        "r10": 0xd1d9,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_fisttp_intercepts_before_cr0_em = require_registers(
    "ia32_fisttp_intercepts_before_cr0_em", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
        # FISTTP post-dates Madison; CFLG.em must not turn it into DNA.
        (0x10, *movl_mlx(3, 1 << 2)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(2, IA64_PSR_IC)),
        (0x40, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, *movl_mlx(8, 0x100)),
        (0x70, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "db 0d 00 02 00 00")),  # fisttp dword ptr [0x200]
        raw_bundle(0x200, 0, 0),
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                 IA64_IA32_INTERCEPT_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
        "r8": 0x100,
        "r9": (1 << 2) | (1 << 1),
        "r10": 0x02000ddb,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_amd_prefetch_opcode_intercepts = require_registers(
    "ia32_amd_prefetch_opcode_intercepts", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "0f 0d 06 00 02 "    # AMD 3DNow! prefetch [0x200]
            "0f b8 00 03")),     # jmpe 0x300 (must not execute)
        raw_bundle(0x200, 0, 0),
        (0x300, 0x10, nop_m(), nop_i(), br_cond(0x300, 0x300)),
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                 IA64_IA32_INTERCEPT_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
        "r8": 0x100,
        "r9": 0,
        "r10": 0x0d0f,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_int_n_raises_ia32_interrupt = require_registers(
    "ia32_int_n_raises_ia32_interrupt", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "cd 80 "             # int 0x80 (the Linux IA-32 system call)
            "0f b8 00 03")),     # jmpe 0x300 (must not execute)
        (0x300, 0x10, nop_m(), nop_i(), br_cond(0x300, 0x300)),
        (IA64_IA32_EXCEPTION_VECTOR, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR, IA64_IA32_EXCEPTION_VECTOR)),
        (IA64_IA32_INTERRUPT_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERRUPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERRUPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_INTERRUPT_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERRUPT_VECTOR + 0x30,
                 IA64_IA32_INTERRUPT_VECTOR + 0x30)),
    ], {
        # SDM Vol. 2 sec. 9.2: INT n is a trap on the IA-32 Interrupt
        # vector with ISR.vector = n; IIP is the next instruction.
        "ip": IA64_IA32_INTERRUPT_VECTOR + 0x30,
        "r8": 0x102,
        "r9": 0x80 << 16,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_ldmxcsr_rejects_reserved_madison_bit = require_registers(
    "ia32_ldmxcsr_rejects_reserved_madison_bit", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
        (0x10, *movl_mlx(3, 0x1f80 << 32)),
        (0x20, 0x00, mov_m_gr_ar(3, 21), nop_i(), nop_i()),
        # Protected mode and CFLG.fxsr (IA-32 CR4.OSFXSR).
        (0x30, *movl_mlx(3, 1 | ((1 << 9) << 32))),
        (0x40, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x50, *movl_mlx(2, IA64_PSR_IC)),
        (0x60, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, *movl_mlx(8, 0x100)),
        (0x90, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "0f ae 15 00 03 00 00")),  # ldmxcsr [0x300]
        raw_bundle(0x300, 0x1fc0, 0),   # DAZ (bit 6) is reserved on Madison.
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_ar_gr(23, 21), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                 IA64_IA32_EXCEPTION_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
        "r20": 0x100,
        "r21": 13 << 16,
        "r22": 0x100,
        "r23": 0x1f80 << 32,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_fxrstor_reserved_mxcsr_is_precise = require_registers(
    "ia32_fxrstor_reserved_mxcsr_is_precise", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
        (0x10, *movl_mlx(3, (0x1f80 << 32) | 0x037f)),
        (0x20, 0x00, mov_m_gr_ar(3, 21), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, 0x55550000 | (3 << 11))),
        (0x40, 0x00, mov_m_gr_ar(3, 28), nop_i(), nop_i()),
        (0x50, *movl_mlx(
            3, (0x123 << 48) | (0x4567 << 32) | 0x89abcdef)),
        (0x60, 0x00, mov_m_gr_ar(3, 29), nop_i(), nop_i()),
        (0x70, *movl_mlx(3, (0x2468 << 32) | 0x76543210)),
        (0x80, 0x00, mov_m_gr_ar(3, 30), nop_i(), nop_i()),
        (0x90, *movl_mlx(3, 1 | ((1 << 9) << 32))),
        (0xa0, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0xb0, *movl_mlx(2, IA64_PSR_IC)),
        (0xc0, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xd0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xe0, *movl_mlx(8, 0x200)),
        (0xf0, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x200, bytes.fromhex(
            "0f ae 0d 00 03 00 00")),  # fxrstor [0x300]
        # A different FCW precedes an invalid MXCSR.  Neither may commit.
        raw_bundle(0x300, 0x0123, 0),
        raw_bundle(0x310, 0, 0x1fc0),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_ar_gr(23, 21), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         mov_m_ar_gr(24, 28), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x00,
         mov_m_ar_gr(25, 29), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x60, 0x00,
         mov_m_ar_gr(26, 30), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x70, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x70,
                 IA64_IA32_EXCEPTION_VECTOR + 0x70)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x70,
        "r20": 0x200,
        "r21": 13 << 16,
        "r22": 0x200,
        "r23": (0x1f80 << 32) | 0x037f,
        "r24": 0x55550000 | (3 << 11),
        "r25": (0x123 << 48) | (0x4567 << 32) | 0x89abcdef,
        "r26": (0x2468 << 32) | 0x76543210,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_ibr_instruction_breakpoint_fault = require_registers(
    "ia32_ibr_instruction_breakpoint_fault", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x100)),
        (0x30, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x50, *movl_mlx(5, 0x81000000ffffffff)),
        (0x60, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x80, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
        (0x90, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xb0, *movl_mlx(6, 0x100)),
        (0xc0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, b"\x90"),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x100,
        "r9": 0x100,
        "r10": (1 << 32) | (1 << 16),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_psr_ss_traps_after_one_instruction_and_resumes = \
    require_registers(
        "ia32_psr_ss_traps_after_one_instruction_and_resumes", [
            *ia32_environment_bundles(
                0x700, 0x10,
                csd=IA32_TEST_CSD | (1 << 62),
                ssd=IA32_TEST_DSD | (1 << 62)),
            (0x10, *movl_mlx(12, 0x400)),
            (0x20, *movl_mlx(
                2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_SS)),
            (0x30, *movl_mlx(3, 0x100)),
            *rfi_to_gr(0x40, 2, 3),
            # PUSH and LEA use paths that are not covered by the IA-64
            # completion hook.  PSR.ss must still stop after PUSH.
            ia32_bundle(0x100, bytes.fromhex(
                "55 "           # push ebp
                "8d 6c 24 90 "  # lea ebp,[esp-0x70]
                "0f 0b")),      # UD2 intercept
            (IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(20, 16), adds(4, 1, 4), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(5, 19), dep(20, 0, 20, 40, 1), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(6, 22), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
             mov_m_gr_cr(20, 16), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(), rfi_b()),
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_cr_gr(7, 19), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x10,
                     IA64_IA32_INTERCEPT_VECTOR + 0x10)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x10,
            "r4": 1,
            "r5": 0x101,
            "r6": 0x101,
            "r7": 0x105,
            "r12": 0x3fc,
            "r13": 0x38c,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_eflag_tf_traps_after_one_instruction_and_resumes = \
    require_registers(
        "ia32_eflag_tf_traps_after_one_instruction_and_resumes", [
            *ia32_environment_bundles(
                0x700, 0x10,
                csd=IA32_TEST_CSD | (1 << 62),
                ssd=IA32_TEST_DSD | (1 << 62)),
            (0x10, *movl_mlx(12, 0x400)),
            (0x20, *movl_mlx(3, (1 << 8) | 2)),
            (0x30, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
            (0x40, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS)),
            (0x50, *movl_mlx(3, 0x100)),
            *rfi_to_gr(0x60, 2, 3),
            ia32_bundle(0x100, bytes.fromhex(
                "55 "
                "8d 6c 24 90 "
                "0f 0b")),
            (IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(5, 19), adds(4, 1, 4), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(6, 22), adds(20, 2, 0), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_gr_ar(20, 24), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
             nop_m(), nop_i(), rfi_b()),
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_cr_gr(7, 19), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x10,
                     IA64_IA32_INTERCEPT_VECTOR + 0x10)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x10,
            "r4": 1,
            "r5": 0x101,
            "r6": 0x101,
            "r7": 0x105,
            "r12": 0x3fc,
            "r13": 0x38c,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_flag_writeback_does_not_enable_single_step = \
    require_registers(
        "ia32_flag_writeback_does_not_enable_single_step", [
            *ia32_environment_bundles(
                0x700, 0x10,
                csd=IA32_TEST_CSD | (1 << 62),
                ssd=IA32_TEST_DSD | (1 << 62)),
            (0x10, *movl_mlx(12, 0x400)),
            (0x20, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS)),
            (0x30, *movl_mlx(3, 0x100)),
            *rfi_to_gr(0x40, 2, 3),
            # This loader-style prologue used to copy a SUB operand into
            # EFLAGS and synthesize EFLAG.tf.
            ia32_bundle(0x100, bytes.fromhex(
                "55 "                 # push ebp
                "8d 6c 24 90 "        # lea ebp,[esp-0x70]
                "81 ec 64 01 00 00 "  # sub esp,0x164
                "0f 0b")),            # UD2 intercept
            (IA64_IA32_EXCEPTION_VECTOR, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_EXCEPTION_VECTOR,
                     IA64_IA32_EXCEPTION_VECTOR)),
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_ar_gr(4, 24), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(7, 19), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x20,
                     IA64_IA32_INTERCEPT_VECTOR + 0x20)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x20,
            "r4": 2,
            "r7": 0x10b,
            "r12": 0x298,
            "r13": 0x38c,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_pop_edx_does_not_intercept_as_pop_ss = require_registers(
    "ia32_pop_edx_does_not_intercept_as_pop_ss", [
        *ia32_environment_bundles(
            0x700, 0x10,
            csd=IA32_TEST_CSD | (1 << 62),
            ssd=IA32_TEST_DSD | (1 << 62)),
        (0x10, *movl_mlx(12, 0x400)),
        (0x20, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS)),
        (0x30, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x40, 2, 3),
        # R_EDX and R_SS both have the numeric value 2.  Opcode operand types
        # must distinguish this ordinary POP from the POP SS system-flag trap.
        ia32_bundle(0x100, bytes.fromhex(
            "6a 5c "  # push 0x5c
            "5a "     # pop edx
            "0f 0b")),  # UD2 instruction intercept
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(20, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(23, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                 IA64_IA32_INTERCEPT_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
        "r10": 0x5c,
        "r12": 0x400,
        "r20": 0x6,
        "r21": 0x103,
        "r22": 0x103,
        "r23": 0x0b0f,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_pop_ss_system_flag_intercept_is_post_instruction = \
    require_registers(
        "ia32_pop_ss_system_flag_intercept_is_post_instruction", [
            *ia32_environment_bundles(
                0x700, 0x10,
                csd=IA32_TEST_CSD | (1 << 62),
                ssd=IA32_TEST_DSD | (1 << 62)),
            (0x10, *movl_mlx(12, 0x400)),
            (0x20, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS)),
            (0x30, *movl_mlx(3, 0x100)),
            *rfi_to_gr(0x40, 2, 3),
            ia32_bundle(0x100, bytes.fromhex(
                "16 "     # push ss
                "17 "     # pop ss
                "0f 0b")),  # must not execute
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_cr_gr(20, 17), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(21, 19), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(22, 22), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
             mov_m_cr_gr(23, 24), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                     IA64_IA32_INTERCEPT_VECTOR + 0x40)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
            "r12": 0x400,
            "r20": 0x2c000,
            "r21": 0x102,
            "r22": 0x101,
            "r23": 0x2,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_ibr_precedes_start_page_instruction_tlb_fault = require_registers(
    "ia32_ibr_precedes_start_page_instruction_tlb_fault", [
        *ia32_environment_bundles(
            0x900, 0x10,
            csd=IA32_TEST_CSD | (0xf << 48) | (1 << 62) | (1 << 63)),
        # Map a 64 KiB IVT window, leaving the IA-32 target unmapped.
        (0x10, *movl_mlx(18, 0x20000 | DTR_PTE_WB)),
        (0x20, *movl_mlx(19, 0x20000)),
        (0x30, 0x00, mov_m_gr_cr(19, 20),
         adds(21, 16 << 2, 0), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(21, 21),
         adds(10, 5, 0), nop_i()),
        (0x50, 0x00, itr_i(10, 18), nop_i(), nop_i()),
        (0x60, *movl_mlx(4, 0)),
        (0x70, *movl_mlx(5, 0x300123)),
        (0x80, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x90, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0xa0, *movl_mlx(5, 0x81000000ffffffff)),
        (0xb0, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0xc0, 0x00, srlz_i(), nop_i(), nop_i()),
        (0xd0, *movl_mlx(4, 0x20000)),
        (0xe0, 0x00, mov_m_gr_cr(4, 2), nop_i(), nop_i()),
        (0xf0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_IS | IA64_PSR_DB)),
        (0x100, *movl_mlx(3, 0x300123)),
        *rfi_to_gr(0x110, 2, 3),
        (0x20000 + IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": 0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x300123,
        "r9": 0x300123,
        "r10": (1 << 32) | (1 << 16),
        "exception": IA64_EXCP_NONE,
    }, entry=0x900, cpu="madison")

test_ia32_dbr_overlap_raises_post_instruction_trap = require_registers(
    "ia32_dbr_overlap_raises_post_instruction_trap", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x202)),
        (0x30, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x50, *movl_mlx(5, 0x81000000ffffffff)),
        (0x60, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
        (0x80, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(6, 0x100)),
        (0xb0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 a1 00 02")),  # mov eax,dword ptr [0x200]
        ia32_bundle(0x200, bytes.fromhex(
            "78 56 34 12 00 00 00 00 00 00 00 00 00 00 00 00")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x104,
        "r9": 0x104,
        "r10": (1 << 16) | (1 << 4),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_locked_rmw_triggers_read_data_breakpoint = require_registers(
    "ia32_locked_rmw_triggers_read_data_breakpoint", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x208)),
        (0x30, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        # Read-only DBR0, enabled at PL0 with an exact 32-bit mask.
        (0x50, *movl_mlx(5, 0x81000000ffffffff)),
        (0x60, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, *movl_mlx(8, 0x11223344)),  # eax
        (0x80, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
        (0x90, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xb0, *movl_mlx(6, 0x100)),
        (0xc0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 87 06 08 02 "  # xchg eax,dword ptr [0x208]
            "0f b8 00 03")),   # jmpe 0x300 if no debug trap
        ia32_bundle(0x200, bytes.fromhex(
            "00 00 00 00 00 00 00 00 78 56 34 12 00 00 00 00")),
        (0x300, 0x10, nop_m(), nop_i(), br_cond(0x300, 0x300)),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         nop_m(), addl(3, 0x208, 0), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         ld8(23, 3), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x50,
                 IA64_IA32_EXCEPTION_VECTOR + 0x50)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x50,
        "r8": 0x12345678,
        "r20": 0x105,
        "r21": (1 << 16) | (1 << 4),
        "r22": 0x105,
        "r23": 0x11223344,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_data_tlb_fault_precedes_alignment_check = require_registers(
    "ia32_data_tlb_fault_precedes_alignment_check", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_AC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "a1 01 20")),  # mov ax,word ptr [0x2001]
        (IA64_ALT_DTLB_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 20), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(23, 22), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_ALT_DTLB_VECTOR + 0x40,
                 IA64_ALT_DTLB_VECTOR + 0x40)),
    ], {
        "ip": IA64_ALT_DTLB_VECTOR + 0x40,
        "r20": 0x100,
        "r21": IA64_ISR_R,
        "r22": 0x2001,
        "r23": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_data_access_wraps_at_4g = require_registers(
    "ia32_data_access_wraps_at_4g", [
        *ia32_environment_bundles(
            0x700, 0x10,
            csd=IA32_TEST_CSD | (1 << 62),
            dsd=IA32_TEST_DSD | (0xf << 48) | (1 << 63),
            ssd=IA32_TEST_DSD | (0xf << 48) | (1 << 63)),
        *dtr_setup_bundles(0x10, 0xfffff000, 0x400000,
                           page_shift=12, slot=5),
        *dtr_setup_bundles(0x70, 0, 0x401000,
                           page_shift=12, slot=6),
        (0xd0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IS)),
        (0xe0, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0xf0, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "a1 ff ff ff ff "     # mov eax,dword ptr [0xffffffff]
            "0f b8 00 05 00 00")),  # jmpe 0x500
        ia32_bundle(0x400ff0, bytes.fromhex(
            "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 11")),
        ia32_bundle(0x401000, bytes.fromhex("22 33 44")),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r8": 0x44332211,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_data_breakpoint_matches_wrapped_byte_at_4g = require_registers(
    "ia32_data_breakpoint_matches_wrapped_byte_at_4g", [
        *ia32_environment_bundles(
            0x900, 0x10,
            csd=IA32_TEST_CSD | (1 << 62),
            dsd=IA32_TEST_DSD | (0xf << 48) | (1 << 63),
            ssd=IA32_TEST_DSD | (0xf << 48) | (1 << 63)),
        *dtr_setup_bundles(0x10, 0xfffff000, 0x400000,
                           page_shift=12, slot=5),
        *dtr_setup_bundles(0x70, 0, 0x401000,
                           page_shift=12, slot=6),
        (0xd0, *movl_mlx(4, 0)),
        (0xe0, *movl_mlx(5, 0)),
        (0xf0, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x100, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x110, *movl_mlx(5, 0x81000000ffffffff)),
        (0x120, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x130, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_DB |
            IA64_PSR_IS)),
        (0x140, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0x150, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "a1 ff ff ff ff "     # mov eax,dword ptr [0xffffffff]
            "0f b8 00 05 00 00")),  # jmpe 0x500 (must not execute)
        ia32_bundle(0x400ff0, bytes.fromhex(
            "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 11")),
        ia32_bundle(0x401000, bytes.fromhex("22 33 44")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r20": 0x305,
        "r21": 0x305,
        "r22": (1 << 16) | (1 << 4),
        "exception": IA64_EXCP_NONE,
    }, entry=0x900, cpu="madison")

test_ia32_instruction_fetch_wraps_at_4g = require_registers(
    "ia32_instruction_fetch_wraps_at_4g", [
        *ia32_environment_bundles(
            0x900, 0x10,
            csd=IA32_TEST_CSD | (0xf << 48) | (1 << 62) | (1 << 63)),
        (0x10, *movl_mlx(18, 0x400000 | DTR_PTE_WB)),
        (0x20, *movl_mlx(19, 0xfffff000)),
        (0x30, 0x00, mov_m_gr_cr(19, 20),
         adds(21, FOUR_K_ITIR, 0), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(21, 21), adds(10, 5, 0), nop_i()),
        (0x50, 0x00, itr_i(10, 18), nop_i(), nop_i()),
        (0x60, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x70, *movl_mlx(18, 0x401000 | DTR_PTE_WB)),
        (0x80, *movl_mlx(19, 0)),
        (0x90, 0x00, mov_m_gr_cr(19, 20),
         adds(21, FOUR_K_ITIR, 0), nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(21, 21), adds(10, 6, 0), nop_i()),
        (0xb0, 0x00, itr_i(10, 18), nop_i(), nop_i()),
        (0xc0, 0x00, srlz_i(), nop_i(), nop_i()),
        (0xd0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_IS)),
        (0xe0, *movl_mlx(3, 0xfffffffd)),
        *rfi_to_gr(0xf0, 2, 3),
        ia32_bundle(0x400ff0, bytes.fromhex(
            "00 00 00 00 00 00 00 00 00 00 00 00 00 2e 2e 2e")),
        ia32_bundle(0x401000, bytes.fromhex(
            "b8 78 56 34 12 "  # mov eax,0x12345678 after CS overrides
            "0f b8 00 05 00 00")),  # jmpe 0x500
        (0x401500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r8": 0x12345678,
        "exception": IA64_EXCP_NONE,
    }, entry=0x900, cpu="madison")

test_ia32_instruction_tlb_fault_records_unaligned_instruction_start = \
    require_registers(
        "ia32_instruction_tlb_fault_records_unaligned_instruction_start", [
            *ia32_environment_bundles(
                0x900, 0x10,
                csd=IA32_TEST_CSD | (0xf << 48) | (1 << 62) | (1 << 63)),
            (0x10, *movl_mlx(18, 0x20000 | DTR_PTE_WB)),
            (0x20, *movl_mlx(19, 0x20000)),
            (0x30, 0x00, mov_m_gr_cr(19, 20),
             adds(21, FOUR_K_ITIR, 0), nop_i()),
            (0x40, 0x00, mov_m_gr_cr(21, 21),
             adds(10, 5, 0), nop_i()),
            (0x50, 0x00, itr_i(10, 18), nop_i(), nop_i()),
            (0x60, 0x00, srlz_i(), nop_i(), nop_i()),
            (0x70, *movl_mlx(4, 0x20000)),
            (0x80, 0x00, mov_m_gr_cr(4, 2), nop_i(), nop_i()),
            (0x90, *movl_mlx(
                2, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_IS)),
            (0xa0, *movl_mlx(3, 0x200123)),
            *rfi_to_gr(0xb0, 2, 3),
            (0x20000 + IA64_ALT_ITLB_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 22), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 20), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x30, 0x00,
             mov_m_cr_gr(11, 17), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(),
             br_cond(0x20000 + IA64_ALT_ITLB_VECTOR + 0x40,
                     0x20000 + IA64_ALT_ITLB_VECTOR + 0x40)),
        ], {
            "ip": 0x20000 + IA64_ALT_ITLB_VECTOR + 0x40,
            "r8": 0x200123,
            "r9": 0x200123,
            "r10": 0x200120,
            "r11": IA64_ISR_X,
            "exception": IA64_EXCP_NONE,
        }, entry=0x900, cpu="madison")

test_ia32_cross_page_instruction_tlb_fault_records_instruction_start = \
    require_registers(
        "ia32_cross_page_instruction_tlb_fault_records_instruction_start", [
            *ia32_environment_bundles(
                0x900, 0x10,
                csd=IA32_TEST_CSD | (0xf << 48) | (1 << 62) | (1 << 63)),
            (0x10, *movl_mlx(18, 0x400000 | DTR_PTE_WB)),
            (0x20, *movl_mlx(19, 0x201000)),
            (0x30, 0x00, mov_m_gr_cr(19, 20),
             adds(21, FOUR_K_ITIR, 0), nop_i()),
            (0x40, 0x00, mov_m_gr_cr(21, 21),
             adds(10, 5, 0), nop_i()),
            (0x50, 0x00, itr_i(10, 18), nop_i(), nop_i()),
            (0x60, 0x00, srlz_i(), nop_i(), nop_i()),
            (0x70, *movl_mlx(18, 0x20000 | DTR_PTE_WB)),
            (0x80, *movl_mlx(19, 0x20000)),
            (0x90, 0x00, mov_m_gr_cr(19, 20),
             adds(21, FOUR_K_ITIR, 0), nop_i()),
            (0xa0, 0x00, mov_m_gr_cr(21, 21),
             adds(10, 6, 0), nop_i()),
            (0xb0, 0x00, itr_i(10, 18), nop_i(), nop_i()),
            (0xc0, 0x00, srlz_i(), nop_i(), nop_i()),
            (0xd0, *movl_mlx(4, 0x20000)),
            (0xe0, 0x00, mov_m_gr_cr(4, 2), nop_i(), nop_i()),
            (0xf0, *movl_mlx(
                2, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_IS)),
            (0x100, *movl_mlx(3, 0x201ffb)),
            *rfi_to_gr(0x110, 2, 3),
            ia32_bundle(0x400ff0, bytes.fromhex(
                "00 00 00 00 00 00 00 00 00 00 00 90 90 90 90 0f")),
            (0x20000 + IA64_ALT_ITLB_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 22), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 20), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x30, 0x00,
             mov_m_cr_gr(11, 17), nop_i(), nop_i()),
            (0x20000 + IA64_ALT_ITLB_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(),
             br_cond(0x20000 + IA64_ALT_ITLB_VECTOR + 0x40,
                     0x20000 + IA64_ALT_ITLB_VECTOR + 0x40)),
        ], {
            "ip": 0x20000 + IA64_ALT_ITLB_VECTOR + 0x40,
            "r8": 0x201fff,
            "r9": 0x201fff,
            "r10": 0x202000,
            "r11": IA64_ISR_X,
            "exception": IA64_EXCP_NONE,
        }, entry=0x900, cpu="madison")

test_ia32_cross_page_cs_limit_at_boundary_precedes_second_page_tlb = \
    require_registers(
        "ia32_cross_page_cs_limit_at_boundary_precedes_second_page_tlb", [
            *ia32_environment_bundles(
                0x900, 0x10,
                csd=(IA32_TEST_CSD & ~(0xfffff << 32)) |
                    (0x2000 << 32) | (1 << 62) | 0x200000),
            # Map the first instruction page at a discontiguous PA.
            (0x10, *movl_mlx(18, 0x400000 | DTR_PTE_WB)),
            (0x20, *movl_mlx(19, 0x201000)),
            (0x30, 0x00, mov_m_gr_cr(19, 20),
             adds(21, FOUR_K_ITIR, 0), nop_i()),
            (0x40, 0x00, mov_m_gr_cr(21, 21),
             adds(10, 5, 0), nop_i()),
            (0x50, 0x00, itr_i(10, 18), nop_i(), nop_i()),
            # A 64 KiB IVT mapping includes the IA-32 exception vector.
            (0x60, *movl_mlx(18, 0x20000 | DTR_PTE_WB)),
            (0x70, *movl_mlx(19, 0x20000)),
            (0x80, 0x00, mov_m_gr_cr(19, 20),
             adds(21, 16 << 2, 0), nop_i()),
            (0x90, 0x00, mov_m_gr_cr(21, 21),
             adds(10, 6, 0), nop_i()),
            (0xa0, 0x00, itr_i(10, 18), nop_i(), nop_i()),
            (0xb0, 0x00, srlz_i(), nop_i(), nop_i()),
            (0xc0, *movl_mlx(4, 0x20000)),
            (0xd0, 0x00, mov_m_gr_cr(4, 2), nop_i(), nop_i()),
            (0xe0, *movl_mlx(
                2, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_IS)),
            (0xf0, *movl_mlx(3, 0x201ffd)),
            *rfi_to_gr(0x100, 2, 3),
            ia32_bundle(0x400ff0, bytes.fromhex(
                "00 00 00 00 00 00 00 00 00 00 00 00 00 c7 05 00")),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 17), nop_i(), nop_i()),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 22), nop_i(), nop_i()),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
             nop_m(), nop_i(),
             br_cond(0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30,
                     0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        ], {
            "ip": 0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30,
            "r8": 0x201ffd,
            "r9": 13 << 16,
            "r10": 0x201ffd,
            "exception": IA64_EXCP_NONE,
        }, entry=0x900, cpu="madison")

test_ia32_cross_page_tlb_precedes_later_cs_limit = require_registers(
    "ia32_cross_page_tlb_precedes_later_cs_limit", [
        *ia32_environment_bundles(
            0x900, 0x10,
            csd=(IA32_TEST_CSD & ~(0xfffff << 32)) |
                (0x2001 << 32) | (1 << 62) | 0x200000),
        (0x10, *movl_mlx(18, 0x400000 | DTR_PTE_WB)),
        (0x20, *movl_mlx(19, 0x201000)),
        (0x30, 0x00, mov_m_gr_cr(19, 20),
         adds(21, FOUR_K_ITIR, 0), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(21, 21),
         adds(10, 5, 0), nop_i()),
        (0x50, 0x00, itr_i(10, 18), nop_i(), nop_i()),
        # A 4 KiB IVT mapping includes the alternate ITLB vector.
        (0x60, *movl_mlx(18, 0x20000 | DTR_PTE_WB)),
        (0x70, *movl_mlx(19, 0x20000)),
        (0x80, 0x00, mov_m_gr_cr(19, 20),
         adds(21, FOUR_K_ITIR, 0), nop_i()),
        (0x90, 0x00, mov_m_gr_cr(21, 21),
         adds(10, 6, 0), nop_i()),
        (0xa0, 0x00, itr_i(10, 18), nop_i(), nop_i()),
        (0xb0, 0x00, srlz_i(), nop_i(), nop_i()),
        (0xc0, *movl_mlx(4, 0x20000)),
        (0xd0, 0x00, mov_m_gr_cr(4, 2), nop_i(), nop_i()),
        (0xe0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_IS)),
        (0xf0, *movl_mlx(3, 0x201ffd)),
        *rfi_to_gr(0x100, 2, 3),
        ia32_bundle(0x400ff0, bytes.fromhex(
            "00 00 00 00 00 00 00 00 00 00 00 00 00 c7 05 00")),
        (0x20000 + IA64_ALT_ITLB_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (0x20000 + IA64_ALT_ITLB_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (0x20000 + IA64_ALT_ITLB_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 20), nop_i(), nop_i()),
        (0x20000 + IA64_ALT_ITLB_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 17), nop_i(), nop_i()),
        (0x20000 + IA64_ALT_ITLB_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(0x20000 + IA64_ALT_ITLB_VECTOR + 0x40,
                 0x20000 + IA64_ALT_ITLB_VECTOR + 0x40)),
    ], {
        "ip": 0x20000 + IA64_ALT_ITLB_VECTOR + 0x40,
        "r8": 0x201ffd,
        "r9": 0x201ffd,
        "r10": 0x202000,
        "r11": IA64_ISR_X,
        "exception": IA64_EXCP_NONE,
    }, entry=0x900, cpu="madison")

test_ia32_stack_access_wraps_at_4g = require_registers(
    "ia32_stack_access_wraps_at_4g", [
        *ia32_environment_bundles(
            0x900, 0x10,
            csd=IA32_TEST_CSD | (1 << 62),
            dsd=IA32_TEST_DSD | (0xf << 48) | (1 << 63),
            ssd=IA32_TEST_DSD | (0xf << 48) | (1 << 62) | (1 << 63)),
        *dtr_setup_bundles(0x10, 0xfffff000, 0x400000,
                           page_shift=12, slot=5),
        *dtr_setup_bundles(0x70, 0, 0x401000,
                           page_shift=12, slot=6),
        (0xd0, *movl_mlx(8, 0x44332211)),
        (0xe0, *movl_mlx(12, 3)),
        (0xf0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IS)),
        (0x100, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0x110, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "50 "                 # push eax at 0xffffffff..2
            "5b "                 # pop ebx from the wrapped operand
            "0f b8 00 05 00 00")),  # jmpe 0x500
        ia32_bundle(0x400ff0, bytes.fromhex(
            "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00")),
        ia32_bundle(0x401000, bytes.fromhex("00 00 00")),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r11": 0x44332211,
        "r12": 3,
        "exception": IA64_EXCP_NONE,
    }, entry=0x900, cpu="madison")

test_ia32_x87_data_access_wraps_at_4g = require_registers(
    "ia32_x87_data_access_wraps_at_4g", [
        *ia32_environment_bundles(
            0x700, 0x10,
            csd=IA32_TEST_CSD | (1 << 62),
            dsd=IA32_TEST_DSD | (0xf << 48) | (1 << 63),
            ssd=IA32_TEST_DSD | (0xf << 48) | (1 << 63)),
        *dtr_setup_bundles(0x10, 0xfffff000, 0x400000,
                           page_shift=12, slot=5),
        *dtr_setup_bundles(0x70, 0, 0x401000,
                           page_shift=12, slot=6),
        (0xd0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IS)),
        (0xe0, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0xf0, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "db e3 "               # fninit
            "db 2d fb ff ff ff "   # fld tbyte ptr [0xfffffffb]
            "d9 1d 00 01 00 00 "   # fstp dword ptr [0x100]
            "a1 00")),             # first two bytes of mov eax,[0x100]
        ia32_bundle(0x310, bytes.fromhex(
            "01 00 00 0f b8 00 05 00 00")),  # jmpe 0x500
        ia32_bundle(0x400ff0, bytes.fromhex(
            "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00")),
        ia32_bundle(0x401000, bytes.fromhex("00 00 80 ff 3f")),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r8": 0x3f800000,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_gdt_descriptor_read_triggers_data_breakpoint = require_registers(
    "ia32_gdt_descriptor_read_triggers_data_breakpoint", [
        *ia32_environment_bundles(0x700, 0x10),
        # CFLG.pe selects protected-mode descriptor loading.
        (0x10, *movl_mlx(3, 1)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(4, 0)),
        (0x40, *movl_mlx(5, 0x400)),
        (0x50, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x60, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x70, *movl_mlx(5, 0x81000000ffffffff)),
        (0x80, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x90, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
        (0xa0, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xb0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xc0, *movl_mlx(6, 0x100)),
        (0xd0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 00 04 "  # mov ax,0x400
            "8e d8")),   # mov ds,ax
        # Flat, present, writable, accessed, DPL0 data descriptor.
        ia32_bundle(0x400, bytes.fromhex("ff ff 00 00 00 93 cf 00")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x400,
        "r16": 0x400,
        "r20": 0x105,
        "r21": 0x105,
        "r22": (1 << 16) | (1 << 4),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_gdt_descriptor_read_wraps_at_4g = require_registers(
    "ia32_gdt_descriptor_read_wraps_at_4g", [
        *ia32_environment_bundles(0x700, 0x10),
        # Protected mode makes MOV Sreg consult the GDT.
        (0x10, *movl_mlx(3, 1)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        # Selector 8 adds its index to this base and wraps to address zero.
        (0x30, *movl_mlx(31, IA32_TEST_GDTD | 0xfffffff8)),
        (0x40, *movl_mlx(2, IA64_PSR_IC)),
        (0x50, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x60, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x70, *movl_mlx(6, 0x100)),
        (0x80, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        # Flat, present, writable, accessed, DPL0 data descriptor.
        ia32_bundle(0, bytes.fromhex("ff ff 00 00 00 93 cf 00")),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 08 00 "      # mov ax,8
            "8e d8 "         # mov ds,ax
            "0f b8 00 05")), # jmpe 0x500
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r16": 8,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_gdt_reference_rejects_non_system_descriptor = require_registers(
    "ia32_gdt_reference_rejects_non_system_descriptor", [
        *ia32_environment_bundles(0x700, 0x10),
        # Protected mode makes MOV Sreg consult the GDT.
        (0x10, *movl_mlx(3, 1)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        # A present code descriptor is not a valid GDTD (s must be zero).
        (0x30, *movl_mlx(31, IA32_TEST_CSD)),
        (0x40, *movl_mlx(2, IA64_PSR_IC)),
        (0x50, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x60, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x70, *movl_mlx(6, 0x100)),
        (0x80, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 03 04 "      # mov ax,0x403
            "8e d8 "         # mov ds,ax: GPFault(0x400)
            "0f b8 00 05")), # jmpe 0x500 (must not execute)
        # Valid DPL3 data descriptor if the invalid GDTD were accepted.
        ia32_bundle(0x400, bytes.fromhex("ff ff 00 00 00 f3 cf 00")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r20": 0x103,
        "r21": (13 << 16) | 0x400,
        "r22": 0x103,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_ldt_reference_requires_present_system_descriptor = \
    require_registers(
        "ia32_ldt_reference_requires_present_system_descriptor", [
            *ia32_environment_bundles(0x700, 0x10),
            (0x10, *movl_mlx(3, 1)),
            (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
            # An LDTD with sufficient limit, but p=0.
            (0x30, *movl_mlx(30, 0x0000ffff00000000)),
            # Give the cached LDT an otherwise coherent non-null selector.
            (0x40, *movl_mlx(17, 0x28 << 32)),
            (0x50, *movl_mlx(2, IA64_PSR_IC)),
            (0x60, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
            (0x80, *movl_mlx(6, 0x100)),
            (0x90, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
            (0xa0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex(
                "b8 07 04 "      # mov ax,0x407 (TI=1, RPL=3)
                "8e d8 "         # mov ds,ax: GPFault(0x404)
                "0f b8 00 05")), # jmpe 0x500 (must not execute)
            ia32_bundle(0x400, bytes.fromhex(
                "ff ff 00 00 00 f3 cf 00")),
            (IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(20, 19), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(21, 17), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(22, 22), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                     IA64_IA32_EXCEPTION_VECTOR + 0x30)),
            (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
        ], {
            "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
            "r20": 0x103,
            "r21": (13 << 16) | 0x404,
            "r22": 0x103,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_gate_intercept_reports_concurrent_debug_traps = require_registers(
    "ia32_gate_intercept_reports_concurrent_debug_traps", [
        *ia32_environment_bundles(0x700, 0x10),
        # Protected mode makes the far jump consult the GDT.
        (0x10, *movl_mlx(3, 1)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, (1 << 8) | 2)),  # EFLAG.tf
        (0x40, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0x50, *movl_mlx(4, 0)),
        (0x60, *movl_mlx(5, 0x400)),
        (0x70, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x80, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x90, *movl_mlx(5, 0x81000000ffffffff)),
        (0xa0, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0xb0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DB | IA64_PSR_TB | IA64_PSR_IS)),
        (0xc0, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0xd0, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "ea 00 00 00 04")),  # jmp far 0x400:0 through a call gate
        # Present 16-bit call gate descriptor (type 4).
        ia32_bundle(0x400, bytes.fromhex(
            "00 00 00 00 00 84 00 00")),
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 20), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x00,
         mov_m_cr_gr(12, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x50,
                 IA64_IA32_INTERCEPT_VECTOR + 0x50)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x50,
        "r8": 0x105,
        "r9": 0x100,
        "r10": 0x400,
        "r11": 0x0000840000000000,
        "r12": (1 << 16) | (1 << 14) | (1 << 4) | (1 << 3) | (1 << 2),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_jmpe_reports_concurrent_data_breakpoint = require_registers(
    "ia32_jmpe_reports_concurrent_data_breakpoint", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(3, (1 << 8) | 2)),  # EFLAG.tf
        (0x20, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0x30, *movl_mlx(4, 0)),
        (0x40, *movl_mlx(5, 0x200)),
        (0x50, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x60, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x70, *movl_mlx(5, 0x81000000ffffffff)),
        (0x80, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x90, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DB | IA64_PSR_TB | IA64_PSR_IS)),
        (0xa0, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0xb0, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "0f 00 36 00 02")),  # jmpe word ptr [0x200]
        ia32_bundle(0x200, bytes.fromhex("00 03")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r1": 0x105,
        "r8": 0x300,
        "r9": 0x100,
        "r10": (1 << 16) | (1 << 4) | (1 << 3) | (1 << 2),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_cflg_io_clear_denies_failed_iopl = require_registers(
    "ia32_cflg_io_clear_denies_failed_iopl", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x100000000, 0x400000,
                           pte_flags=DTR_PTE_UC | (3 << 7)),
        (0x70, *movl_mlx(3, 0x100000000)),
        (0x80, 0x00, mov_m_gr_ar(3, 0), nop_i(), nop_i()),
        # CFLG.pe=1 and CFLG.io=0; EFLAGS.IOPL remains zero.
        (0x90, *movl_mlx(3, 1)),
        (0xa0, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        # Only rfi can restore the high PSR.CPL bits; mov psr.l cannot.
        (0xb0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IS |
            IA64_PSR_CPL3)),
        (0xc0, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0xd0, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "e4 01 "          # in al,1
            "0f b8 00 05")),  # jmpe 0x500 (must not execute)
        ia32_bundle(0x400000, bytes.fromhex("00 5a")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r20": 0x300,
        "r21": 13 << 16,
        "r22": 0x300,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_tss_io_bitmap_allows_and_denies_ports = require_registers(
    "ia32_tss_io_bitmap_allows_and_denies_ports", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x100000000, 0x400000,
                           pte_flags=DTR_PTE_UC | (3 << 7)),
        *dtr_setup_bundles(0x70, 0x1000, 0x1000,
                           page_shift=12, slot=6,
                           pte_flags=DTR_PTE_UC | (3 << 7)),
        (0xd0, *movl_mlx(3, 0x100000000)),
        (0xe0, 0x00, mov_m_gr_ar(3, 0), nop_i(), nop_i()),
        # Present 386 TSS at 0x1000 with a limit through bitmap byte 1.
        (0xf0, *movl_mlx(
            3, (1 << 59) | (9 << 52) | (0x81 << 32) | 0x1000)),
        (0x100, 0x00, mov_m_gr_ar(3, 1), nop_i(), nop_i()),
        # CFLG.pe=1 and CFLG.io=1; EFLAGS.IOPL remains zero.
        (0x110, *movl_mlx(3, (1 << 6) | 1)),
        (0x120, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x130, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IS |
            IA64_PSR_CPL3)),
        (0x140, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0x150, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "e4 01 "          # in al,1: bitmap bit 1 is clear
            "e4 02 "          # in al,2: bitmap bit 2 is set
            "0f b8 00 05")),  # jmpe 0x500 (must not execute)
        # The 386 TSS I/O-map base word is at TSS offset 0x66.
        ia32_bundle(0x1060, bytes.fromhex(
            "00 00 00 00 00 00 80 00")),
        # Permit port 1 and deny port 2.
        ia32_bundle(0x1080, bytes.fromhex("04 00")),
        ia32_bundle(0x400000, bytes.fromhex("00 5a 6b")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x5a,
        "r20": 0x302,
        "r21": 13 << 16,
        "r22": 0x302,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_tss_reference_rejects_non_system_descriptor = require_registers(
    "ia32_tss_reference_rejects_non_system_descriptor", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x100000000, 0x400000,
                           pte_flags=DTR_PTE_UC | (3 << 7)),
        *dtr_setup_bundles(0x70, 0x1000, 0x1000,
                           page_shift=12, slot=6,
                           pte_flags=DTR_PTE_UC | (3 << 7)),
        (0xd0, *movl_mlx(3, 0x100000000)),
        (0xe0, 0x00, mov_m_gr_ar(3, 0), nop_i(), nop_i()),
        # Present 386 TSS shape, but s=1 makes TSSD non-system.
        (0xf0, *movl_mlx(
            3, (1 << 59) | (1 << 56) | (9 << 52) |
            (0x81 << 32) | 0x1000)),
        (0x100, 0x00, mov_m_gr_ar(3, 1), nop_i(), nop_i()),
        (0x110, *movl_mlx(3, (1 << 6) | 1)),
        (0x120, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x130, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IS |
            IA64_PSR_CPL3)),
        (0x140, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0x150, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "e4 01 "          # in al,1: GPFault(0)
            "0f b8 00 05")),  # jmpe 0x500 (must not execute)
        ia32_bundle(0x1060, bytes.fromhex(
            "00 00 00 00 00 00 80 00")),
        ia32_bundle(0x1080, bytes.fromhex("00 00")),
        ia32_bundle(0x400000, bytes.fromhex("00 5a")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r20": 0x300,
        "r21": 13 << 16,
        "r22": 0x300,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_unaligned_gdt_obeys_psr_ac = require_registers(
    "ia32_unaligned_gdt_obeys_psr_ac", [
        *ia32_environment_bundles(0x700, 0x10),
        # CFLG.pe selects protected-mode descriptor loading.
        (0x10, *movl_mlx(3, 1)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        # The GDT cache descriptor in GR31 has base 1.
        (0x30, *movl_mlx(31, IA32_TEST_GDTD | 1)),
        (0x40, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_AC)),
        (0x50, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x60, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x70, *movl_mlx(6, 0x100)),
        (0x80, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 00 04 "  # mov ax,0x400
            "8e d8")),   # mov ds,ax
        # Descriptor 0x400 starts at the deliberately unaligned GDT+0x400.
        ia32_bundle(0x400, bytes.fromhex(
            "00 ff ff 00 00 00 93 cf 00")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 20), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(23, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                 IA64_IA32_EXCEPTION_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
        "r8": 0x400,
        "r20": 0x103,
        "r21": 17 << 16,
        "r22": 0x401,
        "r23": 0x103,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_high_iobase_read_triggers_data_breakpoint = require_registers(
    "ia32_high_iobase_read_triggers_data_breakpoint", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x100000000, 0x400000,
                           pte_flags=DTR_PTE_UC),
        (0x70, *movl_mlx(3, 0x100000000)),
        (0x80, 0x00, mov_m_gr_ar(3, 0), nop_i(), nop_i()),
        (0x90, *movl_mlx(4, 0)),
        (0xa0, *movl_mlx(5, 0x100000001)),
        (0xb0, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0xc0, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0xd0, *movl_mlx(5, 0x81ffffffffffffff)),
        (0xe0, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0xf0, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_DB)),
        (0x100, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x110, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x120, *movl_mlx(6, 0x300)),
        (0x130, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x140, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x300, bytes.fromhex("e4 01")),  # in al,1
        ia32_bundle(0x400000, bytes.fromhex("00 5a")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x5a,
        "r20": 0x302,
        "r21": 0x302,
        "r22": (1 << 16) | (1 << 4),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_io_access_crosses_port_ffff_without_wrapping = require_registers(
    "ia32_io_access_crosses_port_ffff_without_wrapping", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x103fff000, 0x400000,
                           page_shift=12, slot=5, pte_flags=DTR_PTE_UC),
        *dtr_setup_bundles(0x70, 0x104000000, 0x401000,
                           page_shift=12, slot=6, pte_flags=DTR_PTE_UC),
        (0xd0, *movl_mlx(3, 0x100000000)),
        (0xe0, 0x00, mov_m_gr_ar(3, 0), nop_i(), nop_i()),
        (0xf0, *movl_mlx(10, 0xffff)),  # edx
        (0x100, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DT)),
        (0x110, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x120, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x130, *movl_mlx(6, 0x300)),
        (0x140, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x150, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x300, bytes.fromhex(
            "66 ed "        # in eax,dx
            "0f b8 00 05")),  # jmpe 0x500
        ia32_bundle(0x400ff0, bytes.fromhex(
            "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 11")),
        ia32_bundle(0x401000, bytes.fromhex("22 33 44")),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r8": 0x44332211,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_io_eflag_ac_does_not_check_alignment = require_registers(
    "ia32_io_eflag_ac_does_not_check_alignment", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x100000000, 0x400000,
                           pte_flags=DTR_PTE_UC | (3 << 7)),
        (0x70, *movl_mlx(3, 0x100000000)),
        (0x80, 0x00, mov_m_gr_ar(3, 0), nop_i(), nop_i()),
        # CFLG.pe and CFLG.am; EFLAG.ac with IOPL=3.
        (0x90, *movl_mlx(3, (1 << 18) | 1)),
        (0xa0, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0xb0, *movl_mlx(3, (1 << 18) | (3 << 12) | 2)),
        (0xc0, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0xd0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_IS |
            IA64_PSR_CPL3)),
        (0xe0, *movl_mlx(3, 0x300)),
        *rfi_to_gr(0xf0, 2, 3),
        ia32_bundle(0x300, bytes.fromhex(
            "e5 01 "          # in ax,1
            "0f b8 00 05")),  # jmpe 0x500
        ia32_bundle(0x400000, bytes.fromhex("00 11 22")),
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r8": 0x2211,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_io_psr_ac_unaligned_word_sets_ifa = require_registers(
    "ia32_io_psr_ac_unaligned_word_sets_ifa", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x100000000, 0x400000,
                           pte_flags=DTR_PTE_UC),
        (0x70, *movl_mlx(3, 0x100000000)),
        (0x80, 0x00, mov_m_gr_ar(3, 0), nop_i(), nop_i()),
        (0x90, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_AC)),
        (0xa0, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xb0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xc0, *movl_mlx(6, 0x300)),
        (0xd0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x300, bytes.fromhex("e5 01")),  # in ax,1
        ia32_bundle(0x400000, bytes.fromhex("00 11 22")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 20), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(23, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                 IA64_IA32_EXCEPTION_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
        "r20": 0x300,
        "r21": 17 << 16,
        "r22": 0x100000001,
        "r23": 0x300,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_rep_dbr_traps_after_matching_iteration = require_registers(
    "ia32_rep_dbr_traps_after_matching_iteration", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x201)),
        (0x30, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x50, *movl_mlx(5, 0x81000000ffffffff)),
        (0x60, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, *movl_mlx(9, 3)),       # ecx
        (0x80, *movl_mlx(14, 0x200)),  # esi
        (0x90, *movl_mlx(15, 0x300)),  # edi
        (0xa0, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
        (0xb0, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xc0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xd0, *movl_mlx(6, 0x100)),
        (0xe0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("f3 a4")),  # rep movsb
        ia32_bundle(0x200, bytes.fromhex("11 22 33")),
        ia32_bundle(0x300, b""),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_ar_gr(12, 24), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         nop_m(), addl(3, 0x300, 0), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x00,
         ld2(13, 3), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x60, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x60,
                 IA64_IA32_EXCEPTION_VECTOR + 0x60)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x60,
        "r8": 0x100,
        "r9": 1,
        "r10": (1 << 16) | (1 << 4),
        "r11": 0x100,
        "r12": (1 << 16) | 2,
        "r13": 0x2211,
        "r14": 0x202,
        "r15": 0x302,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_rep_final_iteration_trap_advances_ip_and_clears_rf = \
    require_registers(
        "ia32_rep_final_iteration_trap_advances_ip_and_clears_rf", [
            *ia32_environment_bundles(0x700, 0x10),
            (0x10, *movl_mlx(4, 0)),
            (0x20, *movl_mlx(5, 0x200)),
            (0x30, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
            (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
            (0x50, *movl_mlx(5, 0x81000000ffffffff)),
            (0x60, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
            (0x70, *movl_mlx(9, 1)),       # ecx: one final iteration
            (0x80, *movl_mlx(14, 0x200)),  # esi
            (0x90, *movl_mlx(15, 0x300)),  # edi
            (0xa0, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
            (0xb0, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0xc0, 0x00, srlz_d(), nop_i(), nop_i()),
            (0xd0, *movl_mlx(6, 0x100)),
            (0xe0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
            (0xf0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex("f3 a4")),  # rep movsb
            ia32_bundle(0x200, bytes.fromhex("5a")),
            ia32_bundle(0x300, b""),
            (IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(10, 17), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(11, 22), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
             mov_m_ar_gr(12, 24), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                     IA64_IA32_EXCEPTION_VECTOR + 0x40)),
        ], {
            "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
            "r8": 0x102,
            "r9": 0,
            "r10": (1 << 16) | (1 << 4),
            "r11": 0x102,
            "r12": 2,
            "r14": 0x201,
            "r15": 0x301,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_rep_fault_sets_rf_for_restart = require_registers(
    "ia32_rep_fault_sets_rf_for_restart", [
        *ia32_environment_bundles(
            0x700, 0x10, dsd=0x093000ff00000000),
        (0x10, *movl_mlx(9, 2)),          # ecx
        (0x20, *movl_mlx(14, 0x100)),     # esi, just beyond DS.limit
        (0x30, *movl_mlx(15, 0x80)),      # edi
        (0x40, *movl_mlx(2, IA64_PSR_IC)),
        (0x50, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x60, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x70, *movl_mlx(6, 0x100)),
        (0x80, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("f3 a4")),  # rep movsb
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_ar_gr(12, 24), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                 IA64_IA32_EXCEPTION_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
        "r8": 0x100,
        "r9": 2,
        "r10": 13 << 16,
        "r11": 0x100,
        "r12": (1 << 16) | 2,
        "r14": 0x100,
        "r15": 0x80,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_stack_push_triggers_data_breakpoint = require_registers(
    "ia32_stack_push_triggers_data_breakpoint", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x202)),
        (0x30, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x50, *movl_mlx(5, 0x41000000ffffffff)),
        (0x60, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, *movl_mlx(8, 0x1234)),   # eax
        (0x80, *movl_mlx(12, 0x204)),   # esp
        (0x90, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
        (0xa0, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xb0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xc0, *movl_mlx(6, 0x100)),
        (0xd0, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, b"\x50"),  # push ax
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         nop_m(), addl(3, 0x202, 0), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         ld2(23, 3), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x50,
                 IA64_IA32_EXCEPTION_VECTOR + 0x50)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x50,
        "r8": 0x1234,
        "r12": 0x202,
        "r20": 0x101,
        "r21": (1 << 16) | (1 << 4),
        "r22": 0x101,
        "r23": 0x1234,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_maskmovq_triggers_data_breakpoint = require_registers(
    "ia32_maskmovq_triggers_data_breakpoint", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x201)),
        (0x30, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x50, *movl_mlx(5, 0x41000000ffffffff)),
        (0x60, 0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, *movl_mlx(5, 0x8877665544332211)),
        (0x80, 0x00, setf_sig(8, 5), nop_i(), nop_i()),   # mm0
        (0x90, *movl_mlx(6, 0x8000)),
        (0xa0, 0x00, setf_sig(9, 6), nop_i(), nop_i()),   # mm1 mask
        (0xb0, *movl_mlx(15, 0x200)),                     # edi
        (0xc0, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DB)),
        (0xd0, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xe0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xf0, *movl_mlx(3, 0x300)),
        (0x100, 0x00, nop_m(), mov_br_gr(7, 3), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x200, bytes.fromhex("00 00")),
        ia32_bundle(0x300, bytes.fromhex(
            "0f f7 c1")),  # maskmovq mm0,mm1
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         nop_m(), addl(3, 0x200, 0), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         ld2(23, 3), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x50,
                 IA64_IA32_EXCEPTION_VECTOR + 0x50)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x50,
        "r15": 0x200,
        "r20": 0x303,
        "r21": (1 << 16) | (1 << 4),
        "r22": 0x303,
        "r23": 0x2200,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_unaligned_movaps_raises_gpf = require_registers(
    "ia32_unaligned_movaps_raises_gpf", [
        *ia32_environment_bundles(0x700, 0x10),
        # CFLG.fxsr and CFLG.mmxex (IA-32 CR4 bits 9 and 10).
        (0x10, *movl_mlx(3, ((1 << 9) | (1 << 10)) << 32)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(2, IA64_PSR_IC)),
        (0x40, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, *movl_mlx(8, 0x100)),
        (0x70, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "0f 28 06 01 02")),  # movaps xmm0,xmmword ptr [0x201]
        ia32_bundle(0x200, b""),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(22, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r20": 0x100,
        "r21": 13 << 16,
        "r22": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_unmasked_sse_exception_is_precise_vector19 = require_registers(
    "ia32_unmasked_sse_exception_is_precise_vector19", [
        *ia32_environment_bundles(0x700, 0x10),
        # MXCSR: mask every exception except divide-by-zero.
        (0x10, *movl_mlx(3, 0x1d80 << 32)),
        (0x20, 0x00, mov_m_gr_ar(3, 21), nop_i(), nop_i()),
        # CFLG.fxsr and CFLG.mmxex (IA-32 CR4 bits 9 and 10).
        (0x30, *movl_mlx(4, ((1 << 9) | (1 << 10)) << 32)),
        (0x40, 0x00, mov_m_gr_ar(4, 27), nop_i(), nop_i()),
        (0x50, *movl_mlx(5, 0x112233443f800000)),
        (0x60, 0x00, setf_sig(16, 5), nop_i(), nop_i()),
        (0x70, 0x00, setf_sig(18, 0), nop_i(), nop_i()),
        (0x80, *movl_mlx(2, IA64_PSR_IC)),
        (0x90, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xb0, *movl_mlx(8, 0x100)),
        (0xc0, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("f3 0f 5e c1")),  # divss xmm0,xmm1
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_ar_gr(11, 28), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         getf_sig(12, 16), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x50,
                 IA64_IA32_EXCEPTION_VECTOR + 0x50)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x50,
        "r8": 0x100,
        "r9": 19 << 16,
        "r10": 0x100,
        "r11": 1 << 34,
        "r12": 0x112233443f800000,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_masked_sse_exception_commits_result_and_status = \
    require_registers(
        "ia32_masked_sse_exception_commits_result_and_status", [
            *ia32_environment_bundles(0x700, 0x10),
            # MXCSR reset masks all six numeric exceptions.
            (0x10, *movl_mlx(3, 0x1f80 << 32)),
            (0x20, 0x00, mov_m_gr_ar(3, 21), nop_i(), nop_i()),
            (0x30, *movl_mlx(4, ((1 << 9) | (1 << 10)) << 32)),
            (0x40, 0x00, mov_m_gr_ar(4, 27), nop_i(), nop_i()),
            (0x50, *movl_mlx(5, 0x112233443f800000)),
            (0x60, 0x00, setf_sig(16, 5), nop_i(), nop_i()),
            (0x70, 0x00, setf_sig(18, 0), nop_i(), nop_i()),
            (0x80, *movl_mlx(2, IA64_PSR_IC)),
            (0x90, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
            (0xb0, *movl_mlx(8, 0x100)),
            (0xc0, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0xd0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex(
                "f3 0f 5e c1 "  # divss xmm0,xmm1
                "0f b8 00 02")),  # jmpe 0x200
            (0x200, 0x00, getf_sig(8, 16), nop_i(), nop_i()),
            (0x210, 0x00, mov_m_ar_gr(9, 28), nop_i(), nop_i()),
            (0x220, 0x10, nop_m(), nop_i(), br_cond(0x220, 0x220)),
        ], {
            "ip": 0x220,
            "r8": 0x112233447f800000,
            "r9": 1 << 34,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_unmasked_sse_exception_is_masked_without_cflg_mmxex = \
    require_registers(
        "ia32_unmasked_sse_exception_is_masked_without_cflg_mmxex", [
            *ia32_environment_bundles(0x700, 0x10),
            # MXCSR unmasks divide-by-zero, but CFLG.mmxex remains clear.
            (0x10, *movl_mlx(3, 0x1d80 << 32)),
            (0x20, 0x00, mov_m_gr_ar(3, 21), nop_i(), nop_i()),
            (0x30, *movl_mlx(4, (1 << 9) << 32)),
            (0x40, 0x00, mov_m_gr_ar(4, 27), nop_i(), nop_i()),
            (0x50, *movl_mlx(5, 0x112233443f800000)),
            (0x60, 0x00, setf_sig(16, 5), nop_i(), nop_i()),
            (0x70, 0x00, setf_sig(18, 0), nop_i(), nop_i()),
            (0x80, *movl_mlx(2, IA64_PSR_IC)),
            (0x90, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
            (0xb0, *movl_mlx(8, 0x100)),
            (0xc0, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0xd0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex(
                "f3 0f 5e c1 "  # divss xmm0,xmm1
                "0f b8 00 02")),  # jmpe 0x200
            (0x200, 0x00, getf_sig(8, 16), nop_i(), nop_i()),
            (0x210, 0x00, mov_m_ar_gr(9, 28), nop_i(), nop_i()),
            (0x220, 0x10, nop_m(), nop_i(), br_cond(0x220, 0x220)),
        ], {
            "ip": 0x220,
            "r8": 0x112233447f800000,
            "r9": 1 << 34,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_lock_check_allows_aligned_writeback_xchg = require_registers(
    "ia32_lock_check_allows_aligned_writeback_xchg", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_DCR_LC)),
        (0x20, 0x00, mov_m_gr_cr(2, 0), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, IA64_PSR_IC)),
        (0x40, 0x00, mov_gr_psr_full(3), nop_i(), nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, *movl_mlx(8, 0x11223344)),
        (0x70, *movl_mlx(6, 0x100)),
        (0x80, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 87 06 08 02 "  # xchg eax,dword ptr [0x208]
            "0f b8 00 03")),   # jmpe 0x300
        ia32_bundle(0x200, bytes.fromhex(
            "00 00 00 00 00 00 00 00 78 56 34 12 00 00 00 00")),
        (0x300, 0x10, nop_m(), nop_i(), br_cond(0x300, 0x300)),
    ], {
        "ip": 0x300,
        "r1": 0x109,
        "r8": 0x12345678,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_lock_intercept_on_8byte_boundary_crossing = require_registers(
    "ia32_lock_intercept_on_8byte_boundary_crossing", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_DCR_LC)),
        (0x20, 0x00, mov_m_gr_cr(2, 0), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, IA64_PSR_IC)),
        (0x40, 0x00, mov_gr_psr_full(3), nop_i(), nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, *movl_mlx(6, 0x100)),
        (0x70, 0x00, nop_m(), mov_br_gr(7, 6), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 87 06 07 02")),  # xchg eax,dword ptr [0x207]
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 20), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                 IA64_IA32_INTERCEPT_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
        "r8": 0x100,
        "r9": 4 << 16,
        "r10": 0x207,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_invalid_csd_faults_at_target_fetch = require_registers(
    "ia32_invalid_csd_faults_at_target_fetch", [
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, b"\x90"),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x100,
        "r9": 13 << 16,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10, cpu="madison")

test_ia32_instruction_crossing_cs_limit_faults = require_registers(
    "ia32_instruction_crossing_cs_limit_faults", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=0x09b0010000000000),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("66 90")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x100,
        "r9": 13 << 16,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_ds_operand_crossing_limit_faults = require_registers(
    "ia32_ds_operand_crossing_limit_faults", [
        *ia32_environment_bundles(
            0x700, 0x10, dsd=0x0930020200000000),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 a1 01 02 00 00")),  # mov eax,dword ptr [0x201]
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x100,
        "r9": 13 << 16,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_read_only_ds_rejects_store = require_registers(
    "ia32_read_only_ds_rejects_store", [
        *ia32_environment_bundles(
            0x700, 0x10, dsd=0x0910ffff00000000),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 a3 00 02 00 00")),  # mov dword ptr [0x200],eax
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x100,
        "r9": 13 << 16,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_ss_dpl_mismatch_faults_push = require_registers(
    "ia32_ss_dpl_mismatch_faults_push", [
        *ia32_environment_bundles(
            0x700, 0x10, ssd=0x0f30ffff00000000),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, b"\x50"),  # push ax
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x100,
        "r9": 12 << 16,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_x87_operand_crossing_ds_limit_faults = require_registers(
    "ia32_x87_operand_crossing_ds_limit_faults", [
        *ia32_environment_bundles(
            0x700, 0x10, dsd=0x0930020500000000),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "db 2e 00 02")),  # fld tbyte ptr [0x200]
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 0x100,
        "r9": 13 << 16,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_fxsave_checks_entire_512_byte_segment_operand = \
    require_registers(
        "ia32_fxsave_checks_entire_512_byte_segment_operand", [
            *ia32_environment_bundles(
                0x700, 0x10,
                csd=IA32_TEST_CSD | (1 << 62),
                dsd=0x0930030300000000),
            (0x10, *movl_mlx(2, IA64_PSR_IC)),
            (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
            (0x40, *movl_mlx(8, 0x100)),
            (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex(
                "0f ae 05 00 03 00 00 "  # fxsave [0x300]
                "0f b8 00 02 00 00")),   # jmpe 0x200 if no #GP
            (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
            (IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 17), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 22), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                     IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        ], {
            "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
            "r8": 0x100,
            "r9": 13 << 16,
            "r10": 0x100,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_bound_checks_second_element_against_segment_limit = \
    require_registers(
        "ia32_bound_checks_second_element_against_segment_limit", [
            *ia32_environment_bundles(
                0x700, 0x10, dsd=0x0930030100000000),
            (0x10, *movl_mlx(2, IA64_PSR_IC)),
            (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
            (0x40, *movl_mlx(8, 0x100)),
            (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex(
                "b8 05 00 "       # mov ax,5
                "62 06 00 03 "    # upper word crosses DS.limit
                "0f b8 00 02")),  # jmpe 0x200 if no #GP
            (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
            ia32_bundle(0x300, bytes.fromhex("00 00 0a 00")),
            (IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 17), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 22), nop_i(), nop_i()),
            (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                     IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        ], {
            "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
            "r8": 0x103,
            "r9": 13 << 16,
            "r10": 0x103,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_sti_system_flag_intercept_is_post_instruction = \
    require_registers(
        "ia32_sti_system_flag_intercept_is_post_instruction", [
            *ia32_environment_bundles(0x700, 0x10),
            (0x10, *movl_mlx(3, 1 << 8)),
            (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
            (0x30, *movl_mlx(2, IA64_PSR_IC)),
            (0x40, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
            (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
            (0x60, *movl_mlx(8, 0x100)),
            (0x70, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0x80, 0x10, nop_m(), nop_i(),
             br_indirect(7, btype=1)),
            ia32_bundle(0x100, b"\xfb"),  # sti
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 17), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 24), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x00,
             mov_m_cr_gr(11, 22), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x40,
                     IA64_IA32_INTERCEPT_VECTOR + 0x40)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x40,
            "r8": 0x101,
            "r9": 0x24000,
            "r10": 2,
            "r11": 0x100,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_int3_clears_rf_and_psr_id_after_completion = require_registers(
    "ia32_int3_clears_rf_and_psr_id_after_completion", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(3, (1 << 16) | 2)),
        (0x20, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0x30, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IS | (1 << 37))),
        (0x40, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x50, 2, 3),
        ia32_bundle(0x100, bytes.fromhex("cc")),  # int3
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_ar_gr(11, 24), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         mov_m_cr_gr(12, 16), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x02,
         nop_m(), extr_u(12, 12, 37, 1), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x60, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x60,
                 IA64_IA32_EXCEPTION_VECTOR + 0x60)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x60,
        "r8": 0x101,
        "r9": 0x100,
        "r10": 3 << 16,
        "r11": 2,
        "r12": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_br_ia_preserves_rf_and_psr_id_until_target_completes = \
    require_registers(
        "br_ia_preserves_rf_and_psr_id_until_target_completes", [
            *ia32_environment_bundles(0x700, 0x10),
            (0x10, *movl_mlx(3, (1 << 16) | 2)),
            (0x20, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
            (0x30, *movl_mlx(4, 0x200)),
            (0x40, 0x00, nop_m(), mov_br_gr(7, 4), nop_i()),
            # Only rfi can restore PSR.id.  Make br.ia the first restart
            # instruction so ordinary IA-64 completion cannot clear it.
            (0x50, *movl_mlx(2, IA64_PSR_IC | (1 << 37))),
            (0x60, *movl_mlx(3, 0x100)),
            *rfi_to_gr(0x70, 2, 3),
            (0x100, 0x16, br_indirect(7, btype=1), nop_b(), nop_b()),
            ia32_bundle(0x200, bytes.fromhex("0f 0b")),  # UD2 intercept
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_cr_gr(8, 16), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x02,
             mov_m_ar_gr(10, 24), extr_u(9, 8, 37, 1), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x20,
                     IA64_IA32_INTERCEPT_VECTOR + 0x20)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x20,
            "r9": 1,
            "r10": (1 << 16) | 2,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_br_ia_unimplemented_target_preserves_64bit_iip = require_registers(
    "br_ia_unimplemented_target_preserves_64bit_iip", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_TB)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, (1 << IA64_IMPL_PA_BITS) | 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 16), nop_i(), nop_i()),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x40, 0x02,
         nop_m(), extr_u(12, 11, 34, 1), nop_i()),
        (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
                 IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50)),
    ], {
        "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
        "r8": (1 << IA64_IMPL_PA_BITS) | 0x100,
        "r9": 0x60,
        "r10": IA64_ISR_CODE_UI | IA64_ISR_CODE_TB |
               (2 << IA64_ISR_EI_SHIFT),
        "r12": 1,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_br_ia_taken_branch_trap_precedes_single_step = require_registers(
    "br_ia_taken_branch_trap_precedes_single_step", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_TB | IA64_PSR_SS)),
        (0x40, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x50, 2, 3),
        (0x80, 0x16, br_indirect(7, btype=1), nop_b(), nop_b()),
        (IA64_TAKEN_BRANCH_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_TAKEN_BRANCH_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_TAKEN_BRANCH_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_TAKEN_BRANCH_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 16), nop_i(), nop_i()),
        (IA64_TAKEN_BRANCH_VECTOR + 0x40, 0x02,
         nop_m(), extr_u(12, 11, 34, 1), nop_i()),
        (IA64_TAKEN_BRANCH_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_TAKEN_BRANCH_VECTOR + 0x50,
                 IA64_TAKEN_BRANCH_VECTOR + 0x50)),
    ], {
        "ip": IA64_TAKEN_BRANCH_VECTOR + 0x50,
        "r8": 0x100,
        "r9": 0x80,
        "r10": IA64_ISR_CODE_TB | IA64_ISR_CODE_SS,
        "r12": 1,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

def _native_completion_trap_handler(vector):
    """Capture IIP, IIPA, ISR and the IPSR ri and cpl fields of a trap."""
    return [
        (vector, 0x00, mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (vector + 0x10, 0x00, mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (vector + 0x20, 0x00, mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (vector + 0x30, 0x00, mov_m_cr_gr(11, 16), nop_i(), nop_i()),
        (vector + 0x40, 0x02, nop_m(), extr_u(12, 11, 41, 2),
         extr_u(13, 11, 32, 2)),
        (vector + 0x50, 0x10, nop_m(), nop_i(),
         br_cond(vector + 0x50, vector + 0x50)),
    ]


# Single Step traps after every instruction that completes, a nullified one
# included (SDM Vol. 2 Table 5-6: the trap is not shaded).  IIP and IPSR.ri
# name the next instruction, IIPA and ISR.ei the trapping one (7.1).
test_native_single_step_traps_predicated_off_instruction = require_registers(
    "native_single_step_traps_predicated_off_instruction", [
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_SS)),
        (0x20, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x30, 2, 3),
        # PR1 is zero.
        (0x80, 0x00, nop_m() | 1, nop_i(), nop_i()),
        *_native_completion_trap_handler(IA64_SINGLE_STEP_VECTOR),
    ], {
        "ip": IA64_SINGLE_STEP_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_SINGLE_STEP,
        "r8": 0x80,
        "r9": 0x80,
        "r10": IA64_ISR_CODE_SS,
        "r12": 1,
        "r13": 0,
    }, entry=0x10)

# Concurrent traps: the highest one is taken and ISR.code has a bit for each
# (SDM Vol. 2 5.5.2 step 8, Table 8-3).
test_native_taken_branch_precedes_single_step = require_registers(
    "native_taken_branch_precedes_single_step", [
        (0x10, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_TB | IA64_PSR_SS | (2 << 41))),
        (0x20, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x30, 2, 3),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x100)),
        *_native_completion_trap_handler(IA64_TAKEN_BRANCH_VECTOR),
    ], {
        "ip": IA64_TAKEN_BRANCH_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_TAKEN_BRANCH,
        "r8": 0x100,
        "r9": 0x80,
        "r10": (IA64_ISR_CODE_TB | IA64_ISR_CODE_SS |
                (2 << IA64_ISR_EI_SHIFT)),
        "r12": 0,
        "r13": 0,
    }, entry=0x10)

# A not-taken branch raises no Taken Branch trap; the next taken one does,
# without the ss bit when PSR.ss is 0.
test_native_taken_branch_trap_skips_not_taken_branch = require_registers(
    "native_taken_branch_trap_skips_not_taken_branch", [
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_TB)),
        (0x20, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x30, 2, 3),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x200, qp=1)),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x100)),
        *_native_completion_trap_handler(IA64_TAKEN_BRANCH_VECTOR),
    ], {
        "ip": IA64_TAKEN_BRANCH_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_TAKEN_BRANCH,
        "r8": 0x100,
        "r9": 0x90,
        "r10": IA64_ISR_CODE_TB | (2 << IA64_ISR_EI_SHIFT),
        "r12": 0,
        "r13": 0,
    }, entry=0x10)

# An Unimplemented Instruction Address trap is a trap of the branch, taken
# with its other traps on the Lower-Privilege Transfer vector (SDM Vol. 2
# 4.3.3, Table 5-6, Table 8-3). IIP holds the implemented address bits, as
# PAL_PROC_GET_FEATURES bit 38 = 0 gives.
test_native_uia_trap_precedes_taken_branch_and_single_step = require_registers(
    "native_uia_trap_precedes_taken_branch_and_single_step", [
        (0x10, *movl_mlx(4, (1 << IA64_IMPL_PA_BITS) | 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 4), nop_i()),
        (0x30, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_TB | IA64_PSR_SS | (2 << 41))),
        (0x40, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x50, 2, 3),
        (0x80, 0x10, nop_m(), nop_i(), br_indirect(7)),
        *_native_completion_trap_handler(IA64_LOWER_PRIV_TRANSFER_VECTOR),
    ], {
        "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_UNIMPL_INST_ADDR,
        "r8": 0x100,
        "r9": 0x80,
        "r10": (IA64_ISR_CODE_UI | IA64_ISR_CODE_TB | IA64_ISR_CODE_SS |
                (2 << IA64_ISR_EI_SHIFT)),
        "r12": 0,
        "r13": 0,
    }, entry=0x10)

# The last instruction of the bundle at the upper edge of the implemented
# addresses takes the trap in slot 2, with its other traps (SDM Vol. 2 4.3.3).
# Merced implements 51 bits of the region offset.
def _uia_trap_past_the_edge(name, bundle, psr=0, code=0):
    edge = (1 << 50) - 0x10
    handler = 0x10000 + IA64_LOWER_PRIV_TRANSFER_VECTOR
    return require_registers(name, [
        (0x10, *movl_mlx(18, 0x10000 | DTR_PTE_WB)),
        (0x20, 0x00, mov_m_gr_cr(0, 20), adds(21, 16 << 2, 0), nop_i()),
        (0x30, 0x00, mov_m_gr_cr(21, 21), adds(10, 5, 0), nop_i()),
        (0x40, 0x00, itr_i(10, 18), adds(10, 6, 0), nop_i()),
        (0x50, *movl_mlx(19, (1 << 50) - 0x10000)),
        (0x60, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x70, 0x00, itr_i(10, 18), nop_i(), nop_i()),
        (0x80, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IT | psr)),
        (0x90, *movl_mlx(3, edge)),
        *rfi_to_gr(0xa0, 2, 3),
        (0x1fff0, *bundle),
        *_native_completion_trap_handler(handler),
    ], {
        "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_UNIMPL_INST_ADDR,
        "r8": (1 << 61) - (1 << 50),
        "r9": edge,
        "r10": IA64_ISR_CODE_UI | code | (2 << IA64_ISR_EI_SHIFT),
        "r12": 0,
        "r13": 0,
    }, entry=0x10, cpu="merced")


test_uia_trap_past_the_edge_slot2 = _uia_trap_past_the_edge(
    "uia_trap_past_the_edge_slot2",
    (0x00, nop_m(), nop_i(), adds(14, 1, 0)))

test_uia_trap_past_the_edge_empty_slot2 = _uia_trap_past_the_edge(
    "uia_trap_past_the_edge_empty_slot2",
    (0x00, adds(14, 1, 0), nop_i(), nop_i()))

test_uia_trap_past_the_edge_mlx = _uia_trap_past_the_edge(
    "uia_trap_past_the_edge_mlx", movl_mlx(14, 1))

test_uia_trap_past_the_edge_single_step = _uia_trap_past_the_edge(
    "uia_trap_past_the_edge_single_step", movl_mlx(14, 1),
    IA64_PSR_SS | (1 << 41), IA64_ISR_CODE_SS)

test_brl_to_unimplemented_address_traps_in_slot2 = require_registers(
    "brl_to_unimplemented_address_traps_in_slot2", [
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x30, 2, 3),
        (0x80, *brl_cond_mlx(0x80, (1 << IA64_IMPL_PA_BITS) | 0x200)),
        *_native_completion_trap_handler(IA64_LOWER_PRIV_TRANSFER_VECTOR),
    ], {
        "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_UNIMPL_INST_ADDR,
        "r8": 0x200,
        "r9": 0x80,
        "r10": IA64_ISR_CODE_UI | (2 << IA64_ISR_EI_SHIFT),
        "r12": 0,
        "r13": 0,
    }, entry=0x10)

# An rfi to an unimplemented address takes the trap itself; IPSR.ri is the
# restored slot.
test_rfi_to_unimplemented_address_traps_on_rfi = require_registers(
    "rfi_to_unimplemented_address_traps_on_rfi", [
        (0x10, *movl_mlx(2, IA64_PSR_IC | (1 << 41))),
        (0x20, *movl_mlx(3, (1 << IA64_IMPL_PA_BITS) | 0x200)),
        *rfi_to_gr(0x30, 2, 3),
        *_native_completion_trap_handler(IA64_LOWER_PRIV_TRANSFER_VECTOR),
    ], {
        "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_UNIMPL_INST_ADDR,
        "r8": 0x200,
        "r10": IA64_ISR_CODE_UI | (2 << IA64_ISR_EI_SHIFT),
        "r12": 1,
        "r13": 0,
    }, entry=0x10)

# A br.ret that lowers the privilege level with PSR.lp = 1 takes a
# Lower-Privilege Transfer trap at the target (SDM Vol. 2 7.1, vector 0x5e00).
test_br_ret_lower_privilege_transfer_trap = require_registers(
    "br_ret_lower_privilege_transfer_trap", [
        (0x10, *movl_mlx(4, 3 << 62)),
        (0x20, *movl_mlx(5, 0x100)),
        (0x30, 0x00, nop_m(), mov_m_gr_ar(4, 64), mov_br_gr(7, 5)),
        (0x40, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_LP | (2 << 41))),
        (0x50, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x60, 2, 3),
        (0x80, 0x10, nop_m(), nop_i(), br_ret(7)),
        *_native_completion_trap_handler(IA64_LOWER_PRIV_TRANSFER_VECTOR),
    ], {
        "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
        "exception": IA64_EXCP_NONE,
        "fault_code": IA64_EXCP_LOWER_PRIV_TRANSFER,
        "r8": 0x100,
        "r9": 0x80,
        "r10": IA64_ISR_CODE_LP | (2 << IA64_ISR_EI_SHIFT),
        "r12": 0,
        "r13": 3,
    }, entry=0x10)

test_br_ret_lower_privilege_precedes_taken_branch_and_single_step = \
    require_registers(
        "br_ret_lower_privilege_precedes_taken_branch_and_single_step", [
            (0x10, *movl_mlx(4, 3 << 62)),
            (0x20, *movl_mlx(5, 0x100)),
            (0x30, 0x00, nop_m(), mov_m_gr_ar(4, 64),
             mov_br_gr(7, 5)),
            (0x40, *movl_mlx(
                2, IA64_PSR_IC | IA64_PSR_LP | IA64_PSR_TB |
                   IA64_PSR_SS | (2 << 41))),
            (0x50, *movl_mlx(3, 0x80)),
            *rfi_to_gr(0x60, 2, 3),
            (0x80, 0x10, nop_m(), nop_i(), br_ret(7)),
            *_native_completion_trap_handler(
                IA64_LOWER_PRIV_TRANSFER_VECTOR),
        ], {
            "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
            "exception": IA64_EXCP_NONE,
            "fault_code": IA64_EXCP_LOWER_PRIV_TRANSFER,
            "r8": 0x100,
            "r9": 0x80,
            "r10": (IA64_ISR_CODE_LP | IA64_ISR_CODE_TB |
                    IA64_ISR_CODE_SS | (2 << IA64_ISR_EI_SHIFT)),
            "r12": 0,
            "r13": 3,
        }, entry=0x10)

# rfi raises no Single Step trap (Single Step Trap vector description): the
# rfi in slot 2 of 0x80 returns to itself with PSR.ss set and never traps.
test_native_single_step_not_taken_on_rfi = require_registers(
    "native_single_step_not_taken_on_rfi", [
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_SS | (2 << 41))),
        (0x20, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x30, 2, 3),
        (0x80, 0x11, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_br_ia_single_step_trap = require_registers(
    "br_ia_single_step_trap", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_SS)),
        (0x40, *movl_mlx(3, 0x80)),
        *rfi_to_gr(0x50, 2, 3),
        (0x80, 0x16, br_indirect(7, btype=1), nop_b(), nop_b()),
        (IA64_SINGLE_STEP_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_SINGLE_STEP_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 22), nop_i(), nop_i()),
        (IA64_SINGLE_STEP_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 17), nop_i(), nop_i()),
        (IA64_SINGLE_STEP_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 16), nop_i(), nop_i()),
        (IA64_SINGLE_STEP_VECTOR + 0x40, 0x02,
         nop_m(), extr_u(12, 11, 34, 1), nop_i()),
        (IA64_SINGLE_STEP_VECTOR + 0x50, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_SINGLE_STEP_VECTOR + 0x50,
                 IA64_SINGLE_STEP_VECTOR + 0x50)),
    ], {
        "ip": IA64_SINGLE_STEP_VECTOR + 0x50,
        "r8": 0x100,
        "r9": 0x80,
        "r10": IA64_ISR_CODE_SS,
        "r12": 1,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_rfi_to_ia32_clears_fault_suppression_but_preserves_psr_id = \
    require_registers(
        "rfi_to_ia32_clears_fault_suppression_but_preserves_psr_id", [
            *ia32_environment_bundles(0x700, 0x10),
            # id remains until one IA-32 instruction completes; da/dd/ed/ia
            # are cleared before the target instruction begins.
            (0x10, *movl_mlx(
                2, IA64_PSR_IC | IA64_PSR_IS |
                    (1 << 37) | (1 << 38) | (1 << 39) |
                    (1 << 43) | (1 << 45))),
            (0x20, *movl_mlx(3, 0x100)),
            *rfi_to_gr(0x30, 2, 3),
            ia32_bundle(0x100, bytes.fromhex("0f 0b")),  # UD2 intercept
            (IA64_IA32_INTERCEPT_VECTOR, 0x00,
             mov_m_cr_gr(8, 16), nop_i(), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x02,
             nop_m(), extr_u(9, 8, 37, 1), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x02,
             nop_m(), extr_u(10, 8, 38, 2), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x02,
             nop_m(), extr_u(11, 8, 43, 1), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x40, 0x02,
             nop_m(), extr_u(12, 8, 45, 1), nop_i()),
            (IA64_IA32_INTERCEPT_VECTOR + 0x50, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x50,
                     IA64_IA32_INTERCEPT_VECTOR + 0x50)),
        ], {
            "ip": IA64_IA32_INTERCEPT_VECTOR + 0x50,
            "r9": 1,
            "r10": 0,
            "r11": 0,
            "r12": 0,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_rfi_to_ia32_unimplemented_target_preserves_64bit_iip = \
    require_registers(
        "rfi_to_ia32_unimplemented_target_preserves_64bit_iip", [
            *ia32_environment_bundles(0x700, 0x10),
            (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS)),
            (0x20, *movl_mlx(
                3, (1 << IA64_IMPL_PA_BITS) | 0x100)),
            *rfi_to_gr(0x30, 2, 3),
            (IA64_LOWER_PRIV_TRANSFER_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 22), nop_i(), nop_i()),
            (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 17), nop_i(), nop_i()),
            (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x30, 0x00,
             mov_m_cr_gr(11, 16), nop_i(), nop_i()),
            (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x40, 0x02,
             nop_m(), extr_u(12, 11, 34, 1), nop_i()),
            (IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50, 0x10,
             nop_m(), nop_i(),
             br_cond(IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
                     IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50)),
        ], {
            "ip": IA64_LOWER_PRIV_TRANSFER_VECTOR + 0x50,
            "r8": (1 << IA64_IMPL_PA_BITS) | 0x100,
            "r9": 0x40,
            "r10": IA64_ISR_CODE_UI | (2 << IA64_ISR_EI_SHIFT),
            "r12": 1,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_taken_branch_clears_rf_and_psr_id = require_registers(
    "ia32_taken_branch_clears_rf_and_psr_id", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(3, (1 << 16) | 2)),
        (0x20, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0x30, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IS | (1 << 37))),
        (0x40, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x50, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "eb 02 "       # jmp 0x104
            "90 90 "       # skipped
            "0f 0b")),     # ud2 -> instruction intercept
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_ar_gr(8, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 16), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         nop_m(), extr_u(9, 9, 37, 1), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x30,
                 IA64_IA32_INTERCEPT_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x30,
        "r8": 2,
        "r9": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_not_taken_branch_clears_rf_and_psr_id = require_registers(
    "ia32_not_taken_branch_clears_rf_and_psr_id", [
        *ia32_environment_bundles(0x700, 0x10),
        # Break on the instruction following a non-taken JNZ.  Both RF and
        # PSR.id suppress the first fetch and must be cleared when JNZ
        # completes, so the following NOP raises an instruction debug fault.
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x102)),
        (0x30, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x50, *movl_mlx(5, 0x81000000ffffffff)),
        (0x60, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x80, *movl_mlx(3, (1 << 16) | (1 << 6) | 2)),
        (0x90, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0xa0, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_DB | (1 << 37))),
        (0xb0, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0xc0, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "75 02 "       # JNZ is not taken because ZF=1
            "90 90 "       # breakpoint at the first NOP
            "0f 0b")),     # fallback instruction intercept
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_ar_gr(8, 24), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 16), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x02,
         nop_m(), extr_u(9, 9, 37, 1), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(10, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x50, 0x00,
         mov_m_cr_gr(12, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x60, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x60,
                 IA64_IA32_EXCEPTION_VECTOR + 0x60)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x60,
        "r8": (1 << 6) | 2,
        "r9": 0,
        "r10": 0x102,
        "r11": 0x102,
        "r12": (1 << 32) | (1 << 16),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_dfh_faults_first_target_instruction = require_registers(
    "ia32_dfh_faults_first_target_instruction", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DFH)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, b"\x90"),
        (IA64_DISABLED_FP_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 24), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_DISABLED_FP_VECTOR + 0x40,
                 IA64_DISABLED_FP_VECTOR + 0x40)),
    ], {
        "ip": IA64_DISABLED_FP_VECTOR + 0x40,
        "r8": 0x100,
        "r9": 2,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_dfl_faults_first_x87_instruction = require_registers(
    "ia32_dfl_faults_first_x87_instruction", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DFL)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 34 12 "  # mov ax,0x1234
            "d9 e8")),   # fld1
        (IA64_DISABLED_FP_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 24), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_DISABLED_FP_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_DISABLED_FP_VECTOR + 0x40,
                 IA64_DISABLED_FP_VECTOR + 0x40)),
    ], {
        "ip": IA64_DISABLED_FP_VECTOR + 0x40,
        "r8": 0x103,
        "r9": 1,
        "r11": 0x103,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_psr_ac_unaligned_dword_sets_ifa = require_registers(
    "ia32_psr_ac_unaligned_dword_sets_ifa", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_AC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("66 a1 01 02 00 00")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 20), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                 IA64_IA32_EXCEPTION_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
        "r8": 0x100,
        "r9": 17 << 16,
        "r10": 0x201,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_psr_ac_unaligned_xchg_sets_ifa = require_registers(
    "ia32_psr_ac_unaligned_xchg_sets_ifa", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_AC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 87 06 01 02")),  # xchg eax,dword ptr [0x201]
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 20), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                 IA64_IA32_EXCEPTION_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
        "r8": 0x100,
        "r9": 17 << 16,
        "r10": 0x201,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_vip_vif_code_fetch_faults_before_instruction = require_registers(
    "ia32_vip_vif_code_fetch_faults_before_instruction", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(3, (1 << 0) | (1 << 33))),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, (1 << 19) | (1 << 20) | 2)),
        (0x40, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0x50, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_CPL3)),
        (0x60, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x70, 2, 3),
        ia32_bundle(0x100, b"\x90"),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x30,
                 IA64_IA32_EXCEPTION_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x30,
        "r8": 13 << 16,
        "r9": 0x100,
        "r10": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_vip_vif_precedes_start_page_instruction_tlb_fault = \
    require_registers(
        "ia32_vip_vif_precedes_start_page_instruction_tlb_fault", [
            *ia32_environment_bundles(
                0x900, 0x10,
                csd=IA32_TEST_CSD | (0xf << 48) |
                    (1 << 62) | (1 << 63)),
            # Enable protected-mode virtual interrupts with VIP and VIF set.
            (0x10, *movl_mlx(3, (1 << 0) | (1 << 33))),
            (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
            (0x30, *movl_mlx(3, (1 << 19) | (1 << 20) | 2)),
            (0x40, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
            # Map a 64 KiB IVT window, leaving the IA-32 target unmapped.
            (0x50, *movl_mlx(18, 0x20000 | DTR_PTE_WB)),
            (0x60, *movl_mlx(19, 0x20000)),
            (0x70, 0x00, mov_m_gr_cr(19, 20),
             adds(21, 16 << 2, 0), nop_i()),
            (0x80, 0x00, mov_m_gr_cr(21, 21),
             adds(10, 5, 0), nop_i()),
            (0x90, 0x00, itr_i(10, 18), nop_i(), nop_i()),
            (0xa0, 0x00, srlz_i(), nop_i(), nop_i()),
            (0xb0, *movl_mlx(4, 0x20000)),
            (0xc0, 0x00, mov_m_gr_cr(4, 2), nop_i(), nop_i()),
            (0xd0, *movl_mlx(
                2, IA64_PSR_IC | IA64_PSR_IT | IA64_PSR_IS |
                    IA64_PSR_CPL3)),
            (0xe0, *movl_mlx(3, 0x300123)),
            *rfi_to_gr(0xf0, 2, 3),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR, 0x00,
             mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
             mov_m_cr_gr(9, 17), nop_i(), nop_i()),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
             mov_m_cr_gr(10, 22), nop_i(), nop_i()),
            (0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x10,
             nop_m(), nop_i(),
             br_cond(0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30,
                     0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30)),
        ], {
            "ip": 0x20000 + IA64_IA32_EXCEPTION_VECTOR + 0x30,
            "r8": 0x300123,
            "r9": 13 << 16,
            "r10": 0x300123,
            "exception": IA64_EXCP_NONE,
        }, entry=0x900, cpu="madison")

test_rfi_to_ia32_taken_branch_trap_records_byte_ips = require_registers(
    "rfi_to_ia32_taken_branch_trap_records_byte_ips",
    [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_TB)),
        (0x20, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x30, 2, 3),
        ia32_bundle(0x100, bytes.fromhex("eb 02")),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x00,
         mov_m_cr_gr(10, 24), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(11, 22), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x40, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x40,
                 IA64_IA32_EXCEPTION_VECTOR + 0x40)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x40,
        "r8": 0x104,
        "r9": 0x10004,
        "r11": 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_rfi_montecito_native_ia32_disabled_fault = require_registers(
    "rfi_montecito_native_ia32_disabled_fault", [
        (0x10, *movl_mlx(2, IA64_PSR_IS)),
        (0x20, *movl_mlx(3, 0x1234567800000045)),
        (0x30, 0x00, mov_m_gr_cr(2, 16), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(3, 19), nop_i(), nop_i()),
        (0x50, *movl_mlx(4, IA64_PSR_IC)),
        (0x60, 0x00, mov_gr_psr_full(4), nop_i(), nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, 0x11, nop_m(), nop_i(), rfi_b()),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(9, 17), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20,
                 IA64_GENERAL_VECTOR + 0x20)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x20,
        "r8": 0x80,
        "r9": 0x40 | (2 << IA64_ISR_EI_SHIFT),
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_rfi_montecito_uncollected_transition_preserves_target = \
    require_registers(
        "rfi_montecito_uncollected_transition_preserves_target", [
            (0x10, *movl_mlx(5, 0x10000)),
            (0x20, 0x00, mov_m_gr_cr(5, 2), nop_i(), nop_i()),
            (0x30, *movl_mlx(2, IA64_PSR_IS)),
            (0x40, *movl_mlx(3, 0x1234567800000045)),
            (0x50, 0x00, mov_m_gr_cr(2, 16), nop_i(), nop_i()),
            (0x60, 0x00, mov_m_gr_cr(3, 19), nop_i(), nop_i()),
            (0x70, 0x11, nop_m(), nop_i(), rfi_b()),
            (0x15400, 0x00, mov_m_cr_gr(8, 19), nop_i(), nop_i()),
            (0x15410, 0x00, mov_m_cr_gr(9, 16), nop_i(), nop_i()),
            (0x15420, 0x00, mov_m_cr_gr(10, 17), nop_i(), nop_i()),
            (0x15430, 0x10, nop_m(), nop_i(), br_cond(0x15430, 0x15430)),
        ], {
            "ip": 0x15430,
            "r8": 0x1234567800000045,
            "r9": IA64_PSR_IS,
            "r10": 0x40 | IA64_ISR_NI | (2 << IA64_ISR_EI_SHIFT),
            "fault_code": IA64_EXCP_DISABLED_ISA_TRANSITION,
            "fault_ip": 0x70,
            "exception": IA64_EXCP_NONE,
        }, entry=0x10)


def _unc_disabled_fp_case(name, instruction):
    # SDM Vol 3 fcmp, fclass: with PR[qp] 1 the Disabled FP Register check
    # comes before any predicate write, so p6 and p7 keep their 1s.
    return require_registers(name, [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DFL)),
        (0x20, *movl_mlx(20, 0x100)),
        (0x30, 0x01, adds(21, (1 << 6) | (1 << 7), 0), nop_i(), nop_i()),
        (0x40, 0x01, nop_m(), mov_gr_pr(21, (1 << 6) | (1 << 7)), nop_i()),
        *rfi_to_gr(0x50, 19, 20),
        (0x100, 0x0d, nop_m(), instruction, nop_i()),
        *_native_completion_trap_handler(IA64_DISABLED_FP_VECTOR),
    ], {
        "ip": IA64_DISABLED_FP_VECTOR + 0x50,
        "fault_code": IA64_EXCP_DISABLED_FP,
        "r8": 0x100,
        "p6": 1,
        "p7": 1,
    })


test_fcmp_unc_disabled_fp_preserves_predicates = _unc_disabled_fp_case(
    "fcmp_unc_disabled_fp_preserves_predicates", fcmp(6, 7, 2, 3, unc=True))
test_fclass_unc_disabled_fp_preserves_predicates = _unc_disabled_fp_case(
    "fclass_unc_disabled_fp_preserves_predicates",
    fclass_m(6, 7, 2, 0x1ff, unc=True))
# The qualifier is also the first target: a restart after the fault must
# still find it set.
test_fcmp_unc_qualified_disabled_fp_preserves_predicates = \
    _unc_disabled_fp_case(
        "fcmp_unc_qualified_disabled_fp_preserves_predicates",
        fcmp(6, 7, 2, 3, unc=True, qp=6))
test_fclass_unc_qualified_disabled_fp_preserves_predicates = \
    _unc_disabled_fp_case(
        "fclass_unc_qualified_disabled_fp_preserves_predicates",
        fclass_m(6, 7, 2, 0x1ff, unc=True, qp=6))


# AR.CFLG: bits 63:43 are reserved, and only PL 0 writes it; reads are always
# allowed (SDM Vol 1 Table 3-3 note a; Vol 2 10.3.3.1, Figure 10-3).
test_cflg_reserved_high_field_faults = require_exception(
    "cflg_reserved_high_field_faults", [
        (0x10, *movl_mlx(3, 1 << 43)),
        (0x20, 0x01, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x20)

# CR4 VME, FXSR and XMMEXCPT with CR0 PE, as an IA-64 Windows thread has.
test_cflg_pl0_write_reads_back = require_registers(
    "cflg_pl0_write_reads_back", [
        (0x10, *movl_mlx(3, 0x0000060100000001)),
        (0x20, 0x01, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, 0x01, mov_m_ar_gr(4, 27), nop_i(), nop_i()),
        (0x40, 0x11, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {"ip": 0x40, "r4": 0x0000060100000001}, entry=0x10)

test_cflg_write_requires_privilege = require_registers(
    "cflg_write_requires_privilege", [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, *movl_mlx(20, 0x100)),
        (0x30, *movl_mlx(21, 0x0000060100000001)),
        (0x40, 0x01, mov_m_gr_ar(21, 27), nop_i(), nop_i()),
        *rfi_to_gr(0x50, 19, 20),
        (0x100, 0x01, mov_m_ar_gr(22, 27), nop_i(), nop_i()),
        (0x110, 0x01, mov_m_gr_ar(0, 27), nop_i(), nop_i()),
        *_native_completion_trap_handler(IA64_GENERAL_VECTOR),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x50,
        "fault_code": IA64_EXCP_PRIVILEGED_REG,
        "r8": 0x110,
        "r10": 0x20,
        "r22": 0x0000060100000001,
    })


# mov ar.eflag at PL > 0 leaves IOPL (13:12) and VM (17) unchanged, and IF (9)
# too while PSR.cpl > EFLAG.iopl (SDM Vol 2 Table 10-3).  PL 0 presets
# EFLAG, PL 3 writes VM | IOPL 3 | IF | CF and reads it back.
def _eflag_pl3_case(name, preset, written, expected):
    return require_registers(name, [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, *movl_mlx(20, 0x100)),
        (0x30, *movl_mlx(21, preset)),
        (0x40, 0x01, mov_m_gr_ar(21, 24), nop_i(), nop_i()),
        *rfi_to_gr(0x50, 19, 20),
        (0x100, *movl_mlx(21, written)),
        (0x110, 0x01, mov_m_gr_ar(21, 24), nop_i(), nop_i()),
        (0x120, 0x01, mov_m_ar_gr(22, 24), nop_i(), nop_i()),
        (0x130, 0x11, nop_m(), nop_i(), br_cond(0x130, 0x130)),
    ], {"ip": 0x130, "r22": expected})


test_eflag_pl3_preserves_privileged_fields = _eflag_pl3_case(
    "eflag_pl3_preserves_privileged_fields",
    0, (1 << 17) | (3 << 12) | (1 << 9) | 1, 1)
# IOPL 3 lets PL 3 write IF; IOPL itself still keeps its value.
test_eflag_pl3_iopl3_writes_if = _eflag_pl3_case(
    "eflag_pl3_iopl3_writes_if", 3 << 12, (1 << 9) | 1, (3 << 12) | (1 << 9) | 1)

test_eflag_pl0_writes_privileged_fields = require_registers(
    "eflag_pl0_writes_privileged_fields", [
        (0x10, *movl_mlx(21, (1 << 17) | (3 << 12) | (1 << 9) | 1)),
        (0x20, 0x01, mov_m_gr_ar(21, 24), nop_i(), nop_i()),
        (0x30, 0x01, mov_m_ar_gr(22, 24), nop_i(), nop_i()),
        (0x40, 0x11, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {"ip": 0x40, "r22": (1 << 17) | (3 << 12) | (1 << 9) | 1}, entry=0x10)


# "Traps on the L+X instruction of an MLX set ISR.ei to 2" (SDM Vol 2 ISR.ei).
# rfi enters each MLX at RI 1; IIP and IPSR.ri name the next bundle.
def _single_step_mlx_case(name, body, next_ip, cpu=None, expected=None):
    return require_registers(name, [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_SS | (1 << 41))),
        (0x20, *movl_mlx(20, 0x100)),
        *rfi_to_gr(0x30, 19, 20),
        *body,
        *_native_completion_trap_handler(IA64_SINGLE_STEP_VECTOR),
    ], {
        "ip": IA64_SINGLE_STEP_VECTOR + 0x50,
        "r8": next_ip,
        "r9": 0x100,
        "r10": IA64_ISR_CODE_SS | (2 << IA64_ISR_EI_SHIFT),
        "r12": 0,
        **(expected or {}),
    }, cpu=cpu)


test_single_step_mlx_reports_completed_slot2 = _single_step_mlx_case(
    "single_step_mlx_reports_completed_slot2",
    [(0x100, *movl_mlx(21, 0x123456789abcdef))], 0x110,
    expected={"r21": 0x123456789abcdef})
test_single_step_mlx_reports_completed_slot2_merced = _single_step_mlx_case(
    "single_step_mlx_reports_completed_slot2_merced",
    [(0x100, *movl_mlx(21, 0x123456789abcdef))], 0x110, cpu="merced",
    expected={"r21": 0x123456789abcdef})
test_single_step_long_branch_reports_completed_slot2 = _single_step_mlx_case(
    "single_step_long_branch_reports_completed_slot2",
    [(0x100, *brl_cond_mlx(0x100, 0x200)),
     (0x200, 0x11, nop_m(), nop_i(), br_cond(0x200, 0x200))],
    0x200, cpu="madison")


# rfi into a reserved template at slot 1 or 2: for a fault ISR.ei equals
# IPSR.ri (SDM Vol 2 ISR.ei), so both keep the restart slot.
def _reserved_template_restart_case(name, restart_slot):
    return require_registers(name, [
        (0x10, *movl_mlx(19, IA64_PSR_IC | (restart_slot << 41))),
        (0x20, *movl_mlx(20, 0x100)),
        *rfi_to_gr(0x30, 19, 20),
        (0x100, 0x06, nop_m(), nop_i(), nop_i()),
        *_native_completion_trap_handler(IA64_GENERAL_VECTOR),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x50,
        "fault_code": IA64_EXCP_RESERVED_TEMPLATE,
        "r8": 0x100,
        "r10": ExpectedBits(3 << 41, restart_slot << 41),
        "r12": restart_slot,
    })


test_reserved_template_preserves_restart_slot1 = \
    _reserved_template_restart_case(
        "reserved_template_preserves_restart_slot1", 1)
test_reserved_template_preserves_restart_slot2 = \
    _reserved_template_restart_case(
        "reserved_template_preserves_restart_slot2", 2)

GROUP = 'interrupt'
# CPU 1 sends 2000 IPIs to CPU 0, each after CPU 0 counted the one before,
# while CPU 0 takes a Break fault in a loop with PSR.i set: faults, which are
# delivered without the BQL, and interrupts, which read the IRR under it,
# interleave on CPU 0 while CPU 1 writes that IRR.  A lost IPI hangs CPU 1.
# Each round trip needs both vCPU threads on a host CPU, and each poll stops
# both: beside running guests CPU 1 got through 220 IPIs in 2 s, so the case
# polls less often and waits far longer than a quiet host needs (under 2 s).
_IPI_COUNTER = 0x8000
_IPI_DONE = 0x8008
_IPI_IVA = 0x200000
test_ipis_during_break_faults_all_arrive = require_registers(
    "ipis_during_break_faults_all_arrive", [
        (0x10, *movl_mlx(3, _IPI_IVA)),
        (0x20, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
        (0x30, 0x01, srlz_i(), nop_i(), nop_i()),
        (0x40, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_TPR), nop_i(), nop_i()),
        (0x50, 0x01, srlz_d(), nop_i(), nop_i()),
        (0x60, *movl_mlx(2, (1 << 63) | 0xfee01000)),
        (0x70, 0x01, adds(3, 0xf0, 0), nop_i(), nop_i()),
        (0x80, 0x01, st8(2, 3), nop_i(), nop_i()),  # wake CPU 1
        (0x90, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I | IA64_PSR_BN)),
        (0xa0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0xb0, *movl_mlx(4, _IPI_DONE)),
        (0xc0, 0x01, break_m(0x1234), nop_i(), nop_i()),
        (0xd0, 0x01, ld8(9, 4), nop_i(), nop_i()),
        (0xe0, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 9), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xc0, qp=6)),
        (0x100, 0x10, nop_m(), nop_i(), br_cond(0x100, 0x100)),

        # Break: resume at the next bundle (the break is in slot 0).
        (_IPI_IVA + 0x2c00, 0x01, mov_m_cr_gr(17, 19), nop_i(), nop_i()),
        (_IPI_IVA + 0x2c10, 0x01, adds(17, 16, 17), nop_i(), nop_i()),
        (_IPI_IVA + 0x2c20, 0x01, mov_m_gr_cr(17, 19), nop_i(), nop_i()),
        (_IPI_IVA + 0x2c30, 0x11, nop_m(), nop_i(), rfi_b()),

        # External interrupt: acknowledge, count, EOI.
        (_IPI_IVA + 0x3000, 0x01, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR),
         nop_i(), nop_i()),
        (_IPI_IVA + 0x3010, *movl_mlx(18, _IPI_COUNTER)),
        (_IPI_IVA + 0x3020, 0x01, ld8(19, 18), nop_i(), nop_i()),
        (_IPI_IVA + 0x3030, 0x01, adds(19, 1, 19), nop_i(), nop_i()),
        (_IPI_IVA + 0x3040, 0x01, st8(18, 19), nop_i(), nop_i()),
        (_IPI_IVA + 0x3050, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI),
         nop_i(), nop_i()),
        (_IPI_IVA + 0x3060, 0x01, srlz_d(), nop_i(), nop_i()),
        (_IPI_IVA + 0x3070, 0x11, nop_m(), nop_i(), rfi_b()),

        # CPU 1, woken at the image base.
        (0x100000, *movl_mlx(2, (1 << 63) | 0xfee00000)),
        (0x100010, *movl_mlx(4, _IPI_COUNTER)),
        (0x100020, *movl_mlx(8, _IPI_DONE)),
        (0x100030, 0x01, adds(3, 0x40, 0), adds(5, 2000, 0), adds(6, 1, 0)),
        (0x100040, 0x01, st8(2, 3), nop_i(), nop_i()),
        (0x100050, 0x01, ld8(7, 4), nop_i(), nop_i()),
        (0x100060, 0x01, nop_m(), cmp_ltu_unc(6, 7, 7, 6), nop_i()),
        (0x100070, 0x10, nop_m(), nop_i(),
         br_cond(0x100070, 0x100050, qp=6)),
        (0x100080, 0x01, nop_m(), adds(6, 1, 6), adds(5, -1, 5)),
        (0x100090, 0x01, nop_m(), cmp4_eq_imm(9, 10, 0, 5), nop_i()),
        (0x1000a0, 0x10, nop_m(), nop_i(),
         br_cond(0x1000a0, 0x100040, qp=10)),
        (0x1000b0, 0x01, adds(9, 1, 0), nop_i(), nop_i()),
        (0x1000c0, 0x01, st8(8, 9), nop_i(), nop_i()),
        (0x1000d0, 0x10, nop_m(), nop_i(), br_cond(0x1000d0, 0x1000d0)),
    ], {
        "ip": 0x1000d0,
        "exception": IA64_EXCP_NONE,
        "r5": 0,
        "r6": 2001,
    }, entry=0x10, alat=None, smp="2", state_cpu=1, timeout=60.0,
    poll_max_s=0.250)

# PSR.i enables NMI (vector 2) like any external interrupt; only TPR and the
# in-service priority do not mask it (SDM Vol. 2 rev 1.0 Table 5-7).  A
# self-IPI with delivery mode NMI (100b) pends while PSR.i is 0, with TPR.mmi
# set, and is taken once PSR.i is 1.  The handler counts entries in r25 and
# keeps the IVR vector in r24; r20 holds the count while PSR.i was still 0.
_NMI_IVA = 0x200000
_NMI_HANDLER = [
    (_NMI_IVA + 0x3000, 0x01, mov_m_cr_gr(24, IA64_CR_SAPIC_IVR),
     nop_i(), nop_i()),
    (_NMI_IVA + 0x3010, 0x01, nop_m(), adds(25, 1, 25), nop_i()),
    (_NMI_IVA + 0x3020, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI),
     nop_i(), nop_i()),
    (_NMI_IVA + 0x3030, 0x01, srlz_d(), nop_i(), nop_i()),
    (_NMI_IVA + 0x3040, 0x11, nop_m(), nop_i(), rfi_b()),
]
_NMI_SETUP = [
    (0x10, *movl_mlx(3, _NMI_IVA)),
    (0x20, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
    (0x30, 0x01, srlz_i(), nop_i(), nop_i()),
    (0x40, *movl_mlx(3, IA64_TPR_MMI)),
    (0x50, 0x01, mov_m_gr_cr(3, IA64_CR_SAPIC_TPR), nop_i(), nop_i()),
    (0x60, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_BN)),
    (0x70, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
    (0x80, *movl_mlx(2, (1 << 63) | 0xfee00000)),  # IPI to id 0, eid 0
    (0x90, *movl_mlx(3, 0x400)),
    (0xa0, 0x01, st8(2, 3), nop_i(), nop_i()),
    (0xb0, 0x01, srlz_d(), nop_i(), nop_i()),
]


def _nmi_spin(ip, count):
    return [
        (ip, *movl_mlx(5, count)),
        (ip + 0x10, 0x01, nop_m(), adds(5, -1, 5), nop_i()),
        (ip + 0x20, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 5), nop_i()),
        (ip + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(ip + 0x30, ip + 0x10, qp=7)),
    ]


def _nmi_unmask_tail(ip):
    return [
        (ip, 0x01, nop_m(), adds(20, 0, 25), nop_i()),
        (ip + 0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_BN | IA64_PSR_I)),
        (ip + 0x20, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        *_nmi_spin(ip + 0x30, 1000),
        (ip + 0x70, 0x10, nop_m(), nop_i(), br_cond(ip + 0x70, ip + 0x70)),
    ]


test_nmi_waits_for_psr_i = require_registers(
    "nmi_waits_for_psr_i", [
        *_NMI_SETUP,
        *_nmi_spin(0xc0, 200000),
        *_nmi_unmask_tail(0x100),
        *_NMI_HANDLER,
    ], {
        "ip": 0x170,
        "exception": IA64_EXCP_NONE,
        "r20": 0,
        "r24": 2,
        "r25": 1,
    }, entry=0x10)

# PAL_HALT_LIGHT leaves the halt for any interrupt that TPR leaves unmasked,
# NMI included, whatever PSR.i (SDM Vol. 2 rev 1.0 11.6), and returns to the
# caller; the NMI then waits for PSR.i as above.
test_nmi_wakes_pal_halt_light_with_psr_i_clear = require_registers(
    "nmi_wakes_pal_halt_light_with_psr_i_clear", [
        *_NMI_SETUP,
        (0xc0, *movl_mlx(28, PAL_HALT_LIGHT)),
        (0xd0, 0x10, nop_m(), nop_i(), br_call(0, 0xd0, PAL_PROC_ENTRY)),
        *_nmi_unmask_tail(0xe0),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
        *_NMI_HANDLER,
    ], {
        "ip": 0x150,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r20": 0,
        "r24": 2,
        "r25": 1,
    }, entry=0x10)

# A 4 GiB code segment lets a TB leave out the per-instruction checks
# (ia64_ia32_tb_fast).  These variants rerun debug and disabled-FP cases
# with such a segment: each condition must still select the checked TB.
IA32_FLAT_CSD = IA32_TEST_CSD | (0xf << 48) | (1 << 63)


def _ia32_flat_cs_variant(name, case, csd=IA32_FLAT_CSD):
    bundles = [b for b in case.bundles if b[0] != 0x750]
    return require_registers(name, [*bundles, (0x750, *movl_mlx(31, csd))],
                             dict(case.expected), entry=0x700, cpu="madison")


test_ia32_flat_cs_psr_ss_traps_after_one_instruction = _ia32_flat_cs_variant(
    "ia32_flat_cs_psr_ss_traps_after_one_instruction",
    test_ia32_psr_ss_traps_after_one_instruction_and_resumes,
    IA32_FLAT_CSD | (1 << 62))

test_ia32_flat_cs_eflag_tf_traps_after_one_instruction = \
    _ia32_flat_cs_variant(
        "ia32_flat_cs_eflag_tf_traps_after_one_instruction",
        test_ia32_eflag_tf_traps_after_one_instruction_and_resumes,
        IA32_FLAT_CSD | (1 << 62))

test_ia32_flat_cs_ibr_instruction_breakpoint_fault = _ia32_flat_cs_variant(
    "ia32_flat_cs_ibr_instruction_breakpoint_fault",
    test_ia32_ibr_instruction_breakpoint_fault)

test_ia32_flat_cs_taken_branch_clears_rf_and_psr_id = _ia32_flat_cs_variant(
    "ia32_flat_cs_taken_branch_clears_rf_and_psr_id",
    test_ia32_taken_branch_clears_rf_and_psr_id)

test_ia32_flat_cs_not_taken_branch_clears_rf_and_psr_id = \
    _ia32_flat_cs_variant(
        "ia32_flat_cs_not_taken_branch_clears_rf_and_psr_id",
        test_ia32_not_taken_branch_clears_rf_and_psr_id)

test_ia32_flat_cs_gate_intercept_reports_concurrent_debug_traps = \
    _ia32_flat_cs_variant(
        "ia32_flat_cs_gate_intercept_reports_concurrent_debug_traps",
        test_ia32_gate_intercept_reports_concurrent_debug_traps)

test_ia32_flat_cs_dfh_faults_first_target_instruction = _ia32_flat_cs_variant(
    "ia32_flat_cs_dfh_faults_first_target_instruction",
    test_ia32_dfh_faults_first_target_instruction)

test_ia32_flat_cs_dfl_faults_first_x87_instruction = _ia32_flat_cs_variant(
    "ia32_flat_cs_dfl_faults_first_x87_instruction",
    test_ia32_dfl_faults_first_x87_instruction)

test_ia32_flat_cs_taken_branch_trap = _ia32_flat_cs_variant(
    "ia32_flat_cs_taken_branch_trap",
    test_rfi_to_ia32_taken_branch_trap_records_byte_ips)


def _ia32_flat_cs_first_completion_clears(name, eflags, psr):
    """RF or PSR.id alone: the first completed instruction clears it."""
    return require_registers(name, [
        *ia32_environment_bundles(0x700, 0x10, csd=IA32_FLAT_CSD),
        (0x10, *movl_mlx(3, eflags)),
        (0x20, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0x30, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS | psr)),
        (0x40, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x50, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "90 "
            "0f 0b")),     # ud2 -> instruction intercept
        (IA64_IA32_INTERCEPT_VECTOR, 0x00,
         mov_m_ar_gr(8, 24), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 16), nop_i(), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x20, 0x00,
         nop_m(), extr_u(9, 9, 37, 1), nop_i()),
        (IA64_IA32_INTERCEPT_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_INTERCEPT_VECTOR + 0x30,
                 IA64_IA32_INTERCEPT_VECTOR + 0x30)),
    ], {
        "ip": IA64_IA32_INTERCEPT_VECTOR + 0x30,
        "r8": 2,
        "r9": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")


test_ia32_flat_cs_first_completion_clears_rf = \
    _ia32_flat_cs_first_completion_clears(
        "ia32_flat_cs_first_completion_clears_rf", (1 << 16) | 2, 0)

test_ia32_flat_cs_first_completion_clears_psr_id = \
    _ia32_flat_cs_first_completion_clears(
        "ia32_flat_cs_first_completion_clears_psr_id", 2, 1 << 37)

# RETF to CPL 3 in a TB without per-instruction checks: PSR.cpl must follow
# before the next TB, whose loads are translated for PSR.cpl.  The page is
# PL0 only, so the CPL 3 stack read takes a data access rights fault.
test_ia32_flat_cs_retf_to_cpl3_updates_psr_cpl = require_registers(
    "ia32_flat_cs_retf_to_cpl3_updates_psr_cpl", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_FLAT_CSD | (1 << 62)),
        (0x10, *movl_mlx(3, 1)),  # CFLG.pe
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        *dtr_setup_bundles(0x30, 0, 0, page_shift=12, slot=5),
        (0x90, *movl_mlx(12, 0x400)),
        (0xa0, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_DT)),
        (0xb0, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0xc0, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "68 0b 04 00 00 "   # push 0x40b (SS)
            "68 00 03 00 00 "   # push 0x300 (ESP)
            "68 03 04 00 00 "   # push 0x403 (CS)
            "68")),             # push 0x120 (EIP)
        ia32_bundle(0x110, bytes.fromhex(
            "20 01 00 00 "
            "cb")),             # retf
        ia32_bundle(0x120, bytes.fromhex(
            "8b 04 24 "         # mov eax,[esp]
            "0f 0b")),
        # Flat DPL 3 code and data descriptors at GDT offsets 0x400, 0x408.
        ia32_bundle(0x400, bytes.fromhex(
            "ff ff 00 00 00 fb cf 00 "
            "ff ff 00 00 00 f3 cf 00")),
        (IA64_DATA_ACCESS_VECTOR, 0x00,
         mov_m_cr_gr(8, 20), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 16), nop_i(), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x20, 0x00,
         nop_m(), extr_u(9, 9, 32, 2), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x30, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_DATA_ACCESS_VECTOR + 0x30,
                 IA64_DATA_ACCESS_VECTOR + 0x30)),
    ], {
        "ip": IA64_DATA_ACCESS_VECTOR + 0x30,
        "r8": 0x300,
        "r9": 3,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")


def _ia32_second_entry_checked_tb(name, second_csd, fault_eip):
    """Run IA-32 code under a 4 GiB CS, then again under second_csd.

    The first TB has no fetch check.  The second entry must not reuse it,
    so the fetch at fault_eip raises #GP instead of reaching JMPE again.
    """
    return require_registers(name, [
        *ia32_environment_bundles(0x700, 0x10, csd=IA32_FLAT_CSD),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, *movl_mlx(8, 0x100)),
        (0x50, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "90 90 "
            "0f b8 00 02")),  # jmpe 0x200
        (0x200, *movl_mlx(3, second_csd)),
        (0x210, 0x00, mov_m_gr_ar(3, 25), adds(20, 1, 20), nop_i()),
        (0x220, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x20,
                 IA64_IA32_EXCEPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x20,
        "r8": fault_eip,
        "r9": 13 << 16,
        "r20": 1,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")


# A 0x100-byte limit: the second NOP is beyond it.
test_ia32_cs_limit_shrink_selects_checked_tb = _ia32_second_entry_checked_tb(
    "ia32_cs_limit_shrink_selects_checked_tb", 0x09b0010000000000, 0x101)

# Still 4 GiB, but not accessed (type 0xa): the first fetch faults.
test_ia32_cs_not_accessed_selects_checked_tb = _ia32_second_entry_checked_tb(
    "ia32_cs_not_accessed_selects_checked_tb",
    IA32_FLAT_CSD & ~(1 << 52), 0x100)

# The IA-32 memory index depends on PSR.dt (ia64_cpu_mmu_index), so the TB
# key must too: the second entry reads the DTR-mapped page, not physical
# 0x2000 through the TB of the first entry.
test_ia32_psr_dt_change_selects_new_tb = require_registers(
    "ia32_psr_dt_change_selects_new_tb", [
        *ia32_environment_bundles(0x700, 0x10),
        *dtr_setup_bundles(0x10, 0x2000, 0x5000, page_shift=12, slot=5),
        (0x70, *movl_mlx(2, IA64_PSR_IC)),
        (0x80, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x90, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(8, 0x100)),
        (0xb0, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 a1 00 20 "     # mov eax,[0x2000]
            "0f b8 00 02")),   # jmpe 0x200
        ia32_bundle(0x2000, bytes.fromhex("44 33 22 11")),
        ia32_bundle(0x5000, bytes.fromhex("88 77 66 55")),
        (0x200, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 20), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_cond(0x210, 0x300, qp=7)),
        (0x220, 0x00, nop_m(), adds(20, 1, 20), adds(21, 0, 8)),
        (0x230, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DT)),
        (0x240, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x250, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x260, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        (0x300, 0x10, nop_m(), nop_i(), br_cond(0x300, 0x300)),
    ], {
        "ip": 0x300,
        "r8": 0x55667788,
        "r21": 0x11223344,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# A flat data segment lets a TB leave out the segment check of an access
# (ia64_ia32_tb_flat_segs).  Each case below breaks one condition of that
# flag, or is an access whose check must stay, and expects the fault the
# check raises.
IA32_FLAT_DSD = IA32_TEST_DSD | (0xf << 48) | (1 << 62) | (1 << 63)
IA32_FLAT_CODE = 0x9000


def _dsd_type(desc, seg_type):
    return (desc & ~(0xf << 52)) | (seg_type << 52)


def _ia32_flat_data_case(name, code, vector, expected, dsd=IA32_FLAT_DSD,
                         ssd=IA32_FLAT_DSD, csd=IA32_FLAT_CSD | (1 << 62),
                         psr=0, eflags=2, cflg=None, esp=0xa800, dtrs=(),
                         pre=(), data=(), entry=IA32_FLAT_CODE, load=None,
                         ar=24, extra_args=()):
    """Enter IA-32 code at entry by rfi with IPSR = ic, is and psr.

    dtrs maps 4 KiB pages (va, pa[, pte_flags]) while PSR.ic is still clear;
    pre holds further IA-64 bundles, or ("movl", gr, value); the handler at
    vector records IIP, ISR, IFA and ar (EFLAG) in r20 to r23, IIPA in r24 and,
    with load, the quadword at that address in r25; r27 is IIP + IIPA.
    """
    bundles = list(ia32_environment_bundles(0x700, 0x10, csd=csd, dsd=dsd,
                                            ssd=ssd))
    addr = 0x10
    for slot, (va, pa, *flags) in enumerate(dtrs):
        bundles += dtr_setup_bundles(addr, va, pa, page_shift=12,
                                     slot=5 + slot,
                                     pte_flags=flags[0] if flags else
                                     DTR_PTE_WB)
        addr += 0x60
    steps = [("movl", 3, eflags), (0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i())]
    if cflg is not None:
        steps += [("movl", 3, cflg),
                  (0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i())]
    steps += [("movl", 12, esp), *pre,
              ("movl", 2, IA64_PSR_IC | IA64_PSR_IS | psr),
              ("movl", 3, entry)]
    for step in steps:
        if step[0] == "movl":
            bundles.append((addr, *movl_mlx(step[1], step[2])))
        else:
            bundles.append((addr, *step))
        addr += 0x10
    bundles += rfi_to_gr(addr, 2, 3)
    assert addr + 0x20 <= 0x400
    start = entry & ~0xf
    code = bytes(entry - start) + code
    for offset in range(0, len(code), 16):
        bundles.append(ia32_bundle(start + offset,
                                   code[offset:offset + 16]))
    bundles += [item if len(item) > 2 else ia32_bundle(*item)
                for item in data]
    bundles += [
        (vector, 0x00, mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (vector + 0x10, 0x00, mov_m_cr_gr(21, 17), nop_i(), nop_i()),
        (vector + 0x20, 0x00, mov_m_cr_gr(22, 20), nop_i(), nop_i()),
        (vector + 0x30, 0x00, mov_m_ar_gr(23, ar), nop_i(), nop_i()),
        (vector + 0x40, 0x00, mov_m_cr_gr(24, 22), nop_i(), nop_i()),
        (vector + 0x50, *movl_mlx(26, load or 0)),
        (vector + 0x60, 0x00, ld8(25, 26) if load else nop_m(),
         add(27, 20, 24), nop_i()),
        (vector + 0x70, 0x10, nop_m(), nop_i(),
         br_cond(vector + 0x70, vector + 0x70)),
    ]
    return require_registers(name, bundles, {
        "ip": vector + 0x70, **expected, "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison", extra_args=extra_args)


_MOV_EAX_A000 = bytes.fromhex("a1 00 a0 00 00")      # mov eax,[0xa000]
_MOV_A000_EAX = bytes.fromhex("a3 00 a0 00 00")      # mov [0xa000],eax

test_ia32_flat_ds_psr_ac_faults = _ia32_flat_data_case(
    "ia32_flat_ds_psr_ac_faults",
    bytes.fromhex("a1 01 a0 00 00"), IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 17 << 16, "r22": 0xa001},
    psr=IA64_PSR_AC)

test_ia32_flat_ds_eflags_ac_faults_at_cpl3 = _ia32_flat_data_case(
    "ia32_flat_ds_eflags_ac_faults_at_cpl3",
    bytes.fromhex("a1 01 a0 00 00"), IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 17 << 16, "r22": 0xa001},
    ssd=IA32_FLAT_DSD | (3 << 57), psr=3 << 32, eflags=2 | (1 << 18),
    cflg=1 | (1 << 18))

test_ia32_flat_ds_data_breakpoint_traps = _ia32_flat_data_case(
    "ia32_flat_ds_data_breakpoint_traps",
    _MOV_EAX_A000 + bytes.fromhex("0f 0b"), IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE + 5, "r21": (1 << 16) | (1 << 4)},
    psr=IA64_PSR_DB, pre=[
        ("movl", 4, 0),
        ("movl", 5, 0xa000),
        (0x00, mov_dbr_indexed_write(4, 5), adds(4, 1, 0), nop_i()),
        ("movl", 5, 0x81000000ffffffff),
        (0x00, mov_dbr_indexed_write(4, 5), nop_i(), nop_i()),
    ])

test_ia32_flat_read_only_ds_store_faults = _ia32_flat_data_case(
    "ia32_flat_read_only_ds_store_faults",
    _MOV_A000_EAX, IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    dsd=_dsd_type(IA32_FLAT_DSD, 0x1))

test_ia32_flat_expand_down_ds_load_faults = _ia32_flat_data_case(
    "ia32_flat_expand_down_ds_load_faults",
    _MOV_EAX_A000, IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    dsd=_dsd_type(IA32_FLAT_DSD, 0x7))

test_ia32_flat_code_ds_store_faults = _ia32_flat_data_case(
    "ia32_flat_code_ds_store_faults",
    _MOV_A000_EAX, IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    dsd=_dsd_type(IA32_FLAT_DSD, 0xb))

test_ia32_flat_ss_wrong_dpl_push_faults = _ia32_flat_data_case(
    "ia32_flat_ss_wrong_dpl_push_faults",
    bytes.fromhex("50"), IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 12 << 16},
    ssd=IA32_FLAT_DSD | (3 << 57))

test_ia32_flat_system_ds_load_faults = _ia32_flat_data_case(
    "ia32_flat_system_ds_load_faults",
    _MOV_EAX_A000, IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    dsd=IA32_FLAT_DSD & ~(1 << 56))

test_ia32_flat_not_present_ds_load_faults = _ia32_flat_data_case(
    "ia32_flat_not_present_ds_load_faults",
    _MOV_EAX_A000, IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    dsd=IA32_FLAT_DSD & ~(1 << 59))

test_ia32_flat_not_accessed_ds_load_faults = _ia32_flat_data_case(
    "ia32_flat_not_accessed_ds_load_faults",
    _MOV_EAX_A000, IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    dsd=_dsd_type(IA32_FLAT_DSD, 0x2))

# 16-bit protected-mode code: MOV DS does not end the TB, so the new
# 64 KiB DS must be checked in the same TB.
test_ia32_16bit_mov_ds_limits_same_tb = _ia32_flat_data_case(
    "ia32_16bit_mov_ds_limits_same_tb",
    bytes.fromhex(
        "b8 00 a0 "              # mov ax,0xa000
        "8e d8 "                 # mov ds,ax
        "67 a1 00 00 01 00"),    # mov ax,[0x10000]
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE + 5, "r21": 13 << 16},
    csd=IA32_FLAT_CSD, cflg=1,
    data=[(0xa000, bytes.fromhex("ff ff 00 00 00 93 00 00"))])

test_ia32_vm86_big_ss_push_faults = _ia32_flat_data_case(
    "ia32_vm86_big_ss_push_faults",
    bytes.fromhex("50"), IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 12 << 16},
    csd=IA32_FLAT_CSD | (3 << 57), ssd=IA32_FLAT_DSD | (3 << 57),
    psr=3 << 32, eflags=2 | (1 << 17), cflg=1)

# The limit check of a branch target comes before the branch changes ESP or
# ECX (SDM vol 4, CALL, JMP, Jcc, LOOP and RET).
IA32_9FFF_CSD = 0x09b09fff00000000 | (1 << 62)


def _ia32_branch_limit_case(name, code, offset, expected, entry=0x9000):
    return _ia32_flat_data_case(
        name, bytes.fromhex(code), IA64_IA32_EXCEPTION_VECTOR,
        {"r20": entry + offset, "r21": 13 << 16, **expected},
        csd=IA32_9FFF_CSD, entry=entry)


test_ia32_call_past_limit_keeps_stack = _ia32_branch_limit_case(
    "ia32_call_past_limit_keeps_stack",
    "e8 fb 0f 00 00", 0, {"r12": 0xa800})     # call 0xa000

test_ia32_indirect_jmp_past_limit_faults_at_branch = _ia32_branch_limit_case(
    "ia32_indirect_jmp_past_limit_faults_at_branch",
    "b8 00 a0 00 00 "                         # mov eax,0xa000
    "ff e0", 5, {"r8": 0xa000})               # jmp eax

test_ia32_ret_past_limit_keeps_stack = _ia32_branch_limit_case(
    "ia32_ret_past_limit_keeps_stack",
    "68 00 a0 00 00 "                         # push 0xa000
    "c3", 5, {"r12": 0xa7fc})                 # ret

test_ia32_loop_past_limit_keeps_count = _ia32_branch_limit_case(
    "ia32_loop_past_limit_keeps_count",
    "b9 02 00 00 00 "                         # mov ecx,2
    "e2 1e", 5, {"r9": 2}, entry=0x9ff0)      # loop 0xa015

# Not taken, taken.
test_ia32_jcc_past_limit_faults_if_taken = _ia32_branch_limit_case(
    "ia32_jcc_past_limit_faults_if_taken",
    "f8 0f 82 00 10 00 00 "                   # clc; jc 0xa007
    "f9 0f 82 00 10 00 00", 8, {})            # stc; jc 0xa00e

# The offset of a far CALL is beyond the limit of the new segment: #GP(0),
# not #GP(selector).
test_ia32_far_call_past_limit_error_code = _ia32_flat_data_case(
    "ia32_far_call_past_limit_error_code",
    bytes.fromhex("9a 00 20 00 00 00 a0"),    # call 0xa000:0x2000
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16, "r12": 0xa800}, cflg=1,
    data=[(0xa000, bytes.fromhex("ff 0f 00 00 00 9b 40 00"))])

# A 16-bit code segment truncates the IP (SDM vol 1, 6.2.3.2).  The segment
# starts at 0x8000, so the IP after 0xffff is linear 0x8000 again.
IA32_16BIT_8000_CSD = IA32_TEST_CSD | 0x8000

test_ia32_16bit_ip_wraps = _ia32_flat_data_case(
    "ia32_16bit_ip_wraps",
    bytes.fromhex("40 40"), IA64_IA32_INTERCEPT_VECTOR,  # inc ax; inc ax
    {"r20": 0x8001, "r8": 3},
    csd=IA32_16BIT_8000_CSD, entry=0x17ffe,
    data=[(0x8000, bytes.fromhex("40 0f 0b"))])          # inc ax; ud2

test_ia32_16bit_ip_wraps_after_int = _ia32_flat_data_case(
    "ia32_16bit_ip_wraps_after_int",
    bytes.fromhex("cd 21"), IA64_IA32_INTERRUPT_VECTOR,  # int 0x21
    {"r20": 0x8000, "r24": 0x17ffe},
    csd=IA32_16BIT_8000_CSD, entry=0x17ffe)

test_ia32_16bit_ip_wraps_after_jmpe = _ia32_flat_data_case(
    "ia32_16bit_ip_wraps_after_jmpe",
    bytes.fromhex("0f b8 00 01"), IA64_IA32_EXCEPTION_VECTOR,  # jmpe 0x8100
    {"ip": 0x8100, "r1": 0x8000},
    csd=IA32_16BIT_8000_CSD, entry=0x17ffc,
    data=[(0x8100, 0x10, nop_m(), nop_i(), br_cond(0x8100, 0x8100))])

# The pending error is a fault of JMPE, not of the start of its TB.
test_ia32_jmpe_pending_fp_error_ip = _ia32_flat_data_case(
    "ia32_jmpe_pending_fp_error_ip",
    bytes.fromhex(
        "db e3 "                  # fninit
        "6a 7b d9 2c 24 "         # push 0x7b; fldcw [esp]
        "d9 e8 d9 ee "            # fld1; fldz
        "de f9 "                  # fdivp st1,st0
        "90 "                     # nop
        "0f b8 00 01 00 00"),     # jmpe 0x100
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE + 14, "r21": 16 << 16,
     "r24": IA32_FLAT_CODE + 14})

# The limit covers all eight bytes and the mask does not matter (SDM vol 4,
# MASKMOVQ).
test_ia32_maskmovq_zero_mask_limit_fault = _ia32_flat_data_case(
    "ia32_maskmovq_zero_mask_limit_fault",
    bytes.fromhex(
        "bf fc ff 00 00 "         # mov edi,0xfffc
        "0f ef c0 "               # pxor mm0,mm0
        "0f ef c9 "               # pxor mm1,mm1
        "0f f7 c1"),              # maskmovq mm0,mm1
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE + 11, "r21": 13 << 16}, dsd=IA32_TEST_DSD)

test_ia32_maskmovq_limit_fault_stores_nothing = _ia32_flat_data_case(
    "ia32_maskmovq_limit_fault_stores_nothing",
    bytes.fromhex(
        "bf fc ff 00 00 "         # mov edi,0xfffc
        "0f ef c0 "               # pxor mm0,mm0
        "0f 75 c9 "               # pcmpeqw mm1,mm1
        "0f f7 c1"),              # maskmovq mm0,mm1
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE + 11, "r21": 13 << 16,
     "r25": 0x8877665544332211}, dsd=IA32_TEST_DSD, load=0xfff8,
    data=[(0xfff0, bytes.fromhex("00 00 00 00 00 00 00 00"
                                 "11 22 33 44 55 66 77 88"))])

# POP m with an ESP base uses the ESP after the pop; a 16-bit stack pops SP.
test_ia32_pop_m_esp_base_on_16bit_stack = _ia32_flat_data_case(
    "ia32_pop_m_esp_base_on_16bit_stack",
    bytes.fromhex(
        "66 8f 04 24 "            # pop word [esp]
        "0f 0b"),
    IA64_IA32_INTERCEPT_VECTOR,
    {"r20": IA32_FLAT_CODE + 4, "r12": 0x0, "r25": 0x1234},
    ssd=IA32_TEST_DSD | 0x8000, esp=0xfffe, load=0x8000,
    data=[(0x8000, bytes(16)), (0x17ff0, bytes(14) + b"\x34\x12")])

# An I/O port that faults leaves the memory operand of INS as it is.
test_ia32_ins_port_fault_keeps_memory = _ia32_flat_data_case(
    "ia32_ins_port_fault_keeps_memory",
    bytes.fromhex(
        "bf 08 a0 00 00 "         # mov edi,0xa008
        "ba 80 00 00 00 "         # mov edx,0x80
        "6d"),                    # insd
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE + 10, "r22": 0x20080, "r15": 0xa008,
     "r25": 0x8877665544332211},
    psr=IA64_PSR_DT, dtrs=[(0xa000, 0xa000)], load=0xa008,
    data=[(0xa000, bytes.fromhex("00 00 00 00 00 00 00 00"
                                 "11 22 33 44 55 66 77 88"))])

# CVTPS2PI and CVTPI2PS report #UD, #NM and #MF as the other SSE and MMX
# instructions do.
_CVTPS2PI = "0f 2d 05 00 a0 00 00"    # cvtps2pi mm0,[0xa000]
_CVTPI2PS = "0f 2a 05 00 a0 00 00"    # cvtpi2ps xmm0,[0xa000]
_OSFXSR = (1 << 9) << 32

test_ia32_cvtps2pi_cflg_em_is_invalid_opcode = _ia32_flat_data_case(
    "ia32_cvtps2pi_cflg_em_is_invalid_opcode",
    bytes.fromhex(_CVTPS2PI), IA64_IA32_INTERCEPT_VECTOR,
    {"r20": IA32_FLAT_CODE}, cflg=_OSFXSR | (1 << 2))

test_ia32_cvtpi2ps_cflg_ts_is_not_available = _ia32_flat_data_case(
    "ia32_cvtpi2ps_cflg_ts_is_not_available",
    bytes.fromhex(_CVTPI2PS), IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 7 << 16}, cflg=_OSFXSR | (1 << 3))

_PENDING_ZE = ("db e3 "               # fninit
               "6a 7b d9 2c 24 "      # push 0x7b; fldcw [esp]
               "d9 e8 d9 ee de f9 ")  # fld1; fldz; fdivp st1,st0

test_ia32_cvtpi2ps_memory_ignores_pending_fp_error = _ia32_flat_data_case(
    "ia32_cvtpi2ps_memory_ignores_pending_fp_error",
    bytes.fromhex(_PENDING_ZE + _CVTPI2PS + "0f 2a c0"),
    IA64_IA32_EXCEPTION_VECTOR,       # cvtpi2ps xmm0,mm0
    {"r20": IA32_FLAT_CODE + 20, "r21": 16 << 16}, cflg=_OSFXSR)

test_ia32_cvtps2pi_reports_pending_fp_error = _ia32_flat_data_case(
    "ia32_cvtps2pi_reports_pending_fp_error",
    bytes.fromhex(_PENDING_ZE + _CVTPS2PI), IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE + 13, "r21": 16 << 16}, cflg=_OSFXSR)

# A fault of the operand leaves the x87 state (FSR) as it is; #XM comes after
# the change to the MMX state.
test_ia32_cvtps2pi_tlb_miss_keeps_x87_state = _ia32_flat_data_case(
    "ia32_cvtps2pi_tlb_miss_keeps_x87_state",
    bytes.fromhex("db e3 d9 e8 "                 # fninit; fld1
                  "0f 2d 05 00 c0 00 00"),       # cvtps2pi mm0,[0xc000]
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE + 4, "r21": IA64_ISR_R, "r23": 0x15553800},
    psr=IA64_PSR_DT, cflg=_OSFXSR, ar=28)

test_ia32_cvtps2pi_simd_exception_enters_mmx = _ia32_flat_data_case(
    "ia32_cvtps2pi_simd_exception_enters_mmx",
    bytes.fromhex("0f ae 15 04 a0 00 00 "        # ldmxcsr [0xa004]
                  "db e3 d9 e8 " + _CVTPS2PI),   # fninit; fld1
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE + 11, "r21": 19 << 16, "r23": 1 << 32},
    data=((0xa000, bytes.fromhex("caf24971 00000000")),),
    cflg=_OSFXSR | ((1 << 10) << 32), ar=28)

# With both register sets disabled only the high one is reported (SDM vol 2,
# Disabled FP-Register vector).
test_ia32_dfl_and_dfh_report_high = _ia32_flat_data_case(
    "ia32_dfl_and_dfh_report_high",
    bytes.fromhex("d9 e8"), IA64_DISABLED_FP_VECTOR,     # fld1
    {"r20": IA32_FLAT_CODE, "r21": 2}, psr=IA64_PSR_DFL | IA64_PSR_DFH)

# The privilege and the present bit of a gate come before its intercept (SDM
# vol 4, JMP and CALL).
test_ia32_call_gate_rpl_precedes_intercept = _ia32_flat_data_case(
    "ia32_call_gate_rpl_precedes_intercept",
    bytes.fromhex("ea 00 00 00 00 03 a0"),    # jmp 0xa003:0
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": (13 << 16) | 0xa000}, cflg=1,
    data=[(0xa000, bytes.fromhex("00 00 00 00 00 84 00 00"))])

test_ia32_call_gate_not_present_precedes_intercept = _ia32_flat_data_case(
    "ia32_call_gate_not_present_precedes_intercept",
    bytes.fromhex("9a 00 00 00 00 00 a0"),    # call 0xa000:0
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": (11 << 16) | 0xa000}, cflg=1,
    data=[(0xa000, bytes.fromhex("00 00 00 00 00 04 00 00"))])

# IIPA has the last executed instruction (SDM vol 2, 3.3.5.6): in this loop
# it is the one that IIP does not name.  -icount: a host stall after the read
# of ITC would let the match pass before the write of ITM or before the loop.
test_ia32_external_interrupt_iipa = _ia32_flat_data_case(
    "ia32_external_interrupt_iipa",
    bytes.fromhex("90 eb fd"),                # nop; jmp $-1
    0x3000, {"r27": 2 * IA32_FLAT_CODE + 1}, psr=IA64_PSR_I, pre=[
        ("movl", 4, 0xef),
        (0x00, mov_m_gr_cr(4, IA64_CR_ITV), nop_i(), nop_i()),
        ("movl", 5, IA64_ITC_TICKS_PER_MILLISECOND),
        (0x02, mov_m_ar_gr(4, 44), nop_i(), add(4, 4, 5)),
        (0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(), nop_i()),
    ], extra_args=("-icount", ITC_ICOUNT))

# FS and GS never take the flat path: their TB-flag positions hold PSR.dt
# and PSR.db.
test_ia32_fs_limit_checked_with_psr_dt = _ia32_flat_data_case(
    "ia32_fs_limit_checked_with_psr_dt",
    bytes.fromhex("64 a1 00 00 01 00"),  # mov eax,fs:[0x10000]
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    psr=IA64_PSR_DT, dtrs=[(0x10000, 0x10000)],
    pre=[("movl", 28, IA32_TEST_DSD)])

# The #GP of a misaligned operand precedes the TLB miss (SDM vol 2, Table
# 5-6).
test_ia32_flat_movaps_alignment_precedes_tlb_miss = _ia32_flat_data_case(
    "ia32_flat_movaps_alignment_precedes_tlb_miss",
    bytes.fromhex("0f 28 05 08 c0 00 00"),  # movaps xmm0,[0xc008]
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    psr=IA64_PSR_DT, cflg=(1 << 9) << 32)

test_ia32_flat_movaps_store_alignment_precedes_tlb_miss = \
    _ia32_flat_data_case(
        "ia32_flat_movaps_store_alignment_precedes_tlb_miss",
        bytes.fromhex("0f 29 05 08 c0 00 00"),  # movaps [0xc008],xmm0
        IA64_IA32_EXCEPTION_VECTOR,
        {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
        psr=IA64_PSR_DT, cflg=(1 << 9) << 32)

# The probe of these operands comes first: POP m reports the destination
# before the stack, and a read-modify-write a write miss.

test_ia32_flat_aligned_movaps_tlb_miss = _ia32_flat_data_case(
    "ia32_flat_aligned_movaps_tlb_miss",
    bytes.fromhex("0f 28 05 00 c0 00 00"),  # movaps xmm0,[0xc000]
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": IA64_ISR_R, "r22": 0xc000},
    psr=IA64_PSR_DT, cflg=(1 << 9) << 32)

test_ia32_flat_misaligned_mapped_movaps_faults = _ia32_flat_data_case(
    "ia32_flat_misaligned_mapped_movaps_faults",
    bytes.fromhex("0f 28 05 08 c0 00 00"),  # movaps xmm0,[0xc008]
    IA64_IA32_EXCEPTION_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": 13 << 16},
    psr=IA64_PSR_DT, cflg=(1 << 9) << 32, dtrs=[(0xc000, 0xc000)])

test_ia32_flat_movups_tlb_miss = _ia32_flat_data_case(
    "ia32_flat_movups_tlb_miss",
    bytes.fromhex("0f 10 05 08 c0 00 00"),  # movups xmm0,[0xc008]
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": IA64_ISR_R, "r22": 0xc008},
    psr=IA64_PSR_DT, cflg=(1 << 9) << 32)

test_ia32_flat_pop_m_probes_destination_first = _ia32_flat_data_case(
    "ia32_flat_pop_m_probes_destination_first",
    bytes.fromhex("8f 05 00 c0 00 00"),  # pop dword [0xc000]
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": IA64_ISR_W, "r22": 0xc000},
    psr=IA64_PSR_DT, esp=0xb000)

test_ia32_flat_rmw_reports_write_miss = _ia32_flat_data_case(
    "ia32_flat_rmw_reports_write_miss",
    bytes.fromhex("01 05 00 c0 00 00"),  # add [0xc000],eax
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE, "r21": IA64_ISR_W, "r22": 0xc000},
    psr=IA64_PSR_DT)

# A fault of the last memory access leaves the flags of the instruction before:
# here only AF, which the wrong pair of lazy flag values loses.
test_ia32_pushf_fault_keeps_flags = _ia32_flat_data_case(
    "ia32_pushf_fault_keeps_flags",
    bytes.fromhex(
        "b8 10 00 00 00 "        # mov eax,0x10
        "83 f8 0f "              # cmp eax,0xf
        "9c"),                   # pushfd
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE + 8, "r21": IA64_ISR_W, "r22": 0xc00c,
     "r23": 0x12},
    psr=IA64_PSR_DT, esp=0xc010)

test_ia32_popf_fault_keeps_flags = _ia32_flat_data_case(
    "ia32_popf_fault_keeps_flags",
    bytes.fromhex(
        "b8 10 00 00 00 "        # mov eax,0x10
        "83 f8 0f "              # cmp eax,0xf
        "9d"),                   # popfd
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE + 8, "r21": IA64_ISR_R, "r22": 0xc000,
     "r23": 0x12},
    psr=IA64_PSR_DT, esp=0xc000)

test_ia32_setcc_fault_keeps_flags = _ia32_flat_data_case(
    "ia32_setcc_fault_keeps_flags",
    bytes.fromhex(
        "b8 0f 00 00 00 "        # mov eax,0xf
        "83 c0 01 "              # add eax,1
        "0f 9c 05 00 c0 00 00"), # setl [0xc000]
    IA64_ALT_DTLB_VECTOR,
    {"r20": IA32_FLAT_CODE + 8, "r21": IA64_ISR_W, "r22": 0xc000,
     "r23": 0x12},
    psr=IA64_PSR_DT)

# POP m checks its destination against DS, not against the SS of its stack
# load: the destination lies beyond the 64 KiB SS but inside a flat DS.
test_ia32_pop_m_destination_checked_against_ds = _ia32_flat_data_case(
    "ia32_pop_m_destination_checked_against_ds",
    bytes.fromhex(
        "8f 05 00 00 02 00 "     # pop dword [0x20000]
        "0f 0b"),                # ud2
    IA64_IA32_INTERCEPT_VECTOR,
    {"r20": IA32_FLAT_CODE + 6},
    ssd=IA32_TEST_DSD,
    data=[(0xa800, bytes.fromhex("78 56 34 12"))])

# PREFETCHh "does not cause any exceptions (except for code breakpoints)"
# (SDM rev 2.3 Vol. 4 p.4:580), and the hint NOPs never access their
# operand: neither faults on an unmapped or a read-only page.  The second
# case repeats dsound.dll's prefetcht0 [esi+0x80].
_IA32_HINT_OPERANDS = bytes.fromhex(
    "0f 18 0d 00 c0 00 00 "      # prefetcht0 [0xc000]
    "0f 18 05 00 c0 00 00 "      # prefetchnta [0xc000]
    "0f 1f 05 00 c0 00 00 "      # nop dword [0xc000]
    "0f 18 8e 80 00 00 00 "      # prefetcht0 [esi+0x80]
    "0f 0b")                     # ud2
_IA32_READ_ONLY_PTE = DTR_PTE_WB & ~(7 << 9)

test_ia32_hint_operands_skip_unmapped_page = _ia32_flat_data_case(
    "ia32_hint_operands_skip_unmapped_page",
    _IA32_HINT_OPERANDS, IA64_IA32_INTERCEPT_VECTOR,
    {"r20": IA32_FLAT_CODE + 28},
    psr=IA64_PSR_DT, pre=[("movl", 14, 0xbf80)])

test_ia32_hint_operands_skip_read_only_page = _ia32_flat_data_case(
    "ia32_hint_operands_skip_read_only_page",
    _IA32_HINT_OPERANDS, IA64_IA32_INTERCEPT_VECTOR,
    {"r20": IA32_FLAT_CODE + 28},
    psr=IA64_PSR_DT, pre=[("movl", 14, 0xbf80)],
    dtrs=[(0xc000, 0xc000, _IA32_READ_ONLY_PTE)])

# UD1 and UD0 decode a ModRM operand but never access it: an unmapped one
# still gives the invalid-opcode intercept, not a TLB fault.
test_ia32_ud1_unmapped_operand_intercepts = _ia32_flat_data_case(
    "ia32_ud1_unmapped_operand_intercepts",
    bytes.fromhex("0f b9 05 00 c0 00 00"),   # ud1 eax,[0xc000]
    IA64_IA32_INTERCEPT_VECTOR,
    {"r20": IA32_FLAT_CODE},
    psr=IA64_PSR_DT)

test_ia32_ud0_unmapped_operand_intercepts = _ia32_flat_data_case(
    "ia32_ud0_unmapped_operand_intercepts",
    bytes.fromhex("0f ff 05 00 c0 00 00"),   # ud0 eax,[0xc000]
    IA64_IA32_INTERCEPT_VECTOR,
    {"r20": IA32_FLAT_CODE},
    psr=IA64_PSR_DT)

# PAUSE leaves for the main loop; it must still complete like any other
# instruction: a PSR.ss trap after it, and PSR.id cleared.
test_ia32_pause_psr_ss_traps_after_it = require_registers(
    "ia32_pause_psr_ss_traps_after_it", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_SS)),
        (0x20, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x30, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "f3 90 "        # pause
            "0f 0b")),      # ud2
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(5, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(6, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x20,
                 IA64_IA32_EXCEPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x20,
        "r5": 0x102,
        "r6": (1 << 16) | (1 << 3),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_pause_clears_psr_id = require_registers(
    "ia32_pause_clears_psr_id", [
        *ia32_environment_bundles(0x700, 0x10),
        # Break on the NOP after PAUSE; PSR.id suppresses only PAUSE's fetch.
        (0x10, *movl_mlx(4, 0)),
        (0x20, *movl_mlx(5, 0x102)),
        (0x30, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x40, 0x00, nop_m(), adds(4, 1, 0), nop_i()),
        (0x50, *movl_mlx(5, 0x81000000ffffffff)),
        (0x60, 0x00, mov_ibr_indexed_write(4, 5), nop_i(), nop_i()),
        (0x70, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x80, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_DB | (1 << 37))),
        (0x90, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0xa0, 2, 3),
        ia32_bundle(0x100, bytes.fromhex(
            "f3 90 "        # pause
            "90 "           # breakpoint
            "0f 0b")),      # ud2
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(5, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(6, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x20,
                 IA64_IA32_EXCEPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x20,
        "r5": 0x102,
        "r6": (1 << 32) | (1 << 16),
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# A TB entered with every SIMD exception masked leaves out the SSE
# exception bracket; LDMXCSR and FXRSTOR end it, so an exception they unmask
# is still precise in the next instruction.
def _ia32_simd_unmask_case(name, code, data, expected):
    return require_registers(name, [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(3, 0x1f80 << 32)),
        (0x20, 0x00, mov_m_gr_ar(3, 21), nop_i(), nop_i()),
        (0x30, *movl_mlx(4, ((1 << 9) | (1 << 10)) << 32)),
        (0x40, 0x00, mov_m_gr_ar(4, 27), nop_i(), nop_i()),
        (0x50, *movl_mlx(5, 0x112233443f800000)),
        (0x60, 0x00, setf_sig(16, 5), nop_i(), nop_i()),
        (0x70, 0x00, setf_sig(18, 0), nop_i(), nop_i()),
        (0x80, *movl_mlx(2, IA64_PSR_IC)),
        (0x90, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xb0, *movl_mlx(8, 0x100)),
        (0xc0, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, code),
        ia32_bundle(*data),
        (IA64_IA32_EXCEPTION_VECTOR, 0x00,
         mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x10, 0x00,
         mov_m_cr_gr(9, 17), nop_i(), nop_i()),
        (IA64_IA32_EXCEPTION_VECTOR + 0x20, 0x10,
         nop_m(), nop_i(),
         br_cond(IA64_IA32_EXCEPTION_VECTOR + 0x20,
                 IA64_IA32_EXCEPTION_VECTOR + 0x20)),
    ], {
        "ip": IA64_IA32_EXCEPTION_VECTOR + 0x20,
        **expected,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")


test_ia32_ldmxcsr_unmasked_exception_faults_in_same_tb = \
    _ia32_simd_unmask_case(
        "ia32_ldmxcsr_unmasked_exception_faults_in_same_tb",
        bytes.fromhex(
            "0f ae 16 00 a0 "   # ldmxcsr [0xa000]: divide-by-zero unmasked
            "f3 0f 5e c1"),     # divss xmm0,xmm1 (1.0 / 0)
        (0xa000, bytes.fromhex("80 1d 00 00")),
        {"r8": 0x105, "r9": 19 << 16})

test_ia32_fxrstor_unmasked_exception_faults_in_same_tb = \
    _ia32_simd_unmask_case(
        "ia32_fxrstor_unmasked_exception_faults_in_same_tb",
        bytes.fromhex(
            "0f ae 0e 00 a0 "   # fxrstor [0xa000]: MXCSR 0x1f00, XMM zero
            "f3 0f 5e c1"),     # divss xmm0,xmm1 (0 / 0: invalid unmasked)
        (0xa010, bytes.fromhex("00 00 00 00 00 00 00 00 00 1f 00 00")),
        {"r8": 0x105, "r9": 19 << 16})

# INIT (SDM Vol. 2 5.8.4.1, 11.4): a self-IPI with delivery mode 101 enters
# PALE_INIT, which saves the min-state area registered with
# PAL_MC_REGISTER_MEM and branches to SALE_ENTRY, which is the image base
# (0x100000) in this no-firmware entry state.
_INIT_SAVE = (1 << 63) | 0x200000
_INIT_PSP = ((1 << 5) | (1 << 7) | (1 << 8) | (1 << 16) | (1 << 17) |
             (0xfff << 20))
_INIT_SALE_ENTRY = 0x100000
_INIT_HANDLER = 0x3000


def _init_setup(ic):
    return [
        (0x10, 0x00, nop_m(), addl(28, 0x1b, 0), nop_i()),  # REGISTER_MEM
        (0x20, *movl_mlx(29, _INIT_SAVE)),
        (0x30, 0x00, nop_m(), addl(30, 0, 0), nop_i()),
        (0x40, 0x00, nop_m(), addl(31, 0, 0), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_call(0, 0x50, PAL_PROC_ENTRY)),
        (0x60, *movl_mlx(1, 0x1111)),
        (0x70, *movl_mlx(15, 0x2222)),
        (0x80, *movl_mlx(3, 0x5550)),
        (0x90, 0x01, mov_m_gr_cr(3, 19), nop_i(), nop_i()),  # cr.iip
        (0xa0, *movl_mlx(19, IA64_PSR_IC if ic else 0)),
        (0xb0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0xc0, *movl_mlx(2, (1 << 63) | 0xfee00000)),  # IPI to id 0, eid 0
        (0xd0, *movl_mlx(3, 0x500)),                    # delivery mode INIT
        (0xe0, 0x01, st8(2, 3), nop_i(), nop_i()),
    ]


_INIT_FIRMWARE = [
    (_INIT_SALE_ENTRY, 0x10, nop_m(), nop_i(),
     br_cond(_INIT_SALE_ENTRY, _INIT_HANDLER)),
    (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
    (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
]


def _init_read_save_area(ip, words):
    bundles = []
    for register, offset in words:
        bundles += [
            (ip, 0x01, nop_m(), adds(21, offset, 17), nop_i()),
            (ip + 0x10, 0x01, ld8(register, 21), nop_i(), nop_i()),
        ]
        ip += 0x20
    return bundles


# With PSR.ic = 0 the INIT is not collected: IIP names the interrupted
# bundle and XIP keeps what cr.iip held.
test_init_ipi_enters_pale_init = require_registers(
    "init_ipi_enters_pale_init", [
        *_init_setup(ic=False),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
        *_INIT_FIRMWARE,
        *_init_read_save_area(_INIT_HANDLER, [(22, 0x198), (25, 0x1b0),
                                              (23, 0x08), (24, 0x78)]),
        (_INIT_HANDLER + 0x80, 0x10, nop_m(), nop_i(),
         br_cond(_INIT_HANDLER + 0x80, _INIT_HANDLER + 0x80)),
    ], {
        "ip": _INIT_HANDLER + 0x80,
        "exception": IA64_EXCP_NONE,
        "psr": IA64_PSR_MC,
        "cfm_sof": 0,
        "r16": _INIT_SAVE + 0x1d0,
        "r17": _INIT_SAVE,
        "r18": _INIT_PSP,
        "r19": 0,
        "r20": 2,
        "r22": 0xf0,
        "r23": 0x1111,
        "r24": 0x2222,
        "r25": 0x5550,
    }, entry=0x10)

# With PSR.ic = 1 the INIT is collected: cr.iip and XIP name the bundle too.
test_init_with_psr_ic_collects = require_registers(
    "init_with_psr_ic_collects", [
        *_init_setup(ic=True),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
        *_INIT_FIRMWARE,
        *_init_read_save_area(_INIT_HANDLER, [(22, 0x198), (25, 0x1b0)]),
        (_INIT_HANDLER + 0x40, 0x01, mov_m_cr_gr(26, 19), nop_i(), nop_i()),
        (_INIT_HANDLER + 0x50, 0x10, nop_m(), nop_i(),
         br_cond(_INIT_HANDLER + 0x50, _INIT_HANDLER + 0x50)),
    ], {
        "ip": _INIT_HANDLER + 0x50,
        "exception": IA64_EXCP_NONE,
        "psr": IA64_PSR_MC,
        "r20": 2,
        "r22": 0xf0,
        "r25": 0xf0,
        "r26": 0xf0,
    }, entry=0x10)

# PSR.mc = 1 holds the INIT pending (11.4.1); the rfi that clears it lets
# the INIT in on the next bundle.
test_init_waits_for_psr_mc = require_registers(
    "init_waits_for_psr_mc", [
        *_init_setup(ic=False)[:5],
        (0x60, *movl_mlx(3, IA64_PSR_MC)),
        (0x70, 0x01, mov_m_gr_cr(3, 16), nop_i(), nop_i()),   # cr.ipsr
        (0x80, *movl_mlx(3, 0x200)),
        (0x90, 0x01, mov_m_gr_cr(3, 19), nop_i(), nop_i()),   # cr.iip
        (0xa0, 0x01, mov_m_gr_cr(0, 23), nop_i(), nop_i()),   # cr.ifs
        (0xb0, 0x11, nop_m(), nop_i(), rfi_b()),
        (0x200, *movl_mlx(2, (1 << 63) | 0xfee00000)),
        (0x210, *movl_mlx(3, 0x500)),
        (0x220, 0x01, st8(2, 3), nop_i(), nop_i()),
        *_nmi_spin(0x230, 2000),
        (0x270, 0x01, nop_m(), adds(9, 1, 0), nop_i()),
        (0x280, 0x01, mov_m_gr_cr(0, 16), nop_i(), nop_i()),
        (0x290, *movl_mlx(3, 0x300)),
        (0x2a0, 0x01, mov_m_gr_cr(3, 19), nop_i(), nop_i()),
        (0x2b0, 0x11, nop_m(), nop_i(), rfi_b()),
        (0x300, 0x10, nop_m(), nop_i(), br_cond(0x300, 0x300)),
        *_INIT_FIRMWARE,
        (_INIT_HANDLER, 0x01, nop_m(), adds(21, 0x198, 17), nop_i()),
        (_INIT_HANDLER + 0x10, 0x01, ld8(22, 21), nop_i(), nop_i()),
        (_INIT_HANDLER + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(_INIT_HANDLER + 0x20, _INIT_HANDLER + 0x20)),
    ], {
        "ip": _INIT_HANDLER + 0x20,
        "exception": IA64_EXCP_NONE,
        "r9": 1,
        "r20": 2,
        "r22": 0x300,
    }, entry=0x10)

# PAL_MC_RESUME returns to the interrupted bundle with the saved registers;
# ar.ccv is not in the save area, so its handler value survives and ends
# the spin.
test_pal_mc_resume_returns_from_init = require_registers(
    "pal_mc_resume_returns_from_init", [
        *_init_setup(ic=False),
        (0xf0, 0x01, mov_m_ar_gr(4, 32), nop_i(), nop_i()),
        (0x100, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 4), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0xf0, qp=6)),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
        *_INIT_FIRMWARE,
        (_INIT_HANDLER, *movl_mlx(3, 0x77)),
        (_INIT_HANDLER + 0x10, 0x01, mov_m_gr_ar(3, 32), nop_i(), nop_i()),
        (_INIT_HANDLER + 0x20, 0x01, nop_m(), adds(1, 0, 0), nop_i()),
        (_INIT_HANDLER + 0x30, 0x00, nop_m(), addl(28, 0x1a, 0), nop_i()),
        (_INIT_HANDLER + 0x40, 0x01, nop_m(), adds(29, 0, 0), nop_i()),
        (_INIT_HANDLER + 0x50, 0x01, nop_m(), adds(30, 0, 17), nop_i()),
        (_INIT_HANDLER + 0x60, 0x01, nop_m(), adds(31, 0, 0), nop_i()),
        (_INIT_HANDLER + 0x70, 0x10, nop_m(), nop_i(),
         br_call(0, _INIT_HANDLER + 0x70, PAL_PROC_ENTRY)),
        (_INIT_HANDLER + 0x80, 0x10, nop_m(), nop_i(),
         br_cond(_INIT_HANDLER + 0x80, _INIT_HANDLER + 0x80)),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "psr": 0,
        "r1": 0x1111,
        "r15": 0x2222,
        "r28": 0x1b,
        "ar_ccv": 0x77,
    }, entry=0x10)

# PMI (SDM Vol. 2 5.8.4.2, 11.5): a self-IPI with delivery mode 010 pends a
# PMI vector.  While PSR.ic is 1, PALE_PMI enters the SALE_PMI entry that
# PAL_PMI_ENTRYPOINT registered, with the 11.5.2 state in bank 0 and BR0 at
# PAL's return point: image base + 0x80 in this no-firmware entry state,
# next to the PAL_PROC stub, and in the copy after PAL_COPY_PAL.
_PMI_HANDLER = 0x6000
_PMI_RETURN = 0x100080
_PMI_MARK = 0x7000
_PMI_B1 = 0xb1b0
_PMI_RSC = 3
_PMI_IFS_IFM = 5


def _pmi_setup(sal_entry=_PMI_HANDLER, vector=1, ic=True):
    return [
        (0x10, 0x11, nop_m(), nop_i(), bsw1()),
        (0x20, 0x00, nop_m(), addl(28, 0x1b, 0), nop_i()),  # REGISTER_MEM
        (0x30, *movl_mlx(29, _INIT_SAVE)),
        (0x40, 0x00, nop_m(), addl(30, 0, 0), addl(31, 0, 0)),
        (0x50, 0x10, nop_m(), nop_i(), br_call(0, 0x50, PAL_PROC_ENTRY)),
        (0x60, 0x00, nop_m(), addl(28, 0x20, 0), nop_i()),  # PMI_ENTRYPOINT
        (0x70, *movl_mlx(29, sal_entry)),
        (0x80, 0x00, nop_m(), addl(30, 0, 0), addl(31, 0, 0)),
        (0x90, 0x10, nop_m(), nop_i(), br_call(0, 0x90, PAL_PROC_ENTRY)),
        (0xa0, *movl_mlx(3, _PMI_B1)),
        (0xb0, 0x01, nop_m(), mov_br_gr(1, 3), cmp4_eq_imm(6, 7, 0, 0)),
        (0xc0, *movl_mlx(3, (1 << 63) | _PMI_IFS_IFM)),
        (0xd0, 0x01, mov_m_gr_cr(3, 23), nop_i(), nop_i()),     # cr.ifs
        (0xe0, 0x01, nop_m(), adds(3, _PMI_RSC, 0), adds(24, 0x24, 0)),
        (0xf0, 0x01, mov_m_gr_ar(3, 16), nop_i(), nop_i()),     # ar.rsc
        (0x100, *movl_mlx(19, IA64_PSR_IC if ic else 0)),
        (0x110, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0x120, *movl_mlx(2, (1 << 63) | 0xfee00000)),  # IPI to id 0, eid 0
        (0x130, *movl_mlx(3, 0x200 | vector)),           # delivery mode PMI
        (0x140, 0x01, st8(2, 3), nop_i(), nop_i()),
    ]


# After the PMI the main program marks its return and reads what SALE_PMI
# stored at _PMI_MARK.
_PMI_MAIN_TAIL = [
    (0x150, 0x01, nop_m(), adds(10, 0x5a, 0), nop_i()),
    (0x160, *movl_mlx(2, _PMI_MARK)),
    (0x170, 0x01, ld8(12, 2), nop_i(), nop_i()),
    (0x180, 0x10, nop_m(), nop_i(), br_cond(0x180, 0x180)),
]

_PMI_FIRMWARE = [
    (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
    (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    (_PMI_RETURN, 0x0a, break_m(0x100008), nop_m(), nop_i()),
    (_PMI_RETURN + 0x10, 0x10, nop_m(), nop_i(),
     br_cond(_PMI_RETURN + 0x10, _PMI_RETURN + 0x10)),
]

# SALE_PMI stores its vector at _PMI_MARK, uses its scratch GR30-31 and
# branches to BR0 (11.5.3).
_PMI_STORE_AND_RETURN = [
    (_PMI_HANDLER, *movl_mlx(30, _PMI_MARK)),
    (_PMI_HANDLER + 0x10, 0x01, st8(30, 24), adds(31, 0x33, 0), nop_i()),
    (_PMI_HANDLER + 0x20, 0x10, nop_m(), nop_i(), br_indirect(0)),
]

test_pmi_ipi_enters_sale_pmi = require_registers(
    "pmi_ipi_enters_sale_pmi", [
        *_pmi_setup(),
        (0x150, 0x10, nop_m(), nop_i(), br_cond(0x150, 0x150)),
        *_PMI_FIRMWARE,
        (_PMI_HANDLER, 0x01, mov_m_cr_gr(30, 19), nop_i(), nop_i()),  # iip
        (_PMI_HANDLER + 0x10, 0x01, mov_m_cr_gr(31, 23), nop_i(), nop_i()),
        (_PMI_HANDLER + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(_PMI_HANDLER + 0x20, _PMI_HANDLER + 0x20)),
    ], {
        "ip": _PMI_HANDLER + 0x20,
        "exception": IA64_EXCP_NONE,
        "psr": 0,
        "ar_rsc": 0,
        "b0": _PMI_RETURN,
        "b1": _PMI_B1,
        "r24": 1,
        "r25": _INIT_SAVE,
        "r26": _PMI_RSC,
        "r27": 0xa0,
        "r28": _PMI_B1,
        "r29": 1 | (1 << 6),
        "r30": 0x150,
        "r31": _PMI_IFS_IFM,
    }, entry=0x10)

# PSR.ic = 0 holds the PMI pending (Table 5-8); the srlz.d that makes
# PSR.ic = 1 visible lets it in on the next slot of the same bundle.
test_pmi_waits_for_psr_ic = require_registers(
    "pmi_waits_for_psr_ic", [
        *_pmi_setup(ic=False),
        *_nmi_spin(0x150, 2000),
        (0x190, 0x01, nop_m(), adds(9, 1, 0), nop_i()),
        (0x1a0, *movl_mlx(19, IA64_PSR_IC)),
        (0x1b0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0x1c0, 0x10, nop_m(), nop_i(), br_cond(0x1c0, 0x1c0)),
        *_PMI_FIRMWARE,
        (_PMI_HANDLER, 0x01, mov_m_cr_gr(30, 19), nop_i(), nop_i()),  # iip
        (_PMI_HANDLER + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(_PMI_HANDLER + 0x10, _PMI_HANDLER + 0x10)),
    ], {
        "ip": _PMI_HANDLER + 0x10,
        "exception": IA64_EXCP_NONE,
        "r9": 1,
        "r24": 1,
        "r30": 0x1b0,
    }, entry=0x10)

# The branch to BR0 puts back RSC, B0, B1 and the predicates from bank 0
# GR26-29 and resumes from IIP and IPSR, in bank 1 again.
test_pmi_returns_through_b0 = require_registers(
    "pmi_returns_through_b0", [
        *_pmi_setup(vector=2),
        *_PMI_MAIN_TAIL,
        *_PMI_FIRMWARE,
        *_PMI_STORE_AND_RETURN,
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "psr": IA64_PSR_IC | IA64_PSR_BN,
        "ar_rsc": _PMI_RSC,
        "b0": 0xa0,
        "b1": _PMI_B1,
        "p6": 1,
        "r10": 0x5a,
        "r12": 2,
        "r24": 0x24,
    }, entry=0x10)

# Vectors 4-15 are PAL's; PAL has no PMI work and returns at once.
test_pmi_pal_vector_returns_at_once = require_registers(
    "pmi_pal_vector_returns_at_once", [
        *_pmi_setup(vector=5),
        *_PMI_MAIN_TAIL,
        *_PMI_FIRMWARE,
        *_PMI_STORE_AND_RETURN,
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "psr": IA64_PSR_IC | IA64_PSR_BN,
        "r10": 0x5a,
        "r12": 0,
        "r24": 0x24,
    }, entry=0x10)

# A SAL vector before SAL registered its handler: PAL returns at once (11.5.1).
test_pmi_before_sale_pmi_returns_at_once = require_registers(
    "pmi_before_sale_pmi_returns_at_once", [
        *_pmi_setup(sal_entry=0),
        *_PMI_MAIN_TAIL,
        *_PMI_FIRMWARE,
        *_PMI_STORE_AND_RETURN,
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "psr": IA64_PSR_IC | IA64_PSR_BN,
        "r10": 0x5a,
        "r12": 0,
        "r24": 0x24,
    }, entry=0x10)

# PAL_COPY_PAL moves PALE_PMI, and with it the return point in BR0.
test_pmi_return_moves_with_pal_copy = require_registers(
    "pmi_return_moves_with_pal_copy", [
        (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x20, *movl_mlx(28, PAL_COPY_PAL)),
        (0x30, *movl_mlx(32, PAL_COPY_PAL)),
        (0x40, *movl_mlx(33, PAL_COPY_TARGET | (1 << 63))),
        (0x50, *movl_mlx(34, PAL_COPY_BUFFER_SIZE)),
        (0x60, *movl_mlx(35, 0)),
        (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, PAL_PROC_ENTRY)),
        (0x80, 0x00, nop_m(), addl(28, 0x20, 0), nop_i()),  # PMI_ENTRYPOINT
        (0x90, *movl_mlx(29, _PMI_HANDLER)),
        (0xa0, 0x00, nop_m(), addl(30, 0, 0), addl(31, 0, 0)),
        (0xb0, 0x10, nop_m(), nop_i(), br_call(0, 0xb0, PAL_PROC_ENTRY)),
        (0xc0, *movl_mlx(19, IA64_PSR_IC)),
        (0xd0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0xe0, *movl_mlx(2, (1 << 63) | 0xfee00000)),
        (0xf0, *movl_mlx(3, 0x201)),
        (0x100, 0x01, st8(2, 3), nop_i(), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0x110)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
        (_PMI_HANDLER, 0x10, nop_m(), nop_i(),
         br_cond(_PMI_HANDLER, _PMI_HANDLER)),
    ], {
        "ip": _PMI_HANDLER,
        "exception": IA64_EXCP_NONE,
        "b0": PAL_COPY_PROC + 0x20,
        "r24": 1,
    }, entry=0x10)

# Instruction breakpoints (SDM Vol. 2 7.1, 7.1.1): IBR0 holds the address,
# IBR1 x (bit 63), the privilege-level mask (bits 59:56) and the address mask
# (bits 55:0).  The setup arms the pair, sets PSR.ic and PSR.db and branches
# to the bundle at _IBR_TARGET; IBR.addr{3:0} is not compared.
_IBR_TARGET = 0x100
_IBR_X = 1 << 63
_IBR_PLM0 = 1 << 56
_IBR_FULL_MASK = 0x00ffffffffffffff


def _ibr_program(address, control, target, psr=IA64_PSR_IC | IA64_PSR_DB,
                 handler=None):
    bundles = [
        (0x10, *movl_mlx(2, address)),
        (0x20, *movl_mlx(3, control)),
        (0x30, 0x00, nop_m(), adds(4, 0, 0), adds(5, 1, 0)),
        (0x40, 0x00, mov_ibr_indexed_write(4, 2), nop_i(), nop_i()),
        (0x50, 0x00, mov_ibr_indexed_write(5, 3), nop_i(), nop_i()),
        (0x60, *movl_mlx(6, psr)),
        (0x70, 0x00, mov_m_gr_psrl(6), nop_i(), nop_i()),
        (0x80, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, _IBR_TARGET)),
        (_IBR_TARGET, *target),
        (_IBR_TARGET + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(_IBR_TARGET + 0x10, _IBR_TARGET + 0x10)),
    ]
    if handler is None:
        handler = [
            (IA64_DEBUG_VECTOR, 0x00, mov_m_cr_gr(14, 20), nop_i(), nop_i()),
            (IA64_DEBUG_VECTOR + 0x10, 0x00, mov_m_cr_gr(15, 17),
             nop_i(), nop_i()),
            (IA64_DEBUG_VECTOR + 0x20, 0x00, mov_m_cr_gr(16, 19),
             nop_i(), nop_i()),
            (IA64_DEBUG_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
             br_cond(IA64_DEBUG_VECTOR + 0x30, IA64_DEBUG_VECTOR + 0x30)),
        ]
    return bundles + handler


_IBR_TARGET_ADDS = (0x00, nop_m(), adds(20, 1, 20), nop_i())

test_ibr_instruction_debug_fault = require_registers(
    "ibr_instruction_debug_fault",
    _ibr_program(_IBR_TARGET | 0xf, _IBR_X | _IBR_PLM0 | _IBR_FULL_MASK,
                 _IBR_TARGET_ADDS),
    {"ip": IA64_DEBUG_VECTOR + 0x30, "r14": _IBR_TARGET,
     "r15": IA64_ISR_X, "r16": _IBR_TARGET, "r20": 0},
)

# Reported even when the qualifying predicate is false.
test_ibr_fault_on_false_predicate = require_registers(
    "ibr_fault_on_false_predicate",
    _ibr_program(_IBR_TARGET, _IBR_X | _IBR_PLM0 | _IBR_FULL_MASK,
                 (0x00, nop_m(), adds(20, 1, 20, qp=6), nop_i())),
    {"ip": IA64_DEBUG_VECTOR + 0x30, "r14": _IBR_TARGET,
     "r15": IA64_ISR_X, "r20": 0},
)

# Address bits whose mask bit is 0 are not compared.
test_ibr_mask_ignores_low_bits = require_registers(
    "ibr_mask_ignores_low_bits",
    _ibr_program(_IBR_TARGET | 0xf0,
                 _IBR_X | _IBR_PLM0 | (_IBR_FULL_MASK & ~0xff),
                 _IBR_TARGET_ADDS),
    {"ip": IA64_DEBUG_VECTOR + 0x30, "r14": _IBR_TARGET, "r20": 0},
)

# No match at a privilege level the mask leaves out, nor with PSR.db clear.
test_ibr_plm_excludes_cpl = require_registers(
    "ibr_plm_excludes_cpl",
    _ibr_program(_IBR_TARGET, _IBR_X | (0xe << 56) | _IBR_FULL_MASK,
                 _IBR_TARGET_ADDS),
    {"ip": _IBR_TARGET + 0x10, "r20": 1},
)

test_ibr_psr_db_clear_no_fault = require_registers(
    "ibr_psr_db_clear_no_fault",
    _ibr_program(_IBR_TARGET, _IBR_X | _IBR_PLM0 | _IBR_FULL_MASK,
                 _IBR_TARGET_ADDS, psr=IA64_PSR_IC),
    {"ip": _IBR_TARGET + 0x10, "r20": 1},
)

# Every instruction of the bundle faults in turn; a handler that returns with
# IPSR.id set lets that one instruction through (SDM Vol. 2 7.1).
test_ibr_psr_id_passes_one_instruction = require_registers(
    "ibr_psr_id_passes_one_instruction",
    _ibr_program(_IBR_TARGET, _IBR_X | _IBR_PLM0 | _IBR_FULL_MASK,
                 (0x08, adds(20, 1, 20), adds(21, 1, 21), adds(22, 1, 22)),
                 handler=[
        (IA64_DEBUG_VECTOR, 0x00, mov_m_cr_gr(16, 16), adds(30, 1, 30),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x10, 0x00, mov_m_cr_gr(15, 17), nop_i(),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x20, *movl_mlx(17, IA64_PSR_ID)),
        (IA64_DEBUG_VECTOR + 0x30, 0x00, nop_m(), or_reg(16, 16, 17),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x40, 0x00, mov_m_gr_cr(16, 16), nop_i(),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x50, 0x10, nop_m(), nop_i(), rfi_b()),
    ]),
    {"ip": _IBR_TARGET + 0x10, "r20": 1, "r21": 1, "r22": 1, "r30": 3,
     "r15": IA64_ISR_X | (2 << IA64_ISR_EI_SHIFT)},
)

# Data breakpoints (SDM Vol. 2 7.1.1, 7.1.2): DBR1 holds r (bit 63), w (bit
# 62), the privilege-level mask and the address mask.  The setup arms the
# pair, writes DCR, points r8 at data, sets PSR from psr and runs the bundles
# from _DBR_TARGET.  Data references are physical, so no TLB fault comes
# first.
_DBR_TARGET = 0x100
_DBR_DATA = 0xa000
_DBR_R = 1 << 63
_DBR_W = 1 << 62
_DBR_RW_PLM0 = _DBR_R | _DBR_W | _IBR_PLM0 | _IBR_FULL_MASK


def _dbr_program(address, control, targets, psr=IA64_PSR_IC | IA64_PSR_DB,
                 data=_DBR_DATA, dcr=0, handler=None):
    bundles = [
        (0x10, *movl_mlx(2, address)),
        (0x20, *movl_mlx(3, control)),
        (0x30, 0x00, nop_m(), adds(4, 0, 0), adds(5, 1, 0)),
        (0x40, 0x00, mov_dbr_indexed_write(4, 2), nop_i(), nop_i()),
        (0x50, 0x00, mov_dbr_indexed_write(5, 3), nop_i(), nop_i()),
        (0x60, *movl_mlx(7, dcr)),
        (0x70, 0x00, mov_m_gr_cr(7, 0), nop_i(), nop_i()),
        (0x80, *movl_mlx(8, data)),
        (0x90, *movl_mlx(6, psr)),
        (0xa0, 0x00, mov_m_gr_psrl(6), nop_i(), nop_i()),
        (0xb0, 0x00, srlz_i(), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, _DBR_TARGET)),
    ]
    end = _DBR_TARGET + 0x10 * len(targets)
    bundles += [(_DBR_TARGET + 0x10 * i, *bundle)
                for i, bundle in enumerate(targets)]
    bundles.append((end, 0x10, nop_m(), nop_i(), br_cond(end, end)))
    if handler is None:
        handler = [
            (IA64_DEBUG_VECTOR, 0x00, mov_m_cr_gr(14, 20), nop_i(), nop_i()),
            (IA64_DEBUG_VECTOR + 0x10, 0x00, mov_m_cr_gr(15, 17),
             nop_i(), nop_i()),
            (IA64_DEBUG_VECTOR + 0x20, 0x00, mov_m_cr_gr(16, 19),
             nop_i(), nop_i()),
            (IA64_DEBUG_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
             br_cond(IA64_DEBUG_VECTOR + 0x30, IA64_DEBUG_VECTOR + 0x30)),
        ]
    return bundles + handler


def _dbr_fault(ifa, isr, iip=_DBR_TARGET, **extra):
    return {"ip": IA64_DEBUG_VECTOR + 0x30, "r14": ifa, "r15": isr,
            "r16": iip, **extra}


def _dbr_no_fault(count, **extra):
    return {"ip": _DBR_TARGET + 0x10 * count, **extra}


def _dbr_body(insn):
    return (0x00, insn, adds(20, 1, 20), nop_i())


test_dbr_load_data_debug_fault = require_registers(
    "dbr_load_data_debug_fault",
    _dbr_program(_DBR_DATA, _DBR_R | _IBR_PLM0 | _IBR_FULL_MASK,
                 [_dbr_body(ld8(9, 8))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_R, r20=0),
)

# DBR.r alone ignores stores and DBR.w alone ignores loads.
test_dbr_access_kind_selects_enable = require_registers(
    "dbr_access_kind_selects_enable",
    _dbr_program(_DBR_DATA, _DBR_R | _IBR_PLM0 | _IBR_FULL_MASK,
                 [_dbr_body(st8(8, 0))]),
    _dbr_no_fault(1, r20=1),
)

test_dbr_store_data_debug_fault = require_registers(
    "dbr_store_data_debug_fault",
    _dbr_program(_DBR_DATA, _DBR_W | _IBR_PLM0 | _IBR_FULL_MASK,
                 [_dbr_body(ld8(9, 8)), _dbr_body(st8(8, 0))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_W, iip=_DBR_TARGET + 0x10, r20=1),
)

# An aligned reference matches on any byte of its datum, and only there.
test_dbr_matches_any_byte_of_datum = require_registers(
    "dbr_matches_any_byte_of_datum",
    _dbr_program(_DBR_DATA + 5, _DBR_RW_PLM0,
                 [_dbr_body(ld4(9, 8)), _dbr_body(ld8(9, 8))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_R, iip=_DBR_TARGET + 0x10, r20=1),
)

# Address bits whose mask bit is 0 are not compared.
test_dbr_mask_ignores_low_bits = require_registers(
    "dbr_mask_ignores_low_bits",
    _dbr_program(_DBR_DATA + 0xc0,
                 _DBR_R | _IBR_PLM0 | (_IBR_FULL_MASK & ~0xff),
                 [_dbr_body(ld1(9, 8))], data=_DBR_DATA + 0x31),
    _dbr_fault(_DBR_DATA + 0x31, IA64_ISR_R),
)

test_dbr_plm_excludes_cpl = require_registers(
    "dbr_plm_excludes_cpl",
    _dbr_program(_DBR_DATA, _DBR_R | _DBR_W | (0xe << 56) | _IBR_FULL_MASK,
                 [_dbr_body(ld8(9, 8))]),
    _dbr_no_fault(1, r20=1),
)

test_dbr_false_predicate_no_fault = require_registers(
    "dbr_false_predicate_no_fault",
    _dbr_program(_DBR_DATA, _DBR_RW_PLM0,
                 [_dbr_body(ld8(9, 8, qp=6))]),
    _dbr_no_fault(1, r20=1),
)

# Data Debug outranks Unaligned Data Reference (SDM Vol. 2 Table 5-6); an
# unaligned reference matches on the bytes it accesses, here its last one.
test_dbr_precedes_unaligned_reference = require_registers(
    "dbr_precedes_unaligned_reference",
    _dbr_program(_DBR_DATA + 8, _DBR_RW_PLM0, [_dbr_body(ld8(9, 8))],
                 psr=IA64_PSR_IC | IA64_PSR_DB | IA64_PSR_AC,
                 data=_DBR_DATA + 1),
    _dbr_fault(_DBR_DATA + 1, IA64_ISR_R),
)

# An unaligned 10-byte ldfe does not match on the unaccessed rest of the
# 16 bytes it would take aligned.
test_dbr_unaligned_ldfe_ignores_slot_padding = require_registers(
    "dbr_unaligned_ldfe_ignores_slot_padding",
    _dbr_program(_DBR_DATA + 12, _DBR_RW_PLM0, [_dbr_body(ldfe(6, 8))],
                 data=_DBR_DATA + 1),
    _dbr_no_fault(1, r20=1),
)

test_dbr_aligned_ldfe_matches_slot_padding = require_registers(
    "dbr_aligned_ldfe_matches_slot_padding",
    _dbr_program(_DBR_DATA + 12, _DBR_RW_PLM0, [_dbr_body(ldfe(6, 8))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_R),
)

# Itanium 2 takes Data Debug on any access across 16 bytes while a pair is
# enabled for it, whatever the address (251110-003 12.3); Merced compares
# the address. Without a Data Debug fault, both take Unaligned Data
# Reference for this ld2.
_DBR_CROSS16_BODY = [_dbr_body(ld2(9, 8))]
_DBR_UNALIGNED_SPIN = [
    (IA64_UNALIGNED_VECTOR, 0x10, nop_m(), nop_i(),
     br_cond(IA64_UNALIGNED_VECTOR, IA64_UNALIGNED_VECTOR)),
]


def _dbr_cross16_program(control):
    return _dbr_program(_DBR_DATA + 0x100, control, _DBR_CROSS16_BODY,
                        data=_DBR_DATA + 0xf) + _DBR_UNALIGNED_SPIN


test_dbr_madison_cross16_ignores_address = require_registers(
    "dbr_madison_cross16_ignores_address",
    _dbr_cross16_program(_DBR_R | _IBR_PLM0 | _IBR_FULL_MASK),
    _dbr_fault(_DBR_DATA + 0xf, IA64_ISR_R), cpu="madison",
)

test_dbr_madison_cross16_needs_enabled_pair = require_registers(
    "dbr_madison_cross16_needs_enabled_pair",
    _dbr_cross16_program(_DBR_W | _IBR_PLM0 | _IBR_FULL_MASK),
    {"ip": IA64_UNALIGNED_VECTOR, "r20": 0}, cpu="madison",
)

test_dbr_merced_cross16_compares_address = require_registers(
    "dbr_merced_cross16_compares_address",
    _dbr_cross16_program(_DBR_R | _IBR_PLM0 | _IBR_FULL_MASK),
    {"ip": IA64_UNALIGNED_VECTOR, "r20": 0}, cpu="merced",
)

test_dbr_semaphore_reports_read_and_write = require_registers(
    "dbr_semaphore_reports_read_and_write",
    _dbr_program(_DBR_DATA, _DBR_W | _IBR_PLM0 | _IBR_FULL_MASK,
                 [_dbr_body(xchg(3, 9, 8, 0))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_R | IA64_ISR_W),
)

# A handler that returns with IPSR.dd set lets the one load through.
test_dbr_psr_dd_passes_one_instruction = require_registers(
    "dbr_psr_dd_passes_one_instruction",
    _dbr_program(_DBR_DATA, _DBR_RW_PLM0,
                 [_dbr_body(ld8(9, 8)), _dbr_body(ld8(9, 8))],
                 handler=[
        (IA64_DEBUG_VECTOR, 0x00, mov_m_cr_gr(16, 16), adds(30, 1, 30),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x10, *movl_mlx(17, IA64_PSR_DD)),
        (IA64_DEBUG_VECTOR + 0x20, 0x00, nop_m(), or_reg(16, 16, 17),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x30, 0x00, mov_m_gr_cr(16, 16), nop_i(),
         nop_i()),
        (IA64_DEBUG_VECTOR + 0x40, 0x10, nop_m(), nop_i(), rfi_b()),
    ]),
    _dbr_no_fault(2, r20=2, r30=2),
)

# A speculative load takes the fault with ISR.sp unless DCR.dd defers it.
test_dbr_speculative_load_fault = require_registers(
    "dbr_speculative_load_fault",
    _dbr_program(_DBR_DATA, _DBR_RW_PLM0, [_dbr_body(ld8_s(9, 8))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_R | IA64_ISR_SP),
)

# DCR.dd defers only while PSR.it and ITLB.ed are both 1 (SDM Vol. 2
# Table 5-4); this program runs with PSR.it = 0.
test_dbr_speculative_load_dcr_dd_needs_psr_it = require_registers(
    "dbr_speculative_load_dcr_dd_needs_psr_it",
    _dbr_program(_DBR_DATA, _DBR_RW_PLM0, [_dbr_body(ld8_s(9, 8))],
                 dcr=IA64_DCR_DD),
    _dbr_fault(_DBR_DATA, IA64_ISR_R | IA64_ISR_SP),
)

# probe.fault and lfetch.fault report as non-access instructions 5 and 4;
# the non-faulting lfetch reports nothing (SDM Vol. 2 7.1.2).
test_dbr_probe_fault_non_access = require_registers(
    "dbr_probe_fault_non_access",
    _dbr_program(_DBR_DATA, _DBR_W | _IBR_PLM0 | _IBR_FULL_MASK,
                 [_dbr_body(probe_w_fault(8, 0))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_NA | IA64_ISR_W | 5),
)

test_dbr_lfetch_fault_non_access = require_registers(
    "dbr_lfetch_fault_non_access",
    _dbr_program(_DBR_DATA, _DBR_RW_PLM0,
                 [_dbr_body(lfetch(8)), _dbr_body(lfetch_fault(8))]),
    _dbr_fault(_DBR_DATA, IA64_ISR_NA | IA64_ISR_R | 4,
               iip=_DBR_TARGET + 0x10, r20=1),
)

test_dbr_psr_db_clear_no_fault = require_registers(
    "dbr_psr_db_clear_no_fault",
    _dbr_program(_DBR_DATA, _DBR_RW_PLM0, [_dbr_body(ld8(9, 8))],
                 psr=IA64_PSR_IC),
    _dbr_no_fault(1, r20=1),
)

CASE_NAMES = (
    'fcmp_unc_disabled_fp_preserves_predicates',
    'fclass_unc_disabled_fp_preserves_predicates',
    'fcmp_unc_qualified_disabled_fp_preserves_predicates',
    'fclass_unc_qualified_disabled_fp_preserves_predicates',
    'cflg_reserved_high_field_faults',
    'cflg_pl0_write_reads_back',
    'cflg_write_requires_privilege',
    'eflag_pl3_preserves_privileged_fields',
    'eflag_pl3_iopl3_writes_if',
    'eflag_pl0_writes_privileged_fields',
    'single_step_mlx_reports_completed_slot2',
    'single_step_mlx_reports_completed_slot2_merced',
    'single_step_long_branch_reports_completed_slot2',
    'reserved_template_preserves_restart_slot1',
    'reserved_template_preserves_restart_slot2',
    'ibr_instruction_debug_fault',
    'ibr_fault_on_false_predicate',
    'ibr_mask_ignores_low_bits',
    'ibr_plm_excludes_cpl',
    'ibr_psr_db_clear_no_fault',
    'ibr_psr_id_passes_one_instruction',
    'dbr_load_data_debug_fault',
    'dbr_access_kind_selects_enable',
    'dbr_store_data_debug_fault',
    'dbr_matches_any_byte_of_datum',
    'dbr_mask_ignores_low_bits',
    'dbr_plm_excludes_cpl',
    'dbr_false_predicate_no_fault',
    'dbr_precedes_unaligned_reference',
    'dbr_unaligned_ldfe_ignores_slot_padding',
    'dbr_aligned_ldfe_matches_slot_padding',
    'dbr_madison_cross16_ignores_address',
    'dbr_madison_cross16_needs_enabled_pair',
    'dbr_merced_cross16_compares_address',
    'dbr_semaphore_reports_read_and_write',
    'dbr_psr_dd_passes_one_instruction',
    'dbr_speculative_load_fault',
    'dbr_speculative_load_dcr_dd_needs_psr_it',
    'dbr_probe_fault_non_access',
    'dbr_lfetch_fault_non_access',
    'dbr_psr_db_clear_no_fault',
    'lrr_active_low_pin_asserted_when_low',
    'xtpr_redirects_interprocessor_interrupt',
    'xtpr_redirects_lowest_priority_message',
    'xtpr_redirects_hinted_message',
    'xtpr_redirects_lowest_priority_interrupt',
    'pmi_ipi_enters_sale_pmi',
    'pmi_waits_for_psr_ic',
    'pmi_returns_through_b0',
    'pmi_pal_vector_returns_at_once',
    'pmi_before_sale_pmi_returns_at_once',
    'pmi_return_moves_with_pal_copy',
    'init_ipi_enters_pale_init',
    'init_with_psr_ic_collects',
    'init_waits_for_psr_mc',
    'pal_mc_resume_returns_from_init',
    'ipis_during_break_faults_all_arrive',
    'nmi_waits_for_psr_i',
    'nmi_wakes_pal_halt_light_with_psr_i_clear',

    'ar_itc_advances_in_guest_loop',
    'armed_itm_match_pends_before_past_itm_write',
    'armed_itm_match_shows_in_irr',
    'armed_itm_match_survives_itc_write_back',
    'armed_itm_match_survives_itv_mask',
    'async_timer_interrupt_enters_ivt',
    'async_timer_interrupt_never_resumes_mlx_slot2',
    'async_timer_interrupt_preserves_bank1_grs',
    'async_timer_interrupt_records_boundary_ri',
    'br_ia_preserves_rf_and_psr_id_until_target_completes',
    'br_ia_single_step_trap',
    'br_ia_taken_branch_trap_precedes_single_step',
    'br_ia_unimplemented_target_preserves_64bit_iip',
    'br_ret_lower_privilege_precedes_taken_branch_and_single_step',
    'br_ret_lower_privilege_transfer_trap',
    'br_ret_taken_branch_trap_precedes_frame_restore_fault',
    'native_single_step_not_taken_on_rfi',
    'native_single_step_traps_predicated_off_instruction',
    'native_taken_branch_precedes_single_step',
    'native_uia_trap_precedes_taken_branch_and_single_step',
    'uia_trap_past_the_edge_slot2',
    'uia_trap_past_the_edge_empty_slot2',
    'uia_trap_past_the_edge_mlx',
    'uia_trap_past_the_edge_single_step',
    'brl_to_unimplemented_address_traps_in_slot2',
    'rfi_to_unimplemented_address_traps_on_rfi',
    'native_taken_branch_trap_skips_not_taken_branch',
    'break_preserves_ifa_and_records_iim_isr',
    'cloop_zero_st1_timer_interrupts_batched_loop',
    'counted_self_loop_fault_has_slot1_ri',
    'ri_fault_in_slot1_after_unobserving_slot',
    'ri_fault_in_slot1_reuses_stored_slot',
    'ri_fault_after_counted_self_loop_exit',
    'cover_saves_interrupted_cfm_to_ifs',
    'exception_break',
    'exception_break_f',
    'exception_break_b_iim_zero',
    'exception_break_x',
    'exception_clears_ifs_keeps_cfm',
    'exception_entry_initializes_psr',
    'exception_illegal',
    'exception_illegal_enters_general_vector',
    'exception_records_slot_ri',
    'exception_reserved_template',
    'exception_syscall_break',
    'exception_unaligned',
    'exception_unaligned_ic0_preserves_ifa',
    'exception_unaligned_sets_ifa_isr',
    'exception_unaligned_slot1_uses_psr_ri',
    'unaligned_ac_clear_no_page_cross_loads',
    'unaligned_ac_set_no_page_cross_faults',
    'future_itm_rearm_preserves_pended_timer_irr',
    'future_itm_rearm_uses_latest_deadline',
    'iipa_preserved_for_rfi_to_fault',
    'iipa_reports_current_bundle_after_prior_slot_success',
    'iipa_reports_previous_successful_bundle_for_slot0_fault',
    'ia32_dfh_faults_first_target_instruction',
    'ia32_fisttp_intercepts_before_cr0_em',
    'ia32_dbr_overlap_raises_post_instruction_trap',
    'ia32_eflag_tf_traps_after_one_instruction_and_resumes',
    'ia32_flag_writeback_does_not_enable_single_step',
    'ia32_pop_edx_does_not_intercept_as_pop_ss',
    'ia32_pop_ss_system_flag_intercept_is_post_instruction',
    'ia32_data_access_wraps_at_4g',
    'ia32_data_breakpoint_matches_wrapped_byte_at_4g',
    'ia32_data_tlb_fault_precedes_alignment_check',
    'ia32_cflg_io_clear_denies_failed_iopl',
    'ia32_cross_page_cs_limit_at_boundary_precedes_second_page_tlb',
    'ia32_cross_page_instruction_tlb_fault_records_instruction_start',
    'ia32_cross_page_tlb_precedes_later_cs_limit',
    'ia32_dfl_faults_first_x87_instruction',
    'ia32_ds_operand_crossing_limit_faults',
    'ia32_flat_cs_psr_ss_traps_after_one_instruction',
    'ia32_flat_cs_eflag_tf_traps_after_one_instruction',
    'ia32_flat_cs_ibr_instruction_breakpoint_fault',
    'ia32_flat_cs_taken_branch_clears_rf_and_psr_id',
    'ia32_flat_cs_not_taken_branch_clears_rf_and_psr_id',
    'ia32_flat_cs_gate_intercept_reports_concurrent_debug_traps',
    'ia32_flat_cs_dfh_faults_first_target_instruction',
    'ia32_flat_cs_dfl_faults_first_x87_instruction',
    'ia32_flat_cs_taken_branch_trap',
    'ia32_flat_cs_first_completion_clears_rf',
    'ia32_flat_cs_first_completion_clears_psr_id',
    'ia32_flat_cs_retf_to_cpl3_updates_psr_cpl',
    'ia32_cs_limit_shrink_selects_checked_tb',
    'ia32_cs_not_accessed_selects_checked_tb',
    'ia32_psr_dt_change_selects_new_tb',
    'ia32_flat_ds_psr_ac_faults',
    'ia32_flat_ds_eflags_ac_faults_at_cpl3',
    'ia32_flat_ds_data_breakpoint_traps',
    'ia32_flat_read_only_ds_store_faults',
    'ia32_flat_expand_down_ds_load_faults',
    'ia32_flat_code_ds_store_faults',
    'ia32_flat_ss_wrong_dpl_push_faults',
    'ia32_flat_system_ds_load_faults',
    'ia32_flat_not_present_ds_load_faults',
    'ia32_flat_not_accessed_ds_load_faults',
    'ia32_16bit_mov_ds_limits_same_tb',
    'ia32_vm86_big_ss_push_faults',
    'ia32_call_past_limit_keeps_stack',
    'ia32_indirect_jmp_past_limit_faults_at_branch',
    'ia32_ret_past_limit_keeps_stack',
    'ia32_loop_past_limit_keeps_count',
    'ia32_jcc_past_limit_faults_if_taken',
    'ia32_far_call_past_limit_error_code',
    'ia32_16bit_ip_wraps',
    'ia32_16bit_ip_wraps_after_int',
    'ia32_16bit_ip_wraps_after_jmpe',
    'ia32_jmpe_pending_fp_error_ip',
    'ia32_maskmovq_zero_mask_limit_fault',
    'ia32_maskmovq_limit_fault_stores_nothing',
    'ia32_pop_m_esp_base_on_16bit_stack',
    'ia32_ins_port_fault_keeps_memory',
    'ia32_cvtps2pi_cflg_em_is_invalid_opcode',
    'ia32_cvtpi2ps_cflg_ts_is_not_available',
    'ia32_cvtpi2ps_memory_ignores_pending_fp_error',
    'ia32_cvtps2pi_reports_pending_fp_error',
    'ia32_cvtps2pi_simd_exception_enters_mmx',
    'ia32_cvtps2pi_tlb_miss_keeps_x87_state',
    'ia32_dfl_and_dfh_report_high',
    'ia32_call_gate_rpl_precedes_intercept',
    'ia32_call_gate_not_present_precedes_intercept',
    'ia32_external_interrupt_iipa',
    'ia32_fs_limit_checked_with_psr_dt',
    'ia32_flat_movaps_alignment_precedes_tlb_miss',
    'ia32_flat_pop_m_probes_destination_first',
    'ia32_flat_rmw_reports_write_miss',
    'ia32_pushf_fault_keeps_flags',
    'ia32_popf_fault_keeps_flags',
    'ia32_setcc_fault_keeps_flags',
    'ia32_pop_m_destination_checked_against_ds',
    'ia32_hint_operands_skip_unmapped_page',
    'ia32_hint_operands_skip_read_only_page',
    'ia32_ud1_unmapped_operand_intercepts',
    'ia32_ud0_unmapped_operand_intercepts',
    'ia32_pause_psr_ss_traps_after_it',
    'ia32_pause_clears_psr_id',
    'ia32_flat_movaps_store_alignment_precedes_tlb_miss',
    'ia32_flat_aligned_movaps_tlb_miss',
    'ia32_flat_misaligned_mapped_movaps_faults',
    'ia32_flat_movups_tlb_miss',
    'ia32_ldmxcsr_unmasked_exception_faults_in_same_tb',
    'ia32_fxrstor_unmasked_exception_faults_in_same_tb',
    'ia32_gate_intercept_reports_concurrent_debug_traps',
    'ia32_gdt_descriptor_read_triggers_data_breakpoint',
    'ia32_gdt_descriptor_read_wraps_at_4g',
    'ia32_gdt_reference_rejects_non_system_descriptor',
    'ia32_high_iobase_read_triggers_data_breakpoint',
    'ia32_ibr_precedes_start_page_instruction_tlb_fault',
    'ia32_int3_clears_rf_and_psr_id_after_completion',
    'ia32_int_n_raises_ia32_interrupt',
    'ia32_rdmsr_intercept_after_other_instructions',
    'ia32_in_port_tlb_fault_after_other_instructions',
    'ia32_illegal_x87_opcode_intercepts_with_cr0_em',
    'ia32_amd_prefetch_opcode_intercepts',
    'ia32_instruction_intercept_records_prefix_and_opcode',
    'ia32_int1_intercept_records_opcode',
    'ia32_instruction_fetch_wraps_at_4g',
    'ia32_instruction_tlb_fault_records_unaligned_instruction_start',
    'ia32_instruction_crossing_cs_limit_faults',
    'ia32_ibr_instruction_breakpoint_fault',
    'ia32_invalid_csd_faults_at_target_fetch',
    'ia32_io_access_crosses_port_ffff_without_wrapping',
    'ia32_io_eflag_ac_does_not_check_alignment',
    'ia32_io_psr_ac_unaligned_word_sets_ifa',
    'ia32_jmpe_reports_concurrent_data_breakpoint',
    'ia32_ldt_reference_requires_present_system_descriptor',
    'ia32_lock_check_allows_aligned_writeback_xchg',
    'ia32_lock_intercept_on_8byte_boundary_crossing',
    'ia32_locked_rmw_triggers_read_data_breakpoint',
    'ia32_ldmxcsr_rejects_reserved_madison_bit',
    'ia32_masked_sse_exception_commits_result_and_status',
    'ia32_maskmovq_triggers_data_breakpoint',
    'ia32_psr_ac_unaligned_dword_sets_ifa',
    'ia32_psr_ac_unaligned_xchg_sets_ifa',
    'ia32_psr_ss_traps_after_one_instruction_and_resumes',
    'ia32_read_only_ds_rejects_store',
    'ia32_rep_dbr_traps_after_matching_iteration',
    'ia32_rep_fault_sets_rf_for_restart',
    'ia32_rep_final_iteration_trap_advances_ip_and_clears_rf',
    'ia32_fxrstor_reserved_mxcsr_is_precise',
    'ia32_ss_dpl_mismatch_faults_push',
    'ia32_stack_access_wraps_at_4g',
    'ia32_stack_push_triggers_data_breakpoint',
    'ia32_sti_system_flag_intercept_is_post_instruction',
    'ia32_not_taken_branch_clears_rf_and_psr_id',
    'ia32_taken_branch_clears_rf_and_psr_id',
    'ia32_tss_io_bitmap_allows_and_denies_ports',
    'ia32_tss_reference_rejects_non_system_descriptor',
    'ia32_unmasked_sse_exception_is_masked_without_cflg_mmxex',
    'ia32_unmasked_sse_exception_is_precise_vector19',
    'ia32_unaligned_gdt_obeys_psr_ac',
    'ia32_unaligned_movaps_raises_gpf',
    'ia32_vip_vif_code_fetch_faults_before_instruction',
    'ia32_vip_vif_precedes_start_page_instruction_tlb_fault',
    'ia32_x87_data_access_wraps_at_4g',
    'ia32_x87_operand_crossing_ds_limit_faults',
    'ia32_fxsave_checks_entire_512_byte_segment_operand',
    'ia32_bound_checks_second_element_against_segment_limit',
    'invalid_itv_vector_is_ignored',
    'masked_itv_discards_due_timer',
    'masking_itv_preserves_pended_timer_irr',
    'mov_from_psr_does_not_copy_execution_slot_to_rfi',
    'mov_pkr_does_not_alias_interruption_crs',
    'mov_to_iipa_establishes_last_ip_for_rfi_to_fault',
    'mov_to_irr_illegal',
    'mov_to_ivr_illegal',
    'mov_to_read_only_cr_predicate_false',
    'nested_exception_keeps_handler_interruption_state',
    'nested_exception_keeps_handler_return_state',
    'past_itm_does_not_fire',
    'past_itm_reprogram_cancels_future_deadline',
    'past_rearmed_itm_does_not_interrupt',
    'rfi_ignores_iip_low_bits',
    'rfi_restores_interrupted_bsp_after_cover',
    'rfi_resumes_at_ipsr_ri_slot',
    'rfi_retries_interrupted_current_frame_fill',
    'rfi_target_rse_fill_fault_uses_restored_psr',
    'rfi_to_mlx_slot2_illegal_operation',
    'rfi_montecito_native_ia32_disabled_fault',
    'rfi_montecito_uncollected_transition_preserves_target',
    'rfi_to_ia32_clears_fault_suppression_but_preserves_psr_id',
    'rfi_to_ia32_taken_branch_trap_records_byte_ips',
    'rfi_to_ia32_unimplemented_target_preserves_64bit_iip',
    'rse_large_frame_timer_rfi_preserves_high_caller_local',
    'repeated_timer_rfi_preserves_word_rmw',
    'timer_cover_rfi_preserves_large_frame_halfword_rmw',
    'timer_interrupt_preserves_banked_word_rmw',
    'sapic_extint_masks_external_until_eoi',
    'lint0_follows_lrr0_mask_and_extint',
    'sapic_same_class_higher_vector_preempts',
    'timer_interrupt_exits_chained_loop_after_virtual_deadline',
    'tpr_mmi_masks_timer_until_cleared',
    'tpr_unmask_delivers_by_srlz_d',
    'mov_to_tpr_reserved_bits_fault',
    'tpr_preserves_mmi_and_mic',
    'unimplemented_physical_instruction_traps',
    'pending_interrupt_taken_after_ssm',
    'pending_interrupt_taken_after_ssm_ic_srlz',
    'pending_interrupt_taken_after_mov_psr_l',
    'pending_interrupt_taken_after_tpr_srlz',
    'pending_interrupt_taken_after_rfi',
    'itc_read_storm_keeps_virtual_time_rate',
    'itc_read_storm_keeps_virtual_time_rate_merced',
    'itc_reads_at_one_virtual_instant_agree',
    'itc_reads_at_one_virtual_instant_agree_merced',
    'sapic_ivr_irr_reads_under_icount',
)

CASE_METADATA = {
    'async_timer_interrupt_enters_ivt': CaseMetadata(nonterminal_effect_loop=True),
    'async_timer_interrupt_preserves_bank1_grs': CaseMetadata(nonterminal_effect_loop=True),
    'async_timer_interrupt_records_boundary_ri': CaseMetadata(nonterminal_effect_loop=True),
    'future_itm_rearm_preserves_pended_timer_irr': CaseMetadata(nonterminal_effect_loop=True),
    'invalid_itv_vector_is_ignored': CaseMetadata(nonterminal_effect_loop=True),
    'itc_read_storm_keeps_virtual_time_rate': CaseMetadata(
        required_features=frozenset({"icount"})),
    'itc_read_storm_keeps_virtual_time_rate_merced': CaseMetadata(
        required_features=frozenset({"icount", "cpu-model:merced"})),
    'itc_reads_at_one_virtual_instant_agree': CaseMetadata(
        required_features=frozenset({"icount"})),
    'itc_reads_at_one_virtual_instant_agree_merced': CaseMetadata(
        required_features=frozenset({"icount", "cpu-model:merced"})),
    'sapic_ivr_irr_reads_under_icount': CaseMetadata(
        required_features=frozenset({"icount"})),
    'masked_itv_discards_due_timer': CaseMetadata(nonterminal_effect_loop=True),
    'masking_itv_preserves_pended_timer_irr': CaseMetadata(nonterminal_effect_loop=True),
    'past_itm_does_not_fire': CaseMetadata(nonterminal_effect_loop=True),
    'br_ret_taken_branch_trap_precedes_frame_restore_fault': CaseMetadata(nonterminal_effect_loop=True),
    'rfi_target_rse_fill_fault_uses_restored_psr': CaseMetadata(nonterminal_effect_loop=True),
}

CASE_ALIASES = {
}

CASES = bind_cases(GROUP, CASE_NAMES, globals(),
                   aliases=CASE_ALIASES,
                   metadata=CASE_METADATA)
