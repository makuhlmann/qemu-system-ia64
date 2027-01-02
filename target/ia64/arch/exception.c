/*
 * IA-64 exception and interruption delivery.
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "cpu.h"
#include "arch/arch.h"
#include "debug.h"
#include "exec-access.h"
#include "idle.h"
#include "ia32/ia32.h"
#include "trace.h"

const uint16_t ia64_ivt_vectors[IA64_EXCP_MAX] = {
    [IA64_EXCP_NONE]             = 0,
    [IA64_EXCP_BREAK]            = 0x2c00,
    [IA64_EXCP_ILLEGAL]          = 0x5400,
    [IA64_EXCP_RESERVED_TEMPLATE] = 0x5400,
    [IA64_EXCP_VHPT_FAULT]       = 0x0000,
    [IA64_EXCP_ITLB_FAULT]       = 0x0400,
    [IA64_EXCP_DTLB_FAULT]       = 0x0800,
    [IA64_EXCP_ALT_ITLB]         = 0x0c00,
    [IA64_EXCP_ALT_DTLB]         = 0x1000,
    [IA64_EXCP_DATA_NESTED_TLB]  = 0x1400,
    [IA64_EXCP_DATA_ACCESS]      = 0x5300,
    [IA64_EXCP_GENERAL]          = 0x5400,
    [IA64_EXCP_NAT_CONSUMPTION]  = 0x5600,
    [IA64_EXCP_EXTINT]           = 0x3000,
    [IA64_EXCP_UNALIGNED]        = 0x5a00,
    [IA64_EXCP_PAGE_NOT_PRESENT] = 0x5000,
    [IA64_EXCP_INST_ACCESS]      = 0x5200,
    [IA64_EXCP_DATA_DIRTY]       = 0x2000,
    [IA64_EXCP_INST_ACCESS_BIT]  = 0x2400,
    [IA64_EXCP_DATA_ACCESS_BIT]  = 0x2800,
    [IA64_EXCP_INST_KEY_MISS]    = 0x1800,
    [IA64_EXCP_DATA_KEY_MISS]    = 0x1c00,
    [IA64_EXCP_KEY_PERMISSION]   = 0x5100,
    [IA64_EXCP_UNIMPL_DATA_ADDR] = 0x5400,
    [IA64_EXCP_UNIMPL_INST_ADDR] = 0x5e00,
    [IA64_EXCP_PRIVILEGED_OP]    = 0x5400,
    [IA64_EXCP_PRIVILEGED_REG]   = 0x5400,
    [IA64_EXCP_RESERVED_REG_FIELD] = 0x5400,
    [IA64_EXCP_FP_FAULT]         = 0x5c00,
    [IA64_EXCP_FP_TRAP]          = 0x5d00,
    [IA64_EXCP_DISABLED_ISA_TRANSITION] = 0x5400,
    [IA64_EXCP_DISABLED_FP]      = 0x5500,
    [IA64_EXCP_UNSUPPORTED_DATA_REFERENCE] = 0x5b00,
    /*
     * The virtualization extensions post-date the reference SDM revision,
     * which leaves 0x6100 through 0x6800 reserved.  0x6100 is the first
     * reserved slot after the single-step trap and is where the Virtualization
     * fault vector was subsequently defined.
     */
    [IA64_EXCP_VIRTUALIZATION]   = 0x6100,
    [IA64_EXCP_IA32_EXCEPTION]  = 0x6900,
    [IA64_EXCP_IA32_INTERCEPT]  = 0x6a00,
    [IA64_EXCP_IA32_INTERRUPT]  = 0x6b00,
    [IA64_EXCP_TAKEN_BRANCH]    = 0x5f00,
    [IA64_EXCP_SINGLE_STEP]     = 0x6000,
    [IA64_EXCP_LOWER_PRIV_TRANSFER] = 0x5e00,
    [IA64_EXCP_DEBUG]           = 0x5900,
};

G_NORETURN void ia64_raise_exception(CPUIA64State *env, uint32_t exception,
                            uint64_t fault_ip, uint64_t fault_imm,
                            uint32_t fault_slot)
{
    CPUState *cs = env_cpu(env);

    trace_ia64_exception_raise(cs->cpu_index, exception, fault_ip, fault_imm,
                               fault_slot, env->cr_isr);
    if (exception == IA64_EXCP_RESERVED_REG_FIELD) {
        qemu_log_mask(CPU_LOG_INT,
                      "ia64 reserved-field exception ip=%016" PRIx64
                      " imm=%016" PRIx64 " slot=%u isr=%016" PRIx64
                      " cfm=%016" PRIx64 "\n",
                      fault_ip, fault_imm, fault_slot, env->cr_isr,
                      ia64_rse_current_cfm(env));
    }
    env->ip = fault_ip;
    env->exception_state.fault_ip = fault_ip;
    env->exception_state.fault_imm = fault_imm;
    env->exception_state.fault_slot = fault_slot;
    env->exception_state.fault_exception = exception;
    env->exception_state.exception = exception;
    cs->exception_index = exception;
    ia64_exec_exit(env);
}

G_NORETURN void ia64_ia32_unsupported(CPUIA64State *env)
{
    cpu_abort(env_cpu(env),
              "IA-32 instruction set execution is not implemented "
              "(IP=0x%016" PRIx64 " PSR=0x%016" PRIx64 ")\n",
              env->ip, env->psr);
}

G_NORETURN void
ia64_raise_disabled_isa_transition(CPUIA64State *env, uint64_t fault_ip,
                                   uint32_t fault_slot)
{
    env->cr_isr = 4ULL << 4;
    ia64_raise_exception(env, IA64_EXCP_DISABLED_ISA_TRANSITION,
                           fault_ip, 0, fault_slot);
}

/*
 * A breakpoint pair: the even register holds the address, the odd one the
 * enables (bits 63:62), the privilege-level mask (bits 59:56, bit 56 for
 * level 0) and the address mask (bits 55:0).  Address bits 63:56 have no
 * mask bits and are always compared (SDM Vol. 2 7.1.1, Table 7-1).
 */
