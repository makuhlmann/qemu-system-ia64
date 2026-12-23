/*
 * The per-CPU TranslationBlock jump cache.
 *
 *  Copyright (c) 2003 Fabrice Bellard
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ACCEL_TCG_TB_JMP_CACHE_H
#define ACCEL_TCG_TB_JMP_CACHE_H

#include "qemu/rcu.h"
#include "exec/cpu-common.h"

/* Half of the bits select the guest page, see tb-hash.h. */
#define TB_JMP_CACHE_BITS 14
#define TB_JMP_CACHE_SIZE (1 << TB_JMP_CACHE_BITS)
#define TB_JMP_PAGE_BITS (TB_JMP_CACHE_BITS / 2)
#define TB_JMP_PAGE_SIZE (1 << TB_JMP_PAGE_BITS)
#define TB_JMP_SET_MAX 1024

/*
 * Only the vCPU itself fills an entry and reads it.  Others may invalidate it
 * at any time, so all accesses to @id and @key must be atomic.
 *
 * An invalid entry keeps @tb, which lives until the next tb_flush: tb_lookup()
 * finds out whether the address still means that TB.
 */
typedef struct CPUJumpCacheEntry {
    uint32_t id;            /* TranslationBlock.key_id; 0 if invalid */
    const void *code;       /* TranslationBlock.tc.ptr */
    TranslationBlock *tb;
    uint64_t key;           /* tb_jmp_key(); 0 if invalid */
    vaddr pc;
    uint64_t cs_base;
} CPUJumpCacheEntry;

typedef struct CPUJumpCache {
    struct rcu_head rcu;
    /*
     * The entries filled since the last flush, unless there were more than
     * TB_JMP_SET_MAX: a flush comes after a few hundred of them.
     */
    uint32_t nr_set;
    uint32_t set[TB_JMP_SET_MAX];
    bool page_used[TB_JMP_CACHE_SIZE / TB_JMP_PAGE_SIZE];
    CPUJumpCacheEntry array[TB_JMP_CACHE_SIZE] QEMU_ALIGNED(16);
} CPUJumpCache;

/* No lookup asks for a TB with CF_INVALID: the bit keeps a key from being 0. */
static inline uint64_t tb_jmp_key(uint32_t flags, uint32_t cflags)
{
    return flags | (uint64_t)(cflags | CF_INVALID) << 32;
}

static inline void tb_jmp_cache_inval(CPUJumpCacheEntry *e)
{
    qatomic_set(&e->id, 0);
    qatomic_set(&e->key, 0);
}

#endif /* ACCEL_TCG_TB_JMP_CACHE_H */
