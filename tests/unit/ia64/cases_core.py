"""Core integer, branch, system, and decode microprograms."""

from __future__ import annotations

from .case import (CaseMetadata, CaseObservation, bind_cases)
from .encoding import (
    HIGH_TR_BASE,
    IA64_EXCP_BREAK,
    IA64_EXCP_ILLEGAL,
    IA64_EXCP_NONE,
    IA64_EXCP_PRIVILEGED_OP,
    IA64_EXCP_RESERVED_REG_FIELD,
    IA64_EXCP_VIRTUALIZATION,
    IA64_GENERAL_VECTOR,
    IA64_ISR_EI_SHIFT,
    IA64_PSR_AC,
    IA64_PSR_BN,
    IA64_PSR_CPL3,
    IA64_PSR_DI,
    IA64_PSR_I,
    IA64_PSR_IC,
    IA64_PSR_IS,
    IA64_PSR_MC,
    IA64_PSR_SI,
    IA64_PSR_SP,
    IA64_PSR_UP,
    IA64_PSR_PP,
    IA64_CR_PMV,
    IA64_CR_SAPIC_EOI,
    IA64_CR_SAPIC_IVR,
    IA64_CR_SAPIC_TPR,
    bundle_words,
    st1_postinc,
    st8,
    ld8_fill_postinc,
    rfi_b,
    UINT64_MAX,
    _strcpy_pipeline_data,
    add,
    addl,
    addp4,
    addp4_imm,
    adds,
    alloc,
    alloc_m,
    andcm_imm,
    bitfield,
    br_call,
    br_call_indirect,
    br_cloop,
    br_cond,
    br_ctop_few,
    br_ctop_many,
    br_indirect,
    cover_b,
    br_ret,
    br_wexit,
    br_wtop,
    break_b,
    brl_call_mlx,
    brl_cond_mlx,
    brp_loop_imp,
    brp_sptk,
    bsw0,
    bsw1,
    chk_s_i,
    clrrrb_b,
    clrrrb_pr_b,
    clz,
    cmp4_eq_and,
    cmp4_eq_and_imm,
    cmp4_eq_imm,
    cmp4_eq_or,
    cmp4_eq_or_imm,
    cmp4_eq_unc_imm,
    cmp4_ge_or_andcm,
    cmp4_lt_unc,
    cmp4_ltu_imm,
    cmp4_ltu_unc,
    cmp4_ltu_unc_imm,
    cmp4_ne_and_imm,
    cmp4_ne_or,
    cmp4_ne_or_andcm,
    cmp4_ne_or_imm,
    cmp_eq_and,
    cmp_eq_and_imm,
    cmp_eq_imm,
    cmp_eq_or_imm,
    cmp_ge_and,
    cmp_ge_or,
    cmp_ge_or_andcm_issue_raw,
    cmp_ge_or_issue_raw,
    cmp_gt_and,
    cmp_le_or,
    cmp_lt_unc_imm,
    cmp_ltu_imm,
    cmp_ltu_unc,
    cmp_ne_and,
    cmp_ne_and_imm,
    cmp_ne_or_andcm,
    cmp_ne_or_andcm_imm,
    cmp_ne_or_imm,
    chk_a_nc_m,
    czx1_l,
    czx1_r,
    czx2_l,
    czx2_r,
    dep,
    depz_imm,
    depz_reg,
    dtr_setup_bundles,
    epc_b,
    extr,
    extr_u,
    fc_i,
    fwb,
    hint_b,
    hint_i,
    hint_m,
    hint_x_mlx,
    ia32_bundle,
    ia32_environment_bundles,
    IA32_TEST_CSD,
    ip_relative_branch_btype,
    ld1,
    ld4,
    ld4_postinc,
    ld8,
    ld8_a,
    ld8_postinc,
    ld8_s_postinc,
    mf,
    mix1_l,
    mix1_r,
    mix2_l,
    mix2_r,
    mix4_l,
    mix4_r,
    mov_ar,
    mov_ar_lc,
    mov_b_gr,
    mov_br_gr,
    mov_cpuid,
    mov_dahr_read,
    mov_dbr_indexed_read,
    mov_dbr_indexed_write,
    mov_gr_b,
    mov_gr_pr,
    mov_gr_psr_full,
    mov_grpmc_indexed,
    mov_grpmd_indexed,
    mov_i_ar_gr,
    mov_i_imm_ar,
    mov_ibr_indexed_read,
    mov_ibr_indexed_write,
    mov_ip,
    mov_lc_gr,
    mov_lc_imm,
    mov_m_ar_gr,
    mov_m_gr_ar,
    mov_m_cr_gr,
    mov_m_gr_cr,
    mov_m_gr_psr_um,
    mov_m_gr_psrl,
    mov_m_imm_ar,
    mov_m_psr_gr,
    mov_m_psr_um_gr,
    mov_msr_read,
    mov_msr_write,
    mov_pmcgr_indexed,
    mov_pmdgr_indexed,
    mov_pr_gr,
    mov_pr_rot_imm,
    mov_rr_read,
    movl_mlx,
    mpy4,
    mpyshl4,
    mux1,
    mux1_rev,
    mux2,
    nop_b,
    nop_f,
    nop_i,
    nop_m,
    nop_x,
    nop_x_mlx,
    op,
    pack2_sss,
    pack2_uss,
    pack4_sss,
    padd1,
    pavg,
    pavgsub,
    pcmp1_eq,
    pmax1_u,
    pmax2,
    pmin1_u,
    pmin2,
    pmpy2,
    pmpyshr2,
    popcnt,
    psad1,
    pshl2,
    pshl2_fixed,
    pshl4,
    pshl4_fixed,
    pshladd2,
    pshr2,
    pshr4,
    pshradd2,
    psub1_uuu,
    raw_bundle,
    require_exception,
    require_registers,
    run_program_jit,
    reserved_a1_x4_5_x2b_1,
    reserved_m_major2,
    rfi_to_gr,
    rsm,
    rum,
    shl_var,
    shladd,
    shladdp4,
    shr_u_imm,
    shr_u_var,
    shr_var,
    shrp_imm,
    srlz_d,
    srlz_i,
    ssm,
    st1_postinc,
    st4_postinc,
    st8_postinc,
    sub_reg,
    sum_um,
    sxt1,
    sync_i,
    tbit_z,
    tbit_z_unc,
    tf_nz_and,
    tf_nz_or_andcm,
    tf_z,
    tf_z_unc,
    unpack1_h,
    unpack1_l,
    unpack2_h,
    unpack2_l,
    unpack4_h,
    unpack4_l,
    vmsw0,
    vmsw1,
)


test_br_call_ret_preserves_ec = require_registers(
    "br_call_ret_preserves_ec", [
        (0x10, 0x00, mov_m_imm_ar(66, 25), nop_i(),
         nop_i()),
        (0x20, 0x10, nop_m(), nop_i(),
         br_call(6, 0x20, 0x60)),
        (0x30, 0x00, mov_m_ar_gr(4, 66), nop_i(),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
        (0x60, 0x00, mov_m_imm_ar(66, 1), nop_i(),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_ret(6)),
    ], {"ip": 0x40, "r4": 25}, entry=0x10)

test_mov_pr_rot_imm_sign_extends = require_registers(
    "mov_pr_rot_imm_sign_extends", [
        (0x10, 0x00, nop_m(), mov_pr_rot_imm(1 << 43), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "pr_mask": 1 | (((1 << 21) - 1) << 43),
    }, entry=0x10)

# The callee writes r34.  Its first caller passes four outputs, its second
# two, so the second write must fault although the same code ran before.
test_stacked_write_faults_in_smaller_frame_at_same_ip = require_registers(
    "stacked_write_faults_in_smaller_frame_at_same_ip", [
        (0x10, 0x00, ssm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), alloc(2, 5, 1, 0, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x200)),
        (0x50, 0x00, nop_m(), alloc(2, 3, 1, 0, 0), adds(9, 1, 0)),
        (0x60, 0x10, nop_m(), nop_i(), br_call(0, 0x60, 0x200)),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
        (0x200, 0x00, nop_m(), adds(34, 7, 0), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_ret(0)),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(20, 19), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x10, IA64_GENERAL_VECTOR + 0x10)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r9": 1,
        "r20": 0x200,
    }, entry=0x10)