#define IA64_DEBUG_MASK_BITS  0x00ffffffffffffffULL
#define IA64_DEBUG_PLM_SHIFT  56
#define IA64_IBR_X            (1ULL << 63)

static bool ia64_debug_pair_matches(uint64_t address, uint64_t control,
                                    unsigned cpl, uint64_t reference,
                                    uint64_t ignored)
{
    uint64_t mask = (control | ~IA64_DEBUG_MASK_BITS) & ~ignored;

    return (control & (1ULL << (IA64_DEBUG_PLM_SHIFT + cpl))) &&
           ((reference ^ address) & mask) == 0;
}

/*
 * Each instruction of a bundle whose address matches an enabled IBR pair
 * takes an Instruction Debug fault, unless PSR.id holds it off for this one
 * instruction; IBR.addr{3:0} is not compared (SDM Vol. 2 7.1, 7.1.1).
 */
void ia64_check_instruction_debug(CPUIA64State *env, uint64_t ip,
                                  uint32_t slot)
{
    unsigned cpl = ia64_psr_cpl(env->psr);
    unsigned pair;

    if (!(env->psr & IA64_PSR_DB) || (env->psr & IA64_PSR_ID)) {
        return;
    }
    for (pair = 0; pair < IA64_IBR_PAIRS; pair++) {
        uint64_t control = env->ibr[pair * 2 + 1];

        if ((control & IA64_IBR_X) &&
            ia64_debug_pair_matches(env->ibr[pair * 2], control, cpl, ip,
                                    0xf)) {
            env->exception_state.fault_addr = ip;
            env->cr_isr = IA64_ISR_X;
            ia64_raise_exception(env, IA64_EXCP_DEBUG, ip, 0, slot);
        }
    }
}

#define IA64_DBR_R            (1ULL << 63)
#define IA64_DBR_W            (1ULL << 62)

/*
 * A reference of len bytes that is aligned matches on any byte of its datum,
 * 16 bytes for a 10-byte operand and for cmp8xchg16; an unaligned one only
 * on a byte it accesses (SDM Vol. 2 7.1.2).  Itanium 2 also takes Data Debug
 * on any unaligned access across a 16-byte boundary while a pair is enabled
 * for it, whatever its address (251110-003 12.3, the freedom 7.1.2 gives
 * for unaligned datums).  ISR.r and ISR.w in access select
 * the pairs with DBR.r and DBR.w set; pl is the privilege level of the
 * reference.
 */
bool ia64_data_debug_hit(CPUIA64State *env, uint64_t va, uint32_t datum,
                         uint32_t len, uint64_t access, unsigned pl)
{
    uint32_t align = is_power_of_2(len) ? len : datum;
    bool aligned = (va & (align - 1)) == 0;
    bool cross16 = !aligned && ia64_env_cpu_class(env)->dbr_cross16 &&
                   (va & 15) + len > 16;
    uint64_t start = va;
    unsigned pair, i;

    if (!(env->psr & IA64_PSR_DB) || (env->psr & IA64_PSR_DD)) {
        return false;
    }
    if (aligned) {
        start = va & ~(uint64_t)(datum - 1);
        len = datum;
    }
    for (pair = 0; pair < IA64_DBR_PAIRS; pair++) {
        uint64_t address = env->dbr[pair * 2];
        uint64_t control = env->dbr[pair * 2 + 1];

        if ((!((access & IA64_ISR_R) && (control & IA64_DBR_R)) &&
             !((access & IA64_ISR_W) && (control & IA64_DBR_W))) ||
            !(control & (1ULL << (IA64_DEBUG_PLM_SHIFT + pl)))) {
            continue;
        }
        if (cross16) {
            return true;
        }
        for (i = 0; i < len; i++) {
            if (ia64_debug_pair_matches(address, control, pl, start + i, 0)) {
                return true;
            }
        }
    }
    return false;
}

G_NORETURN void ia64_raise_unaligned(CPUIA64State *env, uint64_t addr,
                            uint64_t isr_access, uint64_t fault_info)
{
    bool unimplemented = env->psr & IA64_PSR_DT ?
                         !ia64_va_is_implemented(env, addr) :
                         !ia64_pa_is_implemented(env, addr);

    /*
     * An unimplemented address precludes a concurrent unaligned-reference
     * condition (SDM Vol. 2, Table 5-3).  Alignment is checked in generated
     * code before a normal memory access reaches the MMU, so preserve that
     * qualification here as well.
     */
    if (unimplemented) {
        ia64_raise_unimplemented_data_address(
            env, addr, isr_access, false);
    }

    /*
     * The same generated-code ordering would otherwise report an unaligned
     * reference ahead of a translation or PTE fault.  Architecturally the
     * access translates first and only the subsequent memory read/write
     * detects the misalignment, so every fault tlb_translate() can raise
     * outranks Unaligned Data Reference.
     */
    ia64_raise_pre_unaligned_data_fault(
        env, addr, (isr_access & IA64_ISR_W) != 0,
        (isr_access & (IA64_ISR_R | IA64_ISR_W)) ==
        (IA64_ISR_R | IA64_ISR_W),
        fault_info & ~3ULL, fault_info & 3);

    env->exception_state.fault_addr = addr;
    env->cr_isr = isr_access;
    if (ia64_current_code_tlb_ed(env)) {
        env->cr_isr |= IA64_ISR_ED;
    }
    ia64_raise_exception(env, IA64_EXCP_UNALIGNED, fault_info & ~3ULL, 0,
                           fault_info & 3);
}

G_NORETURN void ia64_raise_nat_consumption(CPUIA64State *env,
                                           uint64_t isr_access,
                                  uint64_t fault_info)
{
    if (env->psr & IA64_PSR_IC) {
        env->cr_ifa = 0;
    }
    env->cr_isr = IA64_ISR_CODE_REG_NAT | isr_access;
    ia64_raise_exception(env, IA64_EXCP_NAT_CONSUMPTION,
                           fault_info & ~3ULL, 0, fault_info & 3);
}

/*
 * Only fc, lfetch, probe, tpa and tak are non-access instructions (SDM Vol 2
 * 5.5.2); mov to IFA, the inserts and the purges report ISR.na = 0.  ISR.sp
 * and ISR.ed are always 0 (Table 8-2).
 */
