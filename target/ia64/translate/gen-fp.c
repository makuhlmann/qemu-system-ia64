/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 floating-point instruction generation.
 */

#include "qemu/osdep.h"

#include "exec/helper-proto.h"
#include "exec/helper-gen.h"
#include "tcg/tcg-op.h"

#include "target/ia64/fpreg.h"
#include "target/ia64/translate/translate.h"

static TCGv_i32 ia64_fp_context(const Ia64Instruction *insn)
{
    const IA64FloatingOperands *op = &insn->operands.floating;

    return tcg_constant_i32(IA64_FP_CONTEXT(op->status_field, op->precision));
}

/* Not 0 when one of count source registers holds NaTVal. */
static TCGv_i64 ia64_gen_fr_nat_any(const uint8_t *regs, unsigned count)
{
    TCGv_i64 nat = ia64_gen_fr_nat_read(regs[0]);

    for (unsigned i = 1; i < count; i++) {
        TCGv_i64 any = tcg_temp_new_i64();

        tcg_gen_or_i64(any, nat, ia64_gen_fr_nat_read(regs[i]));
        nat = any;
    }
    return nat;
}

static void ia64_gen_fr_mov_sig_nat(uint8_t reg, TCGv_i64 sig, TCGv_i64 nat)
{
    ia64_gen_fr_write_nat(reg, sig, tcg_constant_i64(IA64_FP_REG_INTEGER_EXP),
                          nat);
}

/* The register format is not looked at: only the significands count. */
static void ia64_gen_xma(const Ia64Instruction *insn, uint32_t mode)
{
    const IA64FloatingOperands *op = &insn->operands.floating;
    const uint8_t regs[] = { op->source2, op->auxiliary1, op->source1 };
    TCGv_i64 low = tcg_temp_new_i64();
    TCGv_i64 high = tcg_temp_new_i64();
    TCGv_i64 left = ia64_gen_fr_sig_read(op->source2);
    TCGv_i64 right = ia64_gen_fr_sig_read(op->auxiliary1);

    if (mode == 0) {
        tcg_gen_mul_i64(low, left, right);
        tcg_gen_add_i64(low, low, ia64_gen_fr_sig_read(op->source1));
    } else {
        if (mode == 1) {
            tcg_gen_muls2_i64(low, high, left, right);
        } else {
            tcg_gen_mulu2_i64(low, high, left, right);
        }
        if (mode != 3) {
            tcg_gen_add2_i64(low, high, low, high,
                             ia64_gen_fr_sig_read(op->source1),
                             tcg_constant_i64(0));
        }
    }
    ia64_gen_fr_mov_sig_nat(op->destination, mode == 0 ? low : high,
                            ia64_gen_fr_nat_any(regs, mode == 3 ? 2 : 3));
}

static void ia64_gen_flogical(const Ia64Instruction *insn,
                              void (*gen)(TCGv_i64, TCGv_i64, TCGv_i64))
{
    const IA64FloatingOperands *op = &insn->operands.floating;
    const uint8_t regs[] = { op->source1, op->source2 };
    TCGv_i64 sig = tcg_temp_new_i64();

    gen(sig, ia64_gen_fr_sig_read(op->source1),
        ia64_gen_fr_sig_read(op->source2));
    ia64_gen_fr_mov_sig_nat(op->destination, sig, ia64_gen_fr_nat_any(regs, 2));
}

static void ia64_gen_fselect(const Ia64Instruction *insn)
{
    const IA64FloatingOperands *op = &insn->operands.floating;
    const uint8_t regs[] = { op->source1, op->source2, op->auxiliary1 };
    TCGv_i64 sig = tcg_temp_new_i64();
    TCGv_i64 other = tcg_temp_new_i64();
    TCGv_i64 mask = ia64_gen_fr_sig_read(op->source1);

    tcg_gen_and_i64(sig, ia64_gen_fr_sig_read(op->source2), mask);
    tcg_gen_andc_i64(other, ia64_gen_fr_sig_read(op->auxiliary1), mask);
    tcg_gen_or_i64(sig, sig, other);
    ia64_gen_fr_mov_sig_nat(op->destination, sig, ia64_gen_fr_nat_any(regs, 3));
}

static void ia64_gen_fmov(uint8_t dst, uint8_t src)
{
    ia64_gen_fr_write(dst, ia64_gen_fr_sig_read(src),
                      ia64_gen_fr_se_read(src));
}

