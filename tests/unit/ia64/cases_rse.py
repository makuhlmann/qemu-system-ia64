"""Register-stack and rotating-register microprograms."""

from __future__ import annotations

import re

from .case import (CaseMetadata, CaseObservation, bind_cases)
from .encoding import (
    CHECK_LOAD_DATA,
    DTR_PTE_WB,
    EIGHT_K_ITIR,
    ExpectedFP,
    HIGH_TR_BASE,
    IA64_ALT_DTLB_VECTOR,
    IA64_BREAK_VECTOR,
    IA64_DATA_ACCESS_VECTOR,
    IA64_DATA_KEY_MISS_VECTOR,
    IA64_DATA_NESTED_TLB_VECTOR,
    IA64_EXCP_ILLEGAL,
    IA64_EXCP_NONE,
    IA64_EXCP_RESERVED_REG_FIELD,
    IA64_GENERAL_VECTOR,
    IA64_GENEX_UNIMPL_DATA_ADDR,
    IA64_IMPL_PA_BITS,
    IA64_ISR_IR,
    IA64_ISR_NI,
    IA64_ISR_R,
    IA64_ISR_RS,
    IA64_ISR_W,
    IA64_DEBUG_VECTOR,
    IA64_PSR_DB,
    mov_dbr_indexed_write,
    mov_m_gr_psrl,
    srlz_i,
    IA64_PSR_CPL3,
    IA64_PSR_DT,
    IA64_PSR_IC,
    IA64_PKR_RD,
    IA64_PKR_VALID,
    IA64_PSR_PK,
    IA64_PSR_RT,
    IA64_RSC_BE,
    IA64_RSC_PL3,
    KERNEL_TR_ITIR,
    KEY_TEST_KEY,
    LOW_VECTOR_ITIR,
    LOW_VECTOR_TR_PTE,
    _strcpy_pipeline_data,
    add_one,
    add,
    addl,
    adds,
    alloc,
    alloc_m,
    br_call,
    br_cond,
    br_ctop_few,
    br_ctop_many,
    br_indirect,
    br_ret,
    break_m,
    bundle_words,
    chk_s_i,
    clrrrb_b,
    clrrrb_pr_b,
    cmp4_eq_imm,
    cmp_eq_imm,
    cmp_ltu_unc,
    cover_b,
    cover_b_ignored_fields,
    czx1_r,
    dtr_setup_bundles,
    flushrs_enc,
    itc_d,
    itr_d,
    itr_i,
    ld2,
    ld2_c_clr,
    ld2_sa,
    ld8,
    ld8_a,
    ld8_c_nc,
    ld8_fill_postinc,
    st8_spill_postinc,
    ld8_postinc,
    ld8_s_postinc,
    lfetch_postinc,
    loadrs_enc,
    mov_ar,
    mov_ar_lc,
    mov_b_gr,
    mov_gr_b,
    mov_gr_psr_full,
    mov_gr_pr,
    mov_i_imm_ar,
    mov_lc_gr,
    mov_m_ar_gr,
    mov_m_cr_gr,
    mov_m_gr_ar,
    mov_pkr_indexed,
    mov_m_gr_cr,
    mov_m_imm_ar,
    mov_m_psr_gr,
    mov_pr_gr,
    mov_pr_rot_imm,
    movl_mlx,
    nop_b,
    nop_i,
    nop_m,
    or_reg,
    ptr_d,
    raw_bundle,
    require_exception,
    require_registers,
    rfi_b,
    rfi_to_gr,
    rsm,
    run_program,
    setf_sig,
    srlz_d,
    ssm,
    st2,
    st4,
    st8,
    st8_postinc,
    mov_br_gr,
    mov_i_ar_gr,
    mov_pfs_gr,
    sub_reg,
    chk_a_nc_m,
    shladd,
    tbit_z,
    tnat_z,
    tnat_z_unc,
)
from .runner import read_reset_state

# ── RSE tests ──

