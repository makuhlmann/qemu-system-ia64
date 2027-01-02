/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Timer events as EFI 1.10 5.1 has them: "During timer interrupts, firmware
 * signals timer events when an event's 'trigger time' has expired.  This
 * allows event notification functions to interrupt lower priority code".
 */

#include "ia64-test.h"

#define TPL_HIGH_LEVEL          31U
#define TEST_TIMER_PERIODIC     1U
#define TEST_TIMER_RELATIVE     2U
#define TEST_100NS_PER_MS       10000ULL
#define TEST_PSR_IC             (1ULL << 13)
#define TEST_PSR_I              (1ULL << 14)
/* dt, rt, it */
#define TEST_PSR_TRANSLATED     ((1ULL << 17) | (1ULL << 27) | (1ULL << 36))
/* No wait of this test ends on time unless the firmware has lost a tick. */
#define TEST_DEADLINE_MS        3000U
#define TEST_REGISTER_TICKS     40U

typedef struct {
    UINT32 Isa;
    EFI_STATUS (*GetMaximumProcessorIndex)(VOID *, UINTN *);
    EFI_STATUS (*RegisterPeriodicCallback)(VOID *, UINTN, VOID (*)(VOID *));
} TEST_DEBUG_SUPPORT_PROTOCOL;

static UINT8 debug_support_guid[16] = {
    0x0c, 0x59, 0x55, 0x27, 0x3c, 0x6f, 0xfa, 0x42,
    0x9e, 0xa4, 0xa3, 0xba, 0x54, 0x3c, 0xda, 0x25
};

typedef struct {
    EFI_EVENT Event;
    volatile UINTN Count;
    volatile UINT64 Psr;
    volatile EFI_TPL Tpl;
} TEST_TIMER;

static EFI_BOOT_SERVICES *bs;
static UINT64 ticks_per_ms;
static TEST_TIMER at_callback;
static TEST_TIMER at_notify;
static TEST_TIMER nesting;
static volatile UINTN nested_higher;
static volatile UINTN nested_equal;
static volatile UINTN periodic_hits;

/*
 * Fills the registers that a tick could lose, loops until *Count is Wanted
 * or ar.itc is Deadline, and returns a bit for each group that has changed:
 * 0 stacked registers, 1 NaT bits, 2 r2-r15, 3 r16-r31 (bank 1), 4 f6-f15,
 * 5 predicates and branch registers, 6 application registers.
 */
UINT64 test_tick_registers(volatile UINTN *Count, UINTN Wanted,
                           UINT64 Deadline);
/* Changes the scratch registers, which a notification function may do. */
VOID test_clobber_scratch(VOID);

#define TEST_STACKED \
    "50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65," \
    "66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81," \
    "82,83,84,85,86,87,88,89,90,91,92,93,94,95,96,97," \
    "98,99,100,101,102,103,104,105,106,107,108,109,110,111,112,113," \
    "114,115,116,117,118,119,120,121,122,123,124,125,126"
#define TEST_STATIC "2,3,8,10,11,14,15"
#define TEST_BANK1 "16,17,18,19,21,22,23,24,25,26,27,28,29,30,31"
#define TEST_FLOAT "6,7,8,9,10,11,12,13,14,15"
#define TEST_PR "0x5a5a96963c3ca53b"
#define TEST_AR "0x5a5a123456789abc"

/* r42 and r43 are free, r44 has the result. */
#define TEST_CHECK(regs, base, bit) \
"    .irp n, " regs "\n" \
"    movl r42 = " base " + \\n\n" \
"    ;;\n" \
"    cmp.ne p6, p0 = r42, r\\n\n" \
"    ;;\n" \
"(p6) or r44 = " bit ", r44\n" \
"    tnat.nz p6, p0 = r\\n\n" \
"    ;;\n" \
"(p6) or r44 = 2, r44\n" \
"    ;;\n" \
"    .endr\n"

#define TEST_CHECK_AR(ar, bit) \
"    mov.m r43 = " ar "\n" \
"    ;;\n" \
"    cmp.ne p6, p0 = r42, r43\n" \
"    ;;\n" \
"(p6) or r44 = " bit ", r44\n" \
"    ;;\n"