G_NORETURN void
ia64_raise_unimplemented_data_address(CPUIA64State *env, uint64_t va,
                                      uint64_t access, bool is_non_access)
{
    uint64_t isr = IA64_GENEX_UNIMPL_DATA_ADDR | access;

    if (is_non_access) {
        isr |= IA64_ISR_NA;
    }

    env->cr_ifa = va;
    env->cr_isr = isr;
    ia64_raise_exception(env, IA64_EXCP_UNIMPL_DATA_ADDR,
                           ia64_ip_bundle_addr(env->ip), 0,
                           (env->psr & IA64_PSR_RI_MASK) >>
                           IA64_PSR_RI_SHIFT);
}

#ifndef CONFIG_USER_ONLY
G_NORETURN void ia64_cpu_do_unaligned_access(CPUState *cs, vaddr addr,
                                                    MMUAccessType access_type,
                                                    int mmu_idx,
                                                    uintptr_t retaddr)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);
    CPUIA64State *env = &cpu->env;

    (void)mmu_idx;
    if (env->psr & IA64_PSR_IS) {
        ia64_ia32_unaligned_access(&env->ia32, addr, access_type, retaddr);
    }
    ia64_exec_restore_state(env, retaddr);
    env->exception_state.fault_ip = env->ip;
    env->exception_state.fault_addr = addr;
    env->exception_state.fault_imm = 0;
    env->cr_isr = access_type == MMU_DATA_STORE ? IA64_ISR_W : IA64_ISR_R;
    if (ia64_current_code_tlb_ed(env)) {
        env->cr_isr |= IA64_ISR_ED;
    }
    env->exception_state.exception = IA64_EXCP_UNALIGNED;
    cs->exception_index = IA64_EXCP_UNALIGNED;
    ia64_exec_exit(env);
}
#endif

static bool ia64_exception_writes_ifa(IA64Exception excp)
{
    switch (excp) {
    case IA64_EXCP_VHPT_FAULT:
    case IA64_EXCP_ITLB_FAULT:
    case IA64_EXCP_DTLB_FAULT:
    case IA64_EXCP_ALT_ITLB:
    case IA64_EXCP_ALT_DTLB:
    case IA64_EXCP_DATA_ACCESS:
    case IA64_EXCP_INST_ACCESS:
    case IA64_EXCP_INST_KEY_MISS:
    case IA64_EXCP_DATA_KEY_MISS:
    case IA64_EXCP_KEY_PERMISSION:
    case IA64_EXCP_DATA_DIRTY:
    case IA64_EXCP_INST_ACCESS_BIT:
    case IA64_EXCP_DATA_ACCESS_BIT:
    case IA64_EXCP_NAT_CONSUMPTION:
    case IA64_EXCP_UNALIGNED:
    case IA64_EXCP_UNSUPPORTED_DATA_REFERENCE:
    case IA64_EXCP_PAGE_NOT_PRESENT:
    case IA64_EXCP_UNIMPL_DATA_ADDR:
    case IA64_EXCP_DEBUG:
        return true;
    default:
        return false;
    }
}

#define IA64_PSR_INTERRUPTION_PRESERVED_MASK \
    (IA64_PSR_UP | IA64_PSR_MFL | IA64_PSR_MFH | IA64_PSR_PK | \
     IA64_PSR_DT | IA64_PSR_RT | IA64_PSR_MC | IA64_PSR_IT)

/* Traps of the native instruction set taken once an instruction completes. */
static bool ia64_exception_is_completion_trap(IA64Exception excp)
{
    return excp == IA64_EXCP_TAKEN_BRANCH || excp == IA64_EXCP_SINGLE_STEP ||
           excp == IA64_EXCP_LOWER_PRIV_TRANSFER || excp == IA64_EXCP_FP_TRAP ||
           excp == IA64_EXCP_UNIMPL_INST_ADDR;
}

static uint64_t ia64_interruption_psr(CPUIA64State *env)
{
    uint64_t psr = env->psr & IA64_PSR_INTERRUPTION_PRESERVED_MASK;

    if (env->cr_dcr & IA64_DCR_BE) {
        psr |= IA64_PSR_BE;
    }
    if (env->cr_dcr & IA64_DCR_PP) {
        psr |= IA64_PSR_PP;
    }

    return psr;
}

