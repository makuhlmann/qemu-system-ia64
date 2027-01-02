/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 integer/floating load, store and semaphore generation.
 */

#include "qemu/osdep.h"

#include "exec/helper-proto.h"
#include "exec/helper-gen.h"
#include "exec/target_page.h"
#include "tcg/tcg-op.h"

#include "target/ia64/arch/arch.h"
#include "target/ia64/fpreg.h"
#include "target/ia64/translate/translate.h"

typedef struct IA64MemoryPlan {
    TCGv_i64 address;
    TCGv_i64 increment;
    TCGv_i64 base_nat;
    TCGv_i64 increment_nat;
    MemOp memop;
    uint32_t size;
} IA64MemoryPlan;

/* IA64_STTRACE debug gate: plant helper_ia64_st_trace after stores when set. */
static bool ia64_sttrace_enabled(void)
{
    static int cached = -1;

    if (cached < 0) {
        cached = getenv("IA64_STTRACE") != NULL;
    }
    return cached;
}

typedef enum IA64IntegerLoadKind {
    IA64_INTEGER_LOAD_NORMAL,
    IA64_INTEGER_LOAD_ADVANCED,
    IA64_INTEGER_LOAD_FILL,
    IA64_INTEGER_LOAD_CHECK,
} IA64IntegerLoadKind;

static void ia64_gen_check_nat_access(const Ia64Instruction *insn,
                                      uint8_t reg, bool is_write);
static void ia64_gen_load_reg_base_update_inputs(
    const Ia64Instruction *insn, TCGv_i64 *increment,
    TCGv_i64 *base_nat, TCGv_i64 *increment_nat);
static void ia64_gen_load_reg_base_update(const Ia64Instruction *insn,
                                          TCGv_i64 addr,
                                          TCGv_i64 increment,
                                          TCGv_i64 base_nat,
                                          TCGv_i64 increment_nat);
static void ia64_gen_ld_fill_nat(uint8_t reg, TCGv_i64 addr);

static IA64MemoryPlan ia64_memory_plan(DisasContext *ctx,
                                       const Ia64Instruction *insn,
                                       bool prepare_base_update)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    IA64MemoryPlan plan = {
        .address = tcg_temp_new_i64(),
        .memop = ia64_data_memop(ctx,
                                 ia64_memop_for_opcode(insn->opcode)),
    };

    plan.size = ia64_memop_size(plan.memop);
    tcg_gen_mov_i64(plan.address, ia64_gr_src(op->base));
    if (prepare_base_update) {
        ia64_gen_load_reg_base_update_inputs(
            insn, &plan.increment, &plan.base_nat, &plan.increment_nat);
    }
    return plan;
}

static void ia64_gen_memory_plan_base_update(
    const Ia64Instruction *insn, const IA64MemoryPlan *plan)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    if (insn->reg_base_update && op->base != 0) {
        ia64_gen_load_reg_base_update(insn, plan->address, plan->increment,
                                      plan->base_nat, plan->increment_nat);
    } else if (insn->imm_base_update && op->base != 0) {
        tcg_gen_addi_i64(cpu_gr[op->base], plan->address, op->immediate);
    }
}

/* Report an access to an idle probe (idle.c), just before it is made. */
static void ia64_gen_idle_load(DisasContext *ctx, TCGv_i64 addr, MemOp memop)
{
    if (ctx->idle_probe) {
        gen_helper_idle_probe_load(tcg_env, addr,
                                   tcg_constant_i32(memop_size(memop)));
        ctx->idle_reported = true;
    }
}

static void ia64_gen_idle_store(DisasContext *ctx, TCGv_i64 addr,
                                TCGv_i64 value, MemOp memop)
{
    if (ctx->idle_probe) {
        gen_helper_idle_probe_store(tcg_env, addr, value,
                                    tcg_constant_i32(memop));
        ctx->idle_reported = true;
    }
}

static void ia64_gen_integer_load(DisasContext *ctx,
                                  const Ia64Instruction *insn,
                                  IA64IntegerLoadKind kind)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    IA64MemoryPlan plan = ia64_memory_plan(ctx, insn, true);

    if (op->destination == 0) {
        ia64_gen_memory_plan_base_update(insn, &plan);
        return;
    }

    ia64_gen_check_nat_access(insn, op->base, false);

    if (kind == IA64_INTEGER_LOAD_CHECK) {
        const bool clear = insn->opcode >= IA64_OP_LD1C_CLR &&
                           insn->opcode <= IA64_OP_LD8C_CLR;
        TCGLabel *done = NULL;

        if (ctx->memory.full_alat) {
            TCGv_i64 hit = tcg_temp_new_i64();

            done = gen_new_label();
            gen_helper_check_load_alat_addr(
                hit, tcg_env, tcg_constant_i32(op->destination), plan.address,
                tcg_constant_i32(plan.size), tcg_constant_i32(clear));
            tcg_gen_brcondi_i64(TCG_COND_NE, hit, 0, done);
        }

        ia64_gen_check_alignment(insn, plan.address, plan.size, false, false);
        tcg_gen_qemu_ld_i64(cpu_gr[op->destination], plan.address,
                            ctx->memory.mmu_idx, plan.memop);
        ia64_gen_gr_nat_clear(op->destination);
        ia64_gen_memory_acquire(insn);
        if (!clear && ctx->memory.full_alat) {
            gen_helper_set_alat(tcg_env, tcg_constant_i32(op->destination),
                                plan.address, tcg_constant_i32(plan.size));
        }
        if (done) {
            gen_set_label(done);
        }
    } else if (kind == IA64_INTEGER_LOAD_ADVANCED) {
        TCGv_i64 allowed = tcg_temp_new_i64();
        TCGLabel *fail = gen_new_label();
        TCGLabel *done = gen_new_label();

        ia64_gen_check_alignment(insn, plan.address, plan.size, false, false);
        gen_helper_advanced_load_allowed(allowed, tcg_env, plan.address);
        tcg_gen_brcondi_i64(TCG_COND_EQ, allowed, 0, fail);
        tcg_gen_qemu_ld_i64(cpu_gr[op->destination], plan.address,
                            ctx->memory.mmu_idx, plan.memop);
        ia64_gen_gr_nat_clear(op->destination);
        if (ctx->memory.full_alat) {
            gen_helper_set_alat(tcg_env, tcg_constant_i32(op->destination),
                                plan.address, tcg_constant_i32(plan.size));
        }
        tcg_gen_br(done);

        gen_set_label(fail);
        if (ctx->memory.full_alat) {
            gen_helper_invalidate_alat_reg(tcg_env,
                                           tcg_constant_i32(op->destination));
        }
        tcg_gen_movi_i64(cpu_gr[op->destination], 0);
        ia64_gen_gr_nat_clear(op->destination);
        gen_set_label(done);
    } else {
        ia64_gen_check_alignment(insn, plan.address, plan.size, false, false);
        ia64_gen_idle_load(ctx, plan.address, plan.memop);
        tcg_gen_qemu_ld_i64(cpu_gr[op->destination], plan.address,
                            ctx->memory.mmu_idx, plan.memop);
        if (kind == IA64_INTEGER_LOAD_FILL) {
            ia64_gen_ld_fill_nat(op->destination, plan.address);
        } else {
            ia64_gen_gr_nat_clear(op->destination);
        }
        ia64_gen_memory_acquire(insn);
    }

    ia64_gen_memory_plan_base_update(insn, &plan);
}

