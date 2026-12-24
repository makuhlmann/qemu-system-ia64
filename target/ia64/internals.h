/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Internal IA-64 CPU subsystem state.  Include from cpu.h only after the
 * architectural entry types have been declared.
 */

#ifndef TARGET_IA64_INTERNALS_H
#define TARGET_IA64_INTERNALS_H

typedef struct IA64ExceptionState {
    /* Restart-visible exception and interruption-delivery state. */
    uint64_t fault_ip;
    /*
     * Faulting data address kept apart from architected CR.IFA, which is
     * only written for a collected interruption (PSR.ic = 1, SDM Vol. 2
     * Table 8-1).
     */
    uint64_t fault_addr;
    uint64_t fault_imm;
    uint64_t fault_tmpl;
    uint32_t exception;
    uint32_t fault_exception;
    uint32_t fault_slot;
    bool ia32_trap;
    /* Trap raised by the IA-32 side of an ISA transition boundary. */
    bool ia32_transition_trap;
    /*
     * Lower-Privilege Transfer, Taken Branch and Single Step conditions of
     * the instruction at (completion_trap_iipa, completion_trap_slot),
     * delivered once it completes (ia64_completion_trap_note()).
     */
    bool completion_trap_armed;
    bool completion_trap_taken;
    uint8_t completion_trap_slot;
    uint64_t completion_trap_code;
    uint64_t completion_trap_iipa;

    /* Transient state spanning one serialization/fault-suppression window. */
    bool psr_ic_inflight;
    uint64_t psr_suppression_before_insn;
    uint64_t suppressed_tlb_pages[IA64_SUPPRESSED_TLB_MAX];
    uint16_t suppressed_tlb_idxmaps[IA64_SUPPRESSED_TLB_MAX];
    uint8_t suppressed_tlb_count;
    bool suppressed_tlb_overflow;
} IA64ExceptionState;

/*
 * A hash index over one TC array, keyed by (RID, VPN, page shift), so a TLB
 * miss or an insertion does not scan all IA64_TLB_MAX entries.  Slots are
 * stored as slot + 1 so that a zeroed index (after reset) is empty; shift 0
 * marks an unindexed slot.  Derived from the array: rebuilt after migration.
 */
#define IA64_TLB_INDEX_BITS 8
#define IA64_TLB_INDEX_BUCKETS (1 << IA64_TLB_INDEX_BITS)

typedef struct IA64TlbIndex {
    uint8_t head[IA64_TLB_INDEX_BUCKETS];
    uint8_t next[IA64_TLB_MAX];
    uint8_t shift[IA64_TLB_MAX];
    uint8_t shift_count[64];
    uint64_t shift_mask;
    uint64_t indexed[IA64_TLB_MAX / 64];
} IA64TlbIndex;

typedef struct IA64MMUState {
    /* Derived translation caches; all entries are reconstructible. */
    IA64TlbEntry tlb_data[IA64_TLB_MAX];
    IA64TlbEntry tlb_inst[IA64_TLB_MAX];
    uint16_t tlb_data_count;
    uint16_t tlb_inst_count;
    uint16_t tlb_data_replace;
    uint16_t tlb_inst_replace;
    uint32_t tlb_data_generation;
    uint32_t tlb_inst_generation;
    IA64MicroTlbEntry tlb_data_micro[IA64_MICRO_TLB_SIZE];
    IA64MicroTlbEntry tlb_inst_micro[IA64_MICRO_TLB_SIZE];
    IA64CodeTlbEdCache code_tlb_ed;
    IA64TlbIndex tlb_data_index;
    IA64TlbIndex tlb_inst_index;

    /* Transient bookkeeping for architected purge operations. */
    uint16_t pending_purge_data_count;
    uint16_t pending_purge_inst_count;
} IA64MMUState;

