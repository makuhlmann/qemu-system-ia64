"""PAL procedure and firmware-contract microprograms."""

from __future__ import annotations

import os
import struct
import tempfile

from . import encoding as _enc
from .case import (CaseMetadata, CaseObservation, IA64Case, bind_cases)
from .encoding import (
    IA64_BREAK_VECTOR,
    IA64_CR_ITM,
    IA64_CR_ITV,
    IA64_EXCP_NONE,
    IA64_MERCED_DTR_COUNT,
    IA64_MERCED_ITR_COUNT,
    IA64_PSR_CPL3,
    IA64_PSR_DT,
    IA64_PSR_IC,
    IA64_PSR_MC,
    IA64_TR_COUNT,
    PAL_AR_IMPLEMENTED_HIGH,
    PAL_AR_IMPLEMENTED_LOW,
    PAL_BRAND_BUFFER,
    PAL_BRAND_INFO,
    PAL_BUS_GET_FEATURES,
    PAL_BUS_SET_FEATURES,
    PAL_CACHE_FLUSH,
    PAL_CACHE_INFO,
    PAL_CACHE_INFO_DATA_HINTS,
    PAL_CACHE_INFO_L0_2,
    PAL_CACHE_INFO_L0_D_1,
    PAL_CACHE_INFO_L0_I_1,
    PAL_CACHE_INFO_L1_D_1,
    PAL_CACHE_INFO_L1_D_2,
    PAL_CACHE_INFO_L1_I_1,
    PAL_CACHE_INFO_L1_I_2,
    PAL_CACHE_INFO_L2_U_1,
    PAL_CACHE_INFO_L2_U_2,
    PAL_CACHE_INIT,
    PAL_CACHE_LINE_INIT,
    PAL_CACHE_PROT_DATA_NONE,
    PAL_CACHE_PROT_INFO,
    PAL_CACHE_PROT_TAG_NONE_L0,
    PAL_CACHE_SHARED_INFO,
    PAL_CACHE_SUMMARY,
    PAL_COPY_BUFFER_ALIGN,
    PAL_COPY_BUFFER_SIZE,
    PAL_COPY_INFO,
    PAL_COPY_PAL,
    PAL_COPY_PROC,
    PAL_COPY_TARGET,
    PAL_CR_IMPLEMENTED_HIGH,
    PAL_CR_IMPLEMENTED_LOW,
    PAL_CR_READ_SIDE_EFFECT_HIGH,
    UINT64_MAX,
    PAL_DEBUG_INFO,
    PAL_FIXED_ADDR,
    PAL_FREQ_BASE,
    PAL_FREQ_RATIOS,
    PAL_HALT,
    PAL_HALT_INFO,
    PAL_HALT_INFO_BUFFER,
    PAL_HALT_LIGHT,
    PAL_HALT_LIGHT_INFO,
    PAL_HALT_STATE1_INFO,
    PAL_INSERTABLE_PAGE_SIZE_MASK,
    PAL_INTERRUPT_BLOCK_DEFAULT,
    PAL_IO_BLOCK_DEFAULT,
    PAL_IO_BLOCK_MERCED,
    PAL_LOGICAL_TO_PHYSICAL,
    PAL_MC_CLEAR_LOG,
    PAL_MC_DRAIN,
    PAL_MC_DYNAMIC_STATE,
    PAL_MC_ERROR_INFO,
    PAL_MC_EXPECTED,
    PAL_MC_REGISTER_MEM,
    PAL_MC_RESUME,
    PAL_MEM_ATTRIB,
    PAL_MEM_ATTRIB_WB_UC_UCE_WC_NATPAGE,
    PAL_MERCED_INSERTABLE_PAGE_SIZE_MASK,
    PAL_MERCED_PURGE_PAGE_SIZE_MASK,
    PAL_CACHE_INFO_MERCED_L0_D_1,
    PAL_CACHE_INFO_MERCED_L0_I_1,
    PAL_CACHE_INFO_MERCED_L0_I_2,
    PAL_CACHE_INFO_MERCED_L1_U_1,
    PAL_CACHE_INFO_MERCED_L1_U_2,
    PAL_CACHE_INFO_MERCED_L2_U_1,
    PAL_CACHE_INFO_MERCED_L2_U_2,
    PAL_VERSION_VALUE_MERCED,
    PAL_VM_INFO_MERCED_L0_D,
    PAL_VM_INFO_MERCED_L0_I,
    PAL_VM_INFO_MERCED_L1_D,
    PAL_MEM_FOR_TEST,
    PAL_PERF_BUFFER,
    PAL_PERF_MON_INFO,
    PAL_PLATFORM_ADDR,
    PAL_PLATFORM_INTERRUPT_BLOCK,
    PAL_PLATFORM_IO_BLOCK,
    PAL_PMI_ENTRYPOINT,
    PAL_PREFETCH_VIS,
    PAL_PROC_ENTRY,
    PAL_PROC_GET_FEATURES,
    PAL_PROC_SET_FEATURES,
    PAL_PTCE_INFO,
    PAL_PURGE_PAGE_SIZE_MASK,
    PAL_RATIO_8_1,
    PAL_RATIO_2_1,
    PAL_RATIO_13_2,
    PAL_RATIO_1_1,
    PAL_RATIO_12_2,
    PAL_REGISTER_INFO,
    PAL_RSE_INFO,
    PAL_SELF_TEST_STATE_TESTED,
    PAL_TEST_PROC,
    PAL_TR_TEST_IFA,
    PAL_TR_TEST_ITIR,
    PAL_TR_TEST_PTE,
    PAL_TR_VALID_ALL,
    PAL_VERSION,
    PAL_VERSION_VALUE,
    PAL_VIRTUAL_CODE_BASE,
    PAL_VIRTUAL_CODE_ENTRY,
    PAL_VIRTUAL_CODE_ENTRY_PA,
    PAL_VIRTUAL_CODE_PTE,
    PAL_VIRTUAL_ITIR,
    PAL_VIRTUAL_PROC_BASE,
    PAL_VIRTUAL_PROC_ENTRY,
    PAL_VIRTUAL_PROC_PTE,
    PAL_VIRTUAL_PSR,
    PAL_VIRTUAL_RR,
    PAL_VM_INFO,
    PAL_VM_INFO_L0,
    PAL_VM_INFO_L1,
    PAL_VM_PAGE_SIZE,
    PAL_VM_SUMMARY,
    PAL_VM_SUMMARY_INFO_1_MERCED,
    PAL_VM_SUMMARY_INFO_1,
    PAL_VM_SUMMARY_INFO_2,
    PAL_VM_SUMMARY_INFO_2_MERCED,
    PAL_VM_TR_READ,
    add,
    addl,
    adds,
    alloc,
    br_call,
    br_call_indirect,
    br_cond,
    br_indirect,
    br_ret,
    break_m,
    bundle_words,
    cmp_eq_imm,
    cmp_ltu_unc,
    cover_b,
    extr_u,
    flushrs_enc,
    itr_d,
    itr_i,
    ld8,
    ld8_fill_postinc,
    mov_b_gr,
    mov_gr_b,
    mov_gr_psr_full,
    mov_i_ar_gr,
    mov_m_ar_gr,
    mov_m_cr_gr,
    mov_m_gr_ar,
    mov_m_gr_cr,
    mov_m_imm_ar,
    mov_pfs_gr,
    mov_rr_write,
    movl_mlx,
    nop_b,
    nop_i,
    nop_m,
    pal_break,
    pal_call_program,
    pal_stacked_call_program,
    ptr_i,
    require_registers,
    rfi_to_gr,
    rsm,
    run_program_jit,
    setf_sig,
    srlz_i,
    srlz_d,
    ssm,
    st8,
    stf8,
    xchg,
)


test_pal_halt_light_wakes_on_due_itm = require_registers(
    "pal_halt_light_wakes_on_due_itm", [
        # GR9 to GR11 are defined return values, 0 for PAL_HALT_LIGHT.
        (0x10, 0x00, adds(3, 0xef, 0), adds(9, 1, 0),
         adds(10, 2, 0)),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, *movl_mlx(5, 0x200000)),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no
        # longer in the future -- a missed ITC==ITM equality never fires,
        # and a HALT waiting on it would never wake.
        (0x40, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x50, 0x00, nop_m(), add(4, 3, 5), adds(11, 3, 0)),
        (0x60, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x70, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x80, 0x01, nop_m(), cmp_ltu_unc(6, 7, 3, 4), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x40, qp=7)),
        (0xa0, *movl_mlx(28, PAL_HALT_LIGHT)),
        (0xb0, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0xc0, 0x10, mov_gr_psr_full(19), nop_i(),
         br_call(0, 0xc0, PAL_PROC_ENTRY)),
        (0xd0, 0x10, nop_m(), nop_i(),
         br_cond(0xd0, 0xd0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(),
         nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x3000, 0x10, nop_m(), adds(31, 0x5a, 0),
         br_cond(0x3000, 0x3010)),
        (0x3010, 0x10, nop_m(), nop_i(),
         br_cond(0x3010, 0x3010)),
    ], {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": 0,
        "r10": 0,
        "r11": 0,
        "r31": 0x5a,
    }, entry=0x10)