/*
 * A compare that fails can be a plain host load.  With the .rel completer
 * the read stays behind the earlier stores too (SDM Vol. 3, cmpxchg).
 */
static void ia64_gen_read_release(const Ia64Instruction *insn)
{
    if (insn->mem_release) {
        tcg_gen_mb(TCG_MO_ST_LD | TCG_BAR_SC);
    }
}

/*
 * ar.ccv is compared with the zero-extended memory value, so a ccv wider than
 * the access never matches and the instruction only reads.  The out-of-line
 * helper adds only the invalidation of ALAT entries, and without a full ALAT
 * there are none.
 */
static void ia64_gen_cmpxchg(DisasContext *ctx, const Ia64Instruction *insn,
                             TCGv_i64 dest, const IA64MemoryPlan *plan,
                             TCGv_i64 ccv, TCGv_i64 value)
{
    TCGLabel *wide = NULL;
    TCGLabel *done = NULL;

    if (plan->size < 8) {
        TCGv_i64 high = tcg_temp_new_i64();

        wide = gen_new_label();
        done = gen_new_label();
        tcg_gen_shri_i64(high, ccv, plan->size * 8);
        tcg_gen_brcondi_i64(TCG_COND_NE, high, 0, wide);
    }
    tcg_gen_atomic_cmpxchg_i64(dest, plan->address, ccv, value,
                               ctx->memory.mmu_idx, plan->memop);
    if (wide) {
        tcg_gen_br(done);
        gen_set_label(wide);
        ia64_gen_read_release(insn);
        tcg_gen_qemu_ld_i64(dest, plan->address, ctx->memory.mmu_idx,
                            plan->memop);
        gen_set_label(done);
    }
}

static void ia64_gen_check_nat_access(const Ia64Instruction *insn,
                                      uint8_t reg, bool is_write)
{
    ia64_gen_check_nat_consumption(insn, reg,
                                   is_write ? IA64_ISR_W : IA64_ISR_R,
                                   IA64_NAT_ACCESS);
}

static void ia64_gen_check_nat_semaphore(const Ia64Instruction *insn,
                                         uint8_t reg,
                                         Ia64NatConsumptionKind kind)
{
    ia64_gen_check_nat_consumption(insn, reg, IA64_ISR_R | IA64_ISR_W,
                                   kind);
}

static void ia64_gen_load_reg_base_update_inputs(const Ia64Instruction *insn,
                                                 TCGv_i64 *increment,
                                                 TCGv_i64 *base_nat,
                                                 TCGv_i64 *increment_nat)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    if (!insn->reg_base_update) {
        return;
    }

    *increment = tcg_temp_new_i64();
    *base_nat = ia64_gen_gr_nat_read(op->base);
    *increment_nat = ia64_gen_gr_nat_read(op->source);
    tcg_gen_mov_i64(*increment, ia64_gr_src(op->source));
}

static void ia64_gen_load_reg_base_update(const Ia64Instruction *insn,
                                          TCGv_i64 addr,
                                          TCGv_i64 increment,
                                          TCGv_i64 base_nat,
                                          TCGv_i64 increment_nat)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    TCGv_i64 new_base = tcg_temp_new_i64();
    TCGv_i64 new_nat = tcg_temp_new_i64();

    tcg_gen_add_i64(new_base, addr, increment);
    tcg_gen_mov_i64(cpu_gr[op->base], new_base);
    tcg_gen_or_i64(new_nat, base_nat, increment_nat);
    ia64_gen_gr_nat_assign(op->base, new_nat);
}

static void ia64_gen_lfetch(const Ia64Instruction *insn)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    TCGv_i64 addr = tcg_temp_new_i64();
    TCGv_i64 increment = NULL;
    TCGv_i64 base_nat = NULL;
    TCGv_i64 increment_nat = NULL;

    tcg_gen_mov_i64(addr, ia64_gr_src(op->base));
    ia64_gen_load_reg_base_update_inputs(insn, &increment, &base_nat,
                                         &increment_nat);

    if (insn->opcode == IA64_OP_LFETCH_FAULT) {
        TCGLabel *done = gen_new_label();
        TCGv_i64 ed = tcg_temp_new_i64();

        tcg_gen_andi_i64(ed, cpu_psr, IA64_PSR_ED);
        tcg_gen_brcondi_i64(TCG_COND_NE, ed, 0, done);
        ia64_gen_check_nat_consumption(insn, op->base,
                                       IA64_ISR_R | 4,
                                       IA64_NAT_NON_ACCESS);
        tcg_gen_movi_i64(cpu_ip, ia64_ip_bundle_addr(insn->address));
        gen_helper_lfetch_fault(tcg_env, addr,
                                tcg_constant_i64(
                                    ia64_ip_bundle_addr(insn->address)),
                                tcg_constant_i32(insn->slot));
        gen_set_label(done);
    }

    if (insn->reg_base_update) {
        ia64_gen_load_reg_base_update(insn, addr, increment, base_nat,
                                      increment_nat);
    } else if (insn->imm_base_update && op->base != 0) {
        tcg_gen_addi_i64(cpu_gr[op->base], addr, op->immediate);
    }
}

static void ia64_gen_ld_fill_nat(uint8_t reg, TCGv_i64 addr)
{
    TCGv_i64 unat = tcg_temp_new_i64();
    TCGv_i64 bitpos = tcg_temp_new_i64();
    TCGv_i64 natbit = tcg_temp_new_i64();

    ia64_gen_read_simple_ar(unat, IA64_AR_UNAT);
    tcg_gen_shri_i64(bitpos, addr, 3);
    tcg_gen_andi_i64(bitpos, bitpos, 0x3f);
    tcg_gen_shr_i64(natbit, unat, bitpos);
    tcg_gen_andi_i64(natbit, natbit, 1);
    ia64_gen_gr_nat_assign(reg, natbit);
}

/* The mirror of ia64_gen_ld_fill_nat: UNAT bit addr{8:3} takes the NaT. */
static void ia64_gen_st_spill_unat(uint8_t reg, TCGv_i64 addr)
{
    TCGv_i64 unat = tcg_temp_new_i64();
    TCGv_i64 bitpos = tcg_temp_new_i64();
    TCGv_i64 mask = tcg_temp_new_i64();
    TCGv_i64 nat = ia64_gen_gr_nat_read(reg);

    ia64_gen_read_simple_ar(unat, IA64_AR_UNAT);
    tcg_gen_extract_i64(bitpos, addr, 3, 6);
    tcg_gen_shl_i64(mask, tcg_constant_i64(1), bitpos);
    tcg_gen_andc_i64(unat, unat, mask);
    tcg_gen_shl_i64(nat, nat, bitpos);
    tcg_gen_or_i64(unat, unat, nat);
    ia64_gen_write_simple_ar(IA64_AR_UNAT, unat);
}

/* Offset from env of a field in the CPUNegativeOffsetState before it. */
#define IA64_NEG_OFFSET(field) \
    ((intptr_t)offsetof(CPUNegativeOffsetState, field) - \
     (intptr_t)sizeof(CPUNegativeOffsetState))

