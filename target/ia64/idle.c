/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Sleep in spin loops that cannot end by themselves.
 *
 * Itanium has no halt instruction, only the procedure PAL_HALT_LIGHT, and
 * Windows (WSRV03/base/hals/halia64/ia64/i64krnl.c:481), the older Linux
 * kernels and AIX do not call it when they are idle: they spin.  A vCPU that
 * has run for a while is therefore probed: up to IDLE_PROBE_BLOCKS translation
 * blocks run in an instrumented translation (CF_IDLE_PROBE).  The vCPU sleeps
 * when
 *  - the state is the same at two block starts,
 *  - each instruction between them is one that ia64_idle_insn_class() lists,
 *    so that it changes no state outside IA64IdleSnapshot, and
 *  - each access between them went to system RAM, and no store changed it.
 * From there the vCPU repeats the same steps until an interrupt arrives or
 * somebody else changes one of the words that it loads, so nothing is lost
 * when it does not run them.  It wakes for
 *  - an interrupt, also one that PSR.i masks,
 *  - a store by another vCPU (tlb_watch_page()) or a device to such a word,
 *    and
 *  - always after IDLE_SLEEP_MAX_NS.
 * A processor may stop for a finite time between any two instructions.  The
 * last item keeps the sleep within that rule even where the others miss an
 * event, for example a device that writes through a mapping of guest memory,
 * or a global TLB purge that moves such a word.  A purge does not wake,
 * because most of them come from work that has nothing to do with the loop.
 */
#include "qemu/osdep.h"
#include "qemu/bswap.h"
#include "qemu/main-loop.h"
#include "qemu/timer.h"
#include "cpu.h"
#include "idle.h"
#include "arch/arch.h"
#include "accel/tcg/cpu-ldst.h"
#include "accel/tcg/cpu-loop.h"
#include "accel/tcg/probe.h"
#include "exec/cputlb.h"
#include "exec/helper-proto.h"
#include "exec/icount.h"
#include "exec/target_page.h"
#include "exec/translation-block.h"
#include "hw/core/boards.h"
#include "system/ramblock.h"
#include "system/runstate.h"
#include "system/tcg.h"
#include "trace.h"

#define IDLE_CFLAGS (CF_IDLE_PROBE | CF_NO_GOTO_TB | CF_NO_GOTO_PTR)

/* The longest cycle, in blocks, is half of this (Brent's search). */
#define IDLE_PROBE_BLOCKS   64
#define IDLE_WORDS          32
#define IDLE_SLEEP_MAX_NS   (20 * SCALE_MS)
/* The time from a failed probe to the next one doubles in this range. */
#define IDLE_RETRY_MIN_NS   (100 * SCALE_US)
#define IDLE_RETRY_MAX_NS   (32 * SCALE_MS)
/* This many failed probes in a row turn off the probes at loop heads. */
#define IDLE_MISSES_MAX     16
/*
 * An idle processor that gets its work through memory often gets more soon,
 * and waking a host thread takes longer than most of those gaps.  After such
 * a wake, spin first in every idle phase of the next IDLE_HOT_NS.
 */
#define IDLE_HOT_NS         (20 * SCALE_MS)
#define IDLE_HOT_SPIN_NS    (500 * SCALE_US)
/* A longer time between two passes of a loop head starts a new idle phase. */
#define IDLE_HOT_GAP_NS     (20 * SCALE_US)

/* What the instructions of ia64_idle_insn_class() can change. */
typedef struct IA64IdleSnapshot {
    uint64_t ip, psr, bsp, bspstore, rnat, unat, pfs, lc, ec, nat[2];
    uint64_t dirty, dirty_nat, sof, sol, sor, rrb_gr, rrb_fr, rrb_pr;
    uint64_t group_start;
    uint64_t br[IA64_BR_COUNT];
    uint64_t pr[IA64_PR_COUNT];
    uint64_t gr[IA64_GR_COUNT];     /* valid up to the current frame's end */
} IA64IdleSnapshot;