static void ia64_deliver_exception(CPUState *cs, IA64Exception excp,
                                   uint64_t fault_addr, uint8_t slot)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);
    uint64_t vector;
    uint64_t isr_status = 0;
    uint64_t ia32_fault_ip = 0;
    uint64_t ia32_next_ip = 0;
    bool psr_ic_inflight;
    bool collect;
    bool ia32;
    bool ia32_entry_trap;
    bool ia32_transition_trap;
    bool ia32_trap = false;

    if (excp >= IA64_EXCP_MAX || excp == IA64_EXCP_NONE) {
        return;
    }
    /* A higher-priority interruption discards a pending completion trap. */
    cpu->env.exception_state.completion_trap_armed = false;

    ia32 = cpu->env.psr & IA64_PSR_IS;
    ia32_transition_trap = cpu->env.exception_state.ia32_transition_trap;
    ia32_entry_trap = ia32 && ia32_transition_trap;
    if (ia32_entry_trap) {
        /*
         * br.ia/rfi committed the IA-32 register image, but their IA-64
         * trap records retain the original 64-bit target and source bundle.
         */
        ia64_ia32_abort_sse_instruction(&cpu->env);
        ia64_ia32_sync_to_ia64(&cpu->env);
    } else if (ia32 || ia32_transition_trap) {
        if (excp == IA64_EXCP_IA32_EXCEPTION ||
            excp == IA64_EXCP_IA32_INTERCEPT ||
            excp == IA64_EXCP_IA32_INTERRUPT) {
            ia32_fault_ip = (uint32_t)cpu->env.exception_state.fault_ip;
            ia32_trap = cpu->env.exception_state.ia32_trap;
            ia32_next_ip = ia32_trap ?
                (uint32_t)cpu->env.exception_state.fault_imm :
                ia32_fault_ip;
        } else if (excp == IA64_EXCP_EXTINT) {
            /* SDM Vol. 2, 3.3.5.6: IIPA has the last executed instruction. */
            ia32_fault_ip = (uint32_t)cpu->env.ip;
            ia32_next_ip = ia64_ia32_virtual_ip(&cpu->env);
        } else {
            ia32_fault_ip = (uint32_t)cpu->env.exception_state.fault_ip;
            ia32_next_ip = ia32_fault_ip;
        }
        if (ia32) {
            ia64_ia32_abort_sse_instruction(&cpu->env);
            ia64_ia32_sync_to_ia64(&cpu->env);
        }
    }

    vector = ia64_ivt_vectors[excp];
    switch (excp) {
    case IA64_EXCP_VHPT_FAULT:
    case IA64_EXCP_ITLB_FAULT:
    case IA64_EXCP_DTLB_FAULT:
    case IA64_EXCP_ALT_ITLB:
    case IA64_EXCP_ALT_DTLB:
    case IA64_EXCP_DATA_NESTED_TLB:
    case IA64_EXCP_DATA_ACCESS:
    case IA64_EXCP_INST_ACCESS:
    case IA64_EXCP_INST_KEY_MISS:
    case IA64_EXCP_DATA_KEY_MISS:
    case IA64_EXCP_KEY_PERMISSION:
    case IA64_EXCP_DATA_DIRTY:
    case IA64_EXCP_INST_ACCESS_BIT:
    case IA64_EXCP_DATA_ACCESS_BIT:
    case IA64_EXCP_NAT_CONSUMPTION:
    case IA64_EXCP_UNALIGNED:
    case IA64_EXCP_UNSUPPORTED_DATA_REFERENCE:
    case IA64_EXCP_PAGE_NOT_PRESENT:
    case IA64_EXCP_UNIMPL_DATA_ADDR:
    case IA64_EXCP_UNIMPL_INST_ADDR:
    case IA64_EXCP_PRIVILEGED_OP:
    case IA64_EXCP_PRIVILEGED_REG:
    case IA64_EXCP_RESERVED_REG_FIELD:
    case IA64_EXCP_FP_FAULT:
    case IA64_EXCP_FP_TRAP:
    case IA64_EXCP_DISABLED_ISA_TRANSITION:
    case IA64_EXCP_DISABLED_FP:
    case IA64_EXCP_IA32_EXCEPTION:
    case IA64_EXCP_IA32_INTERCEPT:
    case IA64_EXCP_IA32_INTERRUPT:
    case IA64_EXCP_TAKEN_BRANCH:
    case IA64_EXCP_SINGLE_STEP:
    case IA64_EXCP_LOWER_PRIV_TRANSFER:
    case IA64_EXCP_DEBUG:
        isr_status = cpu->env.cr_isr;
        break;
    default:
        break;
    }
    qemu_log_mask(CPU_LOG_INT,
                  "ia64 exception excp=%u vector=0x%04x ip=0x%016" PRIx64
                  " fault=0x%016" PRIx64 " slot=%u psr=0x%016" PRIx64
                  " ifa=0x%016" PRIx64 " isr=0x%016" PRIx64 "\n",
                  excp, ia64_ivt_vectors[excp], cpu->env.ip, fault_addr,
                  slot, cpu->env.psr, cpu->env.cr_ifa, cpu->env.cr_isr);
    /*
     * An external interrupt reads an in-flight PSR.ic as its new value, which
     * SDM 2.3 Vol. 2 3.2.3 lets any reader of an in-flight resource do.  HP-UX
     * 11i v3's fcachephys sets PSR.ic and PSR.i with one ssm (not the
     * ssm psr.ic ;; srlz.d ; ssm psr.i of 5.8.2.1) and panics on the ISR.ni of
     * an interrupt taken before its srlz.d.
     */
    psr_ic_inflight = cpu->env.exception_state.psr_ic_inflight &&
                      excp != IA64_EXCP_EXTINT;
    collect = cpu->env.psr & IA64_PSR_IC;
    trace_ia64_exception_deliver(cs->cpu_index, excp, vector, cpu->env.ip,
                                 fault_addr, slot, cpu->env.cr_isr, collect);

    /*
     * An interruption is an instruction serialization operation and also
     * performs data serialization (SDM Vol. 2, 3.1.4).  Complete any TLB
     * purges before the handler can make instruction or data references.
     */
    ia64_flush_suppressed_tlb(&cpu->env);
    cpu->env.exception_state.psr_suppression_before_insn = 0;
    ia64_tlb_serialize(&cpu->env, 1, 1);

    if (collect) {
        cpu->env.cr_ipsr = cpu->env.psr & ~IA64_PSR_RI_MASK;
        if (ia32_entry_trap) {
            cpu->env.cr_iip = cpu->env.exception_state.fault_ip;
            cpu->env.cr_iipa = cpu->env.exception_state.fault_imm;
        } else if (ia32 || ia32_transition_trap) {
            cpu->env.cr_iip = ia32_next_ip;
            cpu->env.cr_iipa = ia32_fault_ip;
        } else if (ia64_exception_is_completion_trap(excp)) {
            /*
             * IIP and IPSR.ri name the next instruction, IIPA and ISR.ei the
             * trapping one (SDM Vol. 2 7.1).
             */
            cpu->env.cr_ipsr = cpu->env.psr;
            cpu->env.cr_iip = ia64_ip_bundle_addr(cpu->env.ip);
            cpu->env.cr_iipa = cpu->env.exception_state.fault_imm;
        } else {
            cpu->env.cr_ipsr |=
                ((uint64_t)slot & 3) << IA64_PSR_RI_SHIFT;
            cpu->env.cr_iip = ia64_ip_bundle_addr(cpu->env.ip);
            cpu->env.cr_iipa = cpu->env.last_successful_bundle;
        }
        if (ia64_exception_writes_ifa(excp)) {
            cpu->env.cr_ifa = fault_addr;
        }
        /*
         * A collected interruption records the interrupted IP/PSR and clears
         * IFS.v.  The interrupted frame remains current until the handler
         * executes cover, which then copies CFM into IFS.ifm.
         */
        cpu->env.cr_ifs = 0;

        if (excp == IA64_EXCP_BREAK) {
            cpu->env.cr_iim = cpu->env.exception_state.fault_imm;
        }
    }

    if (excp != IA64_EXCP_DATA_NESTED_TLB) {
        cpu->env.cr_isr = isr_status;
        if ((!ia32 || ia32_entry_trap) && slot > 0) {
            cpu->env.cr_isr |= ((uint64_t)slot & 3) << IA64_ISR_EI_SHIFT;
        }
        if (!collect || psr_ic_inflight) {
            cpu->env.cr_isr |= IA64_ISR_NI;
        }
    }
    ia64_rse_delivery_check(&cpu->env, excp);
    ia64_firmware_debug_capture(&cpu->env, vector, collect);
    /*
     * Interruption delivery clears RSE.CFLE (SDM Vol.2 6.6): the
     * handler runs with the (possibly incomplete) interrupted frame,
     * which is completed by cover or by an rfi resuming the loads.
     */
    cpu->env.rse.rse_cfle = false;

    ia64_trace_interruption(&cpu->env, excp, vector, collect);
    ia64_set_psr(&cpu->env, ia64_interruption_psr(&cpu->env));
    cpu->env.exception_state.psr_ic_inflight = false;

    cpu->env.ip = (cpu->env.cr_iva & ~0x7fffULL) | vector;
    cpu->env.instruction_group_start = true;
    if (excp == IA64_EXCP_EXTINT) {
        cs->halted = 0;
    }

    cpu->env.exception_state.exception = 0;
    cpu->env.exception_state.ia32_trap = false;
    cpu->env.exception_state.ia32_transition_trap = false;
    cpu->env.interrupt.pending_extint = 0;
}