test_alloc_m34_ignored_bits_decode = require_registers(
    "alloc_m34_ignored_bits_decode", [
        (0x10, 0x00, alloc_m(5, 80, 72, 9, 1,
                              ignored31=1, ignored36=1),
         nop_i(), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(),
         br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
        "r5": 0,
        "cfm_sof": 80,
        "cfm_sol": 72,
        "cfm_sor": 9,
    }, entry=0x10)

test_alloc_predicated_illegal = require_exception(
    "alloc_predicated_illegal", [
        (0x10, 0x00, alloc_m(5, 8, 8, 0, 0, qp=1), nop_i(),
         nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_rse_alloc_call_ret = require_registers("rse_alloc_call_ret", [
    (0x10, 0x00, nop_m(), alloc(2, 1, 1, 0, 0),
     adds(1, 0x42, 0)),
    (0x20, 0x00, nop_m(), adds(2, 0x99, 0),
     nop_i()),
    (0x30, 0x10, nop_m(), nop_i(),
     br_call(0, 0x30, 0x50)),
    (0x50, 0x00, nop_m(), alloc(3, 1, 1, 0, 0),
     adds(2, 0x77, 0)),
    (0x60, 0x10, nop_m(), nop_i(),
     br_cond(0x60, 0x60)),
], {"ip": 0x60, "r1": 0x42, "r2": 0x77}, entry=0x10)

test_rse_call_sets_callee_input_frame = require_registers(
    "rse_call_sets_callee_input_frame", [
        (0x10, 0x00, nop_m(), alloc(2, 5, 2, 0, 0),
         nop_i()),
        (0x20, 0x00, nop_m(), addl(34, 0x11, 0),
         addl(35, 0x22, 0)),
        (0x30, 0x00, nop_m(), addl(36, 0x33, 0),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_call(0, 0x40, 0x60)),
        (0x60, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "r8": 0x11,
        "cfm_sof": 3,
        "cfm_sol": 0,
        "ar_pfs": 0x105,
    }, entry=0x10)

test_rse_nested_alloc_call_preserves_output_arg = require_registers(
    "rse_nested_alloc_call_preserves_output_arg", [
        (0x10, 0x00, nop_m(), alloc(2, 5, 4, 0, 0),
         nop_i()),
        (0x20, *movl_mlx(36, 0x123456789abcdef0)),
        (0x30, 0x10, nop_m(), nop_i(),
         br_call(0, 0x30, 0x80)),
        (0x80, 0x00, nop_m(), alloc(34, 5, 4, 0, 0),
         nop_i()),
        (0x90, 0x00, nop_m(), adds(36, 0, 32),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xa0, 0xe0)),
        (0xe0, 0x00, nop_m(), alloc(34, 7, 4, 0, 0),
         nop_i()),
        (0xf0, 0x00, nop_m(), adds(36, 0, 32),
         adds(37, 0, 0)),
        (0x100, 0x00, nop_m(), addl(38, 560, 0),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_call(0, 0x110, 0x150)),
        (0x150, 0x00, nop_m(), alloc(31, 3, 3, 0, 0),
         nop_i()),
        (0x160, 0x00, nop_m(), adds(8, 0, 32),
         adds(9, 0, 34)),
        (0x170, 0x10, nop_m(), nop_i(),
         br_cond(0x170, 0x170)),
    ], {
        "ip": 0x170,
        "r8": 0x123456789abcdef0,
        "r9": 560,
    }, entry=0x10)

test_rse_call_uses_high_sol_output_arg = require_registers(
    "rse_call_uses_high_sol_output_arg", [
        (0x10, 0x00, nop_m(), alloc(45, 19, 16, 0, 0),
         nop_i()),
        (0x20, *movl_mlx(48, 0xfedcba9876543210)),
        (0x30, 0x10, nop_m(), nop_i(),
         br_call(0, 0x30, 0x50)),
        (0x50, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "r8": 0xfedcba9876543210,
        "cfm_sof": 3,
        "cfm_sol": 0,
        "ar_pfs": 0x813,
    }, entry=0x10)

test_rse_call_maps_all_high_output_args = require_registers(
    "rse_call_maps_all_high_output_args", [
        (0x10, 0x00, nop_m(), alloc(56, 32, 28, 0, 0), nop_i()),
        (0x20, *movl_mlx(60, 0x200)),
        (0x30, *movl_mlx(61, 1007)),
        (0x40, *movl_mlx(62, 1)),
        (0x50, 0x10, nop_m(), nop_i(), br_call(0, 0x50, 0x80)),
        (0x80, 0x00, nop_m(), or_reg(8, 32, 0), or_reg(9, 33, 0)),
        (0x90, 0x00, nop_m(), or_reg(10, 34, 0), add_one(11, 32, 33)),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0xa0)),
    ], {
        "ip": 0xa0,
        "r8": 0x200,
        "r9": 1007,
        "r10": 1,
        "r11": 0x5f0,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

test_rse_call_moves_output_nat_across_word_boundary = require_registers(
    "rse_call_moves_output_nat_across_word_boundary", [
        (0x10, 0x00, nop_m(), alloc(20, 96, 30, 0, 0), nop_i()),
        (0x20, 0x00, mov_m_imm_ar(36, 1),
         addl(6, 0x400, 0), nop_i()),
        (0x30, 0x08, ld8_fill_postinc(62, 6, 0), nop_i(), nop_i()),
        (0x40, 0x08, ld8_fill_postinc(64, 6, 0), nop_i(), nop_i()),
        (0x50, 0x08, ld8_fill_postinc(94, 6, 0), nop_i(), nop_i()),
        (0x60, 0x08, ld8_fill_postinc(126, 6, 0), nop_i(), nop_i()),
        # r33 starts NaT, but must be cleared by the source r63 bit.
        (0x70, 0x08, ld8_fill_postinc(33, 6, 0), nop_i(), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_call(0, 0x80, 0x100)),

        # The caller's r62..r127 outputs become the callee's r32..r97.
        # The terminal GR NaT map directly covers both sides of every bit-63
        # boundary; no guest-side predicate observer is involved.
        (0x100, 0x00, nop_m(), nop_i(), nop_i()),
        (0x110, 0x00, nop_m(), nop_i(), nop_i()),
        (0x120, 0x00, nop_m(), nop_i(), nop_i()),
        (0x130, 0x00, nop_m(), nop_i(), nop_i()),
        (0x140, 0x00, nop_m(), nop_i(), nop_i()),
        (0x150, 0x00, nop_m(), nop_i(), nop_i()),
        (0x160, 0x00, nop_m(), nop_i(), nop_i()),
        (0x170, 0x00, nop_m(), nop_i(), nop_i()),
        (0x180, 0x10, nop_m(), nop_i(), br_cond(0x180, 0x180)),
        (0x400, 0x00, 0, 0, 0),
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "cfm_sof": 66,
        "cfm_sol": 0,
        "r32_nat": 1,
        "r33_nat": 0,
        "r34_nat": 1,
        "r63_nat": 0,
        "r64_nat": 1,
        "r65_nat": 0,
        "r96_nat": 1,
        "r97_nat": 0,
    }, entry=0x10)

test_rse_callee_alloc_stores_input_arg = require_registers(
    "rse_callee_alloc_stores_input_arg", [
        (0x10, 0x00, nop_m(), alloc(45, 19, 16, 0, 0),
         nop_i()),
        (0x20, *movl_mlx(48, 0x123456789abcdef0)),
        (0x30, *movl_mlx(12, 0x1000)),
        (0x40, 0x10, nop_m(), nop_i(),
         br_call(0, 0x40, 0x80)),
        (0x80, 0x00, alloc_m(45, 24, 16, 0, 0), adds(12, -16, 12),
         nop_i()),
        (0x90, 0x00, nop_m(), adds(14, 16, 12),
         nop_i()),
        (0xa0, 0x00, st8(14, 32), nop_i(),
         nop_i()),
        (0xb0, 0x00, ld8(8, 14), nop_i(),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
    }, entry=0x10)

test_rse_alloc_preserves_ar_pfs = require_registers(
    "rse_alloc_preserves_ar_pfs", [
        (0x10, 0x00, nop_m(), alloc(2, 5, 2, 0, 0),
         nop_i()),
        (0x20, 0x00, nop_m(), addl(34, 0x11, 0),
         nop_i()),
        (0x30, 0x10, nop_m(), nop_i(),
         br_call(0, 0x30, 0x50)),
        (0x50, 0x00, nop_m(), alloc(12, 6, 5, 0, 0),
         adds(8, 0, 32)),
        (0x60, 0x00, nop_m(), adds(9, 0, 12),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "r8": 0x11,
        "r9": 0x105,
        "cfm_sof": 6,
        "cfm_sol": 5,
        "ar_pfs": 0x105,
    }, entry=0x10)

test_rse_bsp_is_current_frame_base = require_registers(
    "rse_bsp_is_current_frame_base", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 3, 2, 0, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
    ], {
        "ip": 0x50,
        "r8": 0x100000,
        "cfm_sof": 3,
        "cfm_sol": 2,
    }, entry=0x10)

test_rse_call_ret_updates_bsp_base = require_registers(
    "rse_call_ret_updates_bsp_base", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_call(0, 0x40, 0x70)),
        (0x50, 0x00, mov_m_ar_gr(9, 17), nop_i(),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
        (0x70, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x60,
        "r8": 0x100018,
        "r9": 0x100000,
        "cfm_sof": 5,
        "cfm_sol": 3,
    }, entry=0x10)

test_rse_call_ret_preserves_caller_local = require_registers(
    "rse_call_ret_preserves_caller_local", [
        (0x10, 0x00, nop_m(), alloc(36, 8, 6, 0, 0), nop_i()),
        (0x20, *movl_mlx(34, 0x123456789abcdef0)),
        (0x30, 0x10, nop_m(), nop_i(),
         br_call(0, 0x30, 0x60)),
        (0x40, 0x00, nop_m(), adds(8, 0, 34), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_cond(0x50, 0x50)),
        (0x60, 0x00, nop_m(), alloc(34, 6, 4, 0, 0), nop_i()),
        (0x70, *movl_mlx(34, 0x0badf00d0badf00d)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x50,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 8,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_large_callee_preserves_high_caller_local = require_registers(
    "rse_large_callee_preserves_high_caller_local", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), alloc(56, 32, 28, 0, 0), nop_i()),
        (0x40, *movl_mlx(37, 1008)),
        (0x50, 0x10, nop_m(), nop_i(), br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 37), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), alloc(40, 96, 88, 0, 0), nop_i()),
        (0x110, *movl_mlx(37, 0x0badf00d0badf00d)),
        (0x120, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x70,
        "r8": 1008,
        "exception": IA64_EXCP_NONE,
        "cfm_sof": 32,
        "cfm_sol": 28,
    }, entry=0x10)

test_rse_parent_spill_keeps_call_snapshot = require_registers(
    "rse_parent_spill_keeps_call_snapshot", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), alloc(36, 60, 50, 0, 0), nop_i()),
        (0x40, *movl_mlx(34, 0x123456789abcdef0)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 34), nop_i()),
        (0x70, 0x00, nop_m(), adds(9, 0, 36), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        (0x100, 0x00, nop_m(), alloc(37, 60, 50, 0, 0),
         nop_i()),
        (0x110, *movl_mlx(34, 0x0badf00d0badf00d)),
        (0x120, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r9": 0,
        "cfm_sof": 60,
        "cfm_sol": 50,
    }, entry=0x10)

test_rse_call_preserves_same_bundle_local_write = require_registers(
    "rse_call_preserves_same_bundle_local_write", [
        (0x10, 0x00, nop_m(), alloc(53, 29, 23, 0, 0), nop_i()),
        (0x20, *movl_mlx(12, 0x1000)),
        (0x30, 0x00, nop_m(), adds(47, 66, 12), nop_i()),
        (0x40, 0x10, nop_m(), adds(47, 32, 12),
         br_call(0, 0x40, 0x100)),
        (0x50, 0x00, nop_m(), adds(8, 0, 47), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
        (0x100, 0x00, nop_m(), alloc(32, 8, 6, 0, 0), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x60,
        "r8": 0x1020,
        "r47": 0x1020,
        "cfm_sof": 29,
        "cfm_sol": 23,
    }, entry=0x10)

test_rse_cover_skips_trailing_rnat_slot = require_registers(
    "rse_cover_skips_trailing_rnat_slot", [
        (0x10, *movl_mlx(3, 0x100108)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(1, 30, 0, 0, 0),
         nop_i()),
        (0x40, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x50, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "r8": 0x100200,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x10)

test_rse_bspstore_preserves_dirty_partition_across_rnat = require_registers(
    "rse_bspstore_preserves_dirty_partition_across_rnat", [
        (0x10, *movl_mlx(3, 0x100108)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(1, 30, 0, 0, 0),
         nop_i()),
        (0x40, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x50, *movl_mlx(3, 0x200108)),
        (0x60, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
    ], {
        "ip": 0x80,
        "r8": 0x200200,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x10)

test_rse_loadrs_bspstore_return_uses_covered_frame = require_registers(
    "rse_loadrs_bspstore_return_uses_covered_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(1, 8, 0, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(36, 0x123456789abcdef0)),
        (0x50, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x60, *movl_mlx(3, 64 << 16)),
        (0x70, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0x80, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(3, 0x200000)),
        (0xa0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xb0, 0x00, nop_m(), alloc(39, 8, 0, 0, 0),
         nop_i()),
        (0xc0, *movl_mlx(3, 0x308)),
        (0xd0, 0x00, mov_m_gr_ar(3, 64), nop_i(),
         nop_i()),
        (0xe0, *movl_mlx(3, 0x110)),
        (0xf0, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 3)),
        (0x100, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x110, 0x00, nop_m(), adds(8, 0, 34),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
    ], {
        "ip": 0x120,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 8,
        "cfm_sol": 6,
    }, entry=0x10)


# NT kernel entry/exit backing-store switch (WSRV03 trap.s KiSaveTrapFrame /
# RETURN_FROM_INTERRUPTION "loadrs approach", ctxswap.s SWAP_CONTEXT): rebase
# AR.BSPSTORE onto a phase-aligned second backing store with the dirty
# partition in the file, preserve AR.RNAT across the rebase, spill across a
# NaT-collection boundary, loadrs the frames back, rebase to the original
# store and return.  A NaT bit and a value in the caller frame must survive
# the round trip (SDM Vol.2 6.5.3/6.5.4, 245318-002 sec 6).
test_rse_nt_bstore_switch_nat_roundtrip = require_registers(
    "rse_nt_bstore_switch_nat_roundtrip", [
        (0x10, *movl_mlx(3, 0x1001d0)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(32, 8, 8, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(9, 1 << 32)),
        (0x50, 0x00, mov_m_gr_ar(9, 36), addl(3, 0x300, 0),
         nop_i()),
        (0x60, 0x08, ld8_fill_postinc(35, 3, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(34, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x400)),
        # back from the "kernel": prove the frame survived
        (0x90, 0x00, mov_m_imm_ar(36, 0), addl(3, 0x500, 0),
         nop_i()),
        (0xa0, 0x08, st8_spill_postinc(3, 35, 0), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_ar_gr(10, 36), adds(8, 0, 34),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),

        # "kernel": save RNAT/BSPSTORE, rebase to the kernel store (same
        # BSPSTORE{8:3} phase), spill, loadrs back, rebase, return.
        (0x400, 0x00, nop_m(), alloc(33, 2, 0, 0, 0),
         nop_i()),
        (0x410, 0x00, mov_m_ar_gr(20, 19), nop_i(),
         nop_i()),
        (0x420, 0x00, mov_m_ar_gr(21, 18), nop_i(),
         nop_i()),
        (0x430, *movl_mlx(22, 0x2001d0)),
        (0x440, 0x00, mov_m_gr_ar(22, 18), nop_i(),
         nop_i()),
        (0x450, 0x00, mov_m_gr_ar(20, 19), nop_i(),
         nop_i()),
        (0x460, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x470, 0x00, mov_m_ar_gr(23, 19), nop_i(),
         nop_i()),
        (0x480, *movl_mlx(24, 0x48 << 16)),
        (0x490, 0x00, mov_m_gr_ar(24, 16), nop_i(),
         nop_i()),
        # NT: "alloc rTH1 = 0,0,0,0 ;; loadrs" -- loadrs needs sof == 0
        (0x4a0, 0x00, nop_m(), alloc(2, 0, 0, 0, 0),
         nop_i()),
        (0x4b0, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x4c0, 0x00, mov_m_gr_ar(21, 18), nop_i(),
         nop_i()),
        (0x4d0, 0x00, mov_m_gr_ar(20, 19), nop_i(),
         nop_i()),
        (0x4e0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r10": 1 << 32,
        "r35_nat": 1,
        "r34_nat": 0,
        "cfm_sof": 8,
        "cfm_sol": 8,
    }, entry=0x10)


# gcc 2.96's IA-64 unwinder (ia64_throw_helper, libgcc2.c): flushrs, then a
# plain st8 into the flushed backing store rewriting the caller's saved
# slot, then br.ret -- WITHOUT the architected BSPSTORE rewrite of SDM
# Vol.2 6.10 (the source carries a literal "TODO, do we need to do anything
# to make the values we wrote 'stick'?").  The returned-to frame must see
# the edited memory, not a stale clean-partition copy: the clean partition
# is only a cache and restoring preserved registers from it made __throw
# "return" to its call site instead of the landing pad, breaking every g++
# 2.95/2.96 cleanup unwind on Debian 3.0 (update-menus SIGSEGV).
test_rse_return_sees_backing_store_edit_under_clean = require_registers(
    "rse_return_sees_backing_store_edit_under_clean", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(32, 3, 3, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(34, 0x1111111122222222)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x200)),
        (0x60, 0x00, nop_m(), adds(8, 0, 34),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),

        # "throw helper" body: leaf, sof == 0; flush the caller's frame,
        # rewrite its saved r34 slot (AR.BSP - 8) in memory, return.
        (0x200, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x210, 0x00, mov_m_ar_gr(20, 17), nop_i(),
         nop_i()),
        (0x220, 0x00, nop_m(), adds(20, -8, 20),
         nop_i()),
        (0x230, *movl_mlx(21, 0x3333333344444444)),
        (0x240, 0x00, st8(20, 21), nop_i(),
         nop_i()),
        (0x250, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r8": 0x3333333344444444,
        "cfm_sof": 3,
        "cfm_sol": 3,
    }, entry=0x10)


# Linux copy_thread + ia64_switch_to for a new clone2 child: the parent's
# register backing store is memcpy'd to a different base, and the child
# resumes with AR.BSPSTORE pointing into the *copy* and AR.RNAT carried
# over from the original (valid because both bases share the same
# 0x200-phase, so every NaT collection bit keeps its index).  The child's
# frames then materialize purely through mandatory loads from the copied
# memory: register values, the NaT bits below the RNAT floor (from the
# copied collection word), and the bits above it (from the restored
# AR.RNAT) must all survive, as must the copied b0/ar.pfs save slots the
# return path itself depends on.  The bases sit at phase 0x1c0 so the
# first frame straddles a collection word, exercising both NaT sources.
test_rse_bspstore_rebase_onto_copied_backing_store = require_registers(
    "rse_bspstore_rebase_onto_copied_backing_store", [
        (0x10, *movl_mlx(3, 0x1001c0)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(32, 9, 9, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(9, 1 << 32)),
        (0x50, 0x00, mov_m_gr_ar(9, 36), addl(3, 0x300, 0),
         nop_i()),
        (0x60, 0x08, ld8_fill_postinc(36, 3, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(33, 0xa0a0a0a0a0a00033)),
        (0x80, *movl_mlx(34, 0xa0a0a0a0a0a00034)),
        (0x90, *movl_mlx(35, 0xa0a0a0a0a0a00035)),
        (0xa0, *movl_mlx(37, 0xa0a0a0a0a0a00037)),
        (0xb0, *movl_mlx(38, 0xa0a0a0a0a0a00038)),
        (0xc0, *movl_mlx(39, 0xa0a0a0a0a0a00039)),
        (0xd0, *movl_mlx(40, 0xa0a0a0a0a0a00040)),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xe0, 0x400)),
        (0xf0, 0x00, mov_m_ar_gr(10, 17), nop_i(),
         nop_i()),
        (0x100, 0x10, nop_m(), nop_i(),
         br_cond(0x100, 0x100)),

        # middle frame: its own locals plus the b0/ar.pfs save slots that
        # must round-trip through the copied backing store.
        (0x400, 0x00, alloc(34, 8, 8, 0, 0), mov_gr_b(35, 0),
         nop_i()),
        (0x410, *movl_mlx(36, 0xb0b0b0b0b0b00036)),
        (0x420, *movl_mlx(37, 0xb0b0b0b0b0b00037)),
        (0x430, 0x10, nop_m(), nop_i(),
         br_call(0, 0x430, 0x500)),
        (0x440, 0x00, mov_m_gr_ar(34, 64), mov_b_gr(0, 35),
         nop_i()),
        (0x450, 0x10, nop_m(), nop_i(),
         br_ret(0)),

        # the "copy_thread + switch_to" stand-in: flush everything to the
        # old base, save AR.RNAT, copy the flushed image (collection word
        # included) to the new base, rebase BSPSTORE and RNAT, return.
        (0x500, 0x00, alloc(34, 4, 4, 0, 0), nop_i(),
         nop_i()),
        (0x510, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x520, 0x00, mov_m_ar_gr(20, 19), nop_i(),
         nop_i()),
        (0x530, 0x00, mov_m_ar_gr(21, 18), nop_i(),
         nop_i()),
        (0x540, *movl_mlx(22, 0x80000)),
        (0x550, 0x00, nop_m(), add(23, 21, 22),
         nop_i()),
        (0x560, *movl_mlx(24, 0x1001c0)),
        (0x570, *movl_mlx(25, 0x1801c0)),
    ] + [
        (0x580 + 0x10 * i, 0x0a, ld8_postinc(26, 24, 8),
         st8_postinc(25, 26, 8), nop_i())
        for i in range(32)
    ] + [
        (0x780, 0x00, mov_ar(23, 18), nop_i(),
         nop_i()),
        (0x790, 0x00, mov_m_gr_ar(20, 19), nop_i(),
         nop_i()),
        (0x7a0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x100,
        "exception": IA64_EXCP_NONE,
        "r10": 0x1801c0,
        "r33": 0xa0a0a0a0a0a00033,
        "r34": 0xa0a0a0a0a0a00034,
        "r35": 0xa0a0a0a0a0a00035,
        "r37": 0xa0a0a0a0a0a00037,
        "r38": 0xa0a0a0a0a0a00038,
        "r39": 0xa0a0a0a0a0a00039,
        "r40": 0xa0a0a0a0a0a00040,
        "r33_nat": 0,
        "r34_nat": 0,
        "r35_nat": 0,
        "r36_nat": 1,
        "r37_nat": 0,
        "r38_nat": 0,
        "r39_nat": 0,
        "r40_nat": 0,
        "cfm_sof": 9,
        "cfm_sol": 9,
    }, entry=0x10)


# Deep call recursion that wraps the 96-register physical stacked file,
# followed by the kernel-exit sequence Linux uses in ia64_leave_kernel
# (alloc 0 to drop the frame, loadrs to refill the covered frame,
# mov ar.bspstore to rebase onto another backing store, rfi restoring
# CR.IFS).  Modelled on entry.S dont_preserve_current_frame, whose
# rse_clear_invalid loop allocs 12-register frames nine levels deep: the
# deepest alloc runs the physical file out of invalid registers and
# issues mandatory stores, spilling the oldest dirty registers of the
# covered frame while the newest stay unspilled in the file.  After the
# recursion unwinds, the covered frame must come back intact from a mix
# of reloaded and never-spilled registers -- values *and* NaT bits, since
# a stray NaT would fault the first consumer.
#
# NOTE: this passes on the code as of 2026-08-02 and is coverage for the
# wrap/reload path, NOT a reproducer for the clone2 hang, which was a
# hint.b decode bug (a34c669).
def _clone_chain_level(base, next_base):
    bundles = [
        (base + 0x00, 0x00, alloc(34, 12, 10, 0, 0), mov_gr_b(35, 0),
         nop_i()),
        (base + 0x10, 0x00, nop_m(), adds(36, 0, 0),
         adds(37, 0, 0)),
        (base + 0x20, 0x00, nop_m(), adds(38, 0, 0),
         adds(39, 0, 0)),
        (base + 0x30, 0x00, nop_m(), adds(40, 0, 0),
         adds(41, 0, 0)),
    ]
    if next_base is not None:
        bundles.append((base + 0x40, 0x10, nop_m(), nop_i(),
                        br_call(0, base + 0x40, next_base)))
    else:
        bundles.append((base + 0x40, 0x00, nop_m(), nop_i(),
                        nop_i()))
    bundles += [
        (base + 0x50, 0x00, mov_m_gr_ar(34, 64), mov_b_gr(0, 35),
         nop_i()),
        (base + 0x60, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ]
    return bundles


test_rse_clone_return_reload_preserves_wrapped_frame = require_registers(
    "rse_clone_return_reload_preserves_wrapped_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(32, 10, 7, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(33, 0x1111111111110033)),
        (0x50, *movl_mlx(34, 0x2222222222220034)),
        (0x60, *movl_mlx(35, 0x3333333333330035)),
        (0x70, *movl_mlx(36, 0x4444444444440036)),
        (0x80, *movl_mlx(37, 0x5555555555550037)),
        (0x90, *movl_mlx(38, 0x6666666666660038)),
        (0xa0, *movl_mlx(39, 0x7777777777770039)),
        (0xb0, *movl_mlx(40, 0x8888888888880040)),
        (0xc0, *movl_mlx(41, 0x9999999999990041)),
        # schedule_tail stand-in: an ordinary call that clobbers the
        # output registers (legal; the child code regenerates them).
        (0xd0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xd0, 0x400)),
        (0xe0, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0xf0, *movl_mlx(20, (1 << 63) | 0x38a)),
        (0x100, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (0x110, *movl_mlx(20, 0x330)),
        (0x120, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x130, 0x00, mov_m_gr_cr(0, 16), nop_i(),
         nop_i()),
        (0x140, 0x10, nop_m(), nop_i(),
         br_call(0, 0x140, 0x500)),
        (0x150, 0x00, alloc(2, 0, 0, 0, 0), nop_i(),
         nop_i()),
        (0x160, *movl_mlx(20, 0x50 << 16)),
        (0x170, 0x00, mov_m_gr_ar(20, 16), nop_i(),
         nop_i()),
        (0x180, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x190, *movl_mlx(20, 0x200f00)),
        (0x1a0, 0x00, mov_ar(20, 18), nop_i(),
         nop_i()),
        (0x1b0, 0x00, mov_m_imm_ar(19, 0), nop_i(),
         nop_i()),
        (0x1c0, 0x10, nop_m(), nop_i(),
         rfi_b()),

        # rfi landing pad: the restored frame spins here for assertion.
        (0x330, 0x00, mov_m_ar_gr(10, 17), nop_i(),
         nop_i()),
        (0x340, 0x10, nop_m(), nop_i(),
         br_cond(0x340, 0x340)),

        # schedule_tail stand-in body.
        (0x400, 0x00, alloc(34, 3, 3, 0, 0), nop_i(),
         nop_i()),
        (0x410, 0x00, nop_m(), adds(32, 0, 0),
         adds(33, 0, 0)),
        (0x420, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ] + [b for k in range(9)
         for b in _clone_chain_level(0x500 + 0x80 * k,
                                     0x500 + 0x80 * (k + 1)
                                     if k < 8 else None)], {
        "ip": 0x340,
        "exception": IA64_EXCP_NONE,
        "r10": 0x200f00,
        # r39-r41 are outputs: the schedule_tail stand-in clobbers them
        # (legal).  The locals and every NaT bit must survive; a stray
        # NaT here is what kills the clone2 child (its ld8 through the
        # saved fn pointer would take a NaT-consumption fault).
        "r33": 0x1111111111110033,
        "r34": 0x2222222222220034,
        "r35": 0x3333333333330035,
        "r36": 0x4444444444440036,
        "r37": 0x5555555555550037,
        "r38": 0x6666666666660038,
        "r33_nat": 0,
        "r34_nat": 0,
        "r35_nat": 0,
        "r36_nat": 0,
        "r37_nat": 0,
        "r38_nat": 0,
        "r39_nat": 0,
        "r40_nat": 0,
        "r41_nat": 0,
        "cfm_sof": 10,
        "cfm_sol": 7,
    }, entry=0x10)


# KiFlushRse (WSRV03 miscs.s ~867): flushrs; loadrs (RSC.loadrs = 0);
# br.ret -- with NO AR.RNAT save/restore.  The mandatory reloads after the
# invalidation take the top partial collection group's NaT bits from
# AR.RNAT, so the accumulation flushrs left there must survive loadrs
# (SDM Vol.2 6.5.4 leaves RNAT undefined; real Itanium preserves it and
# Windows depends on that).
test_rse_flushrs_loadrs_invalidate_preserves_rnat = require_registers(
    "rse_flushrs_loadrs_invalidate_preserves_rnat", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(32, 3, 3, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(9, 1 << 32)),
        (0x50, 0x00, mov_m_gr_ar(9, 36), addl(3, 0x300, 0),
         nop_i()),
        (0x60, 0x08, ld8_fill_postinc(33, 3, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(34, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x200)),
        (0x90, 0x00, mov_m_imm_ar(36, 0), addl(3, 0x500, 0),
         nop_i()),
        (0xa0, 0x08, st8_spill_postinc(3, 33, 0), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_ar_gr(10, 36), adds(8, 0, 34),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),

        # KiFlushRse body: leaf, sof == 0 (caller has no outs)
        (0x200, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x210, 0x00, mov_m_imm_ar(16, 0), nop_i(),
         nop_i()),
        (0x220, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x230, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r10": 1 << 32,
        "r33_nat": 1,
        "r34_nat": 0,
        "cfm_sof": 3,
        "cfm_sol": 3,
    }, entry=0x10)


# A spill episode that begins in the middle of a NaT collection group must
# not destroy the committed collection bits of the group's lower slots when
# it crosses the boundary.  Mirrors the Windows idle/dispatch sequence: a
# deep flush commits a NaT bit and crosses the boundary; br.ret consumption
# moves BSPSTORE back inside the group; a partial re-spill crosses the
# boundary again (rewriting the collection word); a KiFlushRse-style
# invalidation forces the reloads, which take the lower slot's NaT bit from
# the collection word read back from memory (SDM Vol.2 6.5.2/6.5.4).
test_rse_boundary_rewrite_preserves_committed_bits = require_registers(
    "rse_boundary_rewrite_preserves_committed_bits", [
        (0x10, *movl_mlx(3, 0x100188)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(32, 8, 8, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(9, 1 << 0)),
        (0x50, 0x00, mov_m_gr_ar(9, 36), addl(3, 0x800, 0),
         nop_i()),
        (0x60, 0x08, ld8_fill_postinc(33, 3, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(34, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x200)),
        (0x90, 0x00, mov_m_imm_ar(36, 0), addl(3, 0x900, 0),
         nop_i()),
        (0xa0, 0x08, st8_spill_postinc(3, 33, 0), nop_i(),
         nop_i()),
        (0xb0, 0x00, mov_m_ar_gr(10, 36), adds(8, 0, 34),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),

        # S: 4-register frame, calls T (deep flush) then U (re-spill +
        # invalidate), then returns.
        (0x200, 0x00, nop_m(), alloc(35, 4, 4, 0, 0),
         nop_i()),
        (0x210, 0x00, nop_m(), mov_gr_b(34, 0),
         nop_i()),
        (0x220, 0x10, nop_m(), nop_i(),
         br_call(0, 0x220, 0x280)),
        (0x230, 0x10, nop_m(), nop_i(),
         br_call(0, 0x230, 0x380)),
        (0x240, 0x00, mov_m_gr_ar(35, 64), nop_i(),
         nop_i()),
        (0x250, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 34)),
        (0x260, 0x10, nop_m(), nop_i(),
         br_ret(0)),

        # T: another 4-register frame; T2 flushes everything past the
        # collection boundary, committing the NaT bit; T's return then
        # moves BSPSTORE back inside the group.
        (0x280, 0x00, nop_m(), alloc(35, 4, 4, 0, 0),
         nop_i()),
        (0x290, 0x00, nop_m(), mov_gr_b(34, 0),
         nop_i()),
        (0x2a0, 0x10, nop_m(), nop_i(),
         br_call(0, 0x2a0, 0x300)),
        (0x2b0, 0x00, mov_m_gr_ar(35, 64), nop_i(),
         nop_i()),
        (0x2c0, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 34)),
        (0x2d0, 0x10, nop_m(), nop_i(),
         br_ret(0)),

        # T2: leaf, deep flush (crosses the boundary, commits the bit).
        (0x300, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x310, 0x10, nop_m(), nop_i(),
         br_ret(0)),

        # U: leaf KiFlushRse shape -- the flush re-spills S's frame from
        # inside the group (rewriting the collection word), loadrs then
        # invalidates the file so the returns must reload from memory.
        (0x380, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x390, 0x00, mov_m_imm_ar(16, 0), nop_i(),
         nop_i()),
        (0x3a0, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x3b0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r10": 1 << 32,
        "r33_nat": 1,
        "r34_nat": 0,
        "cfm_sof": 8,
        "cfm_sol": 8,
    }, entry=0x10)

test_rse_loadrs_zero_current_frame_invalidates_parents = require_registers(
    "rse_loadrs_zero_current_frame_invalidates_parents", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(40, 9, 5, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(35, 0x123456789abcdef0)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, 0x200)),
        (0x70, 0x00, nop_m(), adds(8, 0, 35),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),

        (0x100, 0x00, nop_m(), alloc(35, 4, 0, 0, 0),
         nop_i()),
        (0x110, 0x00, mov_m_ar_gr(20, 17), mov_gr_b(21, 0),
         nop_i()),
        (0x120, 0x00, nop_m(), adds(21, 16, 21),
         nop_i()),
        (0x130, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x140, *movl_mlx(22, 0x200000)),
        (0x150, 0x00, st8(22, 35), nop_i(),
         nop_i()),
        (0x160, *movl_mlx(22, 0x200008)),
        (0x170, 0x00, st8(22, 20), nop_i(),
         nop_i()),
        (0x180, *movl_mlx(22, 0x200010)),
        (0x190, 0x00, st8(22, 21), nop_i(),
         nop_i()),
        (0x1a0, 0x10, nop_m(), nop_i(),
         br_ret(0)),

        (0x200, 0x00, nop_m(), alloc(38, 7, 5, 0, 0),
         nop_i()),
        (0x210, *movl_mlx(35, 0x206)),
        (0x220, 0x10, nop_m(), nop_i(),
         br_call(0, 0x220, 0x300)),
        (0x230, 0x10, nop_m(), nop_i(),
         br_ret(0)),

        (0x300, 0x00, nop_m(), alloc(33, 2, 0, 0, 0),
         nop_i()),
        (0x310, *movl_mlx(3, 0x200000)),
        (0x320, 0x00, ld8(14, 3), nop_i(),
         nop_i()),
        (0x330, *movl_mlx(3, 0x200008)),
        (0x340, 0x00, ld8(15, 3), nop_i(),
         nop_i()),
        (0x350, *movl_mlx(3, 0x200010)),
        (0x360, 0x00, ld8(16, 3), nop_i(),
         nop_i()),
        (0x370, 0x00, mov_m_gr_ar(0, 16), nop_i(),
         nop_i()),
        (0x380, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x390, 0x00, mov_m_gr_ar(14, 64), nop_i(),
         nop_i()),
        (0x3a0, 0x00, mov_ar(15, 18), nop_i(),
         nop_i()),
        (0x3b0, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 16)),
        (0x3c0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x80,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 9,
        "cfm_sol": 5,
    }, entry=0x10)

test_rse_call_ret_preserves_region7_bsp = require_registers(
    "rse_call_ret_preserves_region7_bsp", [
        (0x10, *movl_mlx(3, 0xe000000000100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, *movl_mlx(19, 1 << 17)),
        (0x40, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x50, 0x00, alloc(1, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, 0x90)),
        (0x70, 0x00, mov_m_ar_gr(9, 17), nop_i(),
         nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        (0x90, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x80,
        "r8": 0xe000000000100018,
        "r9": 0xe000000000100000,
        "cfm_sof": 5,
        "cfm_sol": 3,
    }, entry=0x10)

test_rse_flushrs_clears_stale_rnat = require_registers(
    "rse_flushrs_clears_stale_rnat", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_m_gr_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, *movl_mlx(4, 1 << 3)),
        (0x40, 0x00, mov_m_gr_ar(4, 19), nop_i(),
         nop_i()),
        (0x50, 0x00, nop_m(), alloc(36, 8, 5, 0, 0),
         nop_i()),
        (0x60, 0x00, nop_m(), mov_gr_b(35, 0),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x100, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x110, 0x00, mov_m_ar_gr(8, 19), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
    }, entry=0x10)

test_rse_cover_flushrs_spills_covered_frame = require_registers(
    "rse_cover_flushrs_spills_covered_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(32, 0x1111)),
        (0x50, *movl_mlx(33, 0x2222)),
        (0x60, *movl_mlx(34, 0x3333)),
        (0x70, *movl_mlx(35, 0x4444)),
        (0x80, *movl_mlx(36, 0x5555)),
        (0x90, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0xa0, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0xb0, *movl_mlx(4, 0x100020)),
        (0xc0, 0x00, ld8(8, 3), nop_i(),
         nop_i()),
        (0xd0, 0x00, ld8(9, 4), nop_i(),
         nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_cond(0xe0, 0xe0)),
    ], {
        "ip": 0xe0,
        "r8": 0x1111,
        "r9": 0x5555,
    }, entry=0x10)

test_rse_tracked_return_redirties_reused_frame = require_registers(
    "rse_tracked_return_redirties_reused_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 8, 4, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(32, 0x1111)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, *movl_mlx(32, 0x2222)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x120)),
        (0x80, *movl_mlx(3, 0x100000)),
        (0x90, 0x00, ld8(8, 3), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x100, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x120, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x130, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xa0,
        "r8": 0x2222,
    }, entry=0x10)

test_rse_nested_return_restores_bspstore_base = require_registers(
    "rse_nested_return_restores_bspstore_base", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(1, 27, 22, 0, 0),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_call(6, 0x40, 0x100)),
        (0x50, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_ar_gr(9, 18), nop_i(),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), alloc(33, 32, 27, 0, 0),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_call(7, 0x110, 0x180)),
        (0x120, 0x00, nop_m(), mov_m_gr_ar(33, 64),
         nop_i()),
        (0x130, 0x10, nop_m(), nop_i(),
         br_ret(6)),
        (0x180, 0x00, nop_m(), alloc(1, 13, 11, 0, 0),
         nop_i()),
        (0x190, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x1a0, 0x10, nop_m(), nop_i(),
         br_ret(7)),
    ], {
        "ip": 0x70,
        "r8": 0x100000,
        "r9": 0x100000,
        "cfm_sof": 27,
        "cfm_sol": 22,
    }, entry=0x10)

def deep_rse_return_program(depth):
    bundles = [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 3, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(34, 0x5a)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 34),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
    ]

    for i in range(depth):
        base = 0x100 + i * 0x60
        bundles.append((base, 0x00, alloc(32, 3, 3, 0, 0), nop_i(),
                        nop_i()))
        bundles.append((base + 0x10, 0x00, nop_m(), mov_gr_b(33, 0),
                        nop_i()))
        if i + 1 < depth:
            bundles.append((base + 0x20, 0x10, nop_m(), nop_i(),
                            br_call(0, base + 0x20, base + 0x60)))
        else:
            bundles.append((base + 0x20, 0x00, nop_m(), nop_i(),
                            nop_i()))
        bundles.append((base + 0x30, 0x00, mov_m_gr_ar(32, 64), nop_i(),
                        nop_i()))
        bundles.append((base + 0x40, 0x09, nop_m(), nop_m(),
                        mov_b_gr(0, 33)))
        bundles.append((base + 0x50, 0x10, nop_m(), nop_i(),
                        br_ret(0)))

    return bundles

test_rse_deep_call_chain_spills_parent_frames = require_registers(
    "rse_deep_call_chain_spills_parent_frames",
    deep_rse_return_program(140), {
        "ip": 0x70,
        "r8": 0x5a,
    }, entry=0x10)

# One function that calls itself, so the frames wrap around the physical
# registers.  Each level leaves a value in its first and last local, in AR.EC
# and in its argument, and its caller adds up what it finds after the return.
def recursive_rse_return_program(depth):
    return [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, alloc(2, 4, 2, 0, 0), adds(12, 2, 0), nop_i()),
        (0x40, 0x00, nop_m(), adds(34, depth, 0), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_call(0, 0x50, 0x9000)),
        (0x60, 0x01, adds(12, -1, 12), nop_i(), nop_i()),
        (0x70, 0x01, cmp_eq_imm(6, 7, 0, 12), nop_i(), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x40, qp=7)),
        (0x90, 0x01, mov_m_ar_gr(15, 17), nop_i(), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0xa0)),

        (0x9000, 0x00, alloc(33, 23, 20, 0, 0), nop_i(), nop_i()),
        (0x9010, 0x01, cmp_eq_imm(6, 7, 0, 32), adds(35, 0x100, 32),
         adds(51, 0x700, 32)),
        (0x9020, 0x01, mov_m_gr_ar(32, 66), adds(52, -1, 32), nop_i()),
        (0x9030, 0x01, nop_m(), mov_gr_b(34, 0), nop_i()),
        (0x9040, 0x10, nop_m(), nop_i(), br_call(0, 0x9040, 0x9000, qp=7)),
        (0x9050, 0x01, mov_m_ar_gr(14, 66), add(8, 8, 35), nop_i()),
        (0x9060, 0x01, add(9, 9, 51), add(10, 10, 14),
         cmp_eq_imm(6, 7, 0, 32)),
        (0x9070, 0x01, add(13, 13, 54, qp=7), add(11, 11, 52, qp=7),
         adds(32, 0x40, 32)),
        (0x9080, 0x00, mov_m_gr_ar(33, 64), mov_b_gr(0, 34), nop_i()),
        (0x9090, 0x10, nop_m(), adds(34, 0x40, 34), br_ret(0)),
    ]


def _recursive_rse_return_test(depth):
    levels = range(depth + 1)

    return require_registers(
        f"rse_recursive_return_depth_{depth}",
        recursive_rse_return_program(depth), {
            "ip": 0xa0,
            "exception": IA64_EXCP_NONE,
            "r8": 2 * sum(0x100 + n for n in levels),
            "r9": 2 * sum(0x700 + n for n in levels),
            "r10": 2 * sum(levels),
            "r11": 2 * sum(0x40 + n for n in levels[:-1]),
            "r13": 2 * depth * (0x40 + 0x9050),
            "r15": 0x100000,
        }, entry=0x10)


test_rse_recursive_return_depth_3 = _recursive_rse_return_test(3)
# The first returns from the deepest level find their registers still there.
# From this depth, one of them has outputs on both sides of the wrap, ...
test_rse_recursive_return_depth_20 = _recursive_rse_return_test(20)
# ... and from this one, one of them goes back over an RNAT collection.
test_rse_recursive_return_depth_24 = _recursive_rse_return_test(24)

# Frames of 34 locals, of which each level gives four or five a NaT.  The
# spills and fills so begin and end at many places of the physical registers,
# of an RNAT collection and of a page.  From level 8 on, each level makes a
# second, short chain of calls after the first: its spills begin inside a
# collection whose lower bits are only in memory.  After each call a level
# adds up its locals and the numbers of those with a NaT.
_NAT_FRAME_REGS = range(36, 64)
_NAT_FRAME_SETS = ({37, 38, 43, 55, 63}, {36, 41, 42, 62})
_NAT_FRAME_STEP = 0x40


def _nat_frames_levels(level):
    """The level of each check, in the order of the program."""
    levels = _nat_frames_levels(level - 1) if level else []
    levels.append(level)
    if level > 7:
        levels += _nat_frames_levels(3) + [level]
    return levels


def _recursive_nat_frames_test(name, depth, rsc):
    base = 0x9000
    code = [
        (0x00, alloc(33, 37, 34, 0, 0), tbit_z(8, 9, 32, 6), nop_i()),
        (0x01, nop_m(), mov_gr_b(34, 0), cmp_eq_imm(6, 7, 0, 32)),
    ]
    code += [(0x01, adds(r, r, 32), nop_i(), nop_i())
             for r in _NAT_FRAME_REGS]
    code += [(0x01, add(r, 20, r, qp=8 + odd), nop_i(), nop_i())
             for odd in (0, 1) for r in sorted(_NAT_FRAME_SETS[odd])]

    def call(arg, qp):
        code.append(arg)
        code.append((0x10, nop_m(), nop_i(),
                     br_call(0, base + 0x10 * len(code), base, qp=qp)))

    def check(qp):
        for r in _NAT_FRAME_REGS:
            code.append((0x01, nop_m(), tnat_z_unc(10, 11, r, qp=qp),
                         nop_i()))
            code.append((0x01, add(8, 8, r, qp=10), adds(9, r, 9, qp=11),
                         nop_i()))

    call((0x01, adds(66, -_NAT_FRAME_STEP, 32), nop_i(), nop_i()), 7)
    check(0)
    # r21 is level 7.
    code.append((0x01, nop_m(), cmp_ltu_unc(12, 13, 21, 32), nop_i()))
    call((0x01, adds(66, 3 * _NAT_FRAME_STEP, 0), nop_i(), nop_i()), 12)
    code.append((0x01, nop_m(), cmp_ltu_unc(12, 13, 21, 32), nop_i()))
    check(12)
    code.append((0x01, mov_m_gr_ar(33, 64), mov_b_gr(0, 34), nop_i()))
    code.append((0x10, nop_m(), nop_i(), br_ret(0)))

    levels = _nat_frames_levels(depth)
    first = depth * _NAT_FRAME_STEP + 36
    order = "big" if rsc & 0x10 else "little"
    return require_registers(name, [
        (0x10, *movl_mlx(8, 1 << 32)),
        (0x20, 0x01, mov_m_gr_ar(8, 36), addl(9, 0x300, 0), adds(8, 0, 0)),
        (0x30, 0x01, ld8_fill_postinc(20, 9, 0), nop_i(), nop_i()),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x01, adds(4, rsc, 0), adds(9, 0, 0),
         adds(21, 7 * _NAT_FRAME_STEP, 0)),
        (0x60, 0x01, mov_m_gr_ar(4, 16), nop_i(), nop_i()),
        (0x70, 0x01, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x80, 0x00, alloc(2, 4, 2, 0, 0),
         addl(34, depth * _NAT_FRAME_STEP, 0), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_call(0, 0x90, base)),
        # The slot of the first frame's r36.
        (0xa0, 0x01, adds(3, 6 * 8, 3), nop_i(), nop_i()),
        (0xb0, 0x01, ld8(14, 3), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
    ] + [(base + 0x10 * i, *bundle) for i, bundle in enumerate(code)], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": sum(level * _NAT_FRAME_STEP + r for level in levels
                  for r in _NAT_FRAME_REGS
                  if r not in _NAT_FRAME_SETS[level % 2]),
        "r9": sum(sum(_NAT_FRAME_SETS[level % 2]) for level in levels),
        "r14": int.from_bytes(first.to_bytes(8, "little"), order),
    }, entry=0x10)


# Every place of a 63-register collection occurs in 63 levels.  The first
# frame's r36 has no NaT for an even depth.
test_rse_recursive_nat_frames = _recursive_nat_frames_test(
    "rse_recursive_nat_frames", 70, 0)
test_rse_recursive_nat_frames_big_endian = _recursive_nat_frames_test(
    "rse_recursive_nat_frames_big_endian", 70, 0x10)

# The callee gives up its frame, so the return makes the frame grow.
test_rse_return_grows_into_invalid_partition = require_registers(
    "rse_return_grows_into_invalid_partition", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, alloc(2, 12, 4, 0, 0), adds(35, 0x5a, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x200)),
        (0x50, 0x01, nop_m(), adds(43, 0x77, 0), adds(8, 0, 35)),
        (0x60, 0x10, nop_m(), nop_i(), br_call(0, 0x60, 0x300)),
        (0x70, 0x01, mov_m_ar_gr(15, 17), nop_i(), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
        (0x200, 0x00, alloc(14, 0, 0, 0, 0), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_ret(0)),
        (0x300, 0x01, nop_m(), adds(9, 0, 39), adds(39, 1, 39)),
        (0x310, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r8": 0x5a,
        "r9": 0x77,
        "r43": 0x78,
        "cfm_sof": 12,
        "cfm_sol": 4,
        "r15": 0x100000,
    }, entry=0x10)

# The callee rotates once: its r32 is then the caller's r43, its r33 r36.
test_rse_return_from_rotated_callee = require_registers(
    "rse_return_from_rotated_callee", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, alloc(2, 12, 4, 0, 0), adds(35, 0x5a, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x200)),
        (0x50, 0x01, adds(8, 0, 35), adds(9, 0, 36), adds(10, 0, 43)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
        (0x200, 0x00, alloc(14, 16, 16, 1, 0), nop_i(), nop_i()),
        (0x210, 0x00, nop_m(), mov_i_imm_ar(66, 1), nop_i()),
        (0x220, 0x13, nop_m(), nop_b(), br_ctop_many(0x220, 0x220)),
        (0x230, 0x01, adds(32, 0x77, 0), adds(33, 0x66, 0), nop_i()),
        (0x240, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r8": 0x5a,
        "r9": 0x66,
        "r10": 0x77,
        "cfm_sof": 12,
        "cfm_sol": 4,
        "cfm_rrb_gr": 0,
        "cfm_rrb_pr": 0,
    }, entry=0x10)

test_rse_return_keeps_nat_of_output = require_registers(
    "rse_return_keeps_nat_of_output", [
        (0x10, *movl_mlx(8, 1 << 32)),
        (0x20, 0x01, mov_m_gr_ar(8, 36), addl(9, 0x300, 0), nop_i()),
        (0x30, 0x00, alloc(2, 12, 4, 0, 0), adds(32, 1, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x200)),
        (0x50, 0x01, nop_m(), tnat_z(6, 7, 36), nop_i()),
        (0x60, 0x01, nop_m(), tnat_z(8, 9, 32), nop_i()),
        (0x70, 0x01, adds(10, 1, 0, qp=7), adds(11, 1, 0, qp=8), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
        # ld8.fill takes the NaT from AR.UNAT.
        (0x200, 0x01, ld8_fill_postinc(32, 9, 0), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r10": 1,
        "r11": 1,
    }, entry=0x10)

# The callee's r32 is the caller's r36, so its entry must not serve r32.
test_rse_return_drops_callee_alat_entry = require_registers(
    "rse_return_drops_callee_alat_entry", [
        (0x10, 0x00, alloc(2, 12, 4, 0, 0), addl(9, 0x300, 0), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_call(0, 0x20, 0x200)),
        (0x30, 0x00, chk_a_nc_m(32, 0x30, 0x60), nop_i(), nop_i()),
        (0x40, 0x01, adds(8, 1, 0), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x70)),
        (0x60, 0x01, adds(8, 2, 0), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
        (0x200, 0x01, ld8_a(32, 9), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r8": 2,
    }, entry=0x10)

# An illegal AR.PFS, with more locals than registers in the frame.
test_rse_return_with_locals_beyond_frame = require_registers(
    "rse_return_with_locals_beyond_frame", [
        (0x10, *movl_mlx(3, 4 | (8 << 7))),
        (0x20, 0x00, alloc(2, 12, 12, 0, 0), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_call(0, 0x30, 0x200)),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
        (0x200, 0x00, mov_m_gr_ar(3, 64), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x40,
        "exception": IA64_EXCP_NONE,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x10)

# A frame with 16 rotating registers, five rotations and two NaT bits calls a
# function and goes back, then clears its rename bases.  The caller has so
# many locals that the frame starts at that physical register.
def rotated_frame_program(first):
    bundles = [
        (0x10, *movl_mlx(8, 1 << 32)),
        (0x20, 0x01, mov_m_gr_ar(8, 36), addl(9, 0x300, 0), nop_i()),
        (0x30, *movl_mlx(3, 0x100000)),
        (0x40, 0x00, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x50, 0x00, alloc(2, first, first, 0, 0), adds(33, 0x123, 0),
         adds(31 + first, 0x321, 0)),
        (0x60, 0x10, nop_m(), nop_i(), br_call(0, 0x60, 0x9000)),
        (0x70, 0x01, nop_m(), add(15, 33, 31 + first), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),

        (0x9800, 0x00, alloc(40, 40, 36, 0, 0), adds(14, 1, 32), nop_i()),
        (0x9810, 0x01, adds(32, 0x7f, 0), adds(47, 0x7f, 0),
         adds(67, 0x7f, 0)),
        (0x9820, 0x10, nop_m(), nop_i(), br_ret(0)),
    ]

    def function():
        yield (0x00, alloc(48, 28, 24, 2, 0), mov_gr_b(49, 0),
               mov_i_imm_ar(66, 5))
        yield 0x01, nop_m(), mov_i_imm_ar(65, 0), nop_i()
        address = 0x9000 + 16 * 2
        yield 0x13, nop_m(), nop_b(), br_ctop_many(address, address)
        for reg in range(32, 48):
            yield 0x01, nop_m(), adds(reg, 0x10 + reg - 32, 0), nop_i()
        # ld8.fill takes the NaT from AR.UNAT.
        yield 0x01, ld8_fill_postinc(35, 9, 0), nop_i(), nop_i()
        yield 0x01, ld8_fill_postinc(51, 9, 0), adds(56, 0x40, 0), nop_i()
        address += 16 * 19
        yield 0x10, nop_m(), nop_i(), br_call(0, address, 0x9800)
        yield 0x01, nop_m(), tnat_z(6, 7, 35), adds(8, 0, 0)
        yield 0x01, adds(10, 1, 0, qp=7), tnat_z(6, 7, 51), nop_i()
        yield 0x01, adds(11, 1, 0, qp=7), nop_i(), nop_i()
        for reg in range(32, 48):
            if reg != 35:
                yield 0x01, nop_m(), shladd(8, 8, 1, reg), nop_i()
        yield 0x13, nop_m(), nop_b(), clrrrb_b()
        yield 0x01, nop_m(), tnat_z(6, 7, 46), adds(12, 0, 0)
        yield 0x01, adds(13, 1, 0, qp=7), nop_i(), nop_i()
        for reg in range(32, 48):
            if reg != 46:
                yield 0x01, nop_m(), shladd(12, 12, 1, reg), nop_i()
        yield 0x01, mov_m_gr_ar(48, 64), mov_b_gr(0, 49), nop_i()
        yield 0x10, nop_m(), nop_i(), br_ret(0)

    return bundles + [(0x9000 + 16 * n, *bundle)
                      for n, bundle in enumerate(function())]


def _rotated_frame_test(first):
    def chain(values):
        total = 0
        for value in values:
            total = 2 * total + value
        return total

    return require_registers(
        f"rse_rotated_frame_at_{first}", rotated_frame_program(first), {
            "ip": 0x80,
            "exception": IA64_EXCP_NONE,
            "r8": chain(0x10 + n for n in range(16) if n != 3),
            "r10": 1,
            "r11": 1,
            # CFM.rrb.gr is 11, so register n was written as n + 5.
            "r12": chain(0x10 + (n + 5) % 16 for n in range(16) if n != 14),
            "r13": 1,
            "r14": 0x41,
            "r15": 0x444,
        }, entry=0x10)


test_rse_rotated_frame_at_20 = _rotated_frame_test(20)
# These wrap around the physical registers behind and in the rotating part.
test_rse_rotated_frame_at_75 = _rotated_frame_test(75)
test_rse_rotated_frame_at_88 = _rotated_frame_test(88)

test_rse_evict_parent_frames_preserves_caller_local = require_registers(
    "rse_evict_parent_frames_preserves_caller_local", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(39, 14, 9, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(34, 0x123456789abcdef0)),
        (0x50, *movl_mlx(35, 0x0fedcba987654321)),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, 0x100)),
        (0x70, 0x00, nop_m(), adds(8, 0, 34),
         adds(9, 0, 35)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        (0x100, 0x00, nop_m(), alloc(39, 15, 9, 0, 0),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_call(6, 0x110, 0x180)),
        (0x120, 0x00, nop_m(), mov_m_gr_ar(39, 64), nop_i()),
        (0x130, 0x10, nop_m(), nop_i(), br_ret(0)),
        (0x180, 0x00, nop_m(), alloc(40, 90, 80, 0, 0),
         nop_i()),
        (0x190, 0x00, nop_m(), mov_m_gr_ar(40, 64), nop_i()),
        (0x1a0, 0x10, nop_m(), nop_i(), br_ret(6)),
    ], {
        "ip": 0x80,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r9": 0x0fedcba987654321,
        "cfm_sof": 14,
        "cfm_sol": 9,
    }, entry=0x10)

test_rse_untracked_return_uses_each_rnat_collection = require_registers(
    "rse_untracked_return_uses_each_rnat_collection", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(39, 96, 88, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(32, 0x123456789abcdef0)),
        (0x50, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0),
         nop_i()),
        (0x60, 0x08, ld8_fill_postinc(95, 6, 0), nop_i(),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x80, 0x00, nop_m(), nop_i(), nop_i()),
        (0x90, 0x00, nop_m(), nop_i(), nop_i()),
        (0xa0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xb0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (0x100, 0x00, nop_m(), alloc(40, 90, 80, 0, 0),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x200, 0x00, 0, 0,
         0),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r32_nat": 0,
        "r95_nat": 1,
        "cfm_sof": 96,
        "cfm_sol": 88,
    }, entry=0x10)

test_rse_return_reclaims_clean_keeps_unreached_rnat = require_registers(
    "rse_return_reclaims_clean_keeps_unreached_rnat", [
        (0x10, *movl_mlx(3, 0x1001f8)),
        (0x20, *movl_mlx(4, 1 << 57)),
        (0x30, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(3, 0x1001a8)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(39, 14, 10, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(36, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x100)),
        (0x90, 0x00, nop_m(), nop_i(), nop_i()),
        (0xa0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xb0, *movl_mlx(3, 0x1001f8)),
        (0xc0, 0x00, ld8(10, 3), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (0x100, 0x00, nop_m(), alloc(40, 90, 80, 0, 0),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r36_nat": 0,
        "r10": 1 << 57,
        "cfm_sof": 14,
        "cfm_sol": 10,
    }, entry=0x10)

RSE_TRIM_RNAT_DATA = bundle_words(0x00, 0x123456789abcdef0, 0, 0)[0]

test_rse_untracked_return_resyncs_trimmed_rnat = require_registers(
    "rse_untracked_return_resyncs_trimmed_rnat", [
        (0x10, *movl_mlx(3, 0x100f38)),
        (0x20, 0x00, mov_m_gr_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, *movl_mlx(3, 1 << 17)),
        (0x40, 0x00, mov_m_gr_ar(3, 19), nop_i(),
         nop_i()),
        (0x50, *movl_mlx(3, 72 | (72 << 7))),
        (0x60, 0x00, mov_m_gr_ar(3, 64), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(3, 0xa0)),
        (0x80, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 3)),
        (0x90, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0xa0, *movl_mlx(3, 0x815)),
        (0xb0, 0x00, mov_m_gr_ar(3, 64), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(3, 0xf0)),
        (0xd0, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 3)),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0xf0, 0x00, nop_m(), nop_i(), nop_i()),
        (0x100, 0x00, nop_m(), nop_i(), nop_i()),
        (0x110, 0x00, nop_m(), adds(10, 0, 35),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (0x100c88, 0x00, 0x123456789abcdef0, 0,
         0),
        (0x100df8, 0x00, 0, 0,
         0),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r35_nat": 0,
        "r10": RSE_TRIM_RNAT_DATA,
        "cfm_sof": 21,
        "cfm_sol": 16,
    }, entry=0x10)

test_rse_bspstore_keeps_saved_frame = require_registers(
    "rse_bspstore_keeps_saved_frame", [
        (0x10, 0x00, alloc(41, 22, 15, 0, 0), addl(43, 0x5a, 0),
         nop_i()),
        (0x20, 0x10, nop_m(), nop_i(),
         br_call(0, 0x20, 0x50)),
        (0x30, 0x00, nop_m(), adds(8, 0, 43),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
        (0x50, *movl_mlx(3, 0x100000)),
        (0x60, 0x00, mov_ar(3, 18), addl(20, 0x99, 0),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {"ip": 0x40, "r8": 0x5a}, entry=0x10)

test_rse_firmware_unmatched_return_restores_matching_frame = require_registers(
    "rse_firmware_unmatched_return_restores_matching_frame", [
        (0x10, 0x00, alloc(41, 22, 15, 0, 0), addl(43, 0x5a, 0),
         nop_i()),
        (0x20, 0x10, nop_m(), nop_i(),
         br_call(0, 0x20, 0x100100)),
        (0x30, 0x00, nop_m(), adds(8, 0, 43),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
        (0x100100, 0x00, nop_m(), alloc(2, 1, 0, 0, 0),
         nop_i()),
        (0x100110, 0x10, nop_m(), nop_i(),
         br_call(7, 0x100110, 0x100130)),
        (0x100130, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {"ip": 0x40, "r8": 0x5a}, entry=0x10)

test_rse_untracked_return_redirties_restored_frame = require_registers(
    "rse_untracked_return_redirties_restored_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(32, 0x1111)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, *movl_mlx(32, 0x2222)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x160)),
        (0x80, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
        (0x100, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x110, *movl_mlx(3, 0x200000)),
        (0x120, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x130, *movl_mlx(3, 0x100018)),
        (0x140, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x150, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x160, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x170, *movl_mlx(3, 0x200000)),
        (0x180, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x190, *movl_mlx(3, 0x100018)),
        (0x1a0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x1b0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {"ip": 0x90, "r8": 0x2222}, entry=0x10)

test_rse_untracked_return_restores_high_caller_local = require_registers(
    "rse_untracked_return_restores_high_caller_local", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(37, 0x123456789abcdef0)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x110, *movl_mlx(3, 0x200000)),
        (0x120, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x130, *movl_mlx(3, 0x100030)),
        (0x140, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x150, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x70,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_loadrs_cover_span_restores_embedded_frame = require_registers(
    "rse_loadrs_cover_span_restores_embedded_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(37, 0x123456789abcdef0)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, *movl_mlx(3, 0x200000)),
        (0x110, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x120, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x130, 0x00, nop_m(), alloc(2, 0, 0, 0, 0),
         nop_i()),
        (0x140, *movl_mlx(3, 64 << 16)),
        (0x150, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0x160, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x170, *movl_mlx(3, 0x0ffff0)),
        (0x180, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x190, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x70,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_loadrs_cover_span_uses_preserved_sol = require_registers(
    "rse_loadrs_cover_span_uses_preserved_sol", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(37, 0x123456789abcdef0)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, *movl_mlx(3, 0x200000)),
        (0x110, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x120, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x130, 0x00, nop_m(), alloc(2, 0, 0, 0, 0),
         nop_i()),
        (0x140, *movl_mlx(3, 64 << 16)),
        (0x150, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0x160, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x170, *movl_mlx(3, 0x0ffff0)),
        (0x180, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x190, 0x00, nop_m(), alloc(38, 7, 0, 0, 0),
         nop_i()),
        (0x1a0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x70,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_zero_sol_cover_return_restores_bsp_base = require_registers(
    "rse_zero_sol_cover_return_restores_bsp_base", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(37, 0x123456789abcdef0)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, mov_m_ar_gr(14, 64), nop_i(),
         nop_i()),
        (0x110, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x120, *movl_mlx(15, 56 << 16)),
        (0x130, 0x00, mov_m_gr_ar(15, 16), nop_i(),
         nop_i()),
        (0x140, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x150, *movl_mlx(15, 1 | (1 << 7))),
        (0x160, 0x00, mov_m_gr_ar(15, 64), nop_i(),
         nop_i()),
        (0x170, *movl_mlx(16, 0x1b0)),
        (0x180, 0x09, nop_m(), nop_m(),
         mov_b_gr(6, 16)),
        (0x190, 0x10, nop_m(), nop_i(),
         br_ret(6)),
        (0x1b0, 0x00, mov_m_gr_ar(14, 64), nop_i(),
         nop_i()),
        (0x1c0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x70,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 7,
        "cfm_sol": 6,
        "r37": 0x123456789abcdef0,
    }, entry=0x10)

test_rse_loadrs_zero_sol_return_keeps_bsp_without_cover = require_registers(
    "rse_loadrs_zero_sol_return_keeps_bsp_without_cover", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(1, 8, 0, 0, 0),
         nop_i()),
        (0x40, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x50, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(3, 64 << 16)),
        (0x70, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0x80, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(3, 0x8)),
        (0xa0, 0x00, mov_m_gr_ar(3, 64), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(3, 0xe0)),
        (0xc0, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 3)),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0xe0, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(),
         br_cond(0xf0, 0xf0)),
    ], {
        "ip": 0xf0,
        "r8": 0x100040,
        "cfm_sof": 8,
        "cfm_sol": 0,
    }, entry=0x10)
def _empty_frame_prologue(address, target):
    """Enter at address with an empty frame, then continue at target.

    Cases that expect an empty caller frame set it themselves: reset leaves
    CFM.sof = 96 (SDM Vol 2 6.12).
    """
    return [
        (address, 0x00, alloc_m(2, 0, 0, 0, 0), nop_i(), nop_i()),
        (address + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(address + 0x10, target)),
    ]


def _require_reset_frame(qemu, machine, cfm, partitions):
    result = read_reset_state(qemu, machine=machine, cpu="madison")
    fields = ("sof", "sol", "sor", "rrb_gr", "rrb_fr", "rrb_pr")
    observed_cfm = tuple(result.state.cfm[field] for field in fields)
    match = re.search(r"RSE: bol=(\d+) dirty=(-?\d+)/(-?\d+) "
                      r"clean=(-?\d+)/(-?\d+) invalid=(-?\d+)",
                      result.register_output)
    if match is None:
        raise RuntimeError("info registers has no RSE line:\n" +
                           result.register_output)
    observed_partitions = tuple(int(value) for value in match.groups())
    if (observed_cfm, observed_partitions) != (cfm, partitions):
        raise RuntimeError(
            f"{machine} reset: expected CFM {cfm!r} and RSE {partitions!r}, "
            f"got {observed_cfm!r} and {observed_partitions!r}\n"
            f"{result.register_output}")


# SDM Vol 2 6.12: at reset CFM.sof = 96, the other CFM fields are 0 and
# BOF is GR32 (RSE line: bol, dirty/NaT, clean/NaT, invalid).
def test_rse_architectural_reset_exposes_full_frame(qemu):
    _require_reset_frame(qemu, "none", (96, 0, 0, 0, 0, 0),
                         (0, 0, 0, 0, 0, 0))


# The flat-image entry of a board without firmware is a handoff, not a
# reset: it keeps an empty frame with all 96 stacked registers invalid.
def test_rse_boot_handoff_preserves_empty_frame(qemu):
    _require_reset_frame(qemu, "ia64-vpc,fw-relocate=off",
                         (0, 0, 0, 0, 0, 0), (0, 0, 0, 0, 0, 96))


HIGH_TR_TARGET = HIGH_TR_BASE + 0x8430
HIGH_TR_PSR = ((1 << 13) | (1 << 17) | (1 << 27) |
               (1 << 36) | (1 << 44))


test_rsc_write_clips_pl_to_cpl = require_registers(
    "rsc_write_clips_pl_to_cpl", [
        (0x10, *movl_mlx(19, IA64_PSR_CPL3)),
        (0x20, 0x00, nop_m(), adds(31, 0x50, 0), nop_i()),
        *rfi_to_gr(0x30, 19, 31),
        (0x50, 0x00, mov_m_gr_ar(0, 16), nop_i(), nop_i()),
        (0x60, 0x00, mov_m_ar_gr(8, 16), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r8": IA64_RSC_PL3,
    }, entry=0x10)

test_rse_uses_rsc_pl_for_access_rights = require_registers(
    "rse_uses_rsc_pl_for_access_rights", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, 0x00, mov_m_gr_ar(0, 16), nop_i(), nop_i()),
        (0x80, *movl_mlx(3, HIGH_TR_BASE + 0x8000)),
        (0x90, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0xa0, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0xb0, *movl_mlx(32, 0x123456789abcdef0)),
        (0xc0, 0x18, nop_m(), nop_m(), cover_b()),
        (0xd0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_RT |
                         IA64_PSR_CPL3)),
        (0xe0, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0xf0, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(), br_cond(0x100, 0x100)),
        (IA64_DATA_ACCESS_VECTOR, 0x10, nop_m(), adds(31, 0x71, 0),
         br_cond(IA64_DATA_ACCESS_VECTOR, IA64_DATA_ACCESS_VECTOR)),
    ], {
        "ip": 0x100,
        "exception": IA64_EXCP_NONE,
        "r31": 0,
    }, entry=0x10)

# RSE stores at RSC.pl 0, then 3, then 0 again over a PL0-only page: each
# level must get its own access-rights check, with no stale translation of
# the other level (SDM Vol.2 6.5.1).
test_rse_rsc_pl_change_checks_rights_at_new_level = require_registers(
    "rse_rsc_pl_change_checks_rights_at_new_level", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, 0x00, mov_m_gr_ar(0, 16), nop_i(), nop_i()),
        (0x80, *movl_mlx(3, HIGH_TR_BASE + 0x8000)),
        (0x90, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0xa0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_RT)),
        (0xb0, 0x01, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0xc0, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0xd0, *movl_mlx(32, 0x1111111111111111)),
        (0xe0, 0x18, nop_m(), nop_m(), cover_b()),
        (0xf0, 0x01, flushrs_enc(), nop_i(), nop_i()),
        (0x100, *movl_mlx(5, IA64_RSC_PL3)),
        (0x110, 0x01, mov_m_gr_ar(5, 16), nop_i(), nop_i()),
        (0x120, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0x130, *movl_mlx(32, 0x2222222222222222)),
        (0x140, 0x18, nop_m(), nop_m(), cover_b()),
        # Faults at pl 3; the handler returns to it at pl 0.
        (0x150, 0x01, flushrs_enc(), nop_i(), nop_i()),
        (0x160, 0x09, ld8(8, 3), mov_m_ar_gr(10, 16), adds(4, 8, 3)),
        (0x170, 0x01, ld8(9, 4), nop_i(), nop_i()),
        (0x180, 0x10, nop_m(), nop_i(), br_cond(0x180, 0x180)),
        (IA64_DATA_ACCESS_VECTOR, 0x01, mov_m_gr_ar(0, 16),
         adds(31, 1, 31), nop_i()),
        (IA64_DATA_ACCESS_VECTOR + 0x10, 0x10, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111111111111111,
        "r9": 0x2222222222222222,
        "r10": 0,
        "r31": 1,
    }, entry=0x10)

test_rse_rt_enables_protection_key_checks = require_registers(
    "rse_rt_enables_protection_key_checks", [
        (0x10, *movl_mlx(18, 0x0010000000400661)),
        (0x20, *movl_mlx(19, HIGH_TR_BASE)),
        (0x30, *movl_mlx(21, (KEY_TEST_KEY << 8) | (16 << 2))),
        (0x40, 0x00, mov_m_gr_cr(19, 20), adds(10, 5, 0), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(21, 21), nop_i(), nop_i()),
        (0x60, 0x00, itr_d(10, 18), nop_i(), nop_i()),
        (0x70, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x80, 0x00, mov_m_gr_ar(0, 16), nop_i(), nop_i()),
        (0x90, *movl_mlx(3, HIGH_TR_BASE + 0x8000)),
        (0xa0, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0xb0, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0xc0, *movl_mlx(32, 0x123456789abcdef0)),
        (0xd0, 0x18, nop_m(), nop_m(), cover_b()),
        (0xe0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_RT | IA64_PSR_PK)),
        (0xf0, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x100, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x110, 0x00, flushrs_enc(), nop_i(), nop_i()),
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
        "r30": HIGH_TR_BASE + 0x8000,
        "r31": IA64_ISR_W | IA64_ISR_RS,
    }, entry=0x10)

test_rse_big_endian_backing_store = require_registers(
    "rse_big_endian_backing_store", [
        (0x10, *movl_mlx(3, IA64_RSC_BE)),
        (0x20, 0x00, mov_m_gr_ar(3, 16), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, 0x100000)),
        (0x40, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x50, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0x60, *movl_mlx(32, 0x1122334455667788)),
        (0x70, 0x18, nop_m(), nop_m(), cover_b()),
        (0x80, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0x90, *movl_mlx(3, 0x100000)),
        (0xa0, 0x00, ld8(8, 3), nop_i(), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x8877665544332211,
    }, entry=0x10)

test_rse_big_endian_rnat_collection = require_registers(
    "rse_big_endian_rnat_collection", [
        (0x10, *movl_mlx(3, IA64_RSC_BE)),
        (0x20, 0x00, mov_m_gr_ar(3, 16), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, 0x1001f0)),
        (0x40, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x50, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0x60, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0), nop_i()),
        (0x70, 0x08, ld8_fill_postinc(32, 6, 0), nop_i(), nop_i()),
        (0x80, 0x18, nop_m(), nop_m(), cover_b()),
        (0x90, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0xa0, *movl_mlx(3, 0x1001f8)),
        (0xb0, 0x00, ld8(8, 3), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x40,
    }, entry=0x10)

test_rse_spill_fault_sets_isr_rs = require_registers(
    "rse_spill_fault_sets_isr_rs", [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_RT)),
        (0x20, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0x40, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x50, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0x60, *movl_mlx(32, 0x123456789abcdef0)),
        (0x70, 0x18, nop_m(), nop_m(), cover_b()),
        (0x80, 0x00, flushrs_enc(), nop_i(), nop_i()),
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
        "r30": HIGH_TR_BASE + 0x10000,
        "r31": IA64_ISR_W | IA64_ISR_RS | IA64_ISR_NI,
    }, entry=0x10)

test_rse_physical_spill_fault_sets_isr_rs = require_registers(
    "rse_physical_spill_fault_sets_isr_rs", [
        (0x10, *movl_mlx(3, 1 << IA64_IMPL_PA_BITS)),
        (0x20, *movl_mlx(19, IA64_PSR_IC)),
        (0x30, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x40, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x50, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x60, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0x70, *movl_mlx(32, 0x123456789abcdef0)),
        (0x80, 0x18, nop_m(), nop_m(), cover_b()),
        (0x90, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20,
                 IA64_GENERAL_VECTOR + 0x20)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 1 << IA64_IMPL_PA_BITS,
        "r31": IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_W | IA64_ISR_RS,
    }, entry=0x10)

test_rse_physical_target_fill_fault_sets_isr_rs_ir = require_registers(
    "rse_physical_target_fill_fault_sets_isr_rs_ir", [
        (0x10, *movl_mlx(3, (1 << IA64_IMPL_PA_BITS) + 8)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, *movl_mlx(20, (1 << 63) | 1)),
        (0x40, 0x00, mov_m_gr_cr(20, 23), nop_i(), nop_i()),
        (0x50, *movl_mlx(20, 0x200)),
        (0x60, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (0x70, *movl_mlx(20, IA64_PSR_IC)),
        (0x80, 0x00, mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), rfi_b()),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 20),
         nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20,
                 IA64_GENERAL_VECTOR + 0x20)),
    ], {
        "ip": IA64_GENERAL_VECTOR + 0x20,
        "exception": IA64_EXCP_NONE,
        "r30": 1 << IA64_IMPL_PA_BITS,
        "r31": (IA64_GENEX_UNIMPL_DATA_ADDR | IA64_ISR_R |
                IA64_ISR_RS | IA64_ISR_IR),
    }, entry=0x10)

test_rse_rfi_bspstore_rebase_preserves_interrupted_call = require_registers(
    "rse_rfi_bspstore_rebase_preserves_interrupted_call", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(2, HIGH_TR_BASE + 0x20000)),
        (0x30, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x60, 0x70)),
        (0x70, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x80, *movl_mlx(37, 0x123456789abcdef0)),
        (0x90, 0x10, nop_m(), nop_i(),
         br_call(0, 0x90, 0x100)),
        (0xa0, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x100, 0x00, ld8(10, 2), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_ALT_DTLB_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_ALT_DTLB_VECTOR + 0x10, *movl_mlx(3, 0x200000)),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00, mov_ar(3, 18),
         adds(7, LOW_VECTOR_ITIR, 0), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00, mov_m_gr_cr(7, 21),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x50, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_rfi_same_iip_preserves_interrupted_call_nat = require_registers(
    "rse_rfi_same_iip_preserves_interrupted_call_nat", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(2, HIGH_TR_BASE + 0x20000)),
        (0x30, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x60, 0x70)),
        (0x70, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x80, *movl_mlx(37, 0x123456789abcdef0)),
        (0x90, 0x10, nop_m(), nop_i(),
         br_call(0, 0x90, 0x200)),
        (0xa0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xb0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xc0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (0x200, 0x00, nop_m(), alloc(48, 26, 18, 0, 0),
         nop_i()),
        (0x210, 0x00, ld8(50, 2), nop_i(),
         nop_i()),
        (0x220, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_ALT_DTLB_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00, loadrs_enc(),
         adds(7, LOW_VECTOR_ITIR, 0), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00, mov_m_gr_cr(7, 21),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x50, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r37": 0x123456789abcdef0,
        "r37_nat": 0,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_rfi_bspstore_advanced_iip_spills_parent_frame = require_registers(
    "rse_rfi_bspstore_advanced_iip_spills_parent_frame", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(37, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x100)),
        (0x90, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x100, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(3, 0x100000)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(20, 0x110)),
        (IA64_BREAK_VECTOR + 0x60, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x70, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_rfi_does_not_spill_dirty_frame_rnat = require_registers(
    "rse_rfi_does_not_spill_dirty_frame_rnat", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_m_gr_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(4, 1 << 3)),
        (0x70, 0x00, mov_m_gr_ar(4, 19), nop_i(),
         nop_i()),
        (0x80, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x90, *movl_mlx(37, 0x123456789abcdef0)),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xa0, 0x120)),
        (0xb0, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (0x120, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x130, 0x00, mov_m_ar_gr(9, 19), nop_i(),
         nop_i()),
        (0x140, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(3, 0x100000)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_m_gr_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(20, 0x130)),
        (IA64_BREAK_VECTOR + 0x60, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x70, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r9": 1 << 3,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_rfi_does_not_overwrite_trailing_rnat = require_registers(
    "rse_rfi_does_not_overwrite_trailing_rnat", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x1001a8)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(39, 14, 10, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(36, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x160)),
        (0x90, 0x00, nop_m(), nop_i(), nop_i()),
        (0xa0, 0x00, nop_m(), nop_i(), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x160, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x170, *movl_mlx(3, 0x1001f8)),
        (0x180, 0x00, ld8(10, 3), nop_i(),
         nop_i()),
        (0x190, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(3, 0x1001a8)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(3, 0x1001f8)),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(4, 1 << 57)),
        (IA64_BREAK_VECTOR + 0x70, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x80, *movl_mlx(20, 0x170)),
        (IA64_BREAK_VECTOR + 0x90, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0xa0, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r36_nat": 0,
        "r10": 1 << 57,
        "cfm_sof": 14,
        "cfm_sol": 10,
    }, entry=0x10)

test_rse_rfi_advanced_iip_uses_covered_current_frame = require_registers(
    "rse_rfi_advanced_iip_uses_covered_current_frame", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(40, 12, 4, 0, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(33, 0x1122334455667788)),
        (0x80, *movl_mlx(34, 0x8877665544332211)),
        (0x90, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0xa0, 0x00, nop_m(), adds(8, 0, 33),
         nop_i()),
        (0xb0, 0x00, nop_m(), adds(9, 0, 34),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, 0xa0)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1122334455667788,
        "r9": 0x8877665544332211,
        "r33": 0x1122334455667788,
        "r34": 0x8877665544332211,
        "cfm_sof": 12,
        "cfm_sol": 4,
    }, entry=0x10)

