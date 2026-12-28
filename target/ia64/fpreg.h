/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 floating-point register representation helpers.
 */

#ifndef TARGET_IA64_FPREG_H
#define TARGET_IA64_FPREG_H

#include "target/ia64/cpu.h"

#define IA64_FP_REG_ONE_EXP     0x0ffff
#define IA64_FP_REG_INTEGER_EXP 0x1003e
#define IA64_FP_REG_NATVAL_EXP  0x1fffe
#define IA64_FP_REG_SPECIAL_EXP 0x1ffff
#define IA64_FP_SIGNIFICAND_INTEGER_BIT (1ULL << 63)
#define IA64_FP_SPILL_EXP_MASK 0x1ffffULL
#define IA64_FP_SPILL_SIGN_SHIFT 17
#define IA64_FP_SPILL_SIGN (1ULL << IA64_FP_SPILL_SIGN_SHIFT)
#define IA64_FP_SPILL_EXP_SIGN_MASK 0x3ffffULL

/*
 * Keep the padding in floatx80 initialized.  Building the value with the
 * generic positional compound literal can make the host compiler assemble
 * the padded return value through overlapping stack stores and loads.
 */
static inline floatx80 ia64_make_floatx80(uint16_t exp, uint64_t mant)
{
    floatx80 value = { 0 };

    value.low = mant;
    value.high = exp;
    return value;
}

/* The fixed contents of FR1. */
#define IA64_FR_ONE \
    ((IA64FRValue){ IA64_FP_SIGNIFICAND_INTEGER_BIT, IA64_FP_REG_ONE_EXP })

static inline void ia64_debug_check_fr_settled(const CPUIA64State *env,
                                               unsigned reg)
{
#ifdef CONFIG_DEBUG_TCG
    g_assert(reg < 32 || env->fp.fr_unsettled_shift == 0);
#endif
}

/* The array index of a logical FR, for a reader that must not settle. */
static inline unsigned ia64_fpreg_index(const CPUIA64State *env, unsigned reg)
{
    return reg < 32 ? reg : 32 + (reg - 32 + env->fp.fr_unsettled_shift) % 96;
}

static inline void ia64_fpreg_mark_written(CPUIA64State *env, unsigned reg)
{
    ia64_debug_check_fr_settled(env, reg);
    if (reg <= 1) {
        return;
    }

    env->psr |= reg >= 32 ? IA64_PSR_MFH : IA64_PSR_MFL;
    if (reg >= 32) {
        env->fp.rotating_fr_live = true;
    }
}

static inline bool ia64_fpreg_is_nat(const CPUIA64State *env, unsigned reg)
{
    const IA64FRValue *fr = &env->fp.fr[reg];

    return fr->se == IA64_FP_REG_NATVAL_EXP && fr->sig == 0;
}

/* The register as sign, 17-bit exponent and significand. */
static inline void ia64_fpreg_get(const CPUIA64State *env, unsigned reg,
                                  bool *sign, uint32_t *exp, uint64_t *sig)
{
    const IA64FRValue *fr = &env->fp.fr[reg];

    *sign = fr->se >> IA64_FP_SPILL_SIGN_SHIFT;
    *exp = fr->se & IA64_FP_SPILL_EXP_MASK;
    *sig = fr->sig;
}

static inline void ia64_fpreg_set(CPUIA64State *env, unsigned reg,
                                  bool sign, uint32_t exp, uint64_t sig)
{
    if (reg <= 1) {
        return;
    }

    env->fp.fr[reg] = (IA64FRValue){
        .sig = sig,
        .se = exp | ((uint64_t)sign << IA64_FP_SPILL_SIGN_SHIFT),
    };
    ia64_fpreg_mark_written(env, reg);
}

/* The spill image has reserved bits above the sign, ignored by a fill. */
static inline void ia64_fpreg_to_spill(const CPUIA64State *env, unsigned reg,
                                       uint64_t *low, uint64_t *high)
{
    *low = env->fp.fr[reg].sig;
    *high = env->fp.fr[reg].se;
}

static inline void ia64_fpreg_from_spill(CPUIA64State *env, unsigned reg,
                                         uint64_t low, uint64_t high)
{
    ia64_fpreg_set(env, reg, (high >> IA64_FP_SPILL_SIGN_SHIFT) & 1,
                   high & IA64_FP_SPILL_EXP_MASK, low);
}

/* Memory to register format translations (SDM Vol 1 Figures 5-4 and 5-5). */
static inline IA64FRValue ia64_fr_from_binary32(uint32_t value)
{
    uint64_t frac = value & 0x7fffffU;
    uint32_t exp = (value >> 23) & 0xff;
    uint64_t sign = (uint64_t)(value >> 31) << IA64_FP_SPILL_SIGN_SHIFT;

    if (exp == 0) {
        return (IA64FRValue){ frac << 40, sign | (frac ? 0xff81 : 0) };
    }
    return (IA64FRValue){
        IA64_FP_SIGNIFICAND_INTEGER_BIT | (frac << 40),
        sign | (exp == 0xff ? IA64_FP_REG_SPECIAL_EXP : 0xff80 + exp),
    };
}

static inline IA64FRValue ia64_fr_from_binary64(uint64_t value)
{
    uint64_t frac = value & 0xfffffffffffffULL;
    uint32_t exp = (value >> 52) & 0x7ff;
    uint64_t sign = (value >> 63) << IA64_FP_SPILL_SIGN_SHIFT;

    if (exp == 0) {
        return (IA64FRValue){ frac << 11, sign | (frac ? 0xfc01 : 0) };
    }
    return (IA64FRValue){
        IA64_FP_SIGNIFICAND_INTEGER_BIT | (frac << 11),
        sign | (exp == 0x7ff ? IA64_FP_REG_SPECIAL_EXP : 0xfc00 + exp),
    };
}

/*
 * Register to memory format translations: they move bits and do not round
 * (SDM Vol 1 Figures 5-7 and 5-8).
 */
static inline uint32_t ia64_fr_to_binary32(uint64_t sig, uint64_t se)
{
    uint32_t value = (se >> IA64_FP_SPILL_SIGN_SHIFT) << 31;

    if (sig & IA64_FP_SIGNIFICAND_INTEGER_BIT) {
        value |= (((se >> 9) & 0x80) | (se & 0x7f)) << 23;
    }
    return value | ((sig >> 40) & 0x7fffffU);
}

static inline uint64_t ia64_fr_to_binary64(uint64_t sig, uint64_t se)
{
    uint64_t value = (se >> IA64_FP_SPILL_SIGN_SHIFT) << 63;

    if (sig & IA64_FP_SIGNIFICAND_INTEGER_BIT) {
        value |= (((se >> 6) & 0x400) | (se & 0x3ff)) << 52;
    }
    return value | ((sig >> 11) & 0xfffffffffffffULL);
}

#endif