__asm__(
"    .text\n"
"    .align 32\n"
"    .global test_tick_registers#\n"
"    .proc test_tick_registers#\n"
"    .explicit\n"
"test_tick_registers:\n"
"    alloc r35 = ar.pfs, 3, 93, 0, 0\n"
"    mov r36 = pr\n"
"    ;;\n"
"    mov.m r37 = ar.unat\n"
"    mov.i r38 = ar.lc\n"
"    adds r39 = -16, sp\n"
"    mov r44 = r0\n"
"    ;;\n"
"    mov.m r45 = ar.fpsr\n"
"    mov r42 = -1\n"
"    ;;\n"
"    st8 [r39] = r42\n"
"    ;;\n"
"    mov.m ar.unat = r42\n"
"    ;;\n"
"    ld8.fill r127 = [r39]\n"
"    ;;\n"
"    ld8.fill r9 = [r39]\n"
"    ;;\n"
"    ld8.fill r20 = [r39]\n"
"    ;;\n"
"    movl r42 = " TEST_AR "\n"
"    ;;\n"
"    mov.m ar.unat = r42\n"
"    ;;\n"
"    mov.m ar.ccv = r42\n"
"    ;;\n"
"    mov.m ar.csd = r42\n"
"    mov.i ar.lc = r42\n"
"    ;;\n"
"    mov b6 = r42\n"
"    ;;\n"
"    mov b7 = r42\n"
"    ;;\n"
"    .irp n, " TEST_FLOAT "\n"
"    movl r42 = 0x4444000000000000 + \\n\n"
"    ;;\n"
"    setf.sig f\\n = r42\n"
"    ;;\n"
"    .endr\n"
"    .irp n, " TEST_STATIC "," TEST_BANK1 "\n"
"    movl r\\n = 0x1111000000000000 + \\n\n"
"    ;;\n"
"    .endr\n"
"    .irp n, " TEST_STACKED "\n"
"    movl r\\n = 0x2222000000000000 + \\n\n"
"    ;;\n"
"    .endr\n"
"    movl r42 = " TEST_PR "\n"
"    ;;\n"
"    mov pr = r42, -1\n"
"    ;;\n"
"1:\n"
"    ld8.acq r42 = [r32]\n"
"    mov.m r43 = ar.itc\n"
"    ;;\n"
"    cmp.ltu p6, p0 = r42, r33\n"
"    ;;\n"
"(p6) cmp.ltu p6, p0 = r43, r34\n"
"    ;;\n"
"(p6) br.cond.sptk.few 1b\n"
"    ;;\n"
"    mov r43 = pr\n"
"    movl r42 = " TEST_PR "\n"
"    ;;\n"
"    cmp.ne p6, p0 = r42, r43\n"
"    ;;\n"
"(p6) or r44 = 32, r44\n"
"    ;;\n"
TEST_CHECK(TEST_STACKED, "0x2222000000000000", "1")
TEST_CHECK(TEST_STATIC, "0x1111000000000000", "4")
TEST_CHECK(TEST_BANK1, "0x1111000000000000", "8")
"    .irp n, 9,20,127\n"
"    tnat.z p6, p0 = r\\n\n"
"    ;;\n"
"(p6) or r44 = 2, r44\n"
"    ;;\n"
"    .endr\n"
"    .irp n, " TEST_FLOAT "\n"
"    movl r42 = 0x4444000000000000 + \\n\n"
"    getf.sig r43 = f\\n\n"
"    ;;\n"
"    cmp.ne p6, p0 = r42, r43\n"
"    ;;\n"
"(p6) or r44 = 16, r44\n"
"    ;;\n"
"    .endr\n"
"    movl r42 = " TEST_AR "\n"
"    mov r43 = b6\n"
"    ;;\n"
"    cmp.ne p6, p0 = r42, r43\n"
"    mov r43 = b7\n"
"    ;;\n"
"    cmp.ne.or.andcm p6, p0 = r42, r43\n"
"    ;;\n"
"(p6) or r44 = 32, r44\n"
"    mov.i r43 = ar.lc\n"
"    ;;\n"
"    cmp.ne p6, p0 = r42, r43\n"
"    mov.i r43 = ar.pfs\n"
"    ;;\n"
"    cmp.ne.or.andcm p6, p0 = r35, r43\n"
"    ;;\n"
"(p6) or r44 = 64, r44\n"
"    ;;\n"
TEST_CHECK_AR("ar.unat", "64")
TEST_CHECK_AR("ar.ccv", "64")
TEST_CHECK_AR("ar.csd", "64")
"    mov r42 = r45\n"
"    ;;\n"
TEST_CHECK_AR("ar.fpsr", "64")
"    mov.m ar.unat = r37\n"
"    mov.i ar.lc = r38\n"
"    mov r8 = r44\n"
"    ;;\n"
"    mov.i ar.pfs = r35\n"
"    mov pr = r36, -1\n"
"    ;;\n"
"    br.ret.sptk.many b0\n"
"    ;;\n"
"    .endp test_tick_registers#\n"
"    .global test_clobber_scratch#\n"
"    .proc test_clobber_scratch#\n"
"test_clobber_scratch:\n"
"    .irp n, 2,3,8,9,10,11,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,"
"30,31\n"
"    mov r\\n = \\n\n"
"    ;;\n"
"    .endr\n"
"    .irp n, " TEST_FLOAT "\n"
"    setf.sig f\\n = r\\n\n"
"    ;;\n"
"    .endr\n"
"    mov.m ar.ccv = r31\n"
"    ;;\n"
"    mov.m ar.csd = r31\n"
"    mov b6 = r31\n"
"    ;;\n"
"    mov b7 = r31\n"
"    ;;\n"
/* p6-p15 */
"    mov pr = r0, 0xffc0\n"
"    ;;\n"
"    invala\n"
"    br.ret.sptk.many b0\n"
"    ;;\n"
"    .endp test_clobber_scratch#\n"
"    .default\n"
);

