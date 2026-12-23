/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Sleep in spin loops that cannot end by themselves.
 */
#ifndef TARGET_IA64_IDLE_H
#define TARGET_IA64_IDLE_H

#include "cpu.h"

void ia64_idle_realize(IA64CPU *cpu);
/* Ends a sleep or a probe; for a CPU that does not run guest code now. */
void ia64_idle_reset(IA64CPU *cpu);

/* A probe is due: IA64_INTERRUPT_IDLE, seen at a block boundary with the BQL */
bool ia64_idle_probe_begin(CPUState *cs);
/* An exception or interrupt is about to be delivered. */
void ia64_idle_exception(CPUState *cs);
void ia64_idle_rfi(CPUIA64State *env);
/* Another processor purged translations. */
void ia64_idle_tlb_purge(CPUState *cs);

bool ia64_idle_is_sleeping(CPUState *cs);
bool ia64_idle_has_work(CPUState *cs);
bool ia64_idle_exec_halt(CPUState *cs);

/* Whether the block at @ip shall call helper_idle_head(). */
bool ia64_idle_is_head(uint64_t ip);

#endif
