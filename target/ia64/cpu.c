/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 CPU QOM and execution-engine glue.
 *
 * Instruction decoding, family generators, and architectural helper logic
 * live in decode/, translate/, and arch/ respectively.
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qemu/log.h"
#include "qemu/timer.h"
#include "cpu.h"
#include "arch/arch.h"
#include "idle.h"
#include "ia32/ia32.h"
#include "debug.h"
#include "translate/translate.h"
#include "exec/cputlb.h"
#include "exec/cpu-common.h"
#include "exec/page-protection.h"
#include "exec/target_page.h"
#include "exec/translation-block.h"
#include "hw/core/sysemu-cpu-ops.h"
#include "hw/core/boards.h"
#include "hw/core/qdev-properties.h"
#include "exec/tb-flush.h"
#include "accel/tcg/cpu-ops.h"
#include "tcg/debug-assert.h"
#include "exec/translator.h"
#include "exec/helper-proto.h"
#include "system/memory.h"

#define HELPER_H "helper.h"
#include "exec/helper-info.c.inc"
#undef HELPER_H

static void ia64_cpu_set_pc(CPUState *cs, vaddr value)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);

    if (cpu->env.psr & IA64_PSR_IS) {
        cpu->env.ia32.eip =
            (uint32_t)(value - cpu->env.ia32.segs[R_CS].base);
    }
    cpu->env.ip = value;
}

static vaddr ia64_cpu_get_pc(CPUState *cs)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);

    return cpu->env.psr & IA64_PSR_IS ?
           ia64_ia32_virtual_ip(&cpu->env) : cpu->env.ip;
}


static void ia64_itc_scale_set(IA64ItcScale *s, uint64_t mul, uint64_t div)
{
    if (div == 0) {
        /* No ITC rate: convert everything to 0 rather than divide by 0. */
        mul = 0;
        div = 1;
    }
    s->mul = mul;
    s->div = div;
    s->div_inv = div > 1 ? (uint64_t)(((unsigned __int128)1 << 64) / div) :
                           UINT64_MAX;
    s->max_in = mul ? UINT64_MAX / mul : UINT64_MAX;
}

/* itc_hz / 1e9 in lowest terms for ia64_itc_scale(). */
static void ia64_itc_scale_init(CPUIA64State *env)
{
    uint64_t a = env->itc_hz;
    uint64_t b = NANOSECONDS_PER_SECOND;

    while (b != 0) {
        uint64_t t = a % b;

        a = b;
        b = t;
    }
    ia64_itc_scale_set(&env->itc_to_ticks, env->itc_hz / a,
                       NANOSECONDS_PER_SECOND / a);
    ia64_itc_scale_set(&env->itc_to_ns, NANOSECONDS_PER_SECOND / a,
                       env->itc_hz / a);
}

static TCGTBCPUState ia64_get_tb_cpu_state(CPUState *cs)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);
    uint64_t psr = cpu->env.psr;
    CPUX86State *xenv = &cpu->env.ia32;

    if (psr & IA64_PSR_IS) {
        uint32_t cs_base = xenv->segs[R_CS].base;
        uint32_t flags = xenv->hflags |
            (xenv->eflags &
             (IOPL_MASK | TF_MASK | RF_MASK | VM_MASK | AC_MASK)) |
            ia64_ia32_tb_state(&cpu->env) |
            ((psr & IA64_PSR_DT) ? IA64_TB_FLAG_IA32_PSR_DT : 0) |
            ((psr & IA64_PSR_DB) ? IA64_TB_FLAG_IA32_PSR_DB : 0) |
            ((psr & IA64_PSR_AC) ? IA64_TB_FLAG_IA32_PSR_AC : 0) |
            ((psr & IA64_PSR_SS) ? TF_MASK : 0);

        return (TCGTBCPUState) {
            .pc = (uint32_t)(cs_base + xenv->eip),
            .cs_base = cs_base,
            .flags = flags | IA64_TB_FLAG_PSR_IS,
        };
    }

    uint32_t flags =
        ((psr >> 17) & IA64_TB_FLAG_DT) |
        ((psr >> 35) & IA64_TB_FLAG_IT) |
        ((psr >> (IA64_PSR_RI_SHIFT - IA64_TB_FLAG_RI_SHIFT)) &
         IA64_TB_FLAG_RI_MASK) |
        ((psr >> 8) & IA64_TB_FLAG_PSR_IC) |
        /* PSR.be (bit 1) -> flag bit 6, PSR.ac (bit 3) -> flag bit 8: both <<5. */
        ((psr << 5) & (IA64_TB_FLAG_BE | IA64_TB_FLAG_PSR_AC)) |
        ((uint32_t)cpu->env.instruction_group_start << 7) |
        ((psr >> (IA64_PSR_CPL_SHIFT - IA64_TB_FLAG_CPL_SHIFT)) &
         IA64_TB_FLAG_CPL_MASK);

    flags |= (psr & IA64_PSR_FAULT_SUPPRESS_MASK) != 0 ?
             IA64_TB_FLAG_PSR_SUPPRESS : 0;
    flags |= ((psr & IA64_PSR_SS) ? IA64_TB_FLAG_PSR_SS : 0) |
             ((psr & IA64_PSR_TB) ? IA64_TB_FLAG_PSR_TB : 0);
    /*
     * Two 8-byte loads: generated code has just stored the words one by
     * one, and one 16-byte load of both (as compilers merge this) misses
     * store forwarding on every TB lookup.
     */
    flags |= (qatomic_read(&cpu->env.nat[0]) |
              qatomic_read(&cpu->env.nat[1])) == 0 ?
             IA64_TB_FLAG_NAT_CLEAR : 0;
    flags |= (psr & IA64_PSR_DFL) ? IA64_TB_FLAG_PSR_DFL : 0;
    flags |= (psr & IA64_PSR_DB) ? IA64_TB_FLAG_PSR_DB : 0;

    return (TCGTBCPUState) {
        .pc = cpu->env.ip,
        .cs_base = cpu->env.cfm_sof |
                   ((uint64_t)cpu->env.cfm_sol << IA64_TB_CS_BASE_SOL_SHIFT),
        .flags = flags,
    };
}

void ia64_tlb_bump_generation(CPUIA64State *env, bool is_ifetch)
{
    IA64MicroTlbEntry *micro = is_ifetch ? env->mmu.tlb_inst_micro :
                                           env->mmu.tlb_data_micro;
    uint32_t *generation = is_ifetch ? &env->mmu.tlb_inst_generation :
                                       &env->mmu.tlb_data_generation;

    (*generation)++;
    if (*generation == 0) {
        *generation = 1;
        memset(micro, 0, sizeof(*micro) * IA64_MICRO_TLB_SIZE);
    }
}

void ia64_tlb_bump_slot_generation(CPUIA64State *env, bool is_ifetch,
                                   uint16_t slot)
{
    IA64TlbEntry *tlb = is_ifetch ? env->mmu.tlb_inst :
                                    env->mmu.tlb_data;

    g_assert(slot < IA64_TLB_MAX);
    if (++tlb[slot].micro_generation == 0) {
        /*
         * A wrapped slot version could validate a very old hint.  Make the
         * wrap unambiguous by invalidating all hints before reusing version
         * one.  This path requires over four billion changes to one slot.
         */
        tlb[slot].micro_generation = 1;
        ia64_tlb_bump_generation(env, is_ifetch);
    }
}

const IA64TlbEntry *ia64_tlb_find_slow(CPUIA64State *env, uint64_t va,
                                       uint32_t rid, bool is_ifetch)
{
    IA64TlbEntry *tlb = is_ifetch ? env->mmu.tlb_inst : env->mmu.tlb_data;
    const IA64TlbIndex *index = is_ifetch ? &env->mmu.tlb_inst_index :
                                            &env->mmu.tlb_data_index;
    IA64MicroTlbEntry *micro = is_ifetch ? env->mmu.tlb_inst_micro :
                                           env->mmu.tlb_data_micro;
    uint32_t generation = is_ifetch ? env->mmu.tlb_inst_generation :
                                      env->mmu.tlb_data_generation;
    int slot = ia64_tlb_index_find(index, tlb, va, rid);
    IA64TlbEntry *entry;

    if (slot < 0) {
        return NULL;
    }
    entry = &tlb[slot];
    micro[ia64_micro_tlb_index(va, rid)] = (IA64MicroTlbEntry) {
        .va = entry->va,
        .page_mask = entry->page_mask,
        .rid = entry->rid,
        .generation = generation,
        .slot_generation = entry->micro_generation,
        .slot = slot,
        .valid = true,
    };
    return entry;
}

static void ia64_cpu_synchronize_from_tb(CPUState *cs,
                                         const TranslationBlock *tb)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);

    if (tb->flags & IA64_TB_FLAG_PSR_IS) {
        tcg_debug_assert(!tcg_cflags_has(cs, CF_PCREL));
        cpu->env.ia32.eip = (uint32_t)(tb->pc - tb->cs_base);
        cpu->env.ip = (uint32_t)tb->pc;
        return;
    }

    uint64_t ri =
        (tb->flags & IA64_TB_FLAG_RI_MASK) >> IA64_TB_FLAG_RI_SHIFT;

    tcg_debug_assert(!tcg_cflags_has(cs, CF_PCREL));
    cpu->env.ip = tb->pc;
    /*
     * Translation-time instruction fetch faults occur before generated TCG
     * can update PSR.ri.  Restore the slot encoded in the TB key along with
     * its bundle address; otherwise a stale slot from the preceding TB is
     * saved in IPSR and rfi can skip the faulting bundle's prologue.
     */
    cpu->env.psr = (cpu->env.psr & ~IA64_PSR_RI_MASK) |
                   (ri << IA64_PSR_RI_SHIFT);
}

static void ia64_restore_state_to_opc(CPUState *cs,
                                       const TranslationBlock *tb,
                                       const uint64_t *data)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);

    if (tb->flags & IA64_TB_FLAG_PSR_IS) {
        CPUX86State *xenv = &cpu->env.ia32;
        uint64_t new_pc;

        if (tb_cflags(tb) & CF_PCREL) {
            uint64_t pc = xenv->eip + tb->cs_base;

            new_pc = (pc & TARGET_PAGE_MASK) | data[0];
        } else {
            new_pc = data[0];
        }
        xenv->eip = (uint32_t)(new_pc - tb->cs_base);
        cpu->env.ip = (uint32_t)new_pc;
        if (data[1] != CC_OP_DYNAMIC) {
            xenv->cc_op = data[1];
        }
        return;
    }

    cpu->env.ip = data[0];
}

static int ia64_cpu_mmu_index(CPUState *cs, bool ifetch)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);

    if (cpu->env.psr & (ifetch ? IA64_PSR_IT : IA64_PSR_DT)) {
        return MMU_IDX_VIRT_CPL(ia64_psr_cpl(cpu->env.psr));
    }
    return MMU_PHYS_IDX;
}

static vaddr ia64_pointer_wrap(CPUState *cs, int mmu_idx,
                               vaddr result, vaddr base)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);

    return cpu->env.psr & IA64_PSR_IS ? (uint32_t)result : result;
}


