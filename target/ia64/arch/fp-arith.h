/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 register-format arithmetic: exact multiply-add and the rounding,
 * exponent-range and trap-response rules of SDM Vol 1 5.2-5.4.
 */

#ifndef TARGET_IA64_ARCH_FP_ARITH_H
#define TARGET_IA64_ARCH_FP_ARITH_H

/* FPSR.sfx flag bits, shifted down to bit 0 (SDM Vol 1 Figure 5-3). */
#define IA64_FP_FLAG_V 0x01u
#define IA64_FP_FLAG_D 0x02u
#define IA64_FP_FLAG_Z 0x04u
#define IA64_FP_FLAG_O 0x08u
#define IA64_FP_FLAG_U 0x10u
#define IA64_FP_FLAG_I 0x20u

/* ISR.code trap bits of a normal or high parallel result (Vol 2 Table 8-3). */
#define IA64_FP_TRAP_O   (1u << 11)
#define IA64_FP_TRAP_U   (1u << 12)
#define IA64_FP_TRAP_I   (1u << 13)
#define IA64_FP_TRAP_FPA (1u << 14)

#define IA64_FP_BIAS        0xffff
#define IA64_FP_EXP_SPECIAL 0x1ffff
#define IA64_FP_EXP_NATVAL  0x1fffe
#define IA64_FP_INT_BIT     (1ULL << 63)
#define IA64_FP_QUIET_BIT   (1ULL << 62)
/* Register exponent of the value of an exponent field of 0 (Vol 1 5.1.2). */
#define IA64_FP_EXP_ZERO_FIELD_VALUE (IA64_FP_BIAS - 16382)

/* A register-format value (SDM Vol 1 Figure 5-1). */
typedef struct IA64FPReg {
    bool sign;
    uint32_t exp;
    uint64_t sig;
} IA64FPReg;

/*
 * The significand precision, exponent range and controls of one result
 * (SDM Vol 1 Table 5-6).  emin and emax are biased by 0xffff.
 */
typedef struct IA64FPFormat {
    uint32_t precision;
    int32_t emin;
    int32_t emax;
    /* Register exponent of a denormal result: 0 for the 15-bit range. */
    uint32_t denormal_exp;
    uint32_t rc;
    bool ftz;
    /* FPSR.traps-style disable bits (od, ud, id at bits 3-5). */
    uint32_t disabled;
} IA64FPFormat;

/*
 * An exact nonzero finite value: sig has bit 127 set, exp is the biased
 * exponent of that bit, sticky records nonzero bits below sig.
 */
typedef struct IA64FPExact {
    bool sign;
    int32_t exp;
    __uint128_t sig;
    bool sticky;
} IA64FPExact;

/*
 * A rounded result.  exp is the biased exponent in full: the trap-enabled
 * overflow and underflow responses leave it outside the range, and the
 * caller wraps it to the destination exponent width.
 */
typedef struct IA64FPRounded {
    bool sign;
    int32_t exp;
    uint64_t sig;
    uint32_t flags;
    uint32_t trap;
} IA64FPRounded;

static inline bool ia64_fpr_is_special(const IA64FPReg *v)
{
    return v->exp == IA64_FP_EXP_SPECIAL;
}

static inline bool ia64_fpr_is_natval(const IA64FPReg *v)
{
    return v->exp == IA64_FP_EXP_NATVAL && v->sig == 0 && !v->sign;
}

static inline bool ia64_fpr_is_unsupported(const IA64FPReg *v)
{
    return ia64_fpr_is_special(v) && !(v->sig & IA64_FP_INT_BIT);
}

static inline bool ia64_fpr_is_inf(const IA64FPReg *v)
{
    return ia64_fpr_is_special(v) && v->sig == IA64_FP_INT_BIT;
}

static inline bool ia64_fpr_is_nan(const IA64FPReg *v)
{
    return ia64_fpr_is_special(v) && (v->sig & IA64_FP_INT_BIT) &&
           v->sig != IA64_FP_INT_BIT;
}

static inline bool ia64_fpr_is_snan(const IA64FPReg *v)
{
    return ia64_fpr_is_nan(v) && !(v->sig & IA64_FP_QUIET_BIT);
}

/* A finite value with the integer bit and an exponent other than 0. */
static inline bool ia64_fpr_is_normal(const IA64FPReg *v)
{
    return (v->sig & IA64_FP_INT_BIT) && v->exp - 1 < IA64_FP_EXP_SPECIAL - 1;
}

/* A zero or a pseudo-zero: both compute as a signed zero (Vol 1 5.1.3). */
static inline bool ia64_fpr_is_zero_value(const IA64FPReg *v)
{
    return !ia64_fpr_is_special(v) && v->sig == 0;
}