test_rse_rfi_repeated_cover_uses_latest_current_frame = require_registers(
    "rse_rfi_repeated_cover_uses_latest_current_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(40, 12, 4, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(33, 0x1111222233334444)),
        (0x50, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0),
         nop_i()),
        (0x60, 0x08, ld8_fill_postinc(34, 6, 0), nop_i(),
         nop_i()),
        (0x70, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x80, *movl_mlx(20, (1 << 63) | 12 | (4 << 7))),
        (0x90, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(20, 0xd0)),
        (0xb0, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0xd0, *movl_mlx(33, 0xaaaabbbbccccdddd)),
        (0xe0, *movl_mlx(34, 0x123456789abcdef0)),
        (0xf0, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x100, *movl_mlx(20, (1 << 63) | 12 | (4 << 7))),
        (0x110, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (0x120, *movl_mlx(20, 0x150)),
        (0x130, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x140, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x150, 0x00, nop_m(), nop_i(), nop_i()),
        (0x160, 0x00, nop_m(), adds(8, 0, 33),
         nop_i()),
        (0x170, 0x10, nop_m(), nop_i(),
         br_cond(0x170, 0x180)),
        (0x180, 0x10, nop_m(), nop_i(),
         br_cond(0x180, 0x180)),
    ], {
        "ip": 0x180,
        "exception": IA64_EXCP_NONE,
        "r8": 0xaaaabbbbccccdddd,
        "r33": 0xaaaabbbbccccdddd,
        "r34": 0x123456789abcdef0,
        "r34_nat": 0,
        "cfm_sof": 12,
        "cfm_sol": 4,
    }, entry=0x10)

test_rse_rfi_repeated_cover_preserves_latest_dirty_partition = require_registers(
    "rse_rfi_repeated_cover_preserves_latest_dirty_partition", [
        (0x10, *movl_mlx(2, 0)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(40, 12, 4, 0, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(33, 0x1111222233334444)),
        (0x80, *movl_mlx(34, 0x5555666677778888)),
        (0x90, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0xa0, *movl_mlx(20, (1 << 63) | 12 | (4 << 7))),
        (0xb0, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(20, 0xf0)),
        (0xd0, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0xf0, *movl_mlx(33, 0xaaaabbbbccccdddd)),
        (0x100, *movl_mlx(34, 0x123456789abcdef0)),
        (0x110, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x120, *movl_mlx(2, 1 << 13)),
        (0x130, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x130, 0x150)),
        (0x150, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x170, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x180, *movl_mlx(3, 0x100008)),
        (0x190, 0x00, ld8(8, 3), nop_i(),
         nop_i()),
        (0x1a0, *movl_mlx(3, 0x100010)),
        (0x1b0, 0x00, ld8(9, 3), nop_i(),
         nop_i()),
        (0x1c0, 0x10, nop_m(), nop_i(),
         br_cond(0x1c0, 0x1c0)),
        (IA64_BREAK_VECTOR, *movl_mlx(20, (1 << 63) | 1)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x170)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x1c0,
        "exception": IA64_EXCP_NONE,
        "r8": 0xaaaabbbbccccdddd,
        "r9": 0x123456789abcdef0,
        "cfm_sof": 1,
        "cfm_sol": 0,
    }, entry=0x10)

test_rse_rfi_advanced_iip_bspstore_switch_loads_external_frame = \
    require_registers(
        "rse_rfi_advanced_iip_bspstore_switch_loads_external_frame", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(40, 14, 6, 0, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(33, 0x123456789abcdef0)),
        (0x80, *movl_mlx(34, 0x0fedcba987654321)),
        (0x90, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0xa0, 0x00, nop_m(), adds(8, 0, 33),
         nop_i()),
        (0xb0, 0x00, mov_m_ar_gr(10, 17), adds(9, 0, 34),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (IA64_BREAK_VECTOR, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20,
         *movl_mlx(20, (1 << 63) | 12 | (4 << 7))),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0xa0)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": 0,
        "r10": 0x1fff98,
        "cfm_sof": 12,
        "cfm_sol": 4,
    }, entry=0x10)

test_rse_rfi_advanced_iip_preserves_nested_call_locals = require_registers(
    "rse_rfi_advanced_iip_preserves_nested_call_locals", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, 0x100)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x110, 0x00, nop_m(), mov_gr_b(35, 0),
         nop_i()),
        (0x120, *movl_mlx(37, 0x123456789abcdef0)),
        (0x130, 0x00, addl(38, 0x14000, 0), nop_i(),
         nop_i()),
        (0x140, 0x10, nop_m(), nop_i(),
         br_call(0, 0x140, 0x200)),
        (0x150, 0x00, addl(38, 0x24000, 0), nop_i(),
         nop_i()),
        (0x160, 0x10, nop_m(), nop_i(),
         br_call(0, 0x160, 0x200)),
        (0x170, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0x180, 0x00, mov_m_gr_ar(36, 64), mov_b_gr(0, 35),
         nop_i()),
        (0x190, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x200, 0x00, mov_m_ar_gr(11, 64), nop_i(),
         nop_i()),
        (0x210, 0x10, nop_m(), nop_i(),
         br_call(6, 0x210, 0x300)),
        (0x220, 0x00, mov_m_gr_ar(11, 64), nop_i(),
         nop_i()),
        (0x230, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x300, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x310, 0x10, nop_m(), nop_i(),
         br_ret(6)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(3, 0x100000)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(20, 0x310)),
        (IA64_BREAK_VECTOR + 0x60, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x70, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x800)