static int ia64_tlb_perm_to_prot(uint8_t perm)
{
    int prot = 0;

    if (perm & IA64_TLB_R) {
        prot |= PAGE_READ;
    }
    if (perm & IA64_TLB_W) {
        prot |= PAGE_WRITE;
    }
    if (perm & IA64_TLB_X) {
        prot |= PAGE_EXEC;
    }
    return prot;
}

static int ia64_tlb_prot_for_pte_psr(uint64_t pte, uint8_t perm,
                                     bool is_ifetch, uint64_t psr)
{
    int prot = ia64_tlb_perm_to_prot(perm);

    /* IA-64 has independent instruction and data translation caches. */
    prot &= is_ifetch ? PAGE_EXEC : (PAGE_READ | PAGE_WRITE);

    /*
     * QEMU's software TLB may satisfy later accesses without re-entering
     * tlb_fill.  Do not cache write permission for a clean IA-64 PTE: a
     * later store must take Data Dirty so the OS can update the PTE or break
     * copy-on-write sharing.
     */
    if (!is_ifetch && !(psr & IA64_PSR_DA)) {
        if (!(pte & IA64_PTE_ACCESSED)) {
            prot &= ~(PAGE_READ | PAGE_WRITE);
        }
        if (!(pte & IA64_PTE_DIRTY)) {
            prot &= ~PAGE_WRITE;
        }
    } else if (is_ifetch && !(psr & IA64_PSR_IA) &&
               !(pte & IA64_PTE_ACCESSED)) {
        prot &= ~PAGE_EXEC;
    }

    return prot;
}

static int ia64_tlb_prot_for_pte(CPUIA64State *env, uint64_t pte,
                                 uint8_t perm, bool is_ifetch)
{
    return ia64_tlb_prot_for_pte_psr(pte, perm, is_ifetch, env->psr);
}

static void ia64_record_suppressed_tlb_fill(CPUIA64State *env, vaddr addr,
                                             int mmu_idx)
{
    uint64_t page = addr & TARGET_PAGE_MASK;
    uint16_t idxmap = 1u << mmu_idx;
    uint8_t i;

    for (i = 0; i < env->exception_state.suppressed_tlb_count; i++) {
        if (env->exception_state.suppressed_tlb_pages[i] == page) {
            env->exception_state.suppressed_tlb_idxmaps[i] |= idxmap;
            return;
        }
    }

    if (env->exception_state.suppressed_tlb_count == IA64_SUPPRESSED_TLB_MAX) {
        env->exception_state.suppressed_tlb_overflow = true;
        return;
    }

    i = env->exception_state.suppressed_tlb_count++;
    env->exception_state.suppressed_tlb_pages[i] = page;
    env->exception_state.suppressed_tlb_idxmaps[i] = idxmap;
}

static void ia64_record_suppressed_tlb_fill_if_needed(
    CPUIA64State *env, vaddr addr, int mmu_idx, uint64_t pte, uint8_t perm,
    bool is_ifetch, int prot)
{
    uint64_t unsuppressed_psr = env->psr & ~(IA64_PSR_DA | IA64_PSR_IA);
    int unsuppressed_prot;

    if (!(env->psr & (IA64_PSR_DA | IA64_PSR_IA))) {
        return;
    }

    unsuppressed_prot = ia64_tlb_prot_for_pte_psr(
        pte, perm, is_ifetch, unsuppressed_psr);
    if (prot != unsuppressed_prot) {
        ia64_record_suppressed_tlb_fill(env, addr, mmu_idx);
    }
}

void ia64_flush_suppressed_tlb(CPUIA64State *env)
{
    CPUState *cs = env_cpu(env);
    uint8_t i;

    if (env->exception_state.suppressed_tlb_overflow) {
        tlb_flush(cs);
    } else {
        for (i = 0; i < env->exception_state.suppressed_tlb_count; i++) {
            tlb_flush_page_by_mmuidx(
                cs, env->exception_state.suppressed_tlb_pages[i],
                env->exception_state.suppressed_tlb_idxmaps[i]);
        }
    }

    env->exception_state.suppressed_tlb_count = 0;
    env->exception_state.suppressed_tlb_overflow = false;
}

static void ia64_tlb_set_entry_page(CPUState *cs, vaddr addr, hwaddr pa,
                                    uint64_t page_size, int prot, int mmu_idx,
                                    IA64MemorySpeculation speculation,
                                    uint8_t memory_attribute)
{
    CPUTLBEntryFull full = {
        .phys_addr = pa & TARGET_PAGE_MASK,
        .attrs = MEMTXATTRS_UNSPECIFIED,
        .prot = prot,
        .lg_page_size = TARGET_PAGE_BITS,
    };

    (void)page_size;
    full.extra.ia64.speculation = speculation;
    full.extra.ia64.memory_attribute = memory_attribute;
    tlb_set_page_full(cs, mmu_idx, addr & TARGET_PAGE_MASK, &full);
}

static hwaddr ia64_cpu_get_phys_page_debug(CPUState *cs, vaddr addr)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);
    uint64_t pa;

    if (!ia64_mmu_translate_debug(&cpu->env, addr, &pa)) {
        return -1;
    }
    return pa & TARGET_PAGE_MASK;
}

