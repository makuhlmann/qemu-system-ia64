/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Runs as an OS loader that has translations on and still the firmware's IVT:
 * the firmware serves its TLB misses with identity translations (SAL
 * 245359-007 3.3.1, 3.3.2.2, 3.3.2.3).
 */
#include "ia64-test.h"

#define REGION(Index, Offset)   (((UINT64)(Index) << 61) | (Offset))
#define NAT                     0xbadbadbadbadbadULL
#define RR_RID                  0x100000ULL
#define RR_PAGE_SHIFT           2
#define UNTOUCHED_PAGE          0x5000000ULL
#define RECURSION               40

typedef struct {
    BOOLEAN Regions;
    BOOLEAN Fetch;
    BOOLEAN Address;
    BOOLEAN Ram;
    BOOLEAN Uncacheable;
    BOOLEAN Speculative;
    BOOLEAN Probe;
    BOOLEAN PageSize;
    BOOLEAN Stack;
} RESULTS;

/* Calls run_checks with translations on. */
extern VOID run_translated(RESULTS *Results);
extern const UINT8 current_ip[];        /* code, not a function descriptor */
VOID run_checks(RESULTS *Results);

__asm__(
".text\n"
".align 16\n"
".global run_translated\n"
".proc run_translated\n"
"run_translated:\n"
"    alloc r33 = ar.pfs, 1, 4, 1, 0\n"
"    mov r34 = b0\n"
"    mov r35 = gp\n"
"    mov r36 = psr\n"
"    ;;\n"
"    rsm psr.i | psr.ic\n"
"    ;;\n"
"    srlz.d\n"
"    movl r14 = 1f\n"
"    ;;\n"
"    mov cr.iip = r14\n"
/* PSR.ic, dt, rt, it and bn */
"    movl r15 = (1 << 13) | (1 << 17) | (1 << 27) | (1 << 36) | (1 << 44)\n"
"    ;;\n"
"    mov cr.ipsr = r15\n"
"    mov cr.ifs = r0\n"
"    ;;\n"
"    rfi\n"
"    ;;\n"
"1:\n"
"    mov r37 = r32\n"
"    br.call.sptk.many b0 = run_checks\n"
"    ;;\n"
"    rsm psr.ic\n"
"    dep r36 = -1, r36, 44, 1\n"        /* mov r = psr does not read bn */
"    ;;\n"
"    srlz.d\n"
"    movl r14 = 2f\n"
"    ;;\n"
"    mov cr.iip = r14\n"
"    mov cr.ipsr = r36\n"
"    mov cr.ifs = r0\n"
"    ;;\n"
"    rfi\n"
"    ;;\n"
"2:\n"
"    mov gp = r35\n"
"    mov b0 = r34\n"
"    mov ar.pfs = r33\n"
"    br.ret.sptk.many b0\n"
"    ;;\n"
".endp run_translated\n"
".align 16\n"
".global current_ip\n"
".proc current_ip\n"
"current_ip:\n"
"    mov r8 = ip\n"
"    br.ret.sptk.many b0\n"
"    ;;\n"
".endp current_ip\n");

static UINT64 load(UINT64 Va)
{
    return *(volatile UINT64 *)Va;
}

/* The value, or NAT when the load was deferred. */
static UINT64 load_speculative(UINT64 Va)
{
    UINT64 value;

    __asm__ volatile ("ld8.s %0 = [%1]\n\t"
                      ";;\n\t"
                      "tnat.nz p6, p0 = %0\n\t"
                      ";;\n\t"
                      "(p6) mov %0 = %2\n\t"
                      ";;"
                      : "=&r"(value) : "r"(Va), "r"(NAT) : "p6", "memory");
    return value;
}

static UINT64 physical_address(UINT64 Va)
{
    UINT64 pa;

    __asm__ volatile ("tpa %0 = %1;;" : "=r"(pa) : "r"(Va) : "memory");
    return pa;
}

static BOOLEAN is_translated(UINT64 Va)
{
    UINT64 key;

    __asm__ volatile ("tak %0 = %1;;" : "=r"(key) : "r"(Va) : "memory");
    return key != 1;
}

static BOOLEAN can_write(UINT64 Va)
{
    UINT64 granted;

    __asm__ volatile ("probe.w %0 = %1, 0;;" : "=r"(granted) : "r"(Va) :
                      "memory");
    return granted == 1;
}