/* A word of RAM that the loop loads, with the value at the first load. */
typedef struct IA64IdleWord {
    void *host;
    ram_addr_t ram;
    uint64_t value;
    uint32_t size;
} IA64IdleWord;

typedef enum IA64IdleWake {
    IDLE_WAKE_NONE,         /* that is, an interrupt or a changed word */
    IDLE_WAKE_STORE,
    IDLE_WAKE_LIMIT,
} IA64IdleWake;

typedef struct IA64IdleState {
    QEMUTimer *timer;

    /* The probe */
    bool probing;
    bool at_rfi;            /* probe when the current handler returns */
    bool restart;           /* move the anchor at the next block start */
    unsigned blocks;
    unsigned next_anchor;
    unsigned anchor;        /* index of the anchor in snap[] */
    uint64_t bspstore;      /* at the last block start */
    unsigned n_words;
    IA64IdleWord word[IDLE_WORDS];
    IA64IdleSnapshot snap[2];

    /* The sleep; other threads look at sleeping, word[] and n_words. */
    bool sleeping;
    IA64IdleWake wake;      /* written with the BQL held */
    int64_t sleep_start;

    /* When to probe */
    int64_t retry_ns;
    unsigned misses;
    bool heads_on;
    int64_t hot_until;
    int64_t head_first;
    int64_t head_last;
} IA64IdleState;

static IA64IdleState *idle_state(CPUState *cs)
{
    return ia64_cpu_from_cpu_state(cs)->idle;
}

static void idle_timer_start(IA64IdleState *s, int64_t ns)
{
    timer_mod(s->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + ns);
}

/* ---- The words that a loop loads ---- */

static uint64_t idle_word_read(const IA64IdleWord *w)
{
    switch (w->size) {
    case 1:
        return qatomic_read((uint8_t *)w->host);
    case 2:
        return qatomic_read((uint16_t *)w->host);
    case 4:
        return qatomic_read((uint32_t *)w->host);
    default:
        return qatomic_read((uint64_t *)w->host);
    }
}

static bool idle_words_changed(const IA64IdleState *s)
{
    for (unsigned i = 0; i < s->n_words; i++) {
        if (idle_word_read(&s->word[i]) != s->word[i].value) {
            return true;
        }
    }
    return false;
}

/* Called with the BQL held. */
static void idle_wake(CPUState *cs, IA64IdleWake why)
{
    IA64IdleState *s = idle_state(cs);

    if (qatomic_read(&s->sleeping) && !s->wake) {
        s->wake = why;
        qemu_cpu_kick(cs);
    }
}

static void idle_wake_store_bh(void *opaque)
{
    idle_wake(opaque, IDLE_WAKE_STORE);
}

static void idle_watch_written(ram_addr_t addr, ram_addr_t size)
{
    CPUState *cs;

    CPU_FOREACH(cs) {
        IA64IdleState *s = idle_state(cs);
        bool hit = false;

        if (!s || !qatomic_load_acquire(&s->sleeping)) {
            continue;
        }
        for (unsigned i = 0; i < qatomic_read(&s->n_words) && !hit; i++) {
            ram_addr_t word = qatomic_read(&s->word[i].ram);

            hit = addr < word + qatomic_read(&s->word[i].size) &&
                  word < addr + size;
        }
        if (!hit || qatomic_read(&s->wake)) {
            continue;
        }
        if (bql_locked()) {
            idle_wake(cs, IDLE_WAKE_STORE);
        } else if (current_cpu) {
            BQL_LOCK_GUARD();
            idle_wake(cs, IDLE_WAKE_STORE);
        } else {
            /* An I/O thread; the main loop may be waiting for it. */
            aio_bh_schedule_oneshot(qemu_get_aio_context(),
                                    idle_wake_store_bh, cs);
        }
    }
}

static bool idle_watch_needed(ram_addr_t page)
{
    CPUState *cs;

    CPU_FOREACH(cs) {
        IA64IdleState *s = idle_state(cs);

        if (!s || !qatomic_load_acquire(&s->sleeping) ||
            qatomic_read(&s->wake)) {
            continue;
        }
        for (unsigned i = 0; i < qatomic_read(&s->n_words); i++) {
            if ((qatomic_read(&s->word[i].ram) & TARGET_PAGE_MASK) == page) {
                return true;
            }
        }
    }
    return false;
}