static bool ia64_cpu_tlb_fill(CPUState *cs, vaddr addr, int size,
                              MMUAccessType access_type, int mmu_idx,
                              bool probe, uintptr_t retaddr)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);
    bool is_ifetch = (access_type == MMU_INST_FETCH);
    uint8_t needed = is_ifetch ? IA64_TLB_X :
                     (access_type == MMU_DATA_STORE ? IA64_TLB_W :
                      IA64_TLB_R);
    uint64_t pa;
    uint8_t perm;
    uint32_t rid;
    IA64Exception excp;
    bool is_rse = !is_ifetch &&
                  ((MMU_IDX_RSE_MASK >> mmu_idx) & 1 ||
                   mmu_idx == MMU_IDX_RSE_PHYS);
    uint8_t access_level;
    bool virt_translation_enabled;

    if (!probe && is_ifetch && (cpu->env.psr & IA64_PSR_IS) &&
        (uint32_t)addr == ia64_ia32_virtual_ip(&cpu->env)) {
        /*
         * The first executable-page lookup happens before x86 decoding.
         * Preserve the architectural ordering of IA-32 instruction
         * breakpoint and code-fetch faults ahead of instruction TLB faults.
         */
        ia64_ia32_check_fetch_fault_priority(&cpu->env, addr, 0);
    }

    rid = ia64_region_rid(&cpu->env, addr);
    if (mmu_idx == MMU_PHYS_IDX || mmu_idx == MMU_IDX_RSE_PHYS) {
        if (!ia64_pa_is_implemented(&cpu->env, addr)) {
            if (probe) {
                return false;
            }
            if (is_ifetch && !(cpu->env.psr & IA64_PSR_IS)) {
                ia64_raise_unimplemented_target(
                    &cpu->env, ia64_pa_canonicalize(&cpu->env, addr));
            }
            excp = is_ifetch ? IA64_EXCP_UNIMPL_INST_ADDR :
                   IA64_EXCP_UNIMPL_DATA_ADDR;
            if (is_ifetch) {
                cpu->env.ip = ia64_pa_canonicalize(&cpu->env, addr);
            }
            goto raise_exception;
        }
        pa = ia64_physical_address(addr);
        ia64_tlb_set_entry_page(
            cs, addr, pa, TARGET_PAGE_SIZE,
            PAGE_READ | PAGE_WRITE | PAGE_EXEC, mmu_idx,
            (addr & IA64_PHYS_UC_BIT) ? IA64_MEM_NON_SPECULATIVE :
                                       IA64_MEM_LIMITED_SPECULATION,
            (addr & IA64_PHYS_UC_BIT) ? 4 : 0);
        return true;
    }

    if (is_rse) {
        access_level = mmu_idx - MMU_IDX_RSE_PL0;
    } else {
        g_assert(mmu_idx >= MMU_IDX_VIRT_CPL0 &&
                 mmu_idx <= MMU_IDX_VIRT_CPL3);
        access_level = mmu_idx - MMU_IDX_VIRT_CPL0;
    }

    /* A translated MMU index is itself the serialized translation state. */
    virt_translation_enabled = true;
    if (virt_translation_enabled && !ia64_va_is_implemented(&cpu->env, addr)) {
        if (probe) {
            return false;
        }
        if (is_ifetch && !(cpu->env.psr & IA64_PSR_IS)) {
            ia64_raise_unimplemented_target(
                &cpu->env, ia64_va_canonicalize(&cpu->env, addr));
        }
        excp = is_ifetch ? IA64_EXCP_UNIMPL_INST_ADDR :
               IA64_EXCP_UNIMPL_DATA_ADDR;
        if (is_ifetch) {
            cpu->env.ip = ia64_va_canonicalize(&cpu->env, addr);
        }
        goto raise_exception;
    }

    if (ia64_firmware_identity_pa(&cpu->env.firmware, cpu->env.cr_iva,
                                  is_ifetch ? addr : cpu->env.ip,
                                  cpu->env.psr, addr, &pa)) {
        int prot = is_ifetch ? PAGE_EXEC : (PAGE_READ | PAGE_WRITE);

        ia64_tlb_set_entry_page(cs, addr, pa, TARGET_PAGE_SIZE, prot,
                                mmu_idx, IA64_MEM_SPECULATIVE, 0);
        return true;
    }

    if (ia64_sal_boot_virtual_pa(&cpu->env, addr, &pa)) {
        int prot = is_ifetch ? PAGE_EXEC : (PAGE_READ | PAGE_WRITE);

        qemu_log_mask(CPU_LOG_MMU,
                      "ia64 firmware identity %c va=0x%016" PRIx64
                      " pa=0x%016" PRIx64 " psr=0x%016" PRIx64 "\n",
                      is_ifetch ? 'i' :
                      (access_type == MMU_DATA_STORE ? 'w' : 'd'),
                      (uint64_t)addr, pa, cpu->env.psr);
        ia64_tlb_set_entry_page(cs, addr, pa, TARGET_PAGE_SIZE, prot,
                                mmu_idx, IA64_MEM_SPECULATIVE, 0);
        return true;
    }

    {
        const IA64TlbEntry *entry = ia64_tlb_find_cached(
            &cpu->env, addr, rid, is_ifetch);

        if (entry) {
            int prot;
            IA64Exception pte_excp;

            ia64_tlb_entry_translate(entry, addr, access_level, &pa, &perm);
            pte_excp = ia64_tlb_exception_for_access(
                &cpu->env, entry, perm, needed, is_ifetch,
                access_type == MMU_DATA_STORE, is_rse);
            if (pte_excp != IA64_EXCP_NONE) {
                if (probe) {
                    return false;
                }
                excp = pte_excp;
                goto raise_exception;
            }
            perm &= ~ia64_key_disabled_perm(&cpu->env, entry->key,
                                            is_ifetch, is_rse);
            prot = ia64_tlb_prot_for_pte(&cpu->env, entry->pte, perm,
                                         is_ifetch);
            ia64_record_suppressed_tlb_fill_if_needed(
                &cpu->env, addr, mmu_idx, entry->pte, perm, is_ifetch, prot);
            qemu_log_mask(CPU_LOG_MMU,
                          "ia64 tlb hit %c va=0x%016" PRIx64
                          " rid=0x%06" PRIx32 " pa=0x%016" PRIx64
                          " perm=0x%x\n",
                          is_ifetch ? 'i' : 'd', (uint64_t)addr, rid, pa,
                          perm);
            ia64_tlb_set_entry_page(
                cs, addr, pa, entry->ps, prot, mmu_idx,
                ia64_pte_memory_speculation(entry->pte),
                (entry->pte >> 2) & 7);
            return true;
        }
    }

    if (!is_ifetch) {
        const IA64TlbEntry *new_entry;
        uint64_t pte = 0;
        uint32_t key = 0;

        if (ia64_vhpt_walk_full(&cpu->env, addr, rid, false, is_rse,
                                access_level, &pa, &perm, &pte, &key,
                                &new_entry)) {
            int prot;
            IA64Exception pte_excp;
            uint64_t page_size = new_entry ? new_entry->ps : TARGET_PAGE_SIZE;

            pte_excp = new_entry ?
                ia64_tlb_exception_for_access(
                    &cpu->env, new_entry, perm, needed, false,
                    access_type == MMU_DATA_STORE, is_rse) :
                ia64_translation_exception_for_access(
                    &cpu->env, pte, key, perm, needed, false,
                    access_type == MMU_DATA_STORE, is_rse);
            if (pte_excp != IA64_EXCP_NONE) {
                if (probe) {
                    return false;
                }
                excp = pte_excp;
                goto raise_exception;
            }
            perm &= ~ia64_key_disabled_perm(
                &cpu->env, new_entry ? new_entry->key : key, false, is_rse);
            prot = ia64_tlb_prot_for_pte(&cpu->env,
                                         new_entry ? new_entry->pte : pte,
                                         perm, false);
            ia64_record_suppressed_tlb_fill_if_needed(
                &cpu->env, addr, mmu_idx,
                new_entry ? new_entry->pte : pte, perm, false, prot);
            qemu_log_mask(CPU_LOG_MMU,
                          "ia64 vhpt hit d va=0x%016" PRIx64
                          " rid=0x%06" PRIx32 " pa=0x%016" PRIx64
                          " perm=0x%x iha=0x%016" PRIx64 "\n",
                          (uint64_t)addr, rid, pa, perm,
                          ia64_vhpt_hash_address(&cpu->env, addr));
            ia64_tlb_set_entry_page(
                cs, addr, pa, page_size, prot, mmu_idx,
                ia64_pte_memory_speculation(new_entry ? new_entry->pte :
                                                        pte),
                ((new_entry ? new_entry->pte : pte) >> 2) & 7);
            return true;
        }
    }

    if (is_ifetch) {
        const IA64TlbEntry *new_entry;
        uint64_t pte = 0;
        uint32_t key = 0;

        if (ia64_vhpt_walk_full(&cpu->env, addr, rid, true, false,
                                access_level, &pa, &perm, &pte, &key,
                                &new_entry)) {
            int prot;
            IA64Exception pte_excp;
            uint64_t page_size = new_entry ? new_entry->ps : TARGET_PAGE_SIZE;

            pte_excp = new_entry ?
                ia64_tlb_exception_for_access(
                    &cpu->env, new_entry, perm, needed, true, false, false) :
                ia64_translation_exception_for_access(
                    &cpu->env, pte, key, perm, needed, true, false, false);
            if (pte_excp != IA64_EXCP_NONE) {
                if (probe) {
                    return false;
                }
                excp = pte_excp;
                goto raise_exception;
            }
            prot = ia64_tlb_prot_for_pte(&cpu->env,
                                         new_entry ? new_entry->pte : pte,
                                         perm, true);
            ia64_record_suppressed_tlb_fill_if_needed(
                &cpu->env, addr, mmu_idx,
                new_entry ? new_entry->pte : pte, perm, true, prot);
            qemu_log_mask(CPU_LOG_MMU,
                          "ia64 vhpt hit i va=0x%016" PRIx64
                          " rid=0x%06" PRIx32 " pa=0x%016" PRIx64
                          " perm=0x%x iha=0x%016" PRIx64 "\n",
                          (uint64_t)addr, rid, pa, perm,
                          ia64_vhpt_hash_address(&cpu->env, addr));
            ia64_tlb_set_entry_page(
                cs, addr, pa, page_size, prot, mmu_idx,
                ia64_pte_memory_speculation(new_entry ? new_entry->pte :
                                                        pte),
                ((new_entry ? new_entry->pte : pte) >> 2) & 7);
            return true;
        }
    }
    if (ia64_sal_boot_identity_pa_type(&cpu->env, addr, &pa, is_ifetch)) {
        int prot = is_ifetch ? PAGE_EXEC : (PAGE_READ | PAGE_WRITE);

        qemu_log_mask(CPU_LOG_MMU,
                      "ia64 sal boot identity %c va=0x%016" PRIx64
                      " pa=0x%016" PRIx64 " psr=0x%016" PRIx64 "\n",
                      is_ifetch ? 'i' :
                      (access_type == MMU_DATA_STORE ? 'w' : 'd'),
                      (uint64_t)addr, pa, cpu->env.psr);
        ia64_tlb_set_entry_page(cs, addr, pa, TARGET_PAGE_SIZE, prot,
                                mmu_idx, IA64_MEM_SPECULATIVE, 0);
        return true;
    }
    if (probe) {
        return false;
    }

    {
        uint64_t vhpt_entry_va;
        uint8_t vhpt_size;
        bool vhpt_long_format;
        bool vhpt_enabled = ia64_vhpt_walker_enabled(&cpu->env, addr,
                                                     is_ifetch, is_rse,
                                                     &vhpt_size,
                                                     &vhpt_long_format);

        if (!is_ifetch && ia64_data_nested_tlb_active(&cpu->env)) {
            excp = IA64_EXCP_DATA_NESTED_TLB;
        } else if (vhpt_enabled &&
                   ia64_vhpt_pte_not_present(&cpu->env, addr, is_ifetch,
                                             is_rse, &vhpt_entry_va)) {
            excp = IA64_EXCP_PAGE_NOT_PRESENT;
        } else if (!ia64_vhpt_entry_accessible(&cpu->env, addr, is_ifetch,
                                               is_rse, &vhpt_entry_va)) {
            excp = IA64_EXCP_VHPT_FAULT;
        } else if (vhpt_enabled) {
            excp = is_ifetch ? IA64_EXCP_ITLB_FAULT : IA64_EXCP_DTLB_FAULT;
        } else {
            excp = is_ifetch ? IA64_EXCP_ALT_ITLB : IA64_EXCP_ALT_DTLB;
        }
    }
raise_exception:
    if ((cpu->env.psr & IA64_PSR_IS) && retaddr) {
        cpu_restore_state(cs, retaddr);
        retaddr = 0;
    }
    if (cpu->env.psr & IA64_PSR_IS) {
        cpu->env.ip = ia64_ia32_virtual_ip(&cpu->env);
        cpu->env.exception_state.fault_ip = cpu->env.ip;
    }
    if (is_ifetch && excp == IA64_EXCP_PAGE_NOT_PRESENT &&
        (cpu->env.psr & IA64_PSR_IC) &&
        !(cpu->env.psr & IA64_PSR_IS)) {
        /*
         * IIP receives IP on interruption entry, and for faults it must point
         * at the faulting instruction bundle when interruption collection is
         * enabled.  Instruction fetch page-not-present faults may be raised
         * while looking up the next TB, before env->ip has otherwise advanced
         * to the fetched bundle.
         */
        cpu->env.ip = ia64_ip_bundle_addr(addr);
    }
    /*
     * IPSR.ri must name the slot execution resumes at.  PSR.ri holds
     * the current slot for data references and, for instruction
     * fetches, the slot the fetch will resume at (0 after a branch;
     * the interrupted slot when refetching after an rfi).  Without
     * this, an instruction-fetch fault would reuse a stale fault_slot
     * and the handler's rfi would skip slots of the target bundle.
     */
    cpu->env.exception_state.fault_slot =
        cpu->env.psr & IA64_PSR_IS ? 0 :
        (cpu->env.psr & IA64_PSR_RI_MASK) >> IA64_PSR_RI_SHIFT;
    if (cpu->env.psr & IA64_PSR_IC) {
        cpu->env.cr_ifa = is_ifetch && (cpu->env.psr & IA64_PSR_IS) ?
                          addr & ~0xfULL : addr;
        if (ia64_exception_initializes_iha(excp)) {
            cpu->env.cr_iha = ia64_vhpt_hash_address(&cpu->env, addr);
        }
        cpu->env.cr_itir = ia64_region_itir(
            &cpu->env, excp == IA64_EXCP_VHPT_FAULT ? cpu->env.cr_iha : addr);
    }
    if (excp != IA64_EXCP_DATA_NESTED_TLB) {
        if (excp == IA64_EXCP_UNIMPL_DATA_ADDR) {
            cpu->env.cr_isr = IA64_GENEX_UNIMPL_DATA_ADDR |
                              (access_type == MMU_DATA_STORE ?
                               IA64_ISR_W : IA64_ISR_R);
        } else if (excp == IA64_EXCP_UNIMPL_INST_ADDR) {
            cpu->env.cr_isr = IA64_GENEX_UNIMPL_INST_ADDR | IA64_ISR_X;
        } else {
            cpu->env.cr_isr = is_ifetch ? IA64_ISR_X :
                              (access_type == MMU_DATA_STORE ? IA64_ISR_W :
                               IA64_ISR_R);
            if (excp == IA64_EXCP_NAT_CONSUMPTION) {
                /*
                 * NaT Page Consumption reports ISR.code{5:4} = 2; the
                 * non-access code in ISR.code{3:0} is zero for an access.
                 */
                cpu->env.cr_isr |= IA64_ISR_CODE_NAT_PAGE;
            }
        }
        if (is_rse) {
            cpu->env.cr_isr |= IA64_ISR_RS;
            if (cpu->env.rse.rse_dirty < 0 || cpu->env.rse.rse_dirty_nat < 0) {
                /* Mandatory load for an incomplete frame (SDM 6.8). */
                cpu->env.cr_isr |= IA64_ISR_IR;
            }
        } else if (!is_ifetch && excp != IA64_EXCP_NAT_CONSUMPTION &&
                   excp != IA64_EXCP_UNIMPL_DATA_ADDR &&
                   ia64_current_code_tlb_ed(&cpu->env)) {
            /* SDM Table 8-2: ISR.ed is 0 for these two. */
            cpu->env.cr_isr |= IA64_ISR_ED;
        }
    }
    qemu_log_mask(CPU_LOG_MMU,
                  "ia64 tlb miss %c va=0x%016" PRIx64
                  " rid=0x%06" PRIx32 " ps=0x%016" PRIx64
                  " iha=0x%016" PRIx64 " pta=0x%016" PRIx64
                  " isr=0x%016" PRIx64 "\n",
                  is_ifetch ? 'i' :
                  (access_type == MMU_DATA_STORE ? 'w' : 'r'),
                  (uint64_t)addr, rid, cpu->env.cr_itir,
                  cpu->env.cr_iha, cpu->env.cr_pta, cpu->env.cr_isr);
    cs->exception_index = excp;
    if (cpu->env.psr & IA64_PSR_IS) {
        cpu_loop_exit(cs);
    }
    cpu_loop_exit_restore(cs, retaddr);
}