/*
 * Branch to l_hit where a naturally aligned load of size bytes at addr hits a
 * softmmu read entry of a speculative page; go to l_miss or fall through
 * otherwise.  The entry was filled only after the translation, its access
 * rights and keys passed for this mmu_idx, so of all deferral conditions only
 * PSR.ed and the data breakpoints are left.  An entry with a slow-path flag
 * in addr_read does not compare equal.
 */
static void ia64_gen_speculative_tlb_test(DisasContext *ctx, TCGv_i64 addr,
                                          uint32_t size, TCGLabel *l_hit,
                                          TCGLabel *l_miss)
{
    int mmu_idx = ctx->memory.mmu_idx;
    int fast = mmuidx_to_fast_index(mmu_idx);
    TCGv_i64 tmp = tcg_temp_new_i64();
    TCGv_i64 page = tcg_temp_new_i64();
    TCGv_i64 index = tcg_temp_new_i64();
    TCGv_ptr index_ptr = tcg_temp_new_ptr();
    TCGv_ptr entry = tcg_temp_new_ptr();

    tcg_gen_andi_i64(tmp, cpu_psr, IA64_PSR_ED | IA64_PSR_DB);
    tcg_gen_brcondi_i64(TCG_COND_NE, tmp, 0, l_miss);

    tcg_gen_ld_i64(tmp, tcg_env, IA64_NEG_OFFSET(tlb.f[fast].mask));
    tcg_gen_shri_i64(index, addr, TARGET_PAGE_BITS - CPU_TLB_ENTRY_BITS);
    tcg_gen_and_i64(index, index, tmp);
    tcg_gen_trunc_i64_ptr(index_ptr, index);
    tcg_gen_ld_ptr(entry, tcg_env, IA64_NEG_OFFSET(tlb.f[fast].table));
    tcg_gen_add_ptr(entry, entry, index_ptr);
    tcg_gen_ld_i64(tmp, entry, offsetof(CPUTLBEntry, addr_read));
    tcg_gen_andi_i64(page, addr, (int64_t)TARGET_PAGE_MASK | (size - 1));
    tcg_gen_brcond_i64(TCG_COND_NE, tmp, page, l_miss);

    tcg_gen_shri_i64(index, index, CPU_TLB_ENTRY_BITS);
    tcg_gen_muli_i64(index, index, sizeof(CPUTLBEntryFull));
    tcg_gen_trunc_i64_ptr(index_ptr, index);
    tcg_gen_ld_ptr(entry, tcg_env, IA64_NEG_OFFSET(tlb.d[mmu_idx].fulltlb));
    tcg_gen_add_ptr(entry, entry, index_ptr);
    tcg_gen_ld8u_i64(tmp, entry,
                     offsetof(CPUTLBEntryFull, extra.ia64.speculation));
    tcg_gen_brcondi_i64(TCG_COND_EQ, tmp, IA64_MEM_SPECULATIVE, l_hit);
}

/* Fall through where the speculative load may proceed, else go to l_fail. */
static void ia64_gen_speculative_check(DisasContext *ctx,
                                       const Ia64Instruction *insn,
                                       TCGv_i64 addr, uint32_t size,
                                       TCGLabel *l_fail)
{
    IA64UnalignedWindow w = ia64_unaligned_window(insn, size);
    TCGv_i64 ok = tcg_temp_new_i64();
    TCGLabel *l_probe = gen_new_label();
    TCGLabel *l_load = gen_new_label();

    /* Physical accesses never allow control speculation. */
    if (ctx->memory.mmu_idx != MMU_PHYS_IDX) {
        ia64_gen_speculative_tlb_test(ctx, addr, size, l_load, l_probe);
    }
    gen_set_label(l_probe);
    gen_helper_speculative_probe(ok, tcg_env, addr, tcg_constant_i32(0),
                                 tcg_constant_i32(0), tcg_constant_i32(size),
                                 tcg_constant_i32(w.window),
                                 tcg_constant_i32(w.span));
    tcg_gen_brcondi_i64(TCG_COND_EQ, ok, 0, l_fail);
    gen_set_label(l_load);
}

static void ia64_gen_speculative_load(DisasContext *ctx,
                                      const Ia64Instruction *insn,
                                      bool advanced)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    MemOp mop = ia64_data_memop(ctx, ia64_memop_for_opcode(insn->opcode));
    TCGv_i64 addr;
    TCGv_i64 increment = NULL;
    TCGv_i64 base_nat = NULL;
    TCGv_i64 increment_nat = NULL;
    TCGLabel *l_fail;
    TCGLabel *l_done;

    if (op->destination == 0) {
        if (insn->imm_base_update && op->base != 0) {
            tcg_gen_addi_i64(cpu_gr[op->base], cpu_gr[op->base],
                             op->immediate);
        }
        return;
    }

    addr = tcg_temp_new_i64();
    ia64_gen_load_reg_base_update_inputs(insn, &increment, &base_nat,
                                         &increment_nat);
    l_fail = gen_new_label();
    l_done = gen_new_label();

    tcg_gen_mov_i64(addr, ia64_gr_src(op->base));
    if (op->base != 0) {
        TCGv_i64 addr_nat = ia64_gen_gr_nat_read(op->base);

        tcg_gen_brcondi_i64(TCG_COND_NE, addr_nat, 0, l_fail);
    }
    ia64_gen_sync_ip_for_helper(insn);
    ia64_gen_speculative_check(ctx, insn, addr, ia64_memop_size(mop), l_fail);

    ia64_gen_idle_load(ctx, addr, mop);
    tcg_gen_qemu_ld_i64(cpu_gr[op->destination], addr,
                        ctx->memory.mmu_idx, mop);
    ia64_gen_gr_nat_clear(op->destination);
    if (advanced && ctx->memory.full_alat) {
        gen_helper_set_alat(tcg_env, tcg_constant_i32(op->destination), addr,
                            tcg_constant_i32(ia64_memop_size(mop)));
    }
    tcg_gen_br(l_done);

    gen_set_label(l_fail);
    if (ctx->idle_probe) {
        /* A deferral depends on the TLB, which the probe does not follow. */
        gen_helper_idle_probe_insn(tcg_env, tcg_constant_i64(insn->address));
    }
    if (advanced && ctx->memory.full_alat) {
        gen_helper_invalidate_alat_reg(
            tcg_env, tcg_constant_i32(op->destination));
    }
    tcg_gen_movi_i64(cpu_gr[op->destination], 0);
    ia64_gen_gr_nat_set(op->destination);

    gen_set_label(l_done);
    if (insn->reg_base_update && op->base != 0) {
        ia64_gen_load_reg_base_update(insn, addr, increment, base_nat,
                                      increment_nat);
    } else if (insn->imm_base_update && op->base != 0) {
        tcg_gen_addi_i64(cpu_gr[op->base], addr, op->immediate);
    }
}

static uint32_t ia64_fp_load_size(Ia64Opcode opcode)
{
    switch (opcode) {
    case IA64_OP_LDFS:
        return 4;
    case IA64_OP_LDFD:
    case IA64_OP_LDF8:
        return 8;
    case IA64_OP_LDFE:
    case IA64_OP_LDF_FILL:
        return 16;
    default:
        g_assert_not_reached();
    }
}

/*
 * stf.spill and ldf.fill are not atomic (SDM Vol 3 ldf, stf), so the 16-byte
 * slot needs only the atomicity of its aligned 8-byte halves; a default
 * 16-byte access would take the cmpxchg16b path.
 */
