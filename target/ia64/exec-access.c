/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * TCG softmmu implementation of the IA-64 execution access boundary.
 */

#include "qemu/osdep.h"
#include "qemu/atomic.h"
#include "qemu/atomic128.h"
#include "qemu/log.h"
#include "qemu/rcu.h"
#include "cpu.h"
#include "exec-access.h"
#include "accel/tcg/cpu-ldst.h"
#include "accel/tcg/probe.h"
#include "accel/tcg/cpu-loop.h"
#include "exec/cpu-common.h"
#include "exec/page-protection.h"
#include "exec/target_page.h"
#include "exec/tlb-flags.h"
#include "exec/translation-block.h"
#include "system/address-spaces.h"
#include "system/memory.h"

bool ia64_exec_is_parallel(CPUIA64State *env)
{
    CPUState *cs = env_cpu(env);

    /*
     * The per-CPU cflags keep CF_PARALLEL during the exclusive retry that
     * follows cpu_loop_exit_atomic(); a helper that re-entered the parallel
     * path there would exit-atomic again and never make progress.
     */
    return tcg_cflags_has(cs, CF_PARALLEL) && !cpu_in_exclusive_context(cs);
}

int ia64_exec_mmu_index(CPUIA64State *env, bool ifetch)
{
    return cpu_mmu_index(env_cpu(env), ifetch);
}

void ia64_exec_exit(CPUIA64State *env)
{
    cpu_loop_exit(env_cpu(env));
}

void ia64_exec_exit_atomic(CPUIA64State *env, uintptr_t ra)
{
    cpu_loop_exit_atomic(env_cpu(env), ra);
}

void ia64_exec_restore_state(CPUIA64State *env, uintptr_t ra)
{
    cpu_restore_state(env_cpu(env), ra);
}

uint64_t ia64_exec_load_data(CPUIA64State *env, uint64_t addr,
                             unsigned size, bool big_endian, uintptr_t ra)
{
    switch (size) {
    case 1:
        return cpu_ldub_data_ra(env, addr, ra);
    case 2:
        return big_endian ? cpu_lduw_be_data_ra(env, addr, ra) :
                            cpu_lduw_le_data_ra(env, addr, ra);
    case 4:
        return big_endian ? cpu_ldl_be_data_ra(env, addr, ra) :
                            cpu_ldl_le_data_ra(env, addr, ra);
    case 8:
        return big_endian ? cpu_ldq_be_data_ra(env, addr, ra) :
                            cpu_ldq_le_data_ra(env, addr, ra);
    default:
        g_assert_not_reached();
    }
}

void ia64_exec_store_data(CPUIA64State *env, uint64_t addr, uint64_t value,
                          unsigned size, bool big_endian, uintptr_t ra)
{
    switch (size) {
    case 1:
        cpu_stb_data_ra(env, addr, value, ra);
        return;
    case 2:
        if (big_endian) {
            cpu_stw_be_data_ra(env, addr, value, ra);
        } else {
            cpu_stw_le_data_ra(env, addr, value, ra);
        }
        return;
    case 4:
        if (big_endian) {
            cpu_stl_be_data_ra(env, addr, value, ra);
        } else {
            cpu_stl_le_data_ra(env, addr, value, ra);
        }
        return;
    case 8:
        if (big_endian) {
            cpu_stq_be_data_ra(env, addr, value, ra);
        } else {
            cpu_stq_le_data_ra(env, addr, value, ra);
        }
        return;
    default:
        g_assert_not_reached();
    }
}

uint64_t ia64_exec_load_mmuidx(CPUIA64State *env, uint64_t addr,
                               unsigned size, bool big_endian, int mmu_idx,
                               uintptr_t ra)
{
    switch (size) {
    case 1:
        return cpu_ldub_mmuidx_ra(env, addr, mmu_idx, ra);
    case 8:
        return big_endian ? cpu_ldq_be_mmuidx_ra(env, addr, mmu_idx, ra) :
                            cpu_ldq_le_mmuidx_ra(env, addr, mmu_idx, ra);
    default:
        g_assert_not_reached();
    }
}

void ia64_exec_store_mmuidx(CPUIA64State *env, uint64_t addr, uint64_t value,
                            unsigned size, bool big_endian, int mmu_idx,
                            uintptr_t ra)
{
    switch (size) {
    case 1:
        cpu_stb_mmuidx_ra(env, addr, value, mmu_idx, ra);
        return;
    case 8:
        if (big_endian) {
            cpu_stq_be_mmuidx_ra(env, addr, value, mmu_idx, ra);
        } else {
            cpu_stq_le_mmuidx_ra(env, addr, value, mmu_idx, ra);
        }
        return;
    default:
        g_assert_not_reached();
    }
}