typedef struct IA64InterruptState {
    /* Architected Local SAPIC and pending external interrupt state. */
    uint8_t pending_extint;
    bool pal_halt_wake;
    /* Level of the LINT0/LINT1 pins as last driven by the platform. */
    bool lint_level[2];
    uint64_t sapic_irr[4];
    uint64_t sapic_isr[4];

    /*
     * Derived host timer state for architected ITC/ITM registers.  ITC is
     * itc_base plus the ticks in the QEMU_CLOCK_VIRTUAL time since
     * itc_base_ns (both set by an ITC write), so it depends on elapsed
     * virtual time only and not on how often it is read.  ar.itc holds the
     * last value the guest could see, and never goes back: after an ITM
     * match it can be ahead of that count until the clock catches up
     * (ia64_itc_advance_pending_itm()).
     */
    int64_t itc_base_ns;
    uint64_t itc_base;
    uint64_t itm_armed_value;
    uint64_t itm_last_match;
    bool itm_armed;
    bool itm_last_match_valid;
} IA64InterruptState;

/* PAL_PROC_GET_FEATURES implementation-specific sets 16 up a model may have. */
#define IA64_PAL_IMPL_FEATURE_SETS 3

typedef struct IA64PalState {
    /* Architected PAL registration and machine-check state. */
    bool pal_mc_expected;
    /* XR0: the min-state save area as registered, bit 63 included. */
    uint64_t pal_mc_save_addr;
    /* PALE_INIT has saved a context that PAL_MC_RESUME has not resumed. */
    bool pal_mc_event_active;
    /* SAL's PMI entry, from PAL_PMI_ENTRYPOINT (not PAL's own PALE_PMI). */
    uint64_t pal_pmi_entry;
    /* PMI vectors latched and not yet taken by PALE_PMI (SDM Vol. 2 11.5.1). */
    uint16_t pal_pmi_pending;
    /* The PMI pin's level: an assertion latches vector 0. */
    bool pal_pmi_pin;
    /*
     * PAL_PROC entries this processor recognises: the one PAL handed over at
     * reset (from the boot info on every reset), and the copy PAL_COPY_PAL
     * made in RAM.  The reset entry stays callable after a copy, as a ROM
     * PAL does.
     */
    uint64_t pal_proc_reset_addr;
    /* PAL_RESET's return address SAL returns to after RECOVERY_CHECK. */
    uint64_t pal_reset_return_addr;
    bool pal_proc_copy_valid;
    uint64_t pal_proc_copy_addr;
    uint64_t pal_interrupt_block_addr;
    uint64_t pal_io_block_addr;
    /*
     * features_status of PAL_PROC_GET_FEATURES set 0 and sets 16 up (index
     * 1 + n for set 16 + n), and of PAL_BUS_GET_FEATURES.
     */
    uint64_t proc_feature_status[1 + IA64_PAL_IMPL_FEATURE_SETS];
    uint64_t bus_feature_status;
} IA64PalState;

typedef struct IA64RSEState {
    /* Architected RSE physical register file and partition state. */
    uint64_t rse_pgr[IA64_STACKED_GR_COUNT];
    uint64_t rse_pgr_nat[2];
    uint32_t rse_bol;
    int32_t rse_dirty;
    int32_t rse_dirty_nat;
    int32_t rse_clean;
    int32_t rse_clean_nat;
    int32_t rse_invalid;
    bool rse_cfle;
    /*
     * Lowest backing-store address whose NaT collection bit is represented
     * in AR.RNAT.  Consecutive stores extend it downward; a collection-word
     * load or a software AR.RNAT write makes the whole current group
     * authoritative; a software BSPSTORE write resets it (RNAT is undefined
     * then until software rewrites it).  Boundary stores merge the word in
     * memory below this floor, and mandatory loads below it take their NaT
     * bit from the collection word in memory (see ia64_rse_store_one and
     * ia64_rse_load_one).
     */
    uint64_t rse_rnat_low;
} IA64RSEState;

