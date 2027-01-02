/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 register-format arithmetic: exact multiply-add and the rounding,
 * exponent-range and trap-response rules of SDM Vol 1 5.2-5.4.
 */

#include "qemu/osdep.h"
#include "qemu/host-utils.h"
#include "arch/fp-arith.h"

static int ia64_clz128(__uint128_t v)
{
    uint64_t hi = v >> 64;

    return hi ? clz64(hi) : 64 + clz64((uint64_t)v);
}

/* Shift right by at least 1; *lost says that a bit fell out. */
static __uint128_t ia64_shr128_lost(__uint128_t v, uint32_t n, bool *lost)
{
    if (n > 127) {
        *lost = v != 0;
        return 0;
    }
    *lost = (v << (128 - n)) != 0;
    return v >> n;
}

static int32_t ia64_fpa_value_exp(const IA64FPReg *v)
{
    return v->exp ? (int32_t)v->exp : IA64_FP_EXP_ZERO_FIELD_VALUE;
}

/*
 * Compute a * b + c (c may be NULL: the product alone) without rounding.
 * All operands are finite; a zero or pseudo-zero counts as a signed zero.
 * Returns false for an exact zero, whose sign is then in out->sign.
 */
bool ia64_fpa_muladd(IA64FPExact *out, const IA64FPReg *a,
                     const IA64FPReg *b, const IA64FPReg *c,
                     bool negate_product, bool negate_addend, uint32_t rc)
{
    bool psign = a->sign ^ b->sign ^ negate_product;
    bool csign = c ? c->sign ^ negate_addend : psign;
    __uint128_t prod = (__uint128_t)a->sig * b->sig;
    __uint128_t big;
    __uint128_t small;
    __uint128_t value;
    int32_t pexp = 0;
    int32_t cexp;
    int32_t exp;
    int32_t distance;
    bool lost = false;
    int shift;

    if (prod != 0) {
        shift = ia64_clz128(prod);
        prod <<= shift;
        pexp = ia64_fpa_value_exp(a) + ia64_fpa_value_exp(b) -
               IA64_FP_BIAS + 1 - shift;
    }
    if (!c || c->sig == 0) {
        out->sign = prod != 0 || psign == csign ? psign : rc == 1;
        out->exp = pexp;
        out->sig = prod;
        out->sticky = false;
        return prod != 0;
    }
    shift = clz64(c->sig);
    small = (__uint128_t)(c->sig << shift) << 64;
    cexp = ia64_fpa_value_exp(c) - shift;
    if (prod == 0) {
        out->sign = csign;
        out->exp = cexp;
        out->sig = small;
        out->sticky = false;
        return true;
    }

    if (pexp > cexp || (pexp == cexp && prod >= small)) {
        big = prod;
        exp = pexp;
        distance = pexp - cexp;
        out->sign = psign;
    } else {
        big = small;
        small = prod;
        exp = cexp;
        distance = cexp - pexp;
        out->sign = csign;
    }

    if (psign == csign) {
        if (distance != 0) {
            small = ia64_shr128_lost(small, distance, &lost);
        }
        value = big + small;
        if (value < big) {
            lost |= value & 1;
            value = (value >> 1) | ((__uint128_t)1 << 127);
            exp++;
        }
    } else if (distance > 1) {
        /*
         * The difference is at least a quarter, so it moves up by no more
         * than 1; bits below the lost ones cannot change a rounding.
         */
        small = ia64_shr128_lost(small, distance, &lost);
        value = big - small - lost;
        if (!(value >> 127)) {
            value <<= 1;
            exp--;
        }
    } else if (distance == 1 && (big << 1) >= small) {
        /* Exact in 129 bits, and bit 128 of the difference is set. */
        value = (big << 1) - small;
        lost = value & 1;
        value = (value >> 1) | ((__uint128_t)1 << 127);
    } else {
        value = (big << distance) - small;
        if (value == 0) {
            out->sign = rc == 1;
            return false;
        }
        shift = ia64_clz128(value);
        value <<= shift;
        exp -= distance + shift;
    }

    out->exp = exp;
    out->sig = value;
    out->sticky = lost;
    return true;
}