/* fmerge.s, .ns and .se take these bits of the first source's sign:exponent. */
static void ia64_gen_fmerge(const Ia64Instruction *insn, uint64_t from_first,
                            bool negate)
{
    const IA64FloatingOperands *op = &insn->operands.floating;
    const uint8_t regs[] = { op->source1, op->source2 };
    TCGv_i64 first = tcg_temp_new_i64();
    TCGv_i64 se = tcg_temp_new_i64();

    if (op->source1 == op->source2 && !negate) {
        ia64_gen_fmov(op->destination, op->source1);
        return;
    }
    tcg_gen_xori_i64(first, ia64_gen_fr_se_read(op->source1),
                     negate ? IA64_FP_SPILL_SIGN : 0);
    tcg_gen_andi_i64(first, first, from_first);
    tcg_gen_andi_i64(se, ia64_gen_fr_se_read(op->source2), ~from_first);
    tcg_gen_or_i64(se, se, first);
    ia64_gen_fr_write_nat(op->destination, ia64_gen_fr_sig_read(op->source2),
                          se, ia64_gen_fr_nat_any(regs, 2));
}

static void ia64_gen_fclass(const Ia64Instruction *insn)
{
    const IA64FloatingOperands *op = &insn->operands.floating;
    TCGv_i64 preds = tcg_temp_new_i64();

    gen_helper_fclass(preds, ia64_gen_fr_sig_read(op->source1),
                      ia64_gen_fr_se_read(op->source1),
                      tcg_constant_i32(op->immediate));
    if (op->auxiliary1 != 0) {
        tcg_gen_andi_i64(cpu_pr[op->auxiliary1], preds, 1);
    }
    if (op->auxiliary2 != 0) {
        tcg_gen_shri_i64(cpu_pr[op->auxiliary2], preds, 1);
    }
}