void ia64_cpu_set_boot_info(IA64CPU *cpu, const IA64BootInfo *info)
{
    cpu->boot_info = *info;
    cpu->boot_info_valid = true;
    cpu->boot_info_pending = true;
    CPU(cpu)->start_powered_off = info->powered_off;
}

void ia64_cpu_reset_to_boot_info(IA64CPU *cpu)
{
    g_assert(cpu->boot_info_valid);
    cpu->boot_info_pending = true;
    cpu_reset(CPU(cpu));
}

static void ia64_cpu_sale_reset_call_work(CPUState *cs, run_on_cpu_data data)
{
    IA64CPU *cpu = IA64_CPU(cs);

    (void)data;
    cpu->sale_reset_call = true;
    ia64_cpu_reset_to_boot_info(cpu);
}

/*
 * SAL returned to PAL_RESET (GR36 of the RECOVERY_CHECK call): no recovery
 * is needed.  PAL_RESET runs the first phase of the processor self-test,
 * which leaves the processor state undefined, and calls SALE_ENTRY again
 * with function RESET (SDM vol. 2 11.2.1, 11.2.2).  The emulation has no
 * self-test to run, so the second call is a processor reset into that entry
 * state.  The reset runs from the processor's work queue, outside the
 * translation block that took the break.
 */
void ia64_cpu_pal_reset_return(CPUIA64State *env)
{
    CPUState *cs = env_cpu(env);

    async_run_on_cpu(cs, ia64_cpu_sale_reset_call_work, RUN_ON_CPU_NULL);
    cs->halted = 1;
    cs->exception_index = EXCP_HLT;
    cpu_loop_exit(cs);
}

static void ia64_cpu_apply_boot_info(IA64CPU *cpu)
{
    CPUIA64State *env = &cpu->env;
    const IA64BootInfo *info = &cpu->boot_info;

    bool reset_call = cpu->sale_reset_call;

    cpu->sale_reset_call = false;
    if (!cpu->boot_info_valid || !cpu->boot_info_pending) {
        return;
    }
    cpu->boot_info_pending = false;

    if (info->raw_entry) {
        /*
         * Architected PALE_RESET exit state (SDM Vol.2 rev 1.1 sec 11.2.2)
         * for a healthy normal cold boot, synthesized so real SAL firmware
         * can be entered at SALE_ENTRY without running real PAL_A/PAL_B.
         * reset_hold has just zeroed the whole env; only the non-zero pieces
         * are set here.
         *
         * PSR.bn = 1 selects bank 1 for GR16-31.  Both banks are zero at
         * this point, so setting the bit without a bank swap is consistent;
         * GR20 below is the bank-1 register.
         *
         * A reset makes the RECOVERY_CHECK call; SAL's return to
         * raw_pal_reset_return makes the RESET call
         * (ia64_cpu_pal_reset_return).
         */
        env->psr = IA64_PSR_BN;
        env->ip = info->firmware_entry;
        env->gr[IA64_SALE_GR_STATE] = reset_call ?
            IA64_SALE_FUNCTION_RESET : IA64_SALE_FUNCTION_RECOVERY_CHECK;
        /*
         * On the RESET call IVA points at the capture IVT (SDM 11.2.2 has
         * PAL provide an IVT before SALE_ENTRY; we synthesize one); on the
         * RECOVERY_CHECK call it is 0.
         */
        env->cr_iva = reset_call ? info->iva : 0;
        /* All 96 stacked registers accessible: CFM.sof = 96, rest 0. */
        env->cfm_sof = IA64_STACKED_GR_COUNT;
        env->rse.rse_invalid = 0;
        /*
         * PTA is architecturally undefined here, but PTA.size below 15 is a
         * reserved encoding even with ve=0 (same reasoning as the synthetic
         * path below) — encode the minimal valid dont-care.
         */
        env->cr_pta = 15ULL << 2;
        env->gr[IA64_SALE_GR_PROC_ID] = ia64_cpu_geographic_id(cpu);
        env->gr[IA64_SALE_GR_PAL_PROC] = info->raw_pal_proc;
        env->gr[IA64_SALE_GR_PAL_RETURN] = reset_call ?
            info->raw_pal_auth : info->raw_pal_reset_return;
        /* Keep the physical stacked file coherent with the virtual view
         * (rse_bol = 0, no rotation: GR32+n maps to rse_pgr[n]). */
        env->rse.rse_pgr[IA64_SALE_GR_PROC_ID - IA64_SALE_GR_FROM_PAL] =
            ia64_cpu_geographic_id(cpu);
        env->rse.rse_pgr[IA64_SALE_GR_PAL_PROC - IA64_SALE_GR_FROM_PAL] =
            info->raw_pal_proc;
        env->rse.rse_pgr[IA64_SALE_GR_PAL_RETURN - IA64_SALE_GR_FROM_PAL] =
            env->gr[IA64_SALE_GR_PAL_RETURN];
        env->interrupt.pal_halt_wake = info->powered_off;
        env->ar_fpsr = IA64_FPSR_DEFAULT;
        set_float_rounding_mode(float_round_nearest_even, &env->fp.fp_status);
        set_flush_to_zero(false, &env->fp.fp_status);
        set_flush_inputs_to_zero(false, &env->fp.fp_status);
        set_default_nan_mode(false, &env->fp.fp_status);
        return;
    }

    env->psr = 0;
    env->ip = info->firmware_entry;
    env->br[IA64_BR_RETURN_LINK] = info->firmware_entry;
    /*
     * The flat-image entry is a handoff with an empty frame, not a reset:
     * every stacked physical register is invalid.
     */
    env->cfm_sof = 0;
    env->rse.rse_invalid = IA64_STACKED_GR_COUNT;
    env->cr_iva = info->iva;
    /*
     * VHPT disabled (ve=0), size field at its architectural minimum.
     * The minimum VHPT size is 32 KB, i.e. PTA.size{7:2} below 15 is a
     * reserved encoding (SDM Vol.2 rev 1.1 Table 3-6), so even a
     * dont-care reset value must encode 15.  The firmware rewrites PTA
     * to SAL_PTA_DISABLED_VALUE (the same encoding) before any OS code
     * runs.
     */
    env->cr_pta = 15ULL << 2;
    env->cr_dcr = IA64_DCR_DM | IA64_DCR_DP;
    env->ar_kr0 = info->firmware_base;
    env->ar_kr7 = 0;
    env->ar_rsc = info->rsc;
    env->ar_bsp = info->bsp;
    env->ar_bspstore = info->bsp;
    env->ar_rnat = 0;
    env->gr[IA64_GR_STACK_POINTER] = info->stack_pointer;
    env->gr[IA64_GR_GLOBAL_POINTER] = info->global_pointer;
    env->interrupt.pal_halt_wake = info->powered_off;
    env->ar_fpsr = IA64_FPSR_DEFAULT;
    set_float_rounding_mode(float_round_nearest_even, &env->fp.fp_status);
    set_flush_to_zero(false, &env->fp.fp_status);
    set_flush_inputs_to_zero(false, &env->fp.fp_status);
    set_default_nan_mode(false, &env->fp.fp_status);
}

static void ia64_cpu_reset_hold(Object *obj, ResetType type)
{
    IA64CPUClass *icc = IA64_CPU_GET_CLASS(obj);
    IA64CPU *cpu = IA64_CPU(obj);
    IA64FirmwareRegistration old_firmware = cpu->env.firmware;

    ia64_idle_reset(cpu);
    if (icc->parent_phases.hold) {
        icc->parent_phases.hold(obj, type);
    }

    if (cpu->itm_timer != NULL) {
        timer_del(cpu->itm_timer);
    }
    memset(&cpu->env, 0, sizeof(cpu->env));
    /*
     * Page sizes this model implements, cached out of the class so the MMU
     * and VHPT paths do not reach for it on every check.  Must be restored
     * after the memset above, on every reset.
     */
    cpu->env.insertable_page_mask = icc->insertable_page_mask;
    cpu->env.purgeable_page_mask = icc->purgeable_page_mask;
    cpu->env.itc_hz = icc->pal->freq_base_hz * icc->pal->itc_ratio_num /
                      icc->pal->itc_ratio_den;
    ia64_itc_scale_init(&cpu->env);
    cpu->env.impl_pa_bits = icc->impl_pa_bits;
    cpu->env.impl_va_msb = icc->impl_va_msb;
    cpu->env.impl_rid_bits = icc->impl_rid_bits;
    cpu->env.impl_key_bits = icc->impl_key_bits;
    /*
     * The LINT0/LINT1 pins start masked: the architecture leaves LRR0-1
     * undefined out of reset and firmware programs them before it relies on
     * a pin (SDM vol 2 5.8.3.9), and nothing must reach the SAPIC through a
     * pin nobody has steered yet.
     */
    cpu->env.cr[IA64_CR_LRR0] = 1ULL << 16;
    cpu->env.cr[IA64_CR_LRR1] = 1ULL << 16;
    cpu->env.alat_state.alat_full = cpu->alat_full;
    cpu->env.fp.fr[IA64_FR_ONE_INDEX] = IA64_FR_ONE;
    cpu->env.pr[IA64_PR_TRUE] = 1;
    cpu->env.psr = 0;
    cpu->env.ar_rsc = 0;
    /* CFM.sof = 96 and the rest 0, BOF at GR32 (SDM Vol 2 6.12). */
    cpu->env.cfm_sof = IA64_STACKED_GR_COUNT;
    for (int i = 0; i < IA64_RR_COUNT; i++) {
        cpu->env.rr[i] = icc->pal->rr_reset;
    }
    cpu->env.ar_fpsr = IA64_FPSR_DEFAULT;
    cpu->env.cr_iva = 0;
    cpu->env.instruction_group_start = true;
    ia64_itc_write(&cpu->env, 0);
    set_float_2nan_prop_rule(float_2nan_prop_ab, &cpu->env.fp.fp_status);
    set_float_3nan_prop_rule(float_3nan_prop_abc, &cpu->env.fp.fp_status);
    set_float_infzeronan_rule(float_infzeronan_dnan_never,
                              &cpu->env.fp.fp_status);
    /* The QNaN Indefinite has sign 1 (SDM Vol 1 Table 5-2). */
    set_float_default_nan_pattern(0b11000000, &cpu->env.fp.fp_status);
    cpu->env.cr[IA64_CR_SAPIC_LID] =
        ia64_sapic_lid(MAX(CPU(cpu)->cpu_index, 0), 0);
    cpu->env.cr[IA64_CR_SAPIC_TPR] = 0;
    cpu->env.cr[IA64_CR_ITV] = IA64_VECTOR_MASKED;
    /* PMV.m is set on reset (245320-003 §6.2.9, 251110-003 §10.3.11). */
    cpu->env.cr[IA64_CR_PMV] = IA64_VECTOR_MASKED;
    if (icc->pmu) {
        for (int i = 0; i < IA64_PMC_COUNT; i++) {
            cpu->env.pmc[i] = icc->pmu->pmc[i].reset;
        }
    }
    ia64_pmu_reset(&cpu->env);
    cpu->env.pal.pal_proc_copy_valid = false;
    cpu->env.pal.pal_proc_copy_addr = 0;
    cpu->env.pal.pal_interrupt_block_addr = IA64_LOCAL_SAPIC_PA;
    cpu->env.pal.pal_io_block_addr = icc->pal->io_block_pa;
    cpu->env.pal.proc_feature_status[0] = icc->pal->proc_features.status;
    for (int i = 0; i < IA64_PAL_IMPL_FEATURE_SETS; i++) {
        cpu->env.pal.proc_feature_status[1 + i] =
            icc->pal->impl_features[i].status;
    }
    cpu->env.pal.bus_feature_status = icc->pal->bus_features.status;
    /*
     * The no-firmware entry state stands in for a firmware that has
     * registered, on every reset; a firmware entry leaves this zero.
     */
    if (cpu->boot_info_valid) {
        cpu->env.firmware = cpu->boot_info.firmware;
        /*
         * The PAL_PROC address PAL hands over at reset (GR34 on a firmware
         * entry): its break instruction dispatches into the PAL emulation.
         */
        cpu->env.pal.pal_proc_reset_addr = cpu->boot_info.raw_pal_proc;
        cpu->env.pal.pal_reset_return_addr =
            cpu->boot_info.raw_pal_reset_return;
    }
    ia64_cpu_apply_boot_info(cpu);
    /*
     * Translations decided with an earlier firmware registration (PAL and
     * SAL break recognition) must not outlive it.  Before the first one
     * there is nothing to drop.
     */
    if (ia64_firmware_registered(&old_firmware) &&
        memcmp(&old_firmware, &cpu->env.firmware, sizeof(old_firmware))) {
        queue_tb_flush(CPU(cpu));
    }
}