static bool ia64_fpa_round_up(uint32_t rc, bool sign, bool lsb, bool half,
                              bool below_half)
{
    bool inexact = half || below_half;

    switch (rc) {
    case 0:
        return half && (below_half || lsb);
    case 1:
        return inexact && sign;
    case 2:
        return inexact && !sign;
    default:
        return false;
    }
}

/*
 * Keep the bits of sig above bit 'shift' (sticky adds to what is below)
 * and round them by rc.  Returns the kept value, which can carry into
 * bit 128 - shift.
 */
static __uint128_t ia64_fpa_round_bits(__uint128_t sig, bool sticky,
                                       uint32_t shift, uint32_t rc,
                                       bool sign, bool *inexact, bool *up)
{
    __uint128_t keep;
    bool half;
    bool below;

    if (shift > 128) {
        keep = 0;
        half = false;
        below = sig != 0 || sticky;
    } else if (shift == 128) {
        keep = 0;
        half = sig >> 127;
        below = (sig << 1) != 0 || sticky;
    } else {
        __uint128_t rest = sig << (128 - shift);

        keep = sig >> shift;
        half = rest >> 127;
        below = (rest << 1) != 0 || sticky;
    }
    *inexact = half || below;
    *up = ia64_fpa_round_up(rc, sign, keep & 1, half, below);
    return keep + *up;
}

/*
 * ia64_fpa_round() in full: round for the destination format, and apply the
 * overflow, underflow, flush-to-zero and inexact rules of Vol 1 Figure
 * 5-12: tininess after rounding, the trap-enabled O/U responses keep the
 * unbounded exponent, ISR.i reports tmp_i with an O/U trap even when I is
 * disabled, and ISR.fpa records a magnitude that grew.
 */
void ia64_fpa_round_general(IA64FPRounded *out, const IA64FPExact *x,
                            const IA64FPFormat *fmt)
{
    uint32_t p = fmt->precision;
    bool o_enabled = !(fmt->disabled & IA64_FP_FLAG_O);
    bool u_enabled = !(fmt->disabled & IA64_FP_FLAG_U);
    bool i_enabled = !(fmt->disabled & IA64_FP_FLAG_I);
    bool tmp_i;
    bool tmp_fpa;
    __uint128_t keep;
    int32_t exp = x->exp;

    out->sign = x->sign;
    out->flags = 0;
    out->trap = 0;

    keep = ia64_fpa_round_bits(x->sig, x->sticky, 128 - p, fmt->rc,
                               x->sign, &tmp_i, &tmp_fpa);
    if (keep >> p) {
        keep >>= 1;
        exp++;
    }
    out->exp = exp;
    out->sig = (uint64_t)keep << (64 - p);

    if (exp > fmt->emax) {
        out->flags = IA64_FP_FLAG_O | IA64_FP_FLAG_I;
        if (o_enabled) {
            if (!tmp_i) {
                out->flags &= ~IA64_FP_FLAG_I;
            }
            out->trap = IA64_FP_TRAP_O | (tmp_i ? IA64_FP_TRAP_I : 0) |
                        (tmp_fpa ? IA64_FP_TRAP_FPA : 0);
            return;
        }
        if (fmt->rc == 0 || (fmt->rc == 1 && x->sign) ||
            (fmt->rc == 2 && !x->sign)) {
            out->exp = IA64_FP_EXP_SPECIAL;
            out->sig = IA64_FP_INT_BIT;
            tmp_fpa = true;
        } else {
            out->exp = fmt->emax;
            out->sig = UINT64_MAX << (64 - p);
            tmp_fpa = false;
        }
        if (i_enabled) {
            out->trap = IA64_FP_TRAP_I | (tmp_fpa ? IA64_FP_TRAP_FPA : 0);
        }
        return;
    }

    if (exp < fmt->emin) {
        if (u_enabled) {
            out->flags = IA64_FP_FLAG_U | (tmp_i ? IA64_FP_FLAG_I : 0);
            out->trap = IA64_FP_TRAP_U | (tmp_i ? IA64_FP_TRAP_I : 0) |
                        (tmp_fpa ? IA64_FP_TRAP_FPA : 0);
            return;
        }
        if (fmt->ftz) {
            out->exp = 0;
            out->sig = 0;
            out->flags = IA64_FP_FLAG_U | IA64_FP_FLAG_I;
            out->trap = i_enabled ? IA64_FP_TRAP_I : 0;
            return;
        }
        keep = ia64_fpa_round_bits(x->sig, x->sticky,
                                   128 - p + (fmt->emin - x->exp),
                                   fmt->rc, x->sign, &tmp_i, &tmp_fpa);
        out->sig = (uint64_t)keep << (64 - p);
        if (out->sig == 0) {
            out->exp = 0;
        } else if (out->sig & IA64_FP_INT_BIT) {
            out->exp = fmt->emin;
        } else {
            out->exp = fmt->denormal_exp;
        }
        if (tmp_i) {
            out->flags = IA64_FP_FLAG_U | IA64_FP_FLAG_I;
            if (i_enabled) {
                out->trap = IA64_FP_TRAP_I |
                            (tmp_fpa ? IA64_FP_TRAP_FPA : 0);
            }
        }
        return;
    }

    if (tmp_i) {
        out->flags = IA64_FP_FLAG_I;
        if (i_enabled) {
            out->trap = IA64_FP_TRAP_I | (tmp_fpa ? IA64_FP_TRAP_FPA : 0);
        }
    }
}