IA64GenResult ia64_gen_fp(DisasContext *ctx,
                          const Ia64Instruction *insn)
{
    const IA64FloatingOperands *op = &insn->operands.floating;

    switch (insn->opcode) {
    case IA64_OP_FADD:
        gen_helper_fadd(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FSUB:
        gen_helper_fsub(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FMPY:
        gen_helper_fmpy(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FMA:
        gen_helper_fma4(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(op->auxiliary1),
                        ia64_fp_context(insn));
        break;
    case IA64_OP_XMA_L:
        ia64_gen_xma(insn, 0);
        break;
    case IA64_OP_XMA_H:
        ia64_gen_xma(insn, 1);
        break;
    case IA64_OP_XMA_HU:
        ia64_gen_xma(insn, 2);
        break;
    case IA64_OP_XMPY_HU:
        ia64_gen_xma(insn, 3);
        break;
    case IA64_OP_FMIN:
        gen_helper_fmin(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FMAX:
        gen_helper_fmax(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FAMIN:
        gen_helper_famin(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FAMAX:
        gen_helper_famax(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FRCPA:
        gen_helper_frcpa(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->auxiliary1),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FPRCPA:
        gen_helper_fprcpa(tcg_env, tcg_constant_i32(op->destination),
                          tcg_constant_i32(op->auxiliary2),
                          tcg_constant_i32(op->source1),
                          tcg_constant_i32(op->source2),
                          ia64_fp_context(insn));
        break;
    case IA64_OP_FCMP:
        gen_helper_fcmp(tcg_env,
                        tcg_constant_i32(op->auxiliary1),
                        tcg_constant_i32(op->auxiliary2),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(op->immediate), ia64_fp_context(insn));
        break;
    case IA64_OP_FMS:
        gen_helper_fms(tcg_env, tcg_constant_i32(op->destination),
                       tcg_constant_i32(op->source1),
                       tcg_constant_i32(op->source2),
                       tcg_constant_i32(op->auxiliary1), ia64_fp_context(insn));
        break;
    case IA64_OP_FNMA:
        gen_helper_fnma4(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2),
                         tcg_constant_i32(op->auxiliary1),
                         ia64_fp_context(insn));
        break;
    case IA64_OP_FSELECT:
        ia64_gen_fselect(insn);
        break;
    case IA64_OP_FNORM:
        gen_helper_fnorm(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2), ia64_fp_context(insn));
        break;
    case IA64_OP_FPRSQRTA:
        gen_helper_fprsqrta(tcg_env, tcg_constant_i32(op->destination),
                            tcg_constant_i32(op->auxiliary2),
                            tcg_constant_i32(op->source2),
                            ia64_fp_context(insn));
        break;
    case IA64_OP_FRSQRTA:
        gen_helper_frsqrta(tcg_env, tcg_constant_i32(op->destination),
                           tcg_constant_i32(op->auxiliary2),
                           tcg_constant_i32(op->source2),
                           ia64_fp_context(insn));
        break;
    case IA64_OP_FPACK:
        gen_helper_fpack(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2));
        break;
    case IA64_OP_FAND:
        ia64_gen_flogical(insn, tcg_gen_and_i64);
        break;
    case IA64_OP_FANDCM:
        ia64_gen_flogical(insn, tcg_gen_andc_i64);
        break;
    case IA64_OP_FOR:
        ia64_gen_flogical(insn, tcg_gen_or_i64);
        break;
    case IA64_OP_FXOR:
        ia64_gen_flogical(insn, tcg_gen_xor_i64);
        break;
    case IA64_OP_FSWAP:
        gen_helper_fswap(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2),
                         tcg_constant_i32(0));
        break;
    case IA64_OP_FSWAP_NL:
        gen_helper_fswap(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2),
                         tcg_constant_i32(1));
        break;
    case IA64_OP_FSWAP_NR:
        gen_helper_fswap(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2),
                         tcg_constant_i32(2));
        break;
    case IA64_OP_FMIX_LR:
        gen_helper_fmix(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(0));
        break;
    case IA64_OP_FMIX_R:
        gen_helper_fmix(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(1));
        break;
    case IA64_OP_FMIX_L:
        gen_helper_fmix(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(2));
        break;
    case IA64_OP_FSXT_R:
        gen_helper_fsxt(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(0));
        break;
    case IA64_OP_FSXT_L:
        gen_helper_fsxt(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(1));
        break;
    case IA64_OP_FPMERGE:
        gen_helper_fpmerge(tcg_env, tcg_constant_i32(op->destination),
                           tcg_constant_i32(op->source1),
                           tcg_constant_i32(op->source2),
                           tcg_constant_i32(0));
        break;
    case IA64_OP_FPMERGE_S:
        gen_helper_fpmerge(tcg_env, tcg_constant_i32(op->destination),
                           tcg_constant_i32(op->source1),
                           tcg_constant_i32(op->source2),
                           tcg_constant_i32(1));
        break;
    case IA64_OP_FPMERGE_SE:
        gen_helper_fpmerge(tcg_env, tcg_constant_i32(op->destination),
                           tcg_constant_i32(op->source1),
                           tcg_constant_i32(op->source2),
                           tcg_constant_i32(2));
        break;
    case IA64_OP_FPMIN:
        gen_helper_fpminmax(tcg_env, tcg_constant_i32(op->destination),
                            tcg_constant_i32(op->source1),
                            tcg_constant_i32(op->source2),
                            tcg_constant_i32(0),
                            tcg_constant_i32(0),
                            ia64_fp_context(insn));
        break;
    case IA64_OP_FPMAX:
        gen_helper_fpminmax(tcg_env, tcg_constant_i32(op->destination),
                            tcg_constant_i32(op->source1),
                            tcg_constant_i32(op->source2),
                            tcg_constant_i32(1),
                            tcg_constant_i32(0),
                            ia64_fp_context(insn));
        break;
    case IA64_OP_FPAMIN:
        gen_helper_fpminmax(tcg_env, tcg_constant_i32(op->destination),
                            tcg_constant_i32(op->source1),
                            tcg_constant_i32(op->source2),
                            tcg_constant_i32(0),
                            tcg_constant_i32(1),
                            ia64_fp_context(insn));
        break;
    case IA64_OP_FPAMAX:
        gen_helper_fpminmax(tcg_env, tcg_constant_i32(op->destination),
                            tcg_constant_i32(op->source1),
                            tcg_constant_i32(op->source2),
                            tcg_constant_i32(1),
                            tcg_constant_i32(1),
                            ia64_fp_context(insn));
        break;
    case IA64_OP_FPCMP:
        gen_helper_fpcmp(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->source2),
                         tcg_constant_i32(op->immediate),
                         ia64_fp_context(insn));
        break;
    case IA64_OP_FPCVT:
        gen_helper_fpcvt(tcg_env, tcg_constant_i32(op->destination),
                         tcg_constant_i32(op->source1),
                         tcg_constant_i32(op->immediate & 1),
                         tcg_constant_i32((op->immediate >> 1) & 1),
                         ia64_fp_context(insn));
        break;
    case IA64_OP_FPMA:
        gen_helper_fpma(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(op->auxiliary1),
                        tcg_constant_i32(0),
                        ia64_fp_context(insn));
        break;
    case IA64_OP_FPMS:
        gen_helper_fpma(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(op->auxiliary1),
                        tcg_constant_i32(1),
                        ia64_fp_context(insn));
        break;
    case IA64_OP_FPNMA:
        gen_helper_fpma(tcg_env, tcg_constant_i32(op->destination),
                        tcg_constant_i32(op->source1),
                        tcg_constant_i32(op->source2),
                        tcg_constant_i32(op->auxiliary1),
                        tcg_constant_i32(2),
                        ia64_fp_context(insn));
        break;
    case IA64_OP_FMOV:
        ia64_gen_fmov(op->destination, op->source1);
        break;
    case IA64_OP_FCVT_XF: {
        TCGv_i128 value = tcg_temp_new_i128();
        TCGv_i64 sig = tcg_temp_new_i64();
        TCGv_i64 se = tcg_temp_new_i64();

        gen_helper_fcvt_xf(value, ia64_gen_fr_sig_read(op->source1));
        tcg_gen_extr_i128_i64(sig, se, value);
        ia64_gen_fr_write_nat(op->destination, sig, se,
                              ia64_gen_fr_nat_read(op->source1));
        break;
    }
    case IA64_OP_FCVT_FX:
    case IA64_OP_FCVT_FXU:
        gen_helper_fcvt_fx(tcg_env, tcg_constant_i32(op->destination),
                           tcg_constant_i32(op->source1),
                           tcg_constant_i32(insn->opcode == IA64_OP_FCVT_FXU),
                           tcg_constant_i32((op->immediate >> 1) & 1),
                           ia64_fp_context(insn));
        break;
    case IA64_OP_GETF_D:
    case IA64_OP_GETF_S:
    case IA64_OP_GETF_SIG:
    case IA64_OP_GETF_EXP: {
        TCGv_i64 sig;
        TCGv_i64 se;

        if (op->destination == 0) {
            break;
        }
        sig = ia64_gen_fr_sig_read(op->source1);
        se = ia64_gen_fr_se_read(op->source1);
        switch (insn->opcode) {
        case IA64_OP_GETF_D:
            gen_helper_fr_to_binary64(cpu_gr[op->destination], sig, se);
            break;
        case IA64_OP_GETF_S:
            gen_helper_fr_to_binary32(cpu_gr[op->destination], sig, se);
            break;
        case IA64_OP_GETF_SIG:
            tcg_gen_mov_i64(cpu_gr[op->destination], sig);
            break;
        default:
            tcg_gen_mov_i64(cpu_gr[op->destination], se);
            break;
        }
        ia64_gen_gr_nat_assign(op->destination,
                               ia64_gen_fr_nat_read(op->source1));
        break;
    }
    case IA64_OP_SETF_D:
    case IA64_OP_SETF_S: {
        TCGv_i128 value = tcg_temp_new_i128();
        TCGv_i64 sig = tcg_temp_new_i64();
        TCGv_i64 se = tcg_temp_new_i64();

        if (insn->opcode == IA64_OP_SETF_D) {
            gen_helper_fr_from_binary64(value, ia64_gr_src(op->source1));
        } else {
            gen_helper_fr_from_binary32(value, ia64_gr_src(op->source1));
        }
        tcg_gen_extr_i128_i64(sig, se, value);
        ia64_gen_fr_write_nat(op->destination, sig, se,
                              ia64_gen_gr_nat_read(op->source1));
        break;
    }
    case IA64_OP_SETF_EXP: {
        TCGv_i64 se = tcg_temp_new_i64();

        tcg_gen_andi_i64(se, ia64_gr_src(op->source1),
                         IA64_FP_SPILL_EXP_SIGN_MASK);
        ia64_gen_fr_write_nat(op->destination,
                              tcg_constant_i64(IA64_FP_SIGNIFICAND_INTEGER_BIT),
                              se, ia64_gen_gr_nat_read(op->source1));
        break;
    }
    case IA64_OP_SETF_SIG:
        ia64_gen_fr_mov_sig_nat(op->destination, ia64_gr_src(op->source1),
                                ia64_gen_gr_nat_read(op->source1));
        break;
    case IA64_OP_FCLASS:
        ia64_gen_fclass(insn);
        break;
    case IA64_OP_FMERGE:
        ia64_gen_fmerge(insn, IA64_FP_SPILL_SIGN, true);
        break;
    case IA64_OP_FMERGE_S:
        ia64_gen_fmerge(insn, IA64_FP_SPILL_SIGN, false);
        break;
    case IA64_OP_FMERGE_SE:
        ia64_gen_fmerge(insn, IA64_FP_SPILL_EXP_SIGN_MASK, false);
        break;
    default:
        return IA64_GEN_UNHANDLED;
    }
    return IA64_GEN_CONTINUE;
}