static ObjectClass *ia64_cpu_class_by_name(const char *cpu_model)
{
    ObjectClass *oc = object_class_by_name(cpu_model);
    char *typename;

    if (oc != NULL && object_class_dynamic_cast(oc, TYPE_IA64_CPU) != NULL) {
        return oc;
    }

    typename = g_strdup_printf(IA64_CPU_TYPE_NAME("%s"), cpu_model);
    oc = object_class_by_name(typename);
    g_free(typename);
    return oc;
}

static void ia64_cpu_realize(DeviceState *dev, Error **errp)
{
    CPUState *cs = CPU(dev);
    IA64CPU *cpu = IA64_CPU(dev);
    IA64CPUClass *icc = IA64_CPU_GET_CLASS(dev);
    Error *local_err = NULL;

    cpu_exec_realizefn(cs, &local_err);
    if (local_err != NULL) {
        error_propagate(errp, local_err);
        return;
    }

    qemu_spin_init(&cpu->global_purges.lock);
    cpu->itm_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, ia64_itm_timer_cb, cpu);
    cpu->pmu_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, ia64_pmu_timer_cb, cpu);

    ia64_idle_realize(cpu);

    qemu_init_vcpu(cs);
    cpu_reset(cs);

    icc->parent_realize(dev, errp);
}

static const struct SysemuCPUOps ia64_sysemu_ops = {
    .has_work = ia64_cpu_has_work,
    .get_phys_page_debug = ia64_cpu_get_phys_page_debug,
};

static bool ia64_precise_smc_enabled(CPUState *cs)
{
    IA64CPU *cpu = ia64_cpu_from_cpu_state(cs);

    /* IA-32 stores, unlike IA-64 stores, participate in hardware SMC. */
    return cpu->env.psr & IA64_PSR_IS;
}

static const TCGCPUOps ia64_tcg_ops = {
    /*
     * IA-64 is weakly ordered; ia64_translate_code() sets the effective
     * per-TB order (0 for native IA-64 code, x86-TSO for the IA-32 engine).
     * This default applies before the first translated instruction of a TB.
     */
    .guest_default_memory_order = 0,
    .mttcg_supported = true,
    .precise_smc = true,
    .precise_smc_enabled = ia64_precise_smc_enabled,
    .initialize = ia64_translate_init,
    .translate_code = ia64_translate_code,
    .get_tb_cpu_state = ia64_get_tb_cpu_state,
    .synchronize_from_tb = ia64_cpu_synchronize_from_tb,
    .restore_state_to_opc = ia64_restore_state_to_opc,
    .mmu_index = ia64_cpu_mmu_index,
    .tlb_fill = ia64_cpu_tlb_fill,
    .pointer_wrap = ia64_pointer_wrap,
#ifndef CONFIG_USER_ONLY
    .do_unaligned_access = ia64_cpu_do_unaligned_access,
    .io_recompile_split = ia64_io_recompile_split,
#endif
    .cpu_exec_enter = ia64_mmu_take_global_purges,
    .cpu_exec_interrupt = ia64_cpu_exec_interrupt,
    .cpu_exec_halt = ia64_idle_exec_halt,
    .cpu_exec_reset = cpu_reset,
    .do_interrupt = ia64_cpu_do_interrupt,
    .do_interrupt_needs_bql = ia64_cpu_do_interrupt_needs_bql,
};

/*
 * Per-model PAL profiles (see IA64PalProfile in cpu.h).  Madison/Montecito
 * carry the exact values the PAL dispatcher used before profiles existed, so
 * their PAL responses stay bit-identical; only the merced profile differs.
 * All models report a 100 MHz PAL_FREQ_BASE and encode core/bus/ITC as ratios.
 */
/*
 * Memory attributes reported by PAL_MEM_ATTRIB: bit n is set for the memory
 * attribute with encoding n (SDM Vol. 2 figure 11-34, encodings in sec 4.4).
 * Both supported generations implement write-back, uncacheable, uncacheable
 * exported and write-coalescing: 251110-003 sec 12.1 states it for Itanium 2
 * ("supports WB, UC, and WC ... The UCE memory attribute is also supported"),
 * and Merced's write-coalescing buffer has a chapter of its own in
 * 245320-002 ch. 4.  This emulation implements all four identically on every
 * model, so every model reports all four.  NaTPage (encoding 7) is an
 * architected attribute, not a model option (SDM Vol. 2 Table 4-11), and
 * every model implements it.
 */
#define IA64_PAL_MEM_ATTRIB_WB_UC_UCE_WC_NATPAGE \
    ((1ULL << IA64_PTE_MA_WB) | (1ULL << IA64_PTE_MA_UC) | \
     (1ULL << IA64_PTE_MA_UCE) | (1ULL << IA64_PTE_MA_WC) | \
     (1ULL << IA64_PTE_MA_NATPAGE))

/*
 * PAL_CACHE_INFO hint vectors of a data or unified cache.  Merced
 * (245320-003 sec 5.9) and Itanium 2 (251110-003 sec 5.4.2) implement the
 * t1, nt1, nt2 and nta locality hints.  Loads encode t1, nt1 and nta (bits
 * 0, 1 and 3 of Table 11-69; nt2 is an lfetch hint), stores t1 and nta (bits
 * 0 and 3 of Table 11-68).  Instruction caches report no hints.  The
 * madison profile has the vectors that the rx2600 reports instead.
 */
#define IA64_PAL_CACHE_LOAD_HINTS_T1_NT1_NTA  0x0b
#define IA64_PAL_CACHE_STORE_HINTS_T1_NTA     0x09
#define IA64_PAL_CACHE_DATA_HINTS \
    .store_hints = IA64_PAL_CACHE_STORE_HINTS_T1_NTA, \
    .load_hints = IA64_PAL_CACHE_LOAD_HINTS_T1_NT1_NTA

/*
 * Itanium 2 (Madison) translation caches, 251110-003 sec 6.1.1 and 6.1.2:
 * a 32-entry fully associative L1 ITLB and L1 DTLB that "directly support
 * only a 4KB-page size", over a 128-entry fully associative L2 ITLB and
 * L2 DTLB, each of which may hold up to 64 translation registers and holds
 * every architected page size.  Four unique TCs across two levels.  The
 * rx2600's Madison PAL reports every page size for the L1 TCs and no
 * preferred-page-size optimization (the IA64_PAL_TC_MADISON pair).
 */
#define IA64_PAL_TC_ITANIUM2_L1 \
    { .num_entries = 32, .num_ways = 32, .num_sets = 1, \
      .page_mask = 1ULL << 12 }
#define IA64_PAL_TC_ITANIUM2_L2 \
    { .num_entries = 128, .num_ways = 128, .num_sets = 1, \
      .preferred_page_size_optimized = true, .reduced_by_trs = true, \
      .page_mask = IA64_INSERTABLE_PAGE_SIZE_MASK }
#define IA64_PAL_TC_MADISON_L1 \
    { .num_entries = 32, .num_ways = 32, .num_sets = 1, \
      .page_mask = IA64_INSERTABLE_PAGE_SIZE_MASK }
#define IA64_PAL_TC_MADISON_L2 \
    { .num_entries = 128, .num_ways = 128, .num_sets = 1, \
      .reduced_by_trs = true, .page_mask = IA64_INSERTABLE_PAGE_SIZE_MASK }

/*
 * A PAL_HALT_INFO power state: typical power in mW, entry and exit latency
 * in cycles.  The model's placeholder states are 1 W and 1 cycle.
 */
#define IA64_PAL_POWER_STATE(coherent, mw, entry, exit) \
    (IA64_PAL_HALT_IMPLEMENTED | ((coherent) ? IA64_PAL_HALT_COHERENT : 0) | \
     ((uint64_t)(mw) << 32) | ((uint64_t)(entry) << 16) | (exit))
#define IA64_PAL_HALT_INFO_PLACEHOLDER \
    { IA64_PAL_POWER_STATE(true, 1000, 1, 1), \
      IA64_PAL_POWER_STATE(false, 1000, 1, 1) }

/* PAL_REGISTER_INFO request 2: DCR, ITM, IVA, PTA and the interruption CRs. */
#define IA64_PAL_CR_IMPLEMENTED_LOW 0x0000000003fb0107ULL