/*
 * Store a completed RSE NaT collection without exposing the preserved
 * portion as an architectural load.
 *
 * When undefined positions need preservation, a store probe performs the
 * guest's write translation and permission checks.  For writable RAM,
 * inspect the resolved host backing directly so that read permission, read
 * watchpoints and plugin load callbacks are not involved.  The normal store
 * below remains the only architected memory access and therefore retains
 * write watchpoint, dirty-page and plugin semantics.  A fully defined
 * collection takes the ordinary single-store path without probing.
 */
uint64_t ia64_exec_rse_store_collection(CPUIA64State *env, uint64_t addr,
                                        uint64_t value, uint64_t defined,
                                        bool big_endian, int mmu_idx,
                                        uint64_t *previous, uintptr_t ra)
{
    static int non_ram_reported;
    CPUTLBEntryFull *full;
    void *host;
    uint64_t old = 0;
    int flags;
    bool writable_ram;

    g_assert((addr & 7) == 0);
    defined &= INT64_MAX;
    value &= defined;

    if (defined == INT64_MAX) {
        *previous = 0;
        ia64_exec_store_mmuidx(env, addr, value, 8, big_endian, mmu_idx, ra);
        return value;
    }

    flags = probe_access_full(env, addr, 8, MMU_DATA_STORE, mmu_idx, false,
                              &host, &full, ra);
    writable_ram = memory_region_is_ram(full->section->mr) &&
                   !memory_region_is_protected(full->section->mr) &&
                   !full->section->readonly &&
                   !(full->slow_flags[MMU_DATA_STORE] &
                     (TLB_BSWAP | TLB_DISCARD_WRITE | TLB_MMIO));

    if (writable_ram) {
        if (host == NULL) {
            /*
             * Plugin instrumentation deliberately hides the direct host
             * pointer.  xlat_offset still names the same RAM backing and is
             * safe to consume before the next TLB access.
             */
            host = qemu_map_ram_ptr(NULL, addr + full->xlat_offset);
        }
        old = big_endian ? ldq_be_p(host) : ldq_le_p(host);
    } else if (qatomic_cmpxchg(&non_ram_reported, 0, 1) == 0) {
        /*
         * The architecture requires an RSE backing store to be ordinary
         * cacheable memory.  Never issue a private read against MMIO or ROMD:
         * retain the deterministic zero choice for undefined bits instead.
         */
        qemu_log_mask(LOG_GUEST_ERROR,
                      "ia64 RSE RNAT store to non-writable RAM/MMIO at "
                      "0x%016" PRIx64 " cannot preserve undefined bits "
                      "(flags=0x%x)\n", addr, flags);
    }

    *previous = old;
    value = ((old & ~defined) | value) & INT64_MAX;
    ia64_exec_store_mmuidx(env, addr, value, 8, big_endian, mmu_idx, ra);
    return value;
}

Int128 ia64_exec_load_16(CPUIA64State *env, uint64_t addr, MemOpIdx oi,
                         uintptr_t ra)
{
    return cpu_ld16_mmu(env, addr, oi, ra);
}

void ia64_exec_store_16(CPUIA64State *env, uint64_t addr, Int128 value,
                        MemOpIdx oi, uintptr_t ra)
{
    cpu_st16_mmu(env, addr, value, oi, ra);
}

uint64_t ia64_exec_cmpxchg(CPUIA64State *env, uint64_t addr, uint64_t cmp,
                           uint64_t value, unsigned size, bool big_endian,
                           MemOpIdx oi, uintptr_t ra)
{
    switch (size) {
    case 1:
        return cpu_atomic_cmpxchgb_mmu(env, addr, cmp, value, oi, ra);
    case 2:
        return big_endian ?
            cpu_atomic_cmpxchgw_be_mmu(env, addr, cmp, value, oi, ra) :
            cpu_atomic_cmpxchgw_le_mmu(env, addr, cmp, value, oi, ra);
    case 4:
        return big_endian ?
            cpu_atomic_cmpxchgl_be_mmu(env, addr, cmp, value, oi, ra) :
            cpu_atomic_cmpxchgl_le_mmu(env, addr, cmp, value, oi, ra);
    case 8:
        return big_endian ?
            cpu_atomic_cmpxchgq_be_mmu(env, addr, cmp, value, oi, ra) :
            cpu_atomic_cmpxchgq_le_mmu(env, addr, cmp, value, oi, ra);
    default:
        g_assert_not_reached();
    }
}