static const TLBWatchOps idle_watch_ops = {
    .written = idle_watch_written,
    .needed = idle_watch_needed,
};

/* ---- The sleep ---- */

static bool idle_interrupt_pending(CPUState *cs)
{
    return cpu_test_interrupt(cs, ~IA64_INTERRUPT_IDLE);
}

bool ia64_idle_is_sleeping(CPUState *cs)
{
    IA64IdleState *s = idle_state(cs);

    return s && cs->halted && qatomic_read(&s->sleeping);
}

/*
 * The words are compared here too, because a store that passed its TLB
 * lookup before the watch was set can land after idle_sleep() looked.
 */
bool ia64_idle_has_work(CPUState *cs)
{
    IA64IdleState *s = idle_state(cs);

    return s->wake || idle_interrupt_pending(cs) || idle_words_changed(s);
}

/* Returns when the loop can go on after all, with the reason. */
static const char *idle_sleep(CPUIA64State *env, IA64IdleState *s)
{
    CPUState *cs = env_cpu(env);

    s->wake = IDLE_WAKE_NONE;
    qatomic_store_release(&s->sleeping, true);
    /* A store that does not see sleeping yet must show in the words below. */
    smp_mb();
    /* Devices report their stores anyway, and this vCPU makes none. */
    if (CPU_NEXT(first_cpu)) {
        for (unsigned i = 0; i < s->n_words; i++) {
            if (!tlb_watch_page(s->word[i].ram & TARGET_PAGE_MASK)) {
                qatomic_set(&s->sleeping, false);
                return "too many pages";
            }
        }
    }

    bql_lock();
    ia64_itc_enter_halt(env);
    if (ia64_idle_has_work(cs)) {
        qatomic_set(&s->sleeping, false);
        bql_unlock();
        return "work arrived";
    }
    trace_ia64_idle_sleep(cs->cpu_index, env->ip, s->blocks, s->n_words);
    s->sleep_start = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    timer_mod(s->timer, s->sleep_start + IDLE_SLEEP_MAX_NS);
    s->misses = 0;
    s->heads_on = true;
    s->retry_ns = IDLE_RETRY_MIN_NS;
    cs->halted = 1;
    bql_unlock();
    cs->exception_index = EXCP_HLT;
    cpu_loop_exit(cs);
}

/* ---- The probe ---- */

static void idle_snapshot(CPUIA64State *env, IA64IdleSnapshot *n)
{
    n->ip = env->ip;
    n->psr = env->psr;
    n->bsp = env->ar_bsp;
    n->bspstore = env->ar_bspstore;
    n->rnat = env->ar_rnat;
    n->unat = env->ar_unat;
    n->pfs = env->ar_pfs;
    n->lc = env->ar_lc;
    n->ec = env->ar_ec;
    n->nat[0] = env->nat[0];
    n->nat[1] = env->nat[1];
    n->dirty = env->rse.rse_dirty;
    n->dirty_nat = env->rse.rse_dirty_nat;
    n->sof = env->cfm_sof;
    n->sol = env->cfm_sol;
    n->sor = env->cfm_sor;
    n->rrb_gr = env->cfm_rrb_gr;
    n->rrb_fr = env->cfm_rrb_fr;
    n->rrb_pr = env->cfm_rrb_pr;
    n->group_start = env->instruction_group_start;
    memcpy(n->br, env->br, sizeof(n->br));
    memcpy(n->pr, env->pr, sizeof(n->pr));
    memcpy(n->gr, env->gr,
           (IA64_STACKED_GR_BASE + env->cfm_sof) * sizeof(*n->gr));
}

static bool idle_snapshot_equal(const IA64IdleSnapshot *a,
                                const IA64IdleSnapshot *b)
{
    return a->ip == b->ip &&
           !memcmp(a, b, offsetof(IA64IdleSnapshot, gr)) &&
           !memcmp(a->gr, b->gr,
                   (IA64_STACKED_GR_BASE + a->sof) * sizeof(*a->gr));
}