static const IA64PalProfile ia64_pal_profile_madison = {
    /*
     * The input clock is the 200 MHz system bus clock (251110-003 6.10), and
     * the core runs at 13/2 of it, the rx2600's 1.3 GHz part (capture
     * 2026-10-03, CPU-6: PAL_FREQ_RATIOS 13/2, 1/1, 13/2; the 3 MB L3 below
     * is that part's); PAL_FREQ_RATIOS relates every rate to the input clock.
     */
    .freq_base_hz = 200000000ULL,
    .io_block_pa = IA64_PAL_IO_BLOCK_ITANIUM2,
    /*
     * PAL_PROC_GET_FEATURES and PAL_BUS_GET_FEATURES of the rx2600 (capture
     * 2026-10-03, CPU-15 and CPU-16): set 0, sets 16 and 17, -2 for every
     * set above; the statuses as the vendor firmware leaves them.
     */
    .impl_feature_sets = (1U << 0) | (1U << 1),
    .proc_features = { .avail = 0x1180c60000000000ULL,
                       .status = 0x0000060000000000ULL,
                       .control = 0x1180c00000000000ULL },
    .impl_features = {
        [0] = { .avail = 0xef, .status = 0xc8, .control = 0xef },
        [1] = { .avail = 0x7, .status = 0x0, .control = 0x7 },
    },
    .feature_set_beyond_invalid = true,
    .bus_features = { .avail = 0xbdf0000060000000ULL,
                      .status = 0x0000000040000000ULL,
                      .control = 0xbdb0000040000000ULL },
    .proc_ratio_num = 13, .proc_ratio_den = 2,   /* 1.3 GHz */
    .bus_ratio_num = 1,   .bus_ratio_den = 1,     /* 200 MHz */
    .itc_ratio_num = 13,  .itc_ratio_den = 2,     /* ITC at the core clock */
    .has_post_merced_pal = true,
    /*
     * The rx2600's Madison (capture 2026-10-03, CPU-4): vendor 0xFF, PAL_A
     * 5.37 and PAL_B 5.65, as in the FIT, and a minimum of 5.00 for both.
     * Its PAL has no PAL_BRAND_INFO, and PAL_PREFETCH_VISIBILITY answers that
     * remote processors need no call.
     */
    .pal_vendor = 0xff,
    .pal_a_model = 5, .pal_a_revision = 0x37,
    .pal_b_model = 5, .pal_b_revision = 0x65,
    .pal_min_a_model = 5, .pal_min_a_revision = 0x00,
    .pal_min_b_model = 5, .pal_min_b_revision = 0x00,
    .prefetch_vis_not_needed = true,
    .memory_attributes = IA64_PAL_MEM_ATTRIB_WB_UC_UCE_WC_NATPAGE,
    .cache_levels = 3,
    .unique_caches = 4,
    /*
     * PAL_CACHE_INFO and PAL_CACHE_PROT_INFO of the rx2600 (capture
     * 2026-10-03, CPU-9 and CPU-10): a 128-byte fc stride and an alias
     * boundary of 4 KB on every level; L1D parity, L2 and L3 data ECC.
     */
    .cache = {
        [0] = {
            [0] = { .size = 16 * KiB, .associativity = 4, .line_shift = 6,
                    .stride_shift = 7, .attribute = 3, .store_latency = 0xff,
                    .load_latency = 1, .tag_lsb = 12, .alias_boundary = 12,
                    .load_hints = 0x01,
                    .protection = { 0x08000000, 0x40000000 } },
            [1] = { .size = 16 * KiB, .associativity = 4, .line_shift = 6,
                    .stride_shift = 7, .store_latency = 3,
                    .load_latency = 1, .tag_lsb = 12, .alias_boundary = 12,
                    .load_hints = 0x01,
                    .protection = { 0x04800040, 0x441c4c26 } },
        },
        /* Unified L2: reported on the data/unified type only. */
        [1] = {
            [1] = { .size = 256 * KiB, .associativity = 8, .line_shift = 7,
                    .stride_shift = 7, .attribute = 1, .store_latency = 7,
                    .load_latency = 5, .tag_lsb = 15, .alias_boundary = 12,
                    .unified = true, .store_hints = 0x02, .load_hints = 0x08,
                    .protection = { 0x0c700020, 0x481c4f23 } },
        },
        [2] = {
            [1] = { .size = 3 * MiB, .associativity = 12, .line_shift = 7,
                    .stride_shift = 7, .attribute = 1, .store_latency = 7,
                    .load_latency = 14, .tag_lsb = 18, .alias_boundary = 12,
                    .unified = true, .store_hints = 0x02, .load_hints = 0x02,
                    .protection = { 0x0c500080, 0x4c7c5220 } },
        },
    },
    /*
     * PAL_VM_SUMMARY, PAL_VM_INFO and PAL_VM_TR_READ of the rx2600 (capture
     * 2026-10-03, CPU-7, CPU-8 and CPU-24): hash_tag_id 2; the L1 TCs
     * report every page size and the L2 TCs no preferred-page-size
     * optimization; TR reads mark no ITR field and the DTR access rights
     * not valid.
     */
    .tc_levels = 2,
    .unique_tcs = 4,
    .tc = {
        [0] = { IA64_PAL_TC_MADISON_L1, IA64_PAL_TC_MADISON_L1 },
        [1] = { IA64_PAL_TC_MADISON_L2, IA64_PAL_TC_MADISON_L2 },
    },
    .hash_tag_id = 2,
    .tr_read_fixed_valid = true,
    .tr_read_valid = { 0x0, 0xe },
    /*
     * PAL_PERF_MON_INFO and PAL_REGISTER_INFO of the rx2600 (capture
     * 2026-10-03, CPU-12 and CPU-14): 47-bit counters (251110-003 Table
     * 10-7) and PMC0-15; CR9 is implemented.
     */
    .perf_counter_width = 47,
    .perf_pmc_mask = 0xffff,
    .perf_retired_mask = 0xf0,
    .cr_implemented_low = 0x0000000003fb0307ULL,
    /*
     * PAL_HALT_INFO of the rx2600 (capture 2026-10-03, CPU-19): states 0
     * (PAL_HALT_LIGHT) and 2, both coherent at 35 W; no state 1.
     */
    .halt_info = {
        [0] = IA64_PAL_POWER_STATE(true, 35000, 9000, 8700),
        [2] = IA64_PAL_POWER_STATE(true, 35000, 14000, 8700),
    },
    /*
     * RID 0 with 4 KB pages: rr1-7 at the rx2600's EFI shell, where the
     * vendor firmware has written only rr0 (capture 2026-10-03, CPU-25).
     */
    .rr_reset = 0x30,
    /* PAL_MEM_FOR_TEST of the rx2600 (capture 2026-10-03, CPU-20). */
    .test_bytes_needed = 6 * MiB,
    .test_alignment = 8 * MiB,
    .test_info_phase = true,
    /* The HP Madison PAL_B 5.65 (capture 2026-10-04, CPU-20). */
    .copy_bytes = 0x3e000,
    .copy_ia32_bytes = 0x4c000,
    /*
     * The rx2600's answers 0xFFF61020 under the vendor SAL, which has
     * registered a min-state area (capture 2026-10-03, CPU-21).
     */
    .mc_error_info_corrected_psp = true,
};

static const IA64PalProfile ia64_pal_profile_montecito = {
    .freq_base_hz = 100000000ULL,
    .io_block_pa = IA64_PAL_IO_BLOCK_ITANIUM2,
    .impl_feature_sets = 1U << 2,                  /* set 18 */
    /* Feature set 18, bit 18: Hyper-Threading is implemented. */
    .impl_features = {
        [2] = { .avail = 1ULL << 18, .status = 1ULL << 18 },
    },
    .proc_ratio_num = 16, .proc_ratio_den = 1,    /* 1.6 GHz */
    .bus_ratio_num = 16,  .bus_ratio_den = 3,      /* 533.33 MHz */
    .itc_ratio_num = 16,  .itc_ratio_den = 1,      /* ITC at the core clock */
    .has_post_merced_pal = true,
    .pal_vendor = 1,
    .pal_a_model = 2, .pal_a_revision = 0x23,
    .pal_b_model = 2, .pal_b_revision = 0x23,
    .has_brand_info = true,
    .memory_attributes = IA64_PAL_MEM_ATTRIB_WB_UC_UCE_WC_NATPAGE,
    .cache_levels = 3,
    .unique_caches = 5,
    .cache = {
        [0] = {
            [0] = { .size = 16 * KiB, .associativity = 4, .line_shift = 6,
                    .stride_shift = 6, .store_latency = 0xff,
                    .load_latency = 1, .tag_lsb = 12 },
            [1] = { .size = 16 * KiB, .associativity = 4, .line_shift = 6,
                    .stride_shift = 6, .store_latency = 1,
                    .load_latency = 1, .tag_lsb = 12 },
        },
        /* Montecito splits L2 into separate instruction and data caches. */
        [1] = {
            [0] = { .size = 1 * MiB, .associativity = 8, .line_shift = 7,
                    .stride_shift = 7, .store_latency = 0xff,
                    .load_latency = 7, .tag_lsb = 17 },
            [1] = { .size = 256 * KiB, .associativity = 8, .line_shift = 7,
                    .stride_shift = 7, .attribute = 1, .store_latency = 1,
                    .load_latency = 5, .tag_lsb = 15 },
        },
        [2] = {
            [1] = { .size = 12 * MiB, .associativity = 12,
                    .line_shift = 7, .stride_shift = 7, .attribute = 1,
                    .store_latency = 1, .load_latency = 14, .tag_lsb = 20,
                    .unified = true },
        },
    },
    .tc_levels = 2,
    .unique_tcs = 4,
    .tc = {
        [0] = { IA64_PAL_TC_ITANIUM2_L1, IA64_PAL_TC_ITANIUM2_L1 },
        [1] = { IA64_PAL_TC_ITANIUM2_L2, IA64_PAL_TC_ITANIUM2_L2 },
    },
    .hash_tag_id = 8,
    .perf_counter_width = 48,
    .perf_pmc_mask = 0x3fff,
    .perf_retired_mask = 0xf0,
    .cr_implemented_low = IA64_PAL_CR_IMPLEMENTED_LOW,
    .halt_info = IA64_PAL_HALT_INFO_PLACEHOLDER,
    .test_alignment = 1,
    .test_info_phase = true,
    /* No Montecito PAL_B was at hand: the Madison one's. */
    .copy_bytes = 0x3e000,
    .copy_ia32_bytes = 0x4c000,
};

/*
 * Original Itanium (Merced), 800 MHz / 133 MHz bus / 2 MB L3 SKU, the i2000
 * part (249634-002 datasheet; HP i2000 Owner's Guide §11.1.3; CPUID table
 * 249720-009).  brl is not implemented
 * (cpuid_features = 0) and the post-Merced PAL procedures are absent
 * (245318-001/-002 §11.8).
 *
 * Cache geometry, 245473-002 sec 4.1-4.4 and 248701-002 sec 2.5.4:
 *   L1I  16 KB, 4-way, 32 B lines
 *   L1D  16 KB, 4-way, 32 B lines, write-through, no write-allocate,
 *        2-cycle integer load latency
 *   L2   96 KB, 6-way, 64 B lines, write-back, write-allocate,
 *        6-cycle integer load latency
 *   L3   2 MB,  4-way, 64 B lines, 21-cycle integer load latency
 * tag_lsb is the first tag bit above the index and offset: 128 sets of 32 B
 * for the 16 KB caches (12), 256 sets of 64 B for L2 (14), 8192 sets of 64 B
 * for L3 (19).
 *
 * Translation caches, 248701-002 sec 2.5.6: a single-level 64-entry fully
 * associative ITLB holding the instruction TRs, and a two-level data TLB --
 * a 32-entry DTLB1 that is not architecturally visible over a 96-entry DTLB2
 * holding the data TRs.  Both data levels hold every architected page size
 * (245473-002 sec 4.7).  That is three unique TCs across two levels, and
 * there is no second instruction level.
 */