test_rse_rfi_bypassed_call_drops_returned_frame = require_registers(
    "rse_rfi_bypassed_call_drops_returned_frame", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, 0x100)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), alloc(36, 7, 6, 0, 0),
         nop_i()),
        (0x110, 0x00, nop_m(), mov_gr_b(35, 0),
         nop_i()),
        (0x120, *movl_mlx(37, 0x123456789abcdef0)),
        (0x130, 0x10, nop_m(), nop_i(),
         br_call(0, 0x130, 0x200)),
        (0x140, 0x00, nop_m(), adds(8, 0, 37),
         nop_i()),
        (0x150, 0x00, mov_m_gr_ar(36, 64), mov_b_gr(0, 35),
         nop_i()),
        (0x160, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        # Model a no-alloc libc syscall wrapper.  Its gateway call returns
        # through rfi directly to 0x220, without executing br.ret b6.
        (0x200, 0x00, mov_m_ar_gr(11, 64), nop_i(),
         nop_i()),
        (0x210, 0x10, nop_m(), nop_i(),
         br_call(6, 0x210, 0x300)),
        (0x220, 0x00, mov_m_gr_ar(11, 64), nop_i(),
         nop_i()),
        (0x230, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x300, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, 0x220)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x800)

test_rse_manual_rfi_loadrs_restores_current_frame_base = require_registers(
    "rse_manual_rfi_loadrs_restores_current_frame_base", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(14, 9, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(33, 0x123456789abcdef0)),
        (0x50, *movl_mlx(34, 0x0fedcba987654321)),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, 0x100)),
        (0x70, 0x00, nop_m(), adds(8, 0, 33),
         nop_i()),
        (0x80, 0x00, nop_m(), adds(9, 0, 34),
         nop_i()),
        (0x90, 0x00, mov_m_ar_gr(10, 17), nop_i(),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x100, 0x00, alloc(68, 49, 41, 0, 0), nop_i(),
         nop_i()),
        (0x110, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x120, *movl_mlx(20, (1 << 63) | 0x14b1)),
        (0x130, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (0x140, *movl_mlx(20, 0x200)),
        (0x150, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x160, 0x00, mov_m_gr_cr(0, 16), nop_i(),
         nop_i()),
        (0x170, *movl_mlx(20, (52 * 8) << 16)),
        (0x180, 0x00, mov_m_gr_ar(20, 16), nop_i(),
         nop_i()),
        (0x190, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x1a0, *movl_mlx(20, 0x100000)),
        (0x1b0, 0x00, mov_ar(20, 18), nop_i(),
         nop_i()),
        (0x1c0, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x200, 0x00, mov_m_gr_ar(68, 64), nop_i(),
         nop_i()),
        (0x210, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r9": 0x0fedcba987654321,
        "r10": 0x100000,
        "cfm_sof": 9,
        "cfm_sol": 3,
    }, entry=0x10)

test_rse_rfi_user_context_preserves_loadrs_dirty_partition = \
    require_registers(
        "rse_rfi_user_context_preserves_loadrs_dirty_partition", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, *movl_mlx(2, IA64_PSR_IC)),
        (0x40, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x40, 0x300)),
        # The rfi target deliberately precedes the interrupted IP.  It is a
        # guest-built user context, not a return to the cached break frame.
        (0x200, *movl_mlx(3, 0x200000)),
        (0x210, 0x00, st8_postinc(3, 0, 8), nop_i(), nop_i()),
        (0x220, 0x00, st8_postinc(3, 0, 8), nop_i(), nop_i()),
        (0x230, 0x00, st8(3, 0), nop_i(), nop_i()),
        (0x240, 0x00, mov_m_gr_ar(68, 64), nop_i(), nop_i()),
        (0x250, 0x10, nop_m(), nop_i(), br_ret(0)),
        (0x300, 0x00, alloc(14, 9, 3, 0, 0), nop_i(), nop_i()),
        (0x310, *movl_mlx(33, 0x123456789abcdef0)),
        (0x320, *movl_mlx(34, 0x0fedcba987654321)),
        (0x330, 0x10, nop_m(), nop_i(),
         br_call(0, 0x330, 0x400)),
        (0x340, 0x00, nop_m(), adds(8, 0, 33), adds(9, 0, 34)),
        (0x350, 0x10, nop_m(), nop_i(),
         br_cond(0x350, 0x350)),
        (0x400, 0x00, alloc(68, 49, 41, 0, 0), nop_i(), nop_i()),
        (0x410, 0x00, break_m(0x42), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(), cover_b()),
        (IA64_BREAK_VECTOR + 0x10,
         *movl_mlx(20, (52 * 8) << 16)),
        (IA64_BREAK_VECTOR + 0x20, 0x00,
         mov_m_gr_ar(20, 16), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00,
         loadrs_enc(), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0x200000)),
        (IA64_BREAK_VECTOR + 0x50, 0x00,
         mov_ar(20, 18), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(20, 0x200)),
        (IA64_BREAK_VECTOR + 0x70, 0x00,
         mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x80, *movl_mlx(20, IA64_PSR_CPL3)),
        (IA64_BREAK_VECTOR + 0x90, 0x00,
         mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0xa0, 0x10,
         nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0x350,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r9": 0x0fedcba987654321,
        "cfm_sof": 9,
        "cfm_sol": 3,
    }, entry=0x10)

test_rse_manual_rfi_smaller_frame_restores_current_frame_base = \
    require_registers(
        "rse_manual_rfi_smaller_frame_restores_current_frame_base", [
            (0x10, *movl_mlx(3, 0x100000)),
            (0x20, 0x00, mov_ar(3, 18), nop_i(),
             nop_i()),
            (0x30, 0x00, alloc(2, 5, 0, 0, 0), nop_i(),
             nop_i()),
            (0x40, *movl_mlx(32, 0x1111222233334444)),
            (0x50, *movl_mlx(33, 0x5555666677778888)),
            (0x60, *movl_mlx(34, 0x9999aaaabbbbcccc)),
            (0x70, *movl_mlx(35, 0xddddeeeeffff0000)),
            (0x80, *movl_mlx(36, 0x123456789abcdef0)),
            (0x90, 0x18, nop_m(), nop_m(),
             cover_b()),
            (0xa0, 0x00, alloc(2, 8, 6, 0, 0), nop_i(),
             nop_i()),
            (0xb0, *movl_mlx(32, 0xa1a2a3a4a5a6a7a8)),
            (0xc0, *movl_mlx(33, 0xb1b2b3b4b5b6b7b8)),
            (0xd0, *movl_mlx(20, 0x200)),
            (0xe0, 0x00, mov_m_gr_cr(0, 16), nop_i(),
             nop_i()),
            (0xf0, 0x00, mov_m_gr_cr(20, 19), nop_i(),
             nop_i()),
            (0x100, *movl_mlx(20, (1 << 63) | 5)),
            (0x110, 0x00, mov_m_gr_cr(20, 23), nop_i(),
             nop_i()),
            (0x120, 0x10, nop_m(), nop_i(),
             rfi_b()),
            (0x200, 0x00, nop_m(), adds(8, 0, 32),
             adds(9, 0, 33)),
            (0x210, 0x00, nop_m(), adds(10, 0, 34),
             adds(11, 0, 35)),
            (0x220, 0x00, mov_m_ar_gr(13, 17), adds(12, 0, 36),
             nop_i()),
            (0x230, 0x10, nop_m(), nop_i(),
             br_cond(0x230, 0x230)),
        ], {
            "ip": 0x230,
            "exception": IA64_EXCP_NONE,
            "r8": 0x1111222233334444,
            "r9": 0x5555666677778888,
            "r10": 0x9999aaaabbbbcccc,
            "r11": 0xddddeeeeffff0000,
            "r12": 0x123456789abcdef0,
            "r13": 0x100000,
            "cfm_sof": 5,
            "cfm_sol": 0,
        }, entry=0x10)

test_rse_rfi_loadrs_preserves_high_sol_caller_local = require_registers(
    "rse_rfi_loadrs_preserves_high_sol_caller_local", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(36, 62, 57, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(87, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x100)),
        (0x90, 0x00, mov_m_ar_gr(9, 17), adds(8, 0, 87),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x100, 0x00, nop_m(), alloc(9, 8, 0, 0, 0),
         nop_i()),
        (0x110, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(20, 0x120)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x50, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r9": 0x100000,
        "r87": 0x123456789abcdef0,
        "cfm_sof": 62,
        "cfm_sol": 57,
    }, entry=0x10)

test_rse_rfi_loadrs_preserves_low_sol_caller_local = require_registers(
    "rse_rfi_loadrs_preserves_low_sol_caller_local", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(36, 62, 57, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(40, 0x1111222233334444)),
        (0x80, *movl_mlx(41, 0x5555666677778888)),
        (0x90, 0x10, nop_m(), nop_i(),
         br_call(0, 0x90, 0x100)),
        (0xa0, 0x00, nop_m(), adds(8, 0, 40),
         adds(9, 0, 41)),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x100, 0x00, nop_m(), alloc(9, 8, 0, 0, 0),
         nop_i()),
        (0x110, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(20, 0x120)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x50, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111222233334444,
        "r9": 0x5555666677778888,
        "r40": 0x1111222233334444,
        "r41": 0x5555666677778888,
        "cfm_sof": 62,
        "cfm_sol": 57,
    }, entry=0x10)

test_rse_rfi_loadrs_preserves_caller_locals_after_nested_return = require_registers(
    "rse_rfi_loadrs_preserves_caller_locals_after_nested_return", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(36, 62, 57, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(40, 0x1111222233334444)),
        (0x80, *movl_mlx(41, 0x5555666677778888)),
        (0x90, *movl_mlx(87, 0x123456789abcdef0)),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xa0, 0x100)),
        (0xb0, 0x00, nop_m(), adds(8, 0, 40),
         adds(9, 0, 41)),
        (0xc0, 0x00, nop_m(), adds(10, 0, 87),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (0x100, 0x00, nop_m(), alloc(9, 8, 0, 0, 0),
         nop_i()),
        (0x110, 0x00, nop_m(), mov_gr_b(10, 0),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_call(0, 0x120, 0x200)),
        (0x130, 0x00, mov_m_gr_ar(9, 64), mov_b_gr(0, 10),
         nop_i()),
        (0x140, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x200, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x210, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, (65 * 8) << 16)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_ar(20, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0x210)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111222233334444,
        "r9": 0x5555666677778888,
        "r10": 0x123456789abcdef0,
        "r40": 0x1111222233334444,
        "r41": 0x5555666677778888,
        "r87": 0x123456789abcdef0,
        "cfm_sof": 62,
        "cfm_sol": 57,
    }, entry=0x10)

test_rse_rfi_loadrs_preserves_caller_locals_after_syscall_error = require_registers(
    "rse_rfi_loadrs_preserves_caller_locals_after_syscall_error", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(36, 62, 57, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(40, 0x1111222233334444)),
        (0x80, *movl_mlx(41, 0x5555666677778888)),
        (0x90, *movl_mlx(87, 0x123456789abcdef0)),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xa0, 0x100)),
        (0xb0, 0x00, nop_m(), adds(8, 0, 40),
         adds(9, 0, 41)),
        (0xc0, 0x00, nop_m(), adds(10, 0, 87),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (0x100, 0x00, nop_m(), alloc(9, 8, 0, 0, 0),
         nop_i()),
        (0x110, 0x00, nop_m(), mov_gr_b(11, 0),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_call(0, 0x120, 0x200)),
        (0x130, 0x10, nop_m(), nop_i(),
         br_cond(0x130, 0x180)),
        (0x180, 0x00, nop_m(), alloc(32, 4, 3, 0, 0),
         nop_i()),
        (0x190, 0x00, nop_m(), adds(33, 0, 11),
         adds(34, 0, 9)),
        (0x1a0, 0x10, nop_m(), nop_i(),
         br_call(0, 0x1a0, 0x300)),
        (0x1b0, 0x00, nop_m(), mov_m_gr_ar(34, 64),
         mov_b_gr(0, 33)),
        (0x1c0, 0x10, nop_m(), adds(8, -1, 0), br_ret(0)),
        (0x200, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x210, 0x10, nop_m(), adds(10, 1, 0),
         br_ret(0)),
        (0x300, 0x00, nop_m(), alloc(36, 14, 4, 0, 0),
         nop_i()),
        (0x310, *movl_mlx(40, 0xaaaabbbbccccdddd)),
        (0x320, *movl_mlx(41, 0xddddccccbbbbaaaa)),
        (0x330, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, (65 * 8) << 16)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_ar(20, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0x210)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xd0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111222233334444,
        "r9": 0x5555666677778888,
        "r10": 0x123456789abcdef0,
        "r40": 0x1111222233334444,
        "r41": 0x5555666677778888,
        "r87": 0x123456789abcdef0,
        "cfm_sof": 62,
        "cfm_sol": 57,
    }, entry=0x10)

test_rse_rfi_loadrs_preserves_gp_save_after_syscall_error = require_registers(
    "rse_rfi_loadrs_preserves_gp_save_after_syscall_error", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(1, 0x123456789abcdef0)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x80, 0x00, nop_m(), adds(9, 0, 1),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
        (0x100, 0x00, nop_m(), alloc(33, 4, 3, 0, 0),
         nop_i()),
        (0x110, 0x00, nop_m(), mov_gr_b(32, 0),
         adds(34, 0, 1)),
        (0x120, 0x10, nop_m(), nop_i(),
         br_call(0, 0x120, 0x200)),
        (0x130, 0x00, nop_m(), adds(1, 0, 34),
         adds(8, 0, 34)),
        (0x140, 0x00, mov_m_gr_ar(33, 64), mov_b_gr(0, 32),
         nop_i()),
        (0x150, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x200, 0x00, nop_m(), alloc(9, 8, 0, 0, 0),
         nop_i()),
        (0x210, 0x00, nop_m(), mov_gr_b(11, 0),
         nop_i()),
        (0x220, 0x10, nop_m(), nop_i(),
         br_call(0, 0x220, 0x300)),
        (0x230, 0x10, nop_m(), nop_i(),
         br_cond(0x230, 0x280)),
        (0x280, 0x00, nop_m(), alloc(32, 4, 3, 0, 0),
         nop_i()),
        (0x290, 0x00, nop_m(), adds(33, 0, 11),
         adds(34, 0, 9)),
        (0x2a0, 0x10, nop_m(), nop_i(),
         br_call(0, 0x2a0, 0x400)),
        (0x2b0, 0x00, nop_m(), mov_m_gr_ar(34, 64),
         mov_b_gr(0, 33)),
        (0x2c0, 0x10, nop_m(), adds(8, -1, 0), br_ret(0)),
        (0x300, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x310, 0x10, nop_m(), adds(10, 1, 0),
         br_ret(0)),
        (0x400, 0x00, nop_m(), alloc(36, 14, 4, 0, 0),
         nop_i()),
        (0x410, *movl_mlx(40, 0xaaaabbbbccccdddd)),
        (0x420, *movl_mlx(41, 0xddddccccbbbbaaaa)),
        (0x430, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, (16 * 8) << 16)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_ar(20, 16), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0x310)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x90,
        "exception": IA64_EXCP_NONE,
        "r1": 0x123456789abcdef0,
        "r8": 0x123456789abcdef0,
        "r9": 0x123456789abcdef0,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x10)

test_rse_rt_translates_with_dt_disabled = require_registers(
    "rse_rt_translates_with_dt_disabled", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, 1 << 27)),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0xa0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xb0, 0x00, alloc(1, 1, 1, 0, 0), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(32, 0x1234)),
        (0xd0, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0xe0, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0xf0, *movl_mlx(4, 0x04010000)),
        (0x100, 0x00, ld8(8, 4), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1234,
    }, entry=0x10)

test_rse_flushrs_crosses_reverse_mapped_virtual_pages = require_registers(
    "rse_flushrs_crosses_reverse_mapped_virtual_pages", [
        *dtr_setup_bundles(0x10, 0xe0000106014cc000, 0xa096000,
                           page_shift=13, slot=5),
        *dtr_setup_bundles(0x70, 0xe0000106014ce000, 0xa094000,
                           page_shift=13, slot=6),
        (0xd0, *movl_mlx(3, 0xe0000106014cde00)),
        (0xe0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xf0, *movl_mlx(19, IA64_PSR_RT)),
        (0x100, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x110, 0x00, nop_m(), alloc(41, 96, 80, 0, 0),
         nop_i()),
        (0x120, *movl_mlx(32, 0x123456789abcdef0)),
        (0x130, 0x10, nop_m(), nop_i(),
         br_call(0, 0x130, 0x180)),
        (0x180, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x190, *movl_mlx(3, 0xa097e00)),
        (0x1a0, 0x00, ld8(8, 3), nop_i(),
         nop_i()),
        (0x1b0, 0x10, nop_m(), nop_i(),
         br_cond(0x1b0, 0x1b0)),
    ], {
        "ip": 0x1b0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
    }, entry=0x10)

test_rse_bspstore_rewrite_reloads_spilled_frame = require_registers(
    "rse_bspstore_rewrite_reloads_spilled_frame", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 17) | (1 << 27))),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0xa0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xb0, 0x00, alloc(41, 22, 15, 0, 0), addl(43, 0x5a, 0),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xc0, 0x100)),
        (0xd0, 0x00, nop_m(), adds(8, 0, 43),
         nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_cond(0xe0, 0xe0)),
        (0x100, *movl_mlx(3, HIGH_TR_BASE + 0x10078)),
        (0x110, 0x00, alloc(2, 0, 0, 0, 0), nop_i(),
         nop_i()),
        (0x120, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x130, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x140, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xe0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x5a,
    }, entry=0x10)

test_rse_bspstore_physical_alias_survives_rt_disable = require_registers(
    "rse_bspstore_physical_alias_survives_rt_disable", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), adds(5, 5, 0),
         nop_i()),
        (0x60, 0x00, itr_d(5, 18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(19, (1 << 17) | (1 << 27))),
        (0x80, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x90, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0xa0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xb0, 0x00, alloc(41, 22, 15, 0, 0), addl(43, 0x5a, 0),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_call(0, 0xc0, 0x110)),
        (0xd0, 0x00, mov_m_ar_gr(9, 17), adds(8, 0, 43),
         nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_cond(0xe0, 0xe0)),
        (0x110, *movl_mlx(3, 0x04010078)),
        (0x120, 0x00, alloc(2, 0, 0, 0, 0), nop_i(),
         nop_i()),
        (0x130, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x140, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x150, *movl_mlx(19, 0)),
        (0x160, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x170, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0xe0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x5a,
        "r9": 0x04010000,
    }, entry=0x10)

test_rse_bspstore_dtlb_miss_retries_spill = require_registers(
    "rse_bspstore_dtlb_miss_retries_spill", [
        (0x10, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x20, 0x00, mov_gr_psr_full(19), nop_i(),
         nop_i()),
        (0x30, *movl_mlx(3, HIGH_TR_BASE + 0x10000)),
        (0x40, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x50, 0x00, nop_m(), alloc(2, 8, 0, 0, 0),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, 0x100)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), alloc(68, 49, 41, 0, 0),
         addl(70, 0x1234, 0)),
        (0x110, 0x10, nop_m(), nop_i(),
         br_call(6, 0x110, 0x180)),
        (0x120, 0x00, nop_m(), adds(8, 0, 70),
         nop_i()),
        (0x130, 0x10, nop_m(), nop_i(),
         br_cond(0x130, 0x130)),
        (0x180, 0x00, nop_m(), alloc(61, 36, 32, 0, 0),
         nop_i()),
        (0x190, 0x10, nop_m(), nop_i(),
         br_ret(6)),
        (0x1000, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x1010, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x1020, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x130,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1234,
    }, entry=0x10)

test_rse_br_ret_ec_restored_before_target_fill_fault = require_registers(
    "rse_br_ret_ec_restored_before_target_fill_fault", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x2000)),
        (0x20, *movl_mlx(7, EIGHT_K_ITIR)),
        (0x30, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x40, *movl_mlx(3, HIGH_TR_BASE + 0x2008)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x60, *movl_mlx(4, 0x81 | (0x2d << 52))),
        (0x70, *movl_mlx(5, 0x200)),
        (0x80, 0x01, nop_m(), mov_m_gr_ar(4, 64), mov_b_gr(7, 5)),
        (0x90, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DT | IA64_PSR_RT)),
        (0xa0, *movl_mlx(3, 0x100)),
        *rfi_to_gr(0xb0, 2, 3),
        (0x100, 0x00, nop_m(), mov_i_imm_ar(66, 7), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_ret(7)),
        (0x200, 0x00, nop_m(), mov_m_ar_gr(9, 66),
         adds(11, 0, 32)),
        (0x210, 0x10, nop_m(), nop_i(), br_cond(0x210, 0x210)),
        raw_bundle(0x4002000, 0x123456789abcdef0, 0),
        (IA64_ALT_DTLB_VECTOR, 0x18, nop_m(), nop_m(), cover_b()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, nop_m(),
         mov_m_ar_gr(8, 66), adds(10, 1, 10)),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x08,
         mov_m_cr_gr(12, 19), mov_m_cr_gr(13, 22), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00,
         mov_m_cr_gr(14, 17), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x00,
         mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x50, 0x00,
         itc_d(18), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x60, 0x10,
         nop_m(), nop_i(), rfi_b()),
    ], {
        # r8 is AR.EC read inside the fill-fault handler: it must already be
        # the restored 0x2d, not the pre-br.ret 7 (T1e ordering fix).
        "ip": 0x210,
        "exception": IA64_EXCP_NONE,
        "r8": 0x2d,
        "r9": 0x2d,
        "r10": 1,
        "r11": 0x123456789abcdef0,
    }, entry=0x10)

test_rse_br_ret_fill_dtlb_miss_retries_atomically = require_registers(
    "rse_br_ret_fill_dtlb_miss_retries_atomically", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, *movl_mlx(7, EIGHT_K_ITIR)),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x2000)),
        (0x80, *movl_mlx(20, HIGH_TR_BASE + 0x2000)),
        (0x90, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 27))),
        (0xc0, *movl_mlx(3, HIGH_TR_BASE + 0x1f00)),
        (0xd0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xe0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xe0, 0x100)),
        (0x100, 0x00, nop_m(), alloc(2, 8, 0, 0, 0),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_call(0, 0x110, 0x200)),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (0x200, 0x00, nop_m(), alloc(89, 62, 57, 0, 0),
         nop_i()),
        (0x210, *movl_mlx(40, 0x1111222233334444)),
        (0x220, *movl_mlx(70, 0x5555666677778888)),
        (0x230, *movl_mlx(87, 0x123456789abcdef0)),
        (0x240, 0x10, nop_m(), nop_i(),
         br_call(6, 0x240, 0x300)),
        (0x250, 0x00, nop_m(), adds(8, 0, 40),
         adds(9, 0, 70)),
        (0x260, 0x00, nop_m(), adds(10, 0, 87),
         adds(11, 0, 89)),
        (0x270, 0x00, nop_m(), adds(14, 0, 90),
         adds(15, 0, 91)),
        (0x280, 0x10, nop_m(), nop_i(),
         br_cond(0x280, 0x280)),
        (0x300, 0x00, nop_m(), alloc(61, 36, 32, 0, 0),
         nop_i()),
        (0x310, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x320, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x330, *movl_mlx(3, HIGH_TR_BASE + 0x2000)),
        (0x340, 0x00, ptr_d(3, 7), nop_i(),
         nop_i()),
        (0x350, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x360, *movl_mlx(32, 0xa1a2a3a4a5a6a7a8)),
        (0x370, *movl_mlx(33, 0xb1b2b3b4b5b6b7b8)),
        (0x380, *movl_mlx(34, 0xc1c2c3c4c5c6c7c8)),
        (0x390, *movl_mlx(35, 0xd1d2d3d4d5d6d7d8)),
        (0x3a0, *movl_mlx(36, 0xe1e2e3e4e5e6e7e8)),
        (0x3b0, 0x10, nop_m(), nop_i(),
         br_ret(6)),
        (IA64_ALT_DTLB_VECTOR, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x2000)),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00,
         adds(7, EIGHT_K_ITIR, 0), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00,
         mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x08,
         itc_d(18), adds(29, 0x77, 0),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x280,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111222233334444,
        "r9": 0x5555666677778888,
        "r10": 0x123456789abcdef0,
        "r11": 0xa1a2a3a4a5a6a7a8,
        "r14": 0xb1b2b3b4b5b6b7b8,
        "r15": 0xc1c2c3c4c5c6c7c8,
        "r29": 0x77,
        "cfm_sof": 62,
        "cfm_sol": 57,
    }, entry=0x10)

# As above, but the lower page is the purged one: the fills run downward
# through the upper page first, and the load that crosses into the lower
# page must still take the DTLB miss.
test_rse_br_ret_fill_crosses_into_unmapped_page_after_direct_loads = \
    require_registers(
    "rse_br_ret_fill_crosses_into_unmapped_page_after_direct_loads", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, *movl_mlx(7, EIGHT_K_ITIR)),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0x60, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x2000)),
        (0x80, *movl_mlx(20, HIGH_TR_BASE + 0x2000)),
        (0x90, 0x00, mov_m_gr_cr(20, 20), nop_i(),
         nop_i()),
        (0xa0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (0xb0, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 27))),
        (0xc0, *movl_mlx(3, HIGH_TR_BASE + 0x1f00)),
        (0xd0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xe0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0xe0, 0x100)),
        (0x100, 0x00, nop_m(), alloc(2, 8, 0, 0, 0),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_call(0, 0x110, 0x200)),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (0x200, 0x00, nop_m(), alloc(89, 62, 57, 0, 0),
         nop_i()),
        (0x210, *movl_mlx(40, 0x1111222233334444)),
        (0x220, *movl_mlx(70, 0x5555666677778888)),
        (0x230, *movl_mlx(87, 0x123456789abcdef0)),
        (0x240, 0x10, nop_m(), nop_i(),
         br_call(6, 0x240, 0x300)),
        (0x250, 0x00, nop_m(), adds(8, 0, 40),
         adds(9, 0, 70)),
        (0x260, 0x00, nop_m(), adds(10, 0, 87),
         adds(11, 0, 89)),
        (0x270, 0x00, nop_m(), adds(14, 0, 90),
         adds(15, 0, 91)),
        (0x280, 0x10, nop_m(), nop_i(),
         br_cond(0x280, 0x280)),
        (0x300, 0x00, nop_m(), alloc(61, 36, 32, 0, 0),
         nop_i()),
        (0x310, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x320, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x330, *movl_mlx(3, HIGH_TR_BASE)),
        (0x340, 0x00, ptr_d(3, 7), nop_i(),
         nop_i()),
        (0x350, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (0x360, *movl_mlx(32, 0xa1a2a3a4a5a6a7a8)),
        (0x370, *movl_mlx(33, 0xb1b2b3b4b5b6b7b8)),
        (0x380, *movl_mlx(34, 0xc1c2c3c4c5c6c7c8)),
        (0x390, *movl_mlx(35, 0xd1d2d3d4d5d6d7d8)),
        (0x3a0, *movl_mlx(36, 0xe1e2e3e4e5e6e7e8)),
        (0x3b0, 0x10, nop_m(), nop_i(),
         br_ret(6)),
        (IA64_ALT_DTLB_VECTOR, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00,
         adds(7, EIGHT_K_ITIR, 0), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00,
         mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x08,
         itc_d(18), adds(29, 0x77, 0),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x280,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111222233334444,
        "r9": 0x5555666677778888,
        "r10": 0x123456789abcdef0,
        "r11": 0xa1a2a3a4a5a6a7a8,
        "r14": 0xb1b2b3b4b5b6b7b8,
        "r15": 0xc1c2c3c4c5c6c7c8,
        "r29": 0x77,
        "cfm_sof": 62,
        "cfm_sol": 57,
    }, entry=0x10)

