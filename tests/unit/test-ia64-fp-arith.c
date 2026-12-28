/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Random tests of the IA-64 multiply-add and of its rounding, against
 * integer arithmetic that is wide enough to be exact.
 */

#include "qemu/osdep.h"
#include "arch/fp-arith.h"

/* Bit WIDE_ONE has the weight 1. */
#define WIDE_WORDS 12
#define WIDE_ONE 400

typedef struct Wide {
    uint64_t w[WIDE_WORDS];
} Wide;

static uint64_t rnd_state = 0x9e3779b97f4a7c15ULL;

static uint64_t rnd(void)
{
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 7;
    rnd_state ^= rnd_state << 17;
    return rnd_state;
}

static bool wide_bit(const Wide *v, int bit)
{
    return (v->w[bit / 64] >> (bit % 64)) & 1;
}

/* value times 2 to the power of its low bit's place. */
static Wide wide_at(__uint128_t value, int place)
{
    Wide v = { { 0 } };

    for (int i = 0; i < 128; i++) {
        if ((value >> i) & 1) {
            v.w[(place + i) / 64] |= 1ULL << ((place + i) % 64);
        }
    }
    return v;
}

static int wide_compare(const Wide *a, const Wide *b)
{
    for (int i = WIDE_WORDS - 1; i >= 0; i--) {
        if (a->w[i] != b->w[i]) {
            return a->w[i] > b->w[i] ? 1 : -1;
        }
    }
    return 0;
}

static Wide wide_add(const Wide *a, const Wide *b, bool subtract)
{
    __uint128_t carry = subtract;
    Wide v;

    for (int i = 0; i < WIDE_WORDS; i++) {
        carry += (__uint128_t)a->w[i] + (subtract ? ~b->w[i] : b->w[i]);
        v.w[i] = carry;
        carry >>= 64;
    }
    return v;
}

static IA64FPReg random_reg(int range)
{
    IA64FPReg r = {
        .sign = rnd() & 1,
        .exp = IA64_FP_BIAS + (int)(rnd() % (2 * range)) - range,
        .sig = rnd() | IA64_FP_INT_BIT,
    };

    switch (rnd() % 8) {
    case 0:
        r.sig &= ~0ULL << (rnd() % 64);
        break;
    case 1:
        r.sig |= ~0ULL >> (1 + rnd() % 62);
        break;
    case 2:
        r.sig >>= rnd() % 64;
        break;
    }
    return r;
}

/* An addend that cancels most of the product, or lies close to it. */
static void near_product(IA64FPReg *c, const IA64FPReg *a, const IA64FPReg *b)
{
    __uint128_t prod = (__uint128_t)a->sig * b->sig;
    int exp = (int)a->exp + (int)b->exp - IA64_FP_BIAS + 1;

    if (prod == 0) {
        return;
    }
    while (!(prod >> 127)) {
        prod <<= 1;
        exp--;
    }
    c->sig = (uint64_t)(prod >> 64) + (int)(rnd() % 5) - 2;
    if (rnd() & 1) {
        c->sig = rnd() | IA64_FP_INT_BIT;
    }
    c->exp = exp + (int)(rnd() % 7) - 3;
}

