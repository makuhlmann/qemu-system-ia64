/* IA-64 TCG helper ABI adapters for atomic memory operations. */

#include "qemu/osdep.h"
#include "cpu.h"
#include "exec/helper-proto.h"
#include "arch/arch.h"
#include "exec-access.h"

/*
 * An Itanium 2 unaligned reference inside its window still faults when it
 * crosses an 8-byte boundary on a UC or WC target (251110-003 sec 5.5).  The
 * probe raises any higher-priority fault of the reference first.
 */
uint64_t helper_ia64_unaligned_uncacheable(CPUIA64State *env, uint64_t addr,
                                           uint32_t size, uint32_t is_write)
{
    return !ia64_exec_probe_writeback(env, addr, size,
                                      is_write ? MMU_DATA_STORE :
                                                 MMU_DATA_LOAD,
                                      GETPC());
}

uint64_t helper_cmpxchg(CPUIA64State *env, uint64_t addr, uint64_t cmp,
                        uint64_t val, uint32_t size)
{
    return ia64_memory_cmpxchg(env, addr, cmp, val, size, GETPC());
}

uint64_t helper_cmp8xchg16(CPUIA64State *env, uint64_t addr, uint64_t cmp,
                           uint64_t val, uint64_t csd)
{
    return ia64_memory_cmp8xchg16(env, addr, cmp, val, csd, GETPC());
}