# flushrs spills a frame from a mapped page into an unmapped one: the store
# that crosses must take the DTLB miss after the stores before it went to
# the first page, and the retried flushrs must complete the second page.
test_rse_flushrs_crosses_into_unmapped_page_after_direct_stores = \
    require_registers(
        "rse_flushrs_crosses_into_unmapped_page_after_direct_stores", [
            (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
            (0x20, *movl_mlx(20, HIGH_TR_BASE)),
            (0x30, *movl_mlx(7, EIGHT_K_ITIR)),
            (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (0x50, 0x00, mov_m_gr_cr(20, 20), nop_i(), nop_i()),
            (0x60, 0x00, itc_d(18), nop_i(), nop_i()),
            (0x70, *movl_mlx(19, (1 << 13) | (1 << 17) | (1 << 27))),
            (0x80, *movl_mlx(3, HIGH_TR_BASE + 0x1f00)),
            (0x90, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
            (0xa0, 0x10, mov_gr_psr_full(19), nop_i(),
             br_cond(0xa0, 0x100)),
            (0x100, 0x00, nop_m(), alloc(2, 8, 0, 0, 0), nop_i()),
            (0x110, 0x10, nop_m(), nop_i(), br_call(0, 0x110, 0x200)),
            (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
            (0x200, 0x00, nop_m(), alloc(89, 62, 57, 0, 0), nop_i()),
            (0x210, *movl_mlx(40, 0x1111222233334444)),
            (0x220, *movl_mlx(70, 0x5555666677778888)),
            (0x230, *movl_mlx(87, 0x123456789abcdef0)),
            (0x240, 0x10, nop_m(), nop_i(), br_call(6, 0x240, 0x300)),
            (0x250, 0x10, nop_m(), nop_i(), br_cond(0x250, 0x250)),
            (0x300, 0x00, nop_m(), alloc(61, 36, 32, 0, 0), nop_i()),
            (0x310, 0x00, flushrs_enc(), nop_i(), nop_i()),
            (0x320, *movl_mlx(3, HIGH_TR_BASE + 0x1f40)),
            (0x330, *movl_mlx(4, HIGH_TR_BASE + 0x2038)),
            (0x340, *movl_mlx(5, HIGH_TR_BASE + 0x20c0)),
            (0x350, 0x09, ld8(8, 3), ld8(9, 4), nop_i()),
            (0x360, 0x01, ld8(10, 5), nop_i(), nop_i()),
            (0x370, 0x10, nop_m(), nop_i(), br_cond(0x370, 0x370)),
            (IA64_ALT_DTLB_VECTOR,
             *movl_mlx(18, LOW_VECTOR_TR_PTE + 0x2000)),
            (IA64_ALT_DTLB_VECTOR + 0x10, 0x00,
             adds(7, EIGHT_K_ITIR, 0), nop_i(), nop_i()),
            (IA64_ALT_DTLB_VECTOR + 0x20, 0x00,
             mov_m_gr_cr(7, 21), nop_i(), nop_i()),
            (IA64_ALT_DTLB_VECTOR + 0x30, 0x08,
             itc_d(18), adds(29, 1, 29), nop_i()),
            (IA64_ALT_DTLB_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
             rfi_b()),
        ], {
            "ip": 0x370,
            "exception": IA64_EXCP_NONE,
            "r8": 0x1111222233334444,
            "r9": 0x5555666677778888,
            "r10": 0x123456789abcdef0,
            "r29": 1,
        }, entry=0x10)

# A spill that overwrites an already translated bundle in the same page must
# invalidate its translation, as a store would.
_SMC_NEW_BUNDLE = bundle_words(0x11, nop_m(), adds(8, 2, 0), br_ret(0))

test_rse_flushrs_over_translated_code_invalidates_it = require_registers(
    "rse_flushrs_over_translated_code_invalidates_it", [
        (0x10, *movl_mlx(3, 0x8e0)),
        (0x20, 0x01, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, alloc(2, 6, 6, 0, 0), nop_i(), nop_i()),
        (0x40, *movl_mlx(32, 0x3232323232323232)),
        (0x50, *movl_mlx(33, 0x3333333333333333)),
        (0x60, *movl_mlx(34, 0x3434343434343434)),
        (0x70, *movl_mlx(35, 0x3535353535353535)),
        (0x80, *movl_mlx(36, _SMC_NEW_BUNDLE[0])),
        (0x90, *movl_mlx(37, _SMC_NEW_BUNDLE[1])),
        (0xa0, 0x11, nop_m(), nop_i(), br_call(0, 0xa0, 0x900)),
        (0xb0, 0x11, nop_m(), adds(9, 0, 8), cover_b()),
        (0xc0, 0x01, flushrs_enc(), nop_i(), nop_i()),
        (0xd0, 0x11, nop_m(), nop_i(), br_call(0, 0xd0, 0x900)),
        (0xe0, 0x10, nop_m(), nop_i(), br_cond(0xe0, 0xe0)),
        (0x900, 0x11, nop_m(), adds(8, 1, 0), br_ret(0)),
    ], {
        "ip": 0xe0,
        "exception": IA64_EXCP_NONE,
        "r8": 2,
        "r9": 1,
    }, entry=0x10)

test_rse_exception_loadrs_preserves_interrupted_call = require_registers(
    "rse_exception_loadrs_preserves_interrupted_call", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(41, 22, 15, 0, 0), addl(43, 0x5a, 0),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x80, 0x00, nop_m(), adds(8, 0, 43),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
        (0x100, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, *movl_mlx(20, 0x110)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x90,
        "exception": IA64_EXCP_NONE,
        "r8": 0x5a,
    }, entry=0x10)

test_rse_rfi_flushed_interrupted_frame_reads_backing_store = \
    require_registers(
        "rse_rfi_flushed_interrupted_frame_reads_backing_store", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(36, 5, 5, 0, 0),
         addl(32, 4, 0)),
        (0x70, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x80, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x90, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(3, 0x100000)),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(4, 3)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(20, 0x90)),
        (IA64_BREAK_VECTOR + 0x70, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x80, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 3,
        "r32": 3,
        "cfm_sof": 5,
        "cfm_sol": 5,
    }, entry=0x10)

test_rse_rfi_flushed_same_iip_uses_interrupted_frame = require_registers(
    "rse_rfi_flushed_same_iip_uses_interrupted_frame", [
        # The handler stores to the backing store with PSR.dt = 1.
        *dtr_setup_bundles(0x20000, 0x100000, 0x100000, slot=6),
        (0x20060, 0x10, nop_m(), nop_i(), br_cond(0x20060, 0x10)),
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(2, HIGH_TR_BASE + 0x20000)),
        (0x30, *movl_mlx(19, (1 << 13) | (1 << 17))),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x60, 0x70)),
        (0x70, 0x00, nop_m(), alloc(36, 5, 5, 0, 0),
         addl(32, 4, 0)),
        (0x80, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x90, 0x00, nop_m(), addl(32, 5, 0),
         nop_i()),
        (0xa0, 0x00, ld8(10, 2), nop_i(),
         nop_i()),
        (0xb0, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(),
         br_cond(0xc0, 0xc0)),
        (IA64_ALT_DTLB_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_ALT_DTLB_VECTOR + 0x10, *movl_mlx(3, 0x100000)),
        (IA64_ALT_DTLB_VECTOR + 0x20, *movl_mlx(4, 3)),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00, st8(3, 4),
         adds(7, LOW_VECTOR_ITIR, 0), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x00, mov_m_gr_cr(7, 21),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x50, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x60, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xc0,
        "exception": IA64_EXCP_NONE,
        "r8": 5,
        "r32": 5,
        "cfm_sof": 5,
        "cfm_sol": 5,
    }, entry=0x20000)

test_rse_rfi_nested_handler_preserves_faulting_frame = require_registers(
    "rse_rfi_nested_handler_preserves_faulting_frame", [
        *dtr_setup_bundles(0x10, 0, 0, page_shift=16, slot=6),
        (0x70, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x80, *movl_mlx(2, IA64_PSR_IC | IA64_PSR_DT)),
        (0x90, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x90, 0xa0)),
        (0xa0, *movl_mlx(3, 0x100000)),
        (0xb0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xc0, *movl_mlx(8, HIGH_TR_BASE + 0x20000)),
        (0xd0, 0x00, nop_m(), alloc(41, 24, 19, 0, 0),
         addl(33, 0x300, 0)),
        (0xe0, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0xf0, 0x00, nop_m(), adds(33, 0, 8),
         nop_i()),
        (0x100, 0x00, st4(33, 0), nop_i(),
         nop_i()),
        (0x110, 0x00, nop_m(), adds(9, 0, 33),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
        (IA64_ALT_DTLB_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, nop_m(),
         alloc(40, 16, 8, 0, 0), addl(33, 1, 0)),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00, mov_m_cr_gr(26, 19),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x30, 0x00, mov_m_cr_gr(27, 23),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x40, 0x00, mov_m_cr_gr(28, 16),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x50, 0x00, ssm(IA64_PSR_IC),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x60, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x70, 0x00, break_m(0x99), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x80, 0x00, rsm(IA64_PSR_IC),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x90, 0x00, srlz_d(), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0xa0, 0x00, mov_m_gr_cr(28, 16),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0xb0, 0x00, mov_m_gr_cr(27, 23),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0xc0, 0x00, mov_m_gr_cr(26, 19),
         adds(7, LOW_VECTOR_ITIR, 0), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0xd0, 0x00, mov_m_gr_cr(7, 21),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0xe0, 0x00, itc_d(18), nop_i(),
         nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0xf0, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_m_cr_gr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, nop_m(), adds(20, 16, 20),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r9": HIGH_TR_BASE + 0x20000,
        "r33": HIGH_TR_BASE + 0x20000,
        "cfm_sof": 24,
        "cfm_sol": 19,
    }, entry=0x10)

test_rse_postinc_after_flushrs_preserves_register_value = require_registers(
    "rse_postinc_after_flushrs_preserves_register_value", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(2, 0x8000)),
        (0x70, *movl_mlx(4, 0x1122334455667788)),
        (0x80, 0x00, st8(2, 4), nop_i(),
         nop_i()),
        (0x90, 0x00, nop_m(), alloc(36, 5, 5, 0, 0),
         addl(33, 0x8000, 0)),
        (0xa0, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0xb0, 0x08, ld8_postinc(8, 33, 8), nop_i(),
         nop_i()),
        (0xc0, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0xd0, 0x00, nop_m(), adds(9, 0, 33),
         nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_cond(0xe0, 0xe0)),
        (IA64_BREAK_VECTOR, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(3, 0x100008)),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(4, 0x4444)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0xd0)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xe0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1122334455667788,
        "r9": 0x8008,
        "r33": 0x8008,
        "cfm_sof": 5,
        "cfm_sol": 5,
    }, entry=0x10)

test_rse_rfi_invalid_ifs_unchanged_stack_restores_call = require_registers(
    "rse_rfi_invalid_ifs_unchanged_stack_restores_call", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, 0x00, alloc(41, 22, 15, 0, 0), addl(43, 0x5a, 0),
         nop_i()),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(8, 0, 43),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, *movl_mlx(20, 0x110)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_cr(0, 23),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r8": 0x5a,
    }, entry=0x10)

test_rse_exception_restores_snapshot_arrays = require_registers(
    "rse_exception_restores_snapshot_arrays", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(41, 22, 15, 0, 0), addl(43, 0x5a, 0),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x80, 0x00, nop_m(), adds(8, 0, 43),
         nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x90)),
        (0x100, 0x00, alloc(34, 5, 4, 0, 0), nop_i(),
         break_m(0x42)),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (IA64_BREAK_VECTOR, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00, alloc(2, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         br_call(6, IA64_BREAK_VECTOR + 0x40, IA64_BREAK_VECTOR + 0x100)),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(20, 0x110)),
        (IA64_BREAK_VECTOR + 0x60, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x70, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (IA64_BREAK_VECTOR + 0x100, 0x00, alloc(3, 3, 3, 0, 0), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x110, 0x10, nop_m(), nop_i(),
         br_ret(6)),
    ], {
        "ip": 0x90,
        "exception": IA64_EXCP_NONE,
        "r8": 0x5a,
    }, entry=0x10)

test_rse_exception_flushrs_preserves_high_local = require_registers(
    "rse_exception_flushrs_preserves_high_local", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(2, 8, 0, 0, 0),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        (0x100, 0x00, nop_m(), alloc(68, 49, 41, 0, 0),
         addl(70, 0x1234, 0)),
        (0x110, 0x10, nop_m(), nop_i(),
         br_call(6, 0x110, 0x180)),
        (0x120, 0x00, nop_m(), adds(8, 0, 70),
         nop_i()),
        (0x130, 0x10, nop_m(), nop_i(),
         br_cond(0x130, 0x130)),
        (0x180, 0x00, nop_m(), alloc(61, 36, 32, 0, 0),
         break_m(0x42)),
        (0x190, 0x10, nop_m(), nop_i(),
         br_ret(6)),
        (IA64_BREAK_VECTOR, 0x00, mov_m_ar_gr(21, 64), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x190)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x00, alloc(2, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, 0x10, nop_m(), nop_i(),
         br_call(7, IA64_BREAK_VECTOR + 0x50,
                 IA64_BREAK_VECTOR + 0x100)),
        (IA64_BREAK_VECTOR + 0x60, 0x00, nop_m(),
         mov_m_gr_ar(21, 64), nop_i()),
        (IA64_BREAK_VECTOR + 0x70, 0x10, nop_m(), nop_i(), rfi_b()),
        (IA64_BREAK_VECTOR + 0x100, 0x00, alloc(3, 3, 3, 0, 0), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x110, 0x10, nop_m(), nop_i(),
         br_ret(7)),
    ], {
        "ip": 0x130,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1234,
    }, entry=0x10)

test_rse_exception_bspstore_restore_skips_unrelated_frame = require_registers(
    "rse_exception_bspstore_restore_skips_unrelated_frame", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(36, 14, 6, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(37, 0x123456789abcdef0)),
        (0x80, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_ar_gr(8, 17), adds(9, 0, 37),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (IA64_BREAK_VECTOR, *movl_mlx(3, 0x0ff000)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, 0x18, nop_m(), nop_m(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x30, *movl_mlx(3, 0x100000)),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(20, 0x90)),
        (IA64_BREAK_VECTOR + 0x60, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x70, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x100000,
        "r9": 0x123456789abcdef0,
        "cfm_sof": 14,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_rfi_context_switch_drops_empty_frame_snapshots = require_registers(
    "rse_rfi_context_switch_drops_empty_frame_snapshots", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(1, 5, 5, 0, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(32, 0x1111)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x100)),
        (0x90, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x100, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x200, 0x00, nop_m(), alloc(33, 5, 5, 0, 0),
         nop_i()),
        (0x210, *movl_mlx(32, 0x2222)),
        (0x220, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x240, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0x250, 0x10, nop_m(), nop_i(),
         br_cond(0x250, 0x250)),
        (IA64_BREAK_VECTOR, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x200)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(21, 1 << 63)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(21, 23), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(22, 0x240)),
        (IA64_BREAK_VECTOR + 0x70, 0x00, mov_m_gr_ar(0, 64),
         mov_b_gr(0, 22), nop_i()),
        (IA64_BREAK_VECTOR + 0x80, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x250,
        "exception": IA64_EXCP_NONE,
        "r8": 0x2222,
    }, entry=0x10)

test_rse_rfi_invalid_ifs_context_switch_drops_snapshot = require_registers(
    "rse_rfi_invalid_ifs_context_switch_drops_snapshot", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(1, 5, 5, 0, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(32, 0x1111)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x100)),
        (0x90, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(),
         br_cond(0xa0, 0xa0)),
        (0x100, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x200, 0x00, nop_m(), alloc(33, 5, 5, 0, 0),
         nop_i()),
        (0x210, *movl_mlx(32, 0x2222)),
        (0x220, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x240, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0x250, 0x10, nop_m(), nop_i(),
         br_cond(0x250, 0x250)),
        (IA64_BREAK_VECTOR, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x200)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_m_gr_cr(0, 23), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x50, *movl_mlx(22, 0x240)),
        (IA64_BREAK_VECTOR + 0x60, 0x00, mov_m_gr_ar(0, 64),
         mov_b_gr(0, 22), nop_i()),
        (IA64_BREAK_VECTOR + 0x70, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x250,
        "exception": IA64_EXCP_NONE,
        "r8": 0x2222,
    }, entry=0x10)

test_rse_rfi_invalid_ifs_same_bspstore_keeps_guest_gr = require_registers(
    "rse_rfi_invalid_ifs_same_bspstore_keeps_guest_gr", [
        (0x10, *movl_mlx(2, 1 << 13)),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, alloc(1, 5, 5, 0, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(32, 0x1111)),
        (0x80, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x200, 0x00, nop_m(), adds(8, 0, 32),
         nop_i()),
        (0x210, 0x10, nop_m(), nop_i(),
         br_cond(0x210, 0x210)),
        (IA64_BREAK_VECTOR, *movl_mlx(32, 0x2222)),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, 0x200)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(0, 23),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x210,
        "exception": IA64_EXCP_NONE,
        "r8": 0x2222,
        "r32": 0x2222,
        "cfm_sof": 5,
        "cfm_sol": 5,
    }, entry=0x10)

test_rse_rfi_invalid_ifs_exact_iip_keeps_guest_gr = require_registers(
    "rse_rfi_invalid_ifs_exact_iip_keeps_guest_gr", [
        (0x10, *movl_mlx(2, HIGH_TR_BASE + 0x20000)),
        (0x20, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0x30, *movl_mlx(3, 0x100000)),
        (0x40, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x50, 0x10, mov_gr_psr_full(19), nop_i(),
         br_cond(0x50, 0x60)),
        (0x60, 0x00, alloc(1, 5, 5, 0, 0), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(32, 0x1111)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x100)),
        (0x100, 0x00, ld8(4, 2), adds(8, 0, 32),
         nop_i()),
        (0x110, 0x10, nop_m(), nop_i(),
         br_cond(0x110, 0x110)),
        (IA64_ALT_DTLB_VECTOR, 0x00, ssm(IA64_PSR_IC),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x10, 0x00, srlz_d(),
         nop_i(), nop_i()),
        (IA64_ALT_DTLB_VECTOR + 0x20, 0x00, break_m(0x43),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR, *movl_mlx(32, 0x2222)),
        (IA64_BREAK_VECTOR + 0x10,
         *movl_mlx(20, IA64_PSR_IC | IA64_PSR_DT | (1 << 41))),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(21, 0x100)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 16),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x00, mov_m_gr_cr(21, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(0, 23),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r8": 0x2222,
        "r32": 0x2222,
        "cfm_sof": 5,
        "cfm_sol": 5,
    }, entry=0x10)

test_rfi_unmatched_context_keeps_interruption_resources = require_registers(
    "rse_rfi_unmatched_context_keeps_guest_interruption_resources", [
        (0x10, *movl_mlx(3, 0x100008)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, *movl_mlx(2, 1 << 13)),
        (0x40, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x40, 0x60)),
        (0x60, 0x00, break_m(0x42), nop_i(), nop_i()),
        (0x200, 0x00, mov_m_cr_gr(8, 20), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(),
         br_cond(0x210, 0x210)),
        (IA64_BREAK_VECTOR, *movl_mlx(3, 0x200008)),
        (IA64_BREAK_VECTOR + 0x10, 0x00, mov_ar(3, 18),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x123456789abcdef0)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 20),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0x200)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(20, (1 << 63) | 1)),
        (IA64_BREAK_VECTOR + 0x70, 0x00, mov_m_gr_cr(20, 23),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x80, 0x00, mov_m_gr_cr(0, 16),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x90, 0x10, nop_m(), nop_i(), rfi_b()),
        (0x200000, 0x00, 0x0fedcba987654321, 0, 0),
    ], {
        "ip": 0x210,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r32": bundle_words(0x00, 0x0fedcba987654321, 0, 0)[0],
        "cfm_sof": 1,
    }, entry=0x10)

test_rfi_cross_region_context_ignores_stale_exception_frame = \
    require_registers(
        "rse_rfi_cross_region_context_ignores_stale_exception_frame", [
        (0x10, *movl_mlx(18, LOW_VECTOR_TR_PTE)),
        (0x20, *movl_mlx(20, HIGH_TR_BASE)),
        (0x30, *movl_mlx(7, KERNEL_TR_ITIR)),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(20, 20), adds(5, 5, 0), nop_i()),
        (0x60, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0x70, *movl_mlx(3, 0x100000)),
        (0x80, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x90, 0x00, nop_m(), alloc(1, 4, 4, 0, 0), nop_i()),
        (0xa0, *movl_mlx(2, IA64_PSR_IC)),
        (0xb0, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0xb0, 0xc0)),
        (0xc0, *movl_mlx(32, 0x1111222233334444)),
        (0xd0, 0x00, break_m(0x42), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR, *movl_mlx(20, 0x123456789abcdef0)),
        (IA64_BREAK_VECTOR + 0x10, 0x00,
         mov_m_gr_cr(20, 22), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, HIGH_TR_PSR)),
        (IA64_BREAK_VECTOR + 0x30, 0x00,
         mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, HIGH_TR_TARGET)),
        (IA64_BREAK_VECTOR + 0x50, 0x00,
         mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, *movl_mlx(20, 0)),
        (IA64_BREAK_VECTOR + 0x70, 0x00,
         mov_m_gr_cr(20, 23), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x80, 0x10,
         nop_m(), nop_i(), rfi_b()),
        (0x4008430, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x4008440, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x4008450, 0x00, mov_m_cr_gr(8, 22), nop_i(), nop_i()),
        (0x4008460, 0x10, nop_m(), nop_i(),
         br_cond(HIGH_TR_BASE + 0x8460, HIGH_TR_BASE + 0x8460)),
    ], {
        "ip": HIGH_TR_BASE + 0x8460,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
    }, entry=0x10)

test_rfi_backward_context_ignores_stale_exception_frame = require_registers(
    "rse_rfi_backward_context_ignores_stale_exception_frame", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, *movl_mlx(2, IA64_PSR_IC)),
        (0x40, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x40, 0x200)),
        (0x100, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x110, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x120, 0x00, mov_m_cr_gr(8, 22), nop_i(), nop_i()),
        (0x130, 0x10, nop_m(), nop_i(),
         br_cond(0x130, 0x130)),
        (0x200, 0x00, break_m(0x42), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR, *movl_mlx(20, 0x123456789abcdef0)),
        (IA64_BREAK_VECTOR + 0x10, 0x00,
         mov_m_gr_cr(20, 22), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x100)),
        (IA64_BREAK_VECTOR + 0x30, 0x00,
         mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(20, 0)),
        (IA64_BREAK_VECTOR + 0x50, 0x00,
         mov_m_gr_cr(20, 23), nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10,
         nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0x130,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
    }, entry=0x10)

test_rse_loadrs_clamps_stacked_grs = require_registers(
    "rse_loadrs_clamps_stacked_grs", [
        (0x10, *movl_mlx(18, 0x0010000004000661)),
        (0x20, *movl_mlx(19, HIGH_TR_PSR)),
        (0x30, *movl_mlx(20, HIGH_TR_TARGET)),
        (0x40, *movl_mlx(21, HIGH_TR_BASE)),
        (0x50, 0x00, adds(7, 0x68, 0), nop_i(),
         nop_i()),
        (0x60, 0x00, mov_m_gr_cr(7, 21), nop_i(),
         nop_i()),
        (0x70, 0x00, mov_m_gr_cr(21, 20), adds(5, 5, 0),
         nop_i()),
        (0x80, 0x00, itr_i(5, 18), nop_i(),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(19, 16), nop_i(),
         nop_i()),
        (0xa0, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0xb0, 0x10, mov_m_gr_cr(0, 23), nop_i(),
         rfi_b()),
        (0x4008430, *movl_mlx(3, 0x100000)),
        (0x4008440, 0x00, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x4008450, 0x00, nop_m(), alloc(2, 96, 0, 0, 0),
         nop_i()),
        (0x4008460, 0x00, nop_m(), alloc(2, 96, 0, 0, 0),
         nop_i()),
        (0x4008470, 0x00, nop_m(), nop_i(),
         flushrs_enc()),
        (0x4008480, 0x00, nop_m(), nop_i(),
         loadrs_enc()),
        (0x4008490, 0x00, mov_m_psr_gr(31), nop_i(),
         nop_i()),
        (0x40084a0, 0x10, nop_m(), nop_i(),
         br_cond(HIGH_TR_BASE + 0x84a0, HIGH_TR_BASE + 0x84a0)),
    ], {
        "ip": HIGH_TR_BASE + 0x84a0,
        "exception": IA64_EXCP_NONE,
        # mov r=psr does not return PSR.bn (SDM Vol 2 3.3.2).
        "r31": HIGH_TR_PSR & ~(1 << 44),
    }, entry=0x10)

test_rse_loadrs_sets_tear_point = require_registers(
    "rse_loadrs_sets_tear_point", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(32, 0x1111)),
        (0x50, *movl_mlx(33, 0x2222)),
        (0x60, *movl_mlx(34, 0x3333)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x100, 0x00, alloc(2, 0, 0, 0, 0), nop_i(),
         nop_i()),
        (0x110, *movl_mlx(3, 8 << 16)),
        (0x120, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0x130, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0x140, 0x00, mov_m_ar_gr(8, 18), nop_i(),
         nop_i()),
        (0x150, *movl_mlx(3, 0x200000)),
        (0x160, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x170, 0x00, mov_m_ar_gr(9, 17), nop_i(),
         nop_i()),
        (0x180, 0x10, nop_m(), nop_i(),
         br_cond(0x180, 0x180)),
    ], {
        "ip": 0x180,
        "r8": 0x100010,
        "r9": 0x200008,
    }, entry=0x10)

# 98 words below a BSP at a 512-byte boundary hold 96 registers and two RNAT
# collections, all of the stacked registers.  One word more is an Illegal
# Operation fault, which leaves the RSE as it was (SDM Vol. 2 6.5.4).
def _loadrs_words(name, words, expected):
    return require_registers(name, [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, *movl_mlx(3, 0x100200)),
        (0x20, 0x00, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, (words * 8) << 16)),
        (0x40, 0x00, mov_m_gr_ar(3, 16), nop_i(), nop_i()),
        (0x50, 0x00, ssm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x60, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x70, 0x00, loadrs_enc(), nop_i(), nop_i()),
        (0x80, 0x00, mov_m_ar_gr(8, 18), nop_i(), nop_i()),
        (0x90, 0x00, mov_m_ar_gr(9, 17), nop_i(), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0xa0)),
        (IA64_GENERAL_VECTOR, 0x00, mov_m_ar_gr(8, 18), nop_i(), nop_i()),
        (IA64_GENERAL_VECTOR + 0x10, 0x00, mov_m_ar_gr(9, 17), nop_i(),
         nop_i()),
        (IA64_GENERAL_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_GENERAL_VECTOR + 0x20, IA64_GENERAL_VECTOR + 0x20)),
    ], {"r9": 0x100200, **expected}, entry=0x800)


test_rse_loadrs_fills_the_physical_file = _loadrs_words(
    "rse_loadrs_fills_the_physical_file", 98,
    {"ip": 0xa0, "exception": IA64_EXCP_NONE, "r8": 0x100200 - 98 * 8})

test_rse_loadrs_past_the_physical_file_is_illegal = _loadrs_words(
    "rse_loadrs_past_the_physical_file_is_illegal", 99,
    {"ip": IA64_GENERAL_VECTOR + 0x20, "fault_code": IA64_EXCP_ILLEGAL,
     "fault_ip": 0x70, "r8": 0x100200})

test_rse_loadrs_preserves_clean_partial_rnat_collection = require_registers(
    "rse_loadrs_preserves_clean_partial_rnat_collection", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, *movl_mlx(3, 0x1001d8)),
        (0x20, *movl_mlx(4, 0xe000000012345678)),
        (0x30, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(3, 0x1001f8)),
        (0x50, 0x00, st8(3, 0), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(3, 0x100220)),
        (0x70, 0x00, mov_m_gr_ar(3, 18), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(4, 1 << 59)),
        (0x90, 0x00, mov_m_gr_ar(4, 19), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(3, 64 << 16)),
        (0xb0, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0xc0, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0xd0, *movl_mlx(3, 16 | (16 << 7))),
        (0xe0, 0x00, mov_m_gr_ar(3, 64), nop_i(),
         nop_i()),
        (0xf0, *movl_mlx(3, 0x120)),
        (0x100, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 3)),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x120, 0x00, nop_m(), nop_i(), nop_i()),
        (0x130, 0x00, nop_m(), nop_i(), nop_i()),
        (0x140, 0x00, nop_m(), adds(10, 0, 40),
         nop_i()),
        (0x150, 0x10, nop_m(), nop_i(),
         br_cond(0x150, 0x150)),
    ], {
        "ip": 0x150,
        "exception": IA64_EXCP_NONE,
        "r10": 0xe000000012345678,
        "r40_nat": 0,
        "cfm_sof": 16,
        "cfm_sol": 16,
    }, entry=0x800)

# Mandatory loads after loadrs take NaT bits for slots whose collection
# word was never read from the AR.RNAT contents software established
# before loadrs: the register at 0x100120 (collection bit 36) picks up
# the bit deliberately planted in AR.RNAT.  loadrs preserves RNAT (SDM
# Vol.2 6.5.4 leaves it undefined; the Itanium processor preserves it,
# and Windows' KiFlushRse depends on the accumulation surviving).
test_rse_loadrs_reloads_same_collection_rnat = require_registers(
    "rse_loadrs_reloads_same_collection_rnat", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, *movl_mlx(3, 0x100120)),
        (0x20, *movl_mlx(4, 0xe000000087654321)),
        (0x30, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(3, 0x1001f8)),
        (0x50, 0x00, st8(3, 0), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(3, 0x100188)),
        (0x70, 0x00, mov_m_gr_ar(3, 18), nop_i(),
         nop_i()),
        (0x80, *movl_mlx(4, 1 << 36)),
        (0x90, 0x00, mov_m_gr_ar(4, 19), nop_i(),
         nop_i()),
        (0xa0, *movl_mlx(3, 64 << 16)),
        (0xb0, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0xc0, 0x00, loadrs_enc(), nop_i(),
         nop_i()),
        (0xd0, *movl_mlx(3, 16 | (16 << 7))),
        (0xe0, 0x00, mov_m_gr_ar(3, 64), nop_i(),
         nop_i()),
        (0xf0, *movl_mlx(3, 0x120)),
        (0x100, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 3)),
        (0x110, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x120, 0x00, nop_m(), nop_i(), nop_i()),
        (0x130, 0x00, nop_m(), nop_i(), nop_i()),
        (0x140, 0x00, nop_m(), adds(10, 0, 35),
         nop_i()),
        (0x150, 0x10, nop_m(), nop_i(),
         br_cond(0x150, 0x150)),
    ], {
        "ip": 0x150,
        "exception": IA64_EXCP_NONE,
        "r10": 0xe000000087654321,
        "r35_nat": 1,
        "cfm_sof": 16,
        "cfm_sol": 16,
    }, entry=0x800)

test_rse_return_growth_keeps_dirty_bsp_distance = require_registers(
    "rse_return_growth_keeps_dirty_bsp_distance", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 57, 6, 0, 0), nop_i(),
         nop_i()),
        (0x40, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x50, *movl_mlx(3, 0x307)),
        (0x60, 0x00, mov_m_gr_ar(3, 64), nop_i(),
         nop_i()),
        (0x70, *movl_mlx(3, 0xa0)),
        (0x80, 0x09, nop_m(), nop_m(),
         mov_b_gr(0, 3)),
        (0x90, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0xa0, *movl_mlx(3, 0x200000)),
        (0xb0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0xc0, 0x00, mov_m_ar_gr(8, 17), nop_i(),
         nop_i()),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
    ], {
        "ip": 0xd0,
        "r8": 0x200198,
        "cfm_sof": 7,
        "cfm_sol": 6,
    }, entry=0x10)

test_rse_bspstore_write_rebases_dirty_partition = require_registers(
    "rse_bspstore_write_rebases_dirty_partition", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(32, 0x1111)),
        (0x50, *movl_mlx(33, 0x2222)),
        (0x60, *movl_mlx(34, 0x3333)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x100)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        (0x100, *movl_mlx(3, 0x200000)),
        (0x110, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x120, 0x00, flushrs_enc(), nop_i(),
         nop_i()),
        (0x130, *movl_mlx(3, 0x200000)),
        (0x140, 0x00, ld8(8, 3), nop_i(),
         nop_i()),
        (0x150, 0x00, nop_m(), adds(3, 8, 3),
         nop_i()),
        (0x160, 0x00, ld8(9, 3), nop_i(),
         nop_i()),
        (0x170, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x80,
        "r8": 0x1111,
        "r9": 0x2222,
    }, entry=0x10)