static bool ia64_exception_is_translation_fault(IA64Exception excp)
{
    switch (excp) {
    case IA64_EXCP_VHPT_FAULT:
    case IA64_EXCP_ITLB_FAULT:
    case IA64_EXCP_DTLB_FAULT:
    case IA64_EXCP_ALT_ITLB:
    case IA64_EXCP_ALT_DTLB:
    case IA64_EXCP_DATA_NESTED_TLB:
        return true;
    default:
        return false;
    }
}

static bool ia64_exception_uses_psr_ri_slot(IA64Exception excp, uint64_t isr)
{
    switch (excp) {
    case IA64_EXCP_EXTINT:
    case IA64_EXCP_ITLB_FAULT:
    case IA64_EXCP_ALT_ITLB:
    case IA64_EXCP_INST_ACCESS:
    case IA64_EXCP_INST_ACCESS_BIT:
        return true;
    case IA64_EXCP_PAGE_NOT_PRESENT:
        return isr & IA64_ISR_X;
    default:
        return false;
    }
}

static bool ia64_take_completion_trap(CPUState *cs);

/*
 * A fault on the fetch of the next instruction ranks below the traps of the
 * instruction that completed before it (SDM Vol. 2 5.5.2).  TCG can look up
 * a branch target, and so fault on its fetch, before the traps of the branch
 * are delivered; the fetch faults again once the trap handler returns.
 */
static bool ia64_fetch_fault_yields_to_completion_trap(CPUIA64State *env,
                                                       int excp)
{
    if (!env->exception_state.completion_trap_armed ||
        !(env->cr_isr & IA64_ISR_X)) {
        return false;
    }
    switch (excp) {
    case IA64_EXCP_VHPT_FAULT:
    case IA64_EXCP_ITLB_FAULT:
    case IA64_EXCP_ALT_ITLB:
    case IA64_EXCP_INST_ACCESS:
    case IA64_EXCP_INST_ACCESS_BIT:
    case IA64_EXCP_INST_KEY_MISS:
    case IA64_EXCP_KEY_PERMISSION:
    case IA64_EXCP_PAGE_NOT_PRESENT:
    case IA64_EXCP_NAT_CONSUMPTION:
        return true;
    default:
        return false;
    }
}

/*
 * A mandatory RSE load that restores the frame of a br.ret delivers its fault
 * on the target instruction with ISR.ir (SDM Vol. 2 6.6, Table 6-6), so the
 * traps of the br.ret come first; the load faults again when the handler's
 * rfi resumes the frame.  rfi discards its own traps before its loads.
 */
static bool ia64_frame_restore_fault_yields_to_completion_trap(
    CPUIA64State *env, int excp)
{
    if (!env->exception_state.completion_trap_armed ||
        (env->cr_isr & (IA64_ISR_RS | IA64_ISR_IR | IA64_ISR_X)) !=
        (IA64_ISR_RS | IA64_ISR_IR)) {
        return false;
    }
    switch (excp) {
    case IA64_EXCP_UNIMPL_DATA_ADDR:
    case IA64_EXCP_ALT_DTLB:
    case IA64_EXCP_VHPT_FAULT:
    case IA64_EXCP_DTLB_FAULT:
    case IA64_EXCP_PAGE_NOT_PRESENT:
    case IA64_EXCP_NAT_CONSUMPTION:
    case IA64_EXCP_DATA_KEY_MISS:
    case IA64_EXCP_KEY_PERMISSION:
    case IA64_EXCP_DATA_ACCESS:
    case IA64_EXCP_DATA_ACCESS_BIT:
    case IA64_EXCP_DEBUG:
        return true;
    default:
        return false;
    }
}

/*
 * Delivering a fault or trap writes only this CPU's state: CRs, PSR, the
 * register banks, its own TLB and softmmu entries.  Guest memory that the
 * firmware unaligned assist reads takes the BQL itself for MMIO.  An
 * external interrupt reads the SAPIC IRR, which devices and other CPUs
 * write under the BQL.
 */
bool ia64_cpu_do_interrupt_needs_bql(CPUState *cs)
{
    return cs->exception_index == IA64_EXCP_EXTINT;
}