/*
 * An unnormalized operand for the D exception: every finite nonzero value
 * without the integer bit, the double-extended denormals and
 * pseudo-denormals (exponent 0), and the pseudo-zeros (Vol 1 Table 5-2).
 */
static inline bool ia64_fpr_is_unnormal(const IA64FPReg *v)
{
    if (ia64_fpr_is_special(v)) {
        return false;
    }
    if (v->sig == 0) {
        return v->exp != 0;
    }
    return v->exp == 0 || !(v->sig & IA64_FP_INT_BIT);
}

bool ia64_fpa_muladd(IA64FPExact *out, const IA64FPReg *a,
                     const IA64FPReg *b, const IA64FPReg *c,
                     bool negate_product, bool negate_addend, uint32_t rc);
void ia64_fpa_round_general(IA64FPRounded *out, const IA64FPExact *x,
                            const IA64FPFormat *fmt);
int ia64_fpa_compare(const IA64FPReg *a, const IA64FPReg *b,
                     bool magnitude);
bool ia64_fpa_to_integer(const IA64FPReg *v, bool is_signed, uint32_t rc,
                         uint64_t *result, bool *inexact, bool *fpa);

/*
 * Controls are one FPSR status field (bit 0 ftz, 1 wre, 3:2 pc, 5:4 rc);
 * pc is the instruction's completer: 0 none, 1 .s, 2 .d (Table 5-6).
 */
static inline void ia64_fpa_format(IA64FPFormat *fmt, uint64_t controls,
                                   uint32_t pc, uint64_t disabled)
{
    static const uint8_t precision[4] = { 24, 64, 53, 64 };
    /* By completer, then the widest range of wre. */
    static const struct {
        int32_t emin;
        int32_t emax;
        uint32_t denormal_exp;
    } range[4] = {
        /* Double-extended denormal results use exponent 0 (Vol 1 5.1.3). */
        { IA64_FP_BIAS - 16382, IA64_FP_BIAS + 16383, 0 },
        { IA64_FP_BIAS - 126, IA64_FP_BIAS + 127, IA64_FP_BIAS - 126 },
        { IA64_FP_BIAS - 1022, IA64_FP_BIAS + 1023, IA64_FP_BIAS - 1022 },
        { 1, IA64_FP_EXP_NATVAL, 1 },
    };
    uint32_t r = controls & 2 ? 3 : pc;

    fmt->precision = precision[pc ? 2 * (pc - 1) : (controls >> 2) & 3];
    fmt->emin = range[r].emin;
    fmt->emax = range[r].emax;
    fmt->denormal_exp = range[r].denormal_exp;
    fmt->rc = (controls >> 4) & 3;
    fmt->ftz = controls & 1;
    fmt->disabled = disabled;
}

/*
 * Round an exact nonzero value for the destination format.  A result in
 * the exponent range needs no more than this; the others go to
 * ia64_fpa_round_general(), which does the same for them.
 */
static inline void ia64_fpa_round(IA64FPRounded *out, const IA64FPExact *x,
                                  const IA64FPFormat *fmt)
{
    uint32_t drop = 64 - fmt->precision;
    uint64_t lsb = 1ULL << drop;
    uint64_t sig = (uint64_t)(x->sig >> 64) & -lsb;
    /* What is below lsb, with lsb/2 at bit 63 and the rest jammed. */
    uint64_t rest = (uint64_t)x->sig | x->sticky;
    int32_t exp = x->exp;
    bool up;

    if (drop != 0) {
        rest = ((uint64_t)(x->sig >> 64) << (64 - drop)) | (rest != 0);
    }
    switch (fmt->rc) {
    case 0:
        up = rest > (sig & lsb ? INT64_MAX : IA64_FP_INT_BIT);
        break;
    case 1:
        up = rest != 0 && x->sign;
        break;
    case 2:
        up = rest != 0 && !x->sign;
        break;
    default:
        up = false;
        break;
    }
    if (up) {
        sig += lsb;
        if (sig == 0) {
            sig = IA64_FP_INT_BIT;
            exp++;
        }
    }
    if (unlikely(exp < fmt->emin || exp > fmt->emax)) {
        ia64_fpa_round_general(out, x, fmt);
        return;
    }

    out->sign = x->sign;
    out->exp = exp;
    out->sig = sig;
    out->flags = rest != 0 ? IA64_FP_FLAG_I : 0;
    out->trap = 0;
    if (rest != 0 && !(fmt->disabled & IA64_FP_FLAG_I)) {
        out->trap = IA64_FP_TRAP_I | (up ? IA64_FP_TRAP_FPA : 0);
    }
}

#endif /* TARGET_IA64_ARCH_FP_ARITH_H */