static const char *test_muladd(void)
{
    static char failure[256];

    for (unsigned n = 0; n < 300000; n++) {
        IA64FPReg a = random_reg(60);
        IA64FPReg b = random_reg(60);
        IA64FPReg c = random_reg(200);
        bool negate_product = rnd() & 1;
        bool negate_addend = rnd() & 1;
        uint32_t rc = rnd() % 4;
        bool psign = a.sign ^ b.sign ^ negate_product;
        bool csign;
        bool has_addend = rnd() % 8;
        bool nonzero;
        bool sign = psign;
        bool sticky = false;
        __uint128_t top = 0;
        IA64FPExact out;
        Wide prod;
        Wide sum;
        int high = WIDE_WORDS * 64 - 1;

        if (rnd() % 4 == 0) {
            near_product(&c, &a, &b);
        }
        csign = c.sign ^ negate_addend;
        prod = wide_at((__uint128_t)a.sig * b.sig, WIDE_ONE - 126 +
                       ((int)a.exp - IA64_FP_BIAS) +
                       ((int)b.exp - IA64_FP_BIAS));
        sum = prod;
        if (has_addend) {
            Wide addend = wide_at(c.sig, WIDE_ONE - 63 +
                                  ((int)c.exp - IA64_FP_BIAS));
            int order = wide_compare(&prod, &addend);

            if (psign == csign) {
                sum = wide_add(&prod, &addend, false);
            } else if (order >= 0) {
                sum = wide_add(&prod, &addend, true);
            } else {
                sum = wide_add(&addend, &prod, true);
                sign = csign;
            }
            if (psign != csign && order == 0) {
                sign = rc == 1;
            }
        }
        while (high >= 0 && !wide_bit(&sum, high)) {
            high--;
        }
        nonzero = ia64_fpa_muladd(&out, &a, &b, has_addend ? &c : NULL,
                                  negate_product, negate_addend, rc);
        if (nonzero != (high >= 0) || out.sign != sign) {
            goto fail;
        }
        if (!nonzero) {
            continue;
        }
        for (int i = 0; i <= high; i++) {
            if (i < 128) {
                top = (top << 1) | wide_bit(&sum, high - i);
            } else {
                sticky |= wide_bit(&sum, high - i);
            }
        }
        if (high < 127) {
            top <<= 127 - high;
        }
        /* The lowest bit counts as sticky: no rounding depends on it. */
        if (out.exp != IA64_FP_BIAS + high - WIDE_ONE ||
            out.sig >> 1 != top >> 1 ||
            ((out.sig & 1) || out.sticky) != ((top & 1) || sticky)) {
            goto fail;
        }
        continue;
fail:
        snprintf(failure, sizeof(failure),
                 "case %u: %d.%05x.%016" PRIx64 " * %d.%05x.%016" PRIx64
                 " %d.%05x.%016" PRIx64 " addend %d rc %u",
                 n, a.sign ^ negate_product, a.exp, a.sig, b.sign, b.exp,
                 b.sig, csign, c.exp, c.sig, has_addend, rc);
        return failure;
    }
    return NULL;
}

/* The short way for a result in range against the rules in full. */
static const char *test_round(void)
{
    static const int32_t edges[] = {
        1, IA64_FP_BIAS - 16382, IA64_FP_BIAS - 1022, IA64_FP_BIAS - 126,
        IA64_FP_BIAS + 127, IA64_FP_BIAS + 1023, IA64_FP_BIAS + 16383,
        IA64_FP_EXP_NATVAL,
    };
    static char failure[256];

    for (unsigned n = 0; n < 1000000; n++) {
        IA64FPExact x = {
            .sign = rnd() & 1,
            .exp = edges[rnd() % ARRAY_SIZE(edges)] + (int)(rnd() % 5) - 2,
            .sig = ((__uint128_t)(rnd() | IA64_FP_INT_BIT) << 64) | rnd(),
            .sticky = rnd() % 4 == 0,
        };
        uint32_t controls = rnd() % 64;
        uint32_t pc = rnd() % 3;
        IA64FPRounded fast;
        IA64FPRounded full;
        IA64FPFormat fmt;

        /* Ties, and carries through the significand. */
        if (rnd() % 2) {
            x.sig &= ~(__uint128_t)0 << (rnd() % 128);
        }
        if (rnd() % 4 == 0) {
            x.sig |= ~(__uint128_t)0 >> (1 + rnd() % 127);
        }
        ia64_fpa_format(&fmt, controls, pc, (rnd() % 8) << 3);
        ia64_fpa_round(&fast, &x, &fmt);
        ia64_fpa_round_general(&full, &x, &fmt);
        if (fast.sign != full.sign || fast.exp != full.exp ||
            fast.sig != full.sig || fast.flags != full.flags ||
            fast.trap != full.trap) {
            snprintf(failure, sizeof(failure),
                     "case %u: exp %x sig %016" PRIx64 " controls %x pc %u "
                     "disabled %x: %x.%016" PRIx64 ", in full %x.%016" PRIx64,
                     n, x.exp, (uint64_t)(x.sig >> 64), controls, pc,
                     fmt.disabled, fast.exp, fast.sig, full.exp, full.sig);
            return failure;
        }
    }
    return NULL;
}

int main(void)
{
    static const struct {
        const char *name;
        const char *(*fn)(void);
    } tests[] = {
        { "multiply-add is exact", test_muladd },
        { "rounding of results in range", test_round },
    };
    int status = 0;

    printf("TAP version 13\n");
    printf("1..%zu\n", ARRAY_SIZE(tests));
    for (unsigned i = 0; i < ARRAY_SIZE(tests); i++) {
        const char *error = tests[i].fn();

        printf("%s %u - %s\n", error ? "not ok" : "ok", i + 1, tests[i].name);
        if (error) {
            printf("# %s\n", error);
            status = 1;
        }
    }
    return status;
}