test_rse_bspstore_rebase_preserves_dirty_cover_prefix = require_registers(
    "rse_bspstore_rebase_preserves_dirty_cover_prefix", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, nop_m(), alloc(2, 8, 0, 0, 0),
         nop_i()),
        (0x40, *movl_mlx(32, 0x1111222233334444)),
        (0x50, *movl_mlx(33, 0x2222333344445555)),
        (0x60, *movl_mlx(34, 0x3333444455556666)),
        (0x70, *movl_mlx(35, 0x4444555566667777)),
        (0x80, *movl_mlx(36, 0x5555666677778888)),
        (0x90, *movl_mlx(37, 0x6666777788889999)),
        (0xa0, *movl_mlx(38, 0x777788889999aaaa)),
        (0xb0, *movl_mlx(39, 0x88889999aaaabbbb)),
        (0xc0, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0xd0, *movl_mlx(3, 0x3000e8)),
        (0xe0, *movl_mlx(4, 0xaaaabbbbccccdddd)),
        (0xf0, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0x100, *movl_mlx(3, 0x3000f0)),
        (0x110, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0x120, *movl_mlx(3, 0x3000f8)),
        (0x130, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0x140, 0x00, mov_m_gr_cr(0, 16), nop_i(),
         nop_i()),
        (0x150, *movl_mlx(20, 0x200)),
        (0x160, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x170, *movl_mlx(20, (1 << 63) | 5)),
        (0x180, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (0x190, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x200, 0x18, nop_m(), nop_m(),
         cover_b()),
        (0x210, *movl_mlx(3, 0x300100)),
        (0x220, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x230, 0x00, mov_m_gr_cr(0, 16), nop_i(),
         nop_i()),
        (0x240, *movl_mlx(20, 0x300)),
        (0x250, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (0x260, *movl_mlx(20, (1 << 63) | 8)),
        (0x270, 0x00, mov_m_gr_cr(20, 23), nop_i(),
         nop_i()),
        (0x280, 0x10, nop_m(), nop_i(),
         rfi_b()),
        (0x300, 0x00, nop_m(), adds(8, 0, 32),
         adds(9, 0, 33)),
        (0x310, 0x00, nop_m(), adds(10, 0, 34),
         adds(11, 0, 35)),
        (0x320, 0x00, nop_m(), adds(12, 0, 36),
         adds(13, 0, 37)),
        (0x330, 0x00, nop_m(), adds(14, 0, 38),
         adds(15, 0, 39)),
        (0x340, 0x10, nop_m(), nop_i(),
         br_cond(0x340, 0x340)),
    ], {
        "ip": 0x340,
        "exception": IA64_EXCP_NONE,
        "r8": 0x1111222233334444,
        "r9": 0x2222333344445555,
        "r10": 0x3333444455556666,
        "r11": 0x4444555566667777,
        "r12": 0x5555666677778888,
        "r13": 0x6666777788889999,
        "r14": 0x777788889999aaaa,
        "r15": 0x88889999aaaabbbb,
        "cfm_sof": 8,
        "cfm_sol": 0,
    }, entry=0x10)

test_rse_bspstore_rebase_writes_no_memory = require_registers(
    "rse_bspstore_rebase_writes_no_memory", [
        (0x10, *movl_mlx(3, 0x2001f8)),
        (0x20, *movl_mlx(4, 1 << 57)),
        (0x30, 0x00, st8(3, 4), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(3, 0x1001a8)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, 0x00, nop_m(), alloc(39, 14, 10, 0, 0),
         nop_i()),
        (0x70, *movl_mlx(36, 0x123456789abcdef0)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_call(0, 0x80, 0x100)),
        (0x100, *movl_mlx(3, 0x2001a8)),
        (0x110, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x120, *movl_mlx(3, 0x2001f8)),
        (0x130, 0x00, ld8(8, 3), nop_i(),
         nop_i()),
        (0x140, *movl_mlx(3, 0x2001c8)),
        (0x150, 0x00, ld8(9, 3), nop_i(),
         nop_i()),
        (0x160, 0x10, nop_m(), nop_i(),
         br_cond(0x160, 0x160)),
    ], {
        "ip": 0x160,
        "exception": IA64_EXCP_NONE,
        "r8": 1 << 57,
        "r9": 0,
        "cfm_sof": 4,
        "cfm_sol": 0,
    }, entry=0x10)

test_rse_br_ret_fill_ignores_rsc_mode = require_registers(
    "rse_br_ret_fill_ignores_rsc_mode", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc(1, 5, 3, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(32, 0x1111)),
        (0x50, 0x10, nop_m(), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, mov_m_imm_ar(16, 0), nop_i(), nop_i()),
        (0x70, 0x00, mov_m_ar_gr(8, 18), nop_i(), nop_i()),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        (0x100, 0x00, alloc(2, 0, 0, 0, 0), nop_i(), nop_i()),
        (0x110, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0x120, *movl_mlx(3, 3)),
        (0x130, 0x00, mov_m_gr_ar(3, 16), nop_i(),
         nop_i()),
        (0x140, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": 0x80,
        "r8": 0x100000,
    }, entry=0x10)

test_gcc_alloc_and_ar_lc = require_registers("gcc_alloc_and_ar_lc", [
    (0x10, 0x00, alloc_m(63, 42, 34, 0, 0), adds(8, 5, 0),
     nop_i()),
    (0x20, 0x02, nop_m(), mov_lc_gr(8),
     mov_ar_lc(9)),
    (0x30, 0x10, nop_m(), nop_i(),
     br_cond(0x30, 0x30)),
], {"ip": 0x30, "r8": 5, "r9": 5}, entry=0x10)

test_rse_call_invalidates_stacked_alat = require_registers(
    "rse_call_invalidates_stacked_alat", [
        (0x10, 0x00, addl(3, 0x100, 0), alloc(35, 5, 3, 0, 0),
         nop_i()),
        (0x20, 0x00, ld8_a(36, 3), nop_i(),
         nop_i()),
        (0x30, *movl_mlx(36, 0x55)),
        (0x40, 0x10, nop_m(), nop_i(),
         br_call(0, 0x40, 0x80)),
        (0x50, 0x00, ld8_c_nc(36, 3), nop_i(),
         nop_i()),
        (0x60, 0x10, nop_m(), nop_i(),
         br_cond(0x60, 0x60)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x100, 0x00, 0x123456789abcdef0, 0,
         0),
    ], {"ip": 0x60, "r36": CHECK_LOAD_DATA}, entry=0x10)

test_cover_b_ignored_fields_decode = require_registers(
    "cover_b_ignored_fields_decode", [
        (0x10, 0x00, nop_m(), alloc(5, 8, 4, 0, 0), nop_i()),
        (0x20, 0x18, nop_m(), nop_m(),
         cover_b_ignored_fields(qp=1)),
        (0x30, 0x10, nop_m(), nop_i(),
         br_cond(0x30, 0x30)),
    ], {
        "ip": 0x30,
        "exception": IA64_EXCP_NONE,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x10)


def test_rse_small_kernel_frame_preserves_counter_across_spill_calls(qemu):
    bundles = [
        # The caller supplies 19 output registers.  Its thirteenth output is
        # the callee's r44, matching the page-table counter pointer in the
        # failing SOF=21/SOL=19 kernel frame.
        (0x10, *movl_mlx(2, 0x1001e8)),
        (0x20, 0x00, mov_ar(2, 18), nop_i(), nop_i()),
        (0x30, *movl_mlx(3, 0x8000)),
        (0x40, 0x00, st2(3, 0), nop_i(), nop_i()),
        (0x50, 0x00, nop_m(), alloc(2, 21, 2, 0, 0), nop_i()),
        (0x60, *movl_mlx(46, 0x8000)),
        (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, 0x100)),

        # alloc r49=ar.pfs,19,0,2,0 encodes SOF=21/SOL=19.
        (0x100, 0x00, nop_m(), alloc(49, 21, 19, 0, 0), nop_i()),
        (0x110, 0x00, nop_m(), adds(47, 0, 0), nop_i()),
    ]
    cursor = 0x120
    for _ in range(13):
        bundles.extend([
            # Preserve the checked-load/add/store grouping used by the
            # kernel, then call through a frame large enough to evict and
            # reload the small caller's stacked registers.
            (cursor, 0x03, ld2_sa(29, 44), nop_i(), nop_i()),
            (cursor + 0x10, 0x01, nop_m(), nop_i(), nop_i()),
            (cursor + 0x20, 0x01, nop_m(), nop_i(), nop_i()),
            (cursor + 0x30, 0x00, ld2_c_clr(29, 44),
             adds(31, 1, 29), addl(52, 2, 0)),
            (cursor + 0x40, 0x0b, adds(47, 1, 47), st2(44, 31),
             nop_i()),
            (cursor + 0x50, 0x10, nop_m(), nop_i(),
             br_call(0, cursor + 0x50, 0x4000)),
        ])
        cursor += 0x60

    terminal_ip = cursor + 0x10
    bundles.extend([
        (cursor, 0x00, ld2(8, 44), adds(9, 0, 44), adds(10, 0, 47)),
        (terminal_ip, 0x10, nop_m(), nop_i(),
         br_cond(terminal_ip, terminal_ip)),

        (0x4000, 0x00, nop_m(), alloc(36, 96, 88, 0, 0), nop_i()),
        (0x4010, *movl_mlx(127, 0x8877665544332211)),
        (0x4020, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0x4030, 0x00, mov_m_gr_ar(36, 64), nop_i(), nop_i()),
        (0x4040, 0x10, nop_m(), nop_i(), br_ret(0)),
    ])

    run_program(qemu, bundles, entry=0x10, terminal_ip=terminal_ip,
                timeout=5.0, alat=None, smp="4", expected={
                    "exception": IA64_EXCP_NONE,
                    "r8": 13,
                    "r9": 0x8000,
                    "r10": 13,
                    "cfm_sof": 21,
                    "cfm_sol": 19,
                }, name=(
                    "rse_small_kernel_frame_preserves_counter_across_"
                    "spill_calls"))


def test_rse_seventy_output_handoff_preserves_kernel_locals(qemu):
    sentinels = {
        53: 0x1111111111111153,
        54: 0x2222222222222254,
        55: 0x3333333333333355,
        76: 0x4444444444444476,
        91: 0x5555555555555591,
        98: 0x6666666666666698,
    }
    result = run_program(qemu, [
        # Start beside an RNAT collection boundary and shift BOF so both the
        # 70-register handoff and the nested frame wrap the physical stack.
        (0x10, *movl_mlx(2, 0x1001e8)),
        (0x20, 0x00, mov_ar(2, 18), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), alloc(40, 45, 41, 0, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x100)),

        # A 96-register caller with SOL=26 passes 70 output registers.  The
        # selected output positions become the same r53/r54/r55/r76/r91/r98
        # inputs used by the page-table mapping helper in the crash image.
        (0x100, 0x00, nop_m(), alloc(41, 96, 26, 0, 0), nop_i()),
        (0x110, *movl_mlx(79, sentinels[53])),
        (0x120, *movl_mlx(80, sentinels[54])),
        (0x130, *movl_mlx(81, sentinels[55])),
        (0x140, *movl_mlx(102, sentinels[76])),
        (0x150, *movl_mlx(117, sentinels[91])),
        (0x160, *movl_mlx(124, sentinels[98])),
        (0x170, 0x10, nop_m(), nop_i(), br_call(0, 0x170, 0x300)),

        # Match the kernel frame (SOF=73, SOL=70), then force a wide nested
        # frame to spill and reload across the RNAT boundary before checking
        # the inherited values.
        (0x300, 0x00, nop_m(), alloc(100, 73, 70, 0, 0), nop_i()),
        (0x310, 0x10, nop_m(), nop_i(), br_call(0, 0x310, 0x500)),
        (0x320, 0x00, nop_m(), adds(8, 0, 53), adds(9, 0, 54)),
        (0x330, 0x00, nop_m(), adds(10, 0, 55), adds(11, 0, 76)),
        (0x340, 0x00, nop_m(), adds(14, 0, 91), adds(15, 0, 98)),
        (0x350, 0x10, nop_m(), nop_i(), br_cond(0x350, 0x350)),

        (0x500, 0x00, nop_m(), alloc(36, 96, 88, 0, 0), nop_i()),
        (0x510, 0x00, mov_m_gr_ar(36, 64), nop_i(), nop_i()),
        (0x520, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], entry=0x10, terminal_ip=0x350, timeout=8.0)
    state = result.state
    observed = {
        53: state.gr[8],
        54: state.gr[9],
        55: state.gr[10],
        76: state.gr[11],
        91: state.gr[14],
        98: state.gr[15],
    }
    if (state.ip != 0x350 or
        state.exception != IA64_EXCP_NONE or
        observed != sentinels or
        state.cfm.get("sof") != 73 or
        state.cfm.get("sol") != 70):
        raise RuntimeError(
            "rse_seventy_output_handoff_preserves_kernel_locals failed: "
            f"locals={observed!r} expected={sentinels!r} "
            f"sof={state.cfm.get('sof')!r} sol={state.cfm.get('sol')!r} "
            f"ip={state.ip!r} exception={state.exception!r}\n"
            f"{result.register_output}")

test_cover_rfi_rebases_rotating_floating_registers = require_registers(
    "cover_rfi_rebases_rotating_floating_registers", [
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, *movl_mlx(3, 0x12345678)),
        (0x30, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x40, 0x01, setf_sig(32, 3), mov_i_imm_ar(66, 1), nop_i()),
        (0x50, 0x13, nop_m(), nop_b(), br_ctop_many(0x50, 0x50)),
        (0x60, 0x00, nop_m(), nop_i(), nop_i()),
        (0x70, 0x00, break_m(0x42), nop_i(), nop_i()),
        (0x80, 0x00, nop_m(), nop_i(), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x90)),
        (IA64_BREAK_VECTOR, 0x10, nop_m(), nop_i(), cover_b()),
        (IA64_BREAK_VECTOR + 0x10, 0x00, nop_m(), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x80)),
        (IA64_BREAK_VECTOR + 0x30, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x40, 0x10, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0x90,
        "exception": IA64_EXCP_NONE,
        "f33": ExpectedFP(0x12345678, 0x1003e),
        "cfm_rrb_fr": 95,
    }, entry=0x10)

test_cover_rfi_rebases_rotating_general_registers = require_registers(
    "cover_rfi_rebases_rotating_general_registers", [
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, *movl_mlx(3, 0x123456789abcdef0)),
        (0x30, 0x00, alloc(4, 32, 2, 4, 0), nop_i(), nop_i()),
        (0x40, 0x00, mov_gr_psr_full(2), nop_i(), nop_i()),
        (0x50, 0x00, nop_m(), adds(32, 0, 3), mov_i_imm_ar(66, 1)),
        (0x60, 0x13, nop_m(), nop_b(), br_ctop_many(0x60, 0x60)),
        (0x70, 0x00, nop_m(), adds(8, 0, 33), nop_i()),
        (0x80, 0x00, break_m(0x42), nop_i(), nop_i()),
        (0x90, 0x00, nop_m(), adds(9, 0, 33), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0xa0)),
        (IA64_BREAK_VECTOR, 0x10, nop_m(), nop_i(), cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(20, 0x90)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_cr(20, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(), rfi_b()),
    ], {
        "ip": 0xa0,
        "exception": IA64_EXCP_NONE,
        "r8": 0x123456789abcdef0,
        "r9": 0x123456789abcdef0,
        "cfm_rrb_gr": 31,
    }, entry=0x10)

# alloc growth takes each new register's value and NaT from its physical
# register.  r38 holds a NaT when the frame shrinks; the callee then writes
# 5 into the same physical register, so on return the virtual view above
# the frame still shows the stale NaT and value while the physical file
# holds no NaT.  Growing the frame again must show 5 without a NaT.
test_rse_alloc_growth_reads_physical_value_and_nat = require_registers(
    "rse_alloc_growth_reads_physical_value_and_nat", [
        (0x10, 0x00, nop_m(), alloc(2, 8, 8, 0, 0), nop_i()),
        (0x20, *movl_mlx(9, 0x300)),
        (0x30, 0x01, nop_m(), adds(10, -1, 0), nop_i()),
        (0x40, 0x01, mov_m_gr_ar(10, 36), nop_i(), nop_i()),
        (0x50, 0x01, ld8_fill_postinc(38, 9, 0), nop_i(), nop_i()),
        (0x60, 0x00, nop_m(), alloc(2, 4, 4, 0, 0), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, 0x200)),
        (0x80, 0x00, nop_m(), alloc(2, 8, 8, 0, 0), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(), br_cond(0x90, 0x90)),
        (0x200, 0x00, nop_m(), alloc(3, 4, 4, 0, 0), nop_i()),
        (0x210, 0x01, nop_m(), adds(34, 5, 0), nop_i()),
        (0x220, 0x11, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x90,
        "r38": 5,
        "r38_nat": 0,
    }, entry=0x10)

# br.call saves the caller's CFM, ar.ec and CPL in ar.pfs (SDM Vol 3 br.call):
# here a frame of 16 with 8 locals and one rotating group, ec 25, at CPL 3.
test_br_call_pfs_holds_cfm_ec_and_cpl = require_registers(
    "br_call_pfs_holds_cfm_ec_and_cpl", [
        (0x10, 0x00, rsm(IA64_PSR_IC), nop_i(), nop_i()),
        (0x20, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x30, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x40, 0x00, nop_m(), adds(31, 0x80, 0), nop_i()),
        *rfi_to_gr(0x50, 19, 31),
        (0x80, 0x01, alloc(2, 16, 8, 1, 0), nop_i(), nop_i()),
        (0x90, 0x01, mov_m_imm_ar(66, 25), nop_i(), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_call(6, 0xa0, 0x200)),
        (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
        (0x200, 0x01, mov_m_ar_gr(3, 64), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_cond(0x210, 0x210)),
    ], {
        "ip": 0x210,
        "r3": 16 | (8 << 7) | (1 << 14) | (25 << 52) | (3 << 62),
    }, entry=0x10)

# br.call moves BSP over the caller's locals and every NaT collection slot
# between them (SDM Vol 2 Table 6-2): 64 locals from slot 62 cross two.
test_br_call_bsp_crosses_two_nat_collections = require_registers(
    "br_call_bsp_crosses_two_nat_collections", [
        (0x10, *movl_mlx(3, 0x101f0)),
        (0x20, 0x01, mov_m_gr_ar(0, 16), nop_i(), nop_i()),
        (0x30, 0x01, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x40, 0x01, alloc(2, 64, 64, 0, 0), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_call(0, 0x50, 0x200)),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
        (0x200, 0x01, mov_m_ar_gr(4, 17), nop_i(), nop_i()),
        (0x210, 0x10, nop_m(), nop_i(), br_cond(0x210, 0x210)),
    ], {
        "ip": 0x210,
        "r4": 0x101f0 + (64 + 2) * 8,
    }, entry=0x10)

# A caller frame of 96 locals fills the physical file exactly; the call
# wraps the bottom of the next frame to the first physical register, and
# the return must bring back the caller's first and last register.
test_br_call_full_frame_wraps_and_returns = require_registers(
    "br_call_full_frame_wraps_and_returns", [
        (0x10, 0x01, alloc(2, 96, 96, 0, 0), nop_i(), nop_i()),
        (0x20, 0x01, adds(32, 0x111, 0), adds(127, 0x222, 0), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_call(0, 0x30, 0x200)),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
        (0x200, 0x01, alloc(3, 8, 8, 0, 0), nop_i(), nop_i()),
        (0x210, 0x01, adds(32, 0x55, 0), adds(39, 0x66, 0), nop_i()),
        (0x220, 0x01, mov_m_gr_ar(3, 64), nop_i(), nop_i()),
        (0x230, 0x11, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x40,
        "r32": 0x111,
        "r127": 0x222,
    }, entry=0x10)

# br.ctop keeps every rotating value in its physical register.  Over more
# rotations than the region holds, a value and a NaT written inside the loop
# and the clean values from before it must each reach their own
# backing-store slot and RNAT bit (SDM Vol.1 4.5.3, Vol.2 6.5).
test_rse_ctop_rotation_flushes_each_value_to_its_physical_slot = \
    require_registers(
        "rse_ctop_rotation_flushes_each_value_to_its_physical_slot", [
            (0x10, *movl_mlx(3, 0x100000)),
            (0x20, 0x01, mov_ar(3, 18), nop_i(), nop_i()),
            (0x30, 0x00, alloc(2, 12, 12, 1, 0), nop_i(), nop_i()),
            (0x40, *movl_mlx(9, 1 << 32)),
            (0x50, 0x01, mov_m_gr_ar(9, 36), addl(3, 0x300, 0), nop_i()),
            (0x60, 0x08, ld8_fill_postinc(35, 3, 0), nop_i(), nop_i()),
            (0x70, 0x00, adds(32, 0x320, 0), adds(33, 0x330, 0),
             adds(34, 0x340, 0)),
            (0x80, 0x01, adds(36, 0x360, 0), adds(37, 0x370, 0),
             adds(38, 0x380, 0)),
            # The call and return leave the whole frame clean.
            (0x90, 0x10, adds(39, 0x390, 0), nop_i(),
             br_call(0, 0x90, 0x400)),
            (0xa0, 0x01, adds(4, 0, 0), mov_i_imm_ar(65, 19),
             mov_i_imm_ar(66, 1)),
            # 20 rotations; iteration 3 writes physical r6, iteration 10
            # fills physical r0 with a NaT.
            (0xb0, 0x02, cmp_eq_imm(1, 2, 2, 4), cmp_eq_imm(5, 6, 9, 4),
             adds(32, 0x99, 0, qp=1)),
            (0xc0, 0x11, ld8_fill_postinc(33, 3, 0, qp=5), adds(4, 1, 4),
             br_ctop_many(0xc0, 0xb0)),
            (0xd0, 0x01, nop_m(), adds(8, 0, 34), adds(9, 0, 39)),
            (0xe0, 0x11, nop_m(), adds(13, 0, 36), cover_b()),
            (0xf0, 0x01, flushrs_enc(), nop_i(), nop_i()),
            (0x100, 0x01, mov_m_ar_gr(10, 19), addl(5, 0x100030, 0),
             addl(6, 0x100008, 0)),
            (0x110, 0x09, ld8(11, 5), ld8(12, 6), addl(7, 0x100010, 0)),
            (0x120, 0x01, ld8(14, 7), nop_i(), nop_i()),
            (0x130, 0x10, nop_m(), nop_i(), br_cond(0x130, 0x130)),
            (0x400, 0x11, nop_m(), nop_i(), br_ret(0)),
        ], {
            "ip": 0x130,
            "exception": IA64_EXCP_NONE,
            "r4": 20,
            "r8": 0x99,
            "r9_nat": 1,
            "r13_nat": 1,
            "r10": (1 << 3) | (1 << 0),
            "r11": 0x99,
            "r12": 0x330,
            "r14": 0x340,
        }, entry=0x10)

test_cover_rfi_restores_rotating_predicates_by_physical_number = \
    require_registers(
        "cover_rfi_restores_rotating_predicates_by_physical_number", [
            (0x10, *movl_mlx(2, IA64_PSR_IC)),
            (0x20, 0x00, mov_gr_psr_full(2), mov_i_imm_ar(66, 1),
             nop_i()),
            (0x30, 0x01, nop_m(), mov_pr_rot_imm(1 << 16), nop_i()),
            # One rotation leaves physical p16 set, but exposes it as the
            # logical p17 while CFM.rrb.pr is 47.
            (0x40, 0x13, nop_m(), nop_b(),
             br_ctop_many(0x40, 0x40)),
            (0x50, 0x00, nop_m(), mov_pr_gr(8), nop_i()),
            (0x60, 0x00, break_m(0x42), nop_i(), nop_i()),
            (0x70, 0x00, nop_m(), adds(9, 1, 9, qp=17),
             mov_pr_gr(11)),
            (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),

            # Linux saves PR before cover and restores it before rfi.  mov
            # r=pr and mov pr=r both address the physical PR file as though
            # RRB.PR were zero; cover/rfi rebase the logical view around it.
            (IA64_BREAK_VECTOR, 0x10, nop_m(), mov_pr_gr(31), cover_b()),
            (IA64_BREAK_VECTOR + 0x10, 0x00, nop_m(),
             adds(10, 1, 10, qp=16), mov_gr_pr(31, -2)),
            (IA64_BREAK_VECTOR + 0x20, *movl_mlx(20, 0x70)),
            (IA64_BREAK_VECTOR + 0x30, 0x00,
             mov_m_gr_cr(20, 19), nop_i(), nop_i()),
            (IA64_BREAK_VECTOR + 0x40, 0x10,
             nop_m(), nop_i(), rfi_b()),
        ], {
            "ip": 0x80,
            "exception": IA64_EXCP_NONE,
            "r8": (1 << 16) | 1,
            "r9": 1,
            "r10": 1,
            "r11": (1 << 16) | 1,
            "cfm_rrb_pr": 47,
        }, entry=0x10)

test_mov_pr_rot_with_nonzero_rrb_tracks_logical_predicates = \
    require_registers(
        "mov_pr_rot_with_nonzero_rrb_tracks_logical_predicates", [
            (0x10, *movl_mlx(2, IA64_PSR_IC)),
            (0x20, 0x00, mov_gr_psr_full(2), mov_i_imm_ar(66, 1),
             nop_i()),
            (0x30, 0x13, nop_m(), nop_b(), br_ctop_many(0x30, 0x30)),
            # Physical p16 is logical p17 while CFM.rrb.pr is 47.
            (0x40, 0x01, nop_m(), mov_pr_rot_imm(1 << 16), nop_i()),
            (0x50, 0x00, nop_m(), adds(8, 1, 8, qp=17),
             adds(9, 1, 9, qp=16)),
            (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
        ], {
            "ip": 0x60,
            "exception": IA64_EXCP_NONE,
            "r8": 1,
            "r9": 0,
            "cfm_rrb_pr": 47,
        }, entry=0x10)


def _pr_file_after_moves(rrb, writes):
    """Physical predicates after mov pr = r, mask writes (bit 0 stays 1)."""
    physical = 1
    for value, mask in writes:
        mask = mask & ~1 & ((1 << 64) - 1)
        physical = (physical & ~mask) | (value & mask)
    del rrb
    return physical | 1


def _pr_logical(physical, rrb, logical):
    """Logical predicate `logical` of physical file `physical`."""
    if logical < 16:
        return (physical >> logical) & 1
    return (physical >> (16 + (logical - 16 + rrb) % 48)) & 1


# mov pr = r, mask and mov r = pr address the physical predicates (as though
# CFM.rrb.pr were 0, SDM Vol 3 mov pr); qualifying predicates name the
# logical ones.  Five rotations leave CFM.rrb.pr at 43.  A full write, a
# write of static predicates only, and a write of p8-p15 and all rotating
# predicates, each read back with mov r = pr, and three rotating logical
# predicates observed through qualified adds.
MOV_PR_RRB_A = 0xa5a55a5af0f00f0f
MOV_PR_RRB_B = 0x123456789abcdef0
MOV_PR_RRB_C = 0x0ff0e1d2c3b4a596
MOV_PR_RRB = 43
MOV_PR_RRB_1 = _pr_file_after_moves(MOV_PR_RRB, [(MOV_PR_RRB_A, -1)])
MOV_PR_RRB_2 = _pr_file_after_moves(
    MOV_PR_RRB, [(MOV_PR_RRB_A, -1), (MOV_PR_RRB_B, 0xaa)])
MOV_PR_RRB_3 = _pr_file_after_moves(
    MOV_PR_RRB, [(MOV_PR_RRB_A, -1), (MOV_PR_RRB_B, 0xaa),
                 (MOV_PR_RRB_C, -256)])

test_mov_pr_partial_masks_with_nonzero_rrb = require_registers(
    "mov_pr_partial_masks_with_nonzero_rrb", [
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, 0x00, mov_gr_psr_full(2), mov_i_imm_ar(66, 1),
         mov_i_imm_ar(65, 4)),
        (0x30, 0x13, nop_m(), nop_b(), br_ctop_many(0x30, 0x30)),
        (0x40, *movl_mlx(3, MOV_PR_RRB_A)),
        (0x50, *movl_mlx(4, MOV_PR_RRB_B)),
        (0x60, *movl_mlx(5, MOV_PR_RRB_C)),
        (0x70, 0x00, nop_m(), mov_gr_pr(3, -1), nop_i()),
        (0x80, 0x00, nop_m(), mov_pr_gr(8), nop_i()),
        (0x90, 0x00, nop_m(), mov_gr_pr(4, 0xaa), nop_i()),
        (0xa0, 0x00, nop_m(), mov_pr_gr(9), nop_i()),
        (0xb0, 0x00, nop_m(), mov_gr_pr(5, -256), nop_i()),
        (0xc0, 0x00, nop_m(), mov_pr_gr(10), nop_i()),
        (0xd0, 0x00, nop_m(), adds(11, 1, 0, qp=16), adds(12, 1, 0, qp=40)),
        (0xe0, 0x00, nop_m(), adds(13, 1, 0, qp=63), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        "cfm_rrb_pr": MOV_PR_RRB,
        "r8": MOV_PR_RRB_1,
        "r9": MOV_PR_RRB_2,
        "r10": MOV_PR_RRB_3,
        "r11": _pr_logical(MOV_PR_RRB_3, MOV_PR_RRB, 16),
        "r12": _pr_logical(MOV_PR_RRB_3, MOV_PR_RRB, 40),
        "r13": _pr_logical(MOV_PR_RRB_3, MOV_PR_RRB, 63),
    }, entry=0x10)

# br.call and br.ret, and clrrrb.pr, change CFM.rrb.pr without rotating: the
# physical predicates keep their values under the new rename base.
test_br_call_ret_rebases_rotating_predicates = require_registers(
    "br_call_ret_rebases_rotating_predicates", [
        (0x10, 0x00, nop_m(), mov_i_imm_ar(66, 1), nop_i()),
        (0x20, 0x01, nop_m(), mov_pr_rot_imm(1 << 16), nop_i()),
        # Physical p16 is logical p17 while CFM.rrb.pr is 47.
        (0x30, 0x13, nop_m(), nop_b(), br_ctop_many(0x30, 0x30)),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x100)),
        (0x50, 0x00, nop_m(), adds(9, 1, 9, qp=17), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
        (0x100, 0x00, nop_m(), adds(10, 1, 10, qp=16), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r9": 1,
        "r10": 1,
        "cfm_rrb_pr": 47,
    }, entry=0x10)

test_clrrrb_pr_rebases_rotating_predicates = require_registers(
    "clrrrb_pr_rebases_rotating_predicates", [
        (0x10, 0x00, nop_m(), mov_i_imm_ar(66, 1), nop_i()),
        (0x20, 0x01, nop_m(), mov_pr_rot_imm(1 << 16), nop_i()),
        (0x30, 0x13, nop_m(), nop_b(), br_ctop_many(0x30, 0x30)),
        (0x40, 0x13, nop_m(), nop_b(), clrrrb_pr_b()),
        (0x50, 0x00, nop_m(), adds(10, 1, 10, qp=16), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
    ], {
        "ip": 0x60,
        "exception": IA64_EXCP_NONE,
        "r10": 1,
        "cfm_rrb_pr": 0,
    }, entry=0x10)

test_br_call_ret_rebases_rotating_floating_registers = require_registers(
    "br_call_ret_rebases_rotating_floating_registers", [
        (0x10, *movl_mlx(3, 0x12345678)),
        (0x20, 0x01, setf_sig(32, 3), mov_i_imm_ar(66, 1), nop_i()),
        (0x30, 0x13, nop_m(), nop_b(), br_ctop_many(0x30, 0x30)),
        (0x40, 0x00, nop_m(), nop_i(), nop_i()),
        (0x50, 0x10, nop_m(), nop_i(), br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), nop_i(), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "f33": ExpectedFP(0x12345678, 0x1003e),
        "cfm_rrb_fr": 95,
    }, entry=0x10)

test_clrrrb_rebases_rotating_floating_registers = require_registers(
    "clrrrb_rebases_rotating_floating_registers", [
        (0x10, *movl_mlx(3, 0x12345678)),
        (0x20, 0x01, setf_sig(32, 3), mov_i_imm_ar(66, 1), nop_i()),
        (0x30, 0x13, nop_m(), nop_b(), br_ctop_many(0x30, 0x30)),
        (0x40, 0x00, nop_m(), nop_i(), nop_i()),
        (0x50, 0x13, nop_m(), nop_b(), clrrrb_b()),
        (0x60, 0x00, nop_m(), nop_i(), nop_i()),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "f32": ExpectedFP(0x12345678, 0x1003e),
        "cfm_rrb_fr": 0,
    }, entry=0x10)

# A NaT in a register that br.ret takes out of the frame is forgotten, and one
# in the caller's frame stays.
test_br_ret_drops_nats_beyond_frame = require_registers(
    "br_ret_drops_nats_beyond_frame", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, 0x00, alloc_m(34, 3, 3, 0, 0), addl(3, 0x400, 0),
         addl(9, 1, 0)),
        (0x20, 0x01, mov_m_gr_ar(9, 36), addl(4, 0x400, 0), nop_i()),
        (0x30, 0x01, ld8_fill_postinc(33, 3, 0), nop_i(), nop_i()),
        (0x40, 0x11, nop_m(), nop_i(), br_call(0, 0x40, 0x100)),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
        (0x100, 0x01, alloc_m(32, 60, 60, 0, 0), nop_i(), nop_i()),
        (0x110, 0x01, ld8_fill_postinc(40, 4, 0), nop_i(), nop_i()),
        (0x120, 0x01, ld8_fill_postinc(80, 4, 0), nop_i(), nop_i()),
        (0x130, 0x11, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x50,
        "exception": IA64_EXCP_NONE,
        "r33_nat": 1,
        "r40_nat": 0,
        "r80_nat": 0,
    }, entry=0x800)

test_rse_rfi_selects_matching_outer_exception_frame = require_registers(
    "rse_rfi_selects_matching_outer_exception_frame", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, *movl_mlx(2, IA64_PSR_IC)),
        (0x20, *movl_mlx(3, 0x100000)),
        (0x30, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(1, 0x123456789abcdef0)),
        (0x50, 0x10, mov_gr_psr_full(2), nop_i(),
         br_call(0, 0x50, 0x100)),
        (0x60, 0x00, nop_m(), adds(9, 0, 1),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_cond(0x70, 0x70)),
        (0x100, 0x00, nop_m(), alloc(33, 4, 3, 0, 0),
         nop_i()),
        (0x110, 0x00, nop_m(), mov_gr_b(32, 0),
         adds(34, 0, 1)),
        (0x120, 0x00, break_m(0x42), nop_i(),
         nop_i()),
        (0x130, 0x00, nop_m(), adds(1, 0, 34),
         adds(8, 0, 34)),
        (0x140, 0x00, nop_m(), mov_m_ar_gr(33, 64),
         mov_b_gr(0, 32)),
        (0x150, 0x10, nop_m(), nop_i(), br_ret(0)),
        (IA64_BREAK_VECTOR, 0x08, nop_m(), cmp4_eq_imm(1, 2, 0, 6),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x10,
                 IA64_BREAK_VECTOR + 0x30, qp=1)),
        (IA64_BREAK_VECTOR + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x20,
                 IA64_BREAK_VECTOR + 0x90, qp=2)),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
         cover_b()),
        (IA64_BREAK_VECTOR + 0x40, *movl_mlx(3, 0x200000)),
        (IA64_BREAK_VECTOR + 0x50, 0x00, mov_ar(3, 18), adds(6, 1, 0),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x60, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(IA64_BREAK_VECTOR + 0x60, IA64_BREAK_VECTOR + 0x70)),
        (IA64_BREAK_VECTOR + 0x70, 0x00, break_m(0x43), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x90, 0x00, nop_m(), alloc(34, 4, 3, 0, 0),
         nop_i()),
        (IA64_BREAK_VECTOR + 0xa0, *movl_mlx(34, 0x0badf00ddeadbeef)),
        (IA64_BREAK_VECTOR + 0xb0, *movl_mlx(3, 0x100000)),
        (IA64_BREAK_VECTOR + 0xc0, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0xd0, *movl_mlx(20, IA64_PSR_IC)),
        (IA64_BREAK_VECTOR + 0xe0, 0x00, mov_m_gr_cr(20, 16),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0xf0, *movl_mlx(20, 0x130)),
        (IA64_BREAK_VECTOR + 0x100, 0x00, mov_m_gr_cr(20, 19),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x110,
         *movl_mlx(20, (1 << 63) | 4 | (3 << 7))),
        (IA64_BREAK_VECTOR + 0x120, 0x00, mov_m_gr_cr(20, 23),
         nop_i(), nop_i()),
        (IA64_BREAK_VECTOR + 0x130, 0x10, nop_m(), nop_i(),
         rfi_b()),
    ], {
        "ip": 0x70,
        "exception": IA64_EXCP_NONE,
        "r1": 0x123456789abcdef0,
        "r8": 0x123456789abcdef0,
        "r9": 0x123456789abcdef0,
        "r10": 0,
        "cfm_sof": 0,
        "cfm_sol": 0,
    }, entry=0x800)