static UINT64 read_itc(VOID)
{
    UINT64 value;

    __asm__ volatile ("mov %0 = ar.itc;;" : "=r"(value) : : "memory");
    return value;
}

static UINT64 read_psr(VOID)
{
    UINT64 value;

    __asm__ volatile ("mov %0 = psr;;" : "=r"(value) : : "memory");
    return value;
}

/* These two call no service: only an interrupt can change *Count. */
static BOOLEAN wait_count(volatile UINTN *Count, UINTN Wanted)
{
    UINT64 start = read_itc();

    while (*Count < Wanted) {
        if (read_itc() - start > TEST_DEADLINE_MS * ticks_per_ms) {
            return 0;
        }
    }
    return 1;
}

static VOID wait_ms(UINTN Milliseconds)
{
    UINT64 start = read_itc();

    while (read_itc() - start < Milliseconds * ticks_per_ms) {
    }
}

static __attribute__((noinline)) UINT64 use_register_stack(UINT64 Depth,
                                                           UINT64 Value)
{
    UINT64 a = Value * 3U + Depth;
    UINT64 b = Value ^ (Depth << 7);
    UINT64 c = Depth == 0 ? 0 : use_register_stack(Depth - 1U, a + b);

    return a + b * c;
}

static VOID count_event(EFI_EVENT Event, VOID *Context)
{
    TEST_TIMER *timer = (TEST_TIMER *)Context;
    UINT64 psr = read_psr();
    EFI_TPL tpl = bs->RaiseTPL(TPL_HIGH_LEVEL);

    (void)Event;
    bs->RestoreTPL(tpl);
    timer->Psr = psr;
    timer->Tpl = tpl;
    (void)use_register_stack(40U, psr);
    test_clobber_scratch();
    timer->Count++;
}

/* At TPL_CALLBACK, while both periodic events expire. */
static VOID nest_event(EFI_EVENT Event, VOID *Context)
{
    UINTN callbacks = at_callback.Count;
    UINTN notifies = at_notify.Count;

    (void)Event;
    (void)wait_count(&at_notify.Count, notifies + 3U);
    nested_higher = at_notify.Count - notifies;
    nested_equal = at_callback.Count - callbacks;
    ((TEST_TIMER *)Context)->Count++;
}

static VOID periodic_callback(VOID *SystemContext)
{
    (void)SystemContext;
    (void)use_register_stack(40U, periodic_hits);
    periodic_hits++;
}

static BOOLEAN start_periodic(TEST_TIMER *Timer, EFI_TPL Tpl, UINTN Ms)
{
    return bs->CreateEvent(EVT_TIMER | EVT_NOTIFY_SIGNAL, Tpl, count_event,
                           Timer, &Timer->Event) == EFI_SUCCESS &&
           bs->SetTimer(Timer->Event, TEST_TIMER_PERIODIC,
                        Ms * TEST_100NS_PER_MS) == EFI_SUCCESS;
}

static UINT64 registers_across_ticks(VOID)
{
    UINTN wanted = at_callback.Count + TEST_REGISTER_TICKS;
    UINT64 changed = test_tick_registers(
        &at_callback.Count, wanted,
        read_itc() + TEST_DEADLINE_MS * ticks_per_ms);

    return at_callback.Count >= wanted ? changed : ~0ULL;
}