static MemOp ia64_fp_spill_memop(DisasContext *ctx)
{
    return ia64_data_memop(ctx, MO_UO | MO_ATOM_IFALIGN_PAIR);
}

static void ia64_gen_fp_load_value(DisasContext *ctx,
                                   const Ia64Instruction *insn,
                                   TCGv_i64 addr)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    switch (insn->opcode) {
    case IA64_OP_LDFS:
        ia64_gen_fr_load(op->destination, addr,
                         ctx->memory.mmu_idx,
                         ia64_data_memop(ctx, MO_LEUL),
                         IA64_FP_REGISTER_LOAD_SINGLE);
        break;
    case IA64_OP_LDFD:
        ia64_gen_fr_load(op->destination, addr,
                         ctx->memory.mmu_idx,
                         ia64_data_memop(ctx, MO_LEUQ),
                         IA64_FP_REGISTER_LOAD_DOUBLE);
        break;
    case IA64_OP_LDF8:
        ia64_gen_fr_load(op->destination, addr,
                         ctx->memory.mmu_idx,
                         ia64_data_memop(ctx, MO_LEUQ),
                         IA64_FP_REGISTER_LOAD_SIGNIFICAND);
        break;
    case IA64_OP_LDF_FILL: {
        TCGv_i128 value = tcg_temp_new_i128();
        TCGv_i64 sig = tcg_temp_new_i64();
        TCGv_i64 se = tcg_temp_new_i64();

        tcg_gen_qemu_ld_i128(value, addr, ctx->memory.mmu_idx,
                             ia64_fp_spill_memop(ctx));
        tcg_gen_extr_i128_i64(sig, se, value);
        tcg_gen_andi_i64(se, se, IA64_FP_SPILL_EXP_SIGN_MASK);
        ia64_gen_fr_write(op->destination, sig, se);
        break;
    }
    case IA64_OP_LDFE:
        gen_helper_ldfe(tcg_env, tcg_constant_i32(op->destination), addr);
        break;
    default:
        g_assert_not_reached();
    }
}

static void ia64_gen_fp_load_advanced_fail_value(const Ia64Instruction *insn)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    if (insn->opcode == IA64_OP_LDF8) {
        ia64_gen_fr_mov_sig(op->destination, tcg_constant_i64(0));
    } else {
        ia64_gen_fr_write(op->destination, tcg_constant_i64(0),
                          tcg_constant_i64(0));
    }
}

static void ia64_gen_fp_load_base_update(const Ia64Instruction *insn,
                                         TCGv_i64 addr,
                                         TCGv_i64 increment,
                                         TCGv_i64 base_nat,
                                         TCGv_i64 increment_nat)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    if (insn->reg_base_update && op->base != 0) {
        ia64_gen_load_reg_base_update(insn, addr, increment, base_nat,
                                      increment_nat);
    } else if (insn->imm_base_update && op->base != 0) {
        tcg_gen_addi_i64(cpu_gr[op->base], addr, op->immediate);
    }
}

/* An ALAT hit of a check load leaves the value, but sets PSR.mfl or mfh. */
static void ia64_gen_fr_check_hit(uint8_t reg)
{
    tcg_gen_ori_i64(cpu_psr, cpu_psr, reg >= 32 ? IA64_PSR_MFH : IA64_PSR_MFL);
}

static void ia64_gen_fp_load(DisasContext *ctx, const Ia64Instruction *insn)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    const uint32_t size = ia64_fp_load_size(insn->opcode);
    TCGv_i64 addr = tcg_temp_new_i64();
    TCGv_i64 increment = NULL;
    TCGv_i64 base_nat = NULL;
    TCGv_i64 increment_nat = NULL;

    tcg_gen_mov_i64(addr, ia64_gr_src(op->base));
    ia64_gen_load_reg_base_update_inputs(insn, &increment, &base_nat,
                                         &increment_nat);

    if (insn->fp_load_check && ctx->memory.full_alat) {
        TCGv_i64 hit = tcg_temp_new_i64();
        TCGLabel *l_done = gen_new_label();

        ia64_gen_check_nat_access(insn, op->base, false);
        gen_helper_check_load_alat_fp_addr(hit, tcg_env,
                                           tcg_constant_i32(op->destination),
                                           addr, tcg_constant_i32(size),
                                           tcg_constant_i32(
                                               insn->fp_load_check_clear));
        tcg_gen_brcondi_i64(TCG_COND_NE, hit, 0, l_done);

        ia64_gen_check_alignment(insn, addr, size, false, false);
        ia64_gen_fp_load_value(ctx, insn, addr);
        if (!insn->fp_load_check_clear) {
            gen_helper_set_alat_fp(tcg_env, tcg_constant_i32(op->destination),
                                   addr, tcg_constant_i32(size));
        }

        gen_set_label(l_done);
        ia64_gen_fr_check_hit(op->destination);
        ia64_gen_fp_load_base_update(insn, addr, increment, base_nat,
                                     increment_nat);
        return;
    }

    if (insn->fp_load_speculative) {
        TCGLabel *l_fail = gen_new_label();
        TCGLabel *l_done = gen_new_label();

        if (op->base != 0) {
            TCGv_i64 addr_nat = ia64_gen_gr_nat_read(op->base);

            tcg_gen_brcondi_i64(TCG_COND_NE, addr_nat, 0, l_fail);
        }
        ia64_gen_sync_ip_for_helper(insn);
        ia64_gen_speculative_check(ctx, insn, addr, size, l_fail);

        ia64_gen_fp_load_value(ctx, insn, addr);
        if (insn->fp_load_advanced && ctx->memory.full_alat) {
            gen_helper_set_alat_fp(tcg_env, tcg_constant_i32(op->destination),
                                   addr, tcg_constant_i32(size));
        }
        tcg_gen_br(l_done);

        gen_set_label(l_fail);
        if (insn->fp_load_advanced && ctx->memory.full_alat) {
            gen_helper_invalidate_alat_fp_reg(
                tcg_env, tcg_constant_i32(op->destination));
        }
        ia64_gen_fr_set_nat(op->destination);

        gen_set_label(l_done);
        ia64_gen_fp_load_base_update(insn, addr, increment, base_nat,
                                     increment_nat);
        return;
    }

    ia64_gen_check_nat_access(insn, op->base, false);
    ia64_gen_check_alignment(insn, addr, size, false, false);
    if (insn->fp_load_advanced) {
        TCGv_i64 allowed = tcg_temp_new_i64();
        TCGLabel *l_fail = gen_new_label();
        TCGLabel *l_done = gen_new_label();

        gen_helper_advanced_load_allowed(allowed, tcg_env, addr);
        tcg_gen_brcondi_i64(TCG_COND_EQ, allowed, 0, l_fail);
        ia64_gen_fp_load_value(ctx, insn, addr);
        if (ctx->memory.full_alat) {
            gen_helper_set_alat_fp(tcg_env, tcg_constant_i32(op->destination),
                                   addr, tcg_constant_i32(size));
        }
        tcg_gen_br(l_done);

        gen_set_label(l_fail);
        if (ctx->memory.full_alat) {
            gen_helper_invalidate_alat_fp_reg(
                tcg_env, tcg_constant_i32(op->destination));
        }
        ia64_gen_fp_load_advanced_fail_value(insn);

        gen_set_label(l_done);
        ia64_gen_fp_load_base_update(insn, addr, increment, base_nat,
                                     increment_nat);
        return;
    }
    ia64_gen_fp_load_value(ctx, insn, addr);
    ia64_gen_fp_load_base_update(insn, addr, increment, base_nat,
                                 increment_nat);
}

