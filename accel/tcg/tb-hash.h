/*
 * internal execution defines for qemu
 *
 *  Copyright (c) 2003 Fabrice Bellard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 */

#ifndef EXEC_TB_HASH_H
#define EXEC_TB_HASH_H

#include "exec/vaddr.h"
#include "exec/target_page.h"
#include "exec/translation-block.h"
#include "qemu/xxhash.h"
#include "tb-jmp-cache.h"

/*
 * The same PC occurs with several values of @cs_base and @flags (on IA-64, the
 * register frame), and they are often in use at the same time.
 */
static inline uint32_t tb_jmp_cache_hash_state(uint64_t cs_base, uint32_t flags)
{
    return (((uint32_t)cs_base << 16) + flags) * 0x9e3779b1u;
}

#ifdef CONFIG_SOFTMMU

/*
 * Only the bottom TB_JMP_PAGE_BITS of the hash vary for addresses on the same
 * page.  This allows TLB invalidation to quickly clear a subset of the table.
 */
static inline unsigned int tb_jmp_cache_hash_page(vaddr pc)
{
    vaddr page;

    /* TARGET_PAGE_BITS is a variable: give the usual size immediate shifts. */
    if (likely(TARGET_PAGE_BITS == 12)) {
        page = pc >> 12;
    } else {
        page = pc >> TARGET_PAGE_BITS;
    }
    page ^= page >> TB_JMP_PAGE_BITS;
    return (page << TB_JMP_PAGE_BITS) & (TB_JMP_CACHE_SIZE - TB_JMP_PAGE_SIZE);
}

static inline unsigned int tb_jmp_cache_hash_func(vaddr pc, uint64_t cs_base,
                                                  uint32_t flags)
{
    uint32_t in_page = pc ^ (tb_jmp_cache_hash_state(cs_base, flags) >>
                             (32 - TB_JMP_PAGE_BITS));

    if (likely(TARGET_PAGE_BITS == 12)) {
        in_page ^= pc >> (12 - TB_JMP_PAGE_BITS);
    } else {
        in_page ^= pc >> (TARGET_PAGE_BITS - TB_JMP_PAGE_BITS);
    }
    return tb_jmp_cache_hash_page(pc) | (in_page & (TB_JMP_PAGE_SIZE - 1));
}

#else

/* In user-mode we can get better hashing because we do not have a TLB */
static inline unsigned int tb_jmp_cache_hash_func(vaddr pc, uint64_t cs_base,
                                                  uint32_t flags)
{
    return (pc ^ (pc >> TB_JMP_CACHE_BITS) ^
            (tb_jmp_cache_hash_state(cs_base, flags) >>
             (32 - TB_JMP_CACHE_BITS))) & (TB_JMP_CACHE_SIZE - 1);
}

#endif /* CONFIG_SOFTMMU */

static inline
uint32_t tb_hash_func(tb_page_addr_t phys_pc, vaddr pc,
                      uint32_t flags, uint64_t flags2, uint32_t cf_mask)
{
    return qemu_xxhash8(phys_pc, pc, flags2, flags, cf_mask);
}

#endif