static VOID test_notify(IA64_TEST_CONTEXT *Context)
{
    const UINT64 mask = TEST_PSR_IC | TEST_PSR_I | TEST_PSR_TRANSLATED;
    UINT64 changed;

    ia64_test_check(Context, "notify-without-service-call",
                    wait_count(&at_callback.Count, 5U) &&
                    wait_count(&at_notify.Count, 5U),
                    at_callback.Count, "no-notification");
    ia64_test_check(Context, "notify-context",
                    at_callback.Tpl == TPL_CALLBACK &&
                    at_notify.Tpl == TPL_NOTIFY &&
                    (at_callback.Psr & mask) == (TEST_PSR_IC | TEST_PSR_I),
                    at_callback.Psr, "tpl-or-psr");
    changed = registers_across_ticks();
    ia64_test_check(Context, "registers-preserved", changed == 0, changed,
                    "register-group-changed");
}

static VOID test_one_shot(IA64_TEST_CONTEXT *Context)
{
    TEST_TIMER once = { NULL, 0, 0, 0 };
    UINT64 start;
    UINT64 elapsed;
    BOOLEAN ok;

    ok = bs->CreateEvent(EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_NOTIFY,
                         count_event, &once, &once.Event) == EFI_SUCCESS;
    start = read_itc();
    ok = ok && bs->SetTimer(once.Event, TEST_TIMER_RELATIVE,
                            20U * TEST_100NS_PER_MS) == EFI_SUCCESS &&
         wait_count(&once.Count, 1U);
    elapsed = read_itc() - start;
    wait_ms(50U);
    ok = ok && once.Count == 1U && elapsed >= 19U * ticks_per_ms;
    ok = bs->CloseEvent(once.Event) == EFI_SUCCESS && ok;
    ia64_test_check(Context, "one-shot", ok, elapsed / ticks_per_ms,
                    "count-or-time");
}

static VOID test_tpl(IA64_TEST_CONTEXT *Context)
{
    UINTN callbacks;
    UINTN notifies;
    UINT64 raised;
    BOOLEAN ok;
    EFI_TPL old;

    old = bs->RaiseTPL(TPL_CALLBACK);
    callbacks = at_callback.Count;
    ok = wait_count(&at_notify.Count, at_notify.Count + 5U) &&
         at_callback.Count == callbacks && (read_psr() & TEST_PSR_I) != 0;
    bs->RestoreTPL(old);
    ok = ok && at_callback.Count != callbacks;
    ia64_test_check(Context, "tpl-callback", ok, at_callback.Count,
                    "wrong-events-ran");

    old = bs->RaiseTPL(TPL_HIGH_LEVEL);
    raised = read_psr();
    callbacks = at_callback.Count;
    notifies = at_notify.Count;
    wait_ms(50U);
    ok = (raised & TEST_PSR_I) == 0 && at_callback.Count == callbacks &&
         at_notify.Count == notifies;
    bs->RestoreTPL(old);
    ok = ok && at_callback.Count != callbacks &&
         at_notify.Count != notifies && (read_psr() & TEST_PSR_I) != 0;
    ia64_test_check(Context, "tpl-high-level", ok, raised,
                    "interrupts-or-events");

    ok = bs->CreateEvent(EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK,
                         nest_event, &nesting, &nesting.Event) ==
             EFI_SUCCESS &&
         bs->SetTimer(nesting.Event, TEST_TIMER_RELATIVE,
                      TEST_100NS_PER_MS) == EFI_SUCCESS &&
         wait_count(&nesting.Count, 1U) && nested_higher >= 3U &&
         nested_equal == 0;
    ok = bs->CloseEvent(nesting.Event) == EFI_SUCCESS && ok;
    ia64_test_check(Context, "notify-nests", ok,
                    nested_higher << 32 | nested_equal, "nested-events");
}

/*
 * A loader that turns translation on before it has its own IVT: the tick
 * uses no data address then, and the events wait for physical mode, which
 * boot services need (EFI 1.10 2.3.3).
 */