static void idle_probe_end(CPUState *cs, IA64IdleState *s)
{
    s->probing = false;
    cs->tcg_cflags &= ~IDLE_CFLAGS;
}

static void idle_refuse(CPUState *cs, IA64IdleState *s, const char *reason,
                        uint64_t ip)
{
    trace_ia64_idle_refuse(cs->cpu_index, reason, ip);
    idle_probe_end(cs, s);
    if (++s->misses >= IDLE_MISSES_MAX) {
        s->heads_on = false;
    }
    s->retry_ns = MIN(s->retry_ns * 2, IDLE_RETRY_MAX_NS);
    idle_timer_start(s, s->retry_ns);
}

static bool idle_probe_start(CPUState *cs)
{
    CPUIA64State *env = cpu_env(cs);
    IA64IdleState *s = idle_state(cs);

    s->at_rfi = false;
    if (s->probing) {
        return false;
    }
    if (cpu_single_stepping(cs) || !QTAILQ_EMPTY(&cs->breakpoints) ||
        !QTAILQ_EMPTY(&cs->watchpoints) || env->rse.rse_cfle ||
        (env->psr & (IA64_PSR_IS | IA64_PSR_SS | IA64_PSR_TB | IA64_PSR_DB))) {
        idle_timer_start(s, IDLE_RETRY_MAX_NS);
        return false;
    }
    s->probing = true;
    s->restart = false;
    s->blocks = 0;
    s->next_anchor = 1;
    cs->tcg_cflags |= IDLE_CFLAGS;
    return true;
}

bool ia64_idle_probe_begin(CPUState *cs)
{
    IA64IdleState *s = idle_state(cs);

    cpu_reset_interrupt(cs, IA64_INTERRUPT_IDLE);
    if (!(cpu_env(cs)->psr & IA64_PSR_IC) && !s->at_rfi) {
        /* Most likely a short handler: leave the probe to its rfi. */
        s->at_rfi = true;
        idle_timer_start(s, IDLE_RETRY_MAX_NS);
        return false;
    }
    return idle_probe_start(cs);
}

void ia64_idle_rfi(CPUIA64State *env)
{
    IA64IdleState *s = env_archcpu(env)->idle;

    if (s && s->at_rfi) {
        idle_probe_start(env_cpu(env));
    }
}

void ia64_idle_exception(CPUState *cs)
{
    IA64IdleState *s = idle_state(cs);

    if (s && s->probing) {
        idle_refuse(cs, s, "exception", cpu_env(cs)->ip);
        s->at_rfi = true;
    }
}

/* ---- Loop heads ---- */

/*
 * Block starts at which a loop was proven.  Blocks translated later at these
 * addresses call helper_idle_head(), so a vCPU that comes back to the loop
 * probes at once and does not wait for the timer.  An entry that no longer
 * fits its code costs only that call.
 */
static uint64_t idle_heads[16];
static unsigned idle_next_head;

bool ia64_idle_is_head(uint64_t ip)
{
    for (unsigned i = 0; i < ARRAY_SIZE(idle_heads); i++) {
        if (qatomic_read(&idle_heads[i]) == ip) {
            return ip != 0;
        }
    }
    return false;
}

static void idle_add_head(CPUIA64State *env, uint64_t ip)
{
    CPUState *cs = env_cpu(env);
    RAMBlock *block;
    ram_addr_t ram;
    void *host;

    if (ia64_idle_is_head(ip)) {
        return;
    }
    qatomic_set(&idle_heads[qatomic_fetch_inc(&idle_next_head) %
                            ARRAY_SIZE(idle_heads)], ip);
    host = tlb_vaddr_to_host(env, ip, MMU_INST_FETCH, cpu_mmu_index(cs, true));
    block = host ? qemu_ram_block_from_host(host, false, &ram) : NULL;
    if (block) {
        ram += block->offset;
        tb_invalidate_phys_range(cs, ram, ram + 15);
    }
}