void ia64_cpu_do_interrupt(CPUState *cs)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);
    int excp = cs->exception_index;
    uint64_t fault_addr;
    uint8_t slot;
    bool ia32_entry_trap;

    if (excp == IA64_EXCP_NONE) {
        return;
    }
    ia64_idle_exception(cs);
    if ((ia64_fetch_fault_yields_to_completion_trap(&cpu->env, excp) ||
         ia64_frame_restore_fault_yields_to_completion_trap(&cpu->env,
                                                            excp)) &&
        ia64_take_completion_trap(cs)) {
        return;
    }
    cpu->env.exception_state.fault_exception = excp;
    ia32_entry_trap = (cpu->env.psr & IA64_PSR_IS) &&
                      cpu->env.exception_state.ia32_transition_trap;

    if (!(cpu->env.psr & IA64_PSR_IC) &&
        !ia64_exception_is_translation_fault(excp) &&
        cpu->env.cr_iva == 0 &&
        (excp == IA64_EXCP_BREAK ||
         excp == IA64_EXCP_ILLEGAL ||
         excp == IA64_EXCP_RESERVED_TEMPLATE ||
         excp == IA64_EXCP_PRIVILEGED_OP ||
         excp == IA64_EXCP_PRIVILEGED_REG ||
         excp == IA64_EXCP_RESERVED_REG_FIELD ||
         excp == IA64_EXCP_DISABLED_ISA_TRANSITION ||
         excp == IA64_EXCP_DISABLED_FP)) {
        /*
         * Bare loader tests have no IVT.  Keep decoder/sentinel faults at
         * the faulting bundle for inspection, and use break as a monitor stop.
         * Other faults may deliberately target a handler at IVA-relative
         * vectors, even when IVA is zero.
         */
        if (excp == IA64_EXCP_BREAK) {
            cs->halted = 1;
            cs->exception_index = IA64_EXCP_NONE;
        } else {
            cpu->env.ip = cpu->env.exception_state.fault_ip;
        }
        return;
    }

    fault_addr = cpu->env.cr_ifa;
    switch (excp) {
    case IA64_EXCP_BREAK:
    case IA64_EXCP_ILLEGAL:
    case IA64_EXCP_RESERVED_TEMPLATE:
    case IA64_EXCP_PRIVILEGED_OP:
    case IA64_EXCP_PRIVILEGED_REG:
    case IA64_EXCP_RESERVED_REG_FIELD:
    case IA64_EXCP_FP_FAULT:
    case IA64_EXCP_FP_TRAP:
    case IA64_EXCP_DISABLED_ISA_TRANSITION:
    case IA64_EXCP_DISABLED_FP:
    case IA64_EXCP_IA32_EXCEPTION:
    case IA64_EXCP_IA32_INTERCEPT:
    case IA64_EXCP_IA32_INTERRUPT:
    case IA64_EXCP_TAKEN_BRANCH:
    case IA64_EXCP_SINGLE_STEP:
    case IA64_EXCP_LOWER_PRIV_TRANSFER:
        fault_addr = cpu->env.exception_state.fault_ip;
        break;
    case IA64_EXCP_UNIMPL_INST_ADDR:
        if (ia32_entry_trap) {
            fault_addr = cpu->env.exception_state.fault_ip;
        } else {
            cpu->env.ip = cpu->env.psr & IA64_PSR_IT ?
                          ia64_va_canonicalize(&cpu->env, cpu->env.ip) :
                          ia64_pa_canonicalize(&cpu->env, cpu->env.ip);
            fault_addr = cpu->env.ip;
        }
        break;
    case IA64_EXCP_UNALIGNED:
    case IA64_EXCP_DEBUG:
        /* CR.IFA is only written for a collected interruption. */
        fault_addr = cpu->env.exception_state.fault_addr;
        break;
    case IA64_EXCP_EXTINT:
        break;
    default:
        break;
    }
    slot = cpu->env.exception_state.fault_slot;
    if (ia32_entry_trap) {
        /* The excepting instruction is the IA-64 br.ia/rfi source slot. */
    } else if (cpu->env.psr & IA64_PSR_IS) {
        slot = 0;
    } else if (ia64_exception_uses_psr_ri_slot(excp, cpu->env.cr_isr)) {
        slot = (cpu->env.psr & IA64_PSR_RI_MASK) >> IA64_PSR_RI_SHIFT;
    }
    if (ia64_psr_cpl(cpu->env.psr) == 3 &&
        excp != IA64_EXCP_EXTINT) {
        uint64_t cfm =
            cpu->env.cfm_sof |
            ((uint64_t)cpu->env.cfm_sol << IA64_CFM_SOL_SHIFT) |
            ((uint64_t)cpu->env.cfm_sor << IA64_CFM_SOR_SHIFT) |
            ((uint64_t)cpu->env.cfm_rrb_gr << IA64_CFM_RRB_GR_SHIFT) |
            ((uint64_t)cpu->env.cfm_rrb_fr << IA64_CFM_RRB_FR_SHIFT) |
            ((uint64_t)cpu->env.cfm_rrb_pr << IA64_CFM_RRB_PR_SHIFT);

        /* Detailed user-mode exception context is opt-in via -d int. */
        qemu_log_mask(CPU_LOG_INT,
                      "ia64 user exception excp=%d ip=%016" PRIx64
                      " fault=%016" PRIx64 " slot=%u psr=%016" PRIx64
                      " isr=%016" PRIx64 " bsp=%016" PRIx64
                      " bspstore=%016" PRIx64 " rsc=%016" PRIx64
                      " cfm=%016" PRIx64 "\n",
                      excp, cpu->env.ip, fault_addr, slot, cpu->env.psr,
                      cpu->env.cr_isr, cpu->env.ar_bsp,
                      cpu->env.ar_bspstore, cpu->env.ar_rsc, cfm);

    }

    if (excp == IA64_EXCP_UNALIGNED &&
        ia64_try_emulate_firmware_unaligned(cs, fault_addr, slot)) {
        cs->exception_index = IA64_EXCP_NONE;
        return;
    }

    if (excp == IA64_EXCP_EXTINT) {
        if (ia64_sapic_has_pending(&cpu->env)) {
            ia64_deliver_exception(cs, excp, fault_addr, slot);
            cpu->env.interrupt.pending_extint = 0;
        }
    } else {
        ia64_deliver_exception(cs, excp, fault_addr, slot);
    }
    cs->exception_index = IA64_EXCP_NONE;
}