static const IA64PalProfile ia64_pal_profile_merced = {
    /*
     * The input clock is the 133 MHz system bus clock (249634-002 2.4.2), and
     * the core runs at 12/2 of it, the bus-to-core setting 2/12 of 248701-002
     * Table 5-4.  The ITC counts processor clocks (245473-002).
     */
    .freq_base_hz = 133333333ULL,
    .io_block_pa = IA64_PAL_IO_BLOCK_MERCED,
    .proc_ratio_num = 12, .proc_ratio_den = 2,     /* 800 MHz */
    .bus_ratio_num = 1,   .bus_ratio_den = 1,       /* 133.33 MHz */
    .itc_ratio_num = 12,  .itc_ratio_den = 2,       /* ITC at the core clock */
    .has_post_merced_pal = false,
    /*
     * PAL 8.8.30, the C2 stepping's firmware version (249720-009 revision
     * history and the errata stepping/PAL-version matrix, which lists 6.6.21,
     * 6.6.23, 6.6.24, 6.6.25, 6.6.26, 7.7.27, 7.7.28 and 8.8.30).  The split
     * into PAL_A and PAL_B version fields is vendor-defined (SDM Vol. 2
     * figure 11-37), but the third component is pinned by a guest: XP's EFI
     * loader reads the byte at PAL_A_version{7:0} and refuses to boot below
     * 0x23 (WXPSP1 NT/base/boot/efi/ia64/miscc.c:38-50 for the field layout,
     * :356 and :407 for the minimum).  0x23 is itself one of the published
     * versions, so that byte is the monotonic third component read as hex,
     * and the leading pair tracks the stepping (C0 6.6, C1 7.7, C2 8.8).
     */
    .pal_vendor = 1,
    .pal_a_model = 8, .pal_a_revision = 0x30,
    .pal_b_model = 8, .pal_b_revision = 0x30,
    .memory_attributes = IA64_PAL_MEM_ATTRIB_WB_UC_UCE_WC_NATPAGE,
    .cache_levels = 3,
    .unique_caches = 4,
    .cache = {
        [0] = {
            [0] = { .size = 16 * KiB, .associativity = 4, .line_shift = 5,
                    .stride_shift = 5, .store_latency = 0xff,
                    .load_latency = 1, .tag_lsb = 12 },
            [1] = { .size = 16 * KiB, .associativity = 4, .line_shift = 5,
                    .stride_shift = 5, .store_latency = 1,
                    .load_latency = 2, .tag_lsb = 12,
                    IA64_PAL_CACHE_DATA_HINTS },
        },
        [1] = {
            [1] = { .size = 96 * KiB, .associativity = 6, .line_shift = 6,
                    .stride_shift = 6, .attribute = 1, .store_latency = 1,
                    .load_latency = 6, .tag_lsb = 14, .unified = true,
                    IA64_PAL_CACHE_DATA_HINTS },
        },
        [2] = {
            [1] = { .size = 2 * MiB, .associativity = 4, .line_shift = 6,
                    .stride_shift = 6, .attribute = 1, .store_latency = 1,
                    .load_latency = 21, .tag_lsb = 19, .unified = true,
                    IA64_PAL_CACHE_DATA_HINTS },
        },
    },
    .tc_levels = 2,
    .unique_tcs = 3,
    .tc = {
        [0] = {
            /* ITLB: single level, holds the instruction TRs. */
            [0] = { .num_entries = 64, .num_ways = 64, .num_sets = 1,
                    .reduced_by_trs = true,
                    .page_mask = IA64_MERCED_INSERTABLE_PAGE_SIZE_MASK },
            /* DTLB1: a cache of DTLB2, holds no TRs. */
            [1] = { .num_entries = 32, .num_ways = 32, .num_sets = 1,
                    .page_mask = IA64_MERCED_INSERTABLE_PAGE_SIZE_MASK },
        },
        [1] = {
            /* No second instruction TC level. */
            [1] = { .num_entries = 96, .num_ways = 96, .num_sets = 1,
                    .preferred_page_size_optimized = true,
                    .reduced_by_trs = true,
                    .page_mask = IA64_MERCED_INSERTABLE_PAGE_SIZE_MASK },
        },
    },
    .hash_tag_id = 8,
    /* 245320-003 Table 6-24 */
    .perf_counter_width = 32,
    .perf_pmc_mask = 0x3fff,
    /*
     * The table's retired mask of 10h (PMC4 only) is PAL erratum 29 of
     * 249720-009; PAL 8.8.30, the version this profile reports, has it fixed
     * and gives PMC4 and PMC5.
     */
    .perf_retired_mask = 0x30,
    .cr_implemented_low = IA64_PAL_CR_IMPLEMENTED_LOW,
    .halt_info = IA64_PAL_HALT_INFO_PLACEHOLDER,
    .test_alignment = 1,
    /* The PAL_B of the i2000's bios130.BIN. */
    .copy_bytes = 0x3a800,
    .copy_ia32_bytes = 0x44000,
};

static const Property ia64_cpu_properties[] = {
    DEFINE_PROP_UINT32("geographic-id", IA64CPU, geographic_id, UINT32_MAX),
    DEFINE_PROP_BOOL("idle-sleep", IA64CPU, idle_sleep, true),
};

/*
 * The IA-32 engine of the rx2600's Madison (1.3 GHz, 3 MB, B1), under Linux
 * and Windows alike (rx2600 capture 2026-10-03, CPU-3): CPUID(1) EAX
 * 0x00100F15 with PAE in the feature word, and these leaf-2 descriptors.
 */
#define IA64_MADISON_IA32_CPUID_VERSION 0x00100f15
#define IA64_MADISON_IA32_CPUID_LEAF2 { 0x77aca801, 0, 0x0000a4a0, 0x008d7e67 }

static void ia64_cpu_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    CPUClass *cc = CPU_CLASS(oc);
    IA64CPUClass *icc = IA64_CPU_CLASS(oc);
    ResettableClass *rc = RESETTABLE_CLASS(oc);

    device_class_set_parent_realize(dc, ia64_cpu_realize,
                                    &icc->parent_realize);
    resettable_class_set_parent_phases(rc, NULL, ia64_cpu_reset_hold, NULL,
                                       &icc->parent_phases);

    dc->vmsd = &vmstate_ia64_cpu;
    device_class_set_props(dc, ia64_cpu_properties);
    cc->class_by_name = ia64_cpu_class_by_name;
    cc->dump_state = ia64_cpu_dump_state;
    cc->set_pc = ia64_cpu_set_pc;
    cc->get_pc = ia64_cpu_get_pc;
    cc->sysemu_ops = &ia64_sysemu_ops;
    cc->gdb_read_register = ia64_cpu_gdb_read_register;
    cc->gdb_write_register = ia64_cpu_gdb_write_register;
    cc->gdb_num_core_regs = IA64_GDB_NUM_CORE_REGS;
    cc->tcg_ops = &ia64_tcg_ops;

    /*
     * Keep direct instantiation of the base type aligned with the legacy model.
     */
    icc->cpuid_version = 0x000000001f010504ULL;
    icc->cpuid_features = IA64_CPUID4_LB;
    icc->ia32_cpuid_version = IA64_MADISON_IA32_CPUID_VERSION;
    memcpy(icc->ia32_cpuid_leaf2,
           (const uint32_t[4])IA64_MADISON_IA32_CPUID_LEAF2,
           sizeof(icc->ia32_cpuid_leaf2));
    icc->ia32_cpuid_pae = true;
    icc->ia32_cpuid_high_leaf_repeats = true;
    icc->itr_count = 64;
    icc->dtr_count = 64;
    icc->insertable_page_mask = IA64_INSERTABLE_PAGE_SIZE_MASK;
    icc->purgeable_page_mask = IA64_PURGEABLE_PAGE_SIZE_MASK;
    icc->impl_pa_bits = IA64_IMPL_PA_BITS;
    icc->impl_va_msb = IA64_IMPL_VA_MSB;
    icc->impl_rid_bits = IA64_IMPL_RID_BITS;
    icc->impl_key_bits = IA64_IMPL_KEY_BITS;
    icc->has_native_ia32 = true;
    icc->has_virtualization = false;
    icc->is_montecito = false;
    icc->unaligned_windows = true;
    icc->unaligned_uc_exempt = false;
    icc->dbr_cross16 = false;
    icc->pal = &ia64_pal_profile_madison;
}

typedef struct IA64CPUModelDef {
    uint64_t cpuid_version;
    uint64_t cpuid_features;
    uint32_t ia32_cpuid_version;
    uint32_t ia32_cpuid_leaf2[4];
    bool ia32_cpuid_pae;
    bool ia32_cpuid_high_leaf_repeats;
    uint8_t itr_count;
    uint8_t dtr_count;
    uint64_t insertable_page_mask;
    uint64_t purgeable_page_mask;
    uint8_t impl_pa_bits;
    uint8_t impl_va_msb;
    uint8_t impl_rid_bits;
    uint8_t impl_key_bits;
    bool has_native_ia32;
    bool has_virtualization;
    bool is_montecito;
    bool unaligned_windows;
    uint8_t unaligned_int_block;
    bool unaligned_uc_exempt;
    bool dbr_cross16;
    const IA64PalProfile *pal;
    const IA64PmuLayout *pmu;
} IA64CPUModelDef;

static void ia64_cpu_model_class_init(ObjectClass *oc, const void *data)
{
    IA64CPUClass *icc = IA64_CPU_CLASS(oc);
    const IA64CPUModelDef *model = data;

    icc->cpuid_version = model->cpuid_version;
    icc->cpuid_features = model->cpuid_features;
    icc->ia32_cpuid_version = model->ia32_cpuid_version;
    memcpy(icc->ia32_cpuid_leaf2, model->ia32_cpuid_leaf2,
           sizeof(icc->ia32_cpuid_leaf2));
    icc->ia32_cpuid_pae = model->ia32_cpuid_pae;
    icc->ia32_cpuid_high_leaf_repeats = model->ia32_cpuid_high_leaf_repeats;
    icc->itr_count = model->itr_count;
    icc->dtr_count = model->dtr_count;
    icc->insertable_page_mask = model->insertable_page_mask;
    icc->purgeable_page_mask = model->purgeable_page_mask;
    icc->impl_pa_bits = model->impl_pa_bits;
    icc->impl_va_msb = model->impl_va_msb;
    icc->impl_rid_bits = model->impl_rid_bits;
    icc->impl_key_bits = model->impl_key_bits;
    icc->has_native_ia32 = model->has_native_ia32;
    icc->has_virtualization = model->has_virtualization;
    icc->is_montecito = model->is_montecito;
    icc->unaligned_windows = model->unaligned_windows;
    icc->unaligned_int_block = model->unaligned_int_block;
    icc->unaligned_uc_exempt = model->unaligned_uc_exempt;
    icc->dbr_cross16 = model->dbr_cross16;
    icc->pal = model->pal;
    icc->pmu = model->pmu;
}

/* 245320-003 §6.2: bits 60:51 of an EAR or BTB address read as bit 50. */
#define IA64_MERCED_PMU_ADDR_SEXT \
    .sext_mask = 0x1ff8000000000000ULL, .sext_bit = 50

/*
 * 245320-003 §6.2 and Table 6-24: PMC0-13 and PMD0-17 are populated and the
 * counters are 32 bits wide.
 */
/*
 * Reset values, 245320-003 §6.2.9: PAL sets PMC[8,9].mifb = 1111 with
 * mask{29:3} all ones, PMC[11].pt and PMC[13].ta; the rest is undefined.
 */