void helper_idle_head(CPUIA64State *env)
{
    CPUState *cs = env_cpu(env);
    IA64IdleState *s = env_archcpu(env)->idle;

    if (!s || !s->heads_on || s->probing) {
        return;
    }
    if (s->hot_until) {
        int64_t now = get_clock();

        if (now - s->head_last > IDLE_HOT_GAP_NS) {
            s->head_first = now;
        }
        s->head_last = now;
        if (now > s->hot_until) {
            s->hot_until = 0;
        } else if (now - s->head_first < IDLE_HOT_SPIN_NS) {
            return;
        }
    }
    if (idle_probe_start(cs)) {
        cpu_loop_exit_noexc(cs);
    }
}

/* At the start of each block of a probe. */
void helper_idle_probe(CPUIA64State *env)
{
    CPUState *cs = env_cpu(env);
    IA64IdleState *s = env_archcpu(env)->idle;
    IA64IdleSnapshot *anchor = &s->snap[s->anchor];
    IA64IdleSnapshot *now = &s->snap[!s->anchor];
    const char *reason;
    bool restart = s->restart;

    if (!s->probing) {
        return;
    }
    if (++s->blocks > IDLE_PROBE_BLOCKS) {
        idle_refuse(cs, s, "no cycle", env->ip);
        return;
    }
    idle_snapshot(env, now);
    s->restart = false;
    s->bspstore = now->bspstore;
    if (s->blocks > 1 && !restart && idle_snapshot_equal(now, anchor)) {
        idle_probe_end(cs, s);
        idle_add_head(env, env->ip);
        reason = idle_sleep(env, s);
        idle_refuse(cs, s, reason, env->ip);
        return;
    }
    /*
     * Brent's cycle search: the anchor moves on after 1, 2, 4... blocks.  It
     * also moves when the RSE used the backing store, which the snapshot does
     * not hold, and when the code returns below the anchor's frame, whose
     * callers' registers it does not hold either.
     */
    if (s->blocks == s->next_anchor || restart ||
        now->bspstore != anchor->bspstore || now->bsp < anchor->bsp) {
        while (s->next_anchor <= s->blocks) {
            s->next_anchor *= 2;
        }
        s->anchor = !s->anchor;
        qatomic_set(&s->n_words, 0);
    }
}

void helper_idle_probe_alloc(CPUIA64State *env)
{
    IA64IdleState *s = env_archcpu(env)->idle;

    if (env->ar_bspstore != s->bspstore) {
        s->restart = true;
    }
}

void helper_idle_probe_insn(CPUIA64State *env, uint64_t ip)
{
    IA64IdleState *s = env_archcpu(env)->idle;

    if (s->probing) {
        idle_refuse(env_cpu(env), s, "instruction", ip);
    }
}

/* @value: what the store leaves, in host byte order. */
static void idle_note(CPUIA64State *env, uint64_t addr, uint32_t size,
                      bool store, uint64_t value)
{
    CPUState *cs = env_cpu(env);
    IA64IdleState *s = env_archcpu(env)->idle;
    IA64IdleWord w = { .size = size };
    RAMBlock *block = NULL;

    if (!s->probing) {
        return;
    }
    if (!(addr & (size - 1))) {
        w.host = tlb_vaddr_to_host(env, addr, MMU_DATA_LOAD,
                                   cpu_mmu_index(cs, false));
    }
    if (w.host) {
        block = qemu_ram_block_from_host(w.host, false, &w.ram);
    }
    /* A device writes to its own memory without a report. */
    if (!block || block->mr != current_machine->ram) {
        idle_refuse(cs, s, "access outside RAM", env->ip);
        return;
    }
    w.ram += block->offset;
    w.value = idle_word_read(&w);
    if (store && w.value != value) {
        idle_refuse(cs, s, "store", env->ip);
        return;
    }
    for (unsigned i = 0; i < s->n_words; i++) {
        if (s->word[i].ram == w.ram && s->word[i].size == size) {
            return;                 /* keep the value of the first load */
        }
    }
    if (s->n_words == IDLE_WORDS) {
        idle_refuse(cs, s, "too many words", env->ip);
        return;
    }
    s->word[s->n_words] = w;
    qatomic_set(&s->n_words, s->n_words + 1);
}