/*
 * Lower-Privilege Transfer, Taken Branch and Single Step traps are taken
 * after the instruction completes (SDM Vol. 2 5.5.2, step 8).  The
 * instruction notes its conditions here and ia64_cpu_exec_interrupt()
 * delivers them before the next instruction starts; any interruption the
 * instruction raises instead discards them.  code holds ISR.code trap bits.
 */
void ia64_completion_trap_arm(CPUIA64State *env, uint64_t iipa,
                              uint32_t slot, uint64_t code)
{
    env->exception_state.completion_trap_armed = false;
    ia64_completion_trap_note(env, iipa, slot, code, false);
}

void ia64_completion_trap_note(CPUIA64State *env, uint64_t iipa,
                               uint32_t slot, uint64_t code, bool taken)
{
    IA64ExceptionState *es = &env->exception_state;
    CPUState *cs = env_cpu(env);

    if (!es->completion_trap_armed) {
        es->completion_trap_armed = true;
        es->completion_trap_taken = false;
        es->completion_trap_code = 0;
        es->completion_trap_iipa = iipa;
        es->completion_trap_slot = slot;
    }
    es->completion_trap_code |= code;
    es->completion_trap_taken |= taken;
    cpu_set_interrupt(cs, IA64_INTERRUPT_COMPLETION_TRAP);
    /* Leave the TB chain before the next instruction, as a kick would. */
    qatomic_set(&cs->neg.icount_decr.u16.high, -1);
}

/*
 * A taken branch, a taken chk or an rfi to an unimplemented address takes an
 * Unimplemented Instruction Address trap on that instruction, together with
 * its other traps (SDM Vol. 2 4.3.3, 5.5.2 step 7, Table 8-3).  The address
 * shows on the fetch of the target, after the TB exit left the slot of the
 * instruction in fault_slot.
 */
G_NORETURN void ia64_raise_unimplemented_target(CPUIA64State *env,
                                                uint64_t ip)
{
    CPUState *cs = env_cpu(env);

    env->ip = ip;
    ia64_completion_trap_note(env, env->last_successful_bundle,
                              env->exception_state.fault_slot,
                              IA64_ISR_CODE_UI, true);
    cs->exception_index = IA64_EXCP_NONE;
    ia64_exec_exit(env);
}

static bool ia64_take_completion_trap(CPUState *cs)
{
    CPUIA64State *env = cpu_env(cs);
    IA64ExceptionState *es = &env->exception_state;
    uint64_t code = es->completion_trap_code;
    uint32_t ri = (env->psr & IA64_PSR_RI_MASK) >> IA64_PSR_RI_SHIFT;
    IA64Exception excp;

    cpu_reset_interrupt(cs, IA64_INTERRUPT_COMPLETION_TRAP);
    if (!es->completion_trap_armed) {
        return false;
    }
    es->completion_trap_armed = false;
    /*
     * IP and RI still naming the instruction mean it has not completed: its
     * TB was restarted and it will note its traps again.  A taken branch
     * may target its own slot, so it is recorded explicitly.  The L+X
     * instruction of an MLX starts at RI 1 but notes slot 2.
     */
    if (code == 0 || (env->psr & IA64_PSR_IS) ||
        (!es->completion_trap_taken &&
         ia64_ip_bundle_addr(env->ip) == es->completion_trap_iipa &&
         (ri == es->completion_trap_slot ||
          (ri == 1 && es->completion_trap_slot == 2)))) {
        return false;
    }

    /*
     * An instruction that left the TB with its traps armed did not fetch the
     * next bundle, which can be past the implemented addresses.
     */
    if ((env->psr & IA64_PSR_IT) ? !ia64_va_is_implemented(env, env->ip) :
                                   !ia64_pa_is_implemented(env, env->ip)) {
        code |= IA64_ISR_CODE_UI;
    }

    /* Priority order of SDM Vol. 2 Table 5-6; ISR.code keeps every bit. */
    if (code & IA64_ISR_CODE_UI) {
        excp = IA64_EXCP_UNIMPL_INST_ADDR;
    } else if (code & IA64_ISR_CODE_LP) {
        excp = IA64_EXCP_LOWER_PRIV_TRANSFER;
    } else if (code & IA64_ISR_CODE_TB) {
        excp = IA64_EXCP_TAKEN_BRANCH;
    } else {
        excp = IA64_EXCP_SINGLE_STEP;
    }
    env->cr_isr = code;
    if (env->rse.rse_dirty < 0 || env->rse.rse_dirty_nat < 0) {
        /* The frame restore of a br.ret faulted (SDM Vol. 2 6.8). */
        env->cr_isr |= IA64_ISR_IR;
    }
    es->fault_ip = env->ip;
    es->fault_imm = es->completion_trap_iipa;
    es->fault_slot = es->completion_trap_slot;
    es->fault_exception = excp;
    es->exception = excp;
    cs->exception_index = excp;
    ia64_cpu_do_interrupt(cs);
    return true;
}

/*
 * An INIT is taken at an instruction boundary, whatever PSR.i, and enters
 * PALE_INIT (SDM Vol. 2 5.8.3.9, 11.4.1) instead of an IVT vector.
 */
static void ia64_deliver_init(CPUState *cs)
{
    CPUIA64State *env = &ia64_cpu_from_cpu_state(cs)->env;
    bool ia32 = env->psr & IA64_PSR_IS;
    uint64_t ipsr = env->psr;
    uint64_t iip;

    env->exception_state.completion_trap_armed = false;
    if (ia32 || env->exception_state.ia32_transition_trap) {
        iip = ia64_ia32_virtual_ip(env);
        ipsr &= ~IA64_PSR_RI_MASK;
        if (ia32) {
            ia64_ia32_abort_sse_instruction(env);
            ia64_ia32_sync_to_ia64(env);
        }
    } else {
        iip = ia64_ip_bundle_addr(env->ip);
    }
    ia64_flush_suppressed_tlb(env);
    env->exception_state.psr_suppression_before_insn = 0;
    ia64_tlb_serialize(env, 1, 1);
    env->rse.rse_cfle = false;
    ia64_pal_init_event(env, iip, ipsr);
    cs->halted = 0;
    env->exception_state.exception = 0;
    env->exception_state.ia32_trap = false;
    env->exception_state.ia32_transition_trap = false;
}