test_pal_halt_light_stops_at_pal_continuation = require_registers(
    "pal_halt_light_stops_at_pal_continuation", [
        (0x10, *movl_mlx(28, PAL_HALT_LIGHT)),
        (0x20, 0x10, nop_m(), nop_i(),
         br_call(0, 0x20, PAL_PROC_ENTRY)),
        (0x30, 0x00, nop_m(), adds(31, 0x5a, 0),
         nop_i()),
        (0x40, 0x10, nop_m(), nop_i(),
         br_cond(0x40, 0x40)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(),
         nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ], {
        "ip": PAL_PROC_ENTRY + 0x10,
        "halted": 1,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r31": 0,
    }, entry=0x10)

def _pal_halt_wakes_on_due_itm_program(state):
    return [
        (0x10, 0x00, adds(3, 0xef, 0), nop_i(),
         nop_i()),
        (0x20, 0x00, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(),
         nop_i()),
        (0x30, *movl_mlx(5, 0x200000)),
        # HAL-style arm (WSRV03 halia64 i64itm.s retry_itm_read): re-read
        # ITC after the ITM write and retry while the deadline is no
        # longer in the future -- a missed ITC==ITM equality never fires,
        # and a HALT waiting on it would never wake.
        (0x40, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x50, 0x00, nop_m(), add(4, 3, 5), nop_i()),
        (0x60, 0x00, mov_m_gr_cr(4, IA64_CR_ITM), nop_i(),
         nop_i()),
        (0x70, 0x02, mov_m_ar_gr(3, 44), nop_i(),
         nop_i()),
        (0x80, 0x01, nop_m(), cmp_ltu_unc(6, 7, 3, 4), nop_i()),
        (0x90, 0x10, nop_m(), nop_i(),
         br_cond(0x90, 0x40, qp=7)),
        (0xa0, *movl_mlx(28, PAL_HALT)),
        (0xb0, 0x00, nop_m(), addl(29, state, 0), addl(30, 0, 0)),
        (0xc0, *movl_mlx(19, (1 << 13) | (1 << 14))),
        (0xd0, 0x10, mov_gr_psr_full(19), addl(31, 0, 0),
         br_call(0, 0xd0, PAL_PROC_ENTRY)),
        (0xe0, 0x10, nop_m(), nop_i(),
         br_cond(0xe0, 0xe0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(),
         nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (0x3000, 0x10, nop_m(), adds(31, 0x5a, 0),
         br_cond(0x3000, 0x3010)),
        (0x3010, 0x10, nop_m(), nop_i(),
         br_cond(0x3010, 0x3010)),
    ]


test_pal_halt_wakes_on_due_itm = require_registers(
    "pal_halt_wakes_on_due_itm", _pal_halt_wakes_on_due_itm_program(1), {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": 0,
        "r31": 0x5a,
    }, entry=0x10)

# The rx2600's Madison has power state 2 and no state 1 (capture
# 2026-10-03, CPU-19).
test_pal_halt_state2_wakes_on_due_itm_madison = require_registers(
    "pal_halt_state2_wakes_on_due_itm_madison",
    _pal_halt_wakes_on_due_itm_program(2), {
        "ip": 0x3010,
        "exception": IA64_EXCP_NONE,
        "r8": 0,
        "r9": 0,
        "r31": 0x5a,
    }, entry=0x10, cpu="madison")

# PAL_HALT and PAL_HALT_LIGHT read the virtual clock.  Under -icount that is
# only allowed in the last instruction of a TB, and the break bundle of the
# PAL stub is followed by its br.ret: QEMU exited with "Bad icount read".
def _icount_case(name, case):
    def run(qemu):
        _enc.run_program(qemu, case.bundles, entry=0x10,
                         expected=case.expected, name=name,
                         icount="shift=0")
    return IA64Case(
        name=name, runner=run, bundles=case.bundles,
        expected=dict(case.expected),
        metadata=CaseMetadata(
            required_features=frozenset({"alat:full", "icount"})),
    )


test_pal_halt_light_stops_at_pal_continuation_icount = _icount_case(
    "pal_halt_light_stops_at_pal_continuation_icount",
    test_pal_halt_light_stops_at_pal_continuation)

test_pal_halt_wakes_on_due_itm_icount = _icount_case(
    "pal_halt_wakes_on_due_itm_icount", test_pal_halt_wakes_on_due_itm)

_pal_cache_flush_patch_low, _pal_cache_flush_patch_high = bundle_words(
    0x11, nop_m(), adds(21, 2, 0), br_cond(0x200, 0x280)
)

def _pal_cache_flush_rewrite_case(suffix, write):
    """Run the target, rewrite it, flush, and run it again.

    write lists bundles from 0x70 on that store r17 and r18 at r16.
    """
    after = 0x70 + 0x10 * len(write)
    return require_registers(
        "pal_cache_flush_invalidates_translated_target" + suffix, [
            (0x10, 0x10, nop_m(), nop_i(),
             br_cond(0x10, 0x200)),
            (0x40, *movl_mlx(16, 0x200)),
            (0x50, *movl_mlx(17, _pal_cache_flush_patch_low)),
            (0x60, *movl_mlx(18, _pal_cache_flush_patch_high)),
            *((0x70 + 0x10 * i, *bundle) for i, bundle in enumerate(write)),
            (after, 0x00, nop_m(), addl(28, PAL_CACHE_FLUSH, 0),
             addl(29, 4, 0)),
            (after + 0x10, 0x10, nop_m(), addl(30, 3, 0),
             br_call(0, after + 0x10, PAL_PROC_ENTRY)),
            (after + 0x20, 0x10, nop_m(), nop_i(),
             br_cond(after + 0x20, 0x200)),
            (0x200, 0x11, nop_m(), adds(20, 1, 20),
             br_cond(0x200, 0x40)),
            (0x280, 0x10, nop_m(), nop_i(),
             br_cond(0x280, 0x280)),
            (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
            (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
        ], {
            "ip": 0x280,
            "exception": IA64_EXCP_NONE,
            "r8": 0,
            "r20": 1,
            "r21": 2,
        }, entry=0x10)


# PAL_CACHE_FLUSH leaves the coherence of translated code to the write that
# changes it, so each kind of write is tried.
test_pal_cache_flush_invalidates_translated_target = \
    _pal_cache_flush_rewrite_case("", [
        (0x00, st8(16, 17), adds(19, 8, 16), nop_i()),
        (0x00, st8(19, 18), nop_i(), nop_i()),
    ])

test_pal_cache_flush_invalidates_translated_target_stf8 = \
    _pal_cache_flush_rewrite_case("_stf8", [
        (0x08, setf_sig(6, 17), setf_sig(7, 18), adds(19, 8, 16)),
        (0x08, stf8(16, 6), stf8(19, 7), nop_i()),
    ])

test_pal_cache_flush_invalidates_translated_target_xchg8 = \
    _pal_cache_flush_rewrite_case("_xchg8", [
        (0x00, xchg(3, 22, 16, 17), adds(19, 8, 16), nop_i()),
        (0x00, xchg(3, 23, 19, 18), nop_i(), nop_i()),
    ])

test_pal_cache_flush_invalidates_translated_target_rse = \
    _pal_cache_flush_rewrite_case("_rse", [
        (0x00, mov_m_gr_ar(0, 16), nop_i(), nop_i()),
        (0x02, flushrs_enc(), nop_i(), nop_i()),
        (0x00, mov_m_gr_ar(16, 18), nop_i(), nop_i()),
        (0x02, alloc(14, 2, 2, 0, 0), adds(32, 0, 17), adds(33, 0, 18)),
        (0x12, nop_m(), nop_b(), cover_b()),
        (0x02, flushrs_enc(), nop_i(), nop_i()),
    ])


def test_pal_cache_flush_keeps_translations(qemu):
    stats, output = run_program_jit(qemu, [
        (0x10, 0x00, nop_m(), addl(16, 5, 0), nop_i()),
        (0x20, 0x00, nop_m(), addl(28, PAL_CACHE_FLUSH, 0), addl(29, 4, 0)),
        (0x30, 0x10, nop_m(), addl(30, 3, 0),
         br_call(0, 0x30, PAL_PROC_ENTRY)),
        (0x40, 0x00, nop_m(), adds(16, -1, 16), nop_i()),
        (0x50, 0x00, nop_m(), cmp_eq_imm(1, 2, 0, 16), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x20, qp=2)),
        (0x70, 0x10, nop_m(), nop_i(), br_cond(0x70, 0x70)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], entry=0x10, terminal_ip=0x70)
    if stats.get("TB flush count") != 0:
        raise AssertionError(
            f"PAL_CACHE_FLUSH discarded reusable TBs:\n{output}")


# ── PAL tests ──

test_pal_version = require_registers("pal_version",
    pal_call_program(PAL_VERSION), {"ip": 0x30, "r28": PAL_VERSION, "r8": 0,
    "r9": PAL_VERSION_VALUE, "r10": PAL_VERSION_VALUE}, entry=0x10)

test_pal_version_reserved_arg = require_registers("pal_version_reserved_arg",
    pal_call_program(PAL_VERSION, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VERSION,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_rse_info = require_registers("pal_rse_info",
    pal_call_program(PAL_RSE_INFO),
    # hints{1:0} = 0: neither modelled generation implements eager RSE modes.
    {"ip": 0x30, "r28": PAL_RSE_INFO, "r8": 0, "r9": 96, "r10": 0},
    entry=0x10)

test_pal_rse_info_reserved_arg = require_registers("pal_rse_info_reserved_arg",
    pal_call_program(PAL_RSE_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_RSE_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_vm_summary = require_registers("pal_vm_summary",
    pal_call_program(PAL_VM_SUMMARY),
    {"ip": 0x30, "r28": PAL_VM_SUMMARY, "r8": 0,
    "r9": PAL_VM_SUMMARY_INFO_1, "r10": PAL_VM_SUMMARY_INFO_2}, entry=0x10)

test_pal_vm_summary_reserved_arg = require_registers(
    "pal_vm_summary_reserved_arg",
    pal_call_program(PAL_VM_SUMMARY, [(29, 0), (30, 0), (31, 1)]),
    {"ip": 0x60, "r28": PAL_VM_SUMMARY,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_summary = require_registers("pal_cache_summary",
    pal_call_program(PAL_CACHE_SUMMARY),
    {"ip": 0x30, "r28": PAL_CACHE_SUMMARY, "r8": 0,
    "r9": 3, "r10": 5}, entry=0x10)

test_pal_cache_summary_madison = require_registers(
    "pal_cache_summary_madison",
    pal_call_program(PAL_CACHE_SUMMARY),
    {"ip": 0x30, "r28": PAL_CACHE_SUMMARY, "r8": 0,
     "r9": 3, "r10": 4}, entry=0x10, cpu="madison")

test_pal_cache_summary_reserved_arg = require_registers(
    "pal_cache_summary_reserved_arg",
    pal_call_program(PAL_CACHE_SUMMARY, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_SUMMARY,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_info = require_registers("pal_cache_info",
    pal_call_program(PAL_CACHE_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_L0_I_1, "r10": PAL_CACHE_INFO_L0_2,
     "r11": 0}, entry=0x10)

test_pal_cache_info_l0_data = require_registers("pal_cache_info_l0_data",
    pal_call_program(PAL_CACHE_INFO, [(29, 0), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_L0_D_1, "r10": PAL_CACHE_INFO_L0_2,
     "r11": 0}, entry=0x10)

test_pal_cache_info_l1_data = require_registers(
    "pal_cache_info_l1_data",
    pal_call_program(PAL_CACHE_INFO, [(29, 1), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_L1_D_1, "r10": PAL_CACHE_INFO_L1_D_2,
     "r11": 0}, entry=0x10)

test_pal_cache_info_l1_instruction = require_registers(
    "pal_cache_info_l1_instruction",
    pal_call_program(PAL_CACHE_INFO, [(29, 1), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_L1_I_1, "r10": PAL_CACHE_INFO_L1_I_2,
     "r11": 0}, entry=0x10)

test_pal_cache_info_l2_unified = require_registers(
    "pal_cache_info_l2_unified",
    pal_call_program(PAL_CACHE_INFO, [(29, 2), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_L2_U_1, "r10": PAL_CACHE_INFO_L2_U_2,
     "r11": 0}, entry=0x10)

# The madison PAL_CACHE_INFO and PAL_CACHE_PROT_INFO words are the rx2600's
# (capture 2026-10-03, CPU-9 and CPU-10).
def _pal_cache_call(index, level, cache_type):
    return pal_call_program(index, [(29, level), (30, cache_type), (31, 0)])


test_pal_cache_info_madison_l0_instruction = require_registers(
    "pal_cache_info_madison_l0_instruction",
    _pal_cache_call(PAL_CACHE_INFO, 0, 1),
    {"ip": 0x60, "r8": 0, "r9": 0x010001ff07060406,
     "r10": 0x00310c0c00004000, "r11": 0}, entry=0x10, cpu="madison")

test_pal_cache_info_madison_l0_data = require_registers(
    "pal_cache_info_madison_l0_data",
    _pal_cache_call(PAL_CACHE_INFO, 0, 2),
    {"ip": 0x60, "r8": 0, "r9": 0x0100010307060400,
     "r10": 0x00310c0c00004000, "r11": 0}, entry=0x10, cpu="madison")

test_pal_cache_info_madison_l1_unified = require_registers(
    "pal_cache_info_madison_l1_unified",
    _pal_cache_call(PAL_CACHE_INFO, 1, 2),
    {"ip": 0x60, "r8": 0, "r9": 0x0802050707070803,
     "r10": 0x00310f0c00040000, "r11": 0}, entry=0x10, cpu="madison")

test_pal_cache_info_l2_unified_madison = require_registers(
    "pal_cache_info_l2_unified_madison",
    _pal_cache_call(PAL_CACHE_INFO, 2, 2),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0, "r9": 0x02020e0707070c03,
     "r10": 0x0031120c00300000, "r11": 0}, entry=0x10, cpu="madison")

test_pal_cache_prot_info_madison_l0_instruction = require_registers(
    "pal_cache_prot_info_madison_l0_instruction",
    _pal_cache_call(PAL_CACHE_PROT_INFO, 0, 1),
    {"ip": 0x60, "r8": 0, "r9": 0x4000000008000000, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_cache_prot_info_madison_l0_data = require_registers(
    "pal_cache_prot_info_madison_l0_data",
    _pal_cache_call(PAL_CACHE_PROT_INFO, 0, 2),
    {"ip": 0x60, "r8": 0, "r9": 0x441c4c2604800040, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_cache_prot_info_madison_l1_unified = require_registers(
    "pal_cache_prot_info_madison_l1_unified",
    _pal_cache_call(PAL_CACHE_PROT_INFO, 1, 2),
    {"ip": 0x60, "r8": 0, "r9": 0x481c4f230c700020, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_cache_prot_info_madison_l2_unified = require_registers(
    "pal_cache_prot_info_madison_l2_unified",
    _pal_cache_call(PAL_CACHE_PROT_INFO, 2, 2),
    {"ip": 0x60, "r8": 0, "r9": 0x4c7c52200c500080, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")


# config_info_1{63:48}: the load and store hint vectors (SDM Vol. 2 Tables
# 11-68 and 11-69).  Without hardware values, data and unified caches report
# the t1/nt1/nta loads and t1/nta stores that 245320-003 sec 5.9 and
# 251110-003 sec 5.4.2 list, and instruction caches report none.  The
# rx2600's Madison reports its own vectors per level (capture 2026-10-03).
def _pal_cache_info_hints_program(level, cache_type):
    return [
        (0x10, 0x00, nop_m(), addl(28, PAL_CACHE_INFO, 0), nop_i()),
        (0x20, 0x00, nop_m(), addl(29, level, 0), addl(30, cache_type, 0)),
        (0x30, 0x00, nop_m(), addl(31, 0, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, PAL_PROC_ENTRY)),
        (0x50, 0x00, nop_m(), extr_u(12, 9, 48, 16), nop_i()),
        (0x60, 0x10, nop_m(), nop_i(), br_cond(0x60, 0x60)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ]


test_pal_cache_info_hints_madison_l1_data = require_registers(
    "pal_cache_info_hints_madison_l1_data",
    _pal_cache_info_hints_program(0, 2),
    {"ip": 0x60, "r8": 0, "r12": 0x0100}, entry=0x10, cpu="madison")

test_pal_cache_info_hints_madison_l2_unified = require_registers(
    "pal_cache_info_hints_madison_l2_unified",
    _pal_cache_info_hints_program(1, 2),
    {"ip": 0x60, "r8": 0, "r12": 0x0802}, entry=0x10, cpu="madison")

test_pal_cache_info_hints_madison_l1_instruction = require_registers(
    "pal_cache_info_hints_madison_l1_instruction",
    _pal_cache_info_hints_program(0, 1),
    {"ip": 0x60, "r8": 0, "r12": 0x0100}, entry=0x10, cpu="madison")

test_pal_cache_info_hints_merced_l1_instruction = require_registers(
    "pal_cache_info_hints_merced_l1_instruction",
    _pal_cache_info_hints_program(0, 1),
    {"ip": 0x60, "r8": 0, "r12": 0}, entry=0x10, cpu="merced")

test_pal_cache_info_invalid = require_registers("pal_cache_info_invalid",
    pal_call_program(PAL_CACHE_INFO, [(29, 3), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_info_l2_unified_bad_type = require_registers(
    "pal_cache_info_l2_unified_bad_type",
    pal_call_program(PAL_CACHE_INFO, [(29, 2), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

# No processor generates the platform's clock (SDM Vol. 2 PAL_FREQ_BASE; the
# rx2600 answers -1, capture 2026-10-03 CPU-5).
_PAL_FREQ_BASE_ANSWER = {
    "ip": 0x30, "r28": PAL_FREQ_BASE, "r8": (-1 & 0xffffffffffffffff),
    "r9": 0, "r10": 0, "r11": 0,
}

test_pal_freq_base = require_registers(
    "pal_freq_base", pal_call_program(PAL_FREQ_BASE),
    _PAL_FREQ_BASE_ANSWER, entry=0x10)

test_pal_freq_ratios = require_registers("pal_freq_ratios",
    pal_call_program(PAL_FREQ_RATIOS),
    {"ip": 0x30, "r28": PAL_FREQ_RATIOS, "r8": 0,
    "r9": PAL_RATIO_8_1, "r10": PAL_RATIO_1_1,
    "r11": PAL_RATIO_8_1}, entry=0x10)

# The zx1 Itanium 2: a 200 MHz input clock, which is the bus clock, and the
# core and the ITC at 13/2 of it, as on the rx2600 (capture 2026-10-03).
test_pal_freq_ratios_madison = require_registers(
    "pal_freq_ratios_madison", pal_call_program(PAL_FREQ_RATIOS),
    {"ip": 0x30, "r28": PAL_FREQ_RATIOS, "r8": 0,
     "r9": PAL_RATIO_13_2, "r10": PAL_RATIO_1_1,
     "r11": PAL_RATIO_13_2}, entry=0x10, cpu="madison")

test_pal_freq_base_madison = require_registers(
    "pal_freq_base_madison", pal_call_program(PAL_FREQ_BASE),
    _PAL_FREQ_BASE_ANSWER, entry=0x10, cpu="madison")

# Regression: a PAL procedure returns its status in GR8; on hardware that
# register write clears the NaT bit.  r8-r11 are PAL *output* registers, so a
# caller may leave one NaT before the call -- the result must not come back NaT.
# (XP's SETUPLDR wedged on exactly this: a `st8 [r30]=r8` of the still-NaT PAL
# status raised NaT Consumption.)  Here r8 is forced NaT with an ld8.fill under
# ar.unat, then PAL_VERSION is called; r8 must be non-NaT afterwards.
test_pal_call_clears_return_reg_nat = require_registers(
    "pal_call_clears_return_reg_nat", [
        (0x10, 0x00, mov_m_imm_ar(36, 1), addl(6, 0x200, 0), nop_i()),
        (0x20, 0x08, ld8_fill_postinc(8, 6, 0), nop_i(), nop_i()),
        (0x30, 0x00, nop_m(), addl(28, PAL_VERSION, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, PAL_PROC_ENTRY)),
        (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x50)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
        (0x200, 0x00, 0, 0, 0),
    ], {
        "ip": 0x50,
        "r8": 0,
        "r8_nat": 0,
        "r9": PAL_VERSION_VALUE,
        "exception": IA64_EXCP_NONE,
    }, entry=0x10)

# --- Merced (original Itanium) model-differentiated PAL responses ----------
# 800 MHz core at 12/2 of the 133.33 MHz bus clock (249634-002 2.4.2,
# 248701-002 Table 5-4); the ITC counts processor clocks (245473-002).
test_pal_freq_ratios_merced = require_registers(
    "pal_freq_ratios_merced", pal_call_program(PAL_FREQ_RATIOS),
    {"ip": 0x30, "r28": PAL_FREQ_RATIOS, "r8": 0,
     "r9": PAL_RATIO_12_2, "r10": PAL_RATIO_1_1,
     "r11": PAL_RATIO_12_2}, entry=0x10, cpu="merced")

test_pal_freq_base_merced = require_registers(
    "pal_freq_base_merced", pal_call_program(PAL_FREQ_BASE),
    _PAL_FREQ_BASE_ANSWER, entry=0x10, cpu="merced")

# PAL_VM_SUMMARY reports the asymmetric 8 ITR / 48 DTR file.
test_pal_vm_summary_merced = require_registers(
    "pal_vm_summary_merced", pal_call_program(PAL_VM_SUMMARY),
    {"ip": 0x30, "r28": PAL_VM_SUMMARY, "r8": 0,
     "r9": PAL_VM_SUMMARY_INFO_1_MERCED,
     "r10": PAL_VM_SUMMARY_INFO_2_MERCED},
    entry=0x10, cpu="merced")

# The ITR and DTR files are bounded independently, so PAL_VM_TR_READ accepts
# index 8 as a DTR (48 implemented) and rejects it as an ITR (8 implemented).
# This pins the asymmetry behaviourally, independent of how vm_info_1 packs
# max_itr_entry and max_dtr_entry.
test_pal_vm_tr_read_merced_itr_bound = require_registers(
    "pal_vm_tr_read_merced_itr_bound",
    pal_stacked_call_program(PAL_VM_TR_READ, [IA64_MERCED_ITR_COUNT, 0,
                                              0x2000]),
    {"ip": 0x80, "r28": PAL_VM_TR_READ,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_vm_tr_read_merced_dtr_bound = require_registers(
    "pal_vm_tr_read_merced_dtr_bound",
    pal_stacked_call_program(PAL_VM_TR_READ, [IA64_MERCED_ITR_COUNT, 1,
                                              0x2000]),
    {"ip": 0x80, "r28": PAL_VM_TR_READ, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_vm_tr_read_merced_dtr_limit = require_registers(
    "pal_vm_tr_read_merced_dtr_limit",
    pal_stacked_call_program(PAL_VM_TR_READ, [IA64_MERCED_DTR_COUNT, 1,
                                              0x2000]),
    {"ip": 0x80, "r28": PAL_VM_TR_READ,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

# Merced cache hierarchy: 16 KB 4-way 32 B L1I/L1D, 96 KB 6-way 64 B unified
# write-back L2, 2 MB 4-way 64 B unified L3 as in the i2000 (245473-002 sec
# 4.1-4.4, 248701-002 sec 2.5.4).  The unified levels are reported on the
# data type only; the instruction type is an invalid argument there.
test_pal_cache_info_merced_l0_i = require_registers(
    "pal_cache_info_merced_l0_i",
    pal_call_program(PAL_CACHE_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_MERCED_L0_I_1,
     "r10": PAL_CACHE_INFO_MERCED_L0_I_2}, entry=0x10, cpu="merced")

test_pal_cache_info_merced_l0_d = require_registers(
    "pal_cache_info_merced_l0_d",
    pal_call_program(PAL_CACHE_INFO, [(29, 0), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_MERCED_L0_D_1,
     "r10": PAL_CACHE_INFO_MERCED_L0_I_2}, entry=0x10, cpu="merced")

test_pal_cache_info_merced_l1_unified = require_registers(
    "pal_cache_info_merced_l1_unified",
    pal_call_program(PAL_CACHE_INFO, [(29, 1), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_MERCED_L1_U_1,
     "r10": PAL_CACHE_INFO_MERCED_L1_U_2}, entry=0x10, cpu="merced")

test_pal_cache_info_merced_l1_instruction_invalid = require_registers(
    "pal_cache_info_merced_l1_instruction_invalid",
    pal_call_program(PAL_CACHE_INFO, [(29, 1), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_cache_info_merced_l2_unified = require_registers(
    "pal_cache_info_merced_l2_unified",
    pal_call_program(PAL_CACHE_INFO, [(29, 2), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INFO, "r8": 0,
     "r9": PAL_CACHE_INFO_MERCED_L2_U_1,
     "r10": PAL_CACHE_INFO_MERCED_L2_U_2}, entry=0x10, cpu="merced")

# Merced TCs: 64-entry ITLB holding the instruction TRs, 32-entry DTLB1 with
# none, 96-entry DTLB2 holding the data TRs, and no second instruction level
# (248701-002 sec 2.5.6).
test_pal_vm_info_merced_l0_instruction = require_registers(
    "pal_vm_info_merced_l0_instruction",
    pal_call_program(PAL_VM_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO, "r8": 0,
     "r9": PAL_VM_INFO_MERCED_L0_I,
     "r10": PAL_MERCED_INSERTABLE_PAGE_SIZE_MASK}, entry=0x10, cpu="merced")

test_pal_vm_info_merced_l0_data = require_registers(
    "pal_vm_info_merced_l0_data",
    pal_call_program(PAL_VM_INFO, [(29, 0), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO, "r8": 0,
     "r9": PAL_VM_INFO_MERCED_L0_D,
     "r10": PAL_MERCED_INSERTABLE_PAGE_SIZE_MASK}, entry=0x10, cpu="merced")

test_pal_vm_info_merced_l1_data = require_registers(
    "pal_vm_info_merced_l1_data",
    pal_call_program(PAL_VM_INFO, [(29, 1), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO, "r8": 0,
     "r9": PAL_VM_INFO_MERCED_L1_D,
     "r10": PAL_MERCED_INSERTABLE_PAGE_SIZE_MASK}, entry=0x10, cpu="merced")

test_pal_vm_info_merced_l1_instruction_invalid = require_registers(
    "pal_vm_info_merced_l1_instruction_invalid",
    pal_call_program(PAL_VM_INFO, [(29, 1), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

# Merced has neither 1 GB nor 4 GB pages for insertion, and takes 4 GB only
# for purges (245473-002 sec 4.7).
test_pal_vm_page_size_merced = require_registers(
    "pal_vm_page_size_merced", pal_call_program(PAL_VM_PAGE_SIZE),
    {"ip": 0x30, "r28": PAL_VM_PAGE_SIZE, "r8": 0,
     "r9": PAL_MERCED_INSERTABLE_PAGE_SIZE_MASK,
     "r10": PAL_MERCED_PURGE_PAGE_SIZE_MASK}, entry=0x10, cpu="merced")

# PAL 8.8.30 is the C2 stepping's firmware version (249720-009).
test_pal_version_merced = require_registers(
    "pal_version_merced", pal_call_program(PAL_VERSION),
    {"ip": 0x30, "r28": PAL_VERSION, "r8": 0,
     "r9": PAL_VERSION_VALUE_MERCED, "r10": PAL_VERSION_VALUE_MERCED},
    entry=0x10, cpu="merced")

# PAL_PREFETCH_VISIBILITY is required in the 2000 editions too, but with
# trans_type still reserved (245318-001 p.11-97, 245318-002 p.11-94).
test_pal_prefetch_vis_merced = require_registers(
    "pal_prefetch_vis_merced",
    pal_call_program(PAL_PREFETCH_VIS),
    {"ip": 0x30, "r28": PAL_PREFETCH_VIS,
     "r8": 0, "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_prefetch_vis_merced_trans_type_reserved = require_registers(
    "pal_prefetch_vis_merced_trans_type_reserved",
    pal_call_program(PAL_PREFETCH_VIS, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PREFETCH_VIS,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

# Procedures that post-date Merced return NOT_IMPLEMENTED on the merced model.
test_pal_cache_shared_info_merced_unimplemented = require_registers(
    "pal_cache_shared_info_merced_unimplemented",
    pal_call_program(PAL_CACHE_SHARED_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_SHARED_INFO,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_brand_info_merced_unimplemented = require_registers(
    "pal_brand_info_merced_unimplemented",
    pal_stacked_call_program(PAL_BRAND_INFO, [18, 0, 0]),
    {"ip": 0x80, "r28": PAL_BRAND_INFO,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

# The rx2600's Madison PAL (capture 2026-10-03, CPU-4): minimum 5.00 and
# current PAL_A 5.37, PAL_B 5.65, vendor 0xFF; no PAL_BRAND_INFO; and
# PAL_PREFETCH_VISIBILITY answers that remote processors need no call.
test_pal_version_madison = require_registers("pal_version_madison",
    pal_call_program(PAL_VERSION),
    {"ip": 0x30, "r28": PAL_VERSION, "r8": 0,
     "r9": 0x00000500ff000500, "r10": 0x00000537ff000565, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_brand_info_madison_unimplemented = require_registers(
    "pal_brand_info_madison_unimplemented",
    pal_stacked_call_program(PAL_BRAND_INFO, [0, 0x4000, 0]),
    {"ip": 0x80, "r28": PAL_BRAND_INFO,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_prefetch_vis_madison = require_registers("pal_prefetch_vis_madison",
    pal_call_program(PAL_PREFETCH_VIS),
    {"ip": 0x30, "r28": PAL_PREFETCH_VIS, "r8": 1, "r9": 0, "r10": 0,
     "r11": 0}, entry=0x10, cpu="madison")

# logical_to_physical is already montecito-only; confirm merced too is
# NOT_IMPLEMENTED (mirrors pal_logical_to_physical_madison_unimplemented).
test_pal_logical_to_physical_merced_unimplemented = require_registers(
    "pal_logical_to_physical_merced_unimplemented",
    pal_call_program(PAL_LOGICAL_TO_PHYSICAL,
                     [(29, 0xffffffffffffffff), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_LOGICAL_TO_PHYSICAL,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_freq_ratios_reserved_arg = require_registers(
    "pal_freq_ratios_reserved_arg",
    pal_call_program(PAL_FREQ_RATIOS, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_FREQ_RATIOS,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_vm_page_size = require_registers("pal_vm_page_size",
    pal_call_program(PAL_VM_PAGE_SIZE),
    {"ip": 0x30, "r28": PAL_VM_PAGE_SIZE, "r8": 0,
    "r9": PAL_INSERTABLE_PAGE_SIZE_MASK, "r10": PAL_PURGE_PAGE_SIZE_MASK},
    entry=0x10)

test_pal_vm_page_size_reserved_arg = require_registers(
    "pal_vm_page_size_reserved_arg",
    pal_call_program(PAL_VM_PAGE_SIZE, [(29, 0), (30, 0), (31, 1)]),
    {"ip": 0x60, "r28": PAL_VM_PAGE_SIZE,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_ptce_info = require_registers("pal_ptce_info",
    pal_call_program(PAL_PTCE_INFO),
    {"ip": 0x30, "r28": PAL_PTCE_INFO, "r8": 0,
     "r9": 0, "r10": (1 << 32) | 1,
     "r11": 0}, entry=0x10)

test_pal_ptce_info_reserved_arg = require_registers(
    "pal_ptce_info_reserved_arg",
    pal_call_program(PAL_PTCE_INFO, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PTCE_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_vm_info = require_registers("pal_vm_info",
    pal_call_program(PAL_VM_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO, "r8": 0,
     "r9": PAL_VM_INFO_L0, "r10": 1 << 12,
     "r11": 0}, entry=0x10)

test_pal_vm_info_l0_data = require_registers("pal_vm_info_l0_data",
    pal_call_program(PAL_VM_INFO, [(29, 0), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO, "r8": 0,
     "r9": PAL_VM_INFO_L0, "r10": 1 << 12,
     "r11": 0}, entry=0x10)

test_pal_vm_info_l1_data = require_registers("pal_vm_info_l1_data",
    pal_call_program(PAL_VM_INFO, [(29, 1), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO, "r8": 0,
     "r9": PAL_VM_INFO_L1, "r10": PAL_INSERTABLE_PAGE_SIZE_MASK,
     "r11": 0}, entry=0x10)

test_pal_vm_info_l1_instruction = require_registers(
    "pal_vm_info_l1_instruction",
    pal_call_program(PAL_VM_INFO, [(29, 1), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO, "r8": 0,
     "r9": PAL_VM_INFO_L1, "r10": PAL_INSERTABLE_PAGE_SIZE_MASK,
     "r11": 0}, entry=0x10)

test_pal_vm_info_l2_invalid = require_registers("pal_vm_info_l2_invalid",
    pal_call_program(PAL_VM_INFO, [(29, 2), (30, 2), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO,
     "r8": -2 & 0xffffffffffffffff, "r9": 0, "r10": 0,
     "r11": 0}, entry=0x10)

test_pal_vm_info_invalid = require_registers("pal_vm_info_invalid",
    pal_call_program(PAL_VM_INFO, [(29, 0), (30, 4), (31, 0)]),
    {"ip": 0x60, "r28": PAL_VM_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_vm_tr_read_dtr = require_registers("pal_vm_tr_read_dtr", [
    (0x10, *movl_mlx(18, PAL_TR_TEST_PTE)),
    (0x20, 0x00, nop_m(), addl(19, PAL_TR_TEST_IFA & ~0xfff, 0),
     nop_i()),
    (0x30, 0x00, nop_m(), addl(7, PAL_TR_TEST_ITIR, 0), addl(5, 5, 0)),
    (0x40, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
    (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
    (0x60, 0x00, itr_d(5, 18), nop_i(), nop_i()),
    (0x70, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
    (0x80, *movl_mlx(28, PAL_VM_TR_READ)),
    (0x90, *movl_mlx(32, PAL_VM_TR_READ)),
    (0xa0, 0x00, nop_m(), addl(33, 5, 0), addl(34, 1, 0)),
    (0xb0, 0x00, nop_m(), addl(35, 0x2000, 0), nop_i()),
    (0xc0, 0x10, nop_m(), nop_i(), br_call(0, 0xc0, PAL_PROC_ENTRY)),
    (0xd0, 0x00, nop_m(), addl(2, 0x2000, 0), nop_i()),
    (0xe0, 0x00, ld8(20, 2), adds(2, 8, 2), nop_i()),
    (0xf0, 0x00, ld8(21, 2), adds(2, 8, 2), nop_i()),
    (0x100, 0x00, ld8(22, 2), adds(2, 8, 2), nop_i()),
    (0x110, 0x00, ld8(23, 2), nop_i(), nop_i()),
    (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
    (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
    (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
], {"ip": 0x120, "r28": PAL_VM_TR_READ, "r8": 0,
    "r9": PAL_TR_VALID_ALL, "r10": 0, "r11": 0,
    "r20": PAL_TR_TEST_PTE, "r21": PAL_TR_TEST_ITIR,
    "r22": PAL_TR_TEST_IFA, "r23": PAL_TR_TEST_ITIR}, entry=0x10)

test_pal_vm_tr_read_max_dtr = require_registers("pal_vm_tr_read_max_dtr", [
        (0x10, *movl_mlx(18, PAL_TR_TEST_PTE)),
        (0x20, 0x00, nop_m(), addl(19, PAL_TR_TEST_IFA & ~0xfff, 0),
         nop_i()),
        (0x30, 0x00, mov_m_gr_cr(19, 20),
         addl(5, IA64_TR_COUNT - 1, 0), addl(7, PAL_TR_TEST_ITIR, 0)),
        (0x40, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x50, 0x00, itr_d(5, 18), nop_i(), nop_i()),
        (0x60, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x70, *movl_mlx(28, PAL_VM_TR_READ)),
        (0x80, *movl_mlx(32, PAL_VM_TR_READ)),
        (0x90, 0x00, nop_m(),
         addl(33, IA64_TR_COUNT - 1, 0), addl(34, 1, 0)),
        (0xa0, 0x00, nop_m(), addl(35, 0x2000, 0), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(), br_call(0, 0xb0, PAL_PROC_ENTRY)),
        (0xc0, 0x00, nop_m(), addl(2, 0x2000, 0), nop_i()),
        (0xd0, 0x00, ld8(20, 2), adds(2, 8, 2), nop_i()),
        (0xe0, 0x00, ld8(21, 2), adds(2, 8, 2), nop_i()),
        (0xf0, 0x00, ld8(22, 2), adds(2, 8, 2), nop_i()),
        (0x100, 0x00, ld8(23, 2), nop_i(), nop_i()),
        (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0x110)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {"ip": 0x110, "r28": PAL_VM_TR_READ, "r8": 0,
        "r9": PAL_TR_VALID_ALL, "r10": 0, "r11": 0,
        "r20": PAL_TR_TEST_PTE, "r21": PAL_TR_TEST_ITIR,
        "r22": PAL_TR_TEST_IFA, "r23": PAL_TR_TEST_ITIR}, entry=0x10)

test_pal_vm_tr_read_empty = require_registers("pal_vm_tr_read_empty",
    pal_stacked_call_program(PAL_VM_TR_READ, [4, 1, 0x2000]),
    {"ip": 0x80, "r28": PAL_VM_TR_READ, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_vm_tr_read_rejects_first_non_tr = require_registers(
    "pal_vm_tr_read_rejects_first_non_tr",
    pal_stacked_call_program(PAL_VM_TR_READ, [IA64_TR_COUNT, 1, 0x2000]),
    {"ip": 0x80, "r28": PAL_VM_TR_READ,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_vm_tr_read_invalid = require_registers("pal_vm_tr_read_invalid",
    pal_stacked_call_program(PAL_VM_TR_READ, [0, 2, 0x2000]),
    {"ip": 0x80, "r28": PAL_VM_TR_READ,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_vm_tr_read_misaligned_buffer = require_registers(
    "pal_vm_tr_read_misaligned_buffer",
    pal_stacked_call_program(PAL_VM_TR_READ, [0, 1, 0x2004]),
    {"ip": 0x80, "r28": PAL_VM_TR_READ,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

# The madison PAL_VM_SUMMARY, PAL_VM_INFO and PAL_VM_TR_READ answers are the
# rx2600's (capture 2026-10-03, CPU-7, CPU-8 and CPU-24).
test_pal_vm_summary_madison = require_registers(
    "pal_vm_summary_madison", pal_call_program(PAL_VM_SUMMARY),
    {"ip": 0x30, "r8": 0, "r9": 0x02043f3f020f1865, "r10": 0x183c,
     "r11": 0}, entry=0x10, cpu="madison")

test_pal_vm_info_madison_l0_instruction = require_registers(
    "pal_vm_info_madison_l0_instruction",
    pal_call_program(PAL_VM_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r8": 0, "r9": 0x202001, "r10": 0x155557000, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_vm_info_madison_l0_data = require_registers(
    "pal_vm_info_madison_l0_data",
    pal_call_program(PAL_VM_INFO, [(29, 0), (30, 2), (31, 0)]),
    {"ip": 0x60, "r8": 0, "r9": 0x202001, "r10": 0x155557000, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_vm_info_madison_l1_instruction = require_registers(
    "pal_vm_info_madison_l1_instruction",
    pal_call_program(PAL_VM_INFO, [(29, 1), (30, 1), (31, 0)]),
    {"ip": 0x60, "r8": 0, "r9": 0x400808001, "r10": 0x155557000, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_vm_info_madison_l1_data = require_registers(
    "pal_vm_info_madison_l1_data",
    pal_call_program(PAL_VM_INFO, [(29, 1), (30, 2), (31, 0)]),
    {"ip": 0x60, "r8": 0, "r9": 0x400808001, "r10": 0x155557000, "r11": 0},
    entry=0x10, cpu="madison")


def _pal_vm_tr_read_program(tr_type, insert):
    return [
        (0x10, *movl_mlx(18, PAL_TR_TEST_PTE)),
        (0x20, 0x00, nop_m(), addl(19, PAL_TR_TEST_IFA & ~0xfff, 0),
         nop_i()),
        (0x30, 0x00, nop_m(), addl(7, PAL_TR_TEST_ITIR, 0), addl(5, 5, 0)),
        (0x40, 0x00, mov_m_gr_cr(19, 20), nop_i(), nop_i()),
        (0x50, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0x60, 0x00, insert(5, 18), nop_i(), nop_i()),
        (0x70, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x80, *movl_mlx(28, PAL_VM_TR_READ)),
        (0x90, *movl_mlx(32, PAL_VM_TR_READ)),
        (0xa0, 0x00, nop_m(), addl(33, 5, 0), addl(34, tr_type, 0)),
        (0xb0, 0x00, nop_m(), addl(35, 0x2000, 0), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_call(0, 0xc0, PAL_PROC_ENTRY)),
        (0xd0, 0x00, nop_m(), addl(2, 0x2000, 0), nop_i()),
        (0xe0, 0x00, ld8(20, 2), adds(2, 8, 2), nop_i()),
        (0xf0, 0x00, ld8(21, 2), adds(2, 8, 2), nop_i()),
        (0x100, 0x00, ld8(22, 2), adds(2, 8, 2), nop_i()),
        (0x110, 0x00, ld8(23, 2), nop_i(), nop_i()),
        (0x120, 0x10, nop_m(), nop_i(), br_cond(0x120, 0x120)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ]


# An ITR reads back with no field valid and ar, pl, d and ma as 0; a DTR with
# pl, d and ma valid and ar as 0.  Neither RR word holds the page size.
test_pal_vm_tr_read_madison_itr = require_registers(
    "pal_vm_tr_read_madison_itr", _pal_vm_tr_read_program(0, itr_i),
    {"ip": 0x120, "r8": 0, "r9": 0, "r10": 0, "r11": 0,
     "r20": PAL_TR_TEST_PTE & ~0xfdc, "r21": PAL_TR_TEST_ITIR,
     "r22": PAL_TR_TEST_IFA, "r23": 0}, entry=0x10, cpu="madison")

test_pal_vm_tr_read_madison_dtr = require_registers(
    "pal_vm_tr_read_madison_dtr", _pal_vm_tr_read_program(1, itr_d),
    {"ip": 0x120, "r8": 0, "r9": 0xe, "r10": 0, "r11": 0,
     "r20": PAL_TR_TEST_PTE & ~0xe00, "r21": PAL_TR_TEST_ITIR,
     "r22": PAL_TR_TEST_IFA, "r23": 0}, entry=0x10, cpu="madison")

test_pal_vm_tr_read_madison_empty = require_registers(
    "pal_vm_tr_read_madison_empty",
    pal_stacked_call_program(PAL_VM_TR_READ, [4, 1, 0x2000]),
    {"ip": 0x80, "r8": 0, "r9": 0xe, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_proc_entry_virtual_itr = require_registers(
    "pal_proc_entry_virtual_itr", [
        (0x10, *movl_mlx(18, PAL_VIRTUAL_CODE_PTE)),
        (0x20, *movl_mlx(22, PAL_VIRTUAL_PROC_PTE)),
        (0x30, *movl_mlx(20, PAL_VIRTUAL_CODE_BASE)),
        (0x40, *movl_mlx(21, PAL_VIRTUAL_PROC_BASE)),
        (0x50, *movl_mlx(25, PAL_VIRTUAL_RR)),
        (0x60, 0x00, mov_rr_write(25, 21), nop_i(), nop_i()),
        (0x70, 0x00, srlz_i(), nop_i(), nop_i()),
        (0x80, 0x00, mov_m_gr_cr(20, 20), adds(7, PAL_VIRTUAL_ITIR, 0),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(7, 21), adds(5, 5, 0), nop_i()),
        (0xa0, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0xb0, 0x00, mov_m_gr_cr(21, 20), adds(6, 6, 0), nop_i()),
        (0xc0, 0x00, itr_i(6, 22), nop_i(), nop_i()),
        (0xd0, *movl_mlx(23, PAL_VIRTUAL_CODE_ENTRY)),
        (0xe0, *movl_mlx(24, PAL_VIRTUAL_PROC_ENTRY)),
        (0xf0, *movl_mlx(19, PAL_VIRTUAL_PSR)),
        (0x100, 0x00, nop_m(), mov_b_gr(7, 23), nop_i()),
        *rfi_to_gr(0x110, 19, 23),
        (PAL_VIRTUAL_CODE_ENTRY_PA, *movl_mlx(28, PAL_VERSION)),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x10, 0x00, nop_m(), mov_b_gr(7, 24),
         nop_i()),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x20, 0x10, nop_m(), nop_i(),
         br_call_indirect(0, 7)),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x30, 0x10, nop_m(), nop_i(),
         br_cond(PAL_VIRTUAL_CODE_ENTRY + 0x30,
                 PAL_VIRTUAL_CODE_ENTRY + 0x30)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": PAL_VIRTUAL_CODE_ENTRY + 0x30,
        "r28": PAL_VERSION,
        "r8": 0,
        "r9": PAL_VERSION_VALUE,
        "r10": PAL_VERSION_VALUE,
        "r11": 0,
    }, entry=0x10)

# A PAL entry's break belongs to the physical page it was fetched from: the
# same address on another page is an ordinary break.
_PAL_REMAP_IVA = 0x200000
_PAL_REMAP_VA = 0x500000
_PAL_REMAP_OTHER_PTE = 0x0010000000300661
test_pal_proc_break_follows_physical_page = require_registers(
    "pal_proc_break_follows_physical_page", [
        (0x10, *movl_mlx(16, _PAL_REMAP_IVA)),
        (0x20, *movl_mlx(17, 0x0010000000000661 | _PAL_REMAP_IVA)),
        (0x30, *movl_mlx(18, PAL_VIRTUAL_CODE_PTE)),
        (0x40, *movl_mlx(20, PAL_VIRTUAL_CODE_BASE)),
        (0x50, *movl_mlx(21, _PAL_REMAP_VA)),
        (0x60, *movl_mlx(22, PAL_VIRTUAL_PROC_PTE)),
        (0x70, *movl_mlx(25, PAL_VIRTUAL_RR)),
        (0x80, 0x00, mov_rr_write(25, 20), adds(7, PAL_VIRTUAL_ITIR, 0),
         nop_i()),
        (0x90, 0x00, mov_m_gr_cr(16, 2), adds(4, 4, 0), nop_i()),
        (0xa0, 0x00, srlz_i(), adds(5, 5, 0), adds(6, 6, 0)),
        (0xb0, 0x00, mov_m_gr_cr(7, 21), nop_i(), nop_i()),
        (0xc0, 0x00, mov_m_gr_cr(16, 20), nop_i(), nop_i()),
        (0xd0, 0x00, itr_i(4, 17), nop_i(), nop_i()),
        (0xe0, 0x00, mov_m_gr_cr(20, 20), nop_i(), nop_i()),
        (0xf0, 0x00, itr_i(5, 18), nop_i(), nop_i()),
        (0x100, 0x00, mov_m_gr_cr(21, 20), nop_i(), nop_i()),
        (0x110, 0x00, itr_i(6, 22), nop_i(), nop_i()),
        (0x120, *movl_mlx(23, PAL_VIRTUAL_CODE_ENTRY)),
        (0x130, *movl_mlx(24, _PAL_REMAP_VA + 0x60)),
        (0x140, *movl_mlx(19, PAL_VIRTUAL_PSR)),
        *rfi_to_gr(0x150, 19, 23),
        (PAL_VIRTUAL_CODE_ENTRY_PA, *movl_mlx(28, PAL_VERSION)),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x10, 0x00, nop_m(), mov_b_gr(7, 24),
         nop_i()),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x20, 0x10, nop_m(), nop_i(),
         br_call_indirect(0, 7)),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x30, *movl_mlx(26,
                                                     _PAL_REMAP_OTHER_PTE)),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x40, 0x00, ptr_i(21, 7),
         adds(14, 0, 9), adds(9, 0x77, 0)),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x50, 0x09, rsm(IA64_PSR_IC), srlz_i(),
         nop_i()),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x60, 0x00, mov_m_gr_cr(21, 20),
         nop_i(), nop_i()),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x70, 0x00, mov_m_gr_cr(7, 21),
         nop_i(), nop_i()),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x80, 0x00, itr_i(6, 26), nop_i(),
         nop_i()),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0x90, 0x09, ssm(IA64_PSR_IC), srlz_i(),
         nop_i()),
        (PAL_VIRTUAL_CODE_ENTRY_PA + 0xa0, 0x10, nop_m(), nop_i(),
         br_call_indirect(0, 7)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
        (0x300060, 0x0a, pal_break(), nop_m(), nop_i()),
        (0x300070, 0x10, nop_m(), nop_i(), br_ret(0)),
        (_PAL_REMAP_IVA + IA64_BREAK_VECTOR, 0x00, mov_m_cr_gr(15, 19),
         nop_i(), nop_i()),
        (_PAL_REMAP_IVA + IA64_BREAK_VECTOR + 0x10, 0x10, nop_m(), nop_i(),
         br_cond(_PAL_REMAP_IVA + IA64_BREAK_VECTOR + 0x10,
                 _PAL_REMAP_IVA + IA64_BREAK_VECTOR + 0x10)),
    ], {
        "ip": _PAL_REMAP_IVA + IA64_BREAK_VECTOR + 0x10,
        "r14": PAL_VERSION_VALUE,
        "r9": 0x77,
        "r15": _PAL_REMAP_VA + 0x60,
    }, entry=0x10)


# An OS loader switches cr.iva to its own table and back around each call of
# the firmware.  PAL answers under both, and no translated block is lost.
_pal_iva_switch_bundles = [
    (0x10, *movl_mlx(16, 0x200000)),
    (0x20, 0x00, mov_m_cr_gr(17, 2), adds(18, 4, 0), adds(20, 0, 0)),
    (0x30, 0x00, mov_m_gr_cr(16, 2), adds(28, PAL_VERSION, 0), nop_i()),
    (0x40, 0x10, srlz_i(), nop_i(), br_call(0, 0x40, PAL_PROC_ENTRY)),
    (0x50, 0x00, nop_m(), add(20, 20, 9), nop_i()),
    (0x60, 0x00, mov_m_gr_cr(17, 2), adds(28, PAL_VERSION, 0), nop_i()),
    (0x70, 0x10, srlz_i(), nop_i(), br_call(0, 0x70, PAL_PROC_ENTRY)),
    (0x80, 0x00, nop_m(), add(20, 20, 9), adds(18, -1, 18)),
    (0x90, 0x00, nop_m(), cmp_eq_imm(1, 2, 0, 18), nop_i()),
    (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0x30, qp=2)),
    (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
    (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
    (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
]

test_pal_answers_across_iva_switches = require_registers(
    "pal_answers_across_iva_switches", _pal_iva_switch_bundles, {
        "ip": 0xb0,
        "exception": IA64_EXCP_NONE,
        "r18": 0,
        "r20": (8 * PAL_VERSION_VALUE) & UINT64_MAX,
    }, entry=0x10)


def test_iva_switch_keeps_translations(qemu):
    stats, output = run_program_jit(qemu, _pal_iva_switch_bundles,
                                    entry=0x10, terminal_ip=0xb0)
    if stats.get("TB flush count") != 0:
        raise AssertionError(f"cr.iva switch discarded TBs:\n{output}")

test_pal_prefetch_vis = require_registers("pal_prefetch_vis",
    pal_call_program(PAL_PREFETCH_VIS),
    {"ip": 0x30, "r28": PAL_PREFETCH_VIS, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

# trans_type 1 (physical or mixed attributes) is defined as well.
test_pal_prefetch_vis_physical = require_registers(
    "pal_prefetch_vis_physical",
    pal_call_program(PAL_PREFETCH_VIS, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PREFETCH_VIS, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_prefetch_vis_reserved_arg = require_registers(
    "pal_prefetch_vis_reserved_arg",
    pal_call_program(PAL_PREFETCH_VIS, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PREFETCH_VIS,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_flush = require_registers("pal_cache_flush",
    pal_call_program(PAL_CACHE_FLUSH, [(29, 3), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_FLUSH, "r8": 0, "r9": 0, "r10": 0},
    entry=0x10)

test_pal_cache_flush_coherent_icache = require_registers(
    "pal_cache_flush_coherent_icache",
    pal_call_program(PAL_CACHE_FLUSH, [(29, 4), (30, 3), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_FLUSH, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_cache_flush_bad_type = require_registers(
    "pal_cache_flush_bad_type",
    pal_call_program(PAL_CACHE_FLUSH, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_FLUSH,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_flush_bad_operation = require_registers(
    "pal_cache_flush_bad_operation",
    pal_call_program(PAL_CACHE_FLUSH, [(29, 3), (30, 4), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_FLUSH,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_init = require_registers("pal_cache_init",
    pal_call_program(PAL_CACHE_INIT, [(29, 0), (30, 3), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_INIT, "r8": 0, "r9": 0, "r10": 0,
     "r11": 0}, entry=0x10)

test_pal_cache_init_invalid = require_registers("pal_cache_init_invalid",
    pal_call_program(PAL_CACHE_INIT, [(29, 0), (30, 3), (31, 2)]),
    {"ip": 0x60, "r28": PAL_CACHE_INIT,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_prot_info = require_registers("pal_cache_prot_info",
    pal_call_program(PAL_CACHE_PROT_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_PROT_INFO, "r8": 0,
     "r9": PAL_CACHE_PROT_DATA_NONE | (PAL_CACHE_PROT_TAG_NONE_L0 << 32),
     "r10": 0, "r11": 0}, entry=0x10)

test_pal_cache_prot_info_invalid = require_registers(
    "pal_cache_prot_info_invalid",
    pal_call_program(PAL_CACHE_PROT_INFO, [(29, 0), (30, 3), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_PROT_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_cache_prot_info_unified_bad_type = require_registers(
    "pal_cache_prot_info_unified_bad_type",
    pal_call_program(PAL_CACHE_PROT_INFO, [(29, 2), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_PROT_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mem_attrib = require_registers("pal_mem_attrib",
    pal_call_program(PAL_MEM_ATTRIB),
    {"ip": 0x30, "r28": PAL_MEM_ATTRIB, "r8": 0,
     "r9": PAL_MEM_ATTRIB_WB_UC_UCE_WC_NATPAGE, "r10": 0, "r11": 0},
    entry=0x10)

# NaTPage (ma 7) is architected (SDM Vol. 2 Table 4-11), so PAL_MEM_ATTRIB
# reports bit 7 on every model.
def _pal_mem_attrib_natpage_program():
    return [
        (0x10, 0x00, nop_m(), addl(28, PAL_MEM_ATTRIB, 0), nop_i()),
        (0x20, 0x10, nop_m(), nop_i(), br_call(0, 0x20, PAL_PROC_ENTRY)),
        (0x30, 0x00, nop_m(), extr_u(12, 9, 7, 1), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x40)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ]


test_pal_mem_attrib_natpage_madison = require_registers(
    "pal_mem_attrib_natpage_madison", _pal_mem_attrib_natpage_program(),
    {"ip": 0x40, "r8": 0, "r12": 1}, entry=0x10, cpu="madison")

test_pal_mem_attrib_natpage_merced = require_registers(
    "pal_mem_attrib_natpage_merced", _pal_mem_attrib_natpage_program(),
    {"ip": 0x40, "r8": 0, "r12": 1}, entry=0x10, cpu="merced")

test_pal_mem_attrib_reserved_arg = require_registers(
    "pal_mem_attrib_reserved_arg",
    pal_call_program(PAL_MEM_ATTRIB, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MEM_ATTRIB,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_bus_get_features = require_registers("pal_bus_get_features",
    pal_call_program(PAL_BUS_GET_FEATURES),
    {"ip": 0x30, "r28": PAL_BUS_GET_FEATURES, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_bus_get_features_reserved_arg = require_registers(
    "pal_bus_get_features_reserved_arg",
    pal_call_program(PAL_BUS_GET_FEATURES, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_BUS_GET_FEATURES,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_bus_set_features = require_registers("pal_bus_set_features",
    pal_call_program(PAL_BUS_SET_FEATURES, [(29, 0x1234), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_BUS_SET_FEATURES, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_bus_set_features_invalid = require_registers(
    "pal_bus_set_features_invalid",
    pal_call_program(PAL_BUS_SET_FEATURES, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_BUS_SET_FEATURES,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_proc_set_features = require_registers("pal_proc_set_features",
    pal_call_program(PAL_PROC_SET_FEATURES, [(29, 0x55), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_SET_FEATURES, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_proc_set_features_invalid = require_registers(
    "pal_proc_set_features_invalid",
    pal_call_program(PAL_PROC_SET_FEATURES, [(29, 0), (30, 0), (31, 1)]),
    {"ip": 0x60, "r28": PAL_PROC_SET_FEATURES,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_proc_get_features = require_registers("pal_proc_get_features",
    pal_call_program(PAL_PROC_GET_FEATURES),
    {"ip": 0x30, "r28": PAL_PROC_GET_FEATURES, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_proc_get_features_reserved_arg = require_registers(
    "pal_proc_get_features_reserved_arg",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 0), (31, 1)]),
    {"ip": 0x60, "r28": PAL_PROC_GET_FEATURES,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_proc_get_features_montecito_next_set = require_registers(
    "pal_proc_get_features_montecito_next_set",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 16), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_GET_FEATURES,
     "r8": 1, "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_proc_get_features_montecito_set18 = require_registers(
    "pal_proc_get_features_montecito_set18",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 18), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_GET_FEATURES,
     "r8": 0, "r9": 1 << 18, "r10": 1 << 18, "r11": 0}, entry=0x10)

test_pal_proc_get_features_montecito_beyond_max = require_registers(
    "pal_proc_get_features_montecito_beyond_max",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 19), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_GET_FEATURES,
     "r8": (-8 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

# The rx2600's feature sets (capture 2026-10-03, CPU-15 and CPU-16): set 0,
# sets 16 and 17, and -2 above them.  The HP zx1 firmware stops its boot
# when set 16 fails.
test_pal_proc_get_features_madison_beyond_max = require_registers(
    "pal_proc_get_features_madison_beyond_max",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 18), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_GET_FEATURES,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_proc_get_features_madison_set0 = require_registers(
    "pal_proc_get_features_madison_set0",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r8": 0, "r9": 0x1180c60000000000,
     "r10": 0x0000060000000000, "r11": 0x1180c00000000000},
    entry=0x10, cpu="madison")

test_pal_proc_get_features_madison_set16 = require_registers(
    "pal_proc_get_features_madison_set16",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 16), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_GET_FEATURES, "r8": 0,
     "r9": 0xef, "r10": 0xc8, "r11": 0xef}, entry=0x10, cpu="madison")

test_pal_proc_get_features_madison_set17 = require_registers(
    "pal_proc_get_features_madison_set17",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 17), (31, 0)]),
    {"ip": 0x60, "r8": 0, "r9": 0x7, "r10": 0, "r11": 0x7},
    entry=0x10, cpu="madison")

test_pal_bus_get_features_madison = require_registers(
    "pal_bus_get_features_madison", pal_call_program(PAL_BUS_GET_FEATURES),
    {"ip": 0x30, "r8": 0, "r9": 0xbdf0000060000000,
     "r10": 0x0000000040000000, "r11": 0xbdb0000040000000},
    entry=0x10, cpu="madison")


# A SET call, then the GET call that reads the state back.
def _pal_set_get_features_program(set_index, get_index, select, feature_set):
    return [
        (0x10, *movl_mlx(29, select)),
        (0x20, 0x00, nop_m(), addl(28, set_index, 0),
         addl(30, feature_set, 0)),
        (0x30, 0x00, nop_m(), addl(31, 0, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, PAL_PROC_ENTRY)),
        (0x50, 0x00, nop_m(), addl(28, get_index, 0), addl(29, 0, 0)),
        (0x60, 0x00, nop_m(), addl(30, feature_set, 0), addl(31, 0, 0)),
        (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, PAL_PROC_ENTRY)),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ]


# Only the controllable bits take a new value: bit 60 (CMCI promotion) does,
# bit 61 (not implemented) and the read-only bits 42 and 41 keep theirs.
test_pal_proc_set_features_madison_controllable = require_registers(
    "pal_proc_set_features_madison_controllable",
    _pal_set_get_features_program(PAL_PROC_SET_FEATURES,
                                  PAL_PROC_GET_FEATURES,
                                  (1 << 60) | (1 << 61), 0),
    {"ip": 0x80, "r8": 0, "r9": 0x1180c60000000000,
     "r10": 0x1000060000000000, "r11": 0x1180c00000000000},
    entry=0x10, cpu="madison")

test_pal_proc_set_features_madison_set16_readback = require_registers(
    "pal_proc_set_features_madison_set16_readback",
    _pal_set_get_features_program(PAL_PROC_SET_FEATURES,
                                  PAL_PROC_GET_FEATURES, 0x13, 16),
    {"ip": 0x80, "r8": 0, "r9": 0xef, "r10": 0x03, "r11": 0xef},
    entry=0x10, cpu="madison")

test_pal_bus_set_features_madison = require_registers(
    "pal_bus_set_features_madison",
    _pal_set_get_features_program(PAL_BUS_SET_FEATURES,
                                  PAL_BUS_GET_FEATURES,
                                  0xffffffffffffffff, 0),
    {"ip": 0x80, "r8": 0, "r9": 0xbdf0000060000000,
     "r10": 0xbdb0000040000000, "r11": 0xbdb0000040000000},
    entry=0x10, cpu="madison")

test_pal_proc_get_features_merced_beyond_max = require_registers(
    "pal_proc_get_features_merced_beyond_max",
    pal_call_program(PAL_PROC_GET_FEATURES, [(29, 0), (30, 16), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_GET_FEATURES,
     "r8": (-8 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

# A feature that cannot be set is ignored, so the call still succeeds.
test_pal_proc_set_features_madison_set16 = require_registers(
    "pal_proc_set_features_madison_set16",
    pal_call_program(PAL_PROC_SET_FEATURES, [(29, 0x48), (30, 16), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_SET_FEATURES, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10, cpu="madison")

test_pal_proc_set_features_merced_beyond_max = require_registers(
    "pal_proc_set_features_merced_beyond_max",
    pal_call_program(PAL_PROC_SET_FEATURES, [(29, 0x48), (30, 16), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PROC_SET_FEATURES,
     "r8": (-8 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

# Implementation-specific index the HP zx1 SAL_B needs (SDM Vol. 2 table 11-12).
test_pal_impl_proc_response_timeout = require_registers(
    "pal_impl_proc_response_timeout",
    pal_call_program(0x213, [(29, 0x1f), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": 0x213, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10, cpu="madison")

test_pal_impl_proc_response_timeout_merced = require_registers(
    "pal_impl_proc_response_timeout_merced",
    pal_call_program(0x213, [(29, 0x1f), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": 0x213,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_logical_to_physical_current = require_registers(
    "pal_logical_to_physical_current",
    pal_call_program(PAL_LOGICAL_TO_PHYSICAL,
                     [(29, 0xffffffffffffffff), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_LOGICAL_TO_PHYSICAL, "r8": 0,
     "r9": 1 | (1 << 16) | (1 << 32), "r10": 0, "r11": 0},
    entry=0x10)

# The logical address is the value that PAL_FIXED_ADDR returns on the described
# processor (SDM Vol. 2): the zx1 board numbers its processor slots 0, 6, 1, 7.
test_pal_logical_to_physical_multicore_thread = require_registers(
    "pal_logical_to_physical_multicore_thread",
    pal_call_program(PAL_LOGICAL_TO_PHYSICAL,
                     [(29, 3), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_LOGICAL_TO_PHYSICAL, "r8": 0,
     "r9": 4 | (2 << 16) | (2 << 32),
     "r10": 1 | (1 << 32), "r11": 7},
    entry=0x10, alat=None, smp="4,sockets=1,cores=2,threads=2")

test_pal_logical_to_physical_madison_unimplemented = require_registers(
    "pal_logical_to_physical_madison_unimplemented",
    pal_call_program(PAL_LOGICAL_TO_PHYSICAL,
                     [(29, 0xffffffffffffffff), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_LOGICAL_TO_PHYSICAL,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_cache_shared_info_single_thread = require_registers(
    "pal_cache_shared_info_single_thread",
    pal_call_program(PAL_CACHE_SHARED_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_SHARED_INFO, "r8": 0,
     "r9": 1, "r10": 0, "r11": 0}, entry=0x10)

test_pal_cache_shared_info_sibling_thread = require_registers(
    "pal_cache_shared_info_sibling_thread",
    pal_call_program(PAL_CACHE_SHARED_INFO, [(29, 2), (30, 2), (31, 1)]),
    {"ip": 0x60, "r28": PAL_CACHE_SHARED_INFO, "r8": 0,
     "r9": 2, "r10": 1, "r11": 6},
    entry=0x10, alat=None, smp="4,sockets=1,cores=2,threads=2")

test_pal_brand_info_string = require_registers(
    "pal_brand_info_string", [
        (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x20, *movl_mlx(28, PAL_BRAND_INFO)),
        (0x30, *movl_mlx(32, PAL_BRAND_INFO)),
        (0x40, *movl_mlx(33, 0)),
        (0x50, *movl_mlx(34, PAL_BRAND_BUFFER)),
        (0x60, *movl_mlx(35, 0)),
        (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, PAL_PROC_ENTRY)),
        (0x80, *movl_mlx(2, PAL_BRAND_BUFFER)),
        (0x90, 0x00, ld8(20, 2), nop_i(), nop_i()),
        (0xa0, 0x10, nop_m(), nop_i(), br_cond(0xa0, 0xa0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {"ip": 0xa0, "r28": PAL_BRAND_INFO, "r8": 0,
        "r9": len("QEMU Montecito-compatible IA-64 CPU 1.60GHz 24MB"),
        "r10": 0, "r11": 0,
        "r20": int.from_bytes(b"QEMU Mon", "little")}, entry=0x10)

test_pal_brand_info_frequency = require_registers(
    "pal_brand_info_frequency",
    pal_stacked_call_program(PAL_BRAND_INFO, [16, 0, 0]),
    {"ip": 0x80, "r28": PAL_BRAND_INFO, "r8": 0,
     "r9": 1600000000, "r10": 0, "r11": 0}, entry=0x10)

test_pal_brand_info_cache = require_registers(
    "pal_brand_info_cache",
    pal_stacked_call_program(PAL_BRAND_INFO, [17, 0, 0]),
    {"ip": 0x80, "r28": PAL_BRAND_INFO, "r8": 0,
     "r9": 24 * 1024 * 1024, "r10": 0, "r11": 0}, entry=0x10)

test_pal_brand_info_bus = require_registers(
    "pal_brand_info_bus",
    pal_stacked_call_program(PAL_BRAND_INFO, [18, 0, 0]),
    {"ip": 0x80, "r28": PAL_BRAND_INFO, "r8": 0,
     "r9": 533333333, "r10": 0, "r11": 0}, entry=0x10)

# Four IBR and four DBR pairs, as on the real processors (SDM Vol. 2 7.1.1).
test_pal_debug_info = require_registers("pal_debug_info",
    pal_call_program(PAL_DEBUG_INFO),
    {"ip": 0x30, "r28": PAL_DEBUG_INFO, "r8": 0,
     "r9": 4, "r10": 4, "r11": 0}, entry=0x10)

test_pal_debug_info_reserved_arg = require_registers(
    "pal_debug_info_reserved_arg",
    pal_call_program(PAL_DEBUG_INFO, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_DEBUG_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_register_info_application_implemented = require_registers(
    "pal_register_info_application_implemented",
    pal_call_program(PAL_REGISTER_INFO, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_REGISTER_INFO, "r8": 0,
     "r9": PAL_AR_IMPLEMENTED_LOW, "r10": PAL_AR_IMPLEMENTED_HIGH,
     "r11": 0}, entry=0x10)

# Requests 1 and 3 mark every unimplemented register: reading one faults,
# and the HP zx1 SAL's INIT handler reads every control register whose
# request-3 bit is clear.  The ignored ARs 48-63 and 112-127 read as 0
# without a fault.
test_pal_register_info_application_side_effects = require_registers(
    "pal_register_info_application_side_effects",
    pal_call_program(PAL_REGISTER_INFO, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_REGISTER_INFO, "r8": 0,
     "r9": ~PAL_AR_IMPLEMENTED_LOW & 0x0000ffffffffffff,
     "r10": ~PAL_AR_IMPLEMENTED_HIGH & 0x0000ffffffffffff, "r11": 0},
    entry=0x10)

test_pal_register_info_control_implemented = require_registers(
    "pal_register_info_control_implemented",
    pal_call_program(PAL_REGISTER_INFO, [(29, 2), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_REGISTER_INFO, "r8": 0,
     "r9": PAL_CR_IMPLEMENTED_LOW, "r10": PAL_CR_IMPLEMENTED_HIGH,
     "r11": 0}, entry=0x10)

test_pal_register_info_control_side_effects = require_registers(
    "pal_register_info_control_side_effects",
    pal_call_program(PAL_REGISTER_INFO, [(29, 3), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_REGISTER_INFO, "r8": 0,
     "r9": ~PAL_CR_IMPLEMENTED_LOW & UINT64_MAX,
     "r10": (~PAL_CR_IMPLEMENTED_HIGH & UINT64_MAX) |
            PAL_CR_READ_SIDE_EFFECT_HIGH, "r11": 0},
    entry=0x10)

# The rx2600's answers to the four requests (capture 2026-10-03, CPU-12).
def _pal_register_info_madison(name, request, low, high):
    return require_registers(
        name,
        pal_call_program(PAL_REGISTER_INFO, [(29, request), (30, 0), (31, 0)]),
        {"ip": 0x60, "r8": 0, "r9": low, "r10": high, "r11": 0},
        entry=0x10, cpu="madison")


test_pal_register_info_madison_ar_implemented = _pal_register_info_madison(
    "pal_register_info_madison_ar_implemented", 0,
    0x000011117f2f00ff, 0x7)
test_pal_register_info_madison_ar_side_effects = _pal_register_info_madison(
    "pal_register_info_madison_ar_side_effects", 1,
    0x0000eeee80d0ff00, 0x0000fffffffffff8)
test_pal_register_info_madison_cr_implemented = _pal_register_info_madison(
    "pal_register_info_madison_cr_implemented", 2,
    0x0000000003fb0307, 0x307ff)
test_pal_register_info_madison_cr_side_effects = _pal_register_info_madison(
    "pal_register_info_madison_cr_side_effects", 3,
    0xfffffffffc04fcf8, 0xfffffffffffcf802)

test_pal_register_info_invalid_request = require_registers(
    "pal_register_info_invalid_request",
    pal_call_program(PAL_REGISTER_INFO, [(29, 4), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_REGISTER_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_register_info_reserved_arg = require_registers(
    "pal_register_info_reserved_arg",
    pal_call_program(PAL_REGISTER_INFO, [(29, 0), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_REGISTER_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

def _pal_perf_mon_info_case(name, info, retired_mask, cpu=None,
                            pmc_mask=0x3fff):
    return require_registers(name, [
        (0x10, *movl_mlx(29, PAL_PERF_BUFFER)),
        (0x20, 0x00, nop_m(), addl(30, 0, 0), addl(31, 0, 0)),
        (0x30, 0x00, nop_m(), addl(28, PAL_PERF_MON_INFO, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, PAL_PROC_ENTRY)),
        (0x50, *movl_mlx(2, PAL_PERF_BUFFER)),
        (0x60, 0x00, ld8(20, 2), adds(2, 8, 2), nop_i()),
        (0x70, 0x00, ld8(21, 2), adds(2, 0x18, 2), nop_i()),
        (0x80, 0x00, ld8(22, 2), adds(2, 8, 2), nop_i()),
        (0x90, 0x00, ld8(23, 2), adds(2, 0x18, 2), nop_i()),
        (0xa0, 0x00, ld8(24, 2), adds(2, 0x20, 2), nop_i()),
        (0xb0, 0x00, ld8(25, 2), nop_i(), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {"ip": 0xc0, "r28": PAL_PERF_MON_INFO, "r8": 0,
        "r9": info, "r10": 0, "r11": 0,
        "r20": pmc_mask, "r21": 0, "r22": 0x3ffff, "r23": 0,
        "r24": 0xf0, "r25": retired_mask},
        entry=0x10, cpu=cpu)

test_pal_perf_mon_info = _pal_perf_mon_info_case(
    "pal_perf_mon_info", 0x08123004, 0xf0)

# 245320-003 Table 6-24: 32-bit counters.  Its retired mask of 10h is erratum
# 29 of 249720-009, fixed in PAL 8.8.30: PMD4 and PMD5 count them.
test_pal_perf_mon_info_merced = _pal_perf_mon_info_case(
    "pal_perf_mon_info_merced", 0x08122004, 0x30, cpu="merced")

# The rx2600: 47-bit counters and PMC0-15 (capture 2026-10-03, CPU-14).
test_pal_perf_mon_info_madison = _pal_perf_mon_info_case(
    "pal_perf_mon_info_madison", 0x08122f04, 0xf0, cpu="madison",
    pmc_mask=0xffff)

test_pal_perf_mon_info_bad_buffer = require_registers(
    "pal_perf_mon_info_bad_buffer",
    pal_call_program(PAL_PERF_MON_INFO,
                     [(29, PAL_PERF_BUFFER + 4), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PERF_MON_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_perf_mon_info_reserved_arg = require_registers(
    "pal_perf_mon_info_reserved_arg",
    pal_call_program(PAL_PERF_MON_INFO,
                     [(29, PAL_PERF_BUFFER), (30, 1), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PERF_MON_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_fixed_addr = require_registers("pal_fixed_addr",
    pal_call_program(PAL_FIXED_ADDR),
    {"ip": 0x30, "r28": PAL_FIXED_ADDR, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

# PAL_FIXED_ADDR returns the processor's geographic id, the value PALE_RESET
# hands SAL in GR33 (SDM vol. 2 11.2.2).  The board sets it per socket (the
# 460gx board's second socket is id 3); here the command line sets it.
test_pal_fixed_addr_geographic_id = require_registers(
    "pal_fixed_addr_geographic_id",
    pal_call_program(PAL_FIXED_ADDR),
    {"ip": 0x30, "r28": PAL_FIXED_ADDR, "r8": 0,
     "r9": 3, "r10": 0, "r11": 0}, entry=0x10,
    extra_args=("-global", "ia64-cpu.geographic-id=3"))

# PALE_RESET calls SALE_ENTRY twice on every processor (SDM vol. 2 11.2.1,
# 11.2.2): function RECOVERY_CHECK (3) with cr.iva = 0 and GR36 = PAL_RESET's
# return address, then, after SAL returns there, function RESET (0) with the
# PAL IVT in cr.iva and GR36 = the PAL authentication procedure.  A 64 KiB
# flash image's SALE_ENTRY branches to RAM code that records the first call,
# returns to GR36 through its uncacheable alias (bit 63 set, as the zx1 SAL_A
# does), and on the second call loads both calls' values into registers.
SALE_FLASH_BASE = 0xFFFF0000
SALE_FLASH_SIZE = 0x10000
SALE_ENTRY_ADDR = SALE_FLASH_BASE + 0x200
SALE_CODE = 0x1000
SALE_DATA = 0x2000
SALE_PAL_PROC = 0xFF100000
SALE_PAL_RESET_RETURN = 0xFF100020
SALE_PAL_RESET_IVT = 0xFF300000


def _sale_mii(address, slot0, slot1=None):
    return (address, 0x01, slot0, _enc.nop_i() if slot1 is None else slot1,
            _enc.nop_i())


def _sale_two_call_bundles():
    nop_m = _enc.nop_m()
    bundles = [
        # r2 = function; RECOVERY_CHECK goes to 0x1100, anything else 0x1200.
        _sale_mii(0x1000, nop_m, _enc.extr_u(2, 20, 0, 8)),
        _sale_mii(0x1010, nop_m, _enc.cmp_eq_imm(6, 7, 3, 2)),
        (0x1020, 0x11, nop_m, _enc.nop_i(), _enc.br_cond(0x1020, 0x1100, qp=6)),
        (0x1030, 0x11, nop_m, _enc.nop_i(), _enc.br_cond(0x1030, 0x1200)),
        # First call: store GR20, GR36, cr.iva, GR33; return to GR36 | bit 63.
        (0x1100, 0x05, *_enc.movl_mlx(3, SALE_DATA)[1:]),
        _sale_mii(0x1110, _enc.st8(3, 20)),
        _sale_mii(0x1120, nop_m, _enc.addl(3, 8, 3)),
        _sale_mii(0x1130, _enc.st8(3, 36)),
        _sale_mii(0x1140, nop_m, _enc.addl(3, 8, 3)),
        _sale_mii(0x1150, _enc.mov_m_cr_gr(2, 2)),
        _sale_mii(0x1160, _enc.st8(3, 2)),
        _sale_mii(0x1170, nop_m, _enc.addl(3, 8, 3)),
        _sale_mii(0x1180, _enc.st8(3, 33)),
        (0x1190, 0x05, *_enc.movl_mlx(2, 1 << 63)[1:]),
        _sale_mii(0x11a0, nop_m, _enc.or_reg(2, 2, 36)),
        _sale_mii(0x11b0, nop_m, _enc.mov_br_gr(6, 2)),
        (0x11c0, 0x11, nop_m, _enc.nop_i(), _enc.br_indirect(6)),
        # Second call: r8-r10, r2 = first GR20, GR36, cr.iva, GR33;
        # r11, r14, r15, r3 = the same now.
        (0x1200, 0x05, *_enc.movl_mlx(3, SALE_DATA)[1:]),
        _sale_mii(0x1210, _enc.ld8(8, 3)),
        _sale_mii(0x1220, nop_m, _enc.addl(3, 8, 3)),
        _sale_mii(0x1230, _enc.ld8(9, 3)),
        _sale_mii(0x1240, nop_m, _enc.addl(3, 8, 3)),
        _sale_mii(0x1250, _enc.ld8(10, 3)),
        _sale_mii(0x1260, nop_m, _enc.addl(3, 8, 3)),
        _sale_mii(0x1270, _enc.ld8(2, 3)),
        _sale_mii(0x1280, nop_m, _enc.or_reg(11, 20, 0)),
        _sale_mii(0x1290, nop_m, _enc.or_reg(14, 36, 0)),
        _sale_mii(0x12a0, _enc.mov_m_cr_gr(15, 2)),
        _sale_mii(0x12b0, nop_m, _enc.or_reg(3, 33, 0)),
        (0x12c0, 0x11, nop_m, _enc.nop_i(), _enc.br_cond(0x12c0, 0x12c0)),
    ]
    return bundles


def _sale_flash_image(indirect=False):
    image = bytearray(b"\xff" * SALE_FLASH_SIZE)
    fit = 0x100
    image[fit:fit + 8] = b"_FIT_   "
    struct.pack_into("<Q", image, fit + 8, 0x0100000000000001)
    if indirect:
        # Merced has no brl: it takes an Illegal Operation fault (SDM Vol 2
        # Part 2 7.4, Long Branch).
        entry = [_enc.movl_mlx(2, SALE_CODE),
                 (0x01, _enc.nop_m(), _enc.mov_br_gr(6, 2), _enc.nop_i()),
                 (0x11, _enc.nop_m(), _enc.nop_i(), _enc.br_indirect(6))]
    else:
        entry = [_enc.brl_cond_mlx(SALE_ENTRY_ADDR, SALE_CODE)]
    for i, bundle in enumerate(entry):
        low, high = _enc.bundle_words(*bundle)
        struct.pack_into("<QQ", image,
                         SALE_ENTRY_ADDR - SALE_FLASH_BASE + 16 * i,
                         low, high)
    struct.pack_into("<Q", image, SALE_FLASH_SIZE - 32,
                     (1 << 63) | (SALE_FLASH_BASE + fit))
    struct.pack_into("<Q", image, SALE_FLASH_SIZE - 24,
                     (1 << 63) | SALE_ENTRY_ADDR)
    return bytes(image)


SALE_TWO_CALL_EXPECTED = {
    "ip": 0x12c0,
    "r8": 3, "r9": SALE_PAL_RESET_RETURN, "r10": 0, "r2": 0,
    "r11": 0, "r14": SALE_PAL_PROC, "r15": SALE_PAL_RESET_IVT, "r3": 0,
}


def _sale_entry_two_calls(qemu):
    with tempfile.TemporaryDirectory(prefix="ia64-sale-") as tmpdir:
        flash = os.path.join(tmpdir, "flash.bin")
        with open(flash, "wb") as f:
            f.write(_sale_flash_image())
        _enc.run_program(qemu, _sale_two_call_bundles(),
                         entry=None,
                         expected=SALE_TWO_CALL_EXPECTED,
                         name="sale_entry_two_calls",
                         extra_args=("-bios", flash))


test_sale_entry_two_calls = IA64Case(
    name="sale_entry_two_calls", runner=_sale_entry_two_calls,
    bundles=tuple(tuple(b) for b in _sale_two_call_bundles()),
    expected=dict(SALE_TWO_CALL_EXPECTED),
    metadata=CaseMetadata(required_features=frozenset({"alat:full"})),
)


# The sdv board makes the same two calls (G21): its firmware's recovery check
# reads the J29 lines from the south bridge's GPIO block.
def _sale_entry_two_calls_sdv(qemu):
    with tempfile.TemporaryDirectory(prefix="ia64-sale-") as tmpdir:
        flash = os.path.join(tmpdir, "flash.bin")
        with open(flash, "wb") as f:
            f.write(_sale_flash_image(indirect=True))
        _enc.run_program(qemu, _sale_two_call_bundles(),
                         entry=None,
                         expected=SALE_TWO_CALL_EXPECTED,
                         name="sale_entry_two_calls_sdv",
                         machine="460gx", cpu="merced",
                         extra_args=("-bios", flash))


test_sale_entry_two_calls_sdv = IA64Case(
    name="sale_entry_two_calls_sdv", runner=_sale_entry_two_calls_sdv,
    bundles=tuple(tuple(b) for b in _sale_two_call_bundles()),
    expected=dict(SALE_TWO_CALL_EXPECTED),
    metadata=CaseMetadata(required_features=frozenset(
        {"alat:full", "machine:460gx", "cpu-model:merced"})),
)


# Code that ran from the firmware flash runs as programmed after the flash
# changed.  The branch uses the uncacheable alias, so no cache can hold the old
# bundle: a function in the last block returns 3 (r8), then a program cycle
# clears one bit of its immediate and it returns 1 (r9).  The part takes the
# cycle after BIOS_WEN (south bridge 4Eh bit 2) and the block's unlock.
_FLASH_CODE_BLOCK = (1 << 63) | SALE_FLASH_BASE
_FLASH_CODE_OFFSET = 0x1000
_FLASH_CODE = _FLASH_CODE_BLOCK | _FLASH_CODE_OFFSET
_FLASH_IO = (1 << 63) | 0xffffc000000
_IFB_SLOT = 3
_PCI_ADDRESS = _FLASH_IO | ((0xcf8 >> 2) << 12) | 0xcf8
_PCI_DATA_HIGH = _FLASH_IO | ((0xcfc >> 2) << 12) | 0xcfe
_FLASH_CODE_EXPECTED = {"exception": _enc.IA64_EXCP_NONE, "r8": 3, "r9": 1}


def _flash_code_bundle(value):
    words = _enc.bundle_words(0x11, _enc.nop_m(), _enc.adds(8, value, 0),
                              _enc.br_ret(0))
    return struct.pack("<QQ", *words)


def _flash_code_program():
    nop_m, nop_i = _enc.nop_m(), _enc.nop_i()
    old, new = _flash_code_bundle(3), _flash_code_bundle(1)
    (where,) = [i for i in range(16) if old[i] != new[i]]
    assert new[where] & ~old[where] == 0
    program = [
        (0x10, *_enc.movl_mlx(3, _FLASH_CODE)),
        _sale_mii(0x20, nop_m, _enc.mov_br_gr(6, 3)),
        (0x30, 0x11, nop_m, nop_i, _enc.br_call_indirect(0, 6)),
        _sale_mii(0x40, nop_m, _enc.adds(10, 0, 8)),
        (0x50, *_enc.movl_mlx(4, _PCI_ADDRESS)),
        (0x60, *_enc.movl_mlx(5, 0x80000000 | (_IFB_SLOT << 11) | 0x4c)),
        (0x70, *_enc.movl_mlx(6, _PCI_DATA_HIGH)),
        _sale_mii(0x80, _enc.st4(4, 5), _enc.addl(7, 0x0004, 0)),
        _sale_mii(0x90, _enc.st2(6, 7)),
        (0xa0, *_enc.movl_mlx(11, _FLASH_CODE_BLOCK)),
        _sale_mii(0xb0, nop_m, _enc.adds(12, 2, 11)),
        (0xc0, *_enc.movl_mlx(13, _FLASH_CODE + where)),
    ]
    ip = 0xd0
    for address, data in ((11, 0x91), (12, 0x00),               # unlock
                          (13, 0x40), (13, new[where]),         # program
                          (13, 0xff)):                          # read array
        program += [
            _sale_mii(ip, nop_m, _enc.addl(14, data, 0)),
            _sale_mii(ip + 0x10, _enc.st1_postinc(address, 14, 0)),
        ]
        ip += 0x20
    end = ip + 0x40
    return program + [
        _sale_mii(ip, _enc.mf()),
        _sale_mii(ip + 0x10, _enc.srlz_i()),
        (ip + 0x20, 0x11, nop_m, nop_i, _enc.br_call_indirect(0, 6)),
        _sale_mii(ip + 0x30, _enc.adds(9, 0, 8), _enc.adds(8, 0, 10)),
        (end, 0x10, nop_m, nop_i, _enc.br_cond(end, end)),
    ]


def _flash_code_reprogrammed(qemu):
    image = bytearray(_sale_flash_image(indirect=True))
    image[_FLASH_CODE_OFFSET:_FLASH_CODE_OFFSET + 16] = _flash_code_bundle(3)
    program = _flash_code_program()
    with tempfile.TemporaryDirectory(prefix="ia64-flash-") as tmpdir:
        flash = os.path.join(tmpdir, "flash.bin")
        with open(flash, "wb") as f:
            f.write(image)
        _enc.run_program(qemu, program,
                         expected={"ip": program[-1][0],
                                   **_FLASH_CODE_EXPECTED},
                         name="flash_code_reprogrammed",
                         machine="460gx", cpu="merced", alat=None,
                         extra_args=("-bios", flash))


test_flash_code_reprogrammed = IA64Case(
    name="flash_code_reprogrammed", runner=_flash_code_reprogrammed,
    bundles=tuple(tuple(b) for b in _flash_code_program()),
    expected=dict(_FLASH_CODE_EXPECTED),
)

test_pal_fixed_addr_reserved_arg = require_registers(
    "pal_fixed_addr_reserved_arg",
    pal_call_program(PAL_FIXED_ADDR, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_FIXED_ADDR,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_platform_addr_interrupt = require_registers(
    "pal_platform_addr_interrupt",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, PAL_PLATFORM_INTERRUPT_BLOCK),
                      (30, PAL_INTERRUPT_BLOCK_DEFAULT), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_platform_addr_ignores_bit63 = require_registers(
    "pal_platform_addr_ignores_bit63",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, PAL_PLATFORM_INTERRUPT_BLOCK),
                      (30, PAL_INTERRUPT_BLOCK_DEFAULT | (1 << 63)),
                      (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

# The I/O block is the top 64 MB of the processor's implemented physical
# address space (SDM vol. 2 11.2.2 leaves the address to the implementation;
# the HP zx1 firmware asks an Itanium 2 for 3_FFFF_FC00_0000).  Each model
# takes its own address; for the other one, PAL_PLATFORM_ADDR is a procedure
# that the processor does not implement (SDM vol. 2 page 2:442).
test_pal_platform_addr_io = require_registers(
    "pal_platform_addr_io",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, PAL_PLATFORM_IO_BLOCK),
                      (30, PAL_IO_BLOCK_DEFAULT), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_platform_addr_io_merced_address = require_registers(
    "pal_platform_addr_io_merced_address",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, PAL_PLATFORM_IO_BLOCK),
                      (30, PAL_IO_BLOCK_MERCED), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_platform_addr_io_merced = require_registers(
    "pal_platform_addr_io_merced",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, PAL_PLATFORM_IO_BLOCK),
                      (30, PAL_IO_BLOCK_MERCED), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10, cpu="merced")

test_pal_platform_addr_io_merced_rejects_itanium2 = require_registers(
    "pal_platform_addr_io_merced_rejects_itanium2",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, PAL_PLATFORM_IO_BLOCK),
                      (30, PAL_IO_BLOCK_DEFAULT), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_platform_addr_bad_type = require_registers(
    "pal_platform_addr_bad_type",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, 2), (30, PAL_INTERRUPT_BLOCK_DEFAULT), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_platform_addr_unmapped = require_registers(
    "pal_platform_addr_unmapped",
    pal_call_program(PAL_PLATFORM_ADDR,
                     [(29, PAL_PLATFORM_INTERRUPT_BLOCK),
                      (30, 0x200000), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PLATFORM_ADDR,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_clear_log = require_registers("pal_mc_clear_log",
    pal_call_program(PAL_MC_CLEAR_LOG, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_CLEAR_LOG, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)



def _pal_call_with_masked_ipi(index, delivery_mode, psr):
    """PAL call while an INIT or PMI from an IPI to itself is masked."""
    return [
        (0x10, *movl_mlx(19, psr)),
        (0x20, 0x00, nop_m(), adds(31, 0x50, 0), nop_i()),
        *rfi_to_gr(0x30, 19, 31),
        (0x50, *movl_mlx(2, (1 << 63) | PAL_INTERRUPT_BLOCK_DEFAULT)),
        (0x60, 0x00, nop_m(), addl(3, delivery_mode << 8, 0), nop_i()),
        (0x70, 0x01, st8(2, 3), nop_i(), nop_i()),
        (0x80, 0x00, nop_m(), addl(28, index, 0), addl(29, 0, 0)),
        (0x90, 0x00, nop_m(), addl(30, 0, 0), addl(31, 0, 0)),
        (0xa0, 0x10, nop_m(), nop_i(), br_call(0, 0xa0, PAL_PROC_ENTRY)),
        (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ]


# The halt ends on an unmasked or a masked INIT or PMI, and returns to its
# caller when the interruption stays masked (SDM Vol 2 PAL_HALT_LIGHT).
test_pal_halt_light_ends_on_masked_init = require_registers(
    "pal_halt_light_ends_on_masked_init",
    _pal_call_with_masked_ipi(PAL_HALT_LIGHT, 5, IA64_PSR_MC),
    {"ip": 0xb0, "exception": IA64_EXCP_NONE, "halted": 0, "r8": 0},
    entry=0x10)
test_pal_halt_light_ends_on_masked_pmi = require_registers(
    "pal_halt_light_ends_on_masked_pmi",
    _pal_call_with_masked_ipi(PAL_HALT_LIGHT, 2, 0),
    {"ip": 0xb0, "exception": IA64_EXCP_NONE, "halted": 0, "r8": 0},
    entry=0x10)

test_pal_mc_clear_log_reports_pending_init = require_registers(
    "pal_mc_clear_log_reports_pending_init",
    _pal_call_with_masked_ipi(PAL_MC_CLEAR_LOG, 5, IA64_PSR_MC),
    {"ip": 0xb0, "exception": IA64_EXCP_NONE, "r8": 0, "r9": 2, "r10": 0,
     "r11": 0}, entry=0x10)

# PAL_COPY_INFO as the vendor PAL_Bs answer it: the rx2600's Madison PAL
# (capture 2026-10-04, CPU-20) and the i2000's Merced PAL (bios130.BIN).
# platform_info has num_procs in bits 63:32 and num_iopics in bits 31:0.
def _pal_copy_info_case(name, args, status, size, align, cpu=None):
    return require_registers(name,
        pal_call_program(PAL_COPY_INFO,
                         [(29, args[0]), (30, args[1]), (31, args[2])]),
        {"ip": 0x60, "r28": PAL_COPY_INFO, "r8": status & UINT64_MAX,
         "r9": size, "r10": align, "r11": 0},
        entry=0x10, cpu=cpu)

test_pal_copy_info = _pal_copy_info_case(
    "pal_copy_info", (0, 0, 0), 0, PAL_COPY_BUFFER_SIZE,
    PAL_COPY_BUFFER_ALIGN)
test_pal_copy_info_merced = _pal_copy_info_case(
    "pal_copy_info_merced", (0, 0, 0), 0, 0x3a800, PAL_COPY_BUFFER_ALIGN,
    cpu="merced")
test_pal_copy_info_bad_type = _pal_copy_info_case(
    "pal_copy_info_bad_type", (2, 0, 0), -2, 0, 0)
test_pal_copy_info_platform_for_ia64 = _pal_copy_info_case(
    "pal_copy_info_platform_for_ia64", (0, 1, 0), -2, 0, 0)
test_pal_copy_info_mca_state_for_ia64 = _pal_copy_info_case(
    "pal_copy_info_mca_state_for_ia64", (0, 0, 0x400), -2, 0, 0)
test_pal_copy_info_ia32 = _pal_copy_info_case(
    "pal_copy_info_ia32", (1, (2 << 32) | 1, 0), 0, 0x8d000,
    PAL_COPY_BUFFER_ALIGN)
test_pal_copy_info_ia32_mca_state = _pal_copy_info_case(
    "pal_copy_info_ia32_mca_state", (1, (2 << 32) | 6, 0x400), 0, 0x92800,
    PAL_COPY_BUFFER_ALIGN)
test_pal_copy_info_ia32_merced = _pal_copy_info_case(
    "pal_copy_info_ia32_merced", (1, (2 << 32) | 1, 0), 0, 0x85000,
    PAL_COPY_BUFFER_ALIGN, cpu="merced")

# PAL_FIRMWARE_REGISTER (hw/ia64/ia64_vpc_abi.h): the project firmware's
# registration with the PAL emulation.  A record without the magic -- any
# other firmware using the index for its own PAL -- reads as not implemented.
PAL_FIRMWARE_REGISTER = 0x200
FW_REGISTRATION_MAGIC = 0x4752574634364149
FW_REGISTRATION_ADDR = 0x4000

test_pal_firmware_register_rejects_unknown_record = require_registers(
    "pal_firmware_register_rejects_unknown_record",
    pal_call_program(PAL_FIRMWARE_REGISTER, [(29, 0x10), (30, 64), (31, 0)]),
    {"ip": 0x60, "r28": PAL_FIRMWARE_REGISTER,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)


def _pal_firmware_register_program(words, size):
    program = [(0x10, *movl_mlx(16, FW_REGISTRATION_ADDR))]
    addr = 0x20
    for word in words:
        program.append((addr, *movl_mlx(17, word)))
        program.append((addr + 0x10, 0x00, st8(16, 17), adds(16, 8, 16),
                        nop_i()))
        addr += 0x20
    program += [
        (addr, 0x00, nop_m(), addl(28, PAL_FIRMWARE_REGISTER, 0), nop_i()),
        (addr + 0x10, *movl_mlx(29, FW_REGISTRATION_ADDR)),
        (addr + 0x20, 0x00, nop_m(), addl(30, size, 0), addl(31, 0, 0)),
        (addr + 0x30, 0x10, nop_m(), nop_i(),
         br_call(0, addr + 0x30, PAL_PROC_ENTRY)),
        (addr + 0x40, 0x10, nop_m(), nop_i(),
         br_cond(addr + 0x40, addr + 0x40)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ]
    return program, addr + 0x40


# The layout the machine's no-firmware entry state already registers.
_FW_REGISTRATION_WORDS = [
    FW_REGISTRATION_MAGIC, 0x100000, 0x100000, 0x108000,
    0x102000, 0x102020, 0x102040, 0x07e00000,
]
_register_ok, _register_ok_ip = _pal_firmware_register_program(
    _FW_REGISTRATION_WORDS, 64)
test_pal_firmware_register_accepts_record = require_registers(
    "pal_firmware_register_accepts_record", _register_ok,
    {"ip": _register_ok_ip, "r28": PAL_FIRMWARE_REGISTER,
     "r8": 0, "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

_register_short, _register_short_ip = _pal_firmware_register_program(
    _FW_REGISTRATION_WORDS, 56)
test_pal_firmware_register_rejects_short_record = require_registers(
    "pal_firmware_register_rejects_short_record", _register_short,
    {"ip": _register_short_ip, "r28": PAL_FIRMWARE_REGISTER,
     "r8": (-1 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

# The machine's no-firmware registration (_FW_REGISTRATION_WORDS): SAL entry
# stub, return stub and dispatch block.
_SAL_ENTRY = 0x102000
_SAL_RETURN = 0x102020
_SAL_BLOCK = 0x102040
_SAL_DISPATCHER = 0x103000
_SAL_STACK = 0x3fe07ff0
_SAL_BSTORE = 0x3fe00000
_SAL_NESTED_BSTORE = 0x3fe60000
_SAL_NESTED_STACK = 0x3fe63ff0


def _sal_call_program(call):
    """Writes the dispatch block, then runs call at 0x100."""
    program = [(0x10, *movl_mlx(16, _SAL_BLOCK))]
    addr = 0x20
    for word in (_SAL_DISPATCHER, 0x7777, _SAL_STACK, _SAL_BSTORE):
        program += [
            (addr, *movl_mlx(17, word)),
            (addr + 0x10, 0x00, st8(16, 17), adds(16, 8, 16), nop_i()),
        ]
        addr += 0x20
    return [
        *program,
        (addr, 0x00, nop_m(), addl(12, 0x9000, 0), addl(1, 0x5555, 0)),
        (addr + 0x10, 0x10, nop_m(), addl(30, 0, 0),
         br_cond(addr + 0x10, 0x100)),
        *call,
        (_SAL_ENTRY, 0x0a, break_m(0x100005), nop_m(), nop_i()),
        (_SAL_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
        (_SAL_RETURN, 0x0a, break_m(0x100006), nop_m(), nop_i()),
    ]


# A dispatcher that calls SAL again, as an INIT handler does in the middle of a
# call.  SAL_GET_STATE_INFO and others are re-entrant (SAL specification
# 245359-007 Table 9-2): the second call has its own stack and returns; a third
# one, which no handler can make, gets the error status.
test_sal_proc_nested_call_returns = require_registers(
    "sal_proc_nested_call_returns", [
        *_sal_call_program([
            (0x100, 0x10, nop_m(), nop_i(), br_call(0, 0x100, _SAL_ENTRY)),
            (0x110, 0x10, nop_m(), nop_i(), br_cond(0x110, 0x110)),
        ]),
        (_SAL_DISPATCHER, 0x01, nop_m(), adds(30, 1, 30), nop_i()),
        (_SAL_DISPATCHER + 0x10, 0x01, nop_m(), cmp_eq_imm(6, 7, 1, 30),
         nop_i()),
        (_SAL_DISPATCHER + 0x20, 0x10, nop_m(), nop_i(),
         br_cond(_SAL_DISPATCHER + 0x20, _SAL_DISPATCHER + 0x100, qp=7)),
        (_SAL_DISPATCHER + 0x30, 0x00, mov_m_ar_gr(23, 17), adds(20, 0, 12),
         mov_gr_b(24, 0)),
        (_SAL_DISPATCHER + 0x40, 0x00, nop_m(), mov_i_ar_gr(28, 64), nop_i()),
        (_SAL_DISPATCHER + 0x50, 0x10, nop_m(), nop_i(),
         br_call(0, _SAL_DISPATCHER + 0x50, _SAL_ENTRY)),
        (_SAL_DISPATCHER + 0x60, 0x01, nop_m(), adds(25, 0, 8),
         mov_b_gr(0, 24)),
        (_SAL_DISPATCHER + 0x70, 0x01, nop_m(), adds(8, 0x11, 0),
         mov_pfs_gr(28)),
        (_SAL_DISPATCHER + 0x80, 0x10, nop_m(), nop_i(), br_ret(0)),
        (_SAL_DISPATCHER + 0x100, 0x00, mov_m_ar_gr(22, 17), adds(21, 0, 12),
         mov_gr_b(26, 0)),
        (_SAL_DISPATCHER + 0x110, 0x00, nop_m(), mov_i_ar_gr(29, 64),
         nop_i()),
        (_SAL_DISPATCHER + 0x120, 0x10, nop_m(), nop_i(),
         br_call(0, _SAL_DISPATCHER + 0x120, _SAL_ENTRY)),
        (_SAL_DISPATCHER + 0x130, 0x01, nop_m(), adds(27, 0, 8),
         mov_b_gr(0, 26)),
        (_SAL_DISPATCHER + 0x140, 0x01, nop_m(), adds(8, 0x22, 0),
         mov_pfs_gr(29)),
        (_SAL_DISPATCHER + 0x150, 0x10, nop_m(), nop_i(), br_ret(0)),
    ], {
        "ip": 0x110,
        "exception": IA64_EXCP_NONE,
        "r1": 0x5555,
        "r8": 0x11,
        "r12": 0x9000,
        "r20": _SAL_STACK,
        "r21": _SAL_NESTED_STACK,
        "r22": _SAL_NESTED_BSTORE,
        "r23": _SAL_BSTORE,
        "r25": 0x22,
        "r27": (-3 & 0xffffffffffffffff),
        "r30": 2,
    }, entry=0x10)


# SAL is called at privilege level 0, with all of PSR.it, dt and rt or none of
# them (SAL specification 245359-007 9.1).
def _sal_bad_mode_case(name, psr):
    return require_registers(name, _sal_call_program([
        (0x100, *movl_mlx(19, psr)),
        (0x110, 0x00, nop_m(), adds(31, 0x140, 0), nop_i()),
        *rfi_to_gr(0x120, 19, 31),
        (0x140, 0x10, nop_m(), nop_i(), br_call(0, 0x140, _SAL_ENTRY)),
        (0x150, 0x10, nop_m(), nop_i(), br_cond(0x150, 0x150)),
    ]), {
        "ip": 0x150,
        "exception": IA64_EXCP_NONE,
        "r8": (-3 & 0xffffffffffffffff),
        "r9": 0,
        "r10": 0,
        "r11": 0,
        "r12": 0x9000,
        "r30": 0,
    }, entry=0x10)


test_sal_proc_cpl3_error = _sal_bad_mode_case(
    "sal_proc_cpl3_error", IA64_PSR_CPL3)
test_sal_proc_mixed_translation_error = _sal_bad_mode_case(
    "sal_proc_mixed_translation_error", IA64_PSR_DT)

test_pal_copy_pal_entry_callable = require_registers(
    "pal_copy_pal_entry_callable", [
        (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x20, *movl_mlx(28, PAL_COPY_PAL)),
        (0x30, *movl_mlx(32, PAL_COPY_PAL)),
        (0x40, *movl_mlx(33, PAL_COPY_TARGET | (1 << 63))),
        (0x50, *movl_mlx(34, PAL_COPY_BUFFER_SIZE)),
        (0x60, *movl_mlx(35, 0)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, PAL_PROC_ENTRY)),
        (0x80, *movl_mlx(28, PAL_VERSION)),
        (0x90, 0x00, nop_m(), addl(29, 0, 0), addl(30, 0, 0)),
        (0xa0, 0x10, nop_m(), addl(31, 0, 0),
         br_call(0, 0xa0, PAL_COPY_PROC)),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ],
    {"ip": 0xb0, "r28": PAL_VERSION, "r8": 0,
     "r9": PAL_VERSION_VALUE, "r10": PAL_VERSION_VALUE, "r11": 0},
    entry=0x10)

test_pal_copy_pal_ap_entry_callable = require_registers(
    "pal_copy_pal_ap_entry_callable", [
        (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x20, *movl_mlx(28, PAL_COPY_PAL)),
        (0x30, *movl_mlx(32, PAL_COPY_PAL)),
        (0x40, *movl_mlx(33, PAL_COPY_TARGET | (1 << 63))),
        (0x50, *movl_mlx(34, PAL_COPY_BUFFER_SIZE)),
        (0x60, *movl_mlx(35, 1)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, PAL_PROC_ENTRY)),
        (0x80, *movl_mlx(28, PAL_VERSION)),
        (0x90, 0x00, nop_m(), addl(29, 0, 0), addl(30, 0, 0)),
        (0xa0, 0x10, nop_m(), addl(31, 0, 0),
         br_call(0, 0xa0, PAL_COPY_PROC)),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(),
         br_ret(0)),
        (PAL_COPY_PROC, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_COPY_PROC + 0x10, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ],
    {"ip": 0xb0, "r28": PAL_VERSION, "r8": 0,
     "r9": PAL_VERSION_VALUE, "r10": PAL_VERSION_VALUE, "r11": 0},
    entry=0x10)

# The copy is memory, so a processor that has made no PAL_COPY_PAL call of its
# own also runs PAL through it (SDM Vol 2 rev 2.1 PAL_COPY_PAL; the zx1 HP SAL
# does this on its AP).  CPU 0 copies PAL and wakes CPU 1 with an IPI (PIB
# 0xFEE00000 + id << 12); CPU 1, powered off at the image base 0x100000 until
# then, calls PAL_VERSION at the copy.
test_pal_copy_pal_entry_callable_on_other_cpu = require_registers(
    "pal_copy_pal_entry_callable_on_other_cpu", [
        (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x20, *movl_mlx(28, PAL_COPY_PAL)),
        (0x30, *movl_mlx(32, PAL_COPY_PAL)),
        (0x40, *movl_mlx(33, PAL_COPY_TARGET | (1 << 63))),
        (0x50, *movl_mlx(34, PAL_COPY_BUFFER_SIZE)),
        (0x60, *movl_mlx(35, 0)),
        (0x70, 0x10, nop_m(), nop_i(),
         br_call(0, 0x70, PAL_PROC_ENTRY)),
        (0x80, *movl_mlx(2, (1 << 63) | 0xfee01000)),
        (0x90, 0x00, nop_m(), addl(3, 0xf0, 0), nop_i()),
        (0xa0, 0x00, st8(2, 3), nop_i(), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(),
         br_cond(0xb0, 0xb0)),
        (0x100000, *movl_mlx(28, PAL_VERSION)),
        (0x100010, 0x00, nop_m(), addl(29, 0, 0), addl(30, 0, 0)),
        (0x100020, 0x10, nop_m(), addl(31, 0, 0),
         br_call(0, 0x100020, PAL_COPY_PROC)),
        (0x100030, 0x10, nop_m(), nop_i(),
         br_cond(0x100030, 0x100030)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(),
         br_ret(0)),
    ],
    {"ip": 0x100030, "r28": PAL_VERSION, "r8": 0,
     "r9": PAL_VERSION_VALUE, "r10": PAL_VERSION_VALUE, "r11": 0},
    entry=0x10, alat=None, smp="2", state_cpu=1)

# Regression: the relocated PAL entry that pal_copy_pal writes must return via
# a plain branch (br.many b0), not br.ret.  Real firmware reaches a static PAL
# procedure at the relocated entry by a *plain* branch (br) without pushing a
# frame; a br.ret in the stub would pop the caller's frame and corrupt its
# stacked registers (observed with real SDV firmware).  This test relocates
# PAL, invokes PAL_VERSION at the relocated entry via a *plain* branch (b1,
# with the return in b0), and then reads the relocated return bundle back: its
# first word must be the br.many encoding (0x0000000100000011), never the
# br.ret encoding (0x0000000100000010).  See target/ia64/arch/pal.c
# pal_copy_pal and 64703dd.
test_pal_copy_pal_relocated_entry_plain_branch = require_registers(
    "pal_copy_pal_relocated_entry_plain_branch", [
        # Relocate PAL to PAL_COPY_TARGET (standard stacked call).
        (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
        (0x20, *movl_mlx(28, PAL_COPY_PAL)),
        (0x30, *movl_mlx(33, PAL_COPY_TARGET | (1 << 63))),
        (0x40, *movl_mlx(34, PAL_COPY_BUFFER_SIZE)),
        (0x50, *movl_mlx(35, 0)),
        (0x60, 0x10, nop_m(), nop_i(),
         br_call(0, 0x60, PAL_PROC_ENTRY)),
        # Invoke PAL_VERSION at the relocated entry via a plain branch: b1 is
        # the entry, b0 is the return (0xd0); no frame is pushed.
        (0x70, *movl_mlx(28, PAL_VERSION)),
        (0x80, *movl_mlx(7, PAL_COPY_PROC)),
        (0x90, 0x00, nop_m(), mov_b_gr(1, 7), nop_i()),
        (0xa0, *movl_mlx(7, 0xd0)),
        (0xb0, 0x00, nop_m(), mov_b_gr(0, 7), nop_i()),
        (0xc0, 0x10, nop_m(), nop_i(), br_indirect(1)),
        # Read the relocated return bundle back and check it is br.many.
        (0xd0, *movl_mlx(5, PAL_COPY_PROC + 0x10)),
        (0xe0, 0x00, ld8(6, 5), nop_i(), nop_i()),
        (0xf0, 0x10, nop_m(), nop_i(), br_cond(0xf0, 0xf0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ],
    {"ip": 0xf0, "r6": 0x0000000100000011, "r28": PAL_VERSION, "r8": 0,
     "r9": PAL_VERSION_VALUE, "r10": PAL_VERSION_VALUE, "r11": 0},
    entry=0x10)

test_pal_copy_pal_bad_alloc = require_registers("pal_copy_pal_bad_alloc",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [PAL_COPY_TARGET, PAL_COPY_BUFFER_SIZE - 1, 0]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_copy_pal_bad_alignment = require_registers(
    "pal_copy_pal_bad_alignment",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [PAL_COPY_TARGET + 0x20,
                              PAL_COPY_BUFFER_SIZE, 0]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

# The copy is 256 KB aligned, PAL_PROC is 0x8010 into it, and the target
# must lie in the implemented physical space (Madison 50 bits, Merced 44).
test_pal_copy_pal_proc_offset = require_registers(
    "pal_copy_pal_proc_offset",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [PAL_COPY_TARGET, PAL_COPY_BUFFER_SIZE, 1]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": 0, "r9": PAL_COPY_PROC - PAL_COPY_TARGET, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_copy_pal_bad_256k_alignment = require_registers(
    "pal_copy_pal_bad_256k_alignment",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [PAL_COPY_TARGET + 0x1000,
                              PAL_COPY_BUFFER_SIZE, 1]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_copy_pal_negative_alloc = require_registers(
    "pal_copy_pal_negative_alloc",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [PAL_COPY_TARGET, 1 << 63, 1]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_copy_pal_unimplemented_target = require_registers(
    "pal_copy_pal_unimplemented_target",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [(1 << 50) | PAL_COPY_TARGET,
                              PAL_COPY_BUFFER_SIZE, 1]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_copy_pal_unimplemented_target_merced = require_registers(
    "pal_copy_pal_unimplemented_target_merced",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [(1 << 44) | PAL_COPY_TARGET, 0x3a800, 1]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_copy_pal_merced_size = require_registers(
    "pal_copy_pal_merced_size",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [PAL_COPY_TARGET, 0x3a800, 1]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": 0, "r9": PAL_COPY_PROC - PAL_COPY_TARGET, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_copy_pal_bad_processor = require_registers(
    "pal_copy_pal_bad_processor",
    pal_stacked_call_program(PAL_COPY_PAL,
                             [PAL_COPY_TARGET, PAL_COPY_BUFFER_SIZE, 2]),
    {"ip": 0x80, "r28": PAL_COPY_PAL,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_halt_info = require_registers("pal_halt_info", [
    (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
    (0x20, *movl_mlx(28, PAL_HALT_INFO)),
    (0x30, *movl_mlx(32, PAL_HALT_INFO)),
    (0x40, *movl_mlx(33, PAL_HALT_INFO_BUFFER)),
    (0x50, *movl_mlx(34, 0)),
    (0x60, *movl_mlx(35, 0)),
    (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, PAL_PROC_ENTRY)),
    (0x80, *movl_mlx(2, PAL_HALT_INFO_BUFFER)),
    (0x90, 0x00, ld8(20, 2), adds(2, 8, 2), nop_i()),
    (0xa0, 0x00, ld8(21, 2), adds(2, 0x30, 2), nop_i()),
    (0xb0, 0x00, ld8(22, 2), nop_i(), nop_i()),
    (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
    (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
    (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
], {"ip": 0xc0, "r28": PAL_HALT_INFO, "r8": 0,
    "r9": 0, "r10": 0, "r11": 0,
    "r20": PAL_HALT_LIGHT_INFO, "r21": PAL_HALT_STATE1_INFO, "r22": 0},
    entry=0x10)

# The rx2600's power states (capture 2026-10-03, CPU-19): 0 and 2, coherent,
# 35 W, entry 9000 and 14000 cycles, exit 8700; state 1 is not implemented.
test_pal_halt_info_madison = require_registers("pal_halt_info_madison", [
    (0x10, 0x00, nop_m(), alloc(2, 4, 0, 0, 0), nop_i()),
    (0x20, *movl_mlx(28, PAL_HALT_INFO)),
    (0x30, *movl_mlx(32, PAL_HALT_INFO)),
    (0x40, *movl_mlx(33, PAL_HALT_INFO_BUFFER)),
    (0x50, *movl_mlx(34, 0)),
    (0x60, *movl_mlx(35, 0)),
    (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, PAL_PROC_ENTRY)),
    (0x80, *movl_mlx(2, PAL_HALT_INFO_BUFFER)),
    (0x90, 0x00, ld8(20, 2), adds(2, 8, 2), nop_i()),
    (0xa0, 0x00, ld8(21, 2), adds(2, 8, 2), nop_i()),
    (0xb0, 0x00, ld8(22, 2), nop_i(), nop_i()),
    (0xc0, 0x10, nop_m(), nop_i(), br_cond(0xc0, 0xc0)),
    (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
    (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
], {"ip": 0xc0, "r8": 0, "r9": 0, "r10": 0, "r11": 0,
    "r20": 0x300088b8232821fc, "r21": 0, "r22": 0x300088b836b021fc},
    entry=0x10, cpu="madison")

test_pal_halt_state1_invalid_madison = require_registers(
    "pal_halt_state1_invalid_madison",
    pal_call_program(PAL_HALT, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0,
     "r11": 0}, entry=0x10, cpu="madison")

test_pal_halt_invalid_state = require_registers("pal_halt_invalid_state",
    pal_call_program(PAL_HALT, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_HALT,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_halt_reserved_arg = require_registers("pal_halt_reserved_arg",
    pal_call_program(PAL_HALT, [(29, 1), (30, 0), (31, 1)]),
    {"ip": 0x60, "r28": PAL_HALT,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_halt_info_bad_buffer = require_registers(
    "pal_halt_info_bad_buffer",
    pal_stacked_call_program(PAL_HALT_INFO,
                             [PAL_HALT_INFO_BUFFER + 4, 0, 0]),
    {"ip": 0x80, "r28": PAL_HALT_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_halt_info_reserved_arg = require_registers(
    "pal_halt_info_reserved_arg",
    pal_stacked_call_program(PAL_HALT_INFO, [PAL_HALT_INFO_BUFFER, 1, 0]),
    {"ip": 0x80, "r28": PAL_HALT_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_drain = require_registers("pal_mc_drain",
    pal_call_program(PAL_MC_DRAIN),
    {"ip": 0x30, "r28": PAL_MC_DRAIN, "r8": 0, "r9": 0, "r10": 0},
    entry=0x10)

test_pal_mc_drain_reserved_arg = require_registers(
    "pal_mc_drain_reserved_arg",
    pal_call_program(PAL_MC_DRAIN, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_DRAIN,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_expected = require_registers("pal_mc_expected",
    pal_call_program(PAL_MC_EXPECTED, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_EXPECTED, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_mc_dynamic_state_empty = require_registers(
    "pal_mc_dynamic_state_empty",
    pal_call_program(PAL_MC_DYNAMIC_STATE, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_DYNAMIC_STATE, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_mc_dynamic_state_empty_aligned_offset = require_registers(
    "pal_mc_dynamic_state_empty_aligned_offset",
    pal_call_program(PAL_MC_DYNAMIC_STATE, [(29, 8), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_DYNAMIC_STATE, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_mc_dynamic_state_bad_offset = require_registers(
    "pal_mc_dynamic_state_bad_offset",
    pal_call_program(PAL_MC_DYNAMIC_STATE, [(29, 4), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_DYNAMIC_STATE,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_dynamic_state_reserved_arg = require_registers(
    "pal_mc_dynamic_state_reserved_arg",
    pal_call_program(PAL_MC_DYNAMIC_STATE, [(29, 0), (30, 0), (31, 1)]),
    {"ip": 0x60, "r28": PAL_MC_DYNAMIC_STATE,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_error_info_map_empty = require_registers(
    "pal_mc_error_info_map_empty",
    pal_call_program(PAL_MC_ERROR_INFO, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_ERROR_INFO,
     "r8": (-6 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_error_info_structure_empty = require_registers(
    "pal_mc_error_info_structure_empty",
    pal_call_program(PAL_MC_ERROR_INFO, [(29, 2), (30, 1 << 8), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_ERROR_INFO,
     "r8": (-6 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

# info_index 1 on Madison: the processor state parameter of a corrected event
# with every state group valid, also with no machine check, and mn once a
# min-state area is registered (rx2600 capture 2026-10-03, CPU-21: 0xFFF61020
# under the vendor SAL).  Merced has no such evidence and keeps -6.
test_pal_mc_error_info_psp_madison = require_registers(
    "pal_mc_error_info_psp_madison",
    pal_call_program(PAL_MC_ERROR_INFO, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_ERROR_INFO,
     "r8": 0, "r9": 0xfff61000, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_mc_error_info_psp_merced = require_registers(
    "pal_mc_error_info_psp_merced",
    pal_call_program(PAL_MC_ERROR_INFO, [(29, 1), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_ERROR_INFO,
     "r8": (-6 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10, cpu="merced")

test_pal_mc_error_info_psp_registered = require_registers(
    "pal_mc_error_info_psp_registered",
    [
        (0x10, *movl_mlx(29, 0x2000)),
        (0x20, 0x00, nop_m(), addl(28, PAL_MC_REGISTER_MEM, 0),
         addl(30, 0, 0)),
        (0x30, 0x00, nop_m(), addl(31, 0, 0), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, PAL_PROC_ENTRY)),
        (0x50, 0x00, nop_m(), addl(28, PAL_MC_ERROR_INFO, 0), addl(29, 1, 0)),
        (0x60, 0x00, nop_m(), addl(30, 0, 0), addl(31, 0, 0)),
        (0x70, 0x10, nop_m(), nop_i(), br_call(0, 0x70, PAL_PROC_ENTRY)),
        (0x80, 0x10, nop_m(), nop_i(), br_cond(0x80, 0x80)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
    ],
    {"ip": 0x80, "r28": PAL_MC_ERROR_INFO,
     "r8": 0, "r9": 0xfff61020, "r10": 0, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_mc_error_info_bad_index = require_registers(
    "pal_mc_error_info_bad_index",
    pal_call_program(PAL_MC_ERROR_INFO, [(29, 3), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_ERROR_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_error_info_bad_level = require_registers(
    "pal_mc_error_info_bad_level",
    pal_call_program(PAL_MC_ERROR_INFO, [(29, 2), (30, 0x300), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_ERROR_INFO,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_resume_no_context = require_registers(
    "pal_mc_resume_no_context",
    pal_call_program(PAL_MC_RESUME, [(29, 0), (30, 0x2000), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_RESUME,
     "r8": (-3 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

# save_ptr has the alignment and size rules of the PAL_MC_REGISTER_MEM
# address (SDM Vol 2 PAL_MC_RESUME), which firmware passes with the
# uncacheable bit 63 set.
test_pal_mc_resume_uc_save_ptr_no_context = require_registers(
    "pal_mc_resume_uc_save_ptr_no_context",
    pal_call_program(PAL_MC_RESUME,
                     [(29, 0), (30, (1 << 63) | 0x2000), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_RESUME,
     "r8": (-3 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_resume_new_context_no_context = require_registers(
    "pal_mc_resume_new_context_no_context",
    pal_call_program(PAL_MC_RESUME, [(29, 1), (30, 0x2000), (31, 1)]),
    {"ip": 0x60, "r28": PAL_MC_RESUME,
     "r8": (-3 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_resume_bad_args = require_registers(
    "pal_mc_resume_bad_args",
    pal_call_program(PAL_MC_RESUME, [(29, 2), (30, 0x2000), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_RESUME,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_resume_bad_save_ptr = require_registers(
    "pal_mc_resume_bad_save_ptr",
    pal_call_program(PAL_MC_RESUME, [(29, 0), (30, 0x2100), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_RESUME,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_mc_register_mem = require_registers("pal_mc_register_mem",
    pal_call_program(PAL_MC_REGISTER_MEM, [(29, 0x2000), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_REGISTER_MEM, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

# The min-state save area must be uncacheable (SDM Vol.2 11.3.2.3), so
# firmware passes the address with bit 63 (the uncacheable attribute) set.
# That bit is masked, not rejected: a 512-byte-aligned address with bit 63
# set must succeed.  Real SDV firmware fatal-spins on the wrong -2 status.
test_pal_mc_register_mem_uncacheable = require_registers(
    "pal_mc_register_mem_uncacheable",
    pal_call_program(PAL_MC_REGISTER_MEM,
                     [(29, (1 << 63) | 0x3ff84000), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MC_REGISTER_MEM, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_cache_line_init = require_registers("pal_cache_line_init",
    pal_call_program(PAL_CACHE_LINE_INIT,
                     [(29, 0x4000), (30, 0x1234), (31, 0)]),
    {"ip": 0x60, "r28": PAL_CACHE_LINE_INIT, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

# The whole line of the largest line size takes data_value; an address outside
# the physical address space is an invalid argument (SDM Vol 2
# PAL_CACHE_LINE_INIT).
test_pal_cache_line_init_writes_the_line = require_registers(
    "pal_cache_line_init_writes_the_line", [
        *pal_call_program(PAL_CACHE_LINE_INIT,
                          [(29, 0x4048), (30, 0x123456789abcdef0), (31, 0)]
                          )[:-3],
        (0x60, 0x00, nop_m(), addl(16, 0x4000, 0), addl(17, 0x3ff8, 0)),
        (0x70, 0x00, ld8(20, 16), addl(16, 0x4078, 0), nop_i()),
        (0x80, 0x00, ld8(21, 16), addl(16, 0x4080, 0), nop_i()),
        (0x90, 0x00, ld8(22, 16), nop_i(), nop_i()),
        (0xa0, 0x00, ld8(23, 17), nop_i(), nop_i()),
        (0xb0, 0x10, nop_m(), nop_i(), br_cond(0xb0, 0xb0)),
        (PAL_PROC_ENTRY, 0x0a, pal_break(), nop_m(), nop_i()),
        (PAL_PROC_ENTRY + 0x10, 0x10, nop_m(), nop_i(), br_ret(0)),
        (0x3ff0, 0x00, 0, 0, 0),
        (0x4080, 0x00, 0, 0, 0),
    ],
    {"ip": 0xb0, "r8": 0, "r20": 0x123456789abcdef0,
     "r21": 0x123456789abcdef0, "r22": 0, "r23": 0},
    entry=0x10, cpu="madison")


def _pal_cache_line_init_bad_address_case(name, address, cpu):
    return require_registers(
        name,
        pal_call_program(PAL_CACHE_LINE_INIT,
                         [(29, address), (30, 0), (31, 0)]),
        {"ip": 0x60, "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0,
         "r11": 0}, entry=0x10, cpu=cpu)


test_pal_cache_line_init_bad_address_merced = \
    _pal_cache_line_init_bad_address_case(
        "pal_cache_line_init_bad_address_merced", 1 << 44, "merced")
test_pal_cache_line_init_bad_address_madison = \
    _pal_cache_line_init_bad_address_case(
        "pal_cache_line_init_bad_address_madison", 1 << 50, "madison")

test_pal_pmi_entrypoint = require_registers("pal_pmi_entrypoint",
    pal_call_program(PAL_PMI_ENTRYPOINT, [(29, 0x5000), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_PMI_ENTRYPOINT, "r8": 0,
     "r9": 0, "r10": 0, "r11": 0}, entry=0x10)

test_pal_mem_for_test = require_registers("pal_mem_for_test",
    pal_call_program(PAL_MEM_FOR_TEST, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r28": PAL_MEM_FOR_TEST, "r8": 0,
     "r9": 0, "r10": 1, "r11": 0}, entry=0x10)

# PAL_TEST_INFO replaced PAL_MEM_FOR_TEST at the same index, with a test phase
# of 0 or 1 (SDM 2.0, December 2001).
def _pal_test_info_phase_case(name, phase, status, cpu):
    ok = status == 0
    return require_registers(
        name,
        pal_call_program(PAL_MEM_FOR_TEST, [(29, phase), (30, 0), (31, 0)]),
        {"ip": 0x60, "r8": status & 0xffffffffffffffff,
         "r9": 0x600000 if ok else 0, "r10": 0x800000 if ok else 0,
         "r11": 0}, entry=0x10, cpu=cpu)


test_pal_test_info_phase1_madison = _pal_test_info_phase_case(
    "pal_test_info_phase1_madison", 1, 0, "madison")
test_pal_test_info_phase2_madison = _pal_test_info_phase_case(
    "pal_test_info_phase2_madison", 2, -2, "madison")
test_pal_mem_for_test_reserved_arg_merced = _pal_test_info_phase_case(
    "pal_mem_for_test_reserved_arg_merced", 1, -2, "merced")

# The rx2600's PAL_TEST_PROC needs 6 MiB, aligned to 8 MiB (capture
# 2026-10-03, CPU-20), and refuses a smaller or misaligned buffer (SDM
# Vol. 2 PAL_TEST_PROC).
test_pal_mem_for_test_madison = require_registers(
    "pal_mem_for_test_madison",
    pal_call_program(PAL_MEM_FOR_TEST, [(29, 0), (30, 0), (31, 0)]),
    {"ip": 0x60, "r8": 0, "r9": 0x600000, "r10": 0x800000, "r11": 0},
    entry=0x10, cpu="madison")

test_pal_test_proc_madison = require_registers(
    "pal_test_proc_madison",
    pal_stacked_call_program(PAL_TEST_PROC, [0x800000, 0x600000, 1]),
    {"ip": 0x80, "r8": 0, "r9": PAL_SELF_TEST_STATE_TESTED, "r10": 0,
     "r11": 0}, entry=0x10, cpu="madison")

test_pal_test_proc_madison_small_buffer = require_registers(
    "pal_test_proc_madison_small_buffer",
    pal_stacked_call_program(PAL_TEST_PROC, [0x800000, 0x5ff000, 1]),
    {"ip": 0x80, "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0,
     "r11": 0}, entry=0x10, cpu="madison")

test_pal_test_proc_madison_misaligned = require_registers(
    "pal_test_proc_madison_misaligned",
    pal_stacked_call_program(PAL_TEST_PROC, [0x400000, 0x600000, 1]),
    {"ip": 0x80, "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0,
     "r11": 0}, entry=0x10, cpu="madison")

# SDM Vol. 2 Table 11-56 note b: PSR.dfh must be 0.
test_pal_test_proc_needs_dfh_clear = require_registers(
    "pal_test_proc_needs_dfh_clear", [
        (0x1000, 0x00, ssm(1 << 19), nop_i(), nop_i()),
        (0x1010, 0x10, srlz_d(), nop_i(), br_cond(0x1010, 0x10)),
        *pal_stacked_call_program(PAL_TEST_PROC, [0x2000, 0, 1]),
    ],
    {"ip": 0x80, "r28": PAL_TEST_PROC,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x1000)

test_pal_test_proc_healthy = require_registers("pal_test_proc_healthy",
    pal_stacked_call_program(PAL_TEST_PROC, [0x2000, 0, 1]),
    {"ip": 0x80, "r28": PAL_TEST_PROC, "r8": 0,
     "r9": PAL_SELF_TEST_STATE_TESTED, "r10": 0, "r11": 0}, entry=0x10)

test_pal_test_proc_missing_cacheable_attr = require_registers(
    "pal_test_proc_missing_cacheable_attr",
    pal_stacked_call_program(PAL_TEST_PROC, [0x2000, 0, 0]),
    {"ip": 0x80, "r28": PAL_TEST_PROC,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_test_proc_bad_address = require_registers(
    "pal_test_proc_bad_address",
    pal_stacked_call_program(PAL_TEST_PROC, [1 << 63, 0, 1]),
    {"ip": 0x80, "r28": PAL_TEST_PROC,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_test_proc_bad_attributes = require_registers(
    "pal_test_proc_bad_attributes",
    pal_stacked_call_program(PAL_TEST_PROC, [0x2000, 0, 1 << 16]),
    {"ip": 0x80, "r28": PAL_TEST_PROC,
     "r8": (-2 & 0xffffffffffffffff), "r9": 0, "r10": 0, "r11": 0},
    entry=0x10)

test_pal_unknown = require_registers("pal_unknown",
    pal_call_program(0xffff),
    {"ip": 0x30, "r28": 0xffff, "r8": (-1 & 0xffffffffffffffff)},
    entry=0x10)

GROUP = 'pal'
CASE_NAMES = (

    'pal_cache_line_init_writes_the_line',
    'pal_cache_line_init_bad_address_merced',
    'pal_cache_line_init_bad_address_madison',
    'pal_test_info_phase1_madison',
    'pal_test_info_phase2_madison',
    'pal_mem_for_test_reserved_arg_merced',
    'pal_halt_light_ends_on_masked_init',
    'pal_halt_light_ends_on_masked_pmi',
    'pal_mc_clear_log_reports_pending_init',
    'sal_proc_nested_call_returns',
    'sal_proc_cpl3_error',
    'sal_proc_mixed_translation_error',
    'pal_bus_get_features',
    'pal_bus_get_features_reserved_arg',
    'pal_bus_set_features',
    'pal_bus_set_features_invalid',
    'pal_brand_info_bus',
    'pal_brand_info_cache',
    'pal_brand_info_frequency',
    'pal_brand_info_string',
    'pal_cache_flush',
    'pal_cache_flush_bad_operation',
    'pal_cache_flush_bad_type',
    'pal_cache_flush_coherent_icache',
    'pal_cache_flush_invalidates_translated_target',
    'pal_cache_flush_invalidates_translated_target_rse',
    'pal_cache_flush_invalidates_translated_target_stf8',
    'pal_cache_flush_invalidates_translated_target_xchg8',
    'pal_cache_flush_keeps_translations',
    'pal_cache_info',
    'pal_cache_info_invalid',
    'pal_cache_info_l0_data',
    'pal_cache_info_l1_data',
    'pal_cache_info_l1_instruction',
    'pal_cache_info_l2_unified',
    'pal_cache_info_madison_l0_instruction',
    'pal_cache_info_madison_l0_data',
    'pal_cache_info_madison_l1_unified',
    'pal_cache_info_l2_unified_madison',
    'pal_cache_prot_info_madison_l0_instruction',
    'pal_cache_prot_info_madison_l0_data',
    'pal_cache_prot_info_madison_l1_unified',
    'pal_cache_prot_info_madison_l2_unified',
    'pal_cache_info_hints_madison_l1_data',
    'pal_cache_info_hints_madison_l2_unified',
    'pal_cache_info_hints_madison_l1_instruction',
    'pal_cache_info_hints_merced_l1_instruction',
    'pal_cache_info_l2_unified_bad_type',
    'pal_cache_init',
    'pal_cache_init_invalid',
    'pal_cache_line_init',
    'pal_cache_prot_info',
    'pal_cache_prot_info_invalid',
    'pal_cache_prot_info_unified_bad_type',
    'pal_cache_summary',
    'pal_cache_summary_madison',
    'pal_cache_summary_reserved_arg',
    'pal_cache_shared_info_single_thread',
    'pal_cache_shared_info_sibling_thread',
    'pal_copy_info',
    'pal_copy_info_bad_type',
    'pal_copy_info_ia32',
    'pal_copy_info_ia32_mca_state',
    'pal_copy_info_ia32_merced',
    'pal_copy_info_mca_state_for_ia64',
    'pal_copy_info_merced',
    'pal_copy_info_platform_for_ia64',
    'pal_copy_pal_bad_256k_alignment',
    'pal_copy_pal_bad_alignment',
    'pal_copy_pal_bad_alloc',
    'pal_copy_pal_bad_processor',
    'pal_copy_pal_merced_size',
    'pal_copy_pal_negative_alloc',
    'pal_copy_pal_proc_offset',
    'pal_copy_pal_unimplemented_target',
    'pal_copy_pal_unimplemented_target_merced',
    'pal_copy_pal_ap_entry_callable',
    'pal_copy_pal_entry_callable_on_other_cpu',
    'pal_copy_pal_entry_callable',
    'pal_copy_pal_relocated_entry_plain_branch',
    'pal_debug_info',
    'pal_debug_info_reserved_arg',
    'pal_fixed_addr',
    'pal_fixed_addr_geographic_id',
    'pal_fixed_addr_reserved_arg',
    'pal_firmware_register_accepts_record',
    'pal_firmware_register_rejects_short_record',
    'pal_firmware_register_rejects_unknown_record',
    'pal_freq_base',
    'pal_freq_ratios',
    'pal_call_clears_return_reg_nat',
    'pal_freq_ratios_madison',
    'pal_freq_base_madison',
    'pal_freq_ratios_merced',
    'pal_freq_base_merced',
    'pal_vm_summary_merced',
    'pal_vm_summary_madison',
    'pal_vm_info_madison_l0_instruction',
    'pal_vm_info_madison_l0_data',
    'pal_vm_info_madison_l1_instruction',
    'pal_vm_info_madison_l1_data',
    'pal_vm_tr_read_madison_itr',
    'pal_vm_tr_read_madison_dtr',
    'pal_vm_tr_read_madison_empty',
    'pal_cache_info_merced_l0_i',
    'pal_cache_info_merced_l0_d',
    'pal_cache_info_merced_l1_unified',
    'pal_cache_info_merced_l1_instruction_invalid',
    'pal_cache_info_merced_l2_unified',
    'pal_vm_info_merced_l0_instruction',
    'pal_vm_info_merced_l0_data',
    'pal_vm_info_merced_l1_data',
    'pal_vm_info_merced_l1_instruction_invalid',
    'pal_vm_page_size_merced',
    'pal_version_merced',
    'pal_vm_tr_read_merced_itr_bound',
    'pal_vm_tr_read_merced_dtr_bound',
    'pal_vm_tr_read_merced_dtr_limit',
    'pal_prefetch_vis_merced',
    'pal_prefetch_vis_merced_trans_type_reserved',
    'pal_cache_shared_info_merced_unimplemented',
    'pal_brand_info_merced_unimplemented',
    'pal_version_madison',
    'pal_brand_info_madison_unimplemented',
    'pal_prefetch_vis_madison',
    'pal_logical_to_physical_merced_unimplemented',
    'pal_freq_ratios_reserved_arg',
    'pal_halt_info',
    'pal_halt_info_bad_buffer',
    'pal_halt_info_reserved_arg',
    'pal_halt_invalid_state',
    'pal_halt_light_stops_at_pal_continuation',
    'pal_halt_light_stops_at_pal_continuation_icount',
    'pal_halt_light_wakes_on_due_itm',
    'pal_halt_reserved_arg',
    'pal_halt_wakes_on_due_itm',
    'pal_halt_state2_wakes_on_due_itm_madison',
    'pal_halt_info_madison',
    'pal_halt_state1_invalid_madison',
    'pal_halt_wakes_on_due_itm_icount',
    'pal_logical_to_physical_current',
    'pal_logical_to_physical_multicore_thread',
    'pal_logical_to_physical_madison_unimplemented',
    'pal_mc_clear_log',
    'pal_mc_drain',
    'pal_mc_drain_reserved_arg',
    'pal_mc_dynamic_state_bad_offset',
    'pal_mc_dynamic_state_empty',
    'pal_mc_dynamic_state_empty_aligned_offset',
    'pal_mc_dynamic_state_reserved_arg',
    'pal_mc_error_info_bad_index',
    'pal_mc_error_info_bad_level',
    'pal_mc_error_info_map_empty',
    'pal_mc_error_info_psp_madison',
    'pal_mc_error_info_psp_merced',
    'pal_mc_error_info_psp_registered',
    'pal_mc_error_info_structure_empty',
    'pal_mc_expected',
    'pal_mc_register_mem',
    'pal_mc_register_mem_uncacheable',
    'pal_mc_resume_bad_args',
    'pal_mc_resume_bad_save_ptr',
    'pal_mc_resume_new_context_no_context',
    'pal_mc_resume_no_context',
    'pal_mc_resume_uc_save_ptr_no_context',
    'pal_mem_attrib',
    'pal_mem_attrib_natpage_madison',
    'pal_mem_attrib_natpage_merced',
    'pal_mem_attrib_reserved_arg',
    'pal_mem_for_test',
    'pal_mem_for_test_madison',
    'pal_test_proc_madison',
    'pal_test_proc_needs_dfh_clear',
    'pal_test_proc_madison_small_buffer',
    'pal_test_proc_madison_misaligned',
    'pal_perf_mon_info',
    'pal_perf_mon_info_madison',
    'pal_register_info_madison_ar_implemented',
    'pal_register_info_madison_ar_side_effects',
    'pal_register_info_madison_cr_implemented',
    'pal_register_info_madison_cr_side_effects',
    'pal_perf_mon_info_merced',
    'pal_perf_mon_info_bad_buffer',
    'pal_perf_mon_info_reserved_arg',
    'pal_platform_addr_bad_type',
    'pal_platform_addr_ignores_bit63',
    'pal_platform_addr_interrupt',
    'pal_platform_addr_io',
    'pal_platform_addr_io_merced',
    'pal_platform_addr_io_merced_address',
    'pal_platform_addr_io_merced_rejects_itanium2',
    'pal_platform_addr_unmapped',
    'pal_pmi_entrypoint',
    'pal_prefetch_vis',
    'pal_prefetch_vis_physical',
    'pal_prefetch_vis_reserved_arg',
    'iva_switch_keeps_translations',
    'pal_answers_across_iva_switches',
    'pal_proc_break_follows_physical_page',
    'pal_proc_entry_virtual_itr',
    'pal_impl_proc_response_timeout',
    'pal_impl_proc_response_timeout_merced',
    'pal_proc_get_features',
    'pal_proc_get_features_madison_beyond_max',
    'pal_proc_get_features_madison_set16',
    'pal_proc_get_features_madison_set0',
    'pal_proc_get_features_madison_set17',
    'pal_bus_get_features_madison',
    'pal_proc_set_features_madison_controllable',
    'pal_proc_set_features_madison_set16_readback',
    'pal_bus_set_features_madison',
    'pal_proc_get_features_merced_beyond_max',
    'pal_proc_get_features_montecito_beyond_max',
    'pal_proc_get_features_montecito_next_set',
    'pal_proc_get_features_montecito_set18',
    'pal_proc_get_features_reserved_arg',
    'pal_proc_set_features',
    'pal_proc_set_features_madison_set16',
    'pal_proc_set_features_merced_beyond_max',
    'pal_proc_set_features_invalid',
    'pal_ptce_info',
    'pal_ptce_info_reserved_arg',
    'pal_register_info_application_implemented',
    'pal_register_info_application_side_effects',
    'pal_register_info_control_implemented',
    'pal_register_info_control_side_effects',
    'pal_register_info_invalid_request',
    'pal_register_info_reserved_arg',
    'pal_rse_info',
    'pal_rse_info_reserved_arg',
    'pal_test_proc_bad_address',
    'pal_test_proc_bad_attributes',
    'pal_test_proc_healthy',
    'pal_test_proc_missing_cacheable_attr',
    'pal_unknown',
    'pal_version',
    'pal_version_reserved_arg',
    'pal_vm_info',
    'pal_vm_info_invalid',
    'pal_vm_info_l0_data',
    'pal_vm_info_l1_data',
    'pal_vm_info_l1_instruction',
    'pal_vm_info_l2_invalid',
    'pal_vm_page_size',
    'pal_vm_page_size_reserved_arg',
    'pal_vm_summary',
    'pal_vm_summary_reserved_arg',
    'pal_vm_tr_read_dtr',
    'pal_vm_tr_read_empty',
    'pal_vm_tr_read_invalid',
    'pal_vm_tr_read_max_dtr',
    'pal_vm_tr_read_misaligned_buffer',
    'pal_vm_tr_read_rejects_first_non_tr',
    'sale_entry_two_calls',
    'sale_entry_two_calls_sdv',
    'flash_code_reprogrammed',
)

CASE_METADATA = {
}

CASE_ALIASES = {
}

CASES = bind_cases(GROUP, CASE_NAMES, globals(),
                   aliases=CASE_ALIASES,
                   metadata=CASE_METADATA)