void helper_idle_probe_load(CPUIA64State *env, uint64_t addr, uint32_t size)
{
    idle_note(env, addr, size, false, 0);
}

void helper_idle_probe_store(CPUIA64State *env, uint64_t addr, uint64_t value,
                             uint32_t memop)
{
    uint32_t size = memop_size(memop);
    uint8_t buf[8];

    if ((memop & MO_BSWAP) == MO_BE) {
        stn_be_p(buf, size, value);
    } else {
        stn_le_p(buf, size, value);
    }
    idle_note(env, addr, size, true, ldn_he_p(buf, size));
}

/* ---- Wakes, timer and reset ---- */

void ia64_idle_tlb_purge(CPUState *cs)
{
    IA64IdleState *s = idle_state(cs);

    if (s) {
        s->restart = true;
    }
}

bool ia64_idle_exec_halt(CPUState *cs)
{
    IA64IdleState *s = idle_state(cs);
    bool sleeping = ia64_idle_is_sleeping(cs);
    const char *reason;
    IA64IdleWake wake;

    if (!ia64_cpu_has_work(cs)) {
        return false;
    }
    if (!s) {
        return true;
    }
    idle_timer_start(s, IDLE_RETRY_MAX_NS);
    if (!sleeping) {
        s->retry_ns = IDLE_RETRY_MAX_NS;    /* The guest halts by itself. */
        return true;
    }
    wake = qatomic_read(&s->wake);
    if (wake == IDLE_WAKE_NONE && !idle_interrupt_pending(cs)) {
        wake = IDLE_WAKE_STORE;
    }
    qatomic_set(&s->sleeping, false);
    switch (wake) {
    case IDLE_WAKE_STORE:
        reason = "store";
        s->hot_until = get_clock() + IDLE_HOT_NS;
        break;
    case IDLE_WAKE_LIMIT:
        reason = "limit";
        idle_probe_start(cs);
        break;
    default:
        reason = "interrupt";
        break;
    }
    trace_ia64_idle_wake(cs->cpu_index, reason,
                         qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) -
                         s->sleep_start);
    return true;
}

static void idle_timer_cb(void *opaque)
{
    CPUState *cs = opaque;

    if (ia64_idle_is_sleeping(cs)) {
        idle_wake(cs, IDLE_WAKE_LIMIT);
    } else if (!cs->halted) {
        cpu_interrupt(cs, IA64_INTERRUPT_IDLE);
    }
}

void ia64_idle_reset(IA64CPU *cpu)
{
    CPUState *cs = CPU(cpu);
    IA64IdleState *s = cpu->idle;

    if (!s) {
        return;
    }
    if (ia64_idle_is_sleeping(cs)) {
        cs->halted = 0;
    }
    qatomic_set(&s->sleeping, false);
    idle_probe_end(cs, s);
    s->at_rfi = false;
    s->misses = 0;
    s->retry_ns = IDLE_RETRY_MIN_NS;
    idle_timer_start(s, IDLE_RETRY_MAX_NS);
}

/*
 * A stopped machine shows and saves a vCPU that runs, not a halt that only
 * this file can end.  Guest memory, the registers and the clock can have
 * changed when it goes on.
 */
static void idle_vm_state(void *opaque, bool running, RunState state)
{
    ia64_idle_reset(opaque);
}

void ia64_idle_realize(IA64CPU *cpu)
{
    /* With icount, the instructions of the loop are the guest's clock. */
    if (!cpu->idle_sleep || !tcg_enabled() || icount_enabled()) {
        return;
    }
    tlb_watch_init(&idle_watch_ops);
    cpu->idle = g_new0(IA64IdleState, 1);
    cpu->idle->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, idle_timer_cb, cpu);
    qemu_add_vm_change_state_handler(idle_vm_state, cpu);
}