typedef struct IA64AlatState {
    /* Architected ALAT contents; active_count is a derived fast-path cache. */
    IA64AlatEntry alat[IA64_ALAT_ENTRIES];
    uint32_t alat_active_count;
    bool alat_full;
} IA64AlatState;

typedef struct IA64FPTransactionState {
    /* Transient rollback snapshot for one faultable FP instruction. */
    uint64_t backup_fr[IA64_FR_COUNT];
    uint64_t backup_fr_nat[2];
    uint64_t backup_fr_sig[2];
    uint64_t backup_fr_ext_mant[IA64_FR_COUNT];
    uint32_t backup_fr_ext_exp[IA64_FR_COUNT];
    uint64_t backup_fr_ext_sign[2];
    uint64_t backup_fr_ext_valid[2];
    uint64_t backup_fr_int_value[IA64_FR_COUNT];
    uint64_t backup_fr_int_origin[2];
    uint64_t backup_pr[IA64_PR_COUNT];
    uint64_t backup_fr_mask[2];
    uint64_t backup_pr_mask;
    uint64_t backup_psr_mf;
    /* FPSR flags and ISR.code trap bits from the register-format engine. */
    uint32_t flags;
    uint32_t trap;
    bool active;
} IA64FPTransactionState;

typedef struct IA64FPState {
    /*
     * Authoritative IA-64 register-format representation.  fr is the
     * significand/binary64 execution cache; fr_ext_* and fr_int_* retain
     * values that cannot be represented losslessly by that cache.
     */
    uint64_t fr[IA64_FR_COUNT];
    uint64_t fr_nat[2];
    uint64_t fr_sig[2];
    uint64_t fr_ext_mant[IA64_FR_COUNT];
    uint32_t fr_ext_exp[IA64_FR_COUNT];
    uint64_t fr_ext_sign[2];
    uint64_t fr_ext_valid[2];
    uint64_t fr_int_value[IA64_FR_COUNT];
    uint64_t fr_int_origin[2];
    bool rotating_fr_live;
    /*
     * RRB.FR changes that the rotating part of the arrays above has not
     * followed yet: logical register 32 + n is at index
     * 32 + (n + fr_unsettled_shift) % 96.  ia64_settle_rotating_fr() clears
     * it; code that names a rotating FR runs with 0.
     */
    uint8_t fr_unsettled_shift;

    IA64FPTransactionState transaction;

    /* Architected software-assist handoff retained until FPSWA consumes it. */
    uint64_t fpswa_result_low;
    uint64_t fpswa_result_high;
    uint64_t fpswa_flags;
    uint8_t fpswa_dest_fr;
    uint8_t fpswa_dest_pr;
    uint8_t fpswa_sf;
    bool fpswa_pending;
    bool fpswa_fpa;

    /* Derived SoftFloat execution status. */
    float_status fp_status;
} IA64FPState;

/*
 * Caller context saved across a virtual-mode SAL_PROC call that the machine
 * re-enters physically (see ia64_sal_runtime_enter).  PSR.i is clear in the
 * call, so only an INIT handler can call SAL again on the same processor,
 * and it runs with PSR.mc set: two calls are the most there can be.
 */
typedef struct IA64SalBridgeCall {
    IA64FirmwareDebugRseState rse;
    uint64_t psr;
    uint64_t b0;
    uint64_t sp;
    uint64_t gp;
    uint64_t rsc;
} IA64SalBridgeCall;

typedef struct IA64SalBridgeState {
    IA64SalBridgeCall call[2];
    bool active;
    bool nested;
} IA64SalBridgeState;

typedef struct IA64FirmwareDebugState {
    /* Device/firmware bridge state, deliberately outside CPUArchState. */
    uint8_t context[IA64_FW_DEBUG_CONTEXT_SIZE];
    IA64FirmwareDebugRseState rse;
    uint16_t vector;
    bool context_valid;
    bool handler_active;
    bool rse_valid;
} IA64FirmwareDebugState;

#endif /* TARGET_IA64_INTERNALS_H */