static const IA64PmuLayout ia64_pmu_layout_merced = {
    .pmc = {
        [0] = { .mask = 0xf1 },                         /* Table 6-7 */
        [4 ... 5] = { .mask = 0x037f7f7f },             /* Figure 6-13 */
        [6 ... 7] = { .mask = 0x033f7f7f },             /* Figure 6-14 */
        [8 ... 9] = { .mask = 0xfffffffe3ffffff8ULL,    /* Figure 6-17 */
                      .reset = 0xf00000003ffffff8ULL },
        [10] = { .mask = 0x030f00cf },                  /* Figure 6-18 */
        [11] = { .mask = 0x130f00cf,                    /* Figure 6-20 */
                 .reset = 0x10000000 },
        [12] = { .mask = 0xffcf },                      /* Figure 6-22 */
        [13] = { .mask = 0x1, .reset = 0x1 },           /* Figure 6-16 */
    },
    .pmd = {
        /* Figure 6-19 */
        [0] = { .mask = 0xe007ffffffffffe3ULL, IA64_MERCED_PMU_ADDR_SEXT },
        [1] = { .mask = 0xfff },
        /* Figure 6-21 */
        [2] = { .mask = 0xe007ffffffffffffULL, IA64_MERCED_PMU_ADDR_SEXT },
        [3] = { .mask = 0xc000000000000fffULL },
        /* Figure 6-12 */
        [4 ... 7] = { .mask = 0xffffffff,
                      .sext_mask = 0xffffffff00000000ULL, .sext_bit = 31 },
        /* Figure 6-23: software may write any value to bits 60:51. */
        [8 ... 15] = { .mask = UINT64_MAX },
        [16] = { .mask = 0xf },                         /* Figure 6-24 */
        [17] = { .mask = 0xe007fffffffffffdULL, IA64_MERCED_PMU_ADDR_SEXT },
    },
    /* Figures 6-12 and 6-13: 32-bit counters, es in bits 14:8. */
    .count_bits = 32,
    .es_mask = 0x7f,
};

/*
 * 251110-003 §10.3: PMC0-15 and PMD0-17 (Table 10-4).  Only the overflow
 * status registers (Table 10-8) and the 47-bit counters with their overflow
 * bit (Table 10-7) have their fields modelled.  PAL_PERF_MON_INFO in Table
 * 10-28 lists PMC0-13 only, but sections 10.3.4 and 10.3.5 define PMC14 and
 * PMC15, so they stay.
 */
static const IA64PmuLayout ia64_pmu_layout_madison = {
    /*
     * Reset values, 251110-003 §10.3.11 and PMC4.enable (§10.3.1: set at
     * reset); the rest is undefined.  PAL writes all ones to PMC8 and PMC9,
     * which on the rx2600 read back without bits 31:30, and PMC9 without
     * ig_ad and inv either; its PMC14 reads 0xdb6 in all four 16-bit lanes
     * (capture 2026-10-03, CPU-26).
     */
    .pmc = {
        [0] = { .mask = 0xf1 },
        [4] = { .mask = UINT64_MAX, .reset = 1ULL << 23 },
        [5 ... 7] = { .mask = UINT64_MAX },
        [8] = { .mask = 0xffffffff3fffffffULL,
                .reset = 0xffffffff3fffffffULL },
        [9] = { .mask = 0xffffffff3ffffffcULL,
                .reset = 0xffffffff3ffffffcULL },
        [10 ... 12] = { .mask = UINT64_MAX },
        [13] = { .mask = UINT64_MAX, .reset = 0x2078fefefefeULL },
        [14] = { .mask = UINT64_MAX, .reset = 0x0db60db60db60db6ULL },
        [15] = { .mask = UINT64_MAX, .reset = 0xfffffff0 },
    },
    .pmd = {
        [0 ... 3] = { .mask = UINT64_MAX },
        [4 ... 7] = { .mask = 0x0000ffffffffffffULL,
                      .sext_mask = 0xffff000000000000ULL, .sext_bit = 47 },
        [8 ... 17] = { .mask = UINT64_MAX },
    },
    /*
     * Table 10-7: the count is bits 46:0 and bit 47 records the carry;
     * Figure 10-11: es in bits 15:8, PMC4.enable in bit 23.
     */
    .count_bits = 47,
    .overflow_bit = true,
    .es_mask = 0xff,
    .pmc4_enable = 1ULL << 23,
};

/*
 * Translation-register file size is implementation-specific; the SDM only
 * guarantees eight of each bank.  Model both supported CPU generations
 * with 64 ITRs and 64 DTRs.
 */
static const IA64CPUModelDef ia64_cpu_model_madison = {
    /* Family 0x1f, model 1, revision 5, CPUID[4] is the last register. */
    .cpuid_version = 0x000000001f010504ULL,
    /*
     * brl only.  No 16-byte atomics and no virtualization (both post-date
     * Madison), and no spontaneous deferral either: no Itanium 2 implements
     * it (era /proc/cpuinfo dumps show only "branchlong"), and this model's
     * own ld.s deferral is DCR-gated -- the behaviour of an sd=0 processor.
     */
    .cpuid_features = IA64_CPUID4_LB,
    .ia32_cpuid_version = IA64_MADISON_IA32_CPUID_VERSION,
    .ia32_cpuid_leaf2 = IA64_MADISON_IA32_CPUID_LEAF2,
    .ia32_cpuid_pae = true,
    .ia32_cpuid_high_leaf_repeats = true,
    .itr_count = 64,
    .dtr_count = 64,
    .insertable_page_mask = IA64_INSERTABLE_PAGE_SIZE_MASK,
    .purgeable_page_mask = IA64_PURGEABLE_PAGE_SIZE_MASK,
    .impl_pa_bits = IA64_IMPL_PA_BITS,
    .impl_va_msb = IA64_IMPL_VA_MSB,
    .impl_rid_bits = IA64_IMPL_RID_BITS,
    .impl_key_bits = IA64_IMPL_KEY_BITS,
    .has_native_ia32 = true,
    .has_virtualization = false,
    .unaligned_windows = true,
    .dbr_cross16 = true,
    .pal = &ia64_pal_profile_madison,
    .pmu = &ia64_pmu_layout_madison,
};

static const IA64CPUModelDef ia64_cpu_model_montecito = {
    /* Family 0x20, model 0, C2 revision 7, CPUID[4] is the last register. */
    .cpuid_version = 0x0000000020000704ULL,
    /* brl and 16-byte atomics; spontaneous deferral stays unimplemented. */
    .cpuid_features = IA64_CPUID4_LB | IA64_CPUID4_AO,
    .ia32_cpuid_version = 0x00000673,
    .ia32_cpuid_leaf2 = IA64_MADISON_IA32_CPUID_LEAF2,
    .itr_count = 64,
    .dtr_count = 64,
    .insertable_page_mask = IA64_INSERTABLE_PAGE_SIZE_MASK,
    .purgeable_page_mask = IA64_PURGEABLE_PAGE_SIZE_MASK,
    .impl_pa_bits = IA64_IMPL_PA_BITS,
    .impl_va_msb = IA64_IMPL_VA_MSB,
    .impl_rid_bits = IA64_IMPL_RID_BITS,
    .impl_key_bits = IA64_IMPL_KEY_BITS,
    /*
     * Montecito implements the virtualization extensions, but this model
     * does not virtualize.  vmsw is decoded and reported as a Virtualization
     * fault so a guest sees the architected interruption instead of a
     * silently succeeding privilege-mode switch.
     */
    .has_virtualization = true,
    .is_montecito = true,
    .pal = &ia64_pal_profile_montecito,
};

/*
 * Original Itanium ("Merced"), 800 MHz / 2 MB L3, C2 stepping.  Family 0x07,
 * model 0, revision 8, CPUID[4] is the last register (249720-009 spec update).
 * cpuid_features = 0: brl is not implemented (CPUID[4].lb = 0, 245319-002 brl
 * page), which is what Windows' KF_BRL check expects on Merced.  Asymmetric TR
 * file: 8 ITR / 48 DTR (248701-002 §2.5.6).  No 16-byte atomics, no
 * virtualization.
 */
static const IA64CPUModelDef ia64_cpu_model_merced = {
    .cpuid_version = 0x0000000007000804ULL,
    .cpuid_features = 0,
    /*
     * x86 family 7 is the AP-485 assignment for the original Itanium's
     * IA-32 engine.  Model/stepping mirror the chosen native C2 identity
     * (model 0, revision 8); no public document pins them, so replace
     * with a hardware dump value if one ever surfaces.
     */
    .ia32_cpuid_version = 0x00000708,
    /*
     * 245320-003 §8.4 Table 8-2; <L2> in EBX is 0x88, the 2 MB cache of
     * this model's PAL_CACHE_INFO.
     */
    .ia32_cpuid_leaf2 = { 0x00151001, 0x0000881a, 0x009b9690, 0x80000000 },
    .itr_count = 8,
    .dtr_count = 48,
    .insertable_page_mask = IA64_MERCED_INSERTABLE_PAGE_SIZE_MASK,
    .purgeable_page_mask = IA64_MERCED_PURGEABLE_PAGE_SIZE_MASK,
    /* 245320-002 sec 3.2: 44 physical and 54 (51 + 3) virtual bits. */
    .impl_pa_bits = IA64_MERCED_IMPL_PA_BITS,
    .impl_va_msb = IA64_MERCED_IMPL_VA_MSB,
    .impl_rid_bits = IA64_MERCED_IMPL_RID_BITS,
    .impl_key_bits = IA64_MERCED_IMPL_KEY_BITS,
    .has_native_ia32 = true,
    .has_virtualization = false,
    .is_montecito = false,
    .unaligned_int_block = 16,
    .unaligned_uc_exempt = true,
    .pal = &ia64_pal_profile_merced,
    .pmu = &ia64_pmu_layout_merced,
};

static const TypeInfo ia64_cpu_type_info[] = {
    {
        .name = TYPE_IA64_CPU,
        .parent = TYPE_CPU,
        .instance_size = sizeof(IA64CPU),
        .instance_align = __alignof__(IA64CPU),
        .class_size = sizeof(IA64CPUClass),
        .class_init = ia64_cpu_class_init,
    },
    {
        .name = IA64_CPU_TYPE_NAME("madison"),
        .parent = TYPE_IA64_CPU,
        .class_init = ia64_cpu_model_class_init,
        .class_data = &ia64_cpu_model_madison,
    },
    {
        .name = IA64_CPU_TYPE_NAME("montecito"),
        .parent = TYPE_IA64_CPU,
        .class_init = ia64_cpu_model_class_init,
        .class_data = &ia64_cpu_model_montecito,
    },
    {
        .name = IA64_CPU_TYPE_NAME("merced"),
        .parent = TYPE_IA64_CPU,
        .class_init = ia64_cpu_model_class_init,
        .class_data = &ia64_cpu_model_merced,
    },
    {
        /* "itanium" is an alias for the original Itanium (Merced). */
        .name = IA64_CPU_TYPE_NAME("itanium"),
        .parent = TYPE_IA64_CPU,
        .class_init = ia64_cpu_model_class_init,
        .class_data = &ia64_cpu_model_merced,
    },
};

DEFINE_TYPES(ia64_cpu_type_info)
