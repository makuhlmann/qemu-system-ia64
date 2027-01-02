/*
 * IA-64 migration state.
 *
 * The field list is ours; the save/restore policy follows the upstream
 * implementation (00ede2d): synchronize the ITC before saving; on load,
 * bounds-validate every count that indexes an array, drop every derived
 * cache (micro-TLB, code-ED cache, suppressed-softmmu bookkeeping, ALAT
 * active count), force the FP transaction and IA-32 SSE transaction
 * inactive (migration stops vCPUs only at instruction boundaries), and
 * re-derive every float_status from scratch rather than trusting the wire.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "cpu.h"
#include "fpreg.h"
#include "arch/arch.h"
#include "ia32/ia32.h"
#include "hw/core/boards.h"
#include "exec/cputlb.h"
#include "migration/vmstate.h"

static const VMStateDescription vmstate_ia64_tlb_entry = {
    .name = "ia64-tlb-entry",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64(va, IA64TlbEntry),
        VMSTATE_UINT64(pa, IA64TlbEntry),
        VMSTATE_UINT64(ps, IA64TlbEntry),
        VMSTATE_UINT64(page_mask, IA64TlbEntry),
        VMSTATE_UINT64(pte, IA64TlbEntry),
        VMSTATE_UINT8(perm, IA64TlbEntry),
        VMSTATE_UINT8(ar, IA64TlbEntry),
        VMSTATE_UINT8(pl, IA64TlbEntry),
        VMSTATE_UINT8(valid, IA64TlbEntry),
        VMSTATE_UINT8(is_tr, IA64TlbEntry),
        VMSTATE_UINT8(pending_purge, IA64TlbEntry),
        VMSTATE_UINT32(rid, IA64TlbEntry),
        VMSTATE_UINT32(key, IA64TlbEntry),
        VMSTATE_UINT16(slot, IA64TlbEntry),
        /* micro_generation is a derived hint version; deliberately absent. */
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_ia64_alat_entry = {
    .name = "ia64-alat-entry",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64(phys_addr, IA64AlatEntry),
        VMSTATE_UINT8(size, IA64AlatEntry),
        VMSTATE_UINT8(reg, IA64AlatEntry),
        VMSTATE_BOOL(fp, IA64AlatEntry),
        VMSTATE_BOOL(valid, IA64AlatEntry),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_ia64_ia32_segment = {
    .name = "ia64-ia32-segment",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(selector, SegmentCache),
        VMSTATE_UINT64(base, SegmentCache),
        VMSTATE_UINT32(limit, SegmentCache),
        VMSTATE_UINT32(flags, SegmentCache),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_ia64_ia32_fpreg = {
    .name = "ia64-ia32-fpreg",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64(d.low, FPReg),
        VMSTATE_UINT16(d.high, FPReg),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_ia64_ia32_xmm = {
    .name = "ia64-ia32-xmm",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64(ZMM_Q(0), ZMMReg),
        VMSTATE_UINT64(ZMM_Q(1), ZMMReg),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_ia64_firmware_debug_rse = {
    .name = "ia64-firmware-debug-rse",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64_ARRAY(pgr, IA64FirmwareDebugRseState,
                             IA64_STACKED_GR_COUNT),
        VMSTATE_UINT64_ARRAY(pgr_nat, IA64FirmwareDebugRseState, 2),
        VMSTATE_UNUSED(16),
        VMSTATE_UINT64(bsp, IA64FirmwareDebugRseState),
        VMSTATE_UINT64(bspstore, IA64FirmwareDebugRseState),
        VMSTATE_UINT64(rnat, IA64FirmwareDebugRseState),
        VMSTATE_UINT64(rnat_low, IA64FirmwareDebugRseState),
        VMSTATE_UINT32(bol, IA64FirmwareDebugRseState),
        VMSTATE_INT32(dirty, IA64FirmwareDebugRseState),
        VMSTATE_INT32(dirty_nat, IA64FirmwareDebugRseState),
        VMSTATE_INT32(clean, IA64FirmwareDebugRseState),
        VMSTATE_INT32(clean_nat, IA64FirmwareDebugRseState),
        VMSTATE_INT32(invalid, IA64FirmwareDebugRseState),
        VMSTATE_UINT8(cfm_sof, IA64FirmwareDebugRseState),
        VMSTATE_UINT8(cfm_sol, IA64FirmwareDebugRseState),
        VMSTATE_UINT8(cfm_sor, IA64FirmwareDebugRseState),
        VMSTATE_UINT8(cfm_rrb_gr, IA64FirmwareDebugRseState),
        VMSTATE_UINT8(cfm_rrb_fr, IA64FirmwareDebugRseState),
        VMSTATE_UINT8(cfm_rrb_pr, IA64FirmwareDebugRseState),
        VMSTATE_BOOL(cfle, IA64FirmwareDebugRseState),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_ia64_fr = {
    .name = "ia64-fr",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64(sig, IA64FRValue),
        VMSTATE_UINT64(se, IA64FRValue),
        VMSTATE_END_OF_LIST()
    }
};

/*
 * Before v13 the first tag set of nat, ext_valid and sig selected where a
 * floating-point register was; with none set, value held it as binary64.
 */
typedef struct IA64OldFRState {
    IA64CPU *parent;
    uint64_t value[IA64_FR_COUNT];
    uint64_t nat[2];
    uint64_t sig[2];
    uint64_t ext_mant[IA64_FR_COUNT];
    uint32_t ext_exp[IA64_FR_COUNT];
    uint64_t ext_sign[2];
    uint64_t ext_valid[2];
} IA64OldFRState;

static bool ia64_old_fr_tag(const uint64_t *tags, unsigned reg)
{
    return (tags[reg / 64] >> (reg % 64)) & 1;
}

static int ia64_old_fr_post_load(void *opaque, int version_id)
{
    IA64OldFRState *old = opaque;
    IA64FRValue *fr = old->parent->env.fp.fr;

    for (unsigned reg = 2; reg < IA64_FR_COUNT; reg++) {
        if (ia64_old_fr_tag(old->nat, reg)) {
            fr[reg] = (IA64FRValue){ 0, IA64_FP_REG_NATVAL_EXP };
        } else if (ia64_old_fr_tag(old->ext_valid, reg)) {
            fr[reg].sig = old->ext_mant[reg];
            fr[reg].se = old->ext_exp[reg] & IA64_FP_SPILL_EXP_MASK;
            if (ia64_old_fr_tag(old->ext_sign, reg)) {
                fr[reg].se |= IA64_FP_SPILL_SIGN;
            }
        } else if (ia64_old_fr_tag(old->sig, reg)) {
            fr[reg] = (IA64FRValue){ old->value[reg], IA64_FP_REG_INTEGER_EXP };
        } else {
            fr[reg] = ia64_fr_from_binary64(old->value[reg]);
        }
    }
    return 0;
}

static const VMStateDescription vmstate_ia64_old_fr = {
    .name = "ia64-old-fr",
    .post_load = ia64_old_fr_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64_ARRAY(value, IA64OldFRState, IA64_FR_COUNT),
        VMSTATE_UINT64_ARRAY(nat, IA64OldFRState, 2),
        VMSTATE_UINT64_ARRAY(sig, IA64OldFRState, 2),
        VMSTATE_UINT64_ARRAY(ext_mant, IA64OldFRState, IA64_FR_COUNT),
        VMSTATE_UINT32_ARRAY(ext_exp, IA64OldFRState, IA64_FR_COUNT),
        VMSTATE_UINT64_ARRAY(ext_sign, IA64OldFRState, 2),
        VMSTATE_UINT64_ARRAY(ext_valid, IA64OldFRState, 2),
        VMSTATE_UNUSED(IA64_FR_COUNT * sizeof(uint64_t)),
        VMSTATE_UNUSED(2 * sizeof(uint64_t)),
        VMSTATE_END_OF_LIST()
    }
};

static bool ia64_has_old_fr(void *opaque, int version_id)
{
    return version_id < 13;
}

static void ia64_migration_reset_fp_status(CPUIA64State *env)
{
    CPUX86State *xenv = &env->ia32;

    memset(&env->fp.fp_status, 0, sizeof(env->fp.fp_status));
    set_float_2nan_prop_rule(float_2nan_prop_ab, &env->fp.fp_status);
    set_float_3nan_prop_rule(float_3nan_prop_abc, &env->fp.fp_status);
    set_float_infzeronan_rule(float_infzeronan_dnan_never,
                              &env->fp.fp_status);
    set_float_default_nan_pattern(0b11000000, &env->fp.fp_status);
    set_float_rounding_mode(float_round_nearest_even, &env->fp.fp_status);

    /*
     * The IA-32 statuses are functions of the saved control words alone;
     * rebuild them the same way ia32_load_fp() does on an ISA transition.
     */
    memset(&xenv->fp_status, 0, sizeof(xenv->fp_status));
    memset(&xenv->mmx_status, 0, sizeof(xenv->mmx_status));
    memset(&xenv->sse_status, 0, sizeof(xenv->sse_status));
    cpu_init_fp_statuses(xenv);
    cpu_set_fpuc(xenv, xenv->fpuc);
    cpu_set_mxcsr(xenv, xenv->mxcsr);
}

static void ia64_take_global_purges_work(CPUState *cs, run_on_cpu_data data)
{
    ia64_mmu_take_global_purges(cs);
}

static int ia64_cpu_pre_save(void *opaque)
{
    IA64CPU *cpu = opaque;

    run_on_cpu(CPU(cpu), ia64_take_global_purges_work, RUN_ON_CPU_NULL);
    ia64_itc_sync(&cpu->env);
    ia64_settle_rotating_fr(&cpu->env);
    /* An older version takes a frame register from there. */
    ia64_rse_sync_frame_out(&cpu->env);
    return 0;
}

static int ia64_cpu_post_load(void *opaque, int version_id)
{
    IA64CPU *cpu = opaque;
    CPUIA64State *env = &cpu->env;
    uint32_t active_alat = 0;
    unsigned int i;

    if (version_id < 3) {
        /* Versions 1-2 used CR.IFA itself as the delivery operand. */
        env->exception_state.fault_addr = env->cr_ifa;
    }

    if (env->mmu.tlb_data_count > IA64_TLB_MAX ||
        env->mmu.tlb_inst_count > IA64_TLB_MAX ||
        env->rse.rse_bol >= IA64_STACKED_GR_COUNT) {
        return -EINVAL;
    }

    /* Not migrated: the reset PAL entry comes from the boot info. */
    env->pal.pal_proc_reset_addr =
        cpu->boot_info_valid ? cpu->boot_info.raw_pal_proc : 0;

    if (version_id < 2) {
        /* Pre-v2 snapshot: the image always ran at the 1 MB link home. */
        env->firmware.image_base = IA64_FW_LINK_BASE;
    }
    if (version_id < 5 && env->firmware.image_base != 0) {
        /*
         * Before v5 the CPU knew the project firmware's layout from its image
         * base alone; that firmware was the only one whose base was set.
         */
        uint64_t base = env->firmware.image_base;
        uint64_t ram = current_machine ? current_machine->ram_size : 0;

        env->firmware.image_size = IA64_FW_CODE_SIZE;
        env->firmware.ivt = base + IA64_FW_IVT_OFFSET;
        env->firmware.sal_entry = base + IA64_FW_SAL_RUNTIME_ENTRY_OFF;
        env->firmware.sal_return = base + IA64_FW_SAL_RUNTIME_RETURN_OFF;
        env->firmware.sal_block = base + IA64_FW_SAL_DISPATCH_BLOCK_OFF;
        env->firmware.assist_base =
            IA64_FW_CPU_ASSIST_BASE_FOR(ram, IA64_PCI_MMIO_BASE);
    }
    if (version_id < 6) {
        /*
         * Before v6 the ITC base moved with each sync: pre_save synced
         * ar.itc to the time in the base-ns field, which is a valid base.
         */
        env->interrupt.itc_base = env->ar_itc;
    }

    memset(env->mmu.tlb_data_micro, 0,
           sizeof(env->mmu.tlb_data_micro));
    memset(env->mmu.tlb_inst_micro, 0,
           sizeof(env->mmu.tlb_inst_micro));
    memset(&env->mmu.code_tlb_ed, 0, sizeof(env->mmu.code_tlb_ed));
    env->mmu.tlb_data_generation = 1;
    env->mmu.tlb_inst_generation = 1;
    ia64_tlb_index_rebuild(env);

    /*
     * The host softmmu TLB is rebuilt after migration.  Any entries recorded
     * solely so a later PSR suppression transition could flush them are
     * therefore already gone.
     */
    env->exception_state.suppressed_tlb_count = 0;
    env->exception_state.suppressed_tlb_overflow = false;

    for (i = 0; i < IA64_ALAT_ENTRIES; i++) {
        active_alat += env->alat_state.alat[i].valid;
    }
    env->alat_state.alat_active_count = active_alat;
    env->alat_state.alat_full = cpu->alat_full;

    /* Migration stops vCPUs only at instruction boundaries. */
    env->fp.transaction.active = false;
    env->fp.fr_unsettled_shift = 0;
    env->ia32_sse_instruction_active = false;
    ia64_migration_reset_fp_status(env);
    ia64_ia32_init_features(env);

    tlb_flush(CPU(cpu));
    ia64_sapic_update_interrupt(env);
    return 0;
}

static int ia64_cpu_pre_load(void *opaque)
{
    IA64CPU *cpu = opaque;

    cpu->outputs_tristated = false;
    return 0;
}

static bool vmstate_ia64_tristated_needed(void *opaque)
{
    IA64CPU *cpu = opaque;

    return cpu->outputs_tristated;
}

static const VMStateDescription vmstate_ia64_tristated = {
    .name = "cpu/outputs-tristated",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = vmstate_ia64_tristated_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(outputs_tristated, IA64CPU),
        VMSTATE_END_OF_LIST()
    }
};

const VMStateDescription vmstate_ia64_cpu = {
    .name = "cpu",
    .version_id = 13,
    .minimum_version_id = 1,
    .pre_save = ia64_cpu_pre_save,
    .pre_load = ia64_cpu_pre_load,
    .post_load = ia64_cpu_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT(parent_obj, IA64CPU, 1, vmstate_cpu_common, CPUState),

        /* Native IA-64 register state. */
        VMSTATE_UINT64_ARRAY(env.gr, IA64CPU, IA64_GR_COUNT),
        VMSTATE_UINT64_ARRAY(env.pr, IA64CPU, IA64_PR_COUNT),
        VMSTATE_UINT64_ARRAY(env.br, IA64CPU, IA64_BR_COUNT),
        VMSTATE_UINT64(env.ip, IA64CPU),
        VMSTATE_UINT64(env.last_successful_bundle, IA64CPU),
        VMSTATE_UINT64(env.psr, IA64CPU),
        VMSTATE_UINT64_ARRAY(env.nat, IA64CPU, 2),
        VMSTATE_UINT64_ARRAY(env.banked_gr, IA64CPU, 16),
        VMSTATE_UINT16(env.banked_nat, IA64CPU),

        /* Restart-visible exception state. */
        VMSTATE_UINT64(env.exception_state.fault_ip, IA64CPU),
        VMSTATE_UINT64_V(env.exception_state.fault_addr, IA64CPU, 3),
        VMSTATE_UINT64(env.exception_state.fault_imm, IA64CPU),
        VMSTATE_UINT64(env.exception_state.fault_tmpl, IA64CPU),
        VMSTATE_UINT32(env.exception_state.exception, IA64CPU),
        VMSTATE_UINT32(env.exception_state.fault_exception, IA64CPU),
        VMSTATE_UINT32(env.exception_state.fault_slot, IA64CPU),
        VMSTATE_BOOL(env.exception_state.ia32_trap, IA64CPU),
        VMSTATE_BOOL(env.exception_state.ia32_transition_trap, IA64CPU),
        VMSTATE_BOOL_V(env.exception_state.completion_trap_armed, IA64CPU, 7),
        VMSTATE_BOOL_V(env.exception_state.completion_trap_taken, IA64CPU, 7),
        VMSTATE_UINT8_V(env.exception_state.completion_trap_slot, IA64CPU, 7),
        VMSTATE_UINT64_V(env.exception_state.completion_trap_code, IA64CPU, 7),
        VMSTATE_UINT64_V(env.exception_state.completion_trap_iipa, IA64CPU, 7),
        VMSTATE_BOOL(env.exception_state.psr_ic_inflight, IA64CPU),
        VMSTATE_UINT64(env.exception_state.psr_suppression_before_insn,
                       IA64CPU),

        VMSTATE_UINT64_ARRAY(env.cr, IA64CPU, IA64_CR_COUNT),
        VMSTATE_UINT64_ARRAY(env.msr, IA64CPU, IA64_MSR_COUNT),
        VMSTATE_UINT64_ARRAY(env.pmc, IA64CPU, IA64_PMC_COUNT),
        VMSTATE_UINT64_ARRAY(env.pmd, IA64CPU, IA64_PMD_COUNT),
        VMSTATE_UINT64_ARRAY(env.pkr, IA64CPU, IA64_PKR_COUNT),
        VMSTATE_UINT64_ARRAY(env.dbr, IA64CPU, IA64_DBR_COUNT),
        VMSTATE_UINT64_ARRAY(env.ibr, IA64CPU, IA64_IBR_COUNT),
        /*
         * Formerly eight DAHRs (Poulson; never written here): the gap keeps
         * older snapshots loadable.
         */
        VMSTATE_UNUSED(8 * sizeof(uint64_t)),
        VMSTATE_UINT8(env.ia32_data_breakpoints, IA64CPU),
        VMSTATE_UINT64_ARRAY(env.rr, IA64CPU, IA64_RR_COUNT),
        VMSTATE_UINT64_ARRAY(env.ar, IA64CPU, IA64_AR_COUNT),
        VMSTATE_UINT8(env.cfm_sof, IA64CPU),
        VMSTATE_UINT8(env.cfm_sol, IA64CPU),
        VMSTATE_UINT8(env.cfm_sor, IA64CPU),
        VMSTATE_UINT8(env.cfm_rrb_gr, IA64CPU),
        VMSTATE_UINT8(env.cfm_rrb_fr, IA64CPU),
        VMSTATE_UINT8(env.cfm_rrb_pr, IA64CPU),

        /* Modeled translation registers and caches. */
        VMSTATE_STRUCT_ARRAY(env.mmu.tlb_data, IA64CPU, IA64_TLB_MAX, 1,
                             vmstate_ia64_tlb_entry, IA64TlbEntry),
        VMSTATE_STRUCT_ARRAY(env.mmu.tlb_inst, IA64CPU, IA64_TLB_MAX, 1,
                             vmstate_ia64_tlb_entry, IA64TlbEntry),
        VMSTATE_UINT16(env.mmu.tlb_data_count, IA64CPU),
        VMSTATE_UINT16(env.mmu.tlb_inst_count, IA64CPU),
        VMSTATE_UINT16(env.mmu.tlb_data_replace, IA64CPU),
        VMSTATE_UINT16(env.mmu.tlb_inst_replace, IA64CPU),
        VMSTATE_UINT16(env.mmu.pending_purge_data_count, IA64CPU),
        VMSTATE_UINT16(env.mmu.pending_purge_inst_count, IA64CPU),
        VMSTATE_UNUSED(8),
        VMSTATE_UINT64_V(env.firmware.image_base, IA64CPU, 2),
        VMSTATE_UINT64_V(env.firmware.image_size, IA64CPU, 5),
        VMSTATE_UINT64_V(env.firmware.ivt, IA64CPU, 5),
        VMSTATE_UINT64_V(env.firmware.sal_entry, IA64CPU, 5),
        VMSTATE_UINT64_V(env.firmware.sal_return, IA64CPU, 5),
        VMSTATE_UINT64_V(env.firmware.sal_block, IA64CPU, 5),
        VMSTATE_UINT64_V(env.firmware.assist_base, IA64CPU, 5),

        /* Local SAPIC and interval timer. */
        VMSTATE_UINT8(env.interrupt.pending_extint, IA64CPU),
        VMSTATE_BOOL(env.interrupt.pal_halt_wake, IA64CPU),
        VMSTATE_BOOL_ARRAY_V(env.interrupt.lint_level, IA64CPU, 2, 4),
        VMSTATE_UINT64_ARRAY(env.interrupt.sapic_irr, IA64CPU, 4),
        VMSTATE_UINT64_ARRAY(env.interrupt.sapic_isr, IA64CPU, 4),
        VMSTATE_INT64(env.interrupt.itc_base_ns, IA64CPU),
        VMSTATE_UINT64_V(env.interrupt.itc_base, IA64CPU, 6),
        VMSTATE_UINT64(env.interrupt.itm_armed_value, IA64CPU),
        VMSTATE_UINT64(env.interrupt.itm_last_match, IA64CPU),
        VMSTATE_BOOL(env.interrupt.itm_armed, IA64CPU),
        VMSTATE_BOOL(env.interrupt.itm_last_match_valid, IA64CPU),
        VMSTATE_TIMER_PTR(itm_timer, IA64CPU),
        VMSTATE_INT64_V(env.pmu.sync_ns, IA64CPU, 10),
        VMSTATE_UINT8_V(env.pmu.configured, IA64CPU, 10),
        VMSTATE_UINT8_V(env.pmu.counting, IA64CPU, 10),
        VMSTATE_TIMER_PTR_V(pmu_timer, IA64CPU, 10),

        /* PAL, SAL bridge, RSE, ALAT and floating-point state. */
        VMSTATE_BOOL(env.pal.pal_mc_expected, IA64CPU),
        VMSTATE_UINT64(env.pal.pal_mc_save_addr, IA64CPU),
        VMSTATE_BOOL_V(env.pal.pal_mc_event_active, IA64CPU, 8),
        VMSTATE_UINT64(env.pal.pal_pmi_entry, IA64CPU),
        VMSTATE_UINT16_V(env.pal.pal_pmi_pending, IA64CPU, 9),
        VMSTATE_BOOL_V(env.pal.pal_pmi_pin, IA64CPU, 9),
        VMSTATE_BOOL(env.pal.pal_proc_copy_valid, IA64CPU),
        VMSTATE_UINT64(env.pal.pal_proc_copy_addr, IA64CPU),
        VMSTATE_UINT64(env.pal.pal_interrupt_block_addr, IA64CPU),
        VMSTATE_UINT64(env.pal.pal_io_block_addr, IA64CPU),
        VMSTATE_UINT64_ARRAY_V(env.pal.proc_feature_status, IA64CPU,
                               1 + IA64_PAL_IMPL_FEATURE_SETS, 11),
        VMSTATE_UINT64_V(env.pal.bus_feature_status, IA64CPU, 11),

        VMSTATE_STRUCT(env.sal_bridge.call[0].rse, IA64CPU, 1,
                       vmstate_ia64_firmware_debug_rse,
                       IA64FirmwareDebugRseState),
        VMSTATE_UINT64(env.sal_bridge.call[0].psr, IA64CPU),
        VMSTATE_UINT64(env.sal_bridge.call[0].b0, IA64CPU),
        VMSTATE_UINT64(env.sal_bridge.call[0].sp, IA64CPU),
        VMSTATE_UINT64(env.sal_bridge.call[0].gp, IA64CPU),
        VMSTATE_UINT64(env.sal_bridge.call[0].rsc, IA64CPU),
        VMSTATE_BOOL(env.sal_bridge.active, IA64CPU),
        VMSTATE_STRUCT(env.sal_bridge.call[1].rse, IA64CPU, 12,
                       vmstate_ia64_firmware_debug_rse,
                       IA64FirmwareDebugRseState),
        VMSTATE_UINT64_V(env.sal_bridge.call[1].psr, IA64CPU, 12),
        VMSTATE_UINT64_V(env.sal_bridge.call[1].b0, IA64CPU, 12),
        VMSTATE_UINT64_V(env.sal_bridge.call[1].sp, IA64CPU, 12),
        VMSTATE_UINT64_V(env.sal_bridge.call[1].gp, IA64CPU, 12),
        VMSTATE_UINT64_V(env.sal_bridge.call[1].rsc, IA64CPU, 12),
        VMSTATE_BOOL_V(env.sal_bridge.nested, IA64CPU, 12),

        VMSTATE_UINT64_ARRAY(env.rse.rse_pgr, IA64CPU,
                             IA64_STACKED_GR_COUNT),
        VMSTATE_UINT64_ARRAY(env.rse.rse_pgr_nat, IA64CPU, 2),
        VMSTATE_UNUSED(16),
        VMSTATE_UINT32(env.rse.rse_bol, IA64CPU),
        VMSTATE_INT32(env.rse.rse_dirty, IA64CPU),
        VMSTATE_INT32(env.rse.rse_dirty_nat, IA64CPU),
        VMSTATE_INT32(env.rse.rse_clean, IA64CPU),
        VMSTATE_INT32(env.rse.rse_clean_nat, IA64CPU),
        VMSTATE_INT32(env.rse.rse_invalid, IA64CPU),
        VMSTATE_BOOL(env.rse.rse_cfle, IA64CPU),
        VMSTATE_UINT64(env.rse.rse_rnat_low, IA64CPU),

        VMSTATE_BOOL(env.instruction_group_start, IA64CPU),
        VMSTATE_STRUCT_ARRAY(env.alat_state.alat, IA64CPU,
                             IA64_ALAT_ENTRIES, 1, vmstate_ia64_alat_entry,
                             IA64AlatEntry),
        VMSTATE_UINT64(env.bundles_retired, IA64CPU),
        VMSTATE_WITH_TMP_TEST(IA64CPU, ia64_has_old_fr, IA64OldFRState,
                              vmstate_ia64_old_fr),
        VMSTATE_STRUCT_ARRAY(env.fp.fr, IA64CPU, IA64_FR_COUNT, 13,
                             vmstate_ia64_fr, IA64FRValue),
        VMSTATE_BOOL(env.fp.rotating_fr_live, IA64CPU),
        VMSTATE_UINT64(env.fp.fpswa_result_low, IA64CPU),
        VMSTATE_UINT64(env.fp.fpswa_result_high, IA64CPU),
        VMSTATE_UINT64(env.fp.fpswa_flags, IA64CPU),
        VMSTATE_UINT8(env.fp.fpswa_dest_fr, IA64CPU),
        VMSTATE_UINT8(env.fp.fpswa_dest_pr, IA64CPU),
        VMSTATE_UINT8(env.fp.fpswa_sf, IA64CPU),
        VMSTATE_BOOL(env.fp.fpswa_pending, IA64CPU),
        VMSTATE_BOOL(env.fp.fpswa_fpa, IA64CPU),

        /* Private IA-32 execution-engine state. */
        VMSTATE_UINT64_ARRAY(env.ia32.regs, IA64CPU, CPU_NB_REGS),
        VMSTATE_UINT64(env.ia32.eip, IA64CPU),
        VMSTATE_UINT64(env.ia32.eflags, IA64CPU),
        VMSTATE_UINT64(env.ia32.cc_dst, IA64CPU),
        VMSTATE_UINT64(env.ia32.cc_src, IA64CPU),
        VMSTATE_UINT64(env.ia32.cc_src2, IA64CPU),
        VMSTATE_UINT32(env.ia32.cc_op, IA64CPU),
        VMSTATE_INT32(env.ia32.df, IA64CPU),
        VMSTATE_UINT32(env.ia32.hflags, IA64CPU),
        VMSTATE_UINT32(env.ia32.hflags2, IA64CPU),
        VMSTATE_STRUCT_ARRAY(env.ia32.segs, IA64CPU, 6, 1,
                             vmstate_ia64_ia32_segment, SegmentCache),
        VMSTATE_STRUCT(env.ia32.ldt, IA64CPU, 1,
                       vmstate_ia64_ia32_segment, SegmentCache),
        VMSTATE_STRUCT(env.ia32.tr, IA64CPU, 1,
                       vmstate_ia64_ia32_segment, SegmentCache),
        VMSTATE_STRUCT(env.ia32.gdt, IA64CPU, 1,
                       vmstate_ia64_ia32_segment, SegmentCache),
        VMSTATE_STRUCT(env.ia32.idt, IA64CPU, 1,
                       vmstate_ia64_ia32_segment, SegmentCache),
        VMSTATE_UINT64_ARRAY(env.ia32.cr, IA64CPU, 5),
        VMSTATE_INT32(env.ia32.a20_mask, IA64CPU),
        VMSTATE_UINT32(env.ia32.fpstt, IA64CPU),
        VMSTATE_UINT16(env.ia32.fpus, IA64CPU),
        VMSTATE_UINT16(env.ia32.fpuc, IA64CPU),
        VMSTATE_UINT8_ARRAY(env.ia32.fptags, IA64CPU, 8),
        VMSTATE_STRUCT_ARRAY(env.ia32.fpregs, IA64CPU, 8, 1,
                             vmstate_ia64_ia32_fpreg, FPReg),
        VMSTATE_UINT16(env.ia32.fpop, IA64CPU),
        VMSTATE_UINT16(env.ia32.fpcs, IA64CPU),
        VMSTATE_UINT16(env.ia32.fpds, IA64CPU),
        VMSTATE_UINT64(env.ia32.fpip, IA64CPU),
        VMSTATE_UINT64(env.ia32.fpdp, IA64CPU),
        VMSTATE_UINT32(env.ia32.mxcsr, IA64CPU),
        VMSTATE_STRUCT_ARRAY(env.ia32.xmm_regs, IA64CPU, CPU_NB_REGS, 1,
                             vmstate_ia64_ia32_xmm, ZMMReg),
        VMSTATE_UINT32(env.ia32.sysenter_cs, IA64CPU),
        VMSTATE_UINT64(env.ia32.sysenter_esp, IA64CPU),
        VMSTATE_UINT64(env.ia32.sysenter_eip, IA64CPU),
        VMSTATE_UINT64(env.ia32.star, IA64CPU),
        VMSTATE_UINT64(env.ia32.vm_hsave, IA64CPU),
        VMSTATE_UINT64(env.ia32.tsc_offset, IA64CPU),
        VMSTATE_UINT64(env.ia32.tsc_aux, IA64CPU),
        VMSTATE_UINT64(env.ia32.xcr0, IA64CPU),
        VMSTATE_UINT64_ARRAY(env.ia32.dr, IA64CPU, 8),
        VMSTATE_INT32(env.ia32.error_code, IA64CPU),
        VMSTATE_INT32(env.ia32.exception_is_int, IA64CPU),
        VMSTATE_UINT64(env.ia32.exception_next_eip, IA64CPU),
        VMSTATE_INT32(env.ia32.old_exception, IA64CPU),
        VMSTATE_INT32(env.ia32.exception_nr, IA64CPU),
        VMSTATE_UINT8(env.ia32.soft_interrupt, IA64CPU),
        VMSTATE_UINT8(env.ia32.has_error_code, IA64CPU),

        /* Firmware debug callback bridge. */
        VMSTATE_UINT8_ARRAY(firmware_debug.context, IA64CPU,
                            IA64_FW_DEBUG_CONTEXT_SIZE),
        VMSTATE_STRUCT(firmware_debug.rse, IA64CPU, 1,
                       vmstate_ia64_firmware_debug_rse,
                       IA64FirmwareDebugRseState),
        VMSTATE_UINT16(firmware_debug.vector, IA64CPU),
        VMSTATE_BOOL(firmware_debug.context_valid, IA64CPU),
        VMSTATE_BOOL(firmware_debug.handler_active, IA64CPU),
        VMSTATE_BOOL(firmware_debug.rse_valid, IA64CPU),
        VMSTATE_BOOL(boot_info_pending, IA64CPU),
        VMSTATE_END_OF_LIST()
    },
    .subsections = (const VMStateDescription * const []) {
        &vmstate_ia64_tristated,
        NULL
    }
};