static int ia64_fpa_compare_magnitude(const IA64FPReg *a, const IA64FPReg *b)
{
    int32_t aexp;
    int32_t bexp;
    uint64_t asig;
    uint64_t bsig;
    int shift;

    if (ia64_fpr_is_inf(a) || ia64_fpr_is_inf(b)) {
        return ia64_fpr_is_inf(a) - ia64_fpr_is_inf(b);
    }
    shift = clz64(a->sig);
    aexp = ia64_fpa_value_exp(a) - shift;
    asig = a->sig << shift;
    shift = clz64(b->sig);
    bexp = ia64_fpa_value_exp(b) - shift;
    bsig = b->sig << shift;
    if (aexp != bexp) {
        return aexp < bexp ? -1 : 1;
    }
    return asig < bsig ? -1 : asig > bsig;
}

/*
 * Order two supported non-NaN operands by value, or by magnitude: zeros and
 * pseudo-zeros are equal, unnormals count by their value.
 */
int ia64_fpa_compare(const IA64FPReg *a, const IA64FPReg *b, bool magnitude)
{
    bool asign = !magnitude && a->sign;
    bool bsign = !magnitude && b->sign;
    bool azero = ia64_fpr_is_zero_value(a);
    bool bzero = ia64_fpr_is_zero_value(b);
    int order;

    if (azero && bzero) {
        return 0;
    }
    if (azero) {
        return bsign ? 1 : -1;
    }
    if (bzero) {
        return asign ? -1 : 1;
    }
    if (asign != bsign) {
        return asign ? -1 : 1;
    }
    order = ia64_fpa_compare_magnitude(a, b);
    return asign ? -order : order;
}

/*
 * Round a finite value to a 64-bit integer by rc: two's complement when
 * is_signed, else unsigned.  Returns false when the rounded value does
 * not fit.  fpa reports a magnitude that grew in rounding.
 */
bool ia64_fpa_to_integer(const IA64FPReg *v, bool is_signed, uint32_t rc,
                         uint64_t *result, bool *inexact, bool *fpa)
{
    __uint128_t mag;
    int32_t shift;
    int lz;

    *inexact = false;
    *fpa = false;
    if (v->sig == 0) {
        *result = 0;
        return true;
    }
    lz = clz64(v->sig);
    /* The integer part is (sig << lz << 64) >> shift. */
    shift = IA64_FP_BIAS + 127 + lz - ia64_fpa_value_exp(v);
    if (shift < 64) {
        return false;
    }
    mag = ia64_fpa_round_bits((__uint128_t)(v->sig << lz) << 64, false,
                              shift, rc, v->sign, inexact, fpa);
    if (is_signed) {
        if (mag > (v->sign ? 1ULL << 63 : (1ULL << 63) - 1)) {
            return false;
        }
        *result = v->sign ? -(uint64_t)mag : (uint64_t)mag;
    } else {
        if ((mag >> 64) != 0 || (v->sign && mag != 0)) {
            return false;
        }
        *result = mag;
    }
    return true;
}