static uint32_t ia64_fp_load_pair_size(Ia64Opcode opcode)
{
    switch (opcode) {
    case IA64_OP_LDFPS:
        return 8;
    case IA64_OP_LDFPD:
    case IA64_OP_LDFP8:
        return 16;
    default:
        g_assert_not_reached();
    }
}

static void ia64_gen_fp_load_pair_value(DisasContext *ctx,
                                        const Ia64Instruction *insn,
                                        TCGv_i64 addr)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    TCGv_i64 first = tcg_temp_new_i64();
    TCGv_i64 second = tcg_temp_new_i64();

    switch (insn->opcode) {
    case IA64_OP_LDFPS: {
        TCGv_i64 pair = tcg_temp_new_i64();

        tcg_gen_qemu_ld_i64(pair, addr, ctx->memory.mmu_idx,
                            ia64_data_memop(ctx, MO_UQ));
        if (ctx->memory.be_data) {
            tcg_gen_shri_i64(first, pair, 32);
            tcg_gen_ext32u_i64(second, pair);
        } else {
            tcg_gen_ext32u_i64(first, pair);
            tcg_gen_shri_i64(second, pair, 32);
        }
        ia64_gen_fr_mov_single(op->destination, first);
        ia64_gen_fr_mov_single(op->source, second);
        break;
    }
    case IA64_OP_LDFPD:
    case IA64_OP_LDFP8: {
        TCGv_i128 pair = tcg_temp_new_i128();

        tcg_gen_qemu_ld_i128(
            pair, addr, ctx->memory.mmu_idx,
            ia64_data_memop(ctx, MO_UO));
        if (ctx->memory.be_data) {
            tcg_gen_extr_i128_i64(second, first, pair);
        } else {
            tcg_gen_extr_i128_i64(first, second, pair);
        }
        if (insn->opcode == IA64_OP_LDFPD) {
            ia64_gen_fr_mov_double(op->destination, first);
            ia64_gen_fr_mov_double(op->source, second);
        } else {
            ia64_gen_fr_mov_sig(op->destination, first);
            ia64_gen_fr_mov_sig(op->source, second);
        }
        break;
    }
    default:
        g_assert_not_reached();
    }
}

static void ia64_gen_fp_load_pair_nat_set(const Ia64Instruction *insn)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    ia64_gen_fr_set_nat(op->destination);
    ia64_gen_fr_set_nat(op->source);
}

static void ia64_gen_fp_load_pair_advanced_fail_value(
    const Ia64Instruction *insn)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    if (insn->opcode == IA64_OP_LDFP8) {
        ia64_gen_fr_mov_sig(op->destination, tcg_constant_i64(0));
        ia64_gen_fr_mov_sig(op->source, tcg_constant_i64(0));
    } else {
        ia64_gen_fr_write(op->destination, tcg_constant_i64(0),
                          tcg_constant_i64(0));
        ia64_gen_fr_write(op->source, tcg_constant_i64(0),
                          tcg_constant_i64(0));
    }
}

static void ia64_gen_fp_load_pair_base_update(const Ia64Instruction *insn,
                                              TCGv_i64 addr)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    if (insn->imm_base_update && op->base != 0) {
        tcg_gen_addi_i64(cpu_gr[op->base], addr, op->immediate);
    }
}

static void ia64_gen_fp_load_pair(DisasContext *ctx,
                                  const Ia64Instruction *insn)
{
    const IA64MemoryOperands *op = &insn->operands.memory;
    const uint32_t size = ia64_fp_load_pair_size(insn->opcode);
    TCGv_i64 addr = tcg_temp_new_i64();

    tcg_gen_mov_i64(addr, ia64_gr_src(op->base));

    if (insn->fp_load_check && ctx->memory.full_alat) {
        TCGv_i64 hit = tcg_temp_new_i64();
        TCGLabel *l_done = gen_new_label();

        ia64_gen_check_nat_access(insn, op->base, false);
        gen_helper_check_load_alat_fp_addr(hit, tcg_env,
                                           tcg_constant_i32(op->destination),
                                           addr, tcg_constant_i32(size),
                                           tcg_constant_i32(
                                               insn->fp_load_check_clear));
        tcg_gen_brcondi_i64(TCG_COND_NE, hit, 0, l_done);

        ia64_gen_check_alignment(insn, addr, size, false, false);
        ia64_gen_fp_load_pair_value(ctx, insn, addr);
        if (!insn->fp_load_check_clear) {
            gen_helper_set_alat_fp(tcg_env, tcg_constant_i32(op->destination),
                                   addr, tcg_constant_i32(size));
        }

        gen_set_label(l_done);
        ia64_gen_fr_check_hit(op->destination);
        ia64_gen_fr_check_hit(op->source);
        ia64_gen_fp_load_pair_base_update(insn, addr);
        return;
    }

    if (insn->fp_load_speculative) {
        TCGLabel *l_fail = gen_new_label();
        TCGLabel *l_done = gen_new_label();

        if (op->base != 0) {
            TCGv_i64 addr_nat = ia64_gen_gr_nat_read(op->base);

            tcg_gen_brcondi_i64(TCG_COND_NE, addr_nat, 0, l_fail);
        }
        ia64_gen_sync_ip_for_helper(insn);
        ia64_gen_speculative_check(ctx, insn, addr, size, l_fail);

        ia64_gen_fp_load_pair_value(ctx, insn, addr);
        if (insn->fp_load_advanced && ctx->memory.full_alat) {
            gen_helper_set_alat_fp(tcg_env, tcg_constant_i32(op->destination),
                                   addr, tcg_constant_i32(size));
        }
        tcg_gen_br(l_done);

        gen_set_label(l_fail);
        if (insn->fp_load_advanced && ctx->memory.full_alat) {
            gen_helper_invalidate_alat_fp_reg(
                tcg_env, tcg_constant_i32(op->destination));
        }
        ia64_gen_fp_load_pair_nat_set(insn);

        gen_set_label(l_done);
        ia64_gen_fp_load_pair_base_update(insn, addr);
        return;
    }

    ia64_gen_check_nat_access(insn, op->base, false);
    ia64_gen_check_alignment(insn, addr, size, false, false);
    if (insn->fp_load_advanced) {
        TCGv_i64 allowed = tcg_temp_new_i64();
        TCGLabel *l_fail = gen_new_label();
        TCGLabel *l_done = gen_new_label();

        gen_helper_advanced_load_allowed(allowed, tcg_env, addr);
        tcg_gen_brcondi_i64(TCG_COND_EQ, allowed, 0, l_fail);
        ia64_gen_fp_load_pair_value(ctx, insn, addr);
        if (ctx->memory.full_alat) {
            gen_helper_set_alat_fp(tcg_env, tcg_constant_i32(op->destination),
                                   addr, tcg_constant_i32(size));
        }
        tcg_gen_br(l_done);

        gen_set_label(l_fail);
        if (ctx->memory.full_alat) {
            gen_helper_invalidate_alat_fp_reg(
                tcg_env, tcg_constant_i32(op->destination));
        }
        ia64_gen_fp_load_pair_advanced_fail_value(insn);

        gen_set_label(l_done);
        ia64_gen_fp_load_pair_base_update(insn, addr);
        return;
    }
    ia64_gen_fp_load_pair_value(ctx, insn, addr);
    ia64_gen_fp_load_pair_base_update(insn, addr);
}