Int128 ia64_exec_cmpxchg_16(CPUIA64State *env, uint64_t addr, Int128 cmp,
                            Int128 value, bool big_endian, MemOpIdx oi,
                            uintptr_t ra)
{
#if HAVE_CMPXCHG128
    return big_endian ?
        cpu_atomic_cmpxchgo_be_mmu(env, addr, cmp, value, oi, ra) :
        cpu_atomic_cmpxchgo_le_mmu(env, addr, cmp, value, oi, ra);
#else
    g_assert_not_reached();
#endif
}

void ia64_exec_probe_write(CPUIA64State *env, uint64_t addr, int size,
                           int mmu_idx, uintptr_t ra)
{
    probe_write(env, addr, size, mmu_idx, ra);
}

bool ia64_exec_probe_host(CPUIA64State *env, uint64_t addr, int size,
                          MMUAccessType access_type, int mmu_idx,
                          void **host, uintptr_t ra)
{
    int flags = probe_access_flags(env, addr, size, access_type, mmu_idx,
                                   false, host, ra);

    return flags == 0 && *host != NULL;
}

/*
 * Host address behind a guest page whose TLB entry is present and needs no
 * slow path for this access type: no MMIO, watchpoint, pending dirty tracking
 * or plugin memory callback.  Unlike a probe it never faults, fills the TLB
 * or clears TLB_NOTDIRTY.  The address is valid only until the TLB changes,
 * so a caller keeps it for the rest of one helper at most.
 */
void *ia64_exec_direct_host(CPUIA64State *env, uint64_t addr,
                            MMUAccessType access_type, int mmu_idx)
{
#ifdef CONFIG_PLUGIN
    if (env_cpu(env)->neg.plugin_mem_cbs) {
        return NULL;
    }
#endif
    return tlb_vaddr_to_host(env, addr, access_type, mmu_idx);
}

/* The same without a walk of the page tables if the TLB has no entry. */
void *ia64_exec_direct_host_hit(CPUIA64State *env, uint64_t addr,
                                MMUAccessType access_type, int mmu_idx)
{
    return tlb_lookup_full_nofill(env, addr, access_type, mmu_idx) ?
           ia64_exec_direct_host(env, addr, access_type, mmu_idx) : NULL;
}

/*
 * The IA64MemorySpeculation of a softmmu read entry for addr, or -1 without
 * one.  The entry was filled only after the translation, its access rights
 * and keys passed for this mmu_idx; a miss is not filled here, because a fill
 * runs the VHPT walker.
 */
int ia64_exec_load_hit_speculation(CPUIA64State *env, uint64_t addr,
                                   int mmu_idx)
{
    CPUTLBEntryFull *full = tlb_lookup_full_nofill(env, addr, MMU_DATA_LOAD,
                                                   mmu_idx);

    return full ? full->extra.ia64.speculation : -1;
}

/*
 * True when a softmmu entry for addr grants read and write at this mmu_idx
 * and maps write-back memory.  full->prot holds the rights the fill computed
 * from the access rights, the dirty and access bits and the protection key
 * (before any MemoryRegion restriction), so such an entry exists only where
 * the software walk of a semaphore access would find no fault either.
 */
bool ia64_exec_semaphore_hit_writeback(CPUIA64State *env, uint64_t addr,
                                       int mmu_idx)
{
    CPUTLBEntryFull *full = tlb_lookup_full_nofill(env, addr, MMU_DATA_STORE,
                                                   mmu_idx);

    return full &&
           (full->prot & (PAGE_READ | PAGE_WRITE)) ==
               (PAGE_READ | PAGE_WRITE) &&
           full->extra.ia64.memory_attribute == IA64_PTE_MA_WB;
}

bool ia64_exec_probe_writeback_ram(CPUIA64State *env, uint64_t addr,
                                   int size, MMUAccessType access_type,
                                   bool *direct, uintptr_t ra)
{
    CPUTLBEntryFull *full;
    void *host;
    int mmu_idx = cpu_mmu_index(env_cpu(env), false);
    int flags = probe_access_full(env, addr, size, access_type, mmu_idx,
                                  false, &host, &full, ra);

    *direct = host && !(flags & TLB_WATCHPOINT);
    return full->extra.ia64.memory_attribute == IA64_PTE_MA_WB &&
           memory_region_is_ram(full->section->mr);
}