static VOID set_region_register(UINTN Region, UINTN PageShift)
{
    __asm__ volatile ("mov rr[%0] = %1;; srlz.d;;" : :
                      "r"(REGION(Region, 0)),
                      "r"(RR_RID + (Region << 8) +
                          (PageShift << RR_PAGE_SHIFT)) : "memory");
}

/* An access that defers from uncacheable memory only. */
static BOOLEAN is_cacheable(UINT64 Va)
{
    return physical_address(Va) != 0 && is_translated(Va) &&
           load_speculative(Va) != NAT;
}

/* Deep enough for spills and fills of the register stack engine. */
static UINT64 __attribute__((noinline)) recurse(UINT64 Depth)
{
    UINT64 local[4] = { Depth, Depth * 3, Depth * 5, Depth * 7 };

    __asm__ volatile ("" : "+r"(local[0]), "+r"(local[1]), "+r"(local[2]),
                      "+r"(local[3]));
    if (Depth == 0) {
        return 0;
    }
    return recurse(Depth - 1) + local[0] + local[1] + local[2] + local[3];
}

static UINT64 mCell;

VOID run_checks(RESULTS *Results)
{
    UINT64 cell = (UINT64)&mCell;
    UINT64 descriptor[2];
    UINT64 page;
    UINTN i;

    Results->Regions = 1;
    for (i = 0; i < 8; i++) {
        *(volatile UINT64 *)REGION(i, cell) = 0x1122334455667700ULL + i;
        if (load(cell) != 0x1122334455667700ULL + i ||
            load(REGION(7 - i, cell)) != 0x1122334455667700ULL + i) {
            Results->Regions = 0;
        }
    }

    descriptor[0] = REGION(3, (UINT64)current_ip);
    descriptor[1] = 0;
    Results->Fetch = ((UINT64 (*)(VOID))descriptor)() == descriptor[0];

    /* No memory is there: a translation, but no access. */
    Results->Address =
        physical_address(REGION(6, 0xfedcba98760ULL)) == 0xfedcba98760ULL;

    Results->Ram = is_cacheable(0x9fff8) && is_cacheable(0xc0000) &&
                   is_cacheable(UNTOUCHED_PAGE + 0x3000);
    Results->Uncacheable = !is_cacheable(0xa0000) && !is_cacheable(0xbfff8) &&
                           !is_cacheable(IA64_TEST_UART_BASE) &&
                           !is_cacheable(REGION(6, 0xf0000000));

    page = REGION(5, UNTOUCHED_PAGE);
    Results->Speculative = load_speculative(page) == NAT &&
                           !is_translated(page) &&
                           load(page) == load_speculative(page);

    page = REGION(5, UNTOUCHED_PAGE + 0x1000);
    Results->Probe = !is_translated(page) && can_write(page) &&
                     is_translated(page);

    /* The translation keeps 4 KB: one more could cover another attribute. */
    set_region_register(1, 24);
    page = REGION(1, 0x9f000);
    Results->PageSize = physical_address(page) == 0x9f000 &&
                        is_translated(page) && !is_translated(page + 0x1000) &&
                        !is_translated(page - 0x1000);
    set_region_register(1, 12);

    Results->Stack = recurse(RECURSION) ==
                     16 * (RECURSION * (RECURSION + 1) / 2);
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    IA64_TEST_CONTEXT context = { SystemTable, "miss", 0, 0, 0 };
    static RESULTS results;

    (void)ImageHandle;
    run_translated(&results);
    ia64_test_check(&context, "region-bits", results.Regions, 0, "alias");
    ia64_test_check(&context, "instruction-fetch", results.Fetch, 0, "ip");
    ia64_test_check(&context, "address", results.Address, 0, "tpa");
    ia64_test_check(&context, "ram-cacheable", results.Ram, 0, "NaT");
    ia64_test_check(&context, "io-uncacheable", results.Uncacheable, 0,
                    "no NaT");
    ia64_test_check(&context, "speculative-load", results.Speculative, 0,
                    "ld8.s");
    ia64_test_check(&context, "probe", results.Probe, 0, "probe.w");
    ia64_test_check(&context, "page-size", results.PageSize, 0, "tak");
    ia64_test_check(&context, "register-stack", results.Stack, 0, "sum");
    ia64_test_done(&context);
    return EFI_SUCCESS;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