IA64GenResult ia64_gen_memory(DisasContext *ctx,
                              const Ia64Instruction *insn,
                              TCGLabel *skip, bool record_iipa,
                              bool track_psr_suppression)
{
    const IA64MemoryOperands *op = &insn->operands.memory;

    switch (insn->opcode) {
    case IA64_OP_LFETCH:
    case IA64_OP_LFETCH_FAULT:
        ia64_gen_lfetch(insn);
        break;
    case IA64_OP_LD1:
    case IA64_OP_LD2:
    case IA64_OP_LD4:
    case IA64_OP_LD8:
        ia64_gen_integer_load(ctx, insn, IA64_INTEGER_LOAD_NORMAL);
        break;
    case IA64_OP_LD1S:
    case IA64_OP_LD2S:
    case IA64_OP_LD4S:
    case IA64_OP_LD8S:
        ia64_gen_speculative_load(ctx, insn, false);
        break;
    case IA64_OP_LD1A:
    case IA64_OP_LD2A:
    case IA64_OP_LD4A:
    case IA64_OP_LD8A:
        ia64_gen_integer_load(ctx, insn, IA64_INTEGER_LOAD_ADVANCED);
        break;
    case IA64_OP_LD1SA:
    case IA64_OP_LD2SA:
    case IA64_OP_LD4SA:
    case IA64_OP_LD8SA:
        ia64_gen_speculative_load(ctx, insn, true);
        break;
    case IA64_OP_LD8FILL:
        ia64_gen_integer_load(ctx, insn, IA64_INTEGER_LOAD_FILL);
        break;
    case IA64_OP_LD1C_CLR:
    case IA64_OP_LD2C_CLR:
    case IA64_OP_LD4C_CLR:
    case IA64_OP_LD8C_CLR:
    case IA64_OP_LD1C_NC:
    case IA64_OP_LD2C_NC:
    case IA64_OP_LD4C_NC:
    case IA64_OP_LD8C_NC:
        ia64_gen_integer_load(ctx, insn, IA64_INTEGER_LOAD_CHECK);
        break;
    case IA64_OP_LD16:
        {
            TCGv_i128 pair = tcg_temp_new_i128();
            TCGv_i64 high = tcg_temp_new_i64();
            TCGv_i64 low = op->destination != 0 ? cpu_gr[op->destination] :
                           tcg_temp_new_i64();

            ia64_gen_check_nat_access(insn, op->base, false);
            ia64_gen_check_alignment(insn, ia64_gr_src(op->base), 16, true,
                                     false);
            ia64_gen_sync_ip_for_helper(insn);
            gen_helper_check_montecito_16byte_access(
                tcg_env, ia64_gr_src(op->base), tcg_constant_i32(0));
            tcg_gen_qemu_ld_i128(
                pair, ia64_gr_src(op->base), ctx->memory.mmu_idx,
                ia64_data_memop(ctx, MO_UO));
            if (ctx->memory.be_data) {
                tcg_gen_extr_i128_i64(high, low, pair);
            } else {
                tcg_gen_extr_i128_i64(low, high, pair);
            }
            ia64_gen_memory_acquire(insn);
            if (op->destination != 0) {
                ia64_gen_gr_nat_clear(op->destination);
            }
            gen_helper_write_ar(tcg_env, tcg_constant_i32(25), high);
        }
        break;
    case IA64_OP_ST16:
        {
            TCGv_i128 pair = tcg_temp_new_i128();
            TCGv_i64 high = tcg_temp_new_i64();

            ia64_gen_check_nat_access(insn, op->base, true);
            ia64_gen_check_nat_access(insn, op->source, true);
            ia64_gen_check_alignment(insn, ia64_gr_src(op->base), 16, true,
                                     true);
            ia64_gen_sync_ip_for_helper(insn);
            gen_helper_check_montecito_16byte_access(
                tcg_env, ia64_gr_src(op->base), tcg_constant_i32(1));
            ia64_gen_memory_release(insn);
            gen_helper_read_ar(high, tcg_env, tcg_constant_i32(25));
            if (ctx->memory.be_data) {
                tcg_gen_concat_i64_i128(pair, high,
                                        ia64_gr_src(op->source));
            } else {
                tcg_gen_concat_i64_i128(pair, ia64_gr_src(op->source),
                                        high);
            }
            tcg_gen_qemu_st_i128(
                pair, ia64_gr_src(op->base), ctx->memory.mmu_idx,
                ia64_data_memop(ctx, MO_UO));
            ia64_gen_invalidate_alat_store(ctx, ia64_gr_src(op->base), 16);
        }
        break;
    case IA64_OP_ST1:
    case IA64_OP_ST2:
    case IA64_OP_ST4:
    case IA64_OP_ST8:
    case IA64_OP_ST1REL:
    case IA64_OP_ST2REL:
    case IA64_OP_ST4REL:
    case IA64_OP_ST8REL:
    case IA64_OP_ST8SPILL: {
        IA64MemoryPlan plan = ia64_memory_plan(ctx, insn, false);
        bool spill = insn->opcode == IA64_OP_ST8SPILL;
        TCGv_i64 value = tcg_temp_new_i64();

        ia64_gen_check_nat_access(insn, op->base, true);
        if (!spill) {
            ia64_gen_check_nat_access(insn, op->source, true);
        }
        tcg_gen_mov_i64(value, ia64_gr_src(op->source));
        ia64_gen_check_alignment(insn, plan.address, plan.size,
                                 false, true);
        ia64_gen_memory_release(insn);
        ia64_gen_idle_store(ctx, plan.address, value, plan.memop);
        tcg_gen_qemu_st_i64(value, plan.address, ctx->memory.mmu_idx,
                            plan.memop);
        if (ia64_sttrace_enabled()) {
            gen_helper_ia64_st_trace(tcg_env, plan.address);
        }
        ia64_gen_invalidate_alat_store(ctx, plan.address, plan.size);
        if (spill) {
            ia64_gen_st_spill_unat(op->source, plan.address);
        }
        if (insn->imm_base_update && op->base != 0) {
            tcg_gen_addi_i64(cpu_gr[op->base], plan.address, op->immediate);
        }
        break;
    }
    case IA64_OP_LDFD:
    case IA64_OP_LDFS:
    case IA64_OP_LDF_FILL:
    case IA64_OP_LDF8:
    case IA64_OP_LDFE:
        ia64_gen_fp_load(ctx, insn);
        break;
    case IA64_OP_LDFP8:
    case IA64_OP_LDFPD:
    case IA64_OP_LDFPS:
        ia64_gen_fp_load_pair(ctx, insn);
        break;
    case IA64_OP_STFD: {
        TCGv_i64 value = tcg_temp_new_i64();

        ia64_gen_check_nat_access(insn, op->base, true);
        ia64_gen_check_fr_nat_consumption(insn, op->source, IA64_ISR_W);
        ia64_gen_check_alignment(insn, ia64_gr_src(op->base), 8, false,
                                 true);
        gen_helper_fr_to_binary64(value, ia64_gen_fr_sig_read(op->source),
                                  ia64_gen_fr_se_read(op->source));
        tcg_gen_qemu_st_i64(value, ia64_gr_src(op->base), ctx->memory.mmu_idx,
                            ia64_data_memop(ctx, MO_LEUQ));
        ia64_gen_invalidate_alat_store(ctx, ia64_gr_src(op->base), 8);
        if (insn->imm_base_update && op->base != 0) {
            tcg_gen_addi_i64(cpu_gr[op->base], cpu_gr[op->base], op->immediate);
        }
        break;
    }
    case IA64_OP_STFS: {
        TCGv_i64 value = tcg_temp_new_i64();

        ia64_gen_check_nat_access(insn, op->base, true);
        ia64_gen_check_fr_nat_consumption(insn, op->source, IA64_ISR_W);
        ia64_gen_check_alignment(insn, ia64_gr_src(op->base), 4, false,
                                 true);
        gen_helper_fr_to_binary32(value, ia64_gen_fr_sig_read(op->source),
                                  ia64_gen_fr_se_read(op->source));
        tcg_gen_qemu_st_i64(value, ia64_gr_src(op->base), ctx->memory.mmu_idx,
                            ia64_data_memop(ctx, MO_LEUL));
        ia64_gen_invalidate_alat_store(ctx, ia64_gr_src(op->base), 4);
        if (insn->imm_base_update && op->base != 0) {
            tcg_gen_addi_i64(cpu_gr[op->base], cpu_gr[op->base], op->immediate);
        }
        break;
    }
    case IA64_OP_STF_SPILL: {
        TCGv_i128 value = tcg_temp_new_i128();

        ia64_gen_check_nat_access(insn, op->base, true);
        ia64_gen_check_alignment(insn, ia64_gr_src(op->base), 16, false,
                                 true);
        tcg_gen_concat_i64_i128(value, ia64_gen_fr_sig_read(op->source),
                                ia64_gen_fr_se_read(op->source));
        tcg_gen_qemu_st_i128(value, ia64_gr_src(op->base), ctx->memory.mmu_idx,
                             ia64_fp_spill_memop(ctx));
        ia64_gen_invalidate_alat_store(ctx, ia64_gr_src(op->base), 16);
        if (insn->imm_base_update && op->base != 0) {
            tcg_gen_addi_i64(cpu_gr[op->base], cpu_gr[op->base], op->immediate);
        }
        break;
    }
    case IA64_OP_STF8:
        ia64_gen_check_nat_access(insn, op->base, true);
        ia64_gen_check_fr_nat_consumption(insn, op->source, IA64_ISR_W);
        ia64_gen_check_alignment(insn, ia64_gr_src(op->base), 8, false,
                                 true);
        tcg_gen_qemu_st_i64(ia64_gen_fr_sig_read(op->source),
                            ia64_gr_src(op->base), ctx->memory.mmu_idx,
                            ia64_data_memop(ctx, MO_LEUQ));
        ia64_gen_invalidate_alat_store(ctx, ia64_gr_src(op->base), 8);
        if (insn->imm_base_update && op->base != 0) {
            tcg_gen_addi_i64(cpu_gr[op->base], cpu_gr[op->base], op->immediate);
        }
        break;
    case IA64_OP_STFE:
        ia64_gen_check_nat_access(insn, op->base, true);
        ia64_gen_check_fr_nat_consumption(insn, op->source, IA64_ISR_W);
        ia64_gen_check_alignment(insn, ia64_gr_src(op->base), 16, false,
                                 true);
        gen_helper_stfe(tcg_env, ia64_gr_src(op->base),
                        tcg_constant_i32(op->source));
        ia64_gen_invalidate_alat_store(ctx, ia64_gr_src(op->base), 10);
        if (insn->imm_base_update && op->base != 0) {
            tcg_gen_addi_i64(cpu_gr[op->base], cpu_gr[op->base], op->immediate);
        }
        break;
    case IA64_OP_XCHG1:
    case IA64_OP_XCHG2:
    case IA64_OP_XCHG4:
    case IA64_OP_XCHG8: {
        IA64MemoryPlan plan = ia64_memory_plan(ctx, insn, false);
        TCGv_i64 value = tcg_temp_new_i64();

        ia64_gen_check_nat_semaphore(insn, op->base, IA64_NAT_ACCESS);
        ia64_gen_check_nat_semaphore(insn, op->source, IA64_NAT_ACCESS);
        tcg_gen_mov_i64(value, ia64_gr_src(op->source));
        ia64_gen_check_alignment_access(insn, plan.address, plan.size, true,
                                        IA64_ISR_R | IA64_ISR_W);
        ia64_gen_sync_ip_for_helper(insn);
        gen_helper_check_semaphore_access(tcg_env, plan.address);
        ia64_gen_memory_release(insn);
        tcg_gen_atomic_xchg_i64(cpu_gr[op->destination], plan.address, value,
                                ctx->memory.mmu_idx, plan.memop);
        ia64_gen_memory_acquire(insn);
        ia64_gen_gr_nat_clear(op->destination);
        ia64_gen_invalidate_alat_store(ctx, plan.address, plan.size);
        break;
    }
    case IA64_OP_CMPXCHG1:
    case IA64_OP_CMPXCHG2:
    case IA64_OP_CMPXCHG4:
    case IA64_OP_CMPXCHG8: {
        IA64MemoryPlan plan = ia64_memory_plan(ctx, insn, false);
        TCGv_i64 value = tcg_temp_new_i64();
        TCGv_i64 ccv = tcg_temp_new_i64();

        ia64_gen_check_nat_semaphore(insn, op->base, IA64_NAT_ACCESS);
        ia64_gen_check_nat_semaphore(insn, op->source, IA64_NAT_ACCESS);
        tcg_gen_mov_i64(value, ia64_gr_src(op->source));
        ia64_gen_check_alignment_access(insn, plan.address, plan.size, true,
                                        IA64_ISR_R | IA64_ISR_W);
        ia64_gen_sync_ip_for_helper(insn);
        gen_helper_check_semaphore_access(tcg_env, plan.address);
        ia64_gen_read_simple_ar(ccv, 32);
        ia64_gen_memory_release(insn);
        if (ctx->memory.full_alat) {
            gen_helper_cmpxchg(cpu_gr[op->destination], tcg_env, plan.address,
                               ccv, value, tcg_constant_i32(plan.size));
        } else {
            ia64_gen_cmpxchg(ctx, insn, cpu_gr[op->destination], &plan, ccv,
                             value);
        }
        ia64_gen_memory_acquire(insn);
        ia64_gen_gr_nat_clear(op->destination);
        break;
    }
    case IA64_OP_CMP8XCHG16: {
        TCGv_i64 ccv = tcg_temp_new_i64();
        TCGv_i64 csd = tcg_temp_new_i64();

        ia64_gen_check_nat_semaphore(insn, op->base, IA64_NAT_ACCESS);
        ia64_gen_check_nat_semaphore(insn, op->source, IA64_NAT_ACCESS);
        ia64_gen_check_alignment_access(insn, ia64_gr_src(op->base), 8, true,
                                        IA64_ISR_R | IA64_ISR_W);
        ia64_gen_sync_ip_for_helper(insn);
        gen_helper_check_semaphore_access(tcg_env, ia64_gr_src(op->base));
        ia64_gen_read_simple_ar(ccv, 32);
        gen_helper_read_ar(csd, tcg_env, tcg_constant_i32(25));
        ia64_gen_memory_release(insn);
        ia64_gen_read_release(insn);
        gen_helper_cmp8xchg16(cpu_gr[op->destination], tcg_env,
                              ia64_gr_src(op->base), ccv,
                              ia64_gr_src(op->source), csd);
        ia64_gen_memory_acquire(insn);
        ia64_gen_gr_nat_clear(op->destination);
        break;
    }
    case IA64_OP_FETCHADD4:
    case IA64_OP_FETCHADD8: {
        IA64MemoryPlan plan = ia64_memory_plan(ctx, insn, false);
        TCGv_i64 addend = op->immediate ?
                           tcg_constant_i64(op->immediate) :
                           ia64_gr_src(op->source);
        TCGv_i64 value = tcg_temp_new_i64();

        ia64_gen_check_nat_semaphore(insn, op->base, IA64_NAT_ACCESS);
        if (!op->immediate) {
            ia64_gen_check_nat_semaphore(insn, op->source, IA64_NAT_ACCESS);
        }
        tcg_gen_mov_i64(value, addend);
        ia64_gen_check_alignment_access(insn, plan.address, plan.size, true,
                                        IA64_ISR_R | IA64_ISR_W);
        ia64_gen_sync_ip_for_helper(insn);
        gen_helper_check_semaphore_access(tcg_env, plan.address);
        ia64_gen_memory_release(insn);
        tcg_gen_atomic_fetch_add_i64(cpu_gr[op->destination], plan.address,
                                     value, ctx->memory.mmu_idx, plan.memop);
        ia64_gen_memory_acquire(insn);
        ia64_gen_gr_nat_clear(op->destination);
        ia64_gen_invalidate_alat_store(ctx, plan.address, plan.size);
        break;
    }
    case IA64_OP_CHK_S:
        if (!insn->check_fp) {
            TCGv_i64 failed = ia64_gen_gr_nat_read(op->source);

            /* The branch is taken only with a GR NaT set. */
            ctx->memory.nat_set_at_exit = true;
            ia64_gen_check_branch(ctx, failed, insn->address + op->immediate,
                                  insn->address, record_iipa,
                                  track_psr_suppression);
            ctx->memory.nat_set_at_exit = false;
        } else {
            ia64_gen_check_branch(ctx, ia64_gen_fr_nat_read(op->source),
                                  insn->address + op->immediate, insn->address,
                                  record_iipa,
                                  track_psr_suppression);
        }
        break;
    case IA64_OP_CHK_A:
    case IA64_OP_CHK_A_CLR:
        if (!ctx->memory.full_alat && insn->unit == IA64_UNIT_M) {
            ia64_gen_goto_completed(ctx, insn->address + op->immediate,
                                    insn->address, record_iipa,
                                    track_psr_suppression);
            if (skip == NULL) {
                return IA64_GEN_NORETURN;
            }
        } else if (!insn->check_fp && insn->unit == IA64_UNIT_M) {
            const bool clear = insn->opcode == IA64_OP_CHK_A_CLR;
            TCGv_i64 hit = tcg_temp_new_i64();
            TCGv_i64 failed = tcg_temp_new_i64();

            gen_helper_check_load_alat(hit, tcg_env,
                                       tcg_constant_i32(op->source),
                                       tcg_constant_i32(clear));
            tcg_gen_xori_i64(failed, hit, 1);
            ia64_gen_check_branch(ctx, failed, insn->address + op->immediate,
                                  insn->address, record_iipa,
                                  track_psr_suppression);
        } else if (insn->check_fp && insn->unit == IA64_UNIT_M) {
            const bool clear = insn->opcode == IA64_OP_CHK_A_CLR;
            TCGv_i64 hit = tcg_temp_new_i64();
            TCGv_i64 failed = tcg_temp_new_i64();

            gen_helper_check_load_alat_fp(hit, tcg_env,
                                          tcg_constant_i32(op->source),
                                          tcg_constant_i32(clear));
            tcg_gen_xori_i64(failed, hit, 1);
            ia64_gen_check_branch(ctx, failed, insn->address + op->immediate,
                                  insn->address, record_iipa,
                                  track_psr_suppression);
        }
        break;
    case IA64_OP_PROBE_R:
    case IA64_OP_PROBE_W:
    case IA64_OP_PROBE_RW: {
        /*
         * probe.rw exists only in the faulting form (M40), so the
         * read/write query never reaches the non-faulting helper below.
         */
        const bool write_probe = insn->opcode == IA64_OP_PROBE_W ||
                                 insn->opcode == IA64_OP_PROBE_RW;
        const bool rw_probe = insn->opcode == IA64_OP_PROBE_RW;
        TCGv_i64 access_level = insn->probe_imm ?
                                tcg_constant_i64(op->immediate & 3) :
                                ia64_gr_src(op->source);
        TCGv_i64 result = tcg_temp_new_i64();
        uint64_t isr_access =
            insn->opcode == IA64_OP_PROBE_R ? IA64_ISR_R :
            insn->opcode == IA64_OP_PROBE_W ? IA64_ISR_W :
                                              IA64_ISR_R | IA64_ISR_W;
        if (!insn->probe_imm) {
            ia64_gen_check_nat_consumption(insn, op->source,
                                           isr_access | 2,
                                           IA64_NAT_NON_ACCESS);
        }
        ia64_gen_check_nat_consumption(
            insn, op->base,
            isr_access | (insn->probe_fault ? 5 : 2),
            IA64_NAT_NON_ACCESS);
        if (insn->probe_fault) {
            ia64_gen_sync_ip_for_helper(insn);
            gen_helper_probe_fault(tcg_env, ia64_gr_src(op->base),
                                   tcg_constant_i32(write_probe),
                                   tcg_constant_i32(rw_probe),
                                   access_level);
            break;
        }
        ia64_gen_sync_ip_for_helper(insn);
        gen_helper_probe(result, tcg_env, ia64_gr_src(op->base),
                         tcg_constant_i32(write_probe), access_level);
        if (op->destination != 0) {
            ia64_gen_gr_write_nat_clear(op->destination, result);
        }
        break;
    }
    case IA64_OP_FC:
        ia64_gen_check_nat_consumption(insn, op->base, IA64_ISR_R | 1,
                                       IA64_NAT_NON_ACCESS);
        ia64_gen_sync_ip_for_helper(insn);
        gen_helper_fc(tcg_env, ia64_gr_src(op->base));
        break;
    case IA64_OP_INVALA:
        if (ctx->memory.full_alat) {
            gen_helper_invala(tcg_env);
        }
        break;
    case IA64_OP_INVALAT:
        if (!ctx->memory.full_alat) {
            break;
        } else if (insn->check_fp) {
            gen_helper_invalidate_alat_fp_reg(
                tcg_env, tcg_constant_i32(op->destination));
        } else {
            gen_helper_invalidate_alat_reg(tcg_env,
                                           tcg_constant_i32(op->destination));
        }
        break;
    default:
        return IA64_GEN_UNHANDLED;
    }
    return IA64_GEN_CONTINUE;
}