static VOID test_translated(IA64_TEST_CONTEXT *Context)
{
    UINTN count = at_callback.Count;
    UINT64 itm;
    UINT64 itm_after;
    UINT64 end;
    BOOLEAN ok;

    __asm__ volatile ("mov %0 = cr.itm;;" : "=r"(itm));
    end = read_itc() + 50U * ticks_per_ms;
    /* No memory reference between the two: nothing maps the image. */
    __asm__ volatile (
        "ssm psr.dt;;\n"
        "srlz.d;;\n"
        "1:\n"
        "mov r14 = ar.itc;;\n"
        "cmp.ltu p6, p0 = r14, %0;;\n"
        "(p6) br.cond.sptk.few 1b;;\n"
        "rsm psr.dt;;\n"
        "srlz.d;;\n"
        : : "r"(end) : "r14", "p6", "memory");
    ok = at_callback.Count - count <= 1U;
    __asm__ volatile ("mov %0 = cr.itm;;" : "=r"(itm_after));
    ok = ok && itm_after - itm >= 40U * ticks_per_ms &&
         wait_count(&at_callback.Count, count + 5U);
    ia64_test_check(Context, "translated-image", ok, itm_after - itm,
                    "tick-or-events");
}

/* An image whose loop is mostly firmware code still gets its events. */
static VOID test_service_loop(IA64_TEST_CONTEXT *Context)
{
    UINTN wanted = at_callback.Count + 5U;
    UINT64 start = read_itc();
    EFI_STATUS status = EFI_SUCCESS;

    while (status == EFI_SUCCESS && at_callback.Count < wanted &&
           read_itc() - start < TEST_DEADLINE_MS * ticks_per_ms) {
        VOID *pool;

        status = bs->AllocatePool(2U, 64U, &pool);
        if (status == EFI_SUCCESS) {
            status = bs->FreePool(pool);
        }
    }
    ia64_test_check(Context, "service-loop",
                    status == EFI_SUCCESS && at_callback.Count >= wanted,
                    status, "no-notification");
}

/*
 * EFI 1.10 16.2: the periodic callback may share the interrupt of the EFI
 * time base, which it must not take away from the firmware.
 */
static VOID test_debug_periodic(IA64_TEST_CONTEXT *Context)
{
    TEST_DEBUG_SUPPORT_PROTOCOL *debug;
    UINT64 changed = ~0ULL;
    BOOLEAN ok;

    ok = bs->LocateProtocol(debug_support_guid, NULL, (VOID **)&debug) ==
             EFI_SUCCESS &&
         debug->RegisterPeriodicCallback(debug, 0, periodic_callback) ==
             EFI_SUCCESS;
    if (ok) {
        ok = wait_count(&periodic_hits, 5U) &&
             wait_count(&at_callback.Count, at_callback.Count + 5U);
        changed = registers_across_ticks();
        ok = debug->RegisterPeriodicCallback(debug, 0, NULL) ==
                 EFI_SUCCESS && ok && changed == 0;
    }
    if (ok) {
        UINTN hits = periodic_hits;

        ok = wait_count(&at_callback.Count, at_callback.Count + 5U) &&
             periodic_hits == hits;
    }
    ia64_test_check(Context, "debug-periodic-callback", ok, changed,
                    "callback-or-events");
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    IA64_TEST_CONTEXT context = { SystemTable, "timer", 0, 0, 0 };
    UINTN i;

    (void)ImageHandle;
    bs = SystemTable->BootServices;
    /* The shortest: Stall only promises "at least". */
    ticks_per_ms = ~0ULL;
    for (i = 0; i < 10U; i++) {
        UINT64 start = read_itc();
        UINT64 elapsed;

        (void)bs->Stall(5000U);
        elapsed = (read_itc() - start) / 5U;
        ticks_per_ms = elapsed < ticks_per_ms ? elapsed : ticks_per_ms;
    }

    if (!start_periodic(&at_callback, TPL_CALLBACK, 2U) ||
        !start_periodic(&at_notify, TPL_NOTIFY, 2U)) {
        ia64_test_fail(&context, "notify-without-service-call",
                       EFI_DEVICE_ERROR, "create-event");
        ia64_test_done(&context);
        return EFI_DEVICE_ERROR;
    }
    test_notify(&context);
    test_tpl(&context);
    test_translated(&context);
    test_service_loop(&context);
    test_debug_periodic(&context);
    test_one_shot(&context);
    (void)bs->CloseEvent(at_callback.Event);
    (void)bs->CloseEvent(at_notify.Event);
    ia64_test_done(&context);

    /* The watchdog resets the platform under an image that hangs. */
    (void)bs->SetWatchdogTimer(1U, 0x10000U, 0, NULL);
    for (;;) {
        __asm__ volatile ("hint @pause" ::: "memory");
    }
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