bool ia64_exec_probe_writeback(CPUIA64State *env, uint64_t addr,
                               int size, MMUAccessType access_type,
                               uintptr_t ra)
{
    CPUState *cs = env_cpu(env);
    int mmu_idx = cpu_mmu_index(cs, false);
    bool writeback = true;

    while (size > 0) {
        CPUTLBEntryFull *full;
        void *host;
        int page_offset = addr & ((1u << TARGET_PAGE_BITS) - 1);
        int page_left = (1u << TARGET_PAGE_BITS) - page_offset;
        int chunk = MIN(size, page_left);
        int flags = probe_access_full(env, addr, chunk, access_type,
                                      mmu_idx, false, &host, &full, ra);

        if (flags & TLB_WATCHPOINT) {
            cpu_check_watchpoint(cs, addr, chunk, full->attrs,
                                 BP_MEM_ACCESS, ra);
        }
        writeback &= full->extra.ia64.memory_attribute == IA64_PTE_MA_WB;
        addr += chunk;
        if (env->psr & IA64_PSR_IS) {
            addr = (uint32_t)addr;
        }
        size -= chunk;
    }
    return writeback;
}

bool ia64_exec_advanced_load_allowed(CPUIA64State *env, uint64_t addr,
                                     int mmu_idx)
{
    CPUTLBEntryFull *full = tlb_lookup_full_nofill(env, addr, MMU_DATA_LOAD,
                                                   mmu_idx);

    if (!full) {
        void *host;
        int flags = probe_access_full(env, addr, 1, MMU_DATA_LOAD, mmu_idx,
                                      true, &host, &full, 0);

        if (flags & TLB_INVALID_MASK) {
            return true;
        }
    }
    return full->extra.ia64.speculation != IA64_MEM_NON_SPECULATIVE;
}

/*
 * Guest-physical address that an instruction fetch from addr reads now, by
 * the softmmu entry of the fetch.  False without a translation.
 */
bool ia64_exec_code_pa(CPUIA64State *env, uint64_t addr, uint64_t *pa)
{
    int mmu_idx = cpu_mmu_index(env_cpu(env), true);
    CPUTLBEntryFull *full = tlb_lookup_full_nofill(env, addr, MMU_INST_FETCH,
                                                   mmu_idx);

    if (!full) {
        void *host;
        int flags = probe_access_full_mmu(env, addr, 1, MMU_INST_FETCH,
                                          mmu_idx, &host, &full);

        if (flags & TLB_INVALID_MASK) {
            return false;
        }
    }
    *pa = full->phys_addr | (addr & ~TARGET_PAGE_MASK);
    return true;
}

bool ia64_exec_debug_read(CPUState *cs, uint64_t addr, void *buffer,
                          size_t size)
{
    return cpu_memory_rw_debug(cs, addr, buffer, size, false) == 0;
}

bool ia64_exec_physical_rw(uint64_t addr, void *buffer, size_t size,
                           bool is_write)
{
    return address_space_rw(&address_space_memory, addr,
                            MEMTXATTRS_UNSPECIFIED, buffer, size,
                            is_write) == MEMTX_OK;
}

void ia64_exec_invalidate_phys_range(CPUIA64State *env, uint64_t addr,
                                     uint64_t length)
{
    hwaddr start = addr;
    hwaddr remaining = length;

    /*
     * Translated blocks are keyed by RAMBlock offset, not guest-physical
     * address.  Where the machine aliases DRAM (e.g. the fork remaps RAM
     * displaced by the PCI window above 4 GiB), a guest-physical range must
     * be resolved to its backing RAMBlock offsets before the invalidation,
     * or fc.i/PAL_COPY_PAL would flush the wrong (or no) code pages.
     */
    RCU_READ_LOCK_GUARD();
    while (remaining != 0) {
        hwaddr xlat;
        hwaddr len = remaining;
        MemoryRegion *mr;

        mr = address_space_translate(&address_space_memory, start, &xlat,
                                     &len, false, MEMTXATTRS_UNSPECIFIED);
        if (len == 0) {
            break;
        }
        if (memory_region_is_ram(mr) || memory_region_is_romd(mr)) {
            ram_addr_t ram_addr = memory_region_get_ram_addr(mr) + xlat;

            tb_invalidate_phys_range(env_cpu(env), ram_addr,
                                     ram_addr + len - 1);
        }
        start += len;
        remaining -= len;
    }
}