test_cover_requires_group_stop = require_exception(
    "cover_requires_group_stop", [
        (0x10, 0x18, nop_m(), nop_m(), int(cover_b())),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10)

test_alloc_requires_group_start = require_exception(
    "alloc_requires_group_start", [
        (0x10, 0x00, nop_m(), nop_i(), nop_i()),
        (0x20, 0x00, alloc_m(1, 1, 0, 0, 0), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x20)

test_mov_bspstore_rsc_mode_precedes_source_nat = require_exception(
    "mov_bspstore_rsc_mode_precedes_source_nat", [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0), nop_i()),
        (0x20, 0x08, ld8_fill_postinc(16, 6, 0), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_imm_ar(16, 1), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_ar(16, 18), nop_i(), nop_i()),
        (0x200, 0x00, 0, 0, 0),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x40)

test_mov_rnat_rsc_mode_precedes_source_nat = require_exception(
    "mov_rnat_rsc_mode_precedes_source_nat", [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0), nop_i()),
        (0x20, 0x08, ld8_fill_postinc(16, 6, 0), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_imm_ar(16, 1), nop_i(), nop_i()),
        (0x40, 0x00, mov_m_gr_ar(16, 19), nop_i(), nop_i()),
        (0x200, 0x00, 0, 0, 0),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x40)

# Reads of RNAT and BSPSTORE fault as their writes do.
test_mov_from_rnat_rsc_mode_illegal = require_exception(
    "mov_from_rnat_rsc_mode_illegal", [
        (0x10, 0x00, mov_m_ar_gr(5, 19), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_imm_ar(16, 3), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_ar_gr(6, 19), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x30)

test_mov_from_bspstore_rsc_mode_illegal = require_exception(
    "mov_from_bspstore_rsc_mode_illegal", [
        (0x10, 0x00, mov_m_ar_gr(5, 18), nop_i(), nop_i()),
        (0x20, 0x00, mov_m_imm_ar(16, 1), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_ar_gr(6, 18), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x30)

test_loadrs_rejects_nonzero_rsc_mode = require_exception(
    "loadrs_rejects_nonzero_rsc_mode", [
        (0x10, 0x01, nop_m(), adds(3, 1, 0), nop_i()),
        (0x20, 0x03, mov_m_gr_ar(3, 16), nop_i(), nop_i()),
        (0x30, 0x01, loadrs_enc(), nop_i(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x30)

test_rsc_reserved_field_fault = require_exception(
    "rsc_reserved_field_fault", [
        (0x10, *movl_mlx(3, 1 << 63)),
        (0x20, 0x00, mov_m_gr_ar(3, 16), nop_i(), nop_i()),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x20)

test_stacked_gr_destination_out_of_frame = require_exception(
    "stacked_gr_destination_out_of_frame", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, 0x00, nop_m(), adds(32, 1, 0), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, entry=0x800)

test_predicated_off_stacked_gr_destination_does_not_fault = require_registers(
    "predicated_off_stacked_gr_destination_does_not_fault", [
        (0x10, 0x00, nop_m(), adds(32, 1, 0, qp=1), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_cond(0x20, 0x20)),
    ], {
        "ip": 0x20,
        "exception": IA64_EXCP_NONE,
        "r32": 0,
    }, entry=0x10)

test_postincrement_base_out_of_frame = require_exception(
    "postincrement_base_out_of_frame", [
        *_empty_frame_prologue(0x800, 0x10),
        (0x10, 0x08, lfetch_postinc(32, 8), nop_m(), nop_i()),
    ], IA64_EXCP_ILLEGAL, fault_ip=0x10, entry=0x800)

test_br_ia_bspstore_mismatch_illegal = require_exception(
    "br_ia_bspstore_mismatch_illegal", [
        (0x10, 0x00, alloc_m(2, 8, 4, 0, 0), nop_i(),
         nop_i()),
        (0x20, 0x10, nop_m(), nop_i(),
         br_call(0, 0x20, 0x40)),
        (0x40, 0x10, nop_m(), nop_i(),
         br_indirect(7, btype=1)),
    ],
    IA64_EXCP_ILLEGAL,
    fault_ip=0x40,
)

test_br_ctop_strcpy_pipeline_survives_cover_rfi = require_registers(
    "br_ctop_strcpy_pipeline_survives_cover_rfi", [
        *dtr_setup_bundles(0x10, HIGH_TR_BASE, 0x400000),
        (0x70, *movl_mlx(20, HIGH_TR_BASE + 0x8000)),
        (0x80, *movl_mlx(19, HIGH_TR_BASE + 0xc000)),
        (0x90, *movl_mlx(21, HIGH_TR_BASE + 0xc000 + 1000)),
        (0xa0, *movl_mlx(5, -1)),
        (0xb0, *movl_mlx(17, (1 << 13) | (1 << 17) | (1 << 44))),
        (0xc0, 0x08, mov_gr_psr_full(17), srlz_d(), nop_i()),
        (0xd0, 0x00, alloc(2, 32, 2, 4, 0), mov_lc_gr(5), nop_i()),
        (0xe0, 0x00, nop_m(), mov_pr_rot_imm(0x10000), nop_i()),
        (0xf0, 0x00, ld8_s_postinc(32, 20, 8, qp=16),
         chk_s_i(34, 0xf0, 0x250, qp=18), nop_i()),
        (0x100, 0x02, adds(31, 0, 34, qp=18),
         czx1_r(24, 34, qp=18), cmp_eq_imm(0, 7, 8, 24, qp=18)),
        (0x110, 0x00, nop_m(), adds(30, 1, 30),
         cmp4_eq_imm(6, 0, 129, 30)),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x200, qp=6)),
        (0x130, 0x10, nop_m(), nop_i(), br_cond(0x130, 0x160, qp=7)),
        (0x140, 0x11, st8_postinc(19, 34, 8, qp=18), nop_i(),
         br_ctop_few(0x140, 0xf0)),
        (0x160, 0x00, ld8_postinc(9, 21, 8), nop_i(), nop_i()),
        (0x170, 0x00, ld8(10, 21), adds(8, 0, 19), nop_i()),
        (0x180, 0x10, nop_m(), nop_i(), br_cond(0x180, 0x180)),
        (0x200, 0x00, break_m(0x42), nop_i(), nop_i()),
        (0x250, 0x10, nop_m(), nop_i(), br_cond(0x250, 0x250)),
        (IA64_BREAK_VECTOR, 0x10, nop_m(), nop_i(), cover_b()),
        (IA64_BREAK_VECTOR + 0x10, *movl_mlx(14, 0x130)),
        (IA64_BREAK_VECTOR + 0x20, 0x00, mov_m_gr_cr(14, 19), nop_i(),
         nop_i()),
        (IA64_BREAK_VECTOR + 0x30, 0x10, nop_m(), nop_i(), rfi_b()),
        *(raw_bundle(0x408000 + i * 8, _strcpy_pipeline_data[i],
                     _strcpy_pipeline_data[i + 1])
          for i in range(0, len(_strcpy_pipeline_data), 2)),
    ], {"exception": IA64_EXCP_NONE, "ip": 0x180,
        "r8": HIGH_TR_BASE + 0xc000 + 1008,
        "r9": 0x6d6e6f7071727374, "r10": 0,
        "r30": 129}, entry=0x10)


# AR.PFS: only bits 51:38 and 61:58 are reserved (SDM Vol 1 Table 3-5), so mov
# ar.pfs takes any frame marker.  From upstream ce10bcd0.
test_pfs_frame_fields_are_not_reserved_bits = require_registers(
    "pfs_frame_fields_are_not_reserved_bits", [
        (0x10, *movl_mlx(21, (127 << 25) | (63 << 32) | (16 << 7) | 8)),
        (0x20, 0x01, nop_m(), mov_pfs_gr(21), nop_i()),
        (0x30, 0x01, nop_m(), mov_i_ar_gr(22, 64), nop_i()),
        (0x40, 0x11, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {"ip": 0x40, "r22": (127 << 25) | (63 << 32) | (16 << 7) | 8},
    entry=0x10)

# An output area larger than the stacked registers outside the dirty
# partition zeroes CFM on br.ret (SDM Vol 2 6.5.5).  From upstream ce10bcd0.
test_pfs_bad_output_area_checked_on_return = require_registers(
    "pfs_bad_output_area_checked_on_return", [
        (0x10, 0x01, adds(21, 97, 0), adds(22, 0x100, 0), nop_i()),
        (0x20, 0x01, nop_m(), mov_pfs_gr(21), mov_br_gr(6, 22)),
        (0x30, 0x11, nop_m(), nop_i(), br_ret(6)),
        (0x100, 0x11, nop_m(), nop_i(), br_cond(0x100, 0x100)),
    ], {"ip": 0x100, "ar_pfs": 97, "cfm_sof": 0, "cfm_sol": 0}, entry=0x10)


# A br.ret at PL 3 through an illegal frame marker.  The SDM leaves these
# undefined; the model returns to an empty frame for illegal sizes and wraps
# an out-of-range rename base (ia64_rse_pop_return_frame()).  "run" goes on
# with alloc (same sor: a rename base blocks a new one), a stacked register,
# flushrs and a br.call/br.ret pair; r32 is read before the call, because a
# rename base can put it in the callee's frame.
def _pfs_illegal_return_case(name, pfm, expected, run=False):
    bundles = [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, *movl_mlx(20, 0x100)),
        (0x30, 0x01, adds(22, 0x200, 0), nop_i(), nop_i()),
        *rfi_to_gr(0x40, 19, 20),
        (0x100, *movl_mlx(21, pfm)),
        (0x110, 0x01, nop_m(), mov_pfs_gr(21), mov_br_gr(6, 22)),
        (0x120, 0x11, nop_m(), nop_i(), br_ret(6)),
    ]
    if not run:
        bundles.append((0x200, 0x11, nop_m(), nop_i(),
                        br_cond(0x200, 0x200)))
        return require_registers(name, bundles, {"ip": 0x200, **expected})
    bundles += [
        (0x200, 0x01, alloc(34, 8, 2, 1, 0), nop_i(), nop_i()),
        (0x210, 0x01, adds(32, 0x55, 0), nop_i(), nop_i()),
        (0x220, 0x01, flushrs_enc(), nop_i(), nop_i()),
        (0x230, 0x01, adds(8, 0, 32), nop_i(), nop_i()),
        (0x240, 0x11, nop_m(), nop_i(), br_call(0, 0x240, 0x300)),
        (0x250, 0x11, nop_m(), nop_i(), br_cond(0x250, 0x250)),
        (0x300, 0x01, alloc(35, 4, 4, 0, 0), nop_i(), nop_i()),
        (0x310, 0x01, adds(32, 0x77, 0), nop_i(), nop_i()),
        (0x320, 0x11, nop_m(), nop_i(), br_ret(0)),
    ]
    return require_registers(name, bundles, {
        "ip": 0x250, "r8": 0x55, "cfm_sof": 8, "cfm_sol": 2})


_PFS_SOL_ABOVE_SOF = (16 << 7) | 8
_PFS_SOF_127 = (127 << 7) | 127
_PFS_SOR_ABOVE_SOF = (2 << 14) | (8 << 7) | 8
_PFS_RRB_WRAP = (50 << 32) | (100 << 25) | (13 << 18) | (1 << 14) | 16
_PFS_EMPTY = {"cfm_sof": 0, "cfm_sol": 0, "cfm_sor": 0, "cfm_rrb_gr": 0,
              "cfm_rrb_fr": 0, "cfm_rrb_pr": 0}

test_pfs_sol_above_sof_returns_empty_frame = _pfs_illegal_return_case(
    "pfs_sol_above_sof_returns_empty_frame", _PFS_SOL_ABOVE_SOF, _PFS_EMPTY)
test_pfs_sof_127_returns_empty_frame = _pfs_illegal_return_case(
    "pfs_sof_127_returns_empty_frame", _PFS_SOF_127, _PFS_EMPTY)
test_pfs_sor_above_sof_returns_empty_frame = _pfs_illegal_return_case(
    "pfs_sor_above_sof_returns_empty_frame", _PFS_SOR_ABOVE_SOF, _PFS_EMPTY)
test_pfs_rename_bases_wrap_on_return = _pfs_illegal_return_case(
    "pfs_rename_bases_wrap_on_return", _PFS_RRB_WRAP, {
        "cfm_sof": 16, "cfm_sol": 0, "cfm_sor": 1, "cfm_rrb_gr": 5,
        "cfm_rrb_fr": 4, "cfm_rrb_pr": 2})
test_pfs_sol_above_sof_frame_runs = _pfs_illegal_return_case(
    "pfs_sol_above_sof_frame_runs", _PFS_SOL_ABOVE_SOF, None, run=True)
test_pfs_sof_127_frame_runs = _pfs_illegal_return_case(
    "pfs_sof_127_frame_runs", _PFS_SOF_127, None, run=True)
test_pfs_sor_above_sof_frame_runs = _pfs_illegal_return_case(
    "pfs_sor_above_sof_frame_runs", _PFS_SOR_ABOVE_SOF, None, run=True)
test_pfs_rename_bases_wrap_frame_runs = _pfs_illegal_return_case(
    "pfs_rename_bases_wrap_frame_runs", _PFS_RRB_WRAP, None, run=True)


# The Bad PFS of SDM Vol 2 6.5.5 with locals to restore: a caller with two
# locals calls, and the callee returns through sof 120, sol 2.  The two
# locals are dirty, so the output area does not fit: CFM becomes 0 and AR.BSP
# moves back down by sol (r11 = 0; the empty frame of an undefined marker
# would leave 16).  "run" goes on with alloc, a stacked register and flushrs.
def _pfs_bad_output_area_with_locals_case(name, run):
    bundles = [
        (0x10, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_CPL3)),
        (0x20, *movl_mlx(20, 0x100)),
        *rfi_to_gr(0x30, 19, 20),
        (0x100, 0x01, mov_m_ar_gr(9, 17), nop_i(), nop_i()),
        (0x110, 0x01, alloc(34, 4, 2, 0, 0), nop_i(), nop_i()),
        (0x120, 0x01, adds(32, 0x11, 0), adds(33, 0x22, 0), nop_i()),
        (0x130, 0x11, nop_m(), nop_i(), br_call(0, 0x130, 0x300)),
        (0x140, 0x01, mov_m_ar_gr(10, 17), nop_i(), nop_i()),
        (0x150, 0x01, sub_reg(11, 10, 9), nop_i(), nop_i()),
        (0x300, *movl_mlx(21, (2 << 7) | 120)),
        (0x310, 0x01, nop_m(), mov_pfs_gr(21), nop_i()),
        (0x320, 0x11, nop_m(), nop_i(), br_ret(0)),
    ]
    if not run:
        bundles.append((0x160, 0x11, nop_m(), nop_i(),
                        br_cond(0x160, 0x160)))
        return require_registers(name, bundles, {
            "ip": 0x160, "r11": 0, "ar_pfs": (2 << 7) | 120, **_PFS_EMPTY})
    bundles += [
        (0x160, 0x01, alloc(34, 4, 2, 0, 0), nop_i(), nop_i()),
        (0x170, 0x01, adds(32, 0x55, 0), nop_i(), nop_i()),
        (0x180, 0x01, flushrs_enc(), nop_i(), nop_i()),
        (0x190, 0x01, adds(8, 0, 32), nop_i(), nop_i()),
        (0x1a0, 0x11, nop_m(), nop_i(), br_cond(0x1a0, 0x1a0)),
    ]
    return require_registers(name, bundles, {
        "ip": 0x1a0, "r8": 0x55, "r11": 0, "cfm_sof": 4, "cfm_sol": 2})


test_pfs_bad_output_area_with_locals_returns_empty_frame = \
    _pfs_bad_output_area_with_locals_case(
        "pfs_bad_output_area_with_locals_returns_empty_frame", False)
test_pfs_bad_output_area_with_locals_frame_runs = \
    _pfs_bad_output_area_with_locals_case(
        "pfs_bad_output_area_with_locals_frame_runs", True)

PFS_CASE_NAMES = (
    'br_ret_drops_nats_beyond_frame',
    'pfs_frame_fields_are_not_reserved_bits',
    'pfs_bad_output_area_checked_on_return',
    'pfs_sol_above_sof_returns_empty_frame',
    'pfs_sof_127_returns_empty_frame',
    'pfs_sor_above_sof_returns_empty_frame',
    'pfs_rename_bases_wrap_on_return',
    'pfs_sol_above_sof_frame_runs',
    'pfs_sof_127_frame_runs',
    'pfs_sor_above_sof_frame_runs',
    'pfs_rename_bases_wrap_frame_runs',
    'pfs_bad_output_area_with_locals_returns_empty_frame',
    'pfs_bad_output_area_with_locals_frame_runs',
)

GROUP = 'rse'

# The stores begin at slot 4 of a collection, so AR.RNAT holds the NaT bits
# from there on, and a loadrs then goes down to slot 0.  Slots 0 to 3 take
# theirs from the collection word in memory.  The return shows all of them as
# r32 to r45.
test_rse_loadrs_crosses_the_start_of_the_stores = require_registers(
    "rse_loadrs_crosses_the_start_of_the_stores", [
        # The second frame then starts in the middle of the physical registers.
        (0x10, *movl_mlx(3, 0x140000)),
        (0x20, 0x01, mov_m_gr_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, alloc(2, 20, 20, 0, 0), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(1, 0x40, 0x50)),
        (0x50, 0x01, flushrs_enc(), nop_i(), nop_i()),
        (0x60, *movl_mlx(3, 0x1001f8)),
        (0x70, 0x0b, adds(6, 1 << 1, 0), st8(3, 6), nop_i()),
        (0x80, *movl_mlx(3, 0x100020)),
        (0x90, 0x01, mov_m_gr_ar(3, 18), addl(9, 0x300, 0), adds(10, 0, 0)),
        (0xa0, *movl_mlx(8, 1 << 32)),
        (0xb0, 0x01, mov_m_gr_ar(8, 36), nop_i(), nop_i()),
        (0xc0, 0x00, alloc(2, 10, 10, 0, 0), nop_i(), nop_i()),
        (0xd0, 0x01, ld8_fill_postinc(33, 9, 0), adds(32, 0, 0),
         adds(41, 0x55, 0)),
        *((0xe0 + 0x10 * i, 0x01, nop_m(), adds(34 + 2 * i, 0, 0),
           adds(35 + 2 * i, 0, 0)) for i in range(3)),
        (0x110, 0x01, nop_m(), adds(40, 0, 0), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_call(0, 0x120, 0x400)),
        (0x130, 0x01, nop_m(), tnat_z(6, 7, 32), nop_i()),
        *((0x140 + 0x10 * i, 0x01, adds(10, 32 + i, 10, qp=7),
           tnat_z(6, 7, 33 + i), nop_i()) for i in range(13)),
        (0x210, 0x01, adds(10, 45, 10, qp=7), adds(11, 0, 45), nop_i()),
        (0x220, 0x10, nop_m(), nop_i(), br_cond(0x220, 0x220)),
        # A frame of all stacked registers leaves no clean one.
        (0x400, 0x01, alloc(8, 96, 0, 0, 0), nop_i(), nop_i()),
        (0x410, 0x01, alloc(8, 0, 0, 0, 0), nop_i(), nop_i()),
        (0x420, *movl_mlx(3, (14 * 8) << 16)),
        (0x430, 0x01, mov_m_gr_ar(3, 16), adds(4, 14 | (14 << 7), 0),
         nop_i()),
        (0x440, 0x01, loadrs_enc(), nop_i(), nop_i()),
        (0x450, 0x01, mov_m_gr_ar(4, 64), nop_i(), nop_i()),
        (0x460, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x220,
        "exception": IA64_EXCP_NONE,
        "r10": 33 + 37,
        "r11": 0x55,
        "cfm_sof": 14,
    }, entry=0x10)

# loadrs that lands AR.BSPSTORE exactly on a NaT collection word must leave
# AR.RNAT authoritative for that word's group: the final mandatory load of
# the loadrs descent is the collection word itself, so the immediately
# following spill episode's boundary store round-trips the committed bits.
# Guards the ia64_rse_store_one keep-mask logic (including the hardened
# floor-above-the-word case) and the collection-load floor reset against
# regressions of the 1b35c22/loadrs-zeroing family: any bug that takes the
# re-store from the wrong source corrupts the committed NaT bit below.
test_rse_loadrs_reestablishes_rnat_authority_at_boundary = require_registers(
    "rse_loadrs_reestablishes_rnat_authority_at_boundary", [
        # F1: bspstore = 1 MB, frame of 63 locals, r34 made NaT via
        # UNAT-driven ld8.fill (backing slot B+0x10 -> collection bit 2).
        (0x10, *movl_mlx(2, 0x100000)),
        (0x20, 0x01, mov_m_gr_ar(2, 18), nop_i(),
         nop_i()),
        (0x30, 0x00, alloc_m(43, 63, 63, 0, 0), nop_i(),
         nop_i()),
        (0x40, *movl_mlx(9, 1 << 32)),
        (0x50, 0x00, mov_m_gr_ar(9, 36), addl(3, 0x300, 0),
         nop_i()),
        (0x60, 0x08, ld8_fill_postinc(34, 3, 0), nop_i(),
         nop_i()),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, 0x200)),
        (0x80, 0x10, nop_m(), nop_i(),
         br_cond(0x80, 0x80)),
        # F2: another 63-local frame; its alloc spills 30 of F1's slots.
        # Deterministically clear the low group-2 locals.
        (0x200, 0x00, alloc_m(43, 63, 63, 0, 0), nop_i(),
         nop_i()),
        (0x210, 0x00, adds(32, 0, 0), adds(33, 0, 0),
         adds(34, 0, 0)),
        (0x220, 0x00, adds(35, 0, 0), nop_i(),
         nop_i()),
        (0x230, 0x10, nop_m(), nop_i(),
         br_call(1, 0x230, 0x400)),
        # F3: alloc 90 forces the spill across the collection word at
        # B+0x1f8 (committing bit 2), ending at bspstore = B+0x3c8.  Then
        # shrink to sof 0 and loadrs 65 words: the descent's final load is
        # the collection word itself, and BSPSTORE comes to rest on it.
        (0x400, 0x01, alloc_m(75, 90, 0, 0, 0), nop_i(),
         nop_i()),
        (0x410, 0x01, alloc_m(8, 0, 0, 0, 0), nop_i(),
         nop_i()),
        (0x420, *movl_mlx(10, (65 * 8) << 16)),
        (0x430, 0x01, mov_m_gr_ar(10, 16), nop_i(),
         nop_i()),
        (0x440, 0x01, loadrs_enc(), nop_i(),
         nop_i()),
        (0x450, 0x10, nop_m(), nop_i(),
         br_call(2, 0x450, 0x600)),
        # F4: the alloc's first mandatory store is the boundary store at
        # B+0x1f8.  The committed word must survive the round trip.
        (0x600, 0x01, alloc_m(75, 90, 0, 0, 0), nop_i(),
         nop_i()),
        (0x610, *movl_mlx(5, 0x1001f8)),
        (0x620, 0x00, ld8(6, 5), nop_i(),
         nop_i()),
        (0x630, 0x10, nop_m(), nop_i(),
         br_cond(0x630, 0x630)),
    ], {
        "ip": 0x630,
        "exception": IA64_EXCP_NONE,
        "r6": 1 << 2,
    }, entry=0x10)


# The CFM.sof value loaded by a frame check under an unknown predicate must
# not be cached for later checks: the predicated instruction may skip the
# load at runtime.  Guards the translation-time frame-check cache.
test_predicated_off_stacked_write_keeps_following_write_valid = \
    require_registers(
        "predicated_off_stacked_write_keeps_following_write_valid", [
            (0x10, 0x00, alloc_m(9, 2, 2, 0, 0), nop_i(), nop_i()),
            (0x20, 0x01, nop_m(), cmp_eq_imm(6, 7, 0, 0), nop_i()),
            (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x50)),
            # The p7 write is the first frame check in this translation
            # block.  Its false predicate must not affect the next check.
            (0x50, 0x01, nop_m(), adds(32, 1, 0, qp=7),
             adds(33, 2, 0)),
            (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
        ], {
            "ip": 0x60,
            "exception": IA64_EXCP_NONE,
            "r32": 0,
            "r33": 2,
        }, entry=0x10)

def test_rse_partial_rnat_store_merge_all_split_points(qemu):
    """At every RNATBitIndex, preserve the backed prefix, replace the newly
    spilled suffix, and keep collection bit 63 zero."""
    for split in range(63):
        if split == 0:
            old = (1 << 64) - 1
            expected = 0
        else:
            old = ((1 << 63) | (1 << (split - 1)) | (1 << split))
            expected = 1 << (split - 1)
        run_program(qemu, [
            (0x10, *movl_mlx(3, 0x1001f8)),
            (0x20, *movl_mlx(4, old)),
            (0x30, 0x00, st8(3, 4), nop_i(), nop_i()),
            (0x40, *movl_mlx(3, 0x100000 + split * 8)),
            (0x50, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
            (0x60, 0x00, nop_m(), alloc(1, 63 - split, 0, 0, 0),
             nop_i()),
            (0x70, 0x18, nop_m(), nop_m(), cover_b()),
            (0x80, 0x00, flushrs_enc(), nop_i(), nop_i()),
            (0x90, *movl_mlx(3, 0x1001f8)),
            (0xa0, 0x00, ld8(8, 3), nop_i(), nop_i()),
            (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
        ], entry=0x10, terminal_ip=0xb0, expected={
            "exception": IA64_EXCP_NONE,
            "r8": expected,
        }, name=f"rse_partial_rnat_store_merge_split_{split}")


def test_rse_bspstore_rnat_edit_protocol_overrides_memory_image(qemu):
    """SDM 6.10's edit protocol must win in both directions: read RNAT,
    edit a backed register and its saved NaT, rewrite the same BSPSTORE, then
    rewrite RNAT.  No implementation-only memory image may override it."""
    for old_nat, new_nat in ((1, 0), (0, 1)):
        old_collection = old_nat << 24
        new_collection = new_nat << 24
        edited_data = (0xaaaabbbbccccdddd if new_nat else
                       0x1111222233334444)

        run_program(qemu, [
            (0x10, *movl_mlx(3, 0x1001f8)),
            (0x20, *movl_mlx(4, old_collection)),
            (0x30, 0x00, st8(3, 4), nop_i(), nop_i()),
            (0x40, *movl_mlx(20, 0x1000f8)),
            (0x50, 0x00, mov_m_gr_ar(20, 18), nop_i(), nop_i()),
            (0x60, *movl_mlx(5, old_collection)),
            (0x70, 0x00, mov_m_gr_ar(5, 19), nop_i(), nop_i()),
            (0x80, 0x00, mov_m_ar_gr(5, 19), nop_i(), nop_i()),
            (0x90, *movl_mlx(3, 0x1000c0)),
            (0xa0, *movl_mlx(4, edited_data)),
            (0xb0, 0x00, st8(3, 4), nop_i(), nop_i()),
            (0xc0, *movl_mlx(5, new_collection)),
            (0xd0, 0x00, mov_m_gr_ar(20, 18), nop_i(), nop_i()),
            (0xe0, 0x00, mov_m_gr_ar(5, 19), nop_i(), nop_i()),
            (0xf0, 0x00, nop_m(), alloc(1, 32, 0, 0, 0), nop_i()),
            (0x100, 0x18, nop_m(), nop_m(), cover_b()),
            (0x110, 0x00, flushrs_enc(), nop_i(), nop_i()),
            (0x120, *movl_mlx(3, 0x1001f8)),
            (0x130, 0x00, ld8(8, 3), nop_i(), nop_i()),
            (0x140, *movl_mlx(3, 0x1000c0)),
            (0x150, 0x00, ld8(9, 3), nop_i(), nop_i()),
            (0x160, 0x10, nop_m(), nop_i(), br_cond(0x160, 0x160)),
        ], entry=0x10, terminal_ip=0x160, expected={
            "exception": IA64_EXCP_NONE,
            "r8": new_collection,
            "r9": edited_data,
        }, name=f"rse_bspstore_rnat_edit_{old_nat}_to_{new_nat}")


test_rse_big_endian_partial_rnat_store_preserves_backed_prefix = \
    require_registers(
        "rse_big_endian_partial_rnat_store_preserves_backed_prefix", [
        # Ordinary stores are little-endian here.  These bytes are the
        # big-endian RSE representation of collection bit 2.
        (0x10, *movl_mlx(3, 0x1001f8)),
        (0x20, *movl_mlx(4, 0x0400000000000000)),
        (0x30, 0x00, st8(3, 4), nop_i(), nop_i()),
        (0x40, *movl_mlx(3, IA64_RSC_BE)),
        (0x50, 0x00, mov_m_gr_ar(3, 16), nop_i(), nop_i()),
        (0x60, *movl_mlx(3, 0x1001f0)),
        (0x70, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x80, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0x90, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0),
         nop_i()),
        (0xa0, 0x08, ld8_fill_postinc(32, 6, 0), nop_i(), nop_i()),
        (0xb0, 0x18, nop_m(), nop_m(), cover_b()),
        (0xc0, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0xd0, *movl_mlx(3, 0x1001f8)),
        (0xe0, 0x00, ld8(8, 3), nop_i(), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
        (0x200, 0x00, 0, 0, 0),
    ], {
        "ip": 0xf0,
        "exception": IA64_EXCP_NONE,
        # LE observation of a BE collection containing bits 62 and 2.
        "r8": 0x0400000000000040,
    }, entry=0x10)

test_rse_firmware_unaligned_postinc_marks_stacked_base_dirty = \
    require_registers(
        "rse_firmware_unaligned_postinc_marks_stacked_base_dirty", [
        (0x10, *movl_mlx(2, (1 << 13) | (1 << 3))),
        (0x20, 0x10, mov_gr_psr_full(2), nop_i(),
         br_cond(0x20, 0x40)),
        (0x40, *movl_mlx(3, 0x100000)),
        (0x50, 0x00, mov_ar(3, 18), nop_i(),
         nop_i()),
        (0x60, *movl_mlx(2, 0x8000)),
        (0x70, *movl_mlx(4, 0x1122334455667788)),
        (0x80, 0x0a, st8(2, 4), adds(2, 8, 2), nop_i()),
        (0x90, *movl_mlx(4, 0x99aabbccddeeff00)),
        (0xa0, 0x00, st8(2, 4), nop_i(),
         nop_i()),
        (0xb0, 0x00, addl(2, 0x108000, 0), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(2, 2), nop_i(), nop_i()),
        (0xd0, 0x00, nop_m(), alloc(36, 5, 5, 0, 0),
         addl(33, 0x8004, 0)),
        (0xe0, 0x13, nop_m(), nop_b(), clrrrb_b()),
        (0xf0, 0x08, ld8_postinc(8, 33, 8), nop_i(),
         nop_i()),
        (0x100, 0x13, nop_m(), nop_b(), clrrrb_b()),
        (0x110, 0x00, nop_m(), adds(9, 0, 33),
         nop_i()),
        (0x120, 0x10, nop_m(), nop_i(),
         br_cond(0x120, 0x120)),
    ], {
        "ip": 0x120,
        "exception": IA64_EXCP_NONE,
        "r8": 0xddeeff0011223344,
        "r9": 0x800c,
        "r33": 0x800c,
        "cfm_sof": 5,
        "cfm_sol": 5,
    }, entry=0x10)

test_rse_write_only_rnat_store_preserves_backed_prefix = require_registers(
    "rse_write_only_rnat_store_preserves_backed_prefix", [
        (0x10, *movl_mlx(3, 0x4081f8)),
        (0x20, *movl_mlx(4, 1 << 2)),
        (0x30, 0x00, st8(3, 4), nop_i(), nop_i()),
        (0x40, *movl_mlx(18, 0x400000 | DTR_PTE_WB)),
        (0x50, *movl_mlx(20, HIGH_TR_BASE)),
        (0x60, *movl_mlx(21, (KEY_TEST_KEY << 8) | (16 << 2))),
        (0x70, 0x00, mov_m_gr_cr(20, 20), adds(10, 5, 0), nop_i()),
        (0x80, 0x00, mov_m_gr_cr(21, 21), nop_i(), nop_i()),
        (0x90, 0x00, itr_d(10, 18), nop_i(), nop_i()),
        (0xa0, 0x00, srlz_d(), nop_i(), nop_i()),
        (0xb0, *movl_mlx(4, IA64_PKR_VALID | IA64_PKR_RD |
                         (KEY_TEST_KEY << 8))),
        (0xc0, 0x00, adds(3, 0, 0), nop_i(), nop_i()),
        (0xd0, 0x00, mov_pkr_indexed(3, 4, bit36=1), nop_i(), nop_i()),
        (0xe0, *movl_mlx(3, HIGH_TR_BASE + 0x8030)),
        (0xf0, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x100, 0x00, nop_m(), alloc(1, 60, 0, 0, 0), nop_i()),
        (0x110, 0x18, nop_m(), nop_m(), cover_b()),
        (0x120, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_RT | IA64_PSR_PK)),
        (0x130, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x140, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x150, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0x160, *movl_mlx(19, 0)),
        (0x170, 0x00, mov_gr_psr_full(19), nop_i(), nop_i()),
        (0x180, 0x00, srlz_d(), nop_i(), nop_i()),
        (0x190, *movl_mlx(3, 0x4081f8)),
        (0x1a0, 0x00, ld8(8, 3), nop_i(), nop_i()),
        (0x1b0, 0x10, nop_m(), nop_i(), br_cond(0x1b0, 0x1b0)),
    ], {
        "ip": 0x1b0,
        "exception": IA64_EXCP_NONE,
        "r8": 1 << 2,
    }, entry=0x10)

# A write to AR.PFS faults only with a 1 in reserved bits 51:38 or 61:58 (SDM
# Vol 1 Table 3-5, Vol 3 is_reserved_field); every frame marker is kept, an
# illegal one too (br.ret deals with it).
def _pfs_write_faults(name, value):
    return require_exception(name, [
        (0x10, *movl_mlx(3, value)),
        (0x20, 0x00, mov_m_gr_ar(3, 64), nop_i(), nop_i()),
    ], IA64_EXCP_RESERVED_REG_FIELD, fault_ip=0x20)


def _pfs_write_keeps(name, value):
    return require_registers(name, [
        (0x10, *movl_mlx(3, value)),
        (0x20, 0x00, mov_m_gr_ar(3, 64), nop_i(), nop_i()),
        (0x30, 0x00, mov_m_ar_gr(4, 64), nop_i(), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
    ], {"ip": 0x40, "r4": value, "exception": IA64_EXCP_NONE})


test_pfs_write_reserved_high_bits_fault = _pfs_write_faults(
    "pfs_write_reserved_high_bits_fault", 1 << 58)
test_pfs_write_reserved_middle_bits_fault = _pfs_write_faults(
    "pfs_write_reserved_middle_bits_fault", 1 << 38)
test_pfs_write_sof_above_96_kept = _pfs_write_keeps(
    "pfs_write_sof_above_96_kept", 97)
test_pfs_write_sol_above_sof_kept = _pfs_write_keeps(
    "pfs_write_sol_above_sof_kept", (5 << 7) | 4)
test_pfs_write_sor_above_sof_kept = _pfs_write_keeps(
    "pfs_write_sor_above_sof_kept", (1 << 14) | 7)
test_pfs_write_rrb_gr_without_sor_kept = _pfs_write_keeps(
    "pfs_write_rrb_gr_without_sor_kept", (1 << 18) | 10)
test_pfs_write_rrb_gr_at_sor_kept = _pfs_write_keeps(
    "pfs_write_rrb_gr_at_sor_kept", (8 << 18) | (1 << 14) | 8)
test_pfs_write_rrb_fr_at_96_kept = _pfs_write_keeps(
    "pfs_write_rrb_fr_at_96_kept", 96 << 25)
test_pfs_write_rrb_pr_at_48_kept = _pfs_write_keeps(
    "pfs_write_rrb_pr_at_48_kept", 48 << 32)
# Every field at its largest valid value, with pec and ppl set.
test_pfs_write_largest_valid_fields = _pfs_write_keeps(
    "pfs_write_largest_valid_fields",
    96 | (96 << 7) | (12 << 14) | (95 << 18) | (95 << 25) | (47 << 32) |
    (63 << 52) | (3 << 62))
test_pfs_write_rrb_gr_below_sor = _pfs_write_keeps(
    "pfs_write_rrb_gr_below_sor", (7 << 18) | (1 << 14) | (9 << 7) | 9)
test_pfs_write_frame_without_rotating_region = _pfs_write_keeps(
    "pfs_write_frame_without_rotating_region", (5 << 7) | 10)

# A DBR match on a mandatory RSE reference takes a Data Debug fault with
# ISR.rs, and with ISR.ir for a fill that restores the frame of an rfi
# (SDM Vol. 2 7.1.2, Table 5-6).
_RSE_DBR_STORE = 1 << 62
_RSE_DBR_LOAD = 1 << 63
_RSE_DBR_PLM0_FULL = (1 << 56) | 0x00ffffffffffffff


def _rse_dbr_bundles(base, address, control):
    return [
        (base, *movl_mlx(2, address)),
        (base + 0x10, *movl_mlx(4, control | _RSE_DBR_PLM0_FULL)),
        (base + 0x20, 0x00, nop_m(), adds(5, 0, 0), adds(6, 1, 0)),
        (base + 0x30, 0x00, mov_dbr_indexed_write(5, 2), nop_i(), nop_i()),
        (base + 0x40, 0x00, mov_dbr_indexed_write(6, 4), nop_i(), nop_i()),
    ]


_RSE_DEBUG_HANDLER = [
    (IA64_DEBUG_VECTOR, 0x00, mov_m_cr_gr(31, 17), nop_i(), nop_i()),
    (IA64_DEBUG_VECTOR + 0x10, 0x00, mov_m_cr_gr(30, 20), nop_i(), nop_i()),
    (IA64_DEBUG_VECTOR + 0x20, 0x00, mov_m_cr_gr(29, 19), nop_i(), nop_i()),
    (IA64_DEBUG_VECTOR + 0x30, 0x10, nop_m(), nop_i(),
     br_cond(IA64_DEBUG_VECTOR + 0x30, IA64_DEBUG_VECTOR + 0x30)),
]

test_rse_spill_data_debug_sets_isr_rs = require_registers(
    "rse_spill_data_debug_sets_isr_rs", [
        (0x10, *movl_mlx(3, 0x100000)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), alloc(1, 1, 0, 0, 0), nop_i()),
        (0x40, *movl_mlx(32, 0x123456789abcdef0)),
        (0x50, 0x18, nop_m(), nop_m(), cover_b()),
        *_rse_dbr_bundles(0x60, 0x100000, _RSE_DBR_STORE),
        (0xb0, *movl_mlx(7, IA64_PSR_IC | IA64_PSR_DB)),
        (0xc0, 0x00, mov_m_gr_psrl(7), nop_i(), nop_i()),
        (0xd0, 0x00, srlz_i(), nop_i(), nop_i()),
        (0xe0, 0x00, flushrs_enc(), nop_i(), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
        *_RSE_DEBUG_HANDLER,
    ], {
        "ip": IA64_DEBUG_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r29": 0xe0,
        "r30": 0x100000,
        "r31": IA64_ISR_W | IA64_ISR_RS,
    }, entry=0x10)

test_rse_target_fill_data_debug_sets_isr_rs_ir = require_registers(
    "rse_target_fill_data_debug_sets_isr_rs_ir", [
        (0x10, *movl_mlx(3, 0x100008)),
        (0x20, 0x00, mov_ar(3, 18), nop_i(), nop_i()),
        *_rse_dbr_bundles(0x30, 0x100000, _RSE_DBR_LOAD),
        (0x80, *movl_mlx(20, (1 << 63) | 1)),
        (0x90, 0x00, mov_m_gr_cr(20, 23), nop_i(), nop_i()),
        (0xa0, *movl_mlx(20, 0x200)),
        (0xb0, 0x00, mov_m_gr_cr(20, 19), nop_i(), nop_i()),
        (0xc0, *movl_mlx(20, IA64_PSR_IC | IA64_PSR_DB)),
        (0xd0, 0x00, mov_m_gr_cr(20, 16), nop_i(), nop_i()),
        (0xe0, 0x10, nop_m(), nop_i(), rfi_b()),
        (0x200, 0x10, nop_m(), nop_i(), br_cond(0x200, 0x200)),
        *_RSE_DEBUG_HANDLER,
    ], {
        "ip": IA64_DEBUG_VECTOR + 0x30,
        "exception": IA64_EXCP_NONE,
        "r29": 0x200,
        "r30": 0x100000,
        "r31": IA64_ISR_R | IA64_ISR_RS | IA64_ISR_IR,
    }, entry=0x10)


CASE_NAMES = PFS_CASE_NAMES + (
    'pfs_write_reserved_high_bits_fault',
    'pfs_write_reserved_middle_bits_fault',
    'pfs_write_sof_above_96_kept',
    'pfs_write_sol_above_sof_kept',
    'pfs_write_sor_above_sof_kept',
    'pfs_write_rrb_gr_without_sor_kept',
    'pfs_write_rrb_gr_at_sor_kept',
    'pfs_write_rrb_fr_at_96_kept',
    'pfs_write_rrb_pr_at_48_kept',
    'pfs_write_largest_valid_fields',
    'pfs_write_rrb_gr_below_sor',
    'pfs_write_frame_without_rotating_region',

    'predicated_off_stacked_write_keeps_following_write_valid',

    'rse_loadrs_crosses_the_start_of_the_stores',
    'rse_loadrs_reestablishes_rnat_authority_at_boundary',

    'alloc_m34_ignored_bits_decode',
    'alloc_predicated_illegal',
    'alloc_requires_group_start',
    'br_call_ret_rebases_rotating_floating_registers',
    'br_call_ret_rebases_rotating_predicates',
    'br_ctop_strcpy_pipeline_survives_cover_rfi',
    'br_ia_bspstore_mismatch_illegal',
    'clrrrb_pr_rebases_rotating_predicates',
    'clrrrb_rebases_rotating_floating_registers',
    'cover_b_ignored_fields_decode',
    'cover_requires_group_stop',
    'cover_rfi_rebases_rotating_floating_registers',
    'cover_rfi_rebases_rotating_general_registers',
    'cover_rfi_restores_rotating_predicates_by_physical_number',
    'gcc_alloc_and_ar_lc',
    'loadrs_rejects_nonzero_rsc_mode',
    'mov_bspstore_rsc_mode_precedes_source_nat',
    'mov_pr_rot_with_nonzero_rrb_tracks_logical_predicates',
    'mov_pr_partial_masks_with_nonzero_rrb',
    'mov_rnat_rsc_mode_precedes_source_nat',
    'mov_from_rnat_rsc_mode_illegal',
    'mov_from_bspstore_rsc_mode_illegal',
    'postincrement_base_out_of_frame',
    'predicated_off_stacked_gr_destination_does_not_fault',
    'rsc_reserved_field_fault',
    'rsc_write_clips_pl_to_cpl',
    'rse_alloc_call_ret',
    'rse_alloc_preserves_ar_pfs',
    'rse_architectural_reset_exposes_full_frame',
    'rse_big_endian_backing_store',
    'rse_big_endian_partial_rnat_store_preserves_backed_prefix',
    'rse_big_endian_rnat_collection',
    'rse_boot_handoff_preserves_empty_frame',
    'rse_br_ret_ec_restored_before_target_fill_fault',
    'rse_br_ret_fill_dtlb_miss_retries_atomically',
    'rse_br_ret_fill_ignores_rsc_mode',
    'rse_bsp_is_current_frame_base',
    'rse_bspstore_dtlb_miss_retries_spill',
    'rse_bspstore_keeps_saved_frame',
    'rse_bspstore_physical_alias_survives_rt_disable',
    'rse_bspstore_preserves_dirty_partition_across_rnat',
    'rse_bspstore_rebase_preserves_dirty_cover_prefix',
    'rse_bspstore_rebase_writes_no_memory',
    'rse_bspstore_rewrite_reloads_spilled_frame',
    'rse_bspstore_rnat_edit_protocol_overrides_memory_image',
    'rse_bspstore_write_rebases_dirty_partition',
    'rse_call_invalidates_stacked_alat',
    'rse_seventy_output_handoff_preserves_kernel_locals',
    'rse_small_kernel_frame_preserves_counter_across_spill_calls',
    'rse_call_maps_all_high_output_args',
    'rse_call_moves_output_nat_across_word_boundary',
    'rse_call_preserves_same_bundle_local_write',
    'rse_call_ret_preserves_caller_local',
    'rse_call_ret_preserves_region7_bsp',
    'rse_call_ret_updates_bsp_base',
    'rse_call_sets_callee_input_frame',
    'rse_call_uses_high_sol_output_arg',
    'rse_callee_alloc_stores_input_arg',
    'rse_cover_flushrs_spills_covered_frame',
    'rse_cover_skips_trailing_rnat_slot',
    'rse_ctop_rotation_flushes_each_value_to_its_physical_slot',
    'rse_alloc_growth_reads_physical_value_and_nat',
    'br_call_pfs_holds_cfm_ec_and_cpl',
    'br_call_bsp_crosses_two_nat_collections',
    'br_call_full_frame_wraps_and_returns',
    'rse_br_ret_fill_crosses_into_unmapped_page_after_direct_loads',
    'rse_flushrs_crosses_into_unmapped_page_after_direct_stores',
    'rse_flushrs_over_translated_code_invalidates_it',
    'rse_deep_call_chain_spills_parent_frames',
    'rse_recursive_return_depth_3',
    'rse_recursive_return_depth_20',
    'rse_recursive_return_depth_24',
    'rse_recursive_nat_frames',
    'rse_recursive_nat_frames_big_endian',
    'rse_return_grows_into_invalid_partition',
    'rse_return_from_rotated_callee',
    'rse_return_keeps_nat_of_output',
    'rse_return_drops_callee_alat_entry',
    'rse_return_with_locals_beyond_frame',
    'rse_rotated_frame_at_20',
    'rse_rotated_frame_at_75',
    'rse_rotated_frame_at_88',
    'rse_evict_parent_frames_preserves_caller_local',
    'rse_exception_bspstore_restore_skips_unrelated_frame',
    'rse_exception_flushrs_preserves_high_local',
    'rse_exception_loadrs_preserves_interrupted_call',
    'rse_exception_restores_snapshot_arrays',
    'rse_firmware_unaligned_postinc_marks_stacked_base_dirty',
    'rse_firmware_unmatched_return_restores_matching_frame',
    'rse_flushrs_clears_stale_rnat',
    'rse_flushrs_crosses_reverse_mapped_virtual_pages',
    'rse_large_callee_preserves_high_caller_local',
    'rse_loadrs_bspstore_return_uses_covered_frame',
    'rse_loadrs_clamps_stacked_grs',
    'rse_loadrs_cover_span_restores_embedded_frame',
    'rse_loadrs_cover_span_uses_preserved_sol',
    'rse_loadrs_preserves_clean_partial_rnat_collection',
    'rse_loadrs_reloads_same_collection_rnat',
    'rse_loadrs_fills_the_physical_file',
    'rse_loadrs_past_the_physical_file_is_illegal',
    'rse_loadrs_sets_tear_point',
    'rse_boundary_rewrite_preserves_committed_bits',
    'rse_bspstore_rebase_onto_copied_backing_store',
    'rse_clone_return_reload_preserves_wrapped_frame',
    'rse_flushrs_loadrs_invalidate_preserves_rnat',
    'rse_loadrs_zero_current_frame_invalidates_parents',
    'rse_nt_bstore_switch_nat_roundtrip',
    'rse_loadrs_zero_sol_return_keeps_bsp_without_cover',
    'rse_manual_rfi_loadrs_restores_current_frame_base',
    'rse_manual_rfi_smaller_frame_restores_current_frame_base',
    'rse_nested_alloc_call_preserves_output_arg',
    'rse_nested_return_restores_bspstore_base',
    'rse_parent_spill_keeps_call_snapshot',
    'rse_partial_rnat_store_merge_all_split_points',
    'rse_postinc_after_flushrs_preserves_register_value',
    'rse_return_growth_keeps_dirty_bsp_distance',
    'rse_return_reclaims_clean_keeps_unreached_rnat',
    'rse_return_sees_backing_store_edit_under_clean',
    'rse_rfi_advanced_iip_bspstore_switch_loads_external_frame',
    'rse_rfi_advanced_iip_preserves_nested_call_locals',
    'rse_rfi_advanced_iip_uses_covered_current_frame',
    'rse_rfi_backward_context_ignores_stale_exception_frame',
    'rse_rfi_bspstore_advanced_iip_spills_parent_frame',
    'rse_rfi_bspstore_rebase_preserves_interrupted_call',
    'rse_rfi_bypassed_call_drops_returned_frame',
    'rse_rfi_context_switch_drops_empty_frame_snapshots',
    'rse_rfi_cross_region_context_ignores_stale_exception_frame',
    'rse_rfi_does_not_overwrite_trailing_rnat',
    'rse_rfi_does_not_spill_dirty_frame_rnat',
    'rse_rfi_flushed_interrupted_frame_reads_backing_store',
    'rse_rfi_flushed_same_iip_uses_interrupted_frame',
    'rse_rfi_invalid_ifs_context_switch_drops_snapshot',
    'rse_rfi_invalid_ifs_exact_iip_keeps_guest_gr',
    'rse_rfi_invalid_ifs_same_bspstore_keeps_guest_gr',
    'rse_rfi_invalid_ifs_unchanged_stack_restores_call',
    'rse_rfi_loadrs_preserves_caller_locals_after_nested_return',
    'rse_rfi_loadrs_preserves_caller_locals_after_syscall_error',
    'rse_rfi_loadrs_preserves_gp_save_after_syscall_error',
    'rse_rfi_loadrs_preserves_high_sol_caller_local',
    'rse_rfi_loadrs_preserves_low_sol_caller_local',
    'rse_rfi_nested_handler_preserves_faulting_frame',
    'rse_rfi_repeated_cover_preserves_latest_dirty_partition',
    'rse_rfi_repeated_cover_uses_latest_current_frame',
    'rse_rfi_same_iip_preserves_interrupted_call_nat',
    'rse_rfi_selects_matching_outer_exception_frame',
    'rse_rfi_unmatched_context_keeps_guest_interruption_resources',
    'rse_rfi_user_context_preserves_loadrs_dirty_partition',
    'rse_rt_enables_protection_key_checks',
    'rse_rt_translates_with_dt_disabled',
    'rse_physical_spill_fault_sets_isr_rs',
    'rse_physical_target_fill_fault_sets_isr_rs_ir',
    'rse_spill_data_debug_sets_isr_rs',
    'rse_target_fill_data_debug_sets_isr_rs_ir',
    'rse_spill_fault_sets_isr_rs',
    'rse_tracked_return_redirties_reused_frame',
    'rse_untracked_return_redirties_restored_frame',
    'rse_untracked_return_restores_high_caller_local',
    'rse_untracked_return_resyncs_trimmed_rnat',
    'rse_untracked_return_uses_each_rnat_collection',
    'rse_rsc_pl_change_checks_rights_at_new_level',
    'rse_uses_rsc_pl_for_access_rights',
    'rse_write_only_rnat_store_preserves_backed_prefix',
    'rse_zero_sol_cover_return_restores_bsp_base',
    'stacked_gr_destination_out_of_frame',
)

CASE_METADATA = {
    'rse_spill_fault_sets_isr_rs': CaseMetadata(nonterminal_effect_loop=True),
    'rse_uses_rsc_pl_for_access_rights': CaseMetadata(nonterminal_effect_loop=True),
}

CASE_ALIASES = {
    'rse_rfi_backward_context_ignores_stale_exception_frame': test_rfi_backward_context_ignores_stale_exception_frame,
    'rse_rfi_cross_region_context_ignores_stale_exception_frame': test_rfi_cross_region_context_ignores_stale_exception_frame,
    'rse_rfi_unmatched_context_keeps_guest_interruption_resources': test_rfi_unmatched_context_keeps_interruption_resources,
}

CASES = bind_cases(GROUP, CASE_NAMES, globals(),
                   aliases=CASE_ALIASES,
                   metadata=CASE_METADATA)