# mov pr= with every predicate, then with a mask of low predicates only
# (0x0f3c), then with the rotating predicates only.
test_mov_pr_partial_masks_merge_bytes = require_registers(
    "mov_pr_partial_masks_merge_bytes", [
        (0x10, *movl_mlx(2, 0x0123456789abcdef)),
        (0x20, *movl_mlx(3, 0xfedcba9876543210)),
        (0x30, 0x01, nop_m(), mov_gr_pr(2, -2), nop_i()),
        (0x40, 0x01, nop_m(), mov_gr_pr(3, 0x0f3c), nop_i()),
        (0x50, 0x01, nop_m(), mov_pr_gr(4), adds(5, -1, 0)),
        (0x60, 0x01, nop_m(), mov_gr_pr(5, 0x10000), nop_i()),
        (0x70, 0x01, nop_m(), mov_pr_gr(6), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "r4": 0x0123456789abc2d3,
        "r6": 0xffffffffffffc2d3,
    }, entry=0x10)

test_mov_cr_to_r0_ic_set_illegal = require_exception(
    "mov_cr_to_r0_ic_set_illegal", [
        (0x10, 0x00, ssm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        # Reading an interruption CR (IIP) with PSR.ic set is illegal, and the
        # access check must run even though the result is discarded into r0.
        (0x30, 0x00, mov_m_cr_gr(0, 19), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x30)

# The same read into a real register: here only PSR.ic makes it illegal.
# PSR.ic is set inside the TB, after the one the TB was entered with.
test_mov_cr_iip_ic_set_illegal = require_exception(
    "mov_cr_iip_ic_set_illegal", [
        (0x10, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_cr_gr(4, 19), nop_i(), nop_i()),
        (0x40, 0x00, ssm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_cr_gr(4, 19), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x60)

# The write side of the same check; the write with PSR.ic clear succeeds.
test_mov_to_cr_iip_ic_set_illegal = require_exception(
    "mov_to_cr_iip_ic_set_illegal", [
        (0x10, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_gr_cr(4, 19), nop_i(), nop_i()),
        (0x40, 0x00, ssm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_gr_cr(4, 19), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x60)

# With PSR.ic clear and no IVT the fault stays at the bundle, as in
# require_exception() for a fault without a vector.
_CR_WRITE_RESERVED = {
    "exception": IA64_EXCP_RESERVED_REG_FIELD,
    "fault_code": IA64_EXCP_RESERVED_REG_FIELD,
    "fault_ip": 0x40,
}

# IPSR bit 0 is reserved; the write of 0 before it succeeds.
test_mov_to_cr_ipsr_reserved_field_fault = require_registers(
    "mov_to_cr_ipsr_reserved_field_fault", [
        (0x10, 0x00, rsm(IA64_PSR_IC), adds(3, 1, 0), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_gr_cr(0, 16), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(3, 16), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], _CR_WRITE_RESERVED, entry=0x10)

# mov psr.l ignores source bits 45:32; the other bits of reserved PSR fields
# fault (SDM Vol. 3).
test_mov_psr_l_ignores_bits_45_32 = require_registers(
    "mov_psr_l_ignores_bits_45_32", [
        (0x10, *movl_mlx(3, (0x3fff << 32) | IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(3), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_psr_gr(4), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], {"ip": 0x50, "exception": IA64_EXCP_NONE, "r4": IA64_PSR_IC},
    entry=0x10)


def _mov_psr_l_reserved_bit(bit):
    return require_registers(
        f"mov_psr_l_reserved_bit_{bit}_fault", [
            (0x10, *movl_mlx(3, IA64_PSR_SI)),
            (0x20, *movl_mlx(4, IA64_PSR_SI | (1 << bit))),
            (0x30, 0x00, mov_gr_psr_full(3), nop_i(), nop_i()),
            (0x40, 0x00, mov_gr_psr_full(4), nop_i(), nop_i()),
            (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
        ], _CR_WRITE_RESERVED, entry=0x10)


test_mov_psr_l_reserved_bit_0_fault = _mov_psr_l_reserved_bit(0)
test_mov_psr_l_reserved_bit_12_fault = _mov_psr_l_reserved_bit(12)
test_mov_psr_l_reserved_bit_16_fault = _mov_psr_l_reserved_bit(16)
test_mov_psr_l_reserved_bit_28_fault = _mov_psr_l_reserved_bit(28)
test_mov_psr_l_reserved_bit_46_fault = _mov_psr_l_reserved_bit(46)

# A valid IFS whose frame has sol > sof is a reserved-field write.
test_mov_to_cr_ifs_invalid_frame_fault = require_registers(
    "mov_to_cr_ifs_invalid_frame_fault", [
        (0x10, *movl_mlx(3, (1 << 63) | (5 << 7) | 2)),
        (0x20, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(3, 23), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], _CR_WRITE_RESERVED, entry=0x10)

test_mov_to_cr_iha_clears_low_bits = require_registers(
    "mov_to_cr_iha_clears_low_bits", [
        (0x10, *movl_mlx(3, 0x123456789abcdeff)),
        (0x20, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_cr(3, 25), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_cr_gr(5, 25), nop_i(), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r5": 0x123456789abcdefc,
    }, entry=0x10)

test_mov_cr_lid_ignored_high_bits_read_zero = require_registers(
    "mov_cr_lid_ignored_high_bits_read_zero", [
        (0x10, *movl_mlx(2, 0xdeadbeef12340000)),
        (0x20, 0x00, mov_m_gr_cr(2, 64), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_cr_gr(29, 64), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "exception": IA64_EXCP_NONE,
        "r29": 0x12340000,
    }, entry=0x10)

test_popcnt_decode = require_registers("popcnt_decode", [
    (0x10, *movl_mlx(3, 0xf0f0f0f0f0f0f0f0)),
    (0x20, 0x00, nop_m(), popcnt(4, 3, ignored=1),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 32, "exception": IA64_EXCP_NONE}, entry=0x10)

# No modelled processor sets CPUID[4].cz or .x2 (251110-003 Table 12-3:
# bits 63:3 reserved), so clz, mpy4 and mpyshl4 execute only as nops with a
# false predicate and raise Illegal Operation with a true one.
test_clz_decode = require_registers("clz_decode", [
    (0x10, 0x00, nop_m(), addl(31, 4, 0), adds(4, 0x55, 0)),
    (0x20, 0x00, mov_cpuid(29, 31), clz(4, 0, qp=1, ignored=1), nop_i()),
    (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
], {
    "ip": 0x30,
    "r4": 0x55,
    "r29": 0,
    "exception": IA64_EXCP_NONE,
}, entry=0x10, cpu="merced")

test_clz_unsupported_true_illegal = require_exception(
    "clz_unsupported_true_illegal", [
        (0x10, 0x00, nop_m(), clz(4, 0), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="merced")

test_pmpy2_decode = require_registers("pmpy2_decode", [
    (0x10, *movl_mlx(29, 0xffff800000020003)),
    (0x20, *movl_mlx(31, 0x0002000300040005)),
    (0x30, 0x02, nop_m(), pmpy2(4, 29, 31),
     nop_i()),
    (0x40, 0x02, nop_m(), pmpy2(5, 29, 31, right=True),
     nop_i()),
    (0x50, 0x02, nop_m(), pmpy2(6, 29, 31, right=True, ignored=1),
     nop_i()),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "r4": 0xfffffffe00000008,
    "r5": 0xfffe80000000000f,
    "r6": 0xfffe80000000000f,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_mix_decode = require_registers("mix_decode", [
    (0x10, *movl_mlx(8, 0x1122334455667788)),
    (0x20, *movl_mlx(9, 0xaabbccddeeff0011)),
    (0x30, 0x02, nop_m(), mix1_l(2, 8, 9),
     mix1_r(3, 8, 9, ignored=1)),
    (0x40, 0x02, nop_m(), mix2_l(4, 8, 9),
     mix2_r(5, 8, 9)),
    (0x50, 0x02, nop_m(), mix4_l(6, 8, 9),
     mix4_r(7, 8, 9)),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "r2": 0x11aa33cc55ee7700,
    "r3": 0x22bb44dd66ff8811,
    "r4": 0x1122aabb5566eeff,
    "r5": 0x3344ccdd77880011,
    "r6": 0x11223344aabbccdd,
    "r7": 0x55667788eeff0011,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_unpack2_l_decode = require_registers("unpack2_l_decode", [
    (0x10, *movl_mlx(17, 0x1122334455667788)),
    (0x20, *movl_mlx(18, 0xaabbccddeeff0011)),
    (0x30, 0x02, nop_m(), unpack1_l(16, 17, 18),
     unpack1_h(19, 17, 18)),
    (0x40, 0x02, nop_m(), unpack2_l(20, 17, 18),
     unpack2_h(21, 17, 18)),
    (0x50, 0x02, nop_m(), unpack4_l(22, 17, 18),
     unpack4_h(23, 17, 18)),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "r16": 0x55ee66ff77008811,
    "r19": 0x11aa22bb33cc44dd,
    "r20": 0x5566eeff77880011,
    "r21": 0x1122aabb3344ccdd,
    "r22": 0x55667788eeff0011,
    "r23": 0x11223344aabbccdd,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_pmpyshr2_decode = require_registers("pmpyshr2_decode", [
    (0x10, *movl_mlx(29, 0xffff800000020003)),
    (0x20, *movl_mlx(31, 0x0002000300040005)),
    (0x30, 0x02, nop_m(), pmpyshr2(4, 29, 31, 16),
     nop_i()),
    (0x40, 0x02, nop_m(),
     pmpyshr2(5, 29, 31, 16, signed=True, ignored=1),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {
    "ip": 0x50,
    "r4": 0x0001000100000000,
    "r5": 0xfffffffe00000000,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_andcm_imm_negative_mask_round_trip = require_registers(
    "andcm_imm_negative_mask_round_trip", [
        (0x10, *movl_mlx(25, 1 << 9)),
        (0x20, 0x00, andcm_imm(18, -1, 25), nop_i(),
         nop_i()),
        (0x30, 0x00, andcm_imm(30, -1, 18), nop_i(),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "r18": 0xfffffffffffffdff,
        "r30": 0x200,
    }, entry=0x10)

test_hint_m_decode = require_registers("hint_m_decode", [
    (0x10, 0x00, hint_m(0x145678), adds(31, 0x66, 0),
     nop_i()),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {"ip": 0x20, "exception": IA64_EXCP_NONE, "r31": 0x66}, entry=0x10)

test_hint_i_decode = require_registers("hint_i_decode", [
    (0x10, 0x00, nop_m(), hint_i(0x145678),
     adds(31, 0x66, 0)),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {"ip": 0x20, "exception": IA64_EXCP_NONE, "r31": 0x66}, entry=0x10)

# hint @pause yields to the next vCPU when one host thread runs several
# vCPUs (round-robin TCG): the yield stores the state after the hint and
# leaves cpu_exec.  Each pass pauses in slot 0 (hint.m), slot 2 (hint.i), the
# L+X slots (hint.x) and slot 1 of an MBB (hint.b), and counts around the
# pauses: resuming at a wrong slot runs an increment twice or not at all, or
# loops.  The cases guard the resume point, not the yield: they also pass
# when the pause is a no-op.  The _rr variants run two vCPUs under
# thread=single, where the pause yields; with one vCPU it does not.  The fix
# itself is guarded by the functional test
# test_460gx_processor_ids_round_robin.
HINT_PAUSE_EACH_SLOT = [
    (0x10, 0x01, adds(8, 0, 0), adds(9, 0, 0), adds(10, 64, 0)),
    (0x20, 0x00, hint_m(), adds(8, 1, 8), hint_i()),
    (0x30, *hint_x_mlx(0)),
    (0x40, 0x0b, adds(9, 1, 9), nop_m(), cmp_ltu_unc(6, 7, 9, 10)),
    (0x50, 0x13, nop_m(), hint_b(), br_cond(0x50, 0x20, qp=6)),
    (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
]
HINT_PAUSE_EACH_SLOT_EXPECTED = {
    "ip": 0x60, "exception": IA64_EXCP_NONE, "r8": 64, "r9": 64,
}

test_hint_pause_resumes_after_each_slot = require_registers(
    "hint_pause_resumes_after_each_slot", HINT_PAUSE_EACH_SLOT,
    HINT_PAUSE_EACH_SLOT_EXPECTED, entry=0x10)

test_hint_pause_resumes_after_each_slot_rr = require_registers(
    "hint_pause_resumes_after_each_slot_rr", HINT_PAUSE_EACH_SLOT,
    HINT_PAUSE_EACH_SLOT_EXPECTED, entry=0x10, alat=None, smp="2",
    extra_args=("-accel", "tcg,thread=single"))

# A br.cloop to its own bundle runs as a counted loop inside one TB; a pause
# in its body yields on every pass instead, and the count must still be exact
# (LC + 1 passes: br.cloop branches while LC is nonzero before the decrement).
HINT_PAUSE_SELF_LOOP = [
    (0x10, 0x01, adds(8, 0, 0), adds(9, 63, 0), nop_i()),
    (0x20, 0x01, nop_m(), mov_m_gr_ar(9, 65), nop_i()),
    (0x30, 0x11, adds(8, 1, 8), hint_i(), br_cloop(0x30, 0x30)),
    (0x40, 0x01, nop_m(), mov_m_ar_gr(11, 65), nop_i()),
    (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
]
HINT_PAUSE_SELF_LOOP_EXPECTED = {
    "ip": 0x50, "exception": IA64_EXCP_NONE, "r8": 64, "r11": 0,
}

test_hint_pause_in_counted_self_loop = require_registers(
    "hint_pause_in_counted_self_loop", HINT_PAUSE_SELF_LOOP,
    HINT_PAUSE_SELF_LOOP_EXPECTED, entry=0x10)

test_hint_pause_in_counted_self_loop_rr = require_registers(
    "hint_pause_in_counted_self_loop_rr", HINT_PAUSE_SELF_LOOP,
    HINT_PAUSE_SELF_LOOP_EXPECTED, entry=0x10, alat=None, smp="2",
    extra_args=("-accel", "tcg,thread=single"))

# A paused wait for ar.itc beside vCPUs that spin without a pause, as the
# IA-64 Windows idle loop does, under round-robin TCG.  CPU 0 wakes the other
# CPUs into a bare self-branch, then waits 100 ms of ITC (Montecito: 1.6 GHz)
# with a pause per pass and counts the passes in r8.  After each pause every
# other CPU must give the thread back after TCG_YIELD_SLICE, not keep it until
# the next round-robin kick.  r11 is 1 when CPU 0 passed more than
# _YIELD_WAIT_MIN_PASSES times.  Two CPUs: 5 or 6 passes when CPU 1 kept the
# thread, about 2000 with the short slice, also beside a running gate.  Three
# CPUs: 5 passes when only the first spinner got the short slice, about 1200
# when each did.
_YIELD_WAIT_TICKS = 160_000_000
_YIELD_WAIT_MIN_PASSES = 50


def _hint_pause_itc_wait_beside_spinners(name, cpus):
    wake_cpu2 = st8(4, 3) if cpus > 2 else nop_m()
    return require_registers(name, [
        (0x10, *movl_mlx(2, (1 << 63) | 0xfee01000)),
        (0x20, 0x01, nop_m(), adds(3, 0xf0, 0), adds(8, 0, 0)),
        (0x30, 0x01, st8(2, 3), adds(11, 0, 0), nop_i()),  # wake CPU 1
        (0x40, *movl_mlx(4, (1 << 63) | 0xfee02000)),
        (0x50, 0x01, wake_cpu2, nop_i(), nop_i()),
        (0x60, *movl_mlx(5, _YIELD_WAIT_TICKS)),
        (0x70, 0x01, mov_m_ar_gr(6, 44), nop_i(), nop_i()),
        (0x80, 0x01, nop_m(), add(7, 6, 5), nop_i()),
        (0x90, 0x01, hint_m(), adds(8, 1, 8), nop_i()),
        (0xa0, 0x01, mov_m_ar_gr(9, 44), nop_i(), nop_i()),
        (0xb0, 0x01, nop_m(), cmp_ltu_unc(6, 7, 9, 7), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0x90, qp=6)),
        (0xd0, 0x01, nop_m(), adds(10, _YIELD_WAIT_MIN_PASSES, 0), nop_i()),
        (0xe0, 0x01, nop_m(), cmp_ltu_unc(8, 9, 10, 8), nop_i()),
        (0xf0, 0x01, nop_m(), adds(11, 1, 0, qp=8), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(), br_cond(0x100, 0x100)),
        # The other CPUs, woken at the image base.
        (0x100000, 0x10, nop_m(), nop_i(), br_cond(0x100000, 0x100000)),
    ], {"ip": 0x100, "exception": IA64_EXCP_NONE, "r11": 1},
        entry=0x10, alat=None, smp=str(cpus), timeout=10.0, poll_max_s=0.250,
        extra_args=("-accel", "tcg,thread=single"))


test_hint_pause_itc_wait_beside_spinning_vcpu_rr = \
    _hint_pause_itc_wait_beside_spinners(
        "hint_pause_itc_wait_beside_spinning_vcpu_rr", 2)
test_hint_pause_itc_wait_beside_two_spinning_vcpus_rr = \
    _hint_pause_itc_wait_beside_spinners(
        "hint_pause_itc_wait_beside_two_spinning_vcpus_rr", 3)

# No firmware runs here, so a program for the 460GX machine starts the Super I/O
# logical device that it uses, and then goes to 0x10.  Uses r28 to r31.
_LEGACY_IO = (1 << 63) | 0xffffc000000
_SIO_INDEX = _LEGACY_IO | ((0x2e >> 2) << 12) | 0x2e
_SIO_UART1 = ((0x07, 4), (0x60, 0x03), (0x61, 0xf8), (0x70, 4), (0x30, 1))
_SIO_KEYBOARD = ((0x07, 7), (0x70, 1), (0x30, 1))
_SIO_ENTRY = 0x400


def _sio_start(registers):
    ip = _SIO_ENTRY
    program = [
        (ip, *movl_mlx(30, _SIO_INDEX)),
        (ip + 0x10, 0x01, adds(31, 1, 30), addl(28, 0x55, 0), nop_i()),
        (ip + 0x20, 0x01, st1_postinc(30, 28, 0), nop_i(), nop_i()),
    ]
    ip += 0x30
    for register, value in registers:
        program += [
            (ip, 0x01, nop_m(), addl(28, register, 0), addl(29, value, 0)),
            (ip + 0x10, 0x01, st1_postinc(30, 28, 0), nop_i(), nop_i()),
            (ip + 0x20, 0x01, st1_postinc(31, 29, 0), nop_i(), nop_i()),
        ]
        ip += 0x30
    return program + [
        (ip, 0x01, nop_m(), addl(28, 0xaa, 0), nop_i()),
        (ip + 0x10, 0x01, st1_postinc(30, 28, 0), nop_i(), nop_i()),
        (ip + 0x20, 0x10, nop_m(), nop_i(), br_cond(ip + 0x20, 0x10)),
    ]


# A device access from the middle of a block restarts its bundle at the
# slot of the access; after some restarts the blocks end at that bundle.
# COM1 in loopback mode counts the accesses: each st1 to THR appends a byte to
# the receive FIFO and each ld1 of RBR takes one, so a repeated or lost access
# shifts the sum in r12 or leaves LSR.DR (bit 0 of r14) set.  Each access is
# in slot 1 between two increments, which count a repeated or lost slot.
# 200 passes cover the restarts and the shorter blocks.
_IO_COM1 = _LEGACY_IO | ((0x3f8 >> 2) << 12)
_IO_PASSES = 200

test_device_access_mid_block_runs_once = require_registers(
    "device_access_mid_block_runs_once", [
        (0x10, *movl_mlx(3, _IO_COM1 | 0x3f8)),
        (0x20, *movl_mlx(4, _IO_COM1 | 0x3fa)),
        (0x30, *movl_mlx(5, _IO_COM1 | (1 << 12) | 0x3fc)),
        (0x40, *movl_mlx(6, _IO_COM1 | (1 << 12) | 0x3fd)),
        (0x50, 0x01, adds(20, 1, 0), adds(21, 0x10, 0), nop_i()),
        (0x60, 0x01, st1_postinc(4, 20, 0), adds(8, 0, 0), adds(9, 0, 0)),  # FCR: FIFO
        (0x70, 0x01, st1_postinc(5, 21, 0), adds(10, 0, 0), adds(12, 0, 0)),  # MCR: loop
        (0x80, 0x01, adds(22, _IO_PASSES - 1, 0), adds(13, 0, 0), nop_i()),
        (0x90, 0x01, nop_m(), mov_lc_gr(22), nop_i()),
        (0xa0, 0x09, adds(8, 1, 8), st1_postinc(3, 9, 0), adds(9, 1, 9)),
        (0xb0, 0x09, adds(10, 1, 10), ld1(11, 3), adds(13, 1, 13)),
        (0xc0, 0x01, nop_m(), add(12, 12, 11), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(), br_cloop(0xd0, 0xa0)),
        (0xe0, 0x01, ld1(14, 6), nop_i(), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
    ] + _sio_start(_SIO_UART1), {
        "ip": 0xf0, "exception": IA64_EXCP_NONE,
        "r8": _IO_PASSES, "r9": _IO_PASSES,
        "r10": _IO_PASSES, "r13": _IO_PASSES,
        "r12": sum(range(_IO_PASSES)), "r14": 0x60,
    }, entry=_SIO_ENTRY, cpu="merced", machine="460gx", alat=None,
    extra_args=("-serial", "null"))


# The keyboard sends a byte 1 ms after the one before it was read.  A poll that
# starts later than that must see it, also when the main loop runs the timer
# late: some hosts wake a thread up to 16 ms late, and HP-UX counts its polls.
# r8 counts the late bytes and r9 the early ones of eight.
_KBD_DATA = _LEGACY_IO | ((0x60 >> 2) << 12) | 0x60
_KBD_STATUS = _LEGACY_IO | ((0x64 >> 2) << 12) | 0x64
_ITC_PER_US = 800

test_keyboard_byte_follows_guest_clock = require_registers(
    "keyboard_byte_follows_guest_clock", [
        (0x10, *movl_mlx(3, _KBD_DATA)),
        (0x20, *movl_mlx(4, _KBD_STATUS)),
        (0x30, 0x01, addl(20, 0xf4, 0), addl(5, 1002 * _ITC_PER_US, 0),
         addl(6, 999 * _ITC_PER_US, 0)),
        (0x40, 0x01, adds(8, 0, 0), adds(9, 0, 0), adds(21, 8, 0)),
        (0x50, 0x01, st1_postinc(3, 20, 0), nop_i(), nop_i()),
        (0x60, 0x01, mov_m_ar_gr(14, 44), nop_i(), nop_i()),
        (0x70, 0x01, ld1(15, 3), nop_i(), nop_i()),
        (0x80, 0x01, mov_m_ar_gr(16, 44), nop_i(), nop_i()),
        (0x90, 0x01, st1_postinc(3, 20, 0), adds(17, 0, 16), nop_i()),
        (0xa0, 0x01, mov_m_ar_gr(18, 44), nop_i(), nop_i()),
        (0xb0, 0x01, ld1(19, 4), nop_i(), nop_i()),
        (0xc0, 0x01, mov_m_ar_gr(22, 44), tbit_z(6, 7, 19, 0), nop_i()),
        (0xd0, 0x10, nop_m(), adds(17, 0, 18, qp=6),
         br_cond(0xd0, 0xa0, qp=6)),
        (0xe0, 0x01, sub_reg(23, 17, 16), sub_reg(24, 22, 14), nop_i()),
        (0xf0, 0x01, nop_m(), cmp_ltu_unc(10, 11, 5, 23),
         cmp_ltu_unc(12, 13, 24, 6)),
        (0x100, 0x01, adds(8, 1, 8, qp=10), adds(9, 1, 9, qp=12),
         adds(21, -1, 21)),
        (0x110, 0x01, nop_m(), cmp_eq_imm(6, 7, 0, 21), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x60, qp=7)),
        (0x130, 0x01, ld1(10, 3), nop_i(), nop_i()),
        (0x140, 0x10, nop_m(), nop_i(), br_cond(0x140, 0x140)),
    ] + _sio_start(_SIO_KEYBOARD), {
        "ip": 0x140, "exception": IA64_EXCP_NONE,
        "r8": 0, "r9": 0, "r10": 0xfa, "r15": 0xfa,
    }, entry=_SIO_ENTRY, cpu="merced", machine="460gx", alat=None)


def test_device_access_ends_its_block_after_restarts(qemu):
    # 2000 reads of the I/O SAPIC's index register in the middle of a block:
    # the block is translated again once, not restarted on every pass.
    stats, output = run_program_jit(qemu, [
        (0x10, *movl_mlx(3, (1 << 63) | 0xfec00000)),
        (0x20, 0x01, adds(22, 1999, 0), nop_i(), nop_i()),
        (0x30, 0x01, nop_m(), mov_lc_gr(22), nop_i()),
        (0x40, 0x01, adds(8, 1, 8), nop_i(), nop_i()),
        (0x50, 0x01, ld4(9, 3), nop_i(), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cloop(0x60, 0x40)),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], entry=0x10)
    if not 1 <= stats.get("TB invalidate count", 0) <= 4:
        raise AssertionError(
            "a device access in the middle of a block did not split it "
            "once:\n" + output)


test_cmp_lt_unc_imm_decode = require_registers("cmp_lt_unc_imm_decode", [
    (0x10, 0x00, adds(3, 20, 0), cmp_lt_unc_imm(7, 8, 15, 3),
     nop_i()),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {"ip": 0x20, "pr_mask": 1 | (1 << 7)}, entry=0x10)

test_cmp4_lt_unc_decode = require_registers("cmp4_lt_unc_decode", [
    (0x10, 0x00, adds(3, -1, 0), cmp4_lt_unc(7, 8, 3, 0),
     nop_i()),
    (0x20, 0x02, nop_m(), adds(4, 1, 0, qp=7),
     adds(5, 1, 0, qp=8)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 1, "r5": 0}, entry=0x10)

test_cmp_ltu_unc_p0_decode = require_registers("cmp_ltu_unc_p0_decode", [
    (0x10, 0x00, adds(16, 3, 0), cmp_ltu_unc(13, 14, 0, 16),
     nop_i()),
    (0x20, 0x00, cmp_ltu_unc(0, 13, 0, 16), nop_i(),
     adds(4, 1, 0, qp=13)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 0}, entry=0x10)

test_cmp4_ltu_unc_p0_register_decode = require_registers(
    "cmp4_ltu_unc_p0_register_decode",
    [
        (0x10, 0x00, alloc(32, 8, 0, 0, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, adds(35, 4, 0), cmp4_ltu_unc(0, 15, 0, 35),
         nop_i()),
        (0x30, 0x00, nop_m(), adds(4, 1, 0, qp=15),
         nop_i()),
        (0x40, 0x00, adds(35, 0, 0), cmp4_ltu_unc(0, 15, 0, 35),
         nop_i()),
        (0x50, 0x00, nop_m(), adds(5, 1, 0, qp=15),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ],
    {"ip": 0x60, "r4": 0, "r5": 1},
    entry=0x10,
)

test_cmp4_eq_unc_imm_p0_decode = require_registers("cmp4_eq_unc_imm_p0_decode", [
    (0x10, 0x00, adds(31, 1, 0), cmp4_eq_unc_imm(0, 15, 1, 31),
     nop_i()),
    (0x20, 0x02, nop_m(), adds(4, 1, 0, qp=15),
     adds(5, 1, 0)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 0, "r5": 1}, entry=0x10)

test_cmp4_eq_imm_decode = require_registers("cmp4_eq_imm_decode", [
    (0x10, 0x00, adds(3, -128, 0), cmp4_eq_imm(8, 7, -128, 3),
     nop_i()),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20, qp=8)),
], {"ip": 0x20, "r3": 0xffffffffffffff80}, entry=0x10)

test_cmp_ltu_imm_negative_decode = require_registers("cmp_ltu_imm_negative_decode", [
    (0x10, 0x00, adds(8, 7, 0), cmp_ltu_imm(6, 7, -5, 8),
     nop_i()),
    (0x20, 0x02, nop_m(), adds(4, 1, 0, qp=6),
     adds(5, 1, 0, qp=7)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 0, "r5": 1}, entry=0x10)

test_cmp4_ltu_imm_negative_decode = require_registers("cmp4_ltu_imm_negative_decode", [
    (0x10, 0x00, adds(8, 7, 0), cmp4_ltu_imm(6, 7, -5, 8),
     nop_i()),
    (0x20, 0x02, nop_m(), adds(4, 1, 0, qp=6),
     adds(5, 1, 0, qp=7)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 0, "r5": 1}, entry=0x10)

test_cmp_unc_pred_false_clears = require_registers("cmp_unc_pred_false_clears", [
    (0x10, 0x00, adds(16, 1, 0), cmp_ltu_unc(15, 0, 0, 16),
     nop_i()),
    (0x20, 0x00, cmp_ltu_unc(15, 0, 0, 16, qp=6), nop_i(),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x50, qp=15)),
    (0x40, 0x00, adds(4, 1, 0), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r4": 1}, entry=0x10)

test_cmp4_ltu_unc_imm_pred_false_clears = require_registers(
    "cmp4_ltu_unc_imm_pred_false_clears",
    [
        (0x10, 0x00, adds(16, 1, 0), cmp_ltu_unc(15, 0, 0, 16),
         nop_i()),
        (0x20, 0x00, cmp4_ltu_unc_imm(0, 15, 79, 41, qp=6), nop_i(),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x50, qp=15)),
        (0x40, 0x00, adds(4, 1, 0), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
    ],
    {"ip": 0x50, "r4": 1},
    entry=0x10,
)

test_cmp_unc_self_predicate_reads_old_qp = require_registers(
    "cmp_unc_self_predicate_reads_old_qp",
    [
        (0x10, 0x00, adds(16, 1, 0), cmp_ltu_unc(12, 0, 0, 16),
         nop_i()),
        (0x20, 0x00, adds(17, 1, 0), adds(18, 2, 0),
         cmp_ltu_unc(12, 0, 17, 18, qp=12)),
        (0x30, 0x00, adds(4, 1, 0, qp=12), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
    ],
    {"ip": 0x40, "r4": 1},
    entry=0x10,
)

test_tbit_unc_pred_false_clears = require_registers("tbit_unc_pred_false_clears", [
    (0x10, 0x00, adds(16, 1, 0), cmp_ltu_unc(11, 0, 0, 16),
     cmp_ltu_unc(12, 0, 0, 16)),
    (0x20, 0x00, nop_m(), tbit_z_unc(11, 12, 21, 3, qp=6),
     nop_i()),
    (0x30, 0x00, adds(17, 1, 0, qp=11), adds(18, 1, 0, qp=12),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r17": 0, "r18": 0}, entry=0x10)

test_cmp_same_pred_illegal = require_exception(
    "cmp_same_pred_illegal",
    [(0x10, 0x00, cmp4_eq_imm(6, 6, 0, 0), nop_i(), nop_i())],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_cmp_unc_same_pred_pred_false_illegal = require_exception(
    "cmp_unc_same_pred_pred_false_illegal",
    [(0x10, 0x00, cmp4_eq_unc_imm(6, 6, 0, 0, qp=7), nop_i(),
      nop_i())],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_tbit_same_pred_illegal = require_exception(
    "tbit_same_pred_illegal",
    [(0x10, 0x00, nop_m(), tbit_z(6, 6, 0, 0), nop_i())],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_tf_feature_predicate_updates = require_registers(
    "tf_feature_predicate_updates", [
        (0x10, 0x00, adds(16, 1, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, nop_m(), tf_z(6, 7, 35),
         tf_nz_or_andcm(8, 9, 32)),
        (0x30, 0x00, nop_m(), cmp_ltu_unc(10, 0, 0, 16),
         cmp_ltu_unc(11, 0, 0, 16)),
        (0x40, 0x00, nop_m(), tf_nz_and(10, 11, 35),
         nop_i()),
        (0x50, 0x00, adds(4, 1, 0, qp=6), adds(5, 1, 0, qp=7),
         adds(8, 1, 0, qp=8)),
        (0x60, 0x00, adds(9, 1, 0, qp=9), adds(10, 1, 0, qp=10),
         adds(11, 1, 0, qp=11)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "r4": 1,
        "r5": 0,
        "r8": 0,
        "r9": 0,
        "r10": 0,
        "r11": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

# Regression: an indirect br.call whose branch-whether hint has bit 32 = 0
# (wh=4 here; the MS IA-64 compiler emits this in pidgen.dll's product-key
# path) must execute, not raise an Illegal Operation.  The decoder used to
# require bit 32 = 1 and mis-decoded every such call.
test_br_call_indirect_prefetch_hint_bit_ignored = require_registers(
    "br_call_indirect_prefetch_hint_bit_ignored", [
        (0x10, 0x00, addl(8, 0x40, 0), nop_i(), nop_i()),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_call_indirect(1, 7, wh=4, many=True)),
        (0x40, 0x00, adds(4, 0x5a, 0), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], {"ip": 0x50, "r4": 0x5a}, entry=0x10)

# Same encoding on madison: B5's bits 36:32 are branch hints on every model,
# so wh=4 must execute there too.  Guards against ever importing a
# Merced-gated variant of the fix (another branch shipped exactly that, with
# a test asserting Illegal Operation on madison -- which would bugcheck
# Server 2003 on the same MS-compiler output the merced case documents).
test_br_call_indirect_prefetch_hint_bit_ignored_madison = require_registers(
    "br_call_indirect_prefetch_hint_bit_ignored_madison", [
        (0x10, 0x00, addl(8, 0x40, 0), nop_i(), nop_i()),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_call_indirect(1, 7, wh=4, many=True)),
        (0x40, 0x00, adds(4, 0x5a, 0), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], {"ip": 0x50, "r4": 0x5a}, entry=0x10, cpu="madison")

# mov r1 = b2 (I22): read back a branch register to prove a call wrote its
# link.  op 0, x6 = 0x31 (SDM Vol.3 I22); verified against gas output.
def _mov_gr_br(r1, b2, qp=0):
    return (bitfield(0x31, 27, 6) | bitfield(b2, 13, 3) |
            bitfield(r1, 6, 7) | bitfield(qp, 0, 6))

# The prefetch-hint cases above cannot see a call that decodes but is not
# TAKEN: their target (0x40) is also the fall-through bundle, so they pass
# either way, and they never check the link register.  This case pins the
# taken-ness and the link write of the exact bundle glibc 2.2.5 ships in
# __clone2's child path (Debian 3.0 ia64, libc offset 0x1b2f70): template
# MFB (0x1d), slot 2 = 0x240000c000 = br.call.few b0=b6 with wh=4 (branch-
# whether hint bit 32 clear).  If that call falls through, the child runs
# straight into __clone2's _exit path with the fn's gp and wild-branches --
# the LinuxThreads manager dies at birth and every pthread_create hangs.
test_br_call_indirect_wh4_few_mfb_is_taken = require_registers(
    "br_call_indirect_wh4_few_mfb_is_taken", [
        (0x10, 0x00, addl(8, 0x60, 0), nop_i(), nop_i()),
        (0x20, 0x00, nop_m(), mov_br_gr(6, 8), nop_i()),
        (0x30, 0x1d, nop_m(), nop_f(), br_call_indirect(0, 6, wh=4)),
        # Fall-through poison: must not execute.
        (0x40, 0x00, adds(4, 0x2b, 0), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
        # Call target: prove arrival and that b0 = the link (0x40).
        (0x60, 0x00, adds(4, 0x5a, 0), _mov_gr_br(5, 0), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {"ip": 0x70, "r4": 0x5a, "r5": 0x40}, entry=0x10)

# CPUID identity on merced: CPUID[3] = family 0x07, model 0, rev 8 (C2 stepping)
# = 0x0000000007000804 (249720-009); CPUID[4] = 0, i.e. brl NOT implemented
# (245319-002 brl page) -- the bit Windows keys KF_BRL off.
test_cpuid_merced = require_registers(
    "cpuid_merced", [
        (0x10, 0x00, nop_m(), addl(31, 3, 0), nop_i()),
        (0x20, 0x00, mov_cpuid(29, 31), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), addl(30, 4, 0), nop_i()),
        (0x40, 0x00, mov_cpuid(28, 30), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "r29": 0x0000000007000804,
        "r28": 0x0000000000000000,
    }, entry=0x10, cpu="merced")

test_tf_upper_cpuid_feature_bits = require_registers(
    "tf_upper_cpuid_feature_bits", [
        (0x10, 0x00, nop_m(), addl(31, 4, 0),
         nop_i()),
        (0x20, 0x00, mov_cpuid(29, 31), tf_nz_or_andcm(6, 7, 33),
         nop_i()),
        (0x30, 0x00, nop_m(), tf_z(8, 9, 34),
         nop_i()),
        (0x40, 0x00, adds(4, 1, 0, qp=6), adds(5, 1, 0, qp=7),
         adds(6, 1, 0, qp=8)),
        (0x50, 0x00, nop_m(), adds(7, 1, 0, qp=9),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "r4": 0,
        "r5": 0,
        "r6": 1,
        "r7": 0,
        # CPUID[4] = lb|ao: spontaneous deferral is not implemented (sd=0).
        "r29": 0x0000000000000005,
    }, entry=0x10)

test_tf_same_pred_illegal = require_exception(
    "tf_same_pred_illegal",
    [(0x10, 0x00, nop_m(), tf_z(6, 6, 34), nop_i())],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_tf_unc_same_pred_pred_false_illegal = require_exception(
    "tf_unc_same_pred_pred_false_illegal",
    [(0x10, 0x00, nop_m(), tf_z_unc(6, 6, 34, qp=7), nop_i())],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_cmp_eq_and_decode = require_registers("cmp_eq_and_decode", [
    (0x10, 0x00, adds(16, 1, 0), nop_i(),
     nop_i()),
    (0x20, 0x00, cmp_ltu_unc(7, 0, 0, 16), nop_i(),
     nop_i()),
    (0x30, 0x00, adds(17, 5, 0), adds(18, 5, 0),
     nop_i()),
    (0x40, 0x00, cmp_eq_and(7, 0, 17, 18), nop_i(),
     nop_i()),
    (0x50, 0x00, adds(4, 1, 0, qp=7), adds(18, 6, 0),
     nop_i()),
    (0x60, 0x00, cmp_eq_and(7, 0, 17, 18), nop_i(),
     nop_i()),
    (0x70, 0x10, adds(5, 1, 0, qp=7), nop_i(),
     br_cond(0x70, 0x80)),
    (0x80, 0x10, nop_m(), nop_i(),
     br_cond(0x80, 0x80)),
], {"ip": 0x80, "r4": 1, "r5": 0}, entry=0x10)

test_cmp_ne_and_parallel_semantics = require_registers(
    "cmp_ne_and_parallel_semantics", [
        (0x10, 0x00, adds(16, 5, 0), adds(17, 6, 0),
         nop_i()),
        (0x20, 0x00, nop_m(),
         mov_pr_rot_imm((1 << 16) | (1 << 17) |
                        (1 << 18) | (1 << 19)),
         nop_i()),
        # For the AND compare type, a true relation leaves both targets
        # unchanged while a false relation clears both (SDM Vol. 1,
        # Table 4-9).  Use unequal and equal sources in parallel so an
        # accidental cmp.eq.and decode produces the exact opposite state.
        (0x30, 0x00, cmp_ne_and(16, 17, 16, 17),
         cmp_ne_and(18, 19, 16, 16), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "exception": IA64_EXCP_NONE,
        "pr_mask": 1 | (1 << 16) | (1 << 17),
    }, entry=0x10)

test_ws2003_compare_update_decode = require_registers(
    "ws2003_compare_update_decode", [
        (0x10, *movl_mlx(10, 0x100000005)),
        (0x20, *movl_mlx(9, 0x200000005)),
        (0x30, 0x00, adds(16, 1, 0), adds(17, -1, 0),
         nop_i()),
        (0x40, 0x00, cmp_ltu_unc(7, 0, 0, 16),
         cmp_ltu_unc(6, 0, 0, 16), nop_i()),
        (0x50, 0x00, nop_m(), cmp4_eq_and(7, 0, 10, 9),
         cmp_gt_and(6, 0, 17, ignored=0x24)),
        (0x60, 0x00, nop_m(), cmp_le_or(13, 0, 16, ignored=0x0d),
         adds(4, 1, 0, qp=7)),
        (0x70, 0x02, nop_m(), adds(5, 1, 0, qp=6),
         adds(6, 1, 0, qp=13)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {"ip": 0x80, "r4": 1, "r5": 1, "r6": 1}, entry=0x10)

test_cmp4_ge_or_andcm_decode = require_registers("cmp4_ge_or_andcm_decode", [
    (0x10, 0x00, adds(16, 1, 0), cmp_ltu_unc(14, 13, 0, 16),
     nop_i()),
    (0x20, 0x00, adds(29, -1, 0), cmp4_ge_or_andcm(13, 14, 29),
     nop_i()),
    (0x30, 0x02, nop_m(), adds(4, 1, 0, qp=13),
     adds(5, 1, 0, qp=14)),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r4": 1, "r5": 0}, entry=0x10)

test_cmp_ne_or_andcm_decode = require_registers("cmp_ne_or_andcm_decode", [
    (0x10, 0x00, addl(26, 0x895, 0), cmp4_eq_unc_imm(0, 13, 1, 0),
     nop_i()),
    (0x20, 0x00, cmp_ne_or_andcm(0, 13, 0, 26), nop_i(),
     nop_i()),
    (0x30, 0x00, adds(4, 1, 0, qp=13), cmp4_eq_unc_imm(0, 14, 1, 0),
     nop_i()),
    (0x40, 0x00, cmp_ne_or_andcm(0, 14, 0, 0), nop_i(),
     nop_i()),
    (0x50, 0x10, adds(5, 1, 0, qp=14), nop_i(),
     br_cond(0x50, 0x60)),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {"ip": 0x60, "r4": 0, "r5": 1}, entry=0x10)

test_cmp_ne_or_andcm_imm_negative_decode = require_registers(
    "cmp_ne_or_andcm_imm_negative_decode", [
        (0x10, 0x00, adds(23, 0, 0), cmp_ne_or_andcm_imm(13, 0, -1, 23),
         nop_i()),
        (0x20, 0x02, nop_m(), adds(4, 1, 0, qp=13),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r4": 1}, entry=0x10)

test_cmp4_ne_or_andcm_decode = require_registers("cmp4_ne_or_andcm_decode", [
    (0x10, 0x00, addl(26, 0x895, 0), cmp4_eq_unc_imm(0, 13, 1, 0),
     nop_i()),
    (0x20, 0x00, cmp4_ne_or_andcm(0, 13, 0, 26), nop_i(),
     nop_i()),
    (0x30, 0x00, adds(4, 1, 0, qp=13), cmp4_eq_unc_imm(0, 14, 1, 0),
     nop_i()),
    (0x40, 0x00, cmp4_ne_or_andcm(0, 14, 0, 0), nop_i(),
     nop_i()),
    (0x50, 0x10, adds(5, 1, 0, qp=14), nop_i(),
     br_cond(0x50, 0x60)),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {"ip": 0x60, "r4": 0, "r5": 1}, entry=0x10)

test_cmp4_eq_ne_or_decode = require_registers("cmp4_eq_ne_or_decode", [
    (0x10, *movl_mlx(16, 0x100000005)),
    (0x20, *movl_mlx(17, 0x200000005)),
    (0x30, *movl_mlx(18, 0x200000006)),
    (0x40, 0x00, cmp4_eq_or(13, 0, 16, 17),
     cmp4_ne_or(14, 0, 16, 17), nop_i()),
    (0x50, 0x00, cmp4_ne_or(15, 0, 16, 18),
     adds(4, 1, 0, qp=13), adds(5, 1, 0, qp=14)),
    (0x60, 0x00, adds(6, 1, 0, qp=15), nop_i(),
     nop_i()),
    (0x70, 0x10, nop_m(), nop_i(),
     br_cond(0x70, 0x70)),
], {"ip": 0x70, "r4": 1, "r5": 0, "r6": 1}, entry=0x10)

test_cmp_imm_update_decode = require_registers(
    "cmp_imm_update_decode", [
        (0x10, *movl_mlx(9, 0x100000004)),
        (0x20, 0x00, adds(8, 4, 0), adds(16, 1, 0),
         mov_pr_rot_imm(0x00ff0000)),
        (0x30, 0x00, cmp_eq_and_imm(16, 17, 4, 8),
         cmp_ne_and_imm(18, 19, 4, 8), cmp4_eq_and_imm(20, 21, 4, 9)),
        (0x40, 0x00, cmp4_ne_and_imm(22, 23, -1, 9),
         cmp_eq_or_imm(24, 25, -1, 8), cmp_ne_or_imm(26, 27, -1, 8)),
        (0x50, 0x00, cmp4_eq_or_imm(28, 29, 4, 9),
         cmp4_ne_or_imm(30, 31, -1, 9), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "pr_mask": (1 | (1 << 16) | (1 << 17) |
                    (1 << 20) | (1 << 21) | (1 << 22) | (1 << 23) |
                    (1 << 26) | (1 << 27) | (1 << 28) | (1 << 29) |
                    (1 << 30) | (1 << 31)),
    }, entry=0x10)

test_mlx_false_predicate_long_nop_decode = require_registers(
    "mlx_false_predicate_long_nop_decode", [
        (0x10, 0x04, nop_m(), 1, nop_x(qp=1)),
        (0x20, 0x10, nop_m(), nop_i(),
         br_cond(0x20, 0x20)),
    ], {"ip": 0x20, "exception": IA64_EXCP_NONE}, entry=0x10)

test_mlx_long_nop_x_imm_decode = require_registers(
    "mlx_long_nop_x_imm_decode", [
        (0x10, *nop_x_mlx(0x30200000)),
        (0x20, 0x00, adds(4, 0x5a, 0), nop_i(),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r4": 0x5a, "exception": IA64_EXCP_NONE}, entry=0x10)

test_dep_decode = require_registers("dep_decode", [
    (0x10, 0x00, addl(2, 0xab, 0), addl(3, 0x1234, 0),
     nop_i()),
    (0x20, 0x01, nop_m(), dep(4, 2, 3, 8, 8),
     dep(5, 2, 3, 4, 12)),
    # cpos=14 and len=2 encode bits 35:27 as 0xe1.  This remains a valid
    # I15 dep; the same bits identify getf.sig only when used in an M-unit.
    (0x30, 0x01, nop_m(), dep(6, 2, 3, 49, 2),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r4": 0xab34, "r5": 0xab4,
    "r6": 0x6000000001234}, entry=0x10)

test_extr_u_ignored_bit36_decode = require_registers(
    "extr_u_ignored_bit36_decode", [
        (0x10, *movl_mlx(3, 0xffff000000000000)),
        (0x20, 0x02, nop_m(), extr_u(4, 3, 48, 16, bit36=1),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r4": 0xffff}, entry=0x10)

test_extr_signed_truncates_overlong_field = require_registers(
    "extr_signed_truncates_overlong_field", [
        (0x10, *movl_mlx(3, 0x8000000000000000)),
        (0x20, 0x02, nop_m(), extr(4, 3, 60, 8),
         extr(5, 3, 4, 64)),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r4": 0xfffffffffffffff8,
        "r5": 0xf800000000000000}, entry=0x10)

test_dep_source_alias_decode = require_registers("dep_source_alias_decode", [
    (0x10, *movl_mlx(4, 0x07c5080f)),
    (0x20, *movl_mlx(5, 0x000f8a10)),
    (0x30, 0x02, nop_m(), dep(4, 4, 5, 25, 7),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r4": 0x1e0f8a10}, entry=0x10)

test_page_frame_record_address_arithmetic = require_registers(
    "page_frame_record_address_arithmetic", [
        (0x10, *movl_mlx(28, 0x001000019b502661)),
        (0x20, *movl_mlx(20, 0x1ffffeda00000000)),
        (0x30, 0x02, nop_m(), extr_u(27, 28, 13, 37), nop_i()),
        (0x40, 0x02, nop_m(), shladd(26, 27, 1, 27), nop_i()),
        (0x50, 0x02, nop_m(), shladd(24, 26, 4, 0), nop_i()),
        (0x60, 0x02, nop_m(), sub_reg(25, 24, 20), nop_i()),
        (0x70, 0x02, nop_m(), adds(31, 28, 25), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "r27": 0xcda81,
        "r25": 0xe00001260268f830,
        "r31": 0xe00001260268f84c,
    }, entry=0x10)

test_page_table_pointer_dep_cascade = require_registers(
    "page_table_pointer_dep_cascade", [
        (0x10, *movl_mlx(2, 0x100000)),
        (0x20, 0x00, mov_ar(2, 18), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), alloc(100, 73, 70, 0, 0), nop_i()),
        (0x40, *movl_mlx(31, 0xe00000000000cdef)),
        (0x50, *movl_mlx(55, 0x89ab)),
        (0x60, *movl_mlx(54, 0x4567)),
        (0x70, *movl_mlx(53, 0x123)),
        (0x80, 0x02, nop_m(), dep(104, 55, 31, 16, 16), nop_i()),
        (0x90, 0x02, nop_m(), dep(103, 54, 104, 32, 16), nop_i()),
        (0xa0, 0x02, nop_m(), dep(98, 53, 103, 48, 13), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
    ], {
        "ip": 0xb0,
        "r98": 0xe123456789abcdef,
    }, entry=0x10)

test_depz_decode = require_registers("depz_decode", [
    (0x10, *movl_mlx(6, 0x12345678)),
    (0x20, 0x02, nop_m(), depz_imm(4, 5, 24, 3),
     nop_i()),
    (0x30, 0x02, nop_m(), depz_imm(5, -9, 0, 28),
     nop_i()),
    (0x40, 0x02, nop_m(), depz_reg(7, 6, 16, 32),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r4": 0x05000000, "r5": 0x0ffffff7,
    "r7": 0x123456780000}, entry=0x10)

test_depz_len64_decode = require_registers("depz_len64_decode", [
    (0x10, *movl_mlx(6, 0x8123456789abcdef)),
    (0x20, 0x02, nop_m(), depz_reg(7, 6, 0, 64),
     depz_reg(8, 6, 4, 64)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r7": 0x8123456789abcdef,
    "r8": 0x123456789abcdef0}, entry=0x10)

test_sxt1_decode = require_registers("sxt1_decode", [
    (0x10, 0x00, addl(3, 0xff, 0), nop_i(),
     nop_i()),
    (0x20, 0x02, nop_m(), nop_i(),
     sxt1(4, 3)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 0xffffffffffffffff}, entry=0x10)

test_mov_lc_imm_decode = require_registers("mov_lc_imm_decode", [
    (0x10, 0x02, nop_m(), nop_i(),
     mov_lc_imm(15)),
    (0x20, 0x02, nop_m(), nop_i(),
     mov_ar_lc(4)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 15}, entry=0x10)

test_mov_lc_negative_imm_sign_extends = require_registers(
    "mov_lc_negative_imm_sign_extends", [
        (0x10, 0x02, nop_m(), nop_i(), mov_lc_imm(-1)),
        (0x20, 0x02, nop_m(), nop_i(), mov_ar_lc(4)),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r4": UINT64_MAX}, entry=0x10)

test_mov_m_negative_imm_ar_sign_extends = require_registers(
    "mov_m_negative_imm_ar_sign_extends", [
        (0x10, 0x00, mov_m_imm_ar(36, -1), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_ar_gr(4, 36), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r4": UINT64_MAX}, entry=0x10)

test_mov_m_imm_ar_decode = require_registers("mov_m_imm_ar_decode", [
    (0x10, 0x00, mov_m_imm_ar(36, 0x5a), nop_i(),
     nop_i()),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {"ip": 0x20, "ar_unat": 0x5a}, entry=0x10)

test_mov_m_psr_gr_decode = require_registers("mov_m_psr_gr_decode", [
    (0x10, 0x00, sum_um(IA64_PSR_UP), nop_i(),
     nop_i()),
    (0x20, 0x00, mov_m_psr_gr(29), nop_i(),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r29": IA64_PSR_UP, "psr": IA64_PSR_UP}, entry=0x10)

test_mov_m_gr_psrl_decode = require_registers("mov_m_gr_psrl_decode", [
    (0x10, 0x00, addl(2, IA64_PSR_UP, 0), nop_i(),
     nop_i()),
    (0x20, 0x00, mov_m_gr_psrl(2), nop_i(),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "psr": IA64_PSR_UP}, entry=0x10)

test_epc_b_ignored_fields_decode = require_registers(
    "epc_b_ignored_fields_decode", [
        (0x10, 0x10, nop_m(), nop_i(),
         epc_b(qp=1, ignored=0xf78c1)),
        (0x20, 0x10, nop_m(), addl(4, 0x44, 0),
         br_cond(0x20, 0x30)),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "exception": IA64_EXCP_NONE,
        "r4": 0x44,
    }, entry=0x10)

test_bsw0_clears_bn_bit = require_registers("bsw0_clears_bn_bit", [
    (0x10, *movl_mlx(18, 1 << 44)),
    (0x20, 0x00, mov_gr_psr_full(18), nop_i(),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     bsw0()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "psr": 0}, entry=0x10)

test_bsw0_in_b_slot_falls_through = require_registers("bsw0_in_b_slot_falls_through", [
    (0x10, *movl_mlx(18, 1 << 44)),
    (0x20, 0x00, mov_gr_psr_full(18), nop_i(),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     bsw0()),
    (0x40, 0x10, nop_m(), adds(2, 0x33, 0),
     br_cond(0x40, 0x50)),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "psr": 0, "r2": 0x33}, entry=0x10)

# mov r=psr returns only PSR{36:35,31:0}; the other bits read as 0 (SDM
# Vol 2 3.3.2), so PSR.bn must not show while PSR.mc and PSR.ac do.
test_mov_psr_read_omits_bn = require_registers("mov_psr_read_omits_bn", [
    (0x10, *movl_mlx(18, IA64_PSR_BN | IA64_PSR_MC | IA64_PSR_AC)),
    (0x20, *movl_mlx(19, 0x80)),
    *rfi_to_gr(0x30, 18, 19),
    (0x80, 0x01, mov_m_psr_gr(8), nop_i(), nop_i()),
    (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x90)),
], {"ip": 0x90, "exception": IA64_EXCP_NONE,
    "r8": IA64_PSR_MC | IA64_PSR_AC,
    "psr": IA64_PSR_BN | IA64_PSR_MC | IA64_PSR_AC}, entry=0x10)

test_bsw1_sets_bn_bit = require_registers("bsw1_sets_bn_bit", [
    (0x10, 0x10, nop_m(), nop_i(),
     bsw1()),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {"ip": 0x20, "psr": 1 << 44}, entry=0x10)

# Montecito implements the virtualization extensions but this model provides
# no virtual-machine environment, so vmsw reports the architected fault.
test_vmsw1_montecito_virtualization_fault = require_exception(
    "vmsw1_montecito_virtualization_fault", [
        (0x10, 0x10, nop_m(), nop_i(),
         vmsw1(qp=1)),
    ], IA64_EXCP_VIRTUALIZATION, fault_ip=0x10)

test_vmsw0_montecito_virtualization_fault = require_exception(
    "vmsw0_montecito_virtualization_fault", [
        (0x10, 0x10, nop_m(), nop_i(),
         vmsw0(qp=1)),
    ], IA64_EXCP_VIRTUALIZATION, fault_ip=0x10)

# The virtualization extensions post-date Madison, so the encoding is
# reserved there.
test_vmsw1_madison_illegal_operation = require_exception(
    "vmsw1_madison_illegal_operation", [
        (0x10, 0x10, nop_m(), nop_i(),
         vmsw1(qp=1)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="madison")

test_vmsw0_madison_illegal_operation = require_exception(
    "vmsw0_madison_illegal_operation", [
        (0x10, 0x10, nop_m(), nop_i(),
         vmsw0(qp=1)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="madison")

# On models with the virtualization extensions vmsw is a privileged
# instruction, so the privilege check precedes the Virtualization fault.
# (PSR.ic must be cleared before the rfi setup writes IPSR and IIP.)
test_vmsw_cpl3_montecito_privileged_operation = require_exception(
    "vmsw_cpl3_montecito_privileged_operation", [
        (0x10, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x40, 0x00, nop_m(), adds(31, 0x70, 0), nop_i()),
        *rfi_to_gr(0x50, 19, 31),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         vmsw1(qp=1)),
    ], IA64_EXCP_PRIVILEGED_OP, fault_ip=0x80)

# The reserved encoding on Madison stays an Illegal Operation fault even at
# a lower privilege level: there is no privilege semantic for it at all.
test_vmsw_cpl3_madison_illegal_operation = require_exception(
    "vmsw_cpl3_madison_illegal_operation", [
        (0x10, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x40, 0x00, nop_m(), adds(31, 0x70, 0), nop_i()),
        *rfi_to_gr(0x50, 19, 31),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         vmsw1(qp=1)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x80, cpu="madison")

test_bsw_switches_r16_r31_bank = require_registers("bsw_switches_r16_r31_bank", [
    (0x10, *movl_mlx(16, 0x1111)),
    (0x20, 0x10, nop_m(), nop_i(),
     bsw1()),
    (0x30, *movl_mlx(16, 0x2222)),
    (0x40, 0x00, adds(2, 0, 16), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     bsw0()),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "psr": 0,
    "r2": 0x2222,
    "r16": 0x1111,
}, entry=0x10)

test_mov_m_cr_gr_decode = require_registers("mov_m_cr_gr_decode", [
    (0x10, 0x00, addl(2, 0x1234, 0), nop_i(),
     nop_i()),
    (0x20, 0x00, mov_m_gr_cr(2, 19), nop_i(),
     nop_i()),
    (0x30, 0x00, mov_m_cr_gr(29, 19), nop_i(),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r29": 0x1234}, entry=0x10)

test_czx1_r_zero_index = require_registers("czx1_r_zero_index", [
    (0x10, *movl_mlx(3, 0x8877665500332211)),
    (0x20, 0x00, nop_m(), czx1_r(31, 3),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "exception": IA64_EXCP_NONE, "r31": 3}, entry=0x10)

# I29 ignores bit 36 (SDM Vol 3 Table 4-4).
test_czx1_r_ignores_bit36 = require_registers("czx1_r_ignores_bit36", [
    (0x10, *movl_mlx(3, 0x8877665500332211)),
    (0x20, 0x00, nop_m(), czx1_r(31, 3) | (1 << 36),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "exception": IA64_EXCP_NONE, "r31": 3}, entry=0x10)

test_czx1_r_no_zero = require_registers("czx1_r_no_zero", [
    (0x10, *movl_mlx(3, 0x3d6365766863616d)),
    (0x20, 0x00, nop_m(), czx1_r(31, 3),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "exception": IA64_EXCP_NONE, "r31": 8}, entry=0x10)

test_czx1_l_zero_index = require_registers("czx1_l_zero_index", [
    (0x10, *movl_mlx(3, 0x8877665500332211)),
    (0x20, 0x00, nop_m(), czx1_l(31, 3),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "exception": IA64_EXCP_NONE, "r31": 4}, entry=0x10)

test_czx2_r_zero_index = require_registers("czx2_r_zero_index", [
    (0x10, *movl_mlx(3, 0x3333000022221111)),
    (0x20, 0x00, nop_m(), czx2_r(31, 3),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "exception": IA64_EXCP_NONE, "r31": 2}, entry=0x10)

test_czx2_r_ignored_r2_decode = require_registers("czx2_r_ignored_r2_decode", [
    (0x10, *movl_mlx(3, 0x3333000022221111)),
    (0x20, 0x00, nop_m(), czx2_r(31, 3) | bitfield(6, 13, 7),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "exception": IA64_EXCP_NONE, "r31": 2}, entry=0x10)

test_czx2_l_zero_index = require_registers("czx2_l_zero_index", [
    (0x10, *movl_mlx(3, 0x3333000022221111)),
    (0x20, 0x00, nop_m(), czx2_l(31, 3),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "exception": IA64_EXCP_NONE, "r31": 1}, entry=0x10)

test_mov_cpuid_indexed_decode = require_registers("mov_cpuid_indexed_decode", [
    (0x10, 0x00, nop_m(), addl(31, 3, 0),
     nop_i()),
    (0x20, 0x00, mov_cpuid(29, 31, bit36=1, ignored=0x55), nop_i(),
     nop_i()),
    (0x30, 0x00, nop_m(), addl(31, 4, 0),
     nop_i()),
    (0x40, 0x00, mov_cpuid(28, 31, bit36=1), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_cpuid(30, 0), nop_i(),
     nop_i()),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    # CPUID[4] = lb|ao: spontaneous deferral is not implemented (sd=0).
    "r28": 0x0000000000000005,
    "r29": 0x0000000020000704,
    "r30": 0x49656e69756e6547,
}, entry=0x10)

test_mov_cpuid_madison_model = require_registers(
    "mov_cpuid_madison_model", [
        (0x10, 0x00, nop_m(), addl(31, 3, 0), nop_i()),
        (0x20, 0x00, mov_cpuid(29, 31), addl(31, 4, 0), nop_i()),
        (0x30, 0x00, mov_cpuid(28, 31), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        # lb only: no Itanium 2 implements spontaneous deferral, and this
        # model's ld.s deferral is DCR-gated (the behaviour of sd=0).
        "r28": 0x0000000000000001,
        "r29": 0x000000001f010504,
    }, entry=0x10, cpu="madison")

# M op 1, x3 0, x6 0x20 ("mov r1=dahr[r3]" on Poulson) is an empty cell of
# SDM 2.3 Vol 3 Table 4-45, reserved if PR[qp] is 1.
def _dahr_reserved_case(name, cpu):
    return require_exception(name, [
        (0x10, 0x01, mov_dahr_read(21, 0), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu=cpu)


test_mov_from_dahr_reserved_merced = _dahr_reserved_case(
    "mov_from_dahr_reserved_merced", "merced")
test_mov_from_dahr_reserved_madison = _dahr_reserved_case(
    "mov_from_dahr_reserved_madison", "madison")
test_mov_from_dahr_reserved_montecito = _dahr_reserved_case(
    "mov_from_dahr_reserved_montecito", "montecito")

test_mov_from_dahr_false_qp_is_nop = require_registers(
    "mov_from_dahr_false_qp_is_nop", [
        (0x10, 0x00, addl(18, 2, 0), addl(29, 0x55, 0), nop_i()),
        (0x20, 0x00, mov_dahr_read(29, 18, qp=1), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "exception": IA64_EXCP_NONE,
        "r29": 0x55,
    }, entry=0x10)

test_mov_msr_indexed_decode = require_registers("mov_msr_indexed_decode", [
    (0x10, 0x00, addl(2, 66, 0), addl(3, 0x1234, 0),
     nop_i()),
    (0x20, 0x00, mov_msr_write(2, 3, bit36=1), nop_i(),
     nop_i()),
    (0x30, 0x00, mov_msr_read(31, 2, bit36=1), nop_i(),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {
    "ip": 0x40,
    "exception": IA64_EXCP_NONE,
    "r31": 0x1234,
}, entry=0x10)

test_mov_dbr_ibr_indexed_decode = require_registers("mov_dbr_ibr_indexed_decode", [
    (0x10, 0x00, addl(2, 6, 0), addl(3, 0x66, 0),
     nop_i()),
    (0x20, 0x00, addl(4, 0x77, 0), nop_i(),
     nop_i()),
    (0x30, 0x00, mov_dbr_indexed_write(2, 3), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_ibr_indexed_write(2, 4), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_dbr_indexed_read(29, 2), nop_i(),
     nop_i()),
    (0x60, 0x00, mov_ibr_indexed_read(30, 2, bit36=1), nop_i(),
     nop_i()),
    (0x70, 0x10, nop_m(), nop_i(),
     br_cond(0x70, 0x70)),
], {
    "ip": 0x70,
    "exception": IA64_EXCP_NONE,
    "r29": 0x66,
    "r30": 0x77,
}, entry=0x10)

# Four pairs are implemented, as PAL_DEBUG_INFO reports; DBR and IBR 8 and up
# do not exist and take Reserved Register/Field (SDM Vol. 3 mov indirect).
test_mov_dbr_index8_reserved_register_field = require_exception(
    "mov_dbr_index8_reserved_register_field", [
        (0x10, 0x00, addl(2, 8, 0), addl(3, 0x66, 0), nop_i()),
        (0x20, 0x00, mov_dbr_indexed_write(2, 3), nop_i(), nop_i()),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x20)

test_mov_ibr_index8_read_reserved_register_field = require_exception(
    "mov_ibr_index8_read_reserved_register_field", [
        (0x10, 0x00, addl(2, 8, 0), nop_i(), nop_i()),
        (0x20, 0x00, mov_ibr_indexed_read(30, 2, bit36=1), nop_i(),
         nop_i()),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x20)

test_mov_br_hint_decode = require_registers("mov_br_hint_decode", [
    (0x10, 0x00, addl(3, 0x1234, 0), nop_i(),
     nop_i()),
    (0x20, 0x09, nop_m(), nop_m(),
     mov_b_gr(0, 3, x6=2)),
    (0x30, 0x00, nop_m(), mov_gr_b(29, 0),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r29": 0x1234}, entry=0x10)

test_ssm_rsm_decode = require_registers("ssm_rsm_decode", [
    (0x10, 0x00, ssm(0x4000), nop_i(),
     nop_i()),
    (0x20, 0x00, mov_m_psr_gr(29), nop_i(),
     nop_i()),
    (0x30, 0x00, rsm(0x4000), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_m_psr_gr(30), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r29": 0x4000, "r30": 0}, entry=0x10)

test_sum_um_rum_decode = require_registers("sum_um_rum_decode", [
    (0x10, 0x00, rsm(0x8), nop_i(),
     nop_i()),
    (0x20, 0x00, sum_um(0x8), nop_i(),
     nop_i()),
    (0x30, 0x00, mov_m_psr_gr(29), nop_i(),
     nop_i()),
    (0x40, 0x00, rum(0x8), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_m_psr_gr(30), nop_i(),
     nop_i()),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {"ip": 0x60, "r29": 0x8, "r30": 0}, entry=0x10)

test_psr_high_mask_and_um_decode = require_registers("psr_high_mask_and_um_decode", [
    (0x10, 0x00, addl(18, 0x1a, 0), nop_i(),
     nop_i()),
    (0x20, 0x00, mov_m_gr_psr_um(18), nop_i(),
     nop_i()),
    (0x30, 0x00, mov_m_psr_um_gr(29), nop_i(),
     nop_i()),
    (0x40, 0x00, ssm(0x682008), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_m_psr_gr(30), nop_i(),
     nop_i()),
    (0x60, 0x00, rsm(0x682008), nop_i(),
     nop_i()),
    (0x70, 0x00, mov_m_psr_gr(31), nop_i(),
     nop_i()),
    (0x80, 0x00, ssm(IA64_PSR_SP), nop_i(),
     nop_i()),
    (0x90, 0x00, sum_um(0x4), nop_i(),
     nop_i()),
    (0xa0, 0x00, mov_m_psr_gr(28), nop_i(),
     nop_i()),
    (0xb0, 0x10, nop_m(), nop_i(),
     br_cond(0xb0, 0xb0)),
], {
    "ip": 0xb0,
    "exception": IA64_EXCP_NONE,
    "r28": IA64_PSR_SP | 0x12,
    "r29": 0x1a,
    "r30": 0x68201a,
    "r31": 0x12,
}, entry=0x10)

test_mov_psr_um_reserved_bit_fault = require_exception(
    "mov_psr_um_reserved_bit_fault", [
        (0x10, 0x00, addl(18, 0x40, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_psr_um(18), nop_i(),
         nop_i()),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x20)

test_shr_u_imm_decode = require_registers("shr_u_imm_decode", [
    (0x10, 0x00, addl(3, 0x80, 0), nop_i(),
     nop_i()),
    (0x20, 0x02, nop_m(), shr_u_imm(4, 3, 4),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 8}, entry=0x10)

test_shrp_imm_decode = require_registers("shrp_imm_decode", [
    (0x10, 0x00, addl(2, 0x1234, 0), addl(3, 0x5678, 0),
     nop_i()),
    (0x20, 0x02, nop_m(), shrp_imm(4, 2, 3, 16),
     shrp_imm(5, 2, 3, 0, ignored=1)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r4": 0x1234000000000000, "r5": 0x5678}, entry=0x10)

test_reserved_a1_x4_5_x2b_1_illegal = require_exception(
    "reserved_a1_x4_5_x2b_1_illegal",
    [(0x10, 0x00, nop_m(), reserved_a1_x4_5_x2b_1(1, 2, 3), nop_i())],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_mux1_rev_decode = require_registers("mux1_rev_decode", [
    (0x10, *movl_mlx(28, 0x1122334455667788)),
    (0x20, 0x02, nop_m(), mux1_rev(16, 28),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r16": 0x8877665544332211}, entry=0x10)

test_mux2_imm_decode = require_registers("mux2_imm_decode", [
    (0x10, *movl_mlx(31, 0x1122334455667788)),
    (0x20, 0x02, nop_m(), mux2(28, 31, 0x05),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r28": 0x7788778855665566}, entry=0x10)

test_pcmp1_eq_decode = require_registers("pcmp1_eq_decode", [
    (0x10, *movl_mlx(2, 0x0102030405060708)),
    (0x20, *movl_mlx(3, 0x0102030005060008)),
    (0x30, 0x02, nop_m(), pcmp1_eq(17, 2, 3),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r17": 0xffffff00ffff00ff}, entry=0x10)

test_pcmp1_eq_m_slot_decode = require_registers("pcmp1_eq_m_slot_decode", [
    (0x10, *movl_mlx(2, 0xff02030405060708)),
    (0x20, *movl_mlx(3, 0xff00030400060700)),
    (0x30, 0x02, pcmp1_eq(16, 2, 3), nop_i(),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r16": 0xff00ffff00ffff00}, entry=0x10)

test_pavg_decode = require_registers("pavg_decode", [
    (0x10, *movl_mlx(20, 0x0001020304050607)),
    (0x20, *movl_mlx(21, 0x0000000100020003)),
    (0x30, *movl_mlx(22, 0x0101010101010101)),
    (0x40, *movl_mlx(23, 0x0001000100010001)),
    (0x50, 0x02, nop_m(), pavg(4, 20, 0, 1),
     pavg(5, 20, 0, 1, raz=True)),
    (0x60, 0x02, nop_m(), pavg(6, 21, 0, 2),
     pavg(7, 21, 0, 2, raz=True)),
    (0x70, 0x02, nop_m(), pavgsub(8, 0, 22, 1),
     pavgsub(9, 0, 23, 2)),
    (0x80, 0x10, nop_m(), nop_i(),
     br_cond(0x80, 0x80)),
], {
    "ip": 0x80,
    "r4": 0x0001010102030303,
    "r5": 0x0001010202030304,
    "r6": 0x0000000100010001,
    "r7": 0x0000000100010002,
    "r8": 0xffffffffffffffff,
    "r9": 0xffffffffffffffff,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_pminmax_pack_decode = require_registers("pminmax_pack_decode", [
    (0x10, *movl_mlx(20, 0x10ff80017fff0002)),
    (0x20, *movl_mlx(21, 0x20017f02ff000003)),
    (0x30, *movl_mlx(22, 0x80017fff0002ffff)),
    (0x40, *movl_mlx(23, 0x7fff800000030001)),
    (0x50, 0x02, nop_m(), pmax1_u(4, 20, 21),
     pmin1_u(5, 20, 21)),
    (0x60, 0x02, nop_m(), pmax2(6, 22, 23),
     pmin2(7, 22, 23)),
    (0x70, *movl_mlx(24, 0x0080ff800080007f)),
    (0x80, *movl_mlx(25, 0x800001000001ffff)),
    (0x90, 0x02, nop_m(), pack2_sss(8, 24, 25),
     pack2_uss(9, 24, 25)),
    (0xa0, *movl_mlx(26, 0x0000800000007fff)),
    (0xb0, *movl_mlx(27, 0x00010000ffff8000)),
    (0xc0, 0x02, nop_m(), pack4_sss(10, 26, 27),
     nop_i()),
    (0xd0, 0x10, nop_m(), nop_i(),
     br_cond(0xd0, 0xd0)),
], {
    "ip": 0xd0,
    "r4": 0x20ff8002ffff0003,
    "r5": 0x10017f017f000002,
    "r6": 0x7fff7fff00030001,
    "r7": 0x800180000002ffff,
    "r8": 0x807f01ff7f807f7f,
    "r9": 0x00ff01008000807f,
    "r10": 0x7fff80007fff7fff,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_psad1_decode = require_registers("psad1_decode", [
    (0x10, *movl_mlx(20, 0x0102030405060708)),
    (0x20, *movl_mlx(21, 0x0806040200060a08)),
    (0x30, 0x02, nop_m(), psad1(4, 20, 21),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {
    "ip": 0x40,
    "r4": 0x16,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

# ARs 48-63 and 112-127 are ignored (SDM Vol. 1 Table 3-3): writes are
# dropped and reads return 0 without a fault, as PAL_REGISTER_INFO request 1
# reports.
test_ignored_ars_read_zero = require_registers("ignored_ars_read_zero", [
    (0x10, 0x00, nop_m(), addl(9, 0x1234, 0), nop_i()),
    (0x20, 0x00, mov_m_gr_ar(9, 48), nop_i(), nop_i()),
    (0x30, 0x00, mov_m_ar_gr(10, 48), nop_i(), nop_i()),
    (0x40, 0x00, mov_m_gr_ar(9, 127), nop_i(), nop_i()),
    (0x50, 0x00, mov_m_ar_gr(11, 127), nop_i(), nop_i()),
    (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
], {"ip": 0x60, "exception": IA64_EXCP_NONE, "r9": 0x1234, "r10": 0,
    "r11": 0}, entry=0x10)

test_fc_i_sync_i_decode = require_registers("fc_i_sync_i_decode", [
    (0x10, *movl_mlx(30, 0x200)),
    (0x20, 0x10, fc_i(30), adds(30, 32, 30),
     br_cond(0x20, 0x30)),
    (0x30, 0x08, sync_i(), adds(31, 1, 0),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "exception": IA64_EXCP_NONE, "r30": 0x220,
    "r31": 1}, entry=0x10)

test_srlz_sync_ignored_bit_decode = require_registers(
    "srlz_sync_ignored_bit_decode", [
        (0x10, 0x00, srlz_d(ignored36=1), adds(20, 1, 0),
         nop_i()),
        (0x20, 0x00, srlz_i(ignored36=1), adds(21, 2, 0),
         nop_i()),
        (0x30, 0x00, sync_i(ignored36=1), adds(22, 3, 0),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "exception": IA64_EXCP_NONE,
        "r20": 1,
        "r21": 2,
        "r22": 3,
    }, entry=0x10)


test_fwb_decode = require_registers("fwb_decode", [
    (0x10, 0x00, fwb(ignored36=1, ignored=0x73963), adds(23, 4, 0),
     nop_i()),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {
    "ip": 0x20,
    "exception": IA64_EXCP_NONE,
    "r23": 4,
}, entry=0x10)

test_mf_ignored_bit_decode = require_registers("mf_ignored_bit_decode", [
    (0x10, 0x00, mf(ignored36=1, ignored=0x150bd), adds(24, 5, 0),
     nop_i()),
    (0x20, 0x00, mf(advanced=True, ignored36=1, ignored=0x4a319),
     adds(25, 6, 0), nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {
    "ip": 0x30,
    "exception": IA64_EXCP_NONE,
    "r24": 5,
    "r25": 6,
}, entry=0x10)

test_shladdp4_decode = require_registers("shladdp4_decode", [
    (0x10, 0x00, addl(29, 3, 0), addl(28, 1, 0),
     nop_i()),
    (0x20, 0x02, nop_m(), shladdp4(9, 29, 2, 0),
     shladd(10, 29, 4, 28)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r9": 12, "r10": 49}, entry=0x10)

test_padd1_decode = require_registers("padd1_decode", [
    (0x10, 0x00, addl(3, 0x010203, 0), addl(4, 0x010101, 0),
     nop_i()),
    (0x20, 0x02, nop_m(), padd1(5, 3, 4),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r5": 0x020304}, entry=0x10)

# A multimedia instruction with r0 as destination raises Illegal Operation
# (writing GR0 is architecturally illegal), same as every other GR writer.
# Pinned because another branch's SIMD rework silently *ignored* r0
# destinations after its env-writing helpers had corrupted the r0 global --
# neither behaviour is this one.
test_padd1_r0_destination_illegal = require_exception(
    "padd1_r0_destination_illegal", [
        (0x10, 0x00, addl(3, 0x010203, 0), addl(4, 0x010101, 0),
         nop_i()),
        (0x20, 0x02, nop_m(), padd1(0, 3, 4),
         nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x20)

test_psub1_uuu_decode = require_registers("psub1_uuu_decode", [
    (0x10, *movl_mlx(3, 0x000102ff000102ff)),
    (0x20, *movl_mlx(4, 0x0101010101010101)),
    (0x30, 0x02, nop_m(), psub1_uuu(5, 3, 4),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r5": 0x000001fe000001fe}, entry=0x10)

test_pshladd2_decode = require_registers("pshladd2_decode", [
    (0x10, *movl_mlx(3, 0x7fff40000001ffff)),
    (0x20, *movl_mlx(4, 0x00010001ffff0001)),
    (0x30, 0x02, nop_m(), pshladd2(5, 3, 3, 4),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r5": 0x7fff7fff0007fff9}, entry=0x10)

# SDM Vol 3 pshladd operation: a lane whose shift saturates keeps the
# saturated value; y is added only to an unsaturated shift.
test_pshladd2_shift_overflow_suppresses_add = require_registers(
    "pshladd2_shift_overflow_suppresses_add", [
        (0x10, *movl_mlx(3, 0xc0003fffbfff4000)),
        (0x20, *movl_mlx(4, 0x000100010001ffff)),
        (0x30, 0x02, nop_m(), pshladd2(5, 3, 1, 4), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "r5": 0x80017fff80007fff,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

# A10 ct2d = 3 (count 4) is reserved if PR[qp] is 1 (SDM Vol 3 Table 4-74).
test_packed_shift_add_count4_predicated_off_is_nop = require_registers(
    "packed_shift_add_count4_predicated_off_is_nop", [
        (0x10, 0x02, nop_m(), pshladd2(5, 3, 4, 4, qp=1),
         pshradd2(6, 3, 4, 4, qp=1)),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "r5": 0,
        "r6": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_packed_shift_add_count4_true_illegal = require_exception(
    "packed_shift_add_count4_true_illegal", [
        (0x10, 0x02, nop_m(), pshladd2(5, 3, 4, 4), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_pshradd2_decode = require_registers("pshradd2_decode", [
    (0x10, *movl_mlx(3, 0x80007fff0004fffc)),
    (0x20, *movl_mlx(4, 0x000100017fff8000)),
    (0x30, 0x02, nop_m(), pshradd2(5, 3, 1, 4),
     nop_i()),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r5": 0xc00140007fff8000}, entry=0x10)

test_shl_var_ignored_bit_decode = require_registers(
    "shl_var_ignored_bit_decode", [
        (0x10, 0x00, addl(8, 0x12, 0), addl(9, 4, 0),
         nop_i()),
        (0x20, 0x02, nop_m(), shl_var(10, 8, 9, ignored=1),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r10": 0x120}, entry=0x10)

test_mpy4_decode = require_registers("mpy4_decode", [
    (0x10, 0x00, nop_m(), addl(31, 4, 0), adds(10, 0x55, 0)),
    (0x20, 0x00, mov_cpuid(29, 31), nop_i(),
     mpy4(10, 0, 0, ignored=1, qp=1)),
    (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
], {
    "ip": 0x30,
    "r10": 0x55,
    "r29": 1,
    "exception": IA64_EXCP_NONE,
}, entry=0x10, cpu="madison")

test_mpy4_unsupported_true_illegal = require_exception(
    "mpy4_unsupported_true_illegal", [
        (0x10, 0x00, nop_m(), nop_i(), mpy4(10, 0, 0)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="madison")

test_mpyshl4_decode = require_registers("mpyshl4_decode", [
    (0x10, 0x00, nop_m(), addl(31, 4, 0), adds(10, 0x55, 0)),
    (0x20, 0x00, mov_cpuid(29, 31), nop_i(),
     mpyshl4(10, 0, 0, ignored=1, qp=1)),
    (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
], {
    "ip": 0x30,
    "r10": 0x55,
    "r29": 5,
    "exception": IA64_EXCP_NONE,
}, entry=0x10, cpu="montecito")

test_mpyshl4_unsupported_true_illegal = require_exception(
    "mpyshl4_unsupported_true_illegal", [
        (0x10, 0x00, nop_m(), nop_i(), mpyshl4(10, 0, 0)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="montecito")

test_pshr_decode = require_registers("pshr_decode", [
    (0x10, *movl_mlx(24, 0x800000007fffffff)),
    (0x20, *movl_mlx(25, 0x80017fff0001ffff)),
    (0x30, 0x00, addl(26, 4, 0), addl(27, 40, 0),
     nop_i()),
    (0x40, 0x00, nop_m(), pshr4(28, 24, 12, ignored=7),
     pshr4(29, 24, 27, unsigned=True, variable=True)),
    (0x50, 0x00, nop_m(), pshr2(30, 25, 26, variable=True),
     pshr2(31, 25, 16, unsigned=True, ignored=5)),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "r28": 0xfff800000007ffff,
    "r29": 0,
    "r30": 0xf80007ff0000ffff,
    "r31": 0,
}, entry=0x10)

test_pshl_decode = require_registers("pshl_decode", [
    (0x10, *movl_mlx(24, 0x0001000200030004)),
    (0x20, *movl_mlx(25, 0x0000000100000002)),
    (0x30, 0x00, addl(26, 4, 0), addl(27, 8, 0),
     nop_i()),
    (0x40, 0x00, nop_m(), pshl2(28, 24, 26, ignored=1),
     pshl4(29, 25, 27, ignored=1)),
    (0x50, 0x00, nop_m(), pshl2_fixed(30, 24, 16),
     pshl4_fixed(31, 24, 31)),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "r28": 0x0010002000300040,
    "r29": 0x0000010000000200,
    "r30": 0,
    "r31": 0,
}, entry=0x10)

test_pshl_fixed_complement_count_decode = require_registers(
    "pshl_fixed_complement_count_decode", [
        (0x10, *movl_mlx(8, 0x0000000000000080)),
        (0x20, *movl_mlx(9, 0x0000000000000080)),
        (0x30, 0x01, nop_m(), pshl4_fixed(8, 8, 24, ignored=7),
         pshl2_fixed(9, 9, 8, ignored=7)),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "r8": 0x0000000080000000,
        "r9": 0x0000000000008000,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_addp4_decode = require_registers("addp4_decode", [
    (0x10, 0x00, addl(3, 0x5a4d, 0), addl(4, 0x1000, 0),
     nop_i()),
    (0x20, 0x02, nop_m(), addl(6, 3, 0),
     nop_i()),
    (0x30, 0x02, nop_m(), dep(4, 6, 4, 30, 2),
     nop_i()),
    (0x40, 0x02, nop_m(), addp4(5, 3, 4),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r5": 0x60000000c0006a4d}, entry=0x10)

test_addp4_imm_negative_decode = require_registers("addp4_imm_negative_decode", [
    (0x10, 0x02, nop_m(), addp4_imm(16, -1, 0),
     nop_i()),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {"ip": 0x20, "r16": 0xffffffff}, entry=0x10)

test_addp4_imm_a4_decode = require_registers("addp4_imm_a4_decode", [
    (0x10, 0x02, nop_m(), addp4_imm(24, -2048, 0),
     addp4_imm(14, -256, 0)),
    (0x20, 0x10, nop_m(), nop_i(),
     br_cond(0x20, 0x20)),
], {
    "ip": 0x20,
    "r24": 0xfffff800,
    "r14": 0xffffff00,
}, entry=0x10)

test_addp4_imm_positive_decode = require_registers(
    "addp4_imm_positive_decode", [
        (0x10, 0x02, nop_m(), addp4_imm(24, 1, 0), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "r24": 1,
    }, entry=0x10)

test_cdboot_word_add_cloop_decode = require_registers(
    "cdboot_word_add_cloop_decode",
    [
        (0x10, 0x00, alloc(32, 8, 0, 0, 0), nop_i(),
         nop_i()),
        (0x20, *movl_mlx(32, 0x8000)),
        (0x30, *movl_mlx(33, 0x9000)),
        (0x40, *movl_mlx(34, 0xa000)),
        (0x50, *movl_mlx(16, 0xffffffff)),
        (0x60, *movl_mlx(17, 0x00000001)),
        (0x70, 0x08, st4_postinc(33, 16, 4),
         st4_postinc(34, 17, 4), nop_i()),
        (0x80, *movl_mlx(16, 0x00000000)),
        (0x90, *movl_mlx(17, 0xffffffff)),
        (0xa0, 0x08, st4_postinc(33, 16, 4),
         st4_postinc(34, 17, 4), nop_i()),
        (0xb0, *movl_mlx(16, 0xffffffff)),
        (0xc0, *movl_mlx(17, 0x00000001)),
        (0xd0, 0x08, st4_postinc(33, 16, 4),
         st4_postinc(34, 17, 4), nop_i()),
        (0xe0, *movl_mlx(16, 0x00000001)),
        (0xf0, *movl_mlx(17, 0x00000002)),
        (0x100, 0x08, st4_postinc(33, 16, 4),
         st4_postinc(34, 17, 4), nop_i()),
        (0x110, *movl_mlx(32, 0x8000)),
        (0x120, *movl_mlx(33, 0x9000)),
        (0x130, *movl_mlx(34, 0xa000)),
        (0x140, 0x00, nop_m(), adds(8, 0, 0),
         adds(35, 4, 0)),
        (0x150, 0x02, nop_m(), mov_lc_imm(7),
         nop_i()),
        (0x160, 0x00, nop_m(), cmp4_ltu_unc(0, 15, 0, 35),
         mov_i_ar_gr(26, 65)),
        (0x170, 0x10, nop_m(), addp4(31, 35, 0),
         br_cond(0x170, 0x300, qp=15)),
        (0x180, 0x00, nop_m(), adds(30, -1, 31),
         nop_i()),
        (0x190, 0x02, nop_m(), mov_lc_gr(30),
         nop_i()),
        (0x1a0, 0x08, ld4_postinc(31, 33, 4),
         ld4_postinc(30, 34, 4), addp4(29, 8, 0)),
        (0x1b0, 0x00, nop_m(), add(28, 30, 31),
         add(27, 28, 29)),
        (0x1c0, 0x10, st4_postinc(32, 27, 4),
         shr_u_imm(8, 27, 32), br_cloop(0x1c0, 0x1a0)),
        (0x1d0, 0x02, nop_m(), mov_lc_gr(26),
         nop_i()),
        (0x1e0, *movl_mlx(3, 0x8000)),
        (0x1f0, 0x08, ld4_postinc(10, 3, 4), nop_m(),
         nop_i()),
        (0x200, 0x08, ld4_postinc(11, 3, 4), nop_m(),
         nop_i()),
        (0x210, 0x08, ld4_postinc(12, 3, 4), nop_m(),
         nop_i()),
        (0x220, 0x08, ld4_postinc(13, 3, 4), nop_m(),
         mov_ar_lc(9)),
        (0x230, 0x10, nop_m(), nop_i(),
         br_cond(0x230, 0x230)),
        (0x300, 0x10, nop_m(), nop_i(),
         br_cond(0x300, 0x300)),
    ],
    {
        "ip": 0x230,
        "r8": 0,
        "r9": 7,
        "r10": 0,
        "r11": 0,
        "r12": 1,
        "r13": 4,
        "r32": 0x8010,
        "r33": 0x9010,
        "r34": 0xa010,
    },
    entry=0x10,
)

test_sync_i_ignored_fields_do_not_write_gr = require_registers(
    "sync_i_ignored_fields_do_not_write_gr", [
        (0x10, 0x00, nop_m(), adds(5, 0x55, 0), nop_i()),
        (0x20, 0x00, sync_i(ignored=5), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "r5": 0x55,
    }, entry=0x10)

test_private_extension_opcode_illegal = require_exception(
    "private_extension_opcode_illegal",
    [
        (0x10, 0x11, nop_m(),
         op(0xf) | bitfield(1, 26, 1) | bitfield(0, 27, 6),
         nop_b()),
    ],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_clrrrb_b_decode = require_exception("clrrrb_b_decode", [
    (0x10, 0x13, nop_m(), nop_b(), clrrrb_b()),
    (0x20, 0x11, nop_m(), nop_i(), break_b()),
], IA64_EXCP_BREAK, fault_ip=0x20)

test_clrrrb_pr_b_decode = require_exception("clrrrb_pr_b_decode", [
    (0x10, 0x11, nop_m(), nop_i(),
     clrrrb_pr_b(qp=1, ignored=0x1965d4)),
    (0x20, 0x11, nop_m(), nop_i(), break_b()),
], IA64_EXCP_BREAK, fault_ip=0x20)

test_br_ctop_many_decode = require_exception("br_ctop_many_decode", [
    (0x10, 0x00, nop_m(), addl(8, 1, 0), nop_i()),
    (0x20, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
    (0x30, 0x13, nop_m(), nop_b(), br_ctop_many(0x30, 0x30)),
    (0x40, 0x11, nop_m(), nop_i(), break_b()),
], IA64_EXCP_BREAK, fault_ip=0x40)

test_br_cloop_requires_slot2 = require_exception(
    "br_cloop_requires_slot2", [
        (0x10, 0x12, nop_m(), br_cloop(0x10, 0x10), nop_b()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_reserved_application_register_is_illegal = require_exception(
    "reserved_application_register_is_illegal", [
        (0x10, 0x00, mov_m_ar_gr(8, 8), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_ssm_reserved_mask_field_fault = require_exception(
    "ssm_reserved_mask_field_fault", [
        (0x10, 0x00, ssm(1), nop_i(), nop_i()),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x10)

test_privileged_instruction_rejected_at_cpl3 = require_registers(
    "privileged_instruction_rejected_at_cpl3", [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, 0x00, nop_m(), adds(31, 0x50, 0), nop_i()),
        *rfi_to_gr(0x30, 19, 31),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, 0x00, ssm(IA64_PSR_I), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x10,
                 IA64_GENERAL_VECTOR + 0x10)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x10,
    }, entry=0x10)


# rsm and ssm test the privilege level before the reserved mask bits (SDM Vol.
# 3, rsm and ssm operation).
def _reserved_mask_at_cpl3_case(name, insn):
    return require_registers(name, [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, 0x00, nop_m(), adds(31, 0x50, 0), nop_i()),
        *rfi_to_gr(0x30, 19, 31),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, 0x00, insn, nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x10,
                 IA64_GENERAL_VECTOR + 0x10)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0x10,
    }, entry=0x10)


test_ssm_reserved_mask_cpl3_privileged_operation = _reserved_mask_at_cpl3_case(
    "ssm_reserved_mask_cpl3_privileged_operation", ssm(1))
test_rsm_reserved_mask_cpl3_privileged_operation = _reserved_mask_at_cpl3_case(
    "rsm_reserved_mask_cpl3_privileged_operation", rsm(1))

test_predicated_off_privileged_instruction_does_not_fault = require_registers(
    "predicated_off_privileged_instruction_does_not_fault", [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, 0x00, nop_m(), adds(31, 0x50, 0), nop_i()),
        *rfi_to_gr(0x30, 19, 31),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, 0x00, ssm(IA64_PSR_I, qp=1), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

# A move to or from an interruption CR with PSR.ic = 1 is an Illegal Operation
# fault, tested before the privilege and before the NaT bit of the source (SDM
# Vol 3 mov cr).
test_mov_from_iip_cpl3_psr_ic_illegal_operation = require_registers(
    "mov_from_iip_cpl3_psr_ic_illegal_operation", [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, 0x00, nop_m(), adds(31, 0x50, 0), nop_i()),
        *rfi_to_gr(0x30, 19, 31),
        (0x50, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(31, 17),
         nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x10,
                 IA64_GENERAL_VECTOR + 0x10)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x10,
        "exception": IA64_EXCP_NONE,
        "r31": 0,
    }, entry=0x10)

test_mov_to_iip_psr_ic_precedes_nat_consumption = require_exception(
    "mov_to_iip_psr_ic_precedes_nat_consumption", [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0), nop_i()),
        (0x20, 0x08, ld8_fill_postinc(2, 6, 0), nop_m(), nop_i()),
        (0x30, 0x00, mov_m_gr_cr(2, 19), nop_i(), nop_i()),
        (0x200, 0x00, 0, 0, 0),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x30, entry=0x10)


def _reserved_cells_case(name, bundles):
    """Each bundle must fault; the handler counts and steps to the next."""
    end = 0x40 + 0x10 * len(bundles)
    return require_registers(name, [
        (0x10, 0x00, nop_m(), addl(3, 0x8000, 0), adds(30, 0, 0)),
        (0x20, 0x00, ssm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        *((0x40 + 0x10 * i, *bundle) for i, bundle in enumerate(bundles)),
        (end, 0x10, nop_m(), nop_i(), br_cond(end, end)),
        (IA64_GENERAL_VECTOR, 0x09, mov_m_cr_gr(20, 19), nop_m(),
         adds(30, 1, 30)),
        (IA64_GENERAL_VECTOR + 0x10, 0x01, nop_m(), adds(20, 0x10, 20),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x01, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x30, 0x11, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": end,
        "exception": IA64_EXCP_NONE,
        "r30": len(bundles),
    }, entry=0x10)


# Cells of the integer ALU table without an instruction (SDM Vol 3 Table 4-9):
# the shifts, extracts and multiplies are I-unit instructions of opcodes 5 and 7.
test_alu_reserved_cells_fault = _reserved_cells_case(
    "alu_reserved_cells_fault", [
        (0x00, op(8) | bitfield(x4, 29, 4) | bitfield(x2b, 27, 2) |
         bitfield(3, 20, 7) | bitfield(8, 6, 7), nop_i(), nop_i())
        for x4, x2b in ((0, 3), (5, 0), (7, 0), (7, 1), (8, 0), (8, 1),
                        (8, 2), (0xa, 1))
    ])

# A store has no register-update form (SDM Vol 3 Table 4-35), and lfetch no
# x = 1 form (Tables 4-37 and 4-38).
test_fp_memory_reserved_cells_fault = _reserved_cells_case(
    "fp_memory_reserved_cells_fault", [
        *((0x00, op(6) | bitfield(1, 36, 1) | bitfield(x6, 30, 6) |
           bitfield(3, 20, 7) | bitfield(2, 13, 7), nop_i(), nop_i())
          for x6 in (0x30, 0x31, 0x32, 0x33, 0x3b)),
        *((0x00, op(6) | bitfield(m, 36, 1) | bitfield(x6, 30, 6) |
           bitfield(1, 27, 1) | bitfield(3, 20, 7), nop_i(), nop_i())
          for m in (0, 1) for x6 in (0x2c, 0x2d, 0x2e, 0x2f)),
    ])


def _with_x_slot_bits(bundle, bits):
    return (*bundle[:3], bundle[3] | bits)


# movl has vc = 0 (SDM Vol 3 Table 4-71); break.x, nop.x and hint.x have
# x3 = 0 (Tables 4-69 and 4-70).
test_mlx_reserved_cells_fault = _reserved_cells_case(
    "mlx_reserved_cells_fault", [
        _with_x_slot_bits(movl_mlx(8, 0x1234), bitfield(1, 20, 1)),
        *(_with_x_slot_bits(nop_x_mlx(0), bitfield(x3, 33, 3))
          for x3 in range(1, 8)),
        *(_with_x_slot_bits(hint_x_mlx(0), bitfield(x3, 33, 3))
          for x3 in range(1, 8)),
    ])

test_br_ctop_self_loop_budgeted = require_registers(
    "br_ctop_self_loop_budgeted", [
        (0x10, 0x00, nop_m(), addl(8, 5000, 0), nop_i()),
        (0x20, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0x30, 0x10, nop_m(), adds(4, 1, 4),
         br_ctop_many(0x30, 0x30)),
        (0x40, 0x02, nop_m(), mov_ar_lc(5), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "r4": 5001,
        "r5": 0,
    }, entry=0x10)

test_brl_call_mlx_decode = require_registers("brl_call_mlx_decode", [
    (0x10, *brl_call_mlx(6, 0x10, 0x40)),
    (0x20, 0x00, adds(8, 1, 0), nop_i(),
     nop_i()),
    (0x40, 0x00, adds(8, 0x5a, 0), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r8": 0x5a}, entry=0x10)

test_brl_call_mlx_no_stop_decode = require_registers(
    "brl_call_mlx_no_stop_decode", [
        (0x10, *brl_call_mlx(6, 0x10, 0x40, template=0x04)),
        (0x20, 0x00, adds(8, 1, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, adds(8, 0x5c, 0), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
    ], {"ip": 0x50, "r8": 0x5c}, entry=0x10)

test_brl_call_mlx_negative_lslot_decode = require_registers(
    "brl_call_mlx_negative_lslot_decode", [
        (0x07000030, *brl_call_mlx(6, 0x07000030, 0x010000d0,
                                   ignored_l=0x3)),
        (0x010000d0, 0x00, adds(8, 0x66, 0), nop_i(), nop_i()),
        (0x010000e0, 0x10, nop_m(), nop_i(),
         br_cond(0x010000e0, 0x010000e0)),
    ], {"ip": 0x010000e0, "r8": 0x66}, entry=0x07000030)

test_brl_cond_mlx_decode = require_registers("brl_cond_mlx_decode", [
    (0x10, *brl_cond_mlx(0x10, 0x40)),
    (0x20, 0x00, adds(8, 1, 0), nop_i(),
     nop_i()),
    (0x40, 0x00, adds(8, 0x5b, 0), nop_i(),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r8": 0x5b}, entry=0x10)

# 245319-002 Vol. 3, brl: the original Itanium does not implement long
# branches and takes an Illegal Operation fault on one.  Presence is
# advertised by CPUID[4].lb, which the merced model clears.
test_brl_call_merced_illegal_operation = require_exception(
    "brl_call_merced_illegal_operation", [
        (0x10, *brl_call_mlx(6, 0x10, 0x40)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="merced")

test_brl_cond_merced_illegal_operation = require_exception(
    "brl_cond_merced_illegal_operation", [
        (0x10, *brl_cond_mlx(0x10, 0x40)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="merced")

# SDM Vol 2 §7.4: the fault is taken regardless of the qualifying predicate.
test_brl_cond_qp_false_merced_still_illegal = require_exception(
    "brl_cond_qp_false_merced_still_illegal", [
        (0x10, *brl_cond_mlx(0x10, 0x40, qp=1)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="merced")

test_brl_call_qp_false_merced_still_illegal = require_exception(
    "brl_call_qp_false_merced_still_illegal", [
        (0x10, *brl_call_mlx(6, 0x10, 0x40, qp=1)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, cpu="merced")

test_brl_cond_mlx_no_stop_decode = require_registers(
    "brl_cond_mlx_no_stop_decode", [
        (0x10, *brl_cond_mlx(0x10, 0x40, template=0x04)),
        (0x20, 0x00, adds(8, 1, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, adds(8, 0x5d, 0), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
    ], {"ip": 0x50, "r8": 0x5d}, entry=0x10)

test_hint_x_mlx_decode = require_registers("hint_x_mlx_decode", [
    (0x10, *hint_x_mlx(0x3456789abcde)),
    (0x20, 0x00, adds(8, 0x5c, 0), nop_i(),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r8": 0x5c, "exception": IA64_EXCP_NONE}, entry=0x10)

test_br_call_indirect_completers_decode = require_registers(
    "br_call_indirect_completers_decode", [
        (0x10, 0x01, addl(8, 0x70, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_call_indirect(6, 7, wh=7, many=True, ignored=0xf2f5,
                          bit36=1)),
        (0x40, 0x10, adds(5, 0x33, 0), nop_i(),
         br_call_indirect(6, 7, wh=3, clear=True, ignored=0xd71e, qp=6)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
        (0x70, 0x10, adds(4, 0x5a, 0), nop_i(),
         br_ret(6)),
    ], {"ip": 0x50, "r4": 0x5a, "r5": 0x33}, entry=0x10)

test_br_indirect_ignores_low_bits = require_registers(
    "br_indirect_ignores_low_bits", [
        (0x10, *movl_mlx(8, 0x6f)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_indirect(7, wh=3, many=True, clear=True, bit36=1)),
        (0x40, 0x00, adds(4, 0x11, 0), nop_i(), nop_i()),
        (0x60, 0x00, adds(4, 0x5a, 0), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {"ip": 0x70, "r4": 0x5a}, entry=0x10)

test_br_indirect_predicate_false_falls_through = require_registers(
    "br_indirect_predicate_false_falls_through", [
        (0x10, *movl_mlx(8, 0x60)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, qp=6)),
        (0x40, 0x00, adds(4, 0x33, 0), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
        (0x60, 0x00, adds(4, 0x5a, 0), nop_i(), nop_i()),
    ], {"ip": 0x50, "r4": 0x33}, entry=0x10)

test_br_ia_nonzero_qp_illegal = require_exception(
    "br_ia_nonzero_qp_illegal",
    [(0x10, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1, qp=1))],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_br_ia_psr_di_disabled_transition_fault = require_registers(
    "br_ia_psr_di_disabled_transition_fault", [
        (0x10, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DI)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(),
         nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_indirect(7, btype=1)),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(8, 19), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(9, 17), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20,
                 IA64_GENERAL_VECTOR + 0x20)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x20,
        "r8": 0x40,
        "r9": 0x40 | (2 << IA64_ISR_EI_SHIFT),
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_br_ia_montecito_native_ia32_disabled_fault = require_registers(
    "br_ia_montecito_native_ia32_disabled_fault", [
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x30, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(8, 19), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(9, 17), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20,
                 IA64_GENERAL_VECTOR + 0x20)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x20,
        "r8": 0x40,
        "r9": 0x40 | (2 << IA64_ISR_EI_SHIFT),
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_br_ia_executes_ia32_and_jmpe_returns_to_ia64 = require_registers(
    "br_ia_executes_ia32_and_jmpe_returns_to_ia64", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 34 12 "       # mov ax,0x1234
            "83 c0 02 "       # add ax,2
            "0f b8 00 02")),  # jmpe 0x200
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r1": 0x10a,
        "r8": 0x1236,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

"""An rfi whose IPSR selects IA-32 drops the dirty partition, so the
backing store has nothing left to spill and AR.BSPSTORE meets AR.BSP.
Leaving BSPSTORE behind would break BSPSTORE == BSP - 8*ndirty and leave
AR.RNAT collecting for a group it no longer addresses.  br.ia rejects a
non-empty store up front, but an rfi arrives with whatever the
interrupted context left."""
test_rfi_to_ia32_empties_backing_store = require_registers(
    "rfi_to_ia32_empties_backing_store", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(1, 20, 0, 0, 0),
         nop_i()),
        (0x40, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x50, 0x00, rsm(IA64_PSR_IC), nop_i(),
         nop_i()),
        (0x60, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, IA64_PSR_IS)),
        (0x80, 0x00, nop_m(), adds(31, 0x100, 0),
         nop_i()),
        *rfi_to_gr(0x90, 19, 31),
        ia32_bundle(0x100, bytes.fromhex("0f b8 00 02")),
        (0x200, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0x210, 0x00, mov_m_ar_gr(9, 18), nop_i(),
         nop_i()),
        (0x220, 0x10, nop_m(), nop_i(),
         br_cond(0x220, 0x220)),
    ], {
        "ip": 0x220,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1000a0,
        "r9": 0x1000a0,
    }, entry=0x700, cpu="madison")

test_ia32_indirect_jump_reaches_target = require_registers(
    "ia32_indirect_jump_reaches_target", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 08 01 "       # mov ax,0x108
            "ff e0 "          # jmp ax
            "90 90 90 "       # skipped bytes
            "0f b8 00 02")),  # jmpe 0x200
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r1": 0x10c,
        "r8": 0x108,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_indirect_call_return_reaches_target = require_registers(
    "ia32_indirect_call_return_reaches_target", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, *movl_mlx(12, 0x300)),
        (0x30, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 10 01 "       # mov ax,0x110
            "ff d0 "          # call ax
            "b8 20 01 "       # mov ax,0x120
            "ff e0")),        # jmp ax
        ia32_bundle(0x110, bytes.fromhex("c3")),  # ret
        ia32_bundle(0x120, bytes.fromhex("0f b8 00 02")),
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r1": 0x124,
        "r8": 0x120,
        "r12": 0x300,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# A translation block with four exits, each taken twice before and twice after
# its target is rewritten: every direct link must follow the new code.
_FOUR_EXITS = [(20 + n, 0x200 + 0x100 * n) for n in range(4)]


def _four_exit_target(reg, address, step):
    return (address, 0x10, nop_m(), adds(reg, step, reg),
            br_cond(address, 0x80))


def _rewrite_four_exits():
    bundles = []
    ip = 0x800
    for reg, address in _FOUR_EXITS:
        low, high = bundle_words(*_four_exit_target(reg, address, 0x10)[1:])
        bundles += [
            (ip, *movl_mlx(16, address)),
            (ip + 0x10, *movl_mlx(17, low)),
            (ip + 0x20, *movl_mlx(18, high)),
            (ip + 0x30, 0x01, st8(16, 17), adds(19, 8, 16), nop_i()),
            (ip + 0x40, 0x01, st8(19, 18), nop_i(), nop_i()),
            (ip + 0x50, 0x01, fc_i(16), nop_i(), nop_i()),
        ]
        ip += 0x60
    return bundles + [
        (ip, 0x01, sync_i(), nop_i(), nop_i()),
        (ip + 0x10, 0x01, srlz_i(), nop_i(), nop_i()),
        (ip + 0x20, 0x10, nop_m(), nop_i(), br_cond(ip + 0x20, 0x40)),
    ]


test_four_direct_exits_follow_rewritten_targets = require_registers(
    "four_direct_exits_follow_rewritten_targets", [
        (0x10, 0x10, nop_m(), nop_i(), br_cond(0x10, 0x40)),
        (0x40, 0x01, cmp_eq_imm(6, 0, 0, 10), cmp_eq_imm(7, 0, 1, 10),
         cmp_eq_imm(8, 0, 2, 10)),
        (0x50, 0x16, br_cond(0x50, 0x200, qp=6), br_cond(0x50, 0x300, qp=7),
         br_cond(0x50, 0x400, qp=8)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x500)),
        (0x80, 0x01, adds(10, 1, 10), nop_i(), nop_i()),
        (0x90, 0x01, cmp_eq_imm(9, 14, 4, 10), nop_i(), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0x40, qp=14)),
        (0xb0, 0x01, adds(10, 0, 0), adds(12, 1, 12), nop_i()),
        (0xc0, 0x01, cmp_eq_imm(9, 0, 2, 12), cmp_eq_imm(15, 0, 4, 12),
         nop_i()),
        (0xd0, 0x12, nop_m(), br_cond(0xd0, 0xf0, qp=15),
         br_cond(0xd0, 0x800, qp=9)),
        (0xe0, 0x10, nop_m(), nop_i(), br_cond(0xe0, 0x40)),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
        *(_four_exit_target(reg, address, 1) for reg, address in _FOUR_EXITS),
        *_rewrite_four_exits(),
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        "r12": 4,
        "r20": 0x22,
        "r21": 0x22,
        "r22": 0x22,
        "r23": 0x22,
    }, entry=0x10)

# The same for one exit to another page: it finds its target by the number of
# the block key, not by a direct link.
test_exit_to_other_page_follows_rewritten_target = require_registers(
    "exit_to_other_page_follows_rewritten_target", [
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x9200)),
        (0x50, 0x01, adds(10, 1, 10), nop_i(), nop_i()),
        (0x60, 0x01, cmp_eq_imm(6, 0, 4, 10), cmp_eq_imm(7, 0, 8, 10),
         nop_i()),
        (0x70, 0x12, nop_m(), br_cond(0x70, 0xc0, qp=7),
         br_cond(0x70, 0x800, qp=6)),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x40)),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
        (0x9200, 0x10, nop_m(), adds(20, 1, 20), br_cond(0x9200, 0x50)),
        (0x800, *movl_mlx(16, 0x9200)),
        (0x810, *movl_mlx(17, bundle_words(
            0x10, nop_m(), adds(20, 0x10, 20), br_cond(0x9200, 0x50))[0])),
        (0x820, *movl_mlx(18, bundle_words(
            0x10, nop_m(), adds(20, 0x10, 20), br_cond(0x9200, 0x50))[1])),
        (0x830, 0x01, st8(16, 17), adds(19, 8, 16), nop_i()),
        (0x840, 0x01, st8(19, 18), nop_i(), nop_i()),
        (0x850, 0x01, fc_i(16), nop_i(), nop_i()),
        (0x860, 0x01, sync_i(), nop_i(), nop_i()),
        (0x870, 0x01, srlz_i(), nop_i(), nop_i()),
        (0x880, 0x10, nop_m(), nop_i(), br_cond(0x880, 0x40)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r20": 0x44,
    }, entry=0x40)

test_ia32_self_modifying_store_updates_current_translation_block = \
    require_registers(
        "ia32_self_modifying_store_updates_current_translation_block", [
            *ia32_environment_bundles(
                0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
            (0x10, *movl_mlx(8, 0x100)),
            (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex(
                "c6 05 09 01 00 00 02 "  # mov byte ptr [0x109],2
                "66 b8 01 00 "           # mov ax,1 -> mov ax,2
                "66 0f b8 00 02")),      # jmpe 0x200
            (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
        ], {
            "ip": 0x200,
            "r8": 2,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_br_ia_invalidates_global_alat_entries = require_registers(
    "br_ia_invalidates_global_alat_entries", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, 0x00, addl(3, 0x300, 0), nop_i(), nop_i()),
        (0x20, 0x00, ld8_a(22, 3), nop_i(), nop_i()),
        (0x30, *movl_mlx(8, 0x100)),
        (0x40, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("0f b8 00 02")),
        (0x200, 0x00, chk_a_nc_m(22, 0x200, 0x240),
         adds(4, 1, 0), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_cond(0x210, 0x210)),
        (0x240, 0x10, nop_m(), nop_i(), br_cond(0x240, 0x240)),
        (0x300, 0x00, 0x123456789abcdef0, 0, 0),
    ], {
        "ip": 0x240,
        "r4": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_jmpe_gr1_includes_csd_base = require_registers(
    "ia32_jmpe_gr1_includes_csd_base", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_TEST_CSD | 0x1000),
        # Keep the Real Mode selector/base relationship consistent.
        (0x10, *movl_mlx(17, 0x100)),
        (0x20, *movl_mlx(8, 0x1100)),
        (0x30, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x1100, bytes.fromhex(
            "0f b8 00 04")),  # jmpe CSD.base + 0x400 = 0x1400
        (0x1400, 0x10, nop_m(), nop_i(), br_cond(0x1400, 0x1400)),
    ], {
        "ip": 0x1400,
        "r1": 0x1104,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_descriptor_ignored_bits_preserved_on_jmpe = require_registers(
    "ia32_descriptor_ignored_bits_preserved_on_jmpe", [
        *ia32_environment_bundles(
            0x700, 0x10,
            csd=0x39b0ffff00000000,
            dsd=0x3930ffff00000000,
            ssd=0x3930ffff00000000),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex("0f b8 00 02")),
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r25": 0x09b0ffff00000000,
        "r26": 0x0930ffff00000000,
        "r27": 0x3930ffff00000000,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_cpuid_leaf2_reports_madison_cache_descriptors = require_registers(
    "ia32_cpuid_leaf2_reports_madison_cache_descriptors", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 31 c0 "           # xor eax,eax
            "0f a2 "              # cpuid: highest leaf
            "66 89 c6 "           # mov esi,eax
            "66 b8 02 00 00 00 "  # mov eax,2
            "0f a2")),            # cpuid: cache descriptors
        ia32_bundle(0x110, bytes.fromhex("0f b8 00 02")),
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        # The rx2600's Madison, under Linux and Windows (capture 2026-10-03).
        "ip": 0x200,
        "r8": 0x77aca801,
        "r9": 0xa4a0,
        "r10": 0x008d7e67,
        "r11": 0,
        "r14": 2,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# Above the highest leaf, Madison's engine repeats leaf 2 (rx2600 capture
# 2026-10-03: leaf 80000000h); Merced, with no hardware value, keeps zeros.
test_ia32_cpuid_high_leaf_repeats_leaf2_on_madison = require_registers(
    "ia32_cpuid_high_leaf_repeats_leaf2_on_madison", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 b8 03 00 00 00 "  # mov eax,3
            "0f a2 "              # cpuid
            "66 89 c6")),         # mov esi,eax
        ia32_bundle(0x110, bytes.fromhex(
            "66 b8 00 00 00 80 "  # mov eax,80000000h
            "0f a2 "              # cpuid
            "0f b8 00 02")),      # jmpe 0x200
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r8": 0x77aca801,
        "r9": 0xa4a0,
        "r10": 0x008d7e67,
        "r11": 0,
        "r14": 0x77aca801,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# 245320-003 §8.4 Table 8-2, with the 2 MB L2 descriptor (0x88).
test_ia32_cpuid_leaf2_reports_merced_cache_descriptors = require_registers(
    "ia32_cpuid_leaf2_reports_merced_cache_descriptors", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 31 c0 "
            "0f a2 "
            "66 89 c6 "
            "66 b8 02 00 00 00 "
            "0f a2")),
        ia32_bundle(0x110, bytes.fromhex("0f b8 00 02")),
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r8": 0x00151001,
        "r9": 0x009b9690,
        "r10": 0xffffffff80000000,
        "r11": 0x0000881a,
        "r14": 2,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="merced")

test_ia32_cpuid_leaf1_reports_madison_feature_word = require_registers(
    "ia32_cpuid_leaf1_reports_madison_feature_word", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 b8 01 00 00 00 "  # mov eax,1
            "0f a2 "              # cpuid: signature and feature word
            "0f b8 00 02")),      # jmpe 0x200
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r8": 0x00100f15,
        "r9": 0,
        "r10": 0x4383fbff,
        "r11": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

def ia32_program(code, data, cflg=0):
    """Run CODE at 0x100 with DATA at 0x300; r14 to r18 get 0x320 to 0x340."""
    def blocks(address, content):
        return [ia32_bundle(address + i, content[i:i + 16])
                for i in range(0, len(content), 16)]

    return [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, *movl_mlx(9, cflg)),
        (0x30, 0x00, mov_ar(9, 27), mov_br_gr(7, 8), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        *blocks(0x100, bytes.fromhex(code)),
        (0x200, *movl_mlx(20, 0x320)),
        (0x210, 0x08, ld8(14, 20), nop_m(), adds(21, 8, 20)),
        (0x220, 0x08, ld8(15, 21), nop_m(), adds(22, 16, 20)),
        (0x230, 0x08, ld8(16, 22), nop_m(), adds(23, 24, 20)),
        (0x240, 0x08, ld8(17, 23), nop_m(), adds(24, 32, 20)),
        (0x250, 0x08, ld8(18, 24), nop_m(), nop_i()),
        (0x260, 0x10, nop_m(), nop_i(), br_cond(0x260, 0x260)),
        *blocks(0x300, bytes.fromhex(data).ljust(0x60, bytes(1))),
    ]

# The precision control is for the results of the arithmetic instructions: a
# load and the operand of a compare keep all bits (SDM vol 3, FLD, FCOM).
test_ia32_x87_precision_control_spares_conversions = require_registers(
    "ia32_x87_precision_control_spares_conversions", ia32_program(
        "db e3 "              # fninit
        "d9 2e 00 03 "        # fldcw [0x300]
        "dd 06 08 03 "        # fld qword [0x308]
        "dd 1e 20 03 "        # fstp qword [0x320]
        "db 2e 10 03 "        # fld tbyte [0x310]
        "dc 1e 08 03 "        # fcomp qword [0x308]
        "df e0 "              # fnstsw ax
        "0f b8 00 02",        # jmpe 0x200
        "7f 00 00 00 00 00 00 00 cd ab 89 67 45 23 f1 3f"
        "00 68 5e 4d 3c 2b 1a 89 ff 3f"), {
        "ip": 0x260,
        "r8": 0x4000,
        "r14": 0x3ff123456789abcd,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# 7 + 2^-50 and 2: the quotient rounds to 4 and the remainder is exact.
test_ia32_fprem1_exact_with_quotient_bits = require_registers(
    "ia32_fprem1_exact_with_quotient_bits", ia32_program(
        "db e3 "              # fninit
        "d9 2e 00 03 "        # fldcw [0x300]
        "db 06 04 03 "        # fild dword [0x304]
        "db 2e 10 03 "        # fld tbyte [0x310]
        "d9 f5 "              # fprem1
        "df e0 "              # fnstsw ax
        "dd 1e 20 03 "        # fstp qword [0x320]
        "0f b8 00 02",        # jmpe 0x200
        "7f 00 00 00 02 00 00 00 00 00 00 00 00 00 00 00"
        "00 08 00 00 00 00 00 e0 01 40"), {
        "ip": 0x260,
        "r8": 0x3100,
        "r14": 0xbfeffffffffffff8,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_fsin_of_infinity_is_invalid = require_registers(
    "ia32_fsin_of_infinity_is_invalid", ia32_program(
        "db e3 "              # fninit
        "d9 e8 "              # fld1
        "d9 ee "              # fldz
        "de f9 "              # fdivp st1,st0
        "db e2 "              # fnclex
        "d9 fe "              # fsin
        "df e0 "              # fnstsw ax
        "db 3e 20 03 "        # fstp tbyte [0x320]
        "0f b8 00 02",        # jmpe 0x200
        ""), {
        "ip": 0x260,
        "r8": 0x3801,
        "r14": 0xc000000000000000,
        "r15": 0xffff,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# A store of a denormal value reports an underflow and no denormal operand;
# FXTRACT reports the denormal operand (SDM vol 3, FST and FXTRACT).
test_ia32_x87_denormal_operand_flag = require_registers(
    "ia32_x87_denormal_operand_flag", ia32_program(
        "db e3 "              # fninit
        "db 2e 00 03 "        # fld tbyte [0x300]
        "d9 16 20 03 "        # fst dword [0x320]
        "df e0 "              # fnstsw ax
        "db e2 "              # fnclex
        "d9 f4 "              # fxtract
        "dd 3e 24 03 "        # fnstsw [0x324]
        "0f b8 00 02",        # jmpe 0x200
        "ef cd ab 89 67 45 23 01 00 00"), {
        "ip": 0x260,
        "r8": 0x3830,
        "r14": 0x0000300200000000,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# A control word that unmasks a set flag gives a pending exception, and FNSTENV
# masks all of them (SDM vol 3, FLDCW, FLDENV and FSTENV).
test_ia32_x87_error_summary_follows_masks = require_registers(
    "ia32_x87_error_summary_follows_masks", ia32_program(
        "db e3 "              # fninit
        "d9 e8 "              # fld1
        "d9 ee "              # fldz
        "de f9 "              # fdivp st1,st0
        "d9 2e 00 03 "        # fldcw [0x300]
        "dd 3e 20 03 "        # fnstsw [0x320]
        "d9 36 30 03 "        # fnstenv [0x330]
        "dd 3e 22 03 "        # fnstsw [0x322]
        "81 26 32 03 7f 7f "  # and word [0x332],0x7f7f
        "d9 26 30 03 "        # fldenv [0x330]
        "dd 3e 24 03 "        # fnstsw [0x324]
        "db e2 "              # fnclex
        "0f b8 00 02",        # jmpe 0x200
        "7b 03"), {
        "ip": 0x260,
        "r14": 0x0000b8843804b884,
        "r16": 0x0106bfff3804037b,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# The response to a stack fault: the default NaN, with C1 clear for an
# underflow and set for an overflow (SDM vol 4, FADD and FLD).
test_ia32_x87_masked_stack_underflow = require_registers(
    "ia32_x87_masked_stack_underflow", ia32_program(
        "db e3 "              # fninit
        "d9 e8 "              # fld1
        "d8 c1 "              # fadd st0,st1
        "df e0 "              # fnstsw ax
        "db 3e 20 03 "        # fstp tbyte [0x320]
        "0f b8 00 02",        # jmpe 0x200
        ""), {
        "ip": 0x260,
        "r8": 0x3841,
        "r14": 0xc000000000000000,
        "r15": 0xffff,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_x87_masked_stack_overflow = require_registers(
    "ia32_x87_masked_stack_overflow", ia32_program(
        "db e3 "              # fninit
        "d9 e8 d9 e8 d9 e8 d9 e8 d9 e8 d9 e8 d9 e8 d9 e8 "  # fld1
        "d9 ee "              # fldz
        "df e0 "              # fnstsw ax
        "db 3e 20 03 "        # fstp tbyte [0x320]
        "0f b8 00 02",        # jmpe 0x200
        ""), {
        "ip": 0x260,
        "r8": 0x3a41,
        "r14": 0xc000000000000000,
        "r15": 0xffff,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# An unmasked #I leaves the destination, the stack and EFLAGS as they are
# (SDM vol 4, FST, FADD and FCOMI).
test_ia32_x87_unmasked_invalid_keeps_operands = require_registers(
    "ia32_x87_unmasked_invalid_keeps_operands", ia32_program(
        "db e3 "              # fninit
        "d9 2e 00 03 "        # fldcw [0x300]
        "d9 1e 20 03 "        # fstp dword [0x320]
        "dd 3e 24 03 "        # fnstsw [0x324]
        "db e2 "              # fnclex
        "d9 e8 "              # fld1
        "de c1 "              # faddp st1,st0
        "dd 3e 26 03 "        # fnstsw [0x326]
        "db e2 "              # fnclex
        "31 c0 "              # xor ax,ax
        "db f1 "              # fcomi st0,st1
        "9c 5b "              # pushf; pop bx
        "db e2 "              # fnclex
        "db 3e 30 03 "        # fstp tbyte [0x330]
        "0f b8 00 02",        # jmpe 0x200
        "7e 03 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
        "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
        "78 56 34 12"), {
        "ip": 0x260,
        "r11": 0x46,
        "r14": 0xb8c180c112345678,
        "r16": 0x8000000000000000,
        "r17": 0x3fff,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# An unmasked overflow or underflow gives the result with its exponent moved
# by 0x6000.
test_ia32_x87_unmasked_range_faults_bias_exponent = require_registers(
    "ia32_x87_unmasked_range_faults_bias_exponent", ia32_program(
        "db e3 "              # fninit
        "d9 2e 00 03 "        # fldcw [0x300]
        "db 2e 02 03 "        # fld tbyte [0x302]
        "d8 c0 "              # fadd st0,st0
        "df e0 "              # fnstsw ax
        "db e2 "              # fnclex
        "db 3e 20 03 "        # fstp tbyte [0x320]
        "db 2e 0c 03 "        # fld tbyte [0x30c]
        "d8 0e 16 03 "        # fmul dword [0x316]
        "dd 3e 40 03 "        # fnstsw [0x340]
        "db e2 "              # fnclex
        "db 3e 30 03 "        # fstp tbyte [0x330]
        "0f b8 00 02",        # jmpe 0x200
        "67 03 "
        "00 00 00 00 00 00 00 80 fe 7f "
        "00 00 00 00 00 00 00 80 01 00 "
        "00 00 00 3f"), {
        "ip": 0x260,
        "r8": 0xb888,
        "r14": 0x8000000000000000,
        "r15": 0x1fff,
        "r16": 0x8000000000000000,
        "r17": 0x6000,
        "r18": 0xb890,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# FSCALE can leave the range by more than that: infinity then, in each
# rounding mode, as on a Xeon.
test_ia32_fscale_unmasked_overflow_past_bias = require_registers(
    "ia32_fscale_unmasked_overflow_past_bias", ia32_program(
        "db e3 "              # fninit
        "66 c7 06 04 03 50 c3 00 00 "  # mov dword [0x304],50000
        "d9 2e 00 03 "        # fldcw [0x300]
        "db 06 04 03 "        # fild dword [0x304]
        "d9 e8 "              # fld1
        "d9 fd "              # fscale
        "db e2 "              # fnclex
        "db 3e 20 03 "        # fstp tbyte [0x320]
        "0f b8 00 02",        # jmpe 0x200
        "77 0f"), {
        "ip": 0x260,
        "r14": 0x8000000000000000,
        "r15": 0x7fff,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# C1 with #P tells if the result was rounded up.
test_ia32_x87_c1_reports_rounding_up = require_registers(
    "ia32_x87_c1_reports_rounding_up", ia32_program(
        "db e3 "              # fninit
        "d9 e8 "              # fld1
        "d8 36 00 03 "        # fdiv dword [0x300]
        "dd 3e 20 03 "        # fnstsw [0x320]
        "db e2 "              # fnclex
        "d9 16 28 03 "        # fst dword [0x328]
        "dd 3e 22 03 "        # fnstsw [0x322]
        "d9 2e 04 03 "        # fldcw [0x304]
        "d9 e8 "              # fld1
        "d8 36 00 03 "        # fdiv dword [0x300]
        "dd 3e 24 03 "        # fnstsw [0x324]
        "d9 1e 2c 03 "        # fstp dword [0x32c]
        "dd 3e 26 03 "        # fnstsw [0x326]
        "0f b8 00 02",        # jmpe 0x200
        "00 00 40 40 7f 0f"), {
        "ip": 0x260,
        "r14": 0x382030203a203a20,
        "r15": 0x3eaaaaaa3eaaaaab,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# FNSTSW AX is a control instruction, and the operand address of a 16-bit
# address size has 16 bits: the environment has the addresses of FLD.
test_ia32_x87_environment_pointers = require_registers(
    "ia32_x87_environment_pointers", ia32_program(
        "db e3 "              # fninit
        "bb f0 ff "           # mov bx,0xfff0
        "be 10 03 "           # mov si,0x310
        "d9 00 "              # fld dword [bx+si]
        "df e0 "              # fnstsw ax
        "d9 36 30 03 "        # fnstenv [0x330]
        "0f b8 00 02",        # jmpe 0x200
        "00 00 40 40"), {
        "ip": 0x260,
        "r8": 0x3800,
        "r16": 0x01083fff3800037f,
        "r17": 0x000003000100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# DP is not written if the last x87 instruction had no memory operand (SDM
# vol 4, FXSAVE).
test_ia32_fxsave_keeps_data_pointer = require_registers(
    "ia32_fxsave_keeps_data_pointer", ia32_program(
        "db e3 "              # fninit
        "66 c7 06 10 04 78 56 34 12 "  # mov dword [0x410],0x12345678
        "d9 06 00 03 "        # fld dword [0x300]
        "d9 e8 "              # fld1
        "0f ae 06 00 04 "     # fxsave [0x400]
        "66 a1 10 04 "        # mov eax,[0x410]
        "66 a3 20 03 "        # mov [0x320],eax
        "d9 06 00 03 "        # fld dword [0x300]
        "0f ae 06 00 04 "     # fxsave [0x400]
        "66 a1 10 04 "        # mov eax,[0x410]
        "66 a3 24 03 "        # mov [0x324],eax
        "0f b8 00 02",        # jmpe 0x200
        "00 00 40 40"), {
        "ip": 0x260,
        "r14": 0x0000030012345678,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_aam_base_above_7f = require_registers(
    "ia32_aam_base_above_7f", ia32_program(
        "b8 95 00 "           # mov ax,0x95
        "d4 90 "              # aam 0x90
        "0f b8 00 02",        # jmpe 0x200
        ""), {
        "ip": 0x260,
        "r8": 0x0105,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# A CVTPI2PS from memory leaves the x87 state alone, one from a register
# makes it an MMX state (SDM vol 4, CVTPI2PS).
test_ia32_cvtpi2ps_memory_keeps_x87_state = require_registers(
    "ia32_cvtpi2ps_memory_keeps_x87_state", ia32_program(
        "db e3 "              # fninit
        "0f 2a 06 00 03 "     # cvtpi2ps xmm0,[0x300]
        "d9 36 30 03 "        # fnstenv [0x330]
        "0f 2a c0 "           # cvtpi2ps xmm0,mm0
        "d9 36 40 03 "        # fnstenv [0x340]
        "0f b8 00 02",        # jmpe 0x200
        "", cflg=(1 << 9) << 32), {
        "ip": 0x260,
        "r16": 0x0000ffff0000037f,
        "r18": 0x000055550000037f,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# A write to an MMX register sets the sign and the exponent of the x87 register
# to ones (SDM vol 1, 6.2.6): a zero in MM0 is a special value for FNSTENV.
test_ia32_mmx_write_sets_x87_exponent = require_registers(
    "ia32_mmx_write_sets_x87_exponent", ia32_program(
        "db e3 "              # fninit
        "0f 6f 06 00 03 "     # movq mm0,[0x300]
        "d9 36 30 03 "        # fnstenv [0x330]
        "db 3e 20 03 "        # fstp tbyte [0x320]
        "0f 77 "              # emms
        "0f b8 00 02",        # jmpe 0x200
        ""), {
        "ip": 0x260,
        "r14": 0,
        "r15": 0xffff,
        "r16": 0x55560000037f,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# Two NaNs give the first one, and RCPPS treats a denormal as a zero (SDM vol
# 3, table 3-3 and RCPPS "Comments").
test_ia32_sse_nan_order_and_rcpps_denormal = require_registers(
    "ia32_sse_nan_order_and_rcpps_denormal", ia32_program(
        "0f ae 16 50 03 "     # ldmxcsr [0x350]
        "0f 10 06 00 03 "     # movups xmm0,[0x300]
        "0f 10 0e 10 03 "     # movups xmm1,[0x310]
        "0f 58 c1 "           # addps xmm0,xmm1
        "0f 53 c9 "           # rcpps xmm1,xmm1
        "0f 11 06 20 03 "     # movups [0x320],xmm0
        "0f 11 0e 30 03 "     # movups [0x330],xmm1
        "0f ae 1e 40 03 "     # stmxcsr [0x340]
        "0f b8 00 02",        # jmpe 0x200
        "01 00 c0 7f 02 00 80 7f 00 00 80 3f 00 00 80 bf"
        "45 23 c1 ff 55 55 c5 7f 01 00 00 00 01 00 00 80" +
        "00" * 0x30 + "80 1f 00 00", cflg=1 << (32 + 9)), {
        "ip": 0x260,
        "r14": 0x7fc000027fc00001,
        "r15": 0xbf8000003f800000,
        "r16": 0x7fc55555ffc12345,
        "r17": 0xff8000007f800000,
        "r18": 0x1fa3,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

# Merced's IA-32 engine identifies as x86 family 7 (AP-485's assignment for
# the original Itanium); model/stepping mirror the native C2 identity.
test_ia32_cpuid_leaf1_reports_merced_signature = require_registers(
    "ia32_cpuid_leaf1_reports_merced_signature", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "66 b8 01 00 00 00 "  # mov eax,1
            "0f a2 "              # cpuid: signature and feature word
            "0f b8 00 02")),      # jmpe 0x200
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
    ], {
        "ip": 0x200,
        "r8": 0x708,
        "r9": 0,
        "r10": 0x4383fbbf,
        "r11": 0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="merced")

test_ia32_x87_top_round_trips_through_fsr = require_registers(
    "ia32_x87_top_round_trips_through_fsr", [
        *ia32_environment_bundles(0x700, 0x10),
        # Begin with TOP=3 and all eight physical x87 registers empty.
        (0x10, *movl_mlx(3, 0x55550000 | (3 << 11))),
        (0x20, 0x00, mov_m_gr_ar(3, 28), nop_i(), nop_i()),
        (0x30, *movl_mlx(8, 0x100)),
        (0x40, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "d9 e8 "             # fld1: TOP 3 -> 2, physical tag 2 valid
            "0f b8 00 02")),     # jmpe 0x200
        (0x200, 0x00, mov_m_ar_gr(8, 28), nop_i(), nop_i()),
        (0x210, 0x00, mov_m_ar_gr(9, 29), nop_i(), nop_i()),
        (0x220, 0x10, nop_m(), nop_i(), br_cond(0x220, 0x220)),
    ], {
        "ip": 0x220,
        "r8": (0x55550000 & ~(1 << 20)) | (2 << 11),
        "r9": (0x1e8 << 48) | 0x100,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_fldenv_restores_x87_environment = require_registers(
    "ia32_fldenv_restores_x87_environment", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
        # Protected mode selects the 32-bit protected-mode FLDENV layout.
        (0x10, *movl_mlx(3, 1)),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(8, 0x100)),
        (0x40, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "d9 25 00 03 00 00 "        # fldenv [0x300]
            "0f b8 00 02 00 00")),      # jmpe 0x200
        (0x200, 0x00, mov_m_ar_gr(8, 21), nop_i(), nop_i()),
        (0x210, 0x00, mov_m_ar_gr(9, 28), nop_i(), nop_i()),
        (0x220, 0x00, mov_m_ar_gr(10, 29), nop_i(), nop_i()),
        (0x230, 0x00, mov_m_ar_gr(11, 30), nop_i(), nop_i()),
        (0x240, 0x10, nop_m(), nop_i(), br_cond(0x240, 0x240)),
        # FCW, FSW(TOP=5), FTW(all empty), FIP, FCS/FOP, FDP, FDS.
        raw_bundle(0x300, 0x000028000000037f, 0x123456780000ffff),
        raw_bundle(0x310, 0x8765432105ab2468, 0x0000000000001357),
    ], {
        "ip": 0x240,
        "r8": 0x037f,
        "r9": 0x55550000 | (5 << 11),
        "r10": (0x5ab << 48) | (0x2468 << 32) | 0x12345678,
        "r11": (0x1357 << 32) | 0x87654321,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_fnstenv_saves_x87_environment_and_masks_exceptions = \
    require_registers(
        "ia32_fnstenv_saves_x87_environment_and_masks_exceptions", [
            *ia32_environment_bundles(
                0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
            # Start with every x87 register empty and every exception unmasked.
            (0x10, *movl_mlx(3, 0x55550000)),
            (0x20, 0x00, mov_m_gr_ar(3, 28), nop_i(), nop_i()),
            (0x30, 0x00, mov_m_gr_ar(0, 21), nop_i(), nop_i()),
            (0x40, *movl_mlx(3, 1)),
            (0x50, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
            (0x60, *movl_mlx(8, 0x100)),
            (0x70, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
            (0x80, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
            ia32_bundle(0x100, bytes.fromhex(
                "d9 e8 "                    # fld1: TOP 0 -> 7
                "d9 35 00 03 00 00 "        # fnstenv [0x300]
                "0f b8 00 02 00 00")),      # jmpe 0x200
            (0x200, 0x00, mov_m_ar_gr(8, 21), nop_i(), nop_i()),
            (0x210, 0x00, addl(3, 0x300, 0), nop_i(), nop_i()),
            (0x220, 0x00, ld8(9, 3), nop_i(), nop_i()),
            (0x230, 0x00, addl(3, 0x308, 0), nop_i(), nop_i()),
            (0x240, 0x00, ld8(10, 3), nop_i(), nop_i()),
            (0x250, 0x00, addl(3, 0x310, 0), nop_i(), nop_i()),
            (0x260, 0x00, ld8(11, 3), nop_i(), nop_i()),
            (0x270, 0x10, nop_m(), nop_i(), br_cond(0x270, 0x270)),
            raw_bundle(0x300, 0, 0),
            raw_bundle(0x310, 0, 0),
        ], {
            "ip": 0x270,
            "r8": 0x3f,
            "r9": 0x0000380000000000,
            "r10": 0x0000010000003fff,
            "r11": 0x0000000001e80000,
            "exception": IA64_EXCP_NONE,
        }, entry=0x700, cpu="madison")

test_ia32_fxsave_records_x87_pointers_and_mxcsr_mask = require_registers(
    "ia32_fxsave_records_x87_pointers_and_mxcsr_mask", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
        (0x10, *movl_mlx(3, 0x55550000)),
        (0x20, 0x00, mov_m_gr_ar(3, 28), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, (0x1f80 << 32) | 0x037f)),
        (0x40, 0x00, mov_m_gr_ar(3, 21), nop_i(), nop_i()),
        # Protected mode and CFLG.fxsr (IA-32 CR4.OSFXSR).
        (0x50, *movl_mlx(3, 1 | ((1 << 9) << 32))),
        (0x60, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x70, *movl_mlx(8, 0x100)),
        (0x80, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "d9 e8 "                    # fld1: last FOP/FIP, TOP 0 -> 7
            "0f ae 05 00 03 00 00 "     # fxsave [0x300]
            "0f b8 00 02 00 00")),      # jmpe 0x200
        (0x200, 0x00, addl(3, 0x300, 0), nop_i(), nop_i()),
        (0x210, 0x00, ld8(8, 3), nop_i(), nop_i()),
        (0x220, 0x00, addl(3, 0x308, 0), nop_i(), nop_i()),
        (0x230, 0x00, ld8(9, 3), nop_i(), nop_i()),
        (0x240, 0x00, addl(3, 0x318, 0), nop_i(), nop_i()),
        (0x250, 0x00, ld8(10, 3), nop_i(), nop_i()),
        (0x260, 0x10, nop_m(), nop_i(), br_cond(0x260, 0x260)),
        raw_bundle(0x300, 0, 0),
        raw_bundle(0x310, 0, 0),
    ], {
        "ip": 0x260,
        "r8": 0x01e800803800037f,
        "r9": 0x100,
        "r10": 0x0000ffbf00001f80,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_pvi_cli_clears_vif_and_preserves_if = require_registers(
    "ia32_pvi_cli_clears_vif_and_preserves_if", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(3, (1 << 0) | (1 << 33))),
        (0x20, 0x00, mov_m_gr_ar(3, 27), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, (1 << 19) | (1 << 9) | 2)),
        (0x40, 0x00, mov_m_gr_ar(3, 24), nop_i(), nop_i()),
        (0x50, *movl_mlx(
            2, IA64_PSR_IC | IA64_PSR_IS | IA64_PSR_CPL3)),
        (0x60, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0x70, 2, 3),
        ia32_bundle(0x100, bytes.fromhex("fa 0f b8 00 02")),
        (0x200, 0x00, mov_m_ar_gr(8, 24), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_cond(0x210, 0x210)),
    ], {
        "ip": 0x210,
        "r8": (1 << 9) | 2,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_code32_integer_width_is_32_bits = require_registers(
    "ia32_code32_integer_width_is_32_bits", [
        *ia32_environment_bundles(
            0x700, 0x10, csd=IA32_TEST_CSD | (1 << 62)),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "bc 00 04 00 00 "  # mov esp,0x400
            "b8 ff ff ff ff "  # mov eax,0xffffffff
            "83 c0 01 "        # add eax,1
            "9c "              # pushfd
            "5b")),            # pop ebx
        ia32_bundle(0x110, bytes.fromhex(
            "b8 ff ff ff 7f "  # mov eax,0x7fffffff
            "83 c0 01 "        # add eax,1
            "9c "              # pushfd
            "59 "              # pop ecx
            "ba 00 00 00 80 "  # mov edx,0x80000000
            )),
        ia32_bundle(0x120, bytes.fromhex(
            "d1 c2 "           # rol edx,1
            "89 d7 "           # mov edi,edx
            "b8 ff ff ff ff "  # mov eax,0xffffffff
            "be 02 00 00 00 "  # mov esi,2
            "f7 e6")),         # mul esi
        ia32_bundle(0x130, bytes.fromhex(
            "0f b8 00 05 00 00")),  # jmpe 0x500
        (0x500, 0x10, nop_m(), nop_i(), br_cond(0x500, 0x500)),
    ], {
        "ip": 0x500,
        "r8": 0xfffffffffffffffe,
        "r9": 0x896,
        "r10": 1,
        "r11": 0x57,
        "r12": 0x400,
        "r14": 2,
        "r15": 1,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_ia32_bound_uses_16_bit_bound_elements = require_registers(
    "ia32_bound_uses_16_bit_bound_elements", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(8, 0x100)),
        (0x20, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b8 05 00 "       # mov ax,5
            "62 06 00 03 "    # bound ax,word pair ptr [0x300]
            "bb 34 12 "       # mov bx,0x1234
            "0f b8 00 02")),  # jmpe 0x200
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
        ia32_bundle(0x300, bytes.fromhex("00 00 0a 00")),
    ], {
        "ip": 0x200,
        "r8": 5,
        "r11": 0x1234,
        "exception": IA64_EXCP_NONE,
    }, entry=0x700, cpu="madison")

test_reserved_indirect_branch_btype_illegal = require_exception(
    "reserved_indirect_branch_btype_illegal",
    [(0x10, 0x10, nop_m(), nop_i(), br_indirect(7, btype=2))],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

test_reserved_ip_relative_branch_btype_illegal = require_exception(
    "reserved_ip_relative_branch_btype_illegal",
    [(0x10, 0x10, nop_m(), nop_i(),
      ip_relative_branch_btype(1, 0x10, 0x20))],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x10,
)

# SDM Vol 3 §4.1: unused purple and cyan cells fault only when PR[qp] is 1,
# brown cells always.  PR1 is clear at reset.
test_reserved_a1_predicated_off_is_nop = require_registers(
    "reserved_a1_predicated_off_is_nop", [
        (0x10, 0x00, nop_m(),
         reserved_a1_x4_5_x2b_1(1, 2, 3, qp=1), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
        "r1": 0,
    }, entry=0x10)

test_reserved_i_selector_predicated_off_is_nop = require_registers(
    "reserved_i_selector_predicated_off_is_nop", [
        (0x10, 0x00, nop_m(),
         op(5) | bitfield(2, 34, 2) | bitfield(1, 0, 6), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_reserved_i_selector_true_illegal = require_exception(
    "reserved_i_selector_true_illegal", [
        (0x10, 0x00, nop_m(), op(5) | bitfield(2, 34, 2), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_reserved_fp_memory_selector_predicated_off_is_nop = require_registers(
    "reserved_fp_memory_selector_predicated_off_is_nop", [
        (0x10, 0x00,
         op(6) | bitfield(0x10, 30, 6) | bitfield(1, 0, 6),
         nop_i(), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_reserved_fp_memory_selector_true_illegal = require_exception(
    "reserved_fp_memory_selector_true_illegal", [
        (0x10, 0x00, op(6) | bitfield(0x10, 30, 6), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# I3 mbtype4 other than 0 and 8-11 is reservedQP (Table 4-74).
test_mux1_reserved_mbtype_predicated_off_is_nop = require_registers(
    "mux1_reserved_mbtype_predicated_off_is_nop", [
        (0x10, 0x00, nop_m(), adds(5, 0x44, 0), nop_i()),
        (0x20, 0x02, nop_m(), mux1(5, 3, 1, qp=1), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "r5": 0x44,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_mux1_reserved_mbtype_true_illegal = require_exception(
    "mux1_reserved_mbtype_true_illegal", [
        (0x10, 0x02, nop_m(), mux1(5, 3, 1), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# za = zb = 1 selects Table 4-20, where every cell but the variable shifts
# is reserved if PR[qp] is 1.
test_popcnt_size_selector_predicated_off_is_nop = require_registers(
    "popcnt_size_selector_predicated_off_is_nop", [
        (0x10, 0x00, nop_m(), adds(4, 0x55, 0), nop_i()),
        (0x20, 0x00, nop_m(),
         popcnt(4, 3, qp=1) | bitfield(1, 36, 1), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "r4": 0x55,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_popcnt_size_selector_true_illegal = require_exception(
    "popcnt_size_selector_true_illegal", [
        (0x10, 0x00, nop_m(),
         popcnt(4, 3) | bitfield(1, 36, 1), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_pmpy2_size_selector_predicated_off_is_nop = require_registers(
    "pmpy2_size_selector_predicated_off_is_nop", [
        (0x10, 0x00, adds(4, 0x55, 0),
         pmpy2(4, 29, 31, qp=1) | bitfield(1, 36, 1), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "r4": 0x55,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_pmpy2_size_selector_true_illegal = require_exception(
    "pmpy2_size_selector_true_illegal", [
        (0x10, 0x00, nop_m(),
         pmpy2(4, 29, 31) | bitfield(1, 36, 1), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_pmpyshr2_size_selector_predicated_off_is_nop = require_registers(
    "pmpyshr2_size_selector_predicated_off_is_nop", [
        (0x10, 0x00, adds(4, 0x55, 0),
         pmpyshr2(4, 29, 31, 16, qp=1) | bitfield(1, 36, 1), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "r4": 0x55,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_pmpyshr2_size_selector_true_illegal = require_exception(
    "pmpyshr2_size_selector_true_illegal", [
        (0x10, 0x00, nop_m(),
         pmpyshr2(4, 29, 31, 16) | bitfield(1, 36, 1), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# Table 4-42: M op 0 x3 = 1 is reserved, not an alias of Table 4-43's sum.
test_reserved_m0_system_alias_predicated_off_is_nop = require_registers(
    "reserved_m0_system_alias_predicated_off_is_nop", [
        (0x10, 0x00,
         bitfield(1, 33, 3) | bitfield(4, 27, 4) | 1,
         nop_i(), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_reserved_m0_system_alias_true_illegal = require_exception(
    "reserved_m0_system_alias_true_illegal", [
        (0x10, 0x00,
         bitfield(1, 33, 3) | bitfield(4, 27, 4),
         nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# M/A major opcode 2 is purple in Table 4-3; it is not xchg/cmpxchg.
test_reserved_m_major2_predicate_semantics = require_registers(
    "reserved_m_major2_predicate_semantics", [
        (0x10, 0x00, reserved_m_major2(qp=1), nop_i(), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_reserved_m_major2_true_illegal = require_exception(
    "reserved_m_major2_true_illegal", [
        (0x10, 0x00, reserved_m_major2(), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# I/A major opcode 1 is purple in Table 4-3; it is not hint.i.
test_reserved_i_major1_predicated_off_is_nop = require_registers(
    "reserved_i_major1_predicated_off_is_nop", [
        (0x10, 0x00, nop_m(), op(1) | 1, nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_reserved_i_major1_true_illegal = require_exception(
    "reserved_i_major1_true_illegal", [
        (0x10, 0x00, nop_m(), op(1), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# Table 4-48: x6 = 0x03 is cyan (reserved if PR[qp] is 1), x6 = 0x22 brown.
test_reserved_b_cyan_true_illegal = require_exception(
    "reserved_b_cyan_true_illegal", [
        (0x10, 0x10, nop_m(), nop_i(), bitfield(3, 27, 6)),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_reserved_b_brown_predicated_off_still_illegal = require_exception(
    "reserved_b_brown_predicated_off_still_illegal", [
        (0x10, 0x10, nop_m(), nop_i(), bitfield(0x22, 27, 6) | 1),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# Table 4-3: B major opcodes 3 and 6 are ignored (white) and execute as nops;
# 8-F are brown.
test_b_ignored_major_ops_are_nops = require_registers(
    "b_ignored_major_ops_are_nops", [
        (0x10, 0x12, nop_m(), op(3), op(6)),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_b_major8_predicated_off_still_illegal = require_exception(
    "b_major8_predicated_off_still_illegal", [
        (0x10, 0x10, nop_m(), nop_i(), op(8) | 1),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

# B op 0 x6 = 0x01 is an ignored (white) cell of SDM Vol 3 Table 4-48 in
# rev 2.1 and 2.3: a nop whatever the qualifying predicate.
test_reserved_b_cyan_predicated_off_is_nop = require_registers(
    "reserved_b_cyan_predicated_off_is_nop", [
        (0x10, 0x10, nop_m(), nop_i(), bitfield(1, 27, 6) | 1),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_b_ignored_x6_01_true_predicate_is_nop = require_registers(
    "b_ignored_x6_01_true_predicate_is_nop", [
        (0x10, 0x10, nop_m(), nop_i(), bitfield(1, 27, 6)),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_br_cloop_decrements_lc = require_registers("br_cloop_decrements_lc", [
    (0x10, 0x00, nop_m(), adds(4, 0, 0), nop_i()),
    (0x20, 0x02, nop_m(), mov_lc_imm(2), nop_i()),
    (0x30, 0x10, nop_m(), adds(4, 1, 4),
     br_cloop(0x30, 0x30)),
    (0x40, 0x02, nop_m(), mov_ar_lc(5), nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r4": 3, "r5": 0}, entry=0x10)

test_br_ctop_rotating_pipeline = require_registers("br_ctop_rotating_pipeline", [
    (0x10, 0x00, alloc_m(9, 35, 35, 4, 0),
     mov_i_imm_ar(66, 25), mov_lc_imm(0)),
    (0x20, 0x00, nop_m(), mov_pr_rot_imm(0x10000), nop_i()),
    (0x30, 0x00, nop_m(), adds(32, 0x5a, 0, qp=16),
     adds(8, 0, 56, qp=40)),
    (0x40, 0x10, nop_m(), nop_i(),
     br_ctop_many(0x40, 0x30)),
    (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
], {"ip": 0x50, "exception": IA64_EXCP_NONE, "r8": 0x5a}, entry=0x10)

test_br_ctop_long_rotating_pipeline = require_registers(
    "br_ctop_long_rotating_pipeline", [
        # alloc must start an instruction group.  Use MLX;; here so this
        # setup instruction cannot silently leave a pending illegal fault.
        (0x10, 0x05, *movl_mlx(5, 130)[1:]),
        (0x20, 0x00, alloc_m(9, 32, 32, 4, 0),
         mov_i_imm_ar(66, 1), mov_lc_gr(5)),
        (0x30, 0x00, nop_m(), mov_pr_rot_imm(0x10000), adds(4, 1, 0)),
        (0x40, 0x00, nop_m(), adds(32, 0, 4, qp=16), adds(4, 1, 4)),
        (0x50, 0x10, nop_m(), adds(8, 0, 34, qp=18),
         br_ctop_many(0x50, 0x40)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {"ip": 0x60, "exception": IA64_EXCP_NONE,
        "r4": 132, "r8": 129}, entry=0x10)
test_br_ctop_strcpy_pipeline_stops_on_first_zero_word = require_registers(
    "br_ctop_strcpy_pipeline_stops_on_first_zero_word", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, *movl_mlx(20, HIGH_TR_BASE + 0x8000)),
        (0x80, *movl_mlx(19, HIGH_TR_BASE + 0xc000)),
        (0x90, *movl_mlx(21, HIGH_TR_BASE + 0xc000 + 1000)),
        (0xa0, *movl_mlx(5, -1)),
        (0xb0, *movl_mlx(17, (1 << 13) | (1 << 17))),
        (0xc0, 0x08, mov_gr_psr_full(17), srlz_d(), nop_i()),
        (0xd0, 0x00, alloc(2, 32, 2, 4, 0), mov_lc_imm(-1), nop_i()),
        # Enter through a taken branch, as optimized library routines do.
        # This also prevents a fall-through TB from executing the first loop
        # iteration while it still contains the pipeline setup.
        (0xe0, 0x11, nop_m(), mov_pr_rot_imm(0x10000),
         br_cond(0xe0, 0xf0)),
        # This is the three-stage software pipeline used by an IA-64
        # word-at-a-time string copy: speculative load, check/zero search,
        # then store.  The stop after slot 1 in the second bundle is
        # intentional and matches the compare-to-branch dependency group.
        (0xf0, 0x00, ld8_s_postinc(32, 20, 8, qp=16),
         chk_s_i(34, 0xf0, 0x200, qp=18), nop_i()),
        (0x100, 0x02, adds(31, 0, 34, qp=18),
         czx1_r(24, 34, qp=18), cmp_eq_imm(0, 7, 8, 24, qp=18)),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0x140, qp=7)),
        (0x120, 0x11, st8_postinc(19, 34, 8, qp=18), nop_i(),
         br_ctop_few(0x120, 0xf0)),
        # Match the byte tail as well as the pipelined word loop.  Merely
        # checking the last bulk store leaves an early exit undetected when
        # the untouched destination bytes happen to be zero.
        (0x140, 0x00, nop_m(), mov_lc_gr(24), nop_i()),
        (0x150, 0x01, nop_m(), extr_u(27, 31, 0, 8),
         shr_u_imm(31, 31, 8)),
        (0x160, 0x11, st1_postinc(19, 27, 1), nop_i(),
         br_cloop(0x160, 0x150)),
        (0x170, 0x00, ld8_postinc(9, 21, 8), nop_i(), nop_i()),
        (0x180, 0x00, ld1(10, 21), adds(8, 0, 19), nop_i()),
        (0x190, 0x10, nop_m(), nop_i(), br_cond(0x190, 0x190)),
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
        *(raw_bundle(0x408000 + i * 8, _strcpy_pipeline_data[i],
                     _strcpy_pipeline_data[i + 1])
          for i in range(0, len(_strcpy_pipeline_data), 2)),
        *(raw_bundle(0x40c000 + i * 16, 0x5a5a5a5a5a5a5a5a,
                     0x5a5a5a5a5a5a5a5a)
          for i in range(64)),
    ], {"exception": IA64_EXCP_NONE, "ip": 0x190,
        "r8": HIGH_TR_BASE + 0xc000 + 1009,
        "r9": 0x6d6e6f7071727374, "r10": 0}, entry=0x10)

test_br_call_ret_strcpy_pipeline_stops_on_first_zero_word = require_registers(
    "br_call_ret_strcpy_pipeline_stops_on_first_zero_word", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, *movl_mlx(17, (1 << 13) | (1 << 17))),
        (0x80, 0x08, mov_gr_psr_full(17), srlz_d(), nop_i()),
        (0x90, 0x00, nop_m(), alloc(2, 3, 1, 0, 0), nop_i()),
        (0xa0, *movl_mlx(33, HIGH_TR_BASE + 0xc000)),
        (0xb0, *movl_mlx(34, HIGH_TR_BASE + 0x8000)),
        (0xc0, 0x10, nop_m(), nop_i(), br_call(0, 0xc0, 0x200)),
        (0xd0, *movl_mlx(21, HIGH_TR_BASE + 0xc000 + 1000)),
        (0xe0, 0x00, ld8_postinc(9, 21, 8), nop_i(), nop_i()),
        (0xf0, 0x00, ld8(10, 21), nop_i(), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(), br_cond(0x100, 0x100)),
        (0x200, 0x00, nop_m(), alloc(2, 32, 2, 4, 0), nop_i()),
        (0x210, 0x00, nop_m(), adds(19, 0, 32), adds(20, 0, 33)),
        (0x220, 0x00, nop_m(), adds(8, 0, 32), nop_i()),
        (0x230, *movl_mlx(5, -1)),
        (0x240, 0x00, nop_m(), mov_lc_gr(5), nop_i()),
        (0x250, 0x00, nop_m(), mov_pr_rot_imm(0x10000), nop_i()),
        (0x260, 0x00, ld8_s_postinc(32, 20, 8, qp=16),
         chk_s_i(34, 0x260, 0x2f0, qp=18), nop_i()),
        (0x270, 0x02, adds(31, 0, 34, qp=18),
         czx1_r(24, 34, qp=18), cmp_eq_imm(0, 7, 8, 24, qp=18)),
        (0x280, 0x10, nop_m(), nop_i(), br_cond(0x280, 0x2c0, qp=7)),
        (0x290, 0x11, st8_postinc(19, 34, 8, qp=18), nop_i(),
         br_ctop_few(0x290, 0x260)),
        (0x2c0, 0x10, nop_m(), nop_i(), br_ret(0)),
        (0x2f0, 0x10, nop_m(), nop_i(), br_cond(0x2f0, 0x2f0)),
        *(raw_bundle(0x408000 + i * 8, _strcpy_pipeline_data[i],
                     _strcpy_pipeline_data[i + 1])
          for i in range(0, len(_strcpy_pipeline_data), 2)),
    ], {"exception": IA64_EXCP_NONE, "ip": 0x100,
        "r8": HIGH_TR_BASE + 0xc000,
        "r9": 0x6d6e6f7071727374, "r10": 0}, entry=0x10)

test_br_wtop_false_predicate_drains_epilog = require_registers(
    "br_wtop_false_predicate_drains_epilog", [
        (0x10, 0x00, nop_m(), mov_i_imm_ar(66, 2), nop_i()),
        (0x20, 0x13, nop_m(), nop_b(), br_wtop(0x20, 0x50, qp=16)),
        (0x30, 0x00, adds(4, 0x11, 0), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x80)),
        (0x50, 0x00, adds(4, 0x5a, 0), nop_i(), nop_i()),
        (0x60, 0x13, nop_m(), nop_b(), br_wtop(0x60, 0x50, qp=16)),
        (0x70, 0x00, nop_m(), mov_i_ar_gr(5, 66), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
    ], {"ip": 0x80, "r4": 0x5a, "r5": 0}, entry=0x10)

test_br_wexit_false_predicate_drains_epilog = require_registers(
    "br_wexit_false_predicate_drains_epilog", [
        (0x10, 0x00, nop_m(), mov_i_imm_ar(66, 2), nop_i()),
        (0x20, 0x13, nop_m(), nop_b(), br_wexit(0x20, 0x70, qp=16)),
        (0x30, 0x00, nop_m(), mov_i_ar_gr(4, 66), nop_i()),
        (0x40, 0x13, nop_m(), nop_b(), br_wexit(0x40, 0x70, qp=16)),
        (0x50, 0x00, adds(6, 0x11, 0), nop_i(), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x80)),
        (0x70, 0x00, nop_m(), mov_i_ar_gr(5, 66), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
    ], {"ip": 0x80, "r4": 1, "r5": 0, "r6": 0}, entry=0x10)

# A taken modulo-scheduled loop branch to address 0 must branch; bundle 0
# sets r8 = 1, the fall-through path r8 = 2.
test_br_ctop_taken_target_zero = require_registers(
    "br_ctop_taken_target_zero", [
        (0x00, 0x10, nop_m(), adds(8, 1, 0), br_cond(0x00, 0x60)),
        (0x10, 0x01, nop_m(), nop_i(), mov_lc_imm(1)),
        (0x20, 0x13, nop_m(), nop_b(), br_ctop_many(0x20, 0x00)),
        (0x30, 0x10, nop_m(), adds(8, 2, 0), br_cond(0x30, 0x60)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {"ip": 0x60, "exception": IA64_EXCP_NONE, "r8": 1}, entry=0x10)

test_br_cexit_taken_target_zero = require_registers(
    "br_cexit_taken_target_zero", [
        (0x00, 0x10, nop_m(), adds(8, 1, 0), br_cond(0x00, 0x60)),
        (0x10, 0x01, nop_m(), mov_lc_imm(0), mov_i_imm_ar(66, 1)),
        (0x20, 0x13, nop_m(), nop_b(),
         ip_relative_branch_btype(6, 0x20, 0x00)),
        (0x30, 0x10, nop_m(), adds(8, 2, 0), br_cond(0x30, 0x60)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {"ip": 0x60, "exception": IA64_EXCP_NONE, "r8": 1}, entry=0x10)

test_br_wtop_taken_target_zero = require_registers(
    "br_wtop_taken_target_zero", [
        (0x00, 0x10, nop_m(), adds(8, 1, 0), br_cond(0x00, 0x60)),
        (0x10, 0x13, nop_m(), nop_b(), br_wtop(0x10, 0x00, qp=0)),
        (0x20, 0x10, nop_m(), adds(8, 2, 0), br_cond(0x20, 0x60)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {"ip": 0x60, "exception": IA64_EXCP_NONE, "r8": 1}, entry=0x10)

test_br_wexit_taken_target_zero = require_registers(
    "br_wexit_taken_target_zero", [
        (0x00, 0x10, nop_m(), adds(8, 1, 0), br_cond(0x00, 0x60)),
        (0x10, 0x01, nop_m(), mov_i_imm_ar(66, 0), nop_i()),
        (0x20, 0x13, nop_m(), nop_b(), br_wexit(0x20, 0x00, qp=1)),
        (0x30, 0x10, nop_m(), adds(8, 2, 0), br_cond(0x30, 0x60)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {"ip": 0x60, "exception": IA64_EXCP_NONE, "r8": 1}, entry=0x10)

test_pmc_pmd_registers_are_independent = require_registers("pmc_pmd_registers_are_independent", [
    (0x10, 0x00, adds(9, 1, 0), adds(20, 0x77, 0),
     nop_i()),
    (0x20, 0x00, mov_grpmc_indexed(9, 20), adds(21, 0x55, 0),
     nop_i()),
    (0x30, 0x00, mov_grpmd_indexed(9, 21), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_pmcgr_indexed(30, 9), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_pmdgr_indexed(31, 9), nop_i(),
     nop_i()),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "exception": IA64_EXCP_NONE,
    "r30": 0x77,
    "r31": 0x55,
}, entry=0x10)

# Unimplemented PMC/PMD reads give 0 and writes are ignored, without a fault
# (SDM Vol. 2 7.2.1, Vol. 3 mov indirect).
test_pmc_pmd_unimplemented_index_does_not_fault = require_registers(
    "pmc_pmd_unimplemented_index_does_not_fault", [
        (0x10, 0x00, adds(8, 0xff, 0), adds(20, 0x5a, 0), nop_i()),
        (0x20, 0x00, mov_grpmc_indexed(8, 20), nop_i(), nop_i()),
        (0x30, 0x00, mov_grpmd_indexed(8, 20), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x00, mov_pmcgr_indexed(30, 8), nop_i(), nop_i()),
        (0x60, 0x00, mov_pmdgr_indexed(31, 8), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r30": 0,
        "r31": 0,
    }, entry=0x10)

# PSR.sp and PMC.pm hide a PMD only at CPL > 0 (SDM Vol. 2 Table 7-5).
test_pmd_cpl0_secure_monitor_remains_visible = require_registers(
    "pmd_cpl0_secure_monitor_remains_visible", [
        (0x10, 0x00, adds(8, 4, 0), adds(20, 0x44, 0), nop_i()),
        (0x20, 0x00, mov_grpmd_indexed(8, 20), nop_i(), nop_i()),
        (0x30, 0x00, ssm(IA64_PSR_SP), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x00, mov_pmdgr_indexed(30, 8), nop_i(), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r30": 0x44,
    }, entry=0x10)

def _pmd_cpl3_read_case(name, psr, expected_pm, expected_plain):
    return require_registers(name, [
        (0x10, 0x00, adds(8, 4, 0), adds(9, 5, 0), nop_i()),
        (0x20, 0x00, adds(20, 1 << 6, 0), adds(21, 0x44, 0), nop_i()),
        (0x30, 0x00, mov_grpmc_indexed(8, 20), adds(22, 0, 0), nop_i()),
        (0x40, 0x00, mov_grpmd_indexed(8, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_grpmc_indexed(9, 22), adds(23, 0x55, 0), nop_i()),
        (0x60, 0x00, mov_grpmd_indexed(9, 23), nop_i(), nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3 | psr)),
        (0x90, 0x00, nop_m(), adds(31, 0xc0, 0), nop_i()),
        *rfi_to_gr(0xa0, 19, 31),
        (0xc0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xd0, 0x00, mov_pmdgr_indexed(30, 8), nop_i(), nop_i()),
        (0xe0, 0x00, mov_pmdgr_indexed(29, 9), nop_i(), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        "r29": expected_plain,
        "r30": expected_pm,
    }, entry=0x10)

test_pmd_cpl3_privileged_monitor_reads_zero = _pmd_cpl3_read_case(
    "pmd_cpl3_privileged_monitor_reads_zero", 0, 0, 0x55)

test_pmd_cpl3_secure_monitor_reads_zero = _pmd_cpl3_read_case(
    "pmd_cpl3_secure_monitor_reads_zero", IA64_PSR_SP, 0, 0)

# 245320-003 §6.2: ignored PMC fields read 0; PMC14 is not populated.
test_pmc_merced_ignored_fields_and_unimplemented_register = require_registers(
    "pmc_merced_ignored_fields_and_unimplemented_register", [
        (0x10, *movl_mlx(20, UINT64_MAX)),
        (0x20, 0x00, nop_m(), adds(8, 0, 0), adds(9, 4, 0)),
        (0x30, 0x00, nop_m(), adds(10, 6, 0), adds(11, 8, 0)),
        (0x40, 0x00, nop_m(), adds(12, 10, 0), adds(13, 11, 0)),
        (0x50, 0x00, nop_m(), adds(14, 12, 0), adds(15, 13, 0)),
        (0x60, 0x00, nop_m(), adds(16, 14, 0), nop_i()),
        (0x70, 0x00, mov_grpmc_indexed(8, 20), nop_i(), nop_i()),
        (0x80, 0x00, mov_pmcgr_indexed(30, 8), nop_i(), nop_i()),
        (0x90, 0x00, mov_grpmc_indexed(9, 20), nop_i(), nop_i()),
        (0xa0, 0x00, mov_pmcgr_indexed(31, 9), nop_i(), nop_i()),
        (0xb0, 0x00, mov_grpmc_indexed(10, 20), nop_i(), nop_i()),
        (0xc0, 0x00, mov_pmcgr_indexed(29, 10), nop_i(), nop_i()),
        (0xd0, 0x00, mov_grpmc_indexed(11, 20), nop_i(), nop_i()),
        (0xe0, 0x00, mov_pmcgr_indexed(28, 11), nop_i(), nop_i()),
        (0xf0, 0x00, mov_grpmc_indexed(12, 20), nop_i(), nop_i()),
        (0x100, 0x00, mov_pmcgr_indexed(27, 12), nop_i(), nop_i()),
        (0x110, 0x00, mov_grpmc_indexed(13, 20), nop_i(), nop_i()),
        (0x120, 0x00, mov_pmcgr_indexed(26, 13), nop_i(), nop_i()),
        (0x130, 0x00, mov_grpmc_indexed(14, 20), nop_i(), nop_i()),
        (0x140, 0x00, mov_pmcgr_indexed(25, 14), nop_i(), nop_i()),
        (0x150, 0x00, mov_grpmc_indexed(15, 20), nop_i(), nop_i()),
        (0x160, 0x00, mov_pmcgr_indexed(24, 15), nop_i(), nop_i()),
        (0x170, 0x00, mov_grpmc_indexed(16, 20), nop_i(), nop_i()),
        (0x180, 0x00, mov_pmcgr_indexed(23, 16), nop_i(), nop_i()),
        (0x190, 0x10, nop_m(), nop_i(), br_cond(0x190, 0x190)),
    ], {
        "ip": 0x190,
        "exception": IA64_EXCP_NONE,
        "r30": 0xf1,
        "r31": 0x037f7f7f,
        "r29": 0x033f7f7f,
        "r28": 0xfffffffe3ffffff8,
        "r27": 0x030f00cf,
        "r26": 0x130f00cf,
        "r25": 0x0000ffcf,
        "r24": 1,
        "r23": 0,
    }, entry=0x10, cpu="merced")

# Bits 60:51 of an EAR address read as bit 50; PMD18 is not populated.
test_pmd_merced_address_fields_and_unimplemented_register = require_registers(
    "pmd_merced_address_fields_and_unimplemented_register", [
        (0x10, *movl_mlx(20, 0x1ff800000000001f)),
        (0x20, 0x00, adds(8, 0, 0), nop_i(), nop_i()),
        (0x30, 0x00, mov_grpmd_indexed(8, 20), nop_i(), nop_i()),
        (0x40, 0x00, mov_pmdgr_indexed(30, 8), nop_i(), nop_i()),
        (0x50, *movl_mlx(20, 0xe004000000000123)),
        (0x60, 0x00, adds(8, 2, 0), nop_i(), nop_i()),
        (0x70, 0x00, mov_grpmd_indexed(8, 20), nop_i(), nop_i()),
        (0x80, 0x00, mov_pmdgr_indexed(31, 8), nop_i(), nop_i()),
        (0x90, *movl_mlx(20, 0x3ff800000000000f)),
        (0xa0, 0x00, adds(8, 17, 0), nop_i(), nop_i()),
        (0xb0, 0x00, mov_grpmd_indexed(8, 20), nop_i(), nop_i()),
        (0xc0, 0x00, mov_pmdgr_indexed(29, 8), nop_i(), nop_i()),
        (0xd0, *movl_mlx(20, UINT64_MAX)),
        (0xe0, 0x00, adds(8, 18, 0), nop_i(), nop_i()),
        (0xf0, 0x00, mov_grpmd_indexed(8, 20), nop_i(), nop_i()),
        (0x100, 0x00, mov_pmdgr_indexed(28, 8), nop_i(), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0x110)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r30": 0x3,
        "r31": 0xfffc000000000123,
        "r29": 0x200000000000000d,
        "r28": 0,
    }, entry=0x10, cpu="merced")


# Generic counters (SDM Vol. 2 7.2.1): PMC[i] selects cycles (12h) or retired
# instructions (08h), and the counter counts at the CPLs of its plm while
# PSR.pp (pm = 1) or PSR.up (pm = 0) is set.  Itanium 2's PMC4 carries the
# PMU enable in bit 23 (251110-003 Table 10-6).  Montecito's PMU is storage
# only in this model.
_PMU_ENABLE = 1 << 23
_PMU_CYCLES = 0x12 << 8
_PMU_RETIRED = 0x08 << 8
_PMU_PM = 1 << 6
_PMU_OI = 1 << 5
_PMU_PLM0 = 1
_PMU_LOOPS = 0x40000


def _pmu_loop(address, count_reg=8):
    """A counted loop with a load in it, from address to address + 0x30."""
    return [
        (address, *movl_mlx(count_reg, _PMU_LOOPS)),
        (address + 0x10, 0x02, nop_m(), mov_lc_gr(count_reg), nop_i()),
        (address + 0x20, 0x01, ld8(15, 12), nop_i(), nop_i()),
        (address + 0x30, 0x10, nop_m(), nop_i(),
         br_cloop(address + 0x30, address + 0x20)),
    ]


def _pmu_start_stop_program(pmc, start, stop):
    """PMC4 = pmc, PMD4 = 0; count over a loop, stop, read PMD4 (r10),
    loop again and read it (r11): r12 = 1 if it moved after the stop, r13 = 1
    if it counted before."""
    return [
        (0x10, *movl_mlx(2, pmc)),
        (0x20, 0x01, adds(9, 4, 0), nop_i(), nop_i()),
        (0x30, 0x01, mov_grpmc_indexed(9, 2), nop_i(), nop_i()),
        (0x40, 0x01, mov_grpmd_indexed(9, 0), nop_i(), nop_i()),
        (0x50, 0x09, start, srlz_d(), nop_i()),
        *_pmu_loop(0x60),
        (0xa0, 0x09, stop, srlz_d(), nop_i()),
        (0xb0, 0x01, mov_pmdgr_indexed(10, 9), nop_i(), nop_i()),
        *_pmu_loop(0xc0),
        (0x100, 0x01, mov_pmdgr_indexed(11, 9), nop_i(), nop_i()),
        (0x110, 0x01, nop_m(), cmp_ltu_unc(6, 7, 10, 11), nop_i()),
        (0x120, 0x01, nop_m(), cmp_ltu_unc(8, 7, 0, 10), nop_i()),
        (0x130, 0x00, nop_m(), adds(12, 1, 0, qp=6), adds(13, 1, 0, qp=8)),
        (0x140, 0x10, nop_m(), nop_i(), br_cond(0x140, 0x140)),
    ]


test_pmu_cycles_count_while_psr_pp = require_registers(
    "pmu_cycles_count_while_psr_pp",
    _pmu_start_stop_program(_PMU_ENABLE | _PMU_CYCLES | _PMU_PM | _PMU_PLM0,
                            ssm(IA64_PSR_PP), rsm(IA64_PSR_PP)),
    {"ip": 0x140, "exception": IA64_EXCP_NONE, "r12": 0, "r13": 1},
    entry=0x10, cpu="madison")

# sum and rum set and clear PSR.up, which runs a user monitor (pm = 0).
test_pmu_user_monitor_follows_sum_rum = require_registers(
    "pmu_user_monitor_follows_sum_rum",
    _pmu_start_stop_program(_PMU_ENABLE | _PMU_CYCLES | _PMU_PLM0,
                            sum_um(IA64_PSR_UP), rum(IA64_PSR_UP)),
    {"ip": 0x140, "exception": IA64_EXCP_NONE, "r12": 0, "r13": 1},
    entry=0x10, cpu="madison")

# PMC bit 24 masks IA-64 code out of the count (the ism bits 25:24,
# 251110-003 Table 10-5), and br.ia and jmpe change PSR.is without a PSR
# write: r13 = 1 if PMD4 counted over the IA-32 loop, r12 = 1 if it moved over
# the IA-64 loop after jmpe.  The IA-32 code owns GR8-GR15 (ECX is GR9).
_PMU_ISM_IA64 = 1 << 24
test_pmu_ism_counts_ia32_code_only = require_registers(
    "pmu_ism_counts_ia32_code_only", [
        *ia32_environment_bundles(0x700, 0x10),
        (0x10, *movl_mlx(2, _PMU_ENABLE | _PMU_CYCLES | _PMU_PM | _PMU_PLM0 |
                         _PMU_ISM_IA64)),
        (0x20, 0x01, adds(3, 4, 0), nop_i(), nop_i()),
        (0x30, 0x01, mov_grpmc_indexed(3, 2), nop_i(), nop_i()),
        (0x40, 0x01, mov_grpmd_indexed(3, 0), nop_i(), nop_i()),
        (0x50, 0x09, ssm(IA64_PSR_PP), srlz_d(), nop_i()),
        (0x60, *movl_mlx(8, 0x100)),
        (0x70, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        ia32_bundle(0x100, bytes.fromhex(
            "b9 00 40 "       # mov cx,0x4000
            "e2 fe "          # loop $
            "0f b8 00 02")),  # jmpe 0x200
        (0x200, 0x01, mov_pmdgr_indexed(10, 3), nop_i(), nop_i()),
        *_pmu_loop(0x210),
        (0x250, 0x01, mov_pmdgr_indexed(11, 3), nop_i(), nop_i()),
        (0x260, 0x01, nop_m(), cmp_ltu_unc(6, 7, 10, 11), nop_i()),
        (0x270, 0x01, nop_m(), cmp_ltu_unc(8, 7, 0, 10), nop_i()),
        (0x280, 0x00, nop_m(), adds(12, 1, 0, qp=6), adds(13, 1, 0, qp=8)),
        (0x290, 0x10, nop_m(), nop_i(), br_cond(0x290, 0x290)),
    ], {"ip": 0x290, "exception": IA64_EXCP_NONE, "r12": 0, "r13": 1},
    entry=0x700, cpu="madison")

# Merced counts retired instructions on PMC4 and PMC5 (249720-009 erratum 29,
# fixed in PAL 8.8.30): PMD5 counts (r13), and the same event on PMC6 leaves
# PMD6 at 0 (r14).
test_pmu_merced_retired_counts_on_pmc4_and_pmc5 = require_registers(
    "pmu_merced_retired_counts_on_pmc4_and_pmc5", [
        (0x10, *movl_mlx(2, _PMU_RETIRED | _PMU_PM | _PMU_PLM0)),
        (0x20, 0x01, adds(9, 5, 0), adds(10, 6, 0), nop_i()),
        (0x30, 0x01, mov_grpmc_indexed(9, 2), nop_i(), nop_i()),
        (0x40, 0x01, mov_grpmc_indexed(10, 2), nop_i(), nop_i()),
        (0x50, 0x01, mov_grpmd_indexed(9, 0), nop_i(), nop_i()),
        (0x60, 0x01, mov_grpmd_indexed(10, 0), nop_i(), nop_i()),
        (0x70, 0x09, ssm(IA64_PSR_PP), srlz_d(), nop_i()),
        *_pmu_loop(0x80),
        (0xc0, 0x09, rsm(IA64_PSR_PP), srlz_d(), nop_i()),
        (0xd0, 0x01, mov_pmdgr_indexed(11, 9), nop_i(), nop_i()),
        (0xe0, 0x01, mov_pmdgr_indexed(14, 10), nop_i(), nop_i()),
        (0xf0, 0x01, nop_m(), cmp_ltu_unc(8, 7, 0, 11), nop_i()),
        (0x100, 0x00, nop_m(), adds(13, 1, 0, qp=8), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0x110)),
    ], {"ip": 0x110, "exception": IA64_EXCP_NONE, "r13": 1, "r14": 0},
    entry=0x10, cpu="merced")

# A carry out of bit 46 sets PMD4 bit 47 and PMC0 bit 4; with PMC4.oi it also
# sets PMC0.fr, which stops the counter, and pends the PMV vector (SDM Vol. 2
# 7.2.2; 251110-003 Table 10-7).  r40 is the vector the handler took, r41
# PMC0, r43 PMD4 bit 47, r45 = 1 if PMD4 moved while frozen.
_PMU_IVA = 0x200000
_PMU_TAKEN = 0x8000
test_pmu_overflow_freezes_and_pends_pmv = require_registers(
    "pmu_overflow_freezes_and_pends_pmv", [
        (0x10, *movl_mlx(3, _PMU_IVA)),
        (0x20, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),  # cr.iva
        (0x30, 0x01, srlz_i(), nop_i(), nop_i()),
        (0x40, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_TPR), nop_i(), nop_i()),
        (0x50, 0x01, adds(3, 0xe0, 0), nop_i(), nop_i()),
        (0x60, 0x01, mov_m_gr_cr(3, IA64_CR_PMV), nop_i(), nop_i()),
        (0x70, 0x01, srlz_d(), nop_i(), nop_i()),
        (0x80, *movl_mlx(2, _PMU_ENABLE | _PMU_CYCLES | _PMU_PM | _PMU_OI |
                         _PMU_PLM0)),
        (0x90, 0x01, adds(9, 4, 0), nop_i(), nop_i()),
        (0xa0, 0x01, mov_grpmc_indexed(9, 2), nop_i(), nop_i()),
        (0xb0, *movl_mlx(2, (1 << 47) - 5000)),
        (0xc0, 0x01, mov_grpmd_indexed(9, 2), nop_i(), nop_i()),
        (0xd0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I | IA64_PSR_BN |
                         IA64_PSR_PP)),
        (0xe0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        (0xf0, *movl_mlx(4, _PMU_TAKEN)),
        (0x100, *movl_mlx(8, 0x1000000)),
        (0x110, 0x02, nop_m(), mov_lc_gr(8), nop_i()),
        (0x120, 0x01, ld8(40, 4), nop_i(), nop_i()),
        (0x130, 0x01, nop_m(), cmp4_eq_imm(6, 7, 0, 40), nop_i()),
        (0x140, 0x10, nop_m(), nop_i(), br_cloop(0x140, 0x120, qp=6)),
        (0x150, 0x01, mov_pmcgr_indexed(41, 0), nop_i(), nop_i()),
        (0x160, 0x01, mov_pmdgr_indexed(42, 9), nop_i(), nop_i()),
        (0x170, 0x01, nop_m(), extr_u(43, 42, 47, 1), nop_i()),
        *_pmu_loop(0x180),
        (0x1c0, 0x01, mov_pmdgr_indexed(44, 9), nop_i(), nop_i()),
        (0x1d0, 0x01, nop_m(), cmp_ltu_unc(6, 7, 42, 44), nop_i()),
        (0x1e0, 0x00, nop_m(), adds(45, 1, 0, qp=6), nop_i()),
        (0x1f0, 0x10, nop_m(), nop_i(), br_cond(0x1f0, 0x1f0)),

        (_PMU_IVA + 0x3000, 0x01, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR),
         nop_i(), nop_i()),
        (_PMU_IVA + 0x3010, *movl_mlx(18, _PMU_TAKEN)),
        (_PMU_IVA + 0x3020, 0x01, st8(18, 16), nop_i(), nop_i()),
        (_PMU_IVA + 0x3030, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI),
         nop_i(), nop_i()),
        (_PMU_IVA + 0x3040, 0x01, srlz_d(), nop_i(), nop_i()),
        (_PMU_IVA + 0x3050, 0x11, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0x1f0,
        "exception": IA64_EXCP_NONE,
        "r40": 0xe0,
        "r41": 0x11,
        "r43": 1,
        "r45": 0,
    }, entry=0x10, cpu="madison")

def _pmd_counter_sign_extension_case(name, cpu, value, expected):
    return require_registers(name, [
        (0x10, *movl_mlx(20, value)),
        (0x20, 0x00, adds(9, 4, 0), nop_i(), nop_i()),
        (0x30, 0x00, mov_grpmd_indexed(9, 20), nop_i(), nop_i()),
        (0x40, 0x00, mov_pmdgr_indexed(30, 9), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "exception": IA64_EXCP_NONE,
        "r30": expected,
    }, entry=0x10, cpu=cpu)

# 245320-003 Figure 6-12 and 251110-003 Table 10-7.
test_pmd_merced_counter_is_32_bit_sign_extended = (
    _pmd_counter_sign_extension_case(
        "pmd_merced_counter_is_32_bit_sign_extended", "merced",
        0x1234567880000001, 0xffffffff80000001))

test_pmd_madison_counter_sign_extends_overflow_bit = (
    _pmd_counter_sign_extension_case(
        "pmd_madison_counter_sign_extends_overflow_bit", "madison",
        0x1234800000000001, 0xffff800000000001))

# 251110-003 Table 10-8: only PMC0{7:4,0} are populated.
test_pmc_madison_ignored_fields = require_registers(
    "pmc_madison_ignored_fields", [
        (0x10, *movl_mlx(20, UINT64_MAX)),
        (0x20, 0x00, adds(8, 0, 0), adds(9, 1, 0), nop_i()),
        (0x30, 0x00, mov_grpmc_indexed(8, 20), nop_i(), nop_i()),
        (0x40, 0x00, mov_grpmc_indexed(9, 20), nop_i(), nop_i()),
        (0x50, 0x00, mov_pmcgr_indexed(30, 8), nop_i(), nop_i()),
        (0x60, 0x00, mov_pmcgr_indexed(31, 9), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r30": 0xf1,
        "r31": 0,
    }, entry=0x10, cpu="madison")

# After reset PAL has set the opcode matchers, PMC[11].pt and PMC[13].ta, and
# hardware reset has set PMV.m (245320-003 §6.2.9).
test_pmu_merced_reset_values = require_registers(
    "pmu_merced_reset_values", [
        (0x10, 0x00, adds(8, 8, 0), adds(9, 11, 0), nop_i()),
        (0x20, 0x00, adds(10, 13, 0), nop_i(), nop_i()),
        (0x30, 0x00, mov_pmcgr_indexed(28, 8), nop_i(), nop_i()),
        (0x40, 0x00, mov_pmcgr_indexed(29, 9), nop_i(), nop_i()),
        (0x50, 0x00, mov_pmcgr_indexed(30, 10), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_cr_gr(31, 73), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r28": 0xf00000003ffffff8,
        "r29": 0x10000000,
        "r30": 1,
        "r31": 1 << 16,
    }, entry=0x10, cpu="merced")

# 251110-003 §10.3.11 and §10.3.1 (PMC4.enable is set at reset), read back
# as the rx2600 does (capture 2026-10-03, CPU-26).
test_pmu_madison_reset_values = require_registers(
    "pmu_madison_reset_values", [
        (0x10, 0x00, adds(8, 4, 0), adds(9, 9, 0), nop_i()),
        (0x20, 0x00, adds(10, 13, 0), adds(11, 14, 0), nop_i()),
        (0x30, 0x00, adds(12, 15, 0), adds(13, 8, 0), nop_i()),
        (0x40, 0x00, mov_pmcgr_indexed(26, 8), nop_i(), nop_i()),
        (0x50, 0x00, mov_pmcgr_indexed(27, 9), nop_i(), nop_i()),
        (0x60, 0x00, mov_pmcgr_indexed(28, 10), nop_i(), nop_i()),
        (0x70, 0x00, mov_pmcgr_indexed(29, 11), nop_i(), nop_i()),
        (0x80, 0x00, mov_pmcgr_indexed(30, 12), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_cr_gr(31, 73), nop_i(), nop_i()),
        (0xa0, 0x00, mov_pmcgr_indexed(25, 13), nop_i(), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r25": 0xffffffff3fffffff,
        "r26": 1 << 23,
        "r27": 0xffffffff3ffffffc,
        "r28": 0x2078fefefefe,
        "r29": 0x0db60db60db60db6,
        "r30": 0xfffffff0,
        "r31": 1 << 16,
    }, entry=0x10, cpu="madison")

# PMC8 and PMC9 keep no bits 31:30, and PMC9 neither ig_ad nor inv.
test_pmu_madison_opcode_match_write_mask = require_registers(
    "pmu_madison_opcode_match_write_mask", [
        (0x10, 0x00, adds(8, 8, 0), adds(9, 9, 0), nop_i()),
        (0x20, 0x00, adds(10, -1, 0), nop_i(), nop_i()),
        (0x30, 0x00, mov_grpmc_indexed(8, 10), nop_i(), nop_i()),
        (0x40, 0x00, mov_grpmc_indexed(9, 10), nop_i(), nop_i()),
        (0x50, 0x00, mov_pmcgr_indexed(28, 8), nop_i(), nop_i()),
        (0x60, 0x00, mov_pmcgr_indexed(29, 9), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r28": 0xffffffff3fffffff,
        "r29": 0xffffffff3ffffffc,
    }, entry=0x10, cpu="madison")

# The region registers PALE_RESET hands over on the rx2600: RID 0, 4 KB pages
# (capture 2026-10-03, CPU-25).
test_rr_madison_reset_values = require_registers(
    "rr_madison_reset_values", [
        (0x10, *movl_mlx(8, 0xe000000000000000)),
        (0x20, 0x00, mov_rr_read(28, 0), nop_i(), nop_i()),
        (0x30, 0x00, mov_rr_read(29, 8), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {
        "ip": 0x40,
        "exception": IA64_EXCP_NONE,
        "r28": 0x30,
        "r29": 0x30,
    }, entry=0x10, cpu="madison")

test_pmc_pmd_indexed_decode = require_registers("pmc_pmd_indexed_decode", [
    (0x10, 0x00, adds(9, 1, 0), adds(10, 0x77, 0),
     nop_i()),
    (0x20, 0x00, adds(11, 2, 0), adds(12, 0x55, 0),
     nop_i()),
    (0x30, 0x00, mov_grpmc_indexed(9, 10, bit36=1), nop_i(),
     nop_i()),
    (0x40, 0x00, mov_grpmd_indexed(11, 12, bit36=1), nop_i(),
     nop_i()),
    (0x50, 0x00, mov_pmcgr_indexed(30, 9, bit36=1), nop_i(),
     nop_i()),
    (0x60, 0x00, mov_pmdgr_indexed(31, 11, bit36=1), nop_i(),
     nop_i()),
    (0x70, 0x10, nop_m(), nop_i(),
     br_cond(0x70, 0x70)),
], {
    "ip": 0x70,
    "exception": IA64_EXCP_NONE,
    "r30": 0x77,
    "r31": 0x55,
}, entry=0x10)

# cmp.ge.or: compare r3 >= 0 (signed), OR into predicates.
# r39 = 5 (positive), so GE 0 is true → p13 OR'd with 1 → p13=1.
# r39 is then set to 0 which equals 0, so GE 0 is still true → p14 OR'd → p14=1.
test_cmp_ge_or_decode = require_registers("cmp_ge_or_decode", [
    (0x10, 0x00, adds(16, 1, 0), cmp_ltu_unc(13, 14, 0, 16),
     nop_i()),
    (0x20, 0x00, adds(29, 5, 0), cmp_ge_or(13, 14, 29),
     nop_i()),
    (0x30, 0x00, adds(29, 0, 0), cmp_ge_or(14, 13, 29),
     nop_i()),
    (0x40, 0x02, nop_m(), adds(4, 1, 0, qp=13),
     adds(5, 1, 0, qp=14)),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r4": 1, "r5": 1}, entry=0x10)

test_cmp_ge_or_issue_raw_decode = require_registers("cmp_ge_or_issue_raw_decode", [
    (0x10, 0x00, adds(16, 1, 0), cmp_ltu_unc(13, 14, 0, 16),
     nop_i()),
    (0x20, 0x00, adds(27, -5, 0), adds(28, -1, 0),
     nop_i()),
    (0x30, 0x00, nop_m(), cmp_ge_or_issue_raw(7, 50, 28, 0x57, qp=13),
     nop_i()),
    (0x40, 0x02, nop_m(), adds(4, 1, 0, qp=7),
     nop_i()),
    (0x50, 0x10, nop_m(), nop_i(),
     br_cond(0x50, 0x50)),
], {"ip": 0x50, "r4": 1}, entry=0x10)

test_cmp_ge_and_decode = require_registers("cmp_ge_and_decode", [
    (0x10, 0x00, cmp4_eq_imm(6, 7, 0, 0), nop_i(),
     nop_i()),
    (0x20, 0x00, adds(3, -1, 0), cmp_ge_and(6, 7, 3, ignored=0x48),
     nop_i()),
    (0x30, 0x02, nop_m(), adds(4, 1, 0, qp=6),
     adds(5, 1, 0, qp=7)),
    (0x40, 0x10, nop_m(), nop_i(),
     br_cond(0x40, 0x40)),
], {"ip": 0x40, "r4": 1, "r5": 0}, entry=0x10)

test_cmp_ge_or_andcm_issue_raw_decode = require_registers(
    "cmp_ge_or_andcm_issue_raw_decode", [
        (0x10, 0x00, adds(3, -1, 0),
         cmp_ge_or_andcm_issue_raw(6, 7, 3, ignored=0x19),
         nop_i()),
        (0x20, 0x02, nop_m(), adds(4, 1, 0, qp=6),
         adds(5, 1, 0, qp=7)),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {"ip": 0x30, "r4": 1, "r5": 0}, entry=0x10)


test_mux1_brcst_decode = require_registers("mux1_brcst_decode", [
    (0x10, 0x00, nop_m(), adds(14, 0x5a, 0), mux1(1, 14, 0)),
    (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
], {
    "ip": 0x20,
    "r1": 0x5a5a5a5a5a5a5a5a,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_scalar_shift_count_64 = require_registers("scalar_shift_count_64", [
    (0x10, *movl_mlx(14, UINT64_MAX)),
    (0x20, 0x00, nop_m(), adds(15, 64, 0), adds(16, 1, 0)),
    (0x30, 0x00, nop_m(), adds(17, -16, 0), shr_u_var(1, 14, 15)),
    (0x40, 0x00, nop_m(), shl_var(2, 16, 15), shr_var(3, 17, 15)),
    (0x50, 0x00, nop_m(), shr_var(4, 16, 15), nop_i()),
    (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
], {
    "ip": 0x60,
    "r1": 0,
    "r2": 0,
    "r3": UINT64_MAX,
    "r4": 0,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_mov_ip_current_bundle = require_registers("mov_ip_current_bundle", [
    (0x10, 0x00, nop_m(), mov_ip(1), mov_ip(2)),
    (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
], {
    "ip": 0x20,
    "r1": 0x10,
    "r2": 0x10,
    "exception": IA64_EXCP_NONE,
}, entry=0x10)

test_brp_loop_imp_decode = require_registers("brp_loop_imp_decode", [
    (0x10, 0x10, nop_m(), adds(1, 1, 0), brp_loop_imp()),
    (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
], {"ip": 0x20, "r1": 1, "exception": IA64_EXCP_NONE}, entry=0x10)

test_brp_sptk_decode = require_registers("brp_sptk_decode", [
    (0x10, 0x10, nop_m(), adds(1, 1, 0), brp_sptk()),
    (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
], {"ip": 0x20, "r1": 1, "exception": IA64_EXCP_NONE}, entry=0x10)

test_predicate_register_roundtrip = require_registers(
    "predicate_register_roundtrip", [
        (0x10, 0x00, nop_m(), adds(1, 0xa, 0), mov_gr_pr(1, 0xe)),
        (0x20, 0x00, nop_m(), mov_pr_gr(4), mov_gr_pr(4, -2)),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "r4": 0xb,
        "pr_mask": 0xb,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

GROUP = 'core'
CASE_NAMES = (
    'mov_from_iip_cpl3_psr_ic_illegal_operation',
    'mov_to_iip_psr_ic_precedes_nat_consumption',
    'alu_reserved_cells_fault',
    'fp_memory_reserved_cells_fault',
    'mlx_reserved_cells_fault',

    'addp4_decode',
    'addp4_imm_a4_decode',
    'addp4_imm_negative_decode',
    'addp4_imm_positive_decode',
    'andcm_imm_negative_mask_round_trip',
    'br_call_indirect_completers_decode',
    'br_call_ret_preserves_ec',
    'br_call_ret_strcpy_pipeline_stops_on_first_zero_word',
    'br_cloop_decrements_lc',
    'br_cloop_requires_slot2',
    'br_ctop_long_rotating_pipeline',
    'br_ctop_many_decode',
    'br_ctop_rotating_pipeline',
    'br_ctop_self_loop_budgeted',
    'br_ctop_strcpy_pipeline_stops_on_first_zero_word',
    'br_ctop_taken_target_zero',
    'br_cexit_taken_target_zero',
    'br_ia_executes_ia32_and_jmpe_returns_to_ia64',
    'br_ia_invalidates_global_alat_entries',
    'br_ia_montecito_native_ia32_disabled_fault',
    'br_ia_nonzero_qp_illegal',
    'br_ia_psr_di_disabled_transition_fault',
    'ia32_indirect_call_return_reaches_target',
    'ia32_indirect_jump_reaches_target',
    'ia32_cpuid_leaf1_reports_madison_feature_word',
    'ia32_cpuid_leaf2_reports_madison_cache_descriptors',
    'ia32_cpuid_high_leaf_repeats_leaf2_on_madison',
    'ia32_cpuid_leaf2_reports_merced_cache_descriptors',
    'ia32_fldenv_restores_x87_environment',
    'ia32_fnstenv_saves_x87_environment_and_masks_exceptions',
    'ia32_fxsave_records_x87_pointers_and_mxcsr_mask',
    'ia32_x87_top_round_trips_through_fsr',
    'ia32_descriptor_ignored_bits_preserved_on_jmpe',
    'ia32_jmpe_gr1_includes_csd_base',
    'ia32_code32_integer_width_is_32_bits',
    'ia32_bound_uses_16_bit_bound_elements',
    'ia32_pvi_cli_clears_vif_and_preserves_if',
    'ia32_self_modifying_store_updates_current_translation_block',
    'br_indirect_ignores_low_bits',
    'br_indirect_predicate_false_falls_through',
    'br_wexit_false_predicate_drains_epilog',
    'br_wtop_false_predicate_drains_epilog',
    'br_wexit_taken_target_zero',
    'br_wtop_taken_target_zero',
    'brl_call_mlx_decode',
    'brl_call_mlx_negative_lslot_decode',
    'brl_call_mlx_no_stop_decode',
    'brl_call_merced_illegal_operation',
    'brl_call_qp_false_merced_still_illegal',
    'brl_cond_merced_illegal_operation',
    'brl_cond_qp_false_merced_still_illegal',
    'brl_cond_mlx_decode',
    'brl_cond_mlx_no_stop_decode',
    'brp_loop_imp_decode',
    'brp_sptk_decode',
    'bsw0_clears_bn_bit',
    'bsw0_in_b_slot_falls_through',
    'bsw1_sets_bn_bit',
    'bsw_switches_r16_r31_bank',
    'mov_psr_read_omits_bn',
    'cdboot_word_add_cloop_decode',
    'clrrrb_b_decode',
    'clrrrb_pr_b_decode',
    'clz_decode',
    'clz_unsupported_true_illegal',
    'cmp4_eq_imm_decode',
    'cmp4_eq_ne_or_decode',
    'cmp4_eq_unc_imm_p0_decode',
    'cmp4_ge_or_andcm_decode',
    'cmp4_lt_unc_decode',
    'cmp4_ltu_imm_negative_decode',
    'cmp4_ltu_unc_imm_pred_false_clears',
    'cmp4_ltu_unc_p0_register_decode',
    'cmp4_ne_or_andcm_decode',
    'cmp_eq_and_decode',
    'cmp_ge_and_decode',
    'cmp_ge_or_andcm_issue_raw_decode',
    'cmp_ge_or_decode',
    'cmp_ge_or_issue_raw_decode',
    'cmp_imm_update_decode',
    'cmp_lt_unc_imm_decode',
    'cmp_ltu_imm_negative_decode',
    'cmp_ltu_unc_p0_decode',
    'cmp_ne_and_parallel_semantics',
    'cmp_ne_or_andcm_decode',
    'cmp_ne_or_andcm_imm_negative_decode',
    'cmp_same_pred_illegal',
    'cmp_unc_pred_false_clears',
    'cmp_unc_same_pred_pred_false_illegal',
    'cmp_unc_self_predicate_reads_old_qp',
    'czx1_l_zero_index',
    'czx1_r_ignores_bit36',
    'czx1_r_no_zero',
    'czx1_r_zero_index',
    'czx2_l_zero_index',
    'czx2_r_ignored_r2_decode',
    'czx2_r_zero_index',
    'dep_decode',
    'dep_source_alias_decode',
    'depz_decode',
    'depz_len64_decode',
    'epc_b_ignored_fields_decode',
    'extr_signed_truncates_overlong_field',
    'extr_u_ignored_bit36_decode',
    'ignored_ars_read_zero',
    'fc_i_sync_i_decode',
    'four_direct_exits_follow_rewritten_targets',
    'exit_to_other_page_follows_rewritten_target',
    'fwb_decode',
    'hint_i_decode',
    'hint_m_decode',
    'hint_pause_in_counted_self_loop',
    'hint_pause_in_counted_self_loop_rr',
    'hint_pause_itc_wait_beside_spinning_vcpu_rr',
    'hint_pause_itc_wait_beside_two_spinning_vcpus_rr',
    'device_access_mid_block_runs_once',
    'keyboard_byte_follows_guest_clock',
    'device_access_ends_its_block_after_restarts',
    'hint_pause_resumes_after_each_slot',
    'hint_pause_resumes_after_each_slot_rr',
    'hint_x_mlx_decode',
    'mf_ignored_bit_decode',
    'mix_decode',
    'mlx_false_predicate_long_nop_decode',
    'mlx_long_nop_x_imm_decode',
    'mov_br_hint_decode',
    'mov_cpuid_indexed_decode',
    'mov_cpuid_madison_model',
    'mov_cr_lid_ignored_high_bits_read_zero',
    'mov_cr_to_r0_ic_set_illegal',
    'mov_cr_iip_ic_set_illegal',
    'mov_to_cr_iip_ic_set_illegal',
    'mov_psr_l_ignores_bits_45_32',
    'mov_psr_l_reserved_bit_0_fault',
    'mov_psr_l_reserved_bit_12_fault',
    'mov_psr_l_reserved_bit_16_fault',
    'mov_psr_l_reserved_bit_28_fault',
    'mov_psr_l_reserved_bit_46_fault',
    'mov_to_cr_ipsr_reserved_field_fault',
    'mov_to_cr_ifs_invalid_frame_fault',
    'mov_to_cr_iha_clears_low_bits',
    'mov_pr_partial_masks_merge_bytes',
    'stacked_write_faults_in_smaller_frame_at_same_ip',
    'mov_from_dahr_reserved_merced',
    'mov_from_dahr_reserved_madison',
    'mov_from_dahr_reserved_montecito',
    'mov_from_dahr_false_qp_is_nop',
    'mov_dbr_ibr_indexed_decode',
    'mov_dbr_index8_reserved_register_field',
    'mov_ibr_index8_read_reserved_register_field',
    'mov_ip_current_bundle',
    'mov_lc_imm_decode',
    'mov_lc_negative_imm_sign_extends',
    'mov_m_cr_gr_decode',
    'mov_m_gr_psrl_decode',
    'mov_m_imm_ar_decode',
    'mov_m_negative_imm_ar_sign_extends',
    'mov_m_psr_gr_decode',
    'mov_msr_indexed_decode',
    'mov_pr_rot_imm_sign_extends',
    'mov_psr_um_reserved_bit_fault',
    'mpy4_decode',
    'mpy4_unsupported_true_illegal',
    'mpyshl4_decode',
    'mpyshl4_unsupported_true_illegal',
    'mux1_brcst_decode',
    'mux1_rev_decode',
    'mux2_imm_decode',
    'packed_shift_add_count4_predicated_off_is_nop',
    'packed_shift_add_count4_true_illegal',
    'padd1_decode',
    'page_frame_record_address_arithmetic',
    'page_table_pointer_dep_cascade',
    'pavg_decode',
    'pcmp1_eq_decode',
    'pcmp1_eq_m_slot_decode',
    'pmc_madison_ignored_fields',
    'pmc_merced_ignored_fields_and_unimplemented_register',
    'pmc_pmd_indexed_decode',
    'pmc_pmd_registers_are_independent',
    'pmc_pmd_unimplemented_index_does_not_fault',
    'pmd_cpl0_secure_monitor_remains_visible',
    'pmd_cpl3_privileged_monitor_reads_zero',
    'pmd_cpl3_secure_monitor_reads_zero',
    'pmd_madison_counter_sign_extends_overflow_bit',
    'pmd_merced_address_fields_and_unimplemented_register',
    'pmu_cycles_count_while_psr_pp',
    'pmu_user_monitor_follows_sum_rum',
    'pmu_ism_counts_ia32_code_only',
    'pmu_merced_retired_counts_on_pmc4_and_pmc5',
    'pmu_overflow_freezes_and_pends_pmv',
    'pmd_merced_counter_is_32_bit_sign_extended',
    'pminmax_pack_decode',
    'pmpy2_decode',
    'pmpyshr2_decode',
    'pmu_madison_reset_values',
    'pmu_madison_opcode_match_write_mask',
    'rr_madison_reset_values',
    'pmu_merced_reset_values',
    'popcnt_decode',
    'predicate_register_roundtrip',
    'predicated_off_privileged_instruction_does_not_fault',
    'private_extension_opcode_illegal',
    'privileged_instruction_rejected_at_cpl3',
    'ssm_reserved_mask_cpl3_privileged_operation',
    'rsm_reserved_mask_cpl3_privileged_operation',
    'psad1_decode',
    'pshl_decode',
    'pshl_fixed_complement_count_decode',
    'pshladd2_decode',
    'pshladd2_shift_overflow_suppresses_add',
    'pshr_decode',
    'pshradd2_decode',
    'psr_high_mask_and_um_decode',
    'psub1_uuu_decode',
    'padd1_r0_destination_illegal',
    'reserved_a1_x4_5_x2b_1_illegal',
    'reserved_application_register_is_illegal',
    'reserved_indirect_branch_btype_illegal',
    'reserved_ip_relative_branch_btype_illegal',
    'reserved_b_cyan_predicated_off_is_nop',
    'reserved_a1_predicated_off_is_nop',
    'reserved_i_selector_predicated_off_is_nop',
    'reserved_i_selector_true_illegal',
    'reserved_fp_memory_selector_predicated_off_is_nop',
    'reserved_fp_memory_selector_true_illegal',
    'mux1_reserved_mbtype_predicated_off_is_nop',
    'mux1_reserved_mbtype_true_illegal',
    'popcnt_size_selector_predicated_off_is_nop',
    'popcnt_size_selector_true_illegal',
    'pmpy2_size_selector_predicated_off_is_nop',
    'pmpy2_size_selector_true_illegal',
    'pmpyshr2_size_selector_predicated_off_is_nop',
    'pmpyshr2_size_selector_true_illegal',
    'reserved_m0_system_alias_predicated_off_is_nop',
    'reserved_m0_system_alias_true_illegal',
    'reserved_m_major2_predicate_semantics',
    'reserved_m_major2_true_illegal',
    'reserved_i_major1_predicated_off_is_nop',
    'reserved_i_major1_true_illegal',
    'reserved_b_cyan_true_illegal',
    'reserved_b_brown_predicated_off_still_illegal',
    'b_ignored_major_ops_are_nops',
    'b_major8_predicated_off_still_illegal',
    'b_ignored_x6_01_true_predicate_is_nop',
    'rfi_to_ia32_empties_backing_store',
    'scalar_shift_count_64',
    'shl_var_ignored_bit_decode',
    'shladdp4_decode',
    'shr_u_imm_decode',
    'shrp_imm_decode',
    'srlz_sync_ignored_bit_decode',
    'ssm_reserved_mask_field_fault',
    'ssm_rsm_decode',
    'sum_um_rum_decode',
    'sxt1_decode',
    'sync_i_ignored_fields_do_not_write_gr',
    'tbit_same_pred_illegal',
    'tbit_unc_pred_false_clears',
    'tf_feature_predicate_updates',
    'tf_same_pred_illegal',
    'tf_unc_same_pred_pred_false_illegal',
    'tf_upper_cpuid_feature_bits',
    'br_call_indirect_prefetch_hint_bit_ignored',
    'br_call_indirect_prefetch_hint_bit_ignored_madison',
    'br_call_indirect_wh4_few_mfb_is_taken',
    'ia32_x87_precision_control_spares_conversions',
    'ia32_fprem1_exact_with_quotient_bits',
    'ia32_fsin_of_infinity_is_invalid',
    'ia32_x87_denormal_operand_flag',
    'ia32_x87_error_summary_follows_masks',
    'ia32_x87_masked_stack_underflow',
    'ia32_x87_masked_stack_overflow',
    'ia32_x87_unmasked_invalid_keeps_operands',
    'ia32_x87_unmasked_range_faults_bias_exponent',
    'ia32_fscale_unmasked_overflow_past_bias',
    'ia32_x87_c1_reports_rounding_up',
    'ia32_x87_environment_pointers',
    'ia32_fxsave_keeps_data_pointer',
    'ia32_aam_base_above_7f',
    'ia32_cvtpi2ps_memory_keeps_x87_state',
    'ia32_sse_nan_order_and_rcpps_denormal',
    'ia32_mmx_write_sets_x87_exponent',
    'ia32_cpuid_leaf1_reports_merced_signature',
    'cpuid_merced',
    'unpack2_l_decode',
    'vmsw0_madison_illegal_operation',
    'vmsw0_montecito_virtualization_fault',
    'vmsw1_madison_illegal_operation',
    'vmsw1_montecito_virtualization_fault',
    'vmsw_cpl3_madison_illegal_operation',
    'vmsw_cpl3_montecito_privileged_operation',
    'ws2003_compare_update_decode',
)

CASE_METADATA = {
}

CASE_ALIASES = {
}

CASES = bind_cases(GROUP, CASE_NAMES, globals(),
                   aliases=CASE_ALIASES,
                   metadata=CASE_METADATA)