/*
 * A PMI is taken at an instruction boundary while PSR.ic is 1, whatever
 * PSR.i, and enters PALE_PMI (SDM Vol. 2 11.5.1): the highest pending vector
 * first, PAL's 4-15 above SAL's 0-3.  PAL has no PMI work of its own, and
 * a SAL vector that arrives before SAL registered its handler "will just
 * return to the interrupted context": neither leaves a trace the
 * interrupted context can see, since the interruption registers it
 * overwrites are not readable while PSR.ic is 1.
 */
static void ia64_deliver_pmi(CPUState *cs)
{
    CPUIA64State *env = &ia64_cpu_from_cpu_state(cs)->env;
    bool ia32 = env->psr & IA64_PSR_IS;
    uint64_t ipsr = env->psr;
    unsigned vector = 31 - clz32(env->pal.pal_pmi_pending);
    uint64_t iip;

    env->pal.pal_pmi_pending &= ~(1u << vector);
    if (env->pal.pal_pmi_pending == 0) {
        cpu_reset_interrupt(cs, IA64_INTERRUPT_PMI);
    }
    if (vector >= IA64_PMI_SAL_VECTORS || env->pal.pal_pmi_entry == 0) {
        return;
    }
    env->exception_state.completion_trap_armed = false;
    if (ia32 || env->exception_state.ia32_transition_trap) {
        iip = ia64_ia32_virtual_ip(env);
        ipsr &= ~IA64_PSR_RI_MASK;
        if (ia32) {
            ia64_ia32_abort_sse_instruction(env);
            ia64_ia32_sync_to_ia64(env);
        }
    } else {
        iip = ia64_ip_bundle_addr(env->ip);
    }
    ia64_flush_suppressed_tlb(env);
    env->exception_state.psr_suppression_before_insn = 0;
    ia64_tlb_serialize(env, 1, 1);
    trace_ia64_pmi(cs->cpu_index, "deliver", vector, iip);
    ia64_pal_pmi_event(env, iip, ipsr, vector);
    cs->halted = 0;
    env->exception_state.exception = 0;
    env->exception_state.ia32_trap = false;
    env->exception_state.ia32_transition_trap = false;
}

bool ia64_cpu_exec_interrupt(CPUState *cs, int interrupt_request)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);
    bool nmi_pending = cpu->env.interrupt.sapic_irr[0] & (1ULL << 2);
    /*
     * PSR.i gates NMI too; only TPR and the in-service priority do not mask
     * it (SDM Vol. 2 rev 1.0 Table 5-7, 11.8.2.3).  In IA-32 code EFLAG.if
     * and CFLG.if do not gate NMI (Table 3-2, PSR.i).
     */
    bool interrupt_enabled = cpu->env.psr & IA64_PSR_I;
    /*
     * While RSE.CFLE is set, instruction execution is stalled until
     * the mandatory RSE loads complete (SDM Vol.2 6.6).  This
     * implementation performs the whole load sequence without
     * accepting external interrupts (SDM Vol.2 6.7 permits, but does
     * not require, mandatory sequences to be interruptible), and it
     * extends the same deferral to any state in which the current
     * frame is still incomplete (SDM Vol.2 6.8): after a mandatory
     * load faults, the frame stays incomplete until the handler
     * executes cover or an rfi resumes the loads, and delivering an
     * asynchronous interrupt on top of a partially materialized frame
     * would let the nested handler spill registers that were never
     * loaded.  No kick marks the frame becoming complete: the loads end in
     * the helper that started them, or in an rfi whose PSR.i write has
     * kicked already (ia64_set_psr()); only a handler that set PSR.i before
     * its cover would need one.
     */
    bool rse_frame_complete = !cpu->env.rse.rse_cfle &&
        cpu->env.rse.rse_dirty >= 0 && cpu->env.rse.rse_dirty_nat >= 0;

    if ((cpu->env.psr & IA64_PSR_IS) && !nmi_pending) {
        uint32_t eflags = cpu_compute_eflags(&cpu->env.ia32);
        bool virtual_if = !(cpu->env.ar_cflg & (1ULL << 7)) ||
                          (eflags & IF_MASK);

        interrupt_enabled = (cpu->env.psr & IA64_PSR_I) && virtual_if &&
                            !(cpu->env.ia32.hflags & HF_INHIBIT_IRQ_MASK);
    }

    if ((interrupt_request & IA64_INTERRUPT_COMPLETION_TRAP) &&
        ia64_take_completion_trap(cs)) {
        return true;
    }

    if ((interrupt_request & IA64_INTERRUPT_INIT) &&
        !(cpu->env.psr & IA64_PSR_MC) && rse_frame_complete) {
        cpu_reset_interrupt(cs, IA64_INTERRUPT_INIT);
        ia64_deliver_init(cs);
        return true;
    }

    if ((interrupt_request & IA64_INTERRUPT_PMI) &&
        (cpu->env.psr & IA64_PSR_IC) && rse_frame_complete) {
        if (cpu->env.pal.pal_pmi_pending == 0) {
            cpu_reset_interrupt(cs, IA64_INTERRUPT_PMI);
        } else {
            ia64_deliver_pmi(cs);
            return true;
        }
    }

    if ((interrupt_request & CPU_INTERRUPT_HARD) &&
        interrupt_enabled &&
        ia64_sapic_has_pending(&cpu->env) &&
        rse_frame_complete) {
        cs->exception_index = IA64_EXCP_EXTINT;
        ia64_cpu_do_interrupt(cs);
        return true;
    }
    if (interrupt_request & IA64_INTERRUPT_IDLE) {
        return ia64_idle_probe_begin(cs);
    }
    return false;
}
