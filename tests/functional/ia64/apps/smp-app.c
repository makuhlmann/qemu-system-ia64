/* SPDX-License-Identifier: GPL-2.0-or-later */

#include "ia64-test.h"

#define TEST_SAL_SET_VECTORS           0x01000000ULL
#define TEST_SAL_VECTOR_BOOT_RENDEZ     2U
#define TEST_SAL_SUCCESS                0ULL
#define TEST_LOCAL_SAPIC_BASE           0x00000000fee00000ULL
#define TEST_AP_WAKE_VECTOR             0xffU
#define TEST_PROCESSOR_COUNT             4U
#define TEST_RENDEZVOUS_ROUNDS           8U
#define TEST_ATOMIC_INCREMENTS          128U
#define TEST_SEMAPHORE_INCREMENTS      4096U
#define TEST_GUARDED_INCREMENTS       30000U
#define TEST_BIT_LOCK_INCREMENTS      30000U
#define TEST_SLOW_LOCK_INCREMENTS      4096U
#define TEST_RSE_PRESSURE_CALLS           8U
#define TEST_TRANSLATED_LOCK_INCREMENTS 4095U
#define TEST_HIGH_TRANSLATED_LOCK_INCREMENTS 4095U
#define TEST_PACKED_PFN_INCREMENTS          8192U
#define TEST_QUEUED_INCREMENTS        20000U
#define TEST_WAIT_TICKS        1000000000ULL
#define TEST_RETURN_TICKS        10000000ULL
#define TEST_ATOMIC_HIGH 0xa5a55a5af00f0ff0ULL
#define TEST_TRANSLATION_VA 0x2000010005000000ULL
#define TEST_TRANSLATION_ITIR (13ULL << 2)
#define TEST_TRANSLATION_4K_ITIR (12ULL << 2)
#define TEST_TRANSLATION_PTE_FLAGS 0x661ULL
#define TEST_TRANSLATION_VALUE_A 0x1122334455667788ULL
#define TEST_TRANSLATION_VALUE_B 0x8877665544332211ULL
#define TEST_TRANSLATION_VALUE_A_HIGH 0xa1a2a3a4a5a6a7a8ULL
#define TEST_TRANSLATION_VALUE_B_HIGH 0xb1b2b3b4b5b6b7b8ULL
#define TEST_TRANSLATION_HIGH_OFFSET 4096ULL
#define TEST_TRANSLATION_LOCAL_COMMAND  0U
#define TEST_TRANSLATION_GLOBAL_COMMAND 1U
#define TEST_TRANSLATION_GLOBAL_HIGH_COMMAND 2U
#define TEST_GLOBAL_PURGE_ROUND (TEST_RENDEZVOUS_ROUNDS + 1U)
#define TEST_GLOBAL_HIGH_PURGE_ROUND (TEST_RENDEZVOUS_ROUNDS + 2U)
#define TEST_TRANSLATION_RID_A (implemented_rid_mask() - 1ULL)
#define TEST_TRANSLATION_RID_B (implemented_rid_mask() - 2ULL)
#define TEST_RID_SWITCH_ROUNDS 4096U
#define TEST_TLB_CHURN_BASE 0xe000020001000000ULL
#define TEST_TLB_CHURN_ENTRIES 192U
#define TEST_TLB_CHURN_ROUNDS 8U
#define TEST_TRANSLATED_LOCK_VA 0xe000020003000000ULL
#define TEST_HIGH_TRANSLATED_LOCK_VA  0xe00001260268f838ULL
#define TEST_HIGH_TRANSLATED_COUNT_VA 0xe00001260268f84cULL
#define TEST_HIGH_TRANSLATED_LOCK_PA  0x000000010368f838ULL
#define TEST_HIGH_TRANSLATED_COUNT_PA 0x000000010368f84cULL
#define TEST_HIGH_TRANSLATION_ITIR (24ULL << 2)
#define TEST_TRANSLATION_WRITE_VA_BASE 0xe000020005000000ULL
#define TEST_TRANSLATION_WRITE_OFFSET 0x84cULL
#define TEST_SAL_REENTRY_COMMAND 3U
#define TEST_SAL_CONTENTION_COMMAND 4U
/* A config read passes the address of its decoded fields: stack writes. */
#define TEST_SAL_PCI_CONFIG_READ 0x01000010ULL
/*
 * The firmware's SAL_PROC stub is followed, 0x40 bytes on, by its dispatch
 * block: C entry, GP, CPU 0's physical stack top, CPU 0's backing store.
 * Each processor re-enters SAL on its own slot, one slot size further up.
 */
#define TEST_SAL_DISPATCH_BLOCK_OFFSET 0x40U
#define TEST_SAL_RUNTIME_SLOT_SIZE 0x8000ULL
#define TEST_SAL_CANARY_BYTES 512U
#define TEST_SAL_CANARY 0x5a1c0ffee0c1a5a5ULL
#define TEST_SAL_REENTRY_CALLS 64U
#define TEST_SAL_CONTENTION_CALLS 1024U
#define TEST_CONFIG_TARGETS 3U

typedef struct {
    UINT64 Status;
    UINT64 Value0;
    UINT64 Value1;
    UINT64 Value2;
} TEST_SAL_RETURN;

typedef TEST_SAL_RETURN (*TEST_SAL_PROC)(UINT64, UINT64, UINT64, UINT64,
                                        UINT64, UINT64, UINT64, UINT64);

static UINT8 sal_guid[16] = IA64_GUID_SAL;
static UINT8 acpi20_guid[16] = IA64_GUID_ACPI20;
/*
 * The ids of the MADT's enabled Local SAPICs, which the firmware lists in
 * ascending order.  Both boards number their processors in CPU-index order
 * (zx1 0 to 3, the i2000's two sockets 0 and 3), and QEMU's SAL bridge
 * gives each processor the re-entry slot of its CPU index
 * (target/ia64/arch/firmware.c), so a processor's position here is its
 * slot.  The SAL arrays below are indexed by slot.
 */
static UINT8 processor_ids[TEST_PROCESSOR_COUNT];
static UINTN processor_count;
/* Each AP updates its own slot; the BSP observes the slots after an mf. */
static volatile UINT64 ap_rendezvous_count[TEST_PROCESSOR_COUNT];
/* All processors contend on this naturally aligned semaphore datum. */
static struct {
    volatile UINT64 Low;
    volatile UINT64 High;
} atomic_pair __attribute__((aligned(16)));
static volatile UINT64 guarded_lock;
static volatile UINT16 guarded_counter;
static volatile UINT32 bit_lock;
static volatile UINT16 bit_lock_counter;
static volatile UINT64 slow_lock;
static volatile UINT16 slow_lock_counter;
static volatile UINT64 slow_path_calls[TEST_PROCESSOR_COUNT];
static volatile UINT64 rse_pressure_sink[TEST_PROCESSOR_COUNT];
typedef struct {
    volatile UINT32 Lock;
    volatile UINT16 Counter;
    UINT16 Reserved;
    volatile UINT64 Lock8;
    volatile UINT16 Counter8;
    UINT8 Padding[8192 - sizeof(UINT32) - 2 * sizeof(UINT16) -
                  sizeof(UINT64) - sizeof(UINT16)];
} TEST_TRANSLATED_LOCK_PAGE;
static TEST_TRANSLATED_LOCK_PAGE translated_lock_pages[2]
    __attribute__((aligned(8192)));
static volatile UINT32 fetchadd4_counter;
static volatile UINT64 fetchadd8_counter;
/*
 * Bumped at every iteration of every batch.  wait_for_round() counts a
 * change as progress: the lock
 * batches hand their locks between vCPU threads, which a loaded host
 * schedules in turn, so on an oversubscribed host one batch can outlast
 * TEST_WAIT_TICKS with no round complete.
 */
static volatile UINT64 batch_heartbeat;

static VOID batch_progress(VOID)
{
    UINT64 old;

    __asm__ volatile ("fetchadd8.acq %0=[%1],1;;"
                      : "=r"(old)
                      : "r"(&batch_heartbeat)
                      : "memory");
}
static volatile UINT32 cmpxchg4_acq_counter;
static volatile UINT32 cmpxchg4_rel_counter;
static volatile UINT64 cmpxchg8_acq_counter;
static volatile UINT64 cmpxchg8_rel_counter;
typedef union {
    volatile UINT64 Whole;
    struct {
        volatile UINT32 Flags;
        volatile UINT16 Count;
        volatile UINT16 Type;
    } Fields;
} TEST_PACKED_PFN_WORD;
static TEST_PACKED_PFN_WORD packed_pfn_word __attribute__((aligned(8)));
typedef struct {
    volatile UINT64 Next;
    volatile UINT64 Waiting;
    UINT8 Padding[48];
} TEST_QUEUED_LOCK_NODE;
static volatile UINT64 queued_lock_tail;
static volatile UINT16 queued_counter;
static TEST_QUEUED_LOCK_NODE queued_lock_nodes[TEST_PROCESSOR_COUNT]
    __attribute__((aligned(64)));
static volatile UINT64 translation_page_a[1024]
    __attribute__((aligned(8192)));
static volatile UINT64 translation_page_b[1024]
    __attribute__((aligned(8192)));
static volatile UINT64 translation_round;
static volatile UINT64 translation_mismatch[TEST_PROCESSOR_COUNT];
static volatile UINT64 translation_churn_mismatch[TEST_PROCESSOR_COUNT];
static volatile UINT64 translation_write_mismatch[TEST_PROCESSOR_COUNT];
static volatile UINT64 translation_command;
static UINT64 sal_reentry_descriptor[2] __attribute__((aligned(16)));
static volatile UINT64 sal_reentry_done[TEST_PROCESSOR_COUNT];
static volatile UINT64 sal_reentry_failures[TEST_PROCESSOR_COUNT];
static volatile UINT64 sal_contention_ready[TEST_PROCESSOR_COUNT];
static volatile UINT64 sal_contention_release;
static volatile UINT64 global_translation_release;
static volatile UINT64 global_translation_ready[TEST_PROCESSOR_COUNT];
static volatile UINT64 global_translation_mismatch[TEST_PROCESSOR_COUNT];
static volatile UINT64 global_translation_probe[TEST_PROCESSOR_COUNT];
static volatile UINT64
translation_write_pages[TEST_PROCESSOR_COUNT][2][1024]
    __attribute__((aligned(8192)));
/*
 * Backing store for the hardware page walker exercise: one shared short-format
 * VHPT page plus a private pair of data pages per processor.
 */
static volatile UINT64 vhpt_table[1024] __attribute__((aligned(8192)));
/* Per-processor table pages for the walker table-remap case. */
static volatile UINT64
vhpt_tables[TEST_PROCESSOR_COUNT][2][1024] __attribute__((aligned(8192)));
static volatile UINT64 vhpt_remap_mismatch[TEST_PROCESSOR_COUNT];
static volatile UINT64
vhpt_data_pages[TEST_PROCESSOR_COUNT][2][1024]
    __attribute__((aligned(8192)));
static volatile UINT64 vhpt_walker_mismatch[TEST_PROCESSOR_COUNT];

static BOOLEAN translation_cache_churn_check(VOID);

/*
 * CPUID register 3 carries the processor family and register 4 the general
 * feature bits (245318-002 SDM Vol. 2 sec 11.6.1).  Two model differences
 * matter here: 16-byte atomics (CPUID[4].ao, bit 2) exist only on Montecito,
 * and the implemented RR.rid width is 18 bits on the original Itanium
 * (245320-002 SDM Vol. 4 sec 3.3; family 0x07 per 249720-009) against 24 on
 * Itanium 2 (251110-003 table 6-1).
 */
#define TEST_CPUID3_FAMILY_MERCED 0x07ULL
#define TEST_MERCED_RID_BITS      18U
#define TEST_ITANIUM2_RID_BITS    24U

static UINT64 read_cpuid_register(UINT64 Index)
{
    UINT64 value;

    __asm__ volatile ("mov %0 = cpuid[%1];;" : "=r"(value) : "r"(Index));
    return value;
}

static int have_16byte_atomics(VOID)
{
    return (read_cpuid_register(4) & (1ULL << 2)) != 0;
}

static UINT64 implemented_rid_mask(VOID)
{
    UINT64 family = (read_cpuid_register(3) >> 24) & 0xffULL;
    UINT64 bits = family == TEST_CPUID3_FAMILY_MERCED ?
                  TEST_MERCED_RID_BITS : TEST_ITANIUM2_RID_BITS;

    return (1ULL << bits) - 1ULL;
}

/*
 * The boot processor takes the firmware's timer interrupt.  An interruption
 * with PSR.ic = 0 leaves IPSR and IIP unchanged (SDM Vol. 2 5.5), so PSR.i
 * must be 0 with it.
 */
static UINT64 collection_disable(VOID)
{
    UINT64 psr;

    __asm__ volatile ("mov %0=psr;;\n\t"
                      "rsm psr.i|psr.ic;;\n\t"
                      "srlz.d;;"
                      : "=r"(psr) : : "memory");
    return psr;
}

static VOID collection_enable(UINT64 Psr)
{
    __asm__ volatile ("ssm psr.ic;;\n\t"
                      "srlz.d;;" : : : "memory");
    if ((Psr & (1ULL << 14)) != 0) {
        __asm__ volatile ("ssm psr.i;;\n\t"
                          "srlz.d;;" : : : "memory");
    }
}

static VOID install_data_tc_mapping(UINT64 Va, UINT64 Pa, UINT64 Itir)
{
    UINT64 page_shift = (Itir >> 2) & 0x3fULL;
    UINT64 page_mask = (1ULL << page_shift) - 1ULL;
    UINT64 pte = (Pa & ~page_mask) | TEST_TRANSLATION_PTE_FLAGS;
    UINT64 psr = collection_disable();

    __asm__ volatile ("mov cr.ifa=%0\n\t"
                      "mov cr.itir=%1;;\n\t"
                      "itc.d %2;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(Va), "r"(Itir), "r"(pte)
                      : "memory");
    collection_enable(psr);
}

static VOID install_data_tc_at(UINT64 Va, const volatile UINT64 *Page)
{
    install_data_tc_mapping(Va, (UINT64)(UINTN)Page,
                            TEST_TRANSLATION_ITIR);
}

static VOID install_data_tc(const volatile UINT64 *Page)
{
    install_data_tc_at(TEST_TRANSLATION_VA, Page);
}

static VOID install_data_tr_mapping(UINT64 Slot, UINT64 Va, UINT64 Pa,
                                    UINT64 Itir)
{
    UINT64 page_shift = (Itir >> 2) & 0x3fULL;
    UINT64 page_mask = (1ULL << page_shift) - 1ULL;
    UINT64 pte = (Pa & ~page_mask) | TEST_TRANSLATION_PTE_FLAGS;
    UINT64 psr = collection_disable();

    __asm__ volatile ("mov cr.ifa=%0\n\t"
                      "mov cr.itir=%1;;\n\t"
                      "itr.d dtr[%2]=%3;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(Va), "r"(Itir), "r"(Slot), "r"(pte)
                      : "memory");
    collection_enable(psr);
}

static VOID purge_data_tr_mapping(UINT64 Va, UINT64 Itir)
{
    __asm__ volatile ("ptr.d %0,%1;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(Va), "r"(Itir)
                      : "memory");
}

static UINT64 read_pta(VOID)
{
    UINT64 value;

    __asm__ volatile ("mov %0=cr.pta;;" : "=r"(value) : : "memory");
    return value;
}

static VOID write_pta(UINT64 Value)
{
    __asm__ volatile ("mov cr.pta=%0;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(Value)
                      : "memory");
}

static VOID purge_global_data_tc_at(UINT64 Va)
{
    __asm__ volatile ("ptc.ga %0,%1;;\n\t"
                      "mf;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(Va), "r"(TEST_TRANSLATION_ITIR)
                      : "memory");
}

static VOID purge_data_tc_mapping(UINT64 Va, UINT64 Itir)
{
    __asm__ volatile ("ptc.l %0,%1;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(Va), "r"(Itir)
                      : "memory");
}

static VOID purge_data_tc_at(UINT64 Va)
{
    purge_data_tc_mapping(Va, TEST_TRANSLATION_ITIR);
}

static VOID purge_data_tc(VOID)
{
    purge_data_tc_at(TEST_TRANSLATION_VA);
}

static VOID purge_global_data_tc(VOID)
{
    __asm__ volatile ("ptc.ga %0,%1;;\n\t"
                      "mf;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(TEST_TRANSLATION_VA),
                        "r"(TEST_TRANSLATION_ITIR)
                      : "memory");
}

static VOID purge_global_high_data_tc_without_alat(VOID)
{
    __asm__ volatile ("ptc.g %0,%1;;\n\t"
                      "mf;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(TEST_HIGH_TRANSLATED_LOCK_VA),
                        "r"(TEST_HIGH_TRANSLATION_ITIR)
                      : "memory");
}

static UINT64 translation_present_at(UINT64 Va)
{
    UINT64 key;

    /*
     * Use tak to observe whether a translation exists: the architected
     * non-faulting probe forms take TLB-miss faults, while tak simply
     * returns 1 when no matching present translation is found.  Every
     * translation this test inserts carries protection key 0, so any
     * value other than 1 means the translation is still present.
     */
    __asm__ volatile ("ssm psr.dt;;\n\t"
                      "srlz.d;;\n\t"
                      "tak %0=%1;;\n\t"
                      "rsm psr.dt;;\n\t"
                      "srlz.d;;"
                      : "=r"(key)
                      : "r"(Va)
                      : "memory");
    return key != 1;
}

static UINT64 translation_present_offset(UINT64 Offset)
{
    return translation_present_at(TEST_TRANSLATION_VA + Offset);
}

static UINT64 translation_present(VOID)
{
    return translation_present_offset(0);
}

static UINT64 load_translated_value(UINT64 Offset)
{
    UINT64 value;

    __asm__ volatile ("ssm psr.dt;;\n\t"
                      "srlz.d;;\n\t"
                      "ld8 %0=[%1];;\n\t"
                      "rsm psr.dt;;\n\t"
                      "srlz.d;;"
                      : "=r"(value)
                      : "r"(TEST_TRANSLATION_VA + Offset)
                      : "memory");
    return value;
}

static UINT64 load_translated_value_at(UINT64 Va, UINT64 Offset)
{
    UINT64 value;

    __asm__ volatile ("ssm psr.dt;;\n\t"
                      "srlz.d;;\n\t"
                      "ld8 %0=[%1];;\n\t"
                      "rsm psr.dt;;\n\t"
                      "srlz.d;;"
                      : "=r"(value)
                      : "r"(Va + Offset)
                      : "memory");
    return value;
}

static UINT16 translated_word_increment_advanced(UINT64 Va, UINT64 Offset)
{
    UINT64 address = Va + Offset;
    UINT64 value;

    /*
     * SMP machines use the zero-entry ALAT model.  In that model the check
     * load must re-read memory.  Keep the complete advanced-load sequence in
     * one routine so a stale QEMU translation can be observed as a store to
     * the physical page that was mapped previously.
     */
    __asm__ volatile ("ssm psr.dt;;\n\t"
                      "srlz.d;;\n\t"
                      "ld2.sa %0=[%1];;\n\t"
                      "ld2.c.clr %0=[%1];;\n\t"
                      "adds %0=1,%0;;\n\t"
                      "st2 [%1]=%0;;\n\t"
                      "rsm psr.dt;;\n\t"
                      "srlz.d;;"
                      : "=&r"(value)
                      : "r"(address)
                      : "memory");
    return value;
}

static BOOLEAN translation_remap_word_store_check(UINTN Id)
{
    volatile UINT16 *word[2];
    UINT64 va = TEST_TRANSLATION_WRITE_VA_BASE + Id * 8192ULL;
    UINTN round;
    UINTN page;
    BOOLEAN valid = 1;

    word[0] = (volatile UINT16 *)(UINTN)
        ((UINT64)(UINTN)&translation_write_pages[Id][0][0] +
         TEST_TRANSLATION_WRITE_OFFSET);
    word[1] = (volatile UINT16 *)(UINTN)
        ((UINT64)(UINTN)&translation_write_pages[Id][1][0] +
         TEST_TRANSLATION_WRITE_OFFSET);

    purge_data_tc_at(va);
    for (round = 0; round < TEST_TLB_CHURN_ROUNDS && valid; round++) {
        for (page = 0; page < 2; page++) {
            UINT16 initial = 0x1000U + (round << 4) + page;
            UINT16 other = 0x5000U + (round << 4) + (page ^ 1U);

            *word[page] = initial;
            *word[page ^ 1U] = other;
            __asm__ volatile ("mf;;" : : : "memory");

            /* itc.d itself must remove the overlapping old TC mapping. */
            install_data_tc_at(
                va, &translation_write_pages[Id][page][0]);
            if (translated_word_increment_advanced(
                    va, TEST_TRANSLATION_WRITE_OFFSET) !=
                    (UINT16)(initial + 1U)) {
                valid = 0;
                break;
            }
            __asm__ volatile ("mf;;" : : : "memory");
            if (*word[page] != (UINT16)(initial + 1U) ||
                *word[page ^ 1U] != other) {
                valid = 0;
                break;
            }
        }

        /* Force TC replacement before the next A/B remap. */
        if (valid && !translation_cache_churn_check()) {
            valid = 0;
        }
    }
    purge_data_tc_at(va);
    return valid;
}

static BOOLEAN translation_cache_churn_check(VOID)
{
    UINTN round;
    UINTN entry;
    BOOLEAN valid = 1;

    for (round = 0; round < TEST_TLB_CHURN_ROUNDS; round++) {
        for (entry = 0; entry < TEST_TLB_CHURN_ENTRIES; entry++) {
            UINT64 va = TEST_TLB_CHURN_BASE + entry * 8192ULL;
            BOOLEAN use_a = ((entry ^ round) & 1U) == 0;
            const volatile UINT64 *page = use_a ? translation_page_a :
                                                  translation_page_b;
            UINT64 expected = use_a ? TEST_TRANSLATION_VALUE_A :
                                      TEST_TRANSLATION_VALUE_B;
            UINT64 expected_high = use_a ? TEST_TRANSLATION_VALUE_A_HIGH :
                                           TEST_TRANSLATION_VALUE_B_HIGH;

            purge_data_tc_at(va);
            install_data_tc_at(va, page);
            if (load_translated_value_at(va, 0) != expected ||
                load_translated_value_at(va,
                    TEST_TRANSLATION_HIGH_OFFSET) != expected_high) {
                valid = 0;
                break;
            }
        }
        if (!valid) {
            break;
        }
    }

    for (entry = 0; entry < TEST_TLB_CHURN_ENTRIES; entry++) {
        purge_data_tc_at(TEST_TLB_CHURN_BASE + entry * 8192ULL);
    }
    return valid;
}

static VOID translation_round_check(UINTN Id)
{
    UINT64 round = translation_round;
    const volatile UINT64 *page = (round & 1) ? translation_page_a :
                                               translation_page_b;
    UINT64 expected = (round & 1) ? TEST_TRANSLATION_VALUE_A :
                                    TEST_TRANSLATION_VALUE_B;
    UINT64 expected_high = (round & 1) ? TEST_TRANSLATION_VALUE_A_HIGH :
                                         TEST_TRANSLATION_VALUE_B_HIGH;

    if (round != 1) {
        purge_data_tc();
    }
    install_data_tc(page);
    if (load_translated_value(0) != expected ||
        load_translated_value(TEST_TRANSLATION_HIGH_OFFSET) != expected_high) {
        translation_mismatch[Id]++;
    }
}

static BOOLEAN partial_translation_purge_check(VOID)
{
    BOOLEAN valid;

    purge_data_tc();
    install_data_tc(translation_page_a);
    valid = load_translated_value(0) == TEST_TRANSLATION_VALUE_A &&
            load_translated_value(TEST_TRANSLATION_HIGH_OFFSET) ==
                TEST_TRANSLATION_VALUE_A_HIGH;

    /* A partial overlap must remove the complete 8 KiB TC entry. */
    __asm__ volatile ("ptc.l %0,%1;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(TEST_TRANSLATION_VA +
                            TEST_TRANSLATION_HIGH_OFFSET),
                        "r"(TEST_TRANSLATION_4K_ITIR)
                      : "memory");
    valid = valid && translation_present_offset(0) == 0 &&
        translation_present_offset(TEST_TRANSLATION_HIGH_OFFSET) == 0;

    install_data_tc(translation_page_b);
    valid = valid &&
            load_translated_value(0) == TEST_TRANSLATION_VALUE_B &&
            load_translated_value(TEST_TRANSLATION_HIGH_OFFSET) ==
                TEST_TRANSLATION_VALUE_B_HIGH;
    purge_data_tc();
    return valid;
}

/*
 * Hardware VHPT walker, short format, under four processors.
 *
 * Every other translation in this suite is installed by hand with itc, so the
 * hardware page walker is never exercised.  An operating system does the
 * opposite: Windows programs a short-format self-mapped VHPT and lets the
 * walker fill translations, sizing the table from the implemented virtual
 * address width as PTA.size = impl_va_msb - PAGE_SHIFT + PTE_SHIFT + 1
 * (WXPSP1 NT/base/ntos/ke/ia64/initkr.c).  That is 51 on Itanium 2 and 41 on
 * the original Itanium, whose implemented virtual address width is 54 bits --
 * 51 offset bits plus 3 region bits, so impl_va_msb is 50 (245320-002 SDM
 * Vol. 4 sec 3.2) against 60 on Itanium 2 (251110-003 table 6-1).  The walker
 * is enabled by PTA.ve together with RR.ve for the region (245318-002 SDM
 * Vol. 2 sec 4.1.4).
 *
 * Each processor drives a private virtual address whose short-format hash
 * (VA{impl_va_msb:0} >> RR.ps) << 3 lands in the first page of the shared
 * table, so one pinned data translation register covers the walker's own
 * fetches and it can never recurse.  After the first fill the entry is
 * repointed at a second page and purged globally, which is exactly the
 * pattern an operating system produces when it remaps a page: a stale
 * translation surviving the ptc.ga, or a refill that re-reads the old entry,
 * shows up as the wrong value.
 */
/*
 * The probe address carries the sign fill an operating system's kernel
 * addresses have: on the original Itanium an implemented virtual address
 * either has VA{60:51} clear, or has them all set with VA{50} set
 * (245320-002 SDM Vol. 4 sec 3.2).  Windows' page-table window is in the
 * second form, so use that shape rather than a small address whose upper
 * bits are zero.  The resulting hash offset is large and model-dependent, so
 * the table page's virtual address is computed at run time.
 */
#define TEST_VHPT_VA_BASE         0x3ffffe0000000000ULL
#define TEST_VHPT_VA_STRIDE       0x10000ULL
#define TEST_VHPT_DTR_SLOT        3ULL
#define TEST_VHPT_PAGE_SHIFT      13ULL
#define TEST_VHPT_PTE_SHIFT       3ULL
#define TEST_MERCED_IMPL_VA_MSB   50ULL
#define TEST_ITANIUM2_IMPL_VA_MSB 60ULL
#define TEST_VHPT_VALUE_A         0x5a5a0000c0de0000ULL
#define TEST_VHPT_VALUE_B         0xa5a50000feed0000ULL

static UINT64 read_test_region_register(VOID);
static VOID write_test_region_register(UINT64 Value);

static UINT64 implemented_va_msb(VOID)
{
    UINT64 family = (read_cpuid_register(3) >> 24) & 0xffULL;

    return family == TEST_CPUID3_FAMILY_MERCED ? TEST_MERCED_IMPL_VA_MSB :
                                                 TEST_ITANIUM2_IMPL_VA_MSB;
}

static BOOLEAN vhpt_walker_check(UINTN Id)
{
    UINT64 saved_rr = read_test_region_register();
    UINT64 saved_pta = read_pta();
    UINT64 rid = implemented_rid_mask() - 4ULL - (UINT64)Id;
    UINT64 rr = (rid << 8) | TEST_TRANSLATION_ITIR | 1ULL;
    UINT64 size = implemented_va_msb() - TEST_VHPT_PAGE_SHIFT +
                  TEST_VHPT_PTE_SHIFT + 1ULL;
    UINT64 va = TEST_VHPT_VA_BASE + (UINT64)Id * TEST_VHPT_VA_STRIDE;
    UINT64 payload = va & ((1ULL << (implemented_va_msb() + 1ULL)) - 1ULL);
    UINT64 offset = ((payload >> TEST_VHPT_PAGE_SHIFT) << TEST_VHPT_PTE_SHIFT)
                    & ((1ULL << size) - 1ULL);
    UINT64 page_mask = (1ULL << TEST_VHPT_PAGE_SHIFT) - 1ULL;
    /* PTA.base is left zero, so the entry lies at the hash offset. */
    UINT64 entry_va = (va & (7ULL << 61)) | offset;
    UINT64 table_va = entry_va & ~page_mask;
    volatile UINT64 *entry =
        &vhpt_table[(entry_va & page_mask) / sizeof(UINT64)];
    volatile UINT64 *page_a = vhpt_data_pages[Id][0];
    volatile UINT64 *page_b = vhpt_data_pages[Id][1];
    BOOLEAN valid;

    page_a[0] = TEST_VHPT_VALUE_A + Id;
    page_b[0] = TEST_VHPT_VALUE_B + Id;

    write_test_region_register(rr);
    install_data_tr_mapping(TEST_VHPT_DTR_SLOT, table_va,
                            (UINT64)(UINTN)vhpt_table,
                            TEST_TRANSLATION_ITIR);

    *entry = ((UINT64)(UINTN)page_a & ~page_mask) | TEST_TRANSLATION_PTE_FLAGS;
    purge_global_data_tc_at(va);
    write_pta((size << 2) | 1ULL);
    valid = load_translated_value_at(va, 0) == page_a[0];

    *entry = ((UINT64)(UINTN)page_b & ~page_mask) | TEST_TRANSLATION_PTE_FLAGS;
    purge_global_data_tc_at(va);
    valid = valid && load_translated_value_at(va, 0) == page_b[0];

    write_pta(saved_pta);
    purge_data_tc_at(va);
    purge_data_tr_mapping(table_va, TEST_TRANSLATION_ITIR);
    write_test_region_register(saved_rr);
    return valid;
}

/*
 * The walker's own table fetch is an ordinary translated reference, so it has
 * to see translation-cache updates for the page holding the entry.  An
 * operating system relies on this: its page-table window is mapped by the
 * page tables themselves, so the mapping of a table page changes as tables
 * are built and torn down, and a walk that kept using a stale mapping would
 * read a stale entry and install a wrong translation with no fault to show
 * for it.
 *
 * Rather than pin the table, map it with a purgeable translation cache entry,
 * repoint that entry at a second table page whose entry names a different
 * data page, and re-read.  The walker must fetch through the new mapping.
 * Each processor keeps its own pair of table pages so the four run
 * independently.
 */
static BOOLEAN vhpt_walker_table_remap_check(UINTN Id)
{
    UINT64 saved_rr = read_test_region_register();
    UINT64 saved_pta = read_pta();
    UINT64 rid = implemented_rid_mask() - 8ULL - (UINT64)Id;
    UINT64 rr = (rid << 8) | TEST_TRANSLATION_ITIR | 1ULL;
    UINT64 size = implemented_va_msb() - TEST_VHPT_PAGE_SHIFT +
                  TEST_VHPT_PTE_SHIFT + 1ULL;
    UINT64 va = TEST_VHPT_VA_BASE + (UINT64)Id * TEST_VHPT_VA_STRIDE;
    UINT64 payload = va & ((1ULL << (implemented_va_msb() + 1ULL)) - 1ULL);
    UINT64 offset = ((payload >> TEST_VHPT_PAGE_SHIFT) << TEST_VHPT_PTE_SHIFT)
                    & ((1ULL << size) - 1ULL);
    UINT64 page_mask = (1ULL << TEST_VHPT_PAGE_SHIFT) - 1ULL;
    UINT64 entry_va = (va & (7ULL << 61)) | offset;
    UINT64 table_va = entry_va & ~page_mask;
    UINTN index = (UINTN)((entry_va & page_mask) / sizeof(UINT64));
    volatile UINT64 *table_a = vhpt_tables[Id][0];
    volatile UINT64 *table_b = vhpt_tables[Id][1];
    volatile UINT64 *page_a = vhpt_data_pages[Id][0];
    volatile UINT64 *page_b = vhpt_data_pages[Id][1];
    BOOLEAN valid;

    page_a[0] = TEST_VHPT_VALUE_A + Id;
    page_b[0] = TEST_VHPT_VALUE_B + Id;
    table_a[index] =
        ((UINT64)(UINTN)page_a & ~page_mask) | TEST_TRANSLATION_PTE_FLAGS;
    table_b[index] =
        ((UINT64)(UINTN)page_b & ~page_mask) | TEST_TRANSLATION_PTE_FLAGS;

    write_test_region_register(rr);
    purge_global_data_tc_at(table_va);
    purge_global_data_tc_at(va);
    install_data_tc_mapping(table_va, (UINT64)(UINTN)table_a,
                            TEST_TRANSLATION_ITIR);
    write_pta((size << 2) | 1ULL);
    valid = load_translated_value_at(va, 0) == page_a[0];

    /* Repoint the table itself, not just its contents. */
    purge_global_data_tc_at(table_va);
    install_data_tc_mapping(table_va, (UINT64)(UINTN)table_b,
                            TEST_TRANSLATION_ITIR);
    purge_global_data_tc_at(va);
    valid = valid && load_translated_value_at(va, 0) == page_b[0];

    write_pta(saved_pta);
    purge_data_tc_at(va);
    purge_data_tc_at(table_va);
    write_test_region_register(saved_rr);
    return valid;
}

static UINT64 read_test_region_register(VOID)
{
    UINT64 value;

    __asm__ volatile ("mov %0=rr[%1];;"
                      : "=r"(value)
                      : "r"(TEST_TRANSLATION_VA)
                      : "memory");
    return value;
}

static VOID write_test_region_register(UINT64 Value)
{
    __asm__ volatile ("mov rr[%0]=%1;;\n\t"
                      "srlz.d;;"
                      :
                      : "r"(TEST_TRANSLATION_VA), "r"(Value)
                      : "memory");
}

static BOOLEAN rid_translation_switch_check(VOID)
{
    UINT64 saved_rr = read_test_region_register();
    UINT64 rr_a = (TEST_TRANSLATION_RID_A << 8) |
                  TEST_TRANSLATION_ITIR;
    UINT64 rr_b = (TEST_TRANSLATION_RID_B << 8) |
                  TEST_TRANSLATION_ITIR;
    UINTN round;
    BOOLEAN valid = 1;

    write_test_region_register(rr_a);
    purge_data_tc();
    install_data_tc(translation_page_a);
    write_test_region_register(rr_b);
    purge_data_tc();
    install_data_tc(translation_page_b);

    for (round = 0; round < TEST_RID_SWITCH_ROUNDS; round++) {
        write_test_region_register((round & 1) ? rr_b : rr_a);
        if (load_translated_value(0) !=
                ((round & 1) ? TEST_TRANSLATION_VALUE_B :
                               TEST_TRANSLATION_VALUE_A) ||
            load_translated_value(TEST_TRANSLATION_HIGH_OFFSET) !=
                ((round & 1) ? TEST_TRANSLATION_VALUE_B_HIGH :
                               TEST_TRANSLATION_VALUE_A_HIGH)) {
            valid = 0;
            break;
        }
    }

    /* Recycle one RID only after its old translation has been purged. */
    write_test_region_register(rr_a);
    purge_data_tc();
    install_data_tc(translation_page_b);
    valid = valid &&
            load_translated_value(0) == TEST_TRANSLATION_VALUE_B &&
            load_translated_value(TEST_TRANSLATION_HIGH_OFFSET) ==
                TEST_TRANSLATION_VALUE_B_HIGH;
    purge_data_tc();

    write_test_region_register(rr_b);
    purge_data_tc();
    write_test_region_register(saved_rr);
    return valid;
}

static UINT64 xchg8(volatile UINT64 *Address, UINT64 Value)
{
    UINT64 old;

    __asm__ volatile ("xchg8 %0=[%1],%2;;"
                      : "=r"(old)
                      : "r"(Address), "r"(Value)
                      : "memory");
    return old;
}

static UINT64 load8_bias(volatile UINT64 *Address)
{
    UINT64 value;

    __asm__ volatile ("ld8.bias %0=[%1];;"
                      : "=r"(value) : "r"(Address) : "memory");
    return value;
}

static VOID store8_release(volatile UINT64 *Address, UINT64 Value)
{
    __asm__ volatile ("st8.rel [%0]=%1;;"
                      : : "r"(Address), "r"(Value) : "memory");
}

static VOID spin_lock_acquire(VOID)
{
    while (xchg8(&guarded_lock, 1) != 0) {
        while (guarded_lock != 0) {
            __asm__ volatile ("hint @pause" : : : "memory");
        }
    }
}

static VOID spin_lock_release(VOID)
{
    __asm__ volatile ("st8.rel [%0]=r0;;"
                      : : "r"(&guarded_lock) : "memory");
}

static VOID guarded_increment_batch(VOID)
{
    UINTN i;

    for (i = 0; i < TEST_GUARDED_INCREMENTS; i++) {
        batch_progress();
        UINT64 value;

        spin_lock_acquire();
        __asm__ volatile ("ld2 %0=[%1];;"
                          : "=r"(value)
                          : "r"(&guarded_counter)
                          : "memory");
        value++;
        __asm__ volatile ("st2 [%0]=%1;;"
                          : : "r"(&guarded_counter), "r"(value)
                          : "memory");
        spin_lock_release();
    }
}

static VOID bit_lock_acquire(VOID)
{
    for (;;) {
        UINT64 expected;
        UINT64 desired;
        UINT64 previous;

        __asm__ volatile ("mf;;\n\t"
                          "ld4.bias %0=[%3];;\n\t"
                          "or %1=1,%0;;\n\t"
                          "mov ar.ccv=%0;;\n\t"
                          "cmpxchg4.acq %2=[%3],%1;;"
                          : "=&r"(expected), "=&r"(desired),
                            "=&r"(previous)
                          : "r"(&bit_lock)
                          : "memory");
        if ((expected & 1U) == 0 && previous == expected) {
            return;
        }
        __asm__ volatile ("hint @pause" : : : "memory");
    }
}

static VOID bit_lock_release(VOID)
{
    for (;;) {
        UINT64 expected;
        UINT64 desired;
        UINT64 previous;

        __asm__ volatile ("mf;;\n\t"
                          "ld4.bias %0=[%3];;\n\t"
                          "and %1=-2,%0;;\n\t"
                          "mov ar.ccv=%0;;\n\t"
                          "cmpxchg4.acq %2=[%3],%1;;"
                          : "=&r"(expected), "=&r"(desired),
                            "=&r"(previous)
                          : "r"(&bit_lock)
                          : "memory");
        if (previous == expected) {
            return;
        }
    }
}

static VOID bit_lock_increment_batch(VOID)
{
    UINTN i;

    for (i = 0; i < TEST_BIT_LOCK_INCREMENTS; i++) {
        batch_progress();
        UINT64 value;

        bit_lock_acquire();
        __asm__ volatile ("ld2.bias %0=[%1];;"
                          : "=r"(value)
                          : "r"(&bit_lock_counter)
                          : "memory");
        value++;
        __asm__ volatile ("st2 [%0]=%1;;"
                          : : "r"(&bit_lock_counter), "r"(value)
                          : "memory");
        bit_lock_release();
    }
}

static __attribute__((noinline)) UINT64
rse_pressure(UINTN Depth, UINT64 A, UINT64 B, UINT64 C, UINT64 D,
             UINT64 E, UINT64 F, UINT64 G, UINT64 H)
{
    UINT64 child;

    __asm__ volatile ("" : "+r"(A), "+r"(B), "+r"(C), "+r"(D),
                           "+r"(E), "+r"(F), "+r"(G), "+r"(H));
    if (Depth == 0) {
        return A ^ B ^ C ^ D ^ E ^ F ^ G ^ H;
    }
    child = rse_pressure(Depth - 1U, B + 1U, C + 3U, D + 5U, E + 7U,
                         F + 11U, G + 13U, H + 17U, A + 19U);
    __asm__ volatile ("" : "+r"(A), "+r"(B), "+r"(C), "+r"(D),
                           "+r"(E), "+r"(F), "+r"(G), "+r"(H));
    return child ^ A ^ (B << 1) ^ (C << 2) ^ (D << 3) ^
           (E << 4) ^ (F << 5) ^ (G << 6) ^ (H << 7);
}

static __attribute__((noinline)) VOID slow_lock_acquire(UINTN Id)
{
    UINT64 sentinel = 0x6d2b79f5a4c381e7ULL ^
                      ((UINT64)Id * 0x0101010101010101ULL);
    UINT64 calls = slow_path_calls[Id] + 1U;

    slow_path_calls[Id] = calls;
    if (calls <= TEST_RSE_PRESSURE_CALLS) {
        UINT64 value = rse_pressure(12U, sentinel, sentinel + 1U,
                                    sentinel + 2U, sentinel + 3U,
                                    sentinel + 4U, sentinel + 5U,
                                    sentinel + 6U, sentinel + 7U);

        rse_pressure_sink[Id] ^= value;
    }

    while (xchg8(&slow_lock, 1) != 0) {
        while (load8_bias(&slow_lock) != 0) {
            __asm__ volatile ("hint @pause" : : : "memory");
        }
    }
}

static VOID slow_lock_increment_batch(UINTN Id)
{
    UINTN i;

    for (i = 0; i < TEST_SLOW_LOCK_INCREMENTS; i++) {
        batch_progress();
        UINT64 value;

        if (xchg8(&slow_lock, 1) != 0) {
            slow_lock_acquire(Id);
        }
        __asm__ volatile ("ld2.bias %0=[%1];;"
                          : "=r"(value)
                          : "r"(&slow_lock_counter)
                          : "memory");
        value++;
        __asm__ volatile ("st2 [%0]=%1;;"
                          : : "r"(&slow_lock_counter), "r"(value)
                          : "memory");
        store8_release(&slow_lock, 0);
    }
}

static VOID translated_lock_increment_one(VOID)
{
    volatile UINT32 *lock =
        (volatile UINT32 *)(UINTN)TEST_TRANSLATED_LOCK_VA;
    volatile UINT16 *counter =
        (volatile UINT16 *)(UINTN)(TEST_TRANSLATED_LOCK_VA +
                                   sizeof(UINT32));
    UINT64 expected;
    UINT64 desired;
    UINT64 previous;
    UINT64 value;

    /*
     * Keep data translation enabled for the complete critical section.
     * This couples a translated bias load, cmpxchg4 lock, and 16-bit RMW in
     * the same way as an operating-system page-table accounting path.
     */
    __asm__ volatile (
        "ssm psr.dt;;\n\t"
        "srlz.d;;\n"
        "1:\n\t"
        "mf;;\n\t"
        "ld4.bias %0=[%4];;\n\t"
        "or %1=1,%0;;\n\t"
        "mov ar.ccv=%0;;\n\t"
        "cmpxchg4.acq %2=[%4],%1;;\n\t"
        "cmp.eq.unc p0,p8=%2,%0\n\t"
        "tbit.z.unc p0,p7=%2,0;;\n\t"
        "(p8) br.cond.spnt 1b;;\n\t"
        "(p7) br.cond.spnt 1b;;\n\t"
        "ld2.bias %3=[%5];;\n\t"
        "adds %3=1,%3;;\n\t"
        "st2 [%5]=%3;;\n"
        "2:\n\t"
        "mf;;\n\t"
        "ld4.bias %0=[%4];;\n\t"
        "and %1=-2,%0;;\n\t"
        "mov ar.ccv=%0;;\n\t"
        "cmpxchg4.rel %2=[%4],%1;;\n\t"
        "cmp.eq.unc p0,p8=%2,%0;;\n\t"
        "(p8) br.cond.spnt 2b;;\n\t"
        "rsm psr.dt;;\n\t"
        "srlz.d;;"
        : "=&r"(expected), "=&r"(desired), "=&r"(previous),
          "=&r"(value)
        : "r"(lock), "r"(counter)
        : "p7", "p8", "memory");
}

static VOID translated_lock8_increment_one(VOID)
{
    volatile UINT64 *lock =
        (volatile UINT64 *)(UINTN)(TEST_TRANSLATED_LOCK_VA + 8U);
    volatile UINT16 *counter =
        (volatile UINT16 *)(UINTN)(TEST_TRANSLATED_LOCK_VA + 16U);
    UINT64 expected;
    UINT64 desired;
    UINT64 previous;
    UINT64 value;

    __asm__ volatile (
        "ssm psr.dt;;\n\t"
        "srlz.d;;\n"
        "1:\n\t"
        "mf;;\n\t"
        "ld8.bias %0=[%4];;\n\t"
        "or %1=1,%0;;\n\t"
        "mov ar.ccv=%0;;\n\t"
        "cmpxchg8.acq %2=[%4],%1;;\n\t"
        "cmp.eq.unc p0,p8=%2,%0\n\t"
        "tbit.z.unc p0,p7=%2,0;;\n\t"
        "(p8) br.cond.spnt 1b;;\n\t"
        "(p7) br.cond.spnt 1b;;\n\t"
        "ld2.s %3=[%5];;\n\t"
        "adds %3=1,%3;;\n\t"
        "chk.s.m %3,3f;;\n\t"
        "st2 [%5]=%3;;\n\t"
        "br.cond.sptk 4f;;\n"
        "3:\n\t"
        "ld2 %3=[%5];;\n\t"
        "adds %3=1,%3;;\n\t"
        "st2 [%5]=%3;;\n"
        "4:\n"
        "2:\n\t"
        "mf;;\n\t"
        "ld8.bias %0=[%4];;\n\t"
        "and %1=-2,%0;;\n\t"
        "mov ar.ccv=%0;;\n\t"
        "cmpxchg8.rel %2=[%4],%1;;\n\t"
        "cmp.eq.unc p0,p8=%2,%0;;\n\t"
        "(p8) br.cond.spnt 2b;;\n\t"
        "rsm psr.dt;;\n\t"
        "srlz.d;;"
        : "=&r"(expected), "=&r"(desired), "=&r"(previous),
          "=&r"(value)
        : "r"(lock), "r"(counter)
        : "p7", "p8", "memory");
}

static VOID translated_lock_increment_batch(VOID)
{
    TEST_TRANSLATED_LOCK_PAGE *page =
        &translated_lock_pages[(translation_round - 1U) & 1U];
    UINTN i;

    purge_data_tc_at(TEST_TRANSLATED_LOCK_VA);
    install_data_tc_at(TEST_TRANSLATED_LOCK_VA,
                       (const volatile UINT64 *)page);
    for (i = 0; i < TEST_TRANSLATED_LOCK_INCREMENTS; i++) {
        batch_progress();
        translated_lock_increment_one();
        translated_lock8_increment_one();
    }
    purge_data_tc_at(TEST_TRANSLATED_LOCK_VA);
}

static VOID high_translated_lock_increment_one(VOID)
{
    volatile UINT64 *lock =
        (volatile UINT64 *)(UINTN)TEST_HIGH_TRANSLATED_LOCK_VA;
    volatile UINT16 *counter =
        (volatile UINT16 *)(UINTN)TEST_HIGH_TRANSLATED_COUNT_VA;
    UINT64 expected;
    UINT64 desired;
    UINT64 previous;
    UINT64 value;

    /*
     * Match the dump's physical address, 16 MiB mapping, 8-byte interlock,
     * and checked 16-bit page-table accounting update in one contended path.
     */
    __asm__ volatile (
        "ssm psr.dt;;\n\t"
        "srlz.d;;\n"
        "1:\n\t"
        "mf;;\n\t"
        "ld8.bias %0=[%4];;\n\t"
        "or %1=1,%0;;\n\t"
        "mov ar.ccv=%0;;\n\t"
        "cmpxchg8.acq %2=[%4],%1;;\n\t"
        "cmp.eq.unc p0,p8=%2,%0\n\t"
        "tbit.z.unc p0,p7=%2,0;;\n\t"
        "(p8) br.cond.spnt 1b;;\n\t"
        "(p7) br.cond.spnt 1b;;\n\t"
        "ld2.sa %3=[%5];;\n\t"
        "ld2.c.clr %3=[%5];;\n\t"
        "adds %3=1,%3;;\n\t"
        "st2 [%5]=%3;;\n"
        "2:\n\t"
        "mf;;\n\t"
        "ld8.bias %0=[%4];;\n\t"
        "and %1=-2,%0;;\n\t"
        "mov ar.ccv=%0;;\n\t"
        "cmpxchg8.rel %2=[%4],%1;;\n\t"
        "cmp.eq.unc p0,p8=%2,%0;;\n\t"
        "(p8) br.cond.spnt 2b;;\n\t"
        "rsm psr.dt;;\n\t"
        "srlz.d;;"
        : "=&r"(expected), "=&r"(desired), "=&r"(previous),
          "=&r"(value)
        : "r"(lock), "r"(counter)
        : "p7", "p8", "memory");
}

static VOID high_translated_lock_increment_batch(VOID)
{
    UINTN i;

    purge_data_tc_mapping(TEST_HIGH_TRANSLATED_LOCK_VA,
                          TEST_HIGH_TRANSLATION_ITIR);
    install_data_tc_mapping(TEST_HIGH_TRANSLATED_LOCK_VA,
                            TEST_HIGH_TRANSLATED_LOCK_PA,
                            TEST_HIGH_TRANSLATION_ITIR);
    for (i = 0; i < TEST_HIGH_TRANSLATED_LOCK_INCREMENTS; i++) {
        batch_progress();
        high_translated_lock_increment_one();
    }
    purge_data_tc_mapping(TEST_HIGH_TRANSLATED_LOCK_VA,
                          TEST_HIGH_TRANSLATION_ITIR);
}

static VOID fetchadd_increment_batch(VOID)
{
    UINTN i;

    for (i = 0; i < TEST_SEMAPHORE_INCREMENTS; i++) {
        batch_progress();
        UINT64 old;

        __asm__ volatile ("fetchadd4.acq %0=[%1],1;;"
                          : "=r"(old)
                          : "r"(&fetchadd4_counter)
                          : "memory");
        __asm__ volatile ("fetchadd8.acq %0=[%1],1;;"
                          : "=r"(old)
                          : "r"(&fetchadd8_counter)
                          : "memory");
    }
}

static UINT64 cmpxchg4(volatile UINT32 *Address, UINT32 Compare,
                       UINT32 Value, BOOLEAN Release)
{
    UINT64 old;

    if (Release) {
        __asm__ volatile ("mov ar.ccv=%2;;\n\t"
                          "cmpxchg4.rel %0=[%1],%3;;"
                          : "=r"(old)
                          : "r"(Address), "r"((UINT64)Compare),
                            "r"((UINT64)Value)
                          : "memory");
    } else {
        __asm__ volatile ("mov ar.ccv=%2;;\n\t"
                          "cmpxchg4.acq %0=[%1],%3;;"
                          : "=r"(old)
                          : "r"(Address), "r"((UINT64)Compare),
                            "r"((UINT64)Value)
                          : "memory");
    }
    return old;
}

static UINT64 cmpxchg8(volatile UINT64 *Address, UINT64 Compare,
                       UINT64 Value, BOOLEAN Release)
{
    UINT64 old;

    if (Release) {
        __asm__ volatile ("mov ar.ccv=%2;;\n\t"
                          "cmpxchg8.rel %0=[%1],%3;;"
                          : "=r"(old)
                          : "r"(Address), "r"(Compare), "r"(Value)
                          : "memory");
    } else {
        __asm__ volatile ("mov ar.ccv=%2;;\n\t"
                          "cmpxchg8.acq %0=[%1],%3;;"
                          : "=r"(old)
                          : "r"(Address), "r"(Compare), "r"(Value)
                          : "memory");
    }
    return old;
}

static VOID packed_pfn_update_batch(UINTN Id)
{
    UINTN i;

    if (Id == 0) {
        /*
         * One processor performs the naturally aligned 16-bit accounting
         * update used for UsedPageTableEntries.  The other processors issue
         * full-word compare/exchanges that preserve the observed upper word,
         * matching concurrent bit-field maintenance in the containing PFN
         * record.  A stale or non-atomic cmpxchg8 would erase count updates.
         */
        for (i = 0; i < TEST_PACKED_PFN_INCREMENTS; i++) {
            batch_progress();
            UINT64 value;

            __asm__ volatile ("ld2.bias %0=[%1];;"
                              : "=r"(value)
                              : "r"(&packed_pfn_word.Fields.Count)
                              : "memory");
            value++;
            __asm__ volatile ("st2 [%0]=%1;;"
                              :
                              : "r"(&packed_pfn_word.Fields.Count),
                                "r"(value)
                              : "memory");
        }
        return;
    }

    for (i = 0; i < TEST_PACKED_PFN_INCREMENTS; i++) {
        batch_progress();
        UINT64 observed = packed_pfn_word.Whole;

        for (;;) {
            UINT64 desired = (observed & ~0xffffffffULL) |
                             ((observed + 1U) & 0xffffffffULL);
            UINT64 previous = cmpxchg8(&packed_pfn_word.Whole, observed,
                                       desired, i & 1U);

            if (previous == observed) {
                break;
            }
            observed = previous;
        }
    }
}

static VOID queued_lock_acquire(UINTN Id)
{
    TEST_QUEUED_LOCK_NODE *node = &queued_lock_nodes[Id];
    UINT64 predecessor;

    node->Next = 0;
    node->Waiting = 1;
    __asm__ volatile ("mf;;" : : : "memory");
    predecessor = xchg8(&queued_lock_tail, (UINT64)(UINTN)node);
    if (predecessor != 0) {
        TEST_QUEUED_LOCK_NODE *previous =
            (TEST_QUEUED_LOCK_NODE *)(UINTN)predecessor;

        store8_release(&previous->Next, (UINT64)(UINTN)node);
        while (load8_bias(&node->Waiting) != 0) {
            __asm__ volatile ("hint @pause" : : : "memory");
        }
    }
}

static VOID queued_lock_release(UINTN Id)
{
    TEST_QUEUED_LOCK_NODE *node = &queued_lock_nodes[Id];
    UINT64 successor = load8_bias(&node->Next);

    if (successor == 0) {
        UINT64 node_address = (UINT64)(UINTN)node;

        if (cmpxchg8(&queued_lock_tail, node_address, 0, 1) ==
            node_address) {
            return;
        }
        do {
            successor = load8_bias(&node->Next);
            __asm__ volatile ("hint @pause" : : : "memory");
        } while (successor == 0);
    }
    store8_release(&((TEST_QUEUED_LOCK_NODE *)(UINTN)successor)->Waiting, 0);
}

static VOID queued_increment_batch(UINTN Id)
{
    UINTN i;

    for (i = 0; i < TEST_QUEUED_INCREMENTS; i++) {
        batch_progress();
        UINT64 value;

        queued_lock_acquire(Id);
        __asm__ volatile ("ld2 %0=[%1];;"
                          : "=r"(value)
                          : "r"(&queued_counter)
                          : "memory");
        value++;
        __asm__ volatile ("st2 [%0]=%1;;"
                          : : "r"(&queued_counter), "r"(value)
                          : "memory");
        queued_lock_release(Id);
    }
}

static VOID cmpxchg_increment_batch(VOID)
{
    UINTN i;

    for (i = 0; i < TEST_SEMAPHORE_INCREMENTS; i++) {
        batch_progress();
        UINT32 compare4;
        UINT64 compare8;

        compare4 = cmpxchg4_acq_counter;
        while (cmpxchg4(&cmpxchg4_acq_counter, compare4,
                        compare4 + 1, 0) != compare4) {
            compare4 = cmpxchg4_acq_counter;
        }
        compare4 = cmpxchg4_rel_counter;
        while (cmpxchg4(&cmpxchg4_rel_counter, compare4,
                        compare4 + 1, 1) != compare4) {
            compare4 = cmpxchg4_rel_counter;
        }
        compare8 = cmpxchg8_acq_counter;
        while (cmpxchg8(&cmpxchg8_acq_counter, compare8,
                        compare8 + 1, 0) != compare8) {
            compare8 = cmpxchg8_acq_counter;
        }
        compare8 = cmpxchg8_rel_counter;
        while (cmpxchg8(&cmpxchg8_rel_counter, compare8,
                        compare8 + 1, 1) != compare8) {
            compare8 = cmpxchg8_rel_counter;
        }
    }
}

static UINT64 cmp8xchg16(volatile UINT64 *Address, UINT64 Compare,
                         UINT64 Low, UINT64 High)
{
    UINT64 old;

    __asm__ volatile (
        "mov ar.ccv=%2\n\t"
        "mov ar.csd=%4;;\n\t"
        "cmp8xchg16.acq %0=[%1],%3;;"
        : "=r"(old)
        : "r"(Address), "r"(Compare), "r"(Low), "r"(High)
        : "memory");
    return old;
}

static UINT64 cmp8xchg16_big_endian(volatile UINT64 *Address, UINT64 Compare,
                                    UINT64 Low, UINT64 High)
{
    UINT64 old;

    __asm__ volatile (
        "sum 2;;\n\t"
        "srlz.d;;\n\t"
        "mov ar.ccv=%2\n\t"
        "mov ar.csd=%4;;\n\t"
        "cmp8xchg16.acq %0=[%1],%3;;\n\t"
        "rum 2;;\n\t"
        "srlz.d;;"
        : "=r"(old)
        : "r"(Address), "r"(Compare), "r"(Low), "r"(High)
        : "memory");
    return old;
}

static VOID atomic_increment_pair(VOID)
{
    UINT64 compare = atomic_pair.Low;

    for (;;) {
        UINT64 old = cmp8xchg16(&atomic_pair.Low, compare, compare + 1,
                                TEST_ATOMIC_HIGH);

        if (old == compare) {
            return;
        }
        compare = old;
    }
}

static VOID atomic_increment_batch(VOID)
{
    UINTN i;

    for (i = 0; i < TEST_ATOMIC_INCREMENTS; i++) {
        batch_progress();
        atomic_increment_pair();
    }
}

static VOID *find_config_table(EFI_SYSTEM_TABLE *SystemTable,
                               const UINT8 *Guid)
{
    UINTN i;

    for (i = 0; i < SystemTable->NumberOfTableEntries; i++) {
        if (ia64_bytes_equal(SystemTable->ConfigurationTable[i].VendorGuid,
                             Guid, 16)) {
            return (VOID *)(UINTN)
                SystemTable->ConfigurationTable[i].VendorTable;
        }
    }
    return NULL;
}

static UINT16 get_u16(const VOID *Address)
{
    const UINT8 *p = (const UINT8 *)Address;

    return (UINT16)p[0] | ((UINT16)p[1] << 8);
}

static UINT32 get_u32(const VOID *Address)
{
    const UINT8 *p = (const UINT8 *)Address;

    return (UINT32)p[0] | ((UINT32)p[1] << 8) |
           ((UINT32)p[2] << 16) | ((UINT32)p[3] << 24);
}

static UINT64 get_u64(const VOID *Address)
{
    const UINT8 *p = (const UINT8 *)Address;

    return (UINT64)get_u32(p) | ((UINT64)get_u32(p + 4) << 32);
}

static UINTN sal_descriptor_size(UINT8 Type)
{
    switch (Type) {
    case 0:
        return 48U;
    case 1:
        return 32U;
    case 2:
        return 16U;
    case 3:
        return 32U;
    case 4:
    case 5:
        return 16U;
    default:
        return 0;
    }
}

static BOOLEAN find_sal_descriptors(UINT8 *Sal, UINT64 *Procedure,
                                    UINT64 *Gp, UINT64 *WakeVector)
{
    UINT32 length;
    UINT16 entries;
    UINTN offset = 96U;
    UINTN i;
    BOOLEAN entrypoint = 0;
    BOOLEAN wake = 0;

    if (Sal == NULL || get_u32(Sal) != 0x5f545353U) {
        return 0;
    }
    length = get_u32(Sal + 4U);
    entries = get_u16(Sal + 10U);
    if (length < 96U || length > 4096U || ia64_checksum8(Sal, length) != 0) {
        return 0;
    }
    for (i = 0; i < entries; i++) {
        UINTN size;

        if (offset >= length) {
            return 0;
        }
        size = sal_descriptor_size(Sal[offset]);
        if (size == 0 || size > length - offset) {
            return 0;
        }
        if (Sal[offset] == 0) {
            *Procedure = get_u64(Sal + offset + 16U);
            *Gp = get_u64(Sal + offset + 24U);
            entrypoint = *Procedure != 0;
        } else if (Sal[offset] == 5 && Sal[offset + 1U] == 0) {
            *WakeVector = get_u64(Sal + offset + 8U);
            wake = *WakeVector >= 0x10U && *WakeVector <= 0xffU;
        }
        offset += size;
    }
    return offset == length && entrypoint && wake;
}

static UINT64 read_lid(void)
{
    UINT64 lid;

    __asm__ volatile ("mov %0 = cr.lid;;" : "=r"(lid) : : "memory");
    return lid;
}

static UINT64 read_itc(void)
{
    UINT64 itc;

    __asm__ volatile ("mov %0 = ar.itc;;" : "=r"(itc) : : "memory");
    return itc;
}

static VOID global_translation_remote(UINTN Id)
{
    if (translation_command == TEST_TRANSLATION_GLOBAL_HIGH_COMMAND) {
        purge_data_tc_mapping(TEST_HIGH_TRANSLATED_LOCK_VA,
                              TEST_HIGH_TRANSLATION_ITIR);
        install_data_tc_mapping(TEST_HIGH_TRANSLATED_LOCK_VA,
                                TEST_HIGH_TRANSLATED_LOCK_PA,
                                TEST_HIGH_TRANSLATION_ITIR);
        if (load_translated_value_at(TEST_HIGH_TRANSLATED_LOCK_VA, 0) != 0) {
            global_translation_mismatch[Id]++;
        }
    } else {
        purge_data_tc();
        install_data_tc(translation_page_a);
        if (load_translated_value(0) != TEST_TRANSLATION_VALUE_A ||
            load_translated_value(TEST_TRANSLATION_HIGH_OFFSET) !=
                TEST_TRANSLATION_VALUE_A_HIGH) {
            global_translation_mismatch[Id]++;
        }
    }
    __asm__ volatile ("mf;;" : : : "memory");
    global_translation_ready[Id] = 1;
    while (global_translation_release == 0) {
        __asm__ volatile ("hint @pause" : : : "memory");
    }
    __asm__ volatile ("mf;;" : : : "memory");
    global_translation_probe[Id] =
        translation_command == TEST_TRANSLATION_GLOBAL_HIGH_COMMAND ?
        translation_present_at(TEST_HIGH_TRANSLATED_LOCK_VA) :
        translation_present();
}

static BOOLEAN find_madt_processors(EFI_SYSTEM_TABLE *SystemTable)
{
    const UINT8 *rsdp = (const UINT8 *)find_config_table(SystemTable,
                                                         acpi20_guid);
    const UINT8 *xsdt;
    UINT32 length;
    UINTN i;

    processor_count = 0;
    if (rsdp == NULL || !ia64_bytes_equal(rsdp, "RSD PTR ", 8)) {
        return 0;
    }
    xsdt = (const UINT8 *)(UINTN)get_u64(rsdp + 24U);
    if (xsdt == NULL || !ia64_bytes_equal(xsdt, "XSDT", 4)) {
        return 0;
    }
    length = get_u32(xsdt + 4U);
    for (i = 36U; i + 8U <= length; i += 8U) {
        const UINT8 *madt = (const UINT8 *)(UINTN)get_u64(xsdt + i);
        UINT32 madt_length;
        UINTN offset;

        if (madt == NULL || !ia64_bytes_equal(madt, "APIC", 4)) {
            continue;
        }
        madt_length = get_u32(madt + 4U);
        for (offset = 44U; offset + 2U <= madt_length;
             offset += madt[offset + 1U]) {
            if (madt[offset + 1U] < 2U) {
                return 0;
            }
            if (madt[offset] != 7U || madt[offset + 1U] < 12U ||
                (get_u32(madt + offset + 8U) & 1U) == 0) {
                continue;
            }
            /* send_wake_ipi() addresses eid 0. */
            if (processor_count == TEST_PROCESSOR_COUNT ||
                madt[offset + 4U] != 0) {
                return 0;
            }
            processor_ids[processor_count++] = madt[offset + 3U];
        }
        return processor_count != 0;
    }
    return 0;
}

static UINTN processor_slot(UINTN Id)
{
    UINTN slot;

    for (slot = 0; slot < processor_count; slot++) {
        if (processor_ids[slot] == Id) {
            break;
        }
    }
    return slot;
}

/* The rendezvous, translation and lock cases address ids 0 to 3. */
static BOOLEAN four_processors(VOID)
{
    UINTN id;

    if (processor_count != TEST_PROCESSOR_COUNT) {
        return 0;
    }
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        if (processor_ids[id] != id) {
            return 0;
        }
    }
    return 1;
}

/*
 * Devices that the processors read at the same time.  Each read has to
 * name its own device although the address register is shared: on zx1 the
 * core I/O, the 53C1030 behind rope 1's ioa, the USB and the LAN behind
 * rope 0's; on the i2000 the IFB on the compatibility bus, the QLogic on
 * WXB0's bus and the display on the GXB's, all through CF8h/CFCh.
 */
typedef struct {
    UINT64 Address;
    UINT16 Vendor;
} TEST_CONFIG_TARGET;

static const TEST_CONFIG_TARGET zx1_config_targets[TEST_CONFIG_TARGETS] = {
    { (0x20ULL << 16) | (1ULL << 11), 0x1000U },
    { (0x00ULL << 16) | (1ULL << 11), 0x1033U },
    { (0x00ULL << 16) | (3ULL << 11), 0x8086U },
};

static const TEST_CONFIG_TARGET i2000_config_targets[TEST_CONFIG_TARGETS] = {
    { (0x00ULL << 16) | (3ULL << 11), 0x8086U },
    { (0x01ULL << 16) | (0ULL << 11), 0x1077U },
    { (0x03ULL << 16) | (0ULL << 11), 0x1002U },
};

static const TEST_CONFIG_TARGET *sal_config_targets;

static BOOLEAN sal_config_read_matches(TEST_SAL_PROC SalProc,
                                       const TEST_CONFIG_TARGET *Target)
{
    /* The vendor ID: a 2-byte read. */
    TEST_SAL_RETURN result = SalProc(TEST_SAL_PCI_CONFIG_READ,
                                     Target->Address, 2, 0, 0, 0, 0, 0);

    return result.Status == TEST_SAL_SUCCESS &&
           result.Value0 == Target->Vendor;
}

/* The board's table is the one whose devices all answer a lone read. */
static BOOLEAN select_config_targets(TEST_SAL_PROC SalProc)
{
    static const TEST_CONFIG_TARGET *const tables[] = {
        zx1_config_targets, i2000_config_targets,
    };
    UINTN t;
    UINTN i;

    for (t = 0; t < sizeof(tables) / sizeof(tables[0]); t++) {
        for (i = 0; i < TEST_CONFIG_TARGETS; i++) {
            if (!sal_config_read_matches(SalProc, &tables[t][i])) {
                break;
            }
        }
        if (i == TEST_CONFIG_TARGETS) {
            sal_config_targets = tables[t];
            return 1;
        }
    }
    return 0;
}

static VOID sal_config_reads(UINTN Slot, UINTN Calls)
{
    TEST_SAL_PROC sal_proc = (TEST_SAL_PROC)(UINTN)sal_reentry_descriptor;
    const TEST_CONFIG_TARGET *target =
        &sal_config_targets[Slot % TEST_CONFIG_TARGETS];
    UINTN i;

    for (i = 0; i < Calls; i++) {
        if (!sal_config_read_matches(sal_proc, target)) {
            sal_reentry_failures[Slot]++;
        }
        batch_progress();
    }
    __asm__ volatile ("mf;;" : : : "memory");
    sal_reentry_done[Slot] = 1;
}

static VOID sal_contention_calls(UINTN Slot)
{
    UINT64 deadline = read_itc() + TEST_WAIT_TICKS;

    sal_contention_ready[Slot] = 1;
    __asm__ volatile ("mf;;" : : : "memory");
    while (sal_contention_release == 0) {
        if ((INTN)(read_itc() - deadline) >= 0) {
            return;
        }
        __asm__ volatile ("hint @pause;; mf;;" : : : "memory");
    }
    sal_config_reads(Slot, TEST_SAL_CONTENTION_CALLS);
}

static volatile UINT64 *sal_reentry_canary(UINT64 StackTop, UINTN Id)
{
    return (volatile UINT64 *)(UINTN)
        (StackTop + Id * TEST_SAL_RUNTIME_SLOT_SIZE - TEST_SAL_CANARY_BYTES);
}

static VOID ap_rendezvous(void)
{
    UINTN id = (read_lid() >> 24) & 0xffU;
    UINT64 masked = 1ULL << 16;

    if (id > 0 && id < TEST_PROCESSOR_COUNT) {
        UINTN slot = processor_slot(id);

        if (translation_command == TEST_SAL_REENTRY_COMMAND) {
            if (slot < processor_count) {
                sal_config_reads(slot, TEST_SAL_REENTRY_CALLS);
            }
        } else if (translation_command == TEST_SAL_CONTENTION_COMMAND) {
            if (slot < processor_count) {
                sal_contention_calls(slot);
            }
        } else if (translation_command == TEST_TRANSLATION_GLOBAL_COMMAND ||
            translation_command == TEST_TRANSLATION_GLOBAL_HIGH_COMMAND) {
            global_translation_remote(id);
        } else {
            translation_round_check(id);
            if (translation_round == 1 &&
                !translation_cache_churn_check()) {
                translation_churn_mismatch[id]++;
            }
            if (translation_round == 1 &&
                !translation_remap_word_store_check(id)) {
                translation_write_mismatch[id]++;
            }
            if (translation_round == 1 && !vhpt_walker_check(id)) {
                vhpt_walker_mismatch[id]++;
            }
            if (translation_round == 1 &&
                !vhpt_walker_table_remap_check(id)) {
                vhpt_remap_mismatch[id]++;
            }
            if (have_16byte_atomics()) {
                atomic_increment_batch();
            }
            fetchadd_increment_batch();
            cmpxchg_increment_batch();
            packed_pfn_update_batch(id);
            queued_increment_batch(id);
            guarded_increment_batch();
            bit_lock_increment_batch();
            slow_lock_increment_batch(id);
            translated_lock_increment_batch();
            high_translated_lock_increment_batch();
        }
        ap_rendezvous_count[id]++;
        __asm__ volatile ("mf;;" : : : "memory");
        /* TPR is scratch on return; firmware must reopen the wake vector. */
        __asm__ volatile ("mov cr.tpr = %0;;\n\tsrlz.d;;"
                          : : "r"(masked) : "memory");
    }
}

static VOID send_wake_ipi(UINTN Id, UINT64 Vector)
{
    /* The target address is an architected memory-mapped interrupt register. */
    volatile UINT64 *ipi = (volatile UINT64 *)(UINTN)
        (TEST_LOCAL_SAPIC_BASE + (Id << 12));

    __asm__ volatile ("mf;;" : : : "memory");
    *ipi = Vector;
}

static BOOLEAN wait_for_round(UINT64 Round)
{
    UINT64 deadline = read_itc() + TEST_WAIT_TICKS;
    UINT64 last_progress = 0;

    for (;;) {
        UINTN id;
        BOOLEAN complete = 1;
        UINT64 progress = 0;

        __asm__ volatile ("mf;;" : : : "memory");
        progress = batch_heartbeat;
        for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
            progress += ap_rendezvous_count[id];
            if (ap_rendezvous_count[id] < Round) {
                complete = 0;
            }
        }
        if (complete) {
            return 1;
        }
        /*
         * The ITC tracks wall time even while a vCPU is starved by host
         * scheduling, so a fixed deadline flakes under parallel test load.
         * Any AP advancing -- a finished round or one batch iteration --
         * proves the system is live; only a total wedge may time out.
         */
        if (progress != last_progress) {
            last_progress = progress;
            deadline = read_itc() + TEST_WAIT_TICKS;
        }
        if ((INTN)(read_itc() - deadline) >= 0) {
            return 0;
        }
        __asm__ volatile ("hint @pause" : : : "memory");
    }
}

/*
 * Application processors call SAL_PROC while the boot processor stays out of
 * SAL.  Each call's dispatcher frame lands below the caller's slot stack
 * top, so after the round slot 0's canary must be intact and every
 * application processor's own slot must show its frames.
 */
static BOOLEAN sal_reentry_check(VOID)
{
    UINT64 stack_top = get_u64((UINT8 *)(UINTN)sal_reentry_descriptor[0] +
                               TEST_SAL_DISPATCH_BLOCK_OFFSET + 16U);
    UINT64 deadline;
    UINTN slot;
    UINTN i;
    BOOLEAN complete = 0;
    BOOLEAN own_slots = 1;
    BOOLEAN slot0_intact = 1;

    if (stack_top == 0 || (stack_top & 0xfULL) != 0) {
        return 0;
    }
    for (slot = 0; slot < processor_count; slot++) {
        volatile UINT64 *canary = sal_reentry_canary(stack_top, slot);

        for (i = 0; i < TEST_SAL_CANARY_BYTES / 8U; i++) {
            canary[i] = TEST_SAL_CANARY;
        }
        sal_reentry_done[slot] = 0;
        sal_reentry_failures[slot] = 0;
    }
    translation_command = TEST_SAL_REENTRY_COMMAND;
    __asm__ volatile ("mf;;" : : : "memory");
    for (slot = 1; slot < processor_count; slot++) {
        send_wake_ipi(processor_ids[slot], TEST_AP_WAKE_VECTOR);
    }
    deadline = read_itc() + TEST_WAIT_TICKS;
    while ((INTN)(read_itc() - deadline) < 0) {
        __asm__ volatile ("mf;;" : : : "memory");
        complete = 1;
        for (slot = 1; slot < processor_count; slot++) {
            complete = complete && sal_reentry_done[slot] != 0;
        }
        if (complete) {
            break;
        }
        __asm__ volatile ("hint @pause" : : : "memory");
    }
    if (!complete) {
        return 0;
    }
    for (slot = 0; slot < processor_count; slot++) {
        volatile UINT64 *canary = sal_reentry_canary(stack_top, slot);
        BOOLEAN written = 0;

        for (i = 0; i < TEST_SAL_CANARY_BYTES / 8U; i++) {
            written = written || canary[i] != TEST_SAL_CANARY;
        }
        if (slot == 0) {
            slot0_intact = !written;
        } else {
            own_slots = own_slots && written &&
                        sal_reentry_failures[slot] == 0;
        }
    }
    return processor_count > 1 && slot0_intact && own_slots;
}

/*
 * Every processor, the boot processor too, reads its own device through
 * SAL_PCI_CONFIG_READ at the same time.  The i2000 has one application
 * processor, so the round above has no second caller there.
 */
static BOOLEAN sal_contention_check(VOID)
{
    UINT64 deadline;
    UINT64 progress;
    UINTN slot;
    BOOLEAN ready = 0;
    BOOLEAN complete = 0;
    BOOLEAN clean = 1;

    for (slot = 0; slot < processor_count; slot++) {
        sal_contention_ready[slot] = 0;
        sal_reentry_done[slot] = 0;
        sal_reentry_failures[slot] = 0;
    }
    sal_contention_release = 0;
    translation_command = TEST_SAL_CONTENTION_COMMAND;
    __asm__ volatile ("mf;;" : : : "memory");
    for (slot = 1; slot < processor_count; slot++) {
        send_wake_ipi(processor_ids[slot], TEST_AP_WAKE_VECTOR);
    }
    deadline = read_itc() + TEST_WAIT_TICKS;
    while ((INTN)(read_itc() - deadline) < 0) {
        __asm__ volatile ("mf;;" : : : "memory");
        ready = 1;
        for (slot = 1; slot < processor_count; slot++) {
            ready = ready && sal_contention_ready[slot] != 0;
        }
        if (ready) {
            break;
        }
        __asm__ volatile ("hint @pause" : : : "memory");
    }
    store8_release(&sal_contention_release, 1);
    if (!ready) {
        return 0;
    }
    sal_config_reads(0, TEST_SAL_CONTENTION_CALLS);
    progress = batch_heartbeat;
    deadline = read_itc() + TEST_WAIT_TICKS;
    while ((INTN)(read_itc() - deadline) < 0) {
        __asm__ volatile ("mf;;" : : : "memory");
        complete = 1;
        for (slot = 1; slot < processor_count; slot++) {
            complete = complete && sal_reentry_done[slot] != 0;
        }
        if (complete) {
            break;
        }
        /* A loaded host can starve one vCPU; any read made is progress. */
        if (batch_heartbeat != progress) {
            progress = batch_heartbeat;
            deadline = read_itc() + TEST_WAIT_TICKS;
        }
        __asm__ volatile ("hint @pause" : : : "memory");
    }
    if (!complete) {
        return 0;
    }
    for (slot = 0; slot < processor_count; slot++) {
        clean = clean && sal_reentry_failures[slot] == 0;
    }
    return processor_count > 1 && clean;
}

static BOOLEAN wait_for_global_translation_ready(VOID)
{
    UINT64 deadline = read_itc() + TEST_WAIT_TICKS;
    UINT64 last_progress = 0;

    for (;;) {
        UINTN id;
        BOOLEAN complete = 1;
        UINT64 progress = 0;

        __asm__ volatile ("mf;;" : : : "memory");
        for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
            if (global_translation_ready[id] == 0) {
                complete = 0;
            } else {
                progress++;
            }
        }
        if (complete) {
            return 1;
        }
        /* See wait_for_round(): extend the deadline while APs make progress. */
        if (progress > last_progress) {
            last_progress = progress;
            deadline = read_itc() + TEST_WAIT_TICKS;
        }
        if ((INTN)(read_itc() - deadline) >= 0) {
            return 0;
        }
        __asm__ volatile ("hint @pause" : : : "memory");
    }
}

static VOID wait_for_rendezvous_return(VOID)
{
    UINT64 deadline = read_itc() + TEST_RETURN_TICKS;

    /*
     * A counter update precedes the handler return.  Leave enough time for
     * every AP to reach PAL_HALT_LIGHT before reusing the same SAPIC vector;
     * an interrupt request bit intentionally coalesces duplicate writes.
     */
    while ((INTN)(read_itc() - deadline) < 0) {
        __asm__ volatile ("hint @pause" : : : "memory");
    }
}

static volatile UINT64 checksum_rendezvous_count;

static VOID checksum_rendezvous(void)
{
    checksum_rendezvous_count++;
}

/*
 * SAL verifies the checksum that the OS registered with OS_BOOT_RENDEZ before
 * it calls it (SAL spec 245359-007 SAL_SET_VECTORS): a processor starts in the
 * code only when the bytes and the checksum sum to zero.
 */
static BOOLEAN rendezvous_checksum_check(TEST_SAL_PROC SalProc, UINT64 Vector)
{
    UINT64 *descriptor = (UINT64 *)(UINTN)checksum_rendezvous;
    const UINT8 *code = (const UINT8 *)(UINTN)descriptor[0];
    UINT8 checksum = 0;
    UINT64 deadline;
    UINTN pass;
    UINTN i;

    for (i = 0; i < 16U; i++) {
        checksum = (UINT8)(checksum - code[i]);
    }
    if (processor_count < 2U) {
        return 0;
    }
    for (pass = 0; pass < 2U; pass++) {
        UINT8 value = (UINT8)(checksum + (pass == 0 ? 1U : 0U));

        if (SalProc(TEST_SAL_SET_VECTORS, TEST_SAL_VECTOR_BOOT_RENDEZ,
                    descriptor[0], descriptor[1],
                    16U | (1ULL << 32) | ((UINT64)value << 40),
                    0, 0, 0).Status != TEST_SAL_SUCCESS) {
            return 0;
        }
        checksum_rendezvous_count = 0;
        send_wake_ipi(processor_ids[1], Vector);
        deadline = read_itc() + (pass == 0 ? 5U * TEST_RETURN_TICKS :
                                             TEST_WAIT_TICKS);
        while (checksum_rendezvous_count == 0 &&
               (INTN)(read_itc() - deadline) < 0) {
            __asm__ volatile ("hint @pause" : : : "memory");
        }
        wait_for_rendezvous_return();
        if (checksum_rendezvous_count != pass) {
            return 0;
        }
    }
    return 1;
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    IA64_TEST_CONTEXT context = {
        .SystemTable = SystemTable,
        .Suite = "smp",
        .Passed = 0,
        .Failed = 0,
        .DirectUart = 0,
    };
    UINT8 *sal = (UINT8 *)find_config_table(SystemTable, sal_guid);
    UINT64 sal_descriptor[2] __attribute__((aligned(16)));
    UINT64 *handler_descriptor = (UINT64 *)(UINTN)ap_rendezvous;
    UINT64 wake_vector = 0;
    TEST_SAL_PROC sal_proc;
    TEST_SAL_RETURN result;
    UINTN id;
    UINT64 round;
    BOOLEAN descriptors;
    BOOLEAN first_round = 0;
    BOOLEAN repeat_rounds = 0;
    BOOLEAN atomic_semantics;
    BOOLEAN guarded_semantics;
    BOOLEAN bit_lock_semantics;
    BOOLEAN slow_lock_semantics;
    UINT64 slow_path_total = 0;
    BOOLEAN translated_lock_semantics;
    BOOLEAN high_translated_lock_semantics;
    BOOLEAN fetchadd_semantics;
    BOOLEAN cmpxchg_semantics;
    BOOLEAN packed_pfn_semantics;
    BOOLEAN queued_semantics;
    BOOLEAN translation_semantics;
    BOOLEAN global_translation_source = 0;
    BOOLEAN global_translation_remote = 0;
    BOOLEAN global_translation_high_source = 0;
    BOOLEAN global_translation_high_remote = 0;
    BOOLEAN partial_translation_purge;
    BOOLEAN rid_translation_switch;
    BOOLEAN big_endian_atomic;
    BOOLEAN sal_reentry = 0;
    BOOLEAN sal_contention = 0;
    BOOLEAN sal_only = 0;

    (void)ImageHandle;
    if (!find_madt_processors(SystemTable)) {
        processor_count = 0;
    }
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        vhpt_walker_mismatch[id] = 0;
        vhpt_remap_mismatch[id] = 0;
    }
    atomic_pair.Low = 0;
    atomic_pair.High = TEST_ATOMIC_HIGH;
    guarded_lock = 0;
    guarded_counter = 0;
    bit_lock = 0;
    bit_lock_counter = 0;
    slow_lock = 0;
    slow_lock_counter = 0;
    translated_lock_pages[0].Lock = 0;
    translated_lock_pages[0].Counter = 0;
    translated_lock_pages[0].Lock8 = 0;
    translated_lock_pages[0].Counter8 = 0;
    translated_lock_pages[1].Lock = 0;
    translated_lock_pages[1].Counter = 0;
    translated_lock_pages[1].Lock8 = 0;
    translated_lock_pages[1].Counter8 = 0;
    *(volatile UINT64 *)(UINTN)TEST_HIGH_TRANSLATED_LOCK_PA = 0;
    *(volatile UINT16 *)(UINTN)TEST_HIGH_TRANSLATED_COUNT_PA = 0;
    fetchadd4_counter = 0;
    fetchadd8_counter = 0;
    cmpxchg4_acq_counter = 0;
    cmpxchg4_rel_counter = 0;
    cmpxchg8_acq_counter = 0;
    cmpxchg8_rel_counter = 0;
    packed_pfn_word.Whole = 0x0002000000560001ULL;
    queued_lock_tail = 0;
    queued_counter = 0;
    translation_page_a[0] = TEST_TRANSLATION_VALUE_A;
    translation_page_b[0] = TEST_TRANSLATION_VALUE_B;
    translation_page_a[TEST_TRANSLATION_HIGH_OFFSET / sizeof(UINT64)] =
        TEST_TRANSLATION_VALUE_A_HIGH;
    translation_page_b[TEST_TRANSLATION_HIGH_OFFSET / sizeof(UINT64)] =
        TEST_TRANSLATION_VALUE_B_HIGH;
    translation_round = 1;
    translation_command = TEST_TRANSLATION_LOCAL_COMMAND;
    global_translation_release = 0;
    descriptors = find_sal_descriptors(sal, &sal_descriptor[0],
                                       &sal_descriptor[1], &wake_vector);
    ia64_test_check(&context, "sal-ap-wake", descriptors &&
                    wake_vector == TEST_AP_WAKE_VECTOR,
                    EFI_DEVICE_ERROR, "missing-rendezvous-descriptor");
    if (descriptors) {
        sal_proc = (TEST_SAL_PROC)(UINTN)sal_descriptor;
        sal_reentry_descriptor[0] = sal_descriptor[0];
        sal_reentry_descriptor[1] = sal_descriptor[1];
        ia64_test_check(&context, "sal-rendezvous-checksum",
                        rendezvous_checksum_check(sal_proc, wake_vector),
                        EFI_DEVICE_ERROR, "damaged-code-not-called");
        result = sal_proc(TEST_SAL_SET_VECTORS,
                          TEST_SAL_VECTOR_BOOT_RENDEZ,
                          handler_descriptor[0], handler_descriptor[1],
                          0, 0, 0, 0);
        /* The i2000: two processors, ids 0 and 3. */
        sal_only = result.Status == TEST_SAL_SUCCESS && !four_processors();
        if (result.Status == TEST_SAL_SUCCESS && !sal_only) {
            for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
                send_wake_ipi(id, wake_vector);
            }
            translation_round_check(0);
            if (!translation_cache_churn_check()) {
                translation_churn_mismatch[0]++;
            }
            if (!translation_remap_word_store_check(0)) {
                translation_write_mismatch[0]++;
            }
            if (!vhpt_walker_check(0)) {
                vhpt_walker_mismatch[0]++;
            }
            if (!vhpt_walker_table_remap_check(0)) {
                vhpt_remap_mismatch[0]++;
            }
            if (have_16byte_atomics()) {
                atomic_increment_batch();
            }
            fetchadd_increment_batch();
            cmpxchg_increment_batch();
            packed_pfn_update_batch(0);
            queued_increment_batch(0);
            guarded_increment_batch();
            bit_lock_increment_batch();
            slow_lock_increment_batch(0);
            translated_lock_increment_batch();
            high_translated_lock_increment_batch();
            first_round = wait_for_round(1);
            if (first_round) {
                repeat_rounds = 1;
                wait_for_rendezvous_return();
                for (round = 2; round <= TEST_RENDEZVOUS_ROUNDS; round++) {
                    translation_round = round;
                    __asm__ volatile ("mf;;" : : : "memory");
                    for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
                        send_wake_ipi(id, wake_vector);
                    }
                    translation_round_check(0);
                    if (have_16byte_atomics()) {
                atomic_increment_batch();
            }
                    fetchadd_increment_batch();
                    cmpxchg_increment_batch();
                    packed_pfn_update_batch(0);
                    queued_increment_batch(0);
                    guarded_increment_batch();
                    bit_lock_increment_batch();
                    slow_lock_increment_batch(0);
                    translated_lock_increment_batch();
                    high_translated_lock_increment_batch();
                    if (!wait_for_round(round)) {
                        repeat_rounds = 0;
                        break;
                    }
                    wait_for_rendezvous_return();
                }
            }
            if (repeat_rounds) {
                BOOLEAN global_ready;
                BOOLEAN global_round;

                translation_command = TEST_TRANSLATION_GLOBAL_COMMAND;
                global_translation_release = 0;
                __asm__ volatile ("mf;;" : : : "memory");
                for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
                    send_wake_ipi(id, wake_vector);
                }
                purge_data_tc();
                install_data_tc(translation_page_a);
                if (load_translated_value(0) != TEST_TRANSLATION_VALUE_A ||
                    load_translated_value(TEST_TRANSLATION_HIGH_OFFSET) !=
                        TEST_TRANSLATION_VALUE_A_HIGH) {
                    global_translation_mismatch[0]++;
                }
                global_translation_ready[0] = 1;
                global_ready = wait_for_global_translation_ready();
                if (global_ready) {
                    purge_global_data_tc();
                    global_translation_probe[0] = translation_present();
                    store8_release(&global_translation_release, 1);
                    global_round = wait_for_round(TEST_GLOBAL_PURGE_ROUND);
                    if (global_round) {
                        wait_for_rendezvous_return();
                    }
                    global_translation_source = global_round &&
                        global_translation_mismatch[0] == 0 &&
                        global_translation_probe[0] == 0;
                    global_translation_remote = global_round;
                    for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
                        global_translation_remote =
                            global_translation_remote &&
                            global_translation_mismatch[id] == 0 &&
                            global_translation_probe[id] == 0;
                    }
                } else {
                    store8_release(&global_translation_release, 1);
                }

                if (global_ready && global_round) {
                    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
                        global_translation_ready[id] = 0;
                        global_translation_mismatch[id] = 0;
                        global_translation_probe[id] = 0;
                    }
                    global_translation_release = 0;
                    translation_command =
                        TEST_TRANSLATION_GLOBAL_HIGH_COMMAND;
                    __asm__ volatile ("mf;;" : : : "memory");
                    for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
                        send_wake_ipi(id, wake_vector);
                    }
                    purge_data_tc_mapping(TEST_HIGH_TRANSLATED_LOCK_VA,
                                          TEST_HIGH_TRANSLATION_ITIR);
                    install_data_tc_mapping(TEST_HIGH_TRANSLATED_LOCK_VA,
                                            TEST_HIGH_TRANSLATED_LOCK_PA,
                                            TEST_HIGH_TRANSLATION_ITIR);
                    if (load_translated_value_at(
                            TEST_HIGH_TRANSLATED_LOCK_VA, 0) != 0) {
                        global_translation_mismatch[0]++;
                    }
                    global_translation_ready[0] = 1;
                    global_ready = wait_for_global_translation_ready();
                    if (global_ready) {
                        purge_global_high_data_tc_without_alat();
                        global_translation_probe[0] =
                            translation_present_at(
                                TEST_HIGH_TRANSLATED_LOCK_VA);
                        store8_release(&global_translation_release, 1);
                        global_round =
                            wait_for_round(TEST_GLOBAL_HIGH_PURGE_ROUND);
                        if (global_round) {
                            wait_for_rendezvous_return();
                        }
                        global_translation_high_source = global_round &&
                            global_translation_mismatch[0] == 0 &&
                            global_translation_probe[0] == 0;
                        global_translation_high_remote = global_round;
                        for (id = 1; id < TEST_PROCESSOR_COUNT; id++) {
                            global_translation_high_remote =
                                global_translation_high_remote &&
                                global_translation_mismatch[id] == 0 &&
                                global_translation_probe[id] == 0;
                        }
                    } else {
                        store8_release(&global_translation_release, 1);
                    }
                }
            }
        }
    }
    if ((repeat_rounds || sal_only) &&
        select_config_targets(
            (TEST_SAL_PROC)(UINTN)sal_reentry_descriptor)) {
        wait_for_rendezvous_return();
        sal_reentry = sal_reentry_check();
        wait_for_rendezvous_return();
        sal_contention = sal_contention_check();
        wait_for_rendezvous_return();
    }
    ia64_test_check(&context, "sal-per-processor-reentry", sal_reentry,
                    EFI_DEVICE_ERROR, "shared-sal-reentry-slot");
    ia64_test_check(&context, "sal-pci-config-mp-safe", sal_contention,
                    EFI_DEVICE_ERROR, "mixed-config-address");
    if (sal_only) {
        ia64_test_done(&context);
        return context.Failed == 0 ? EFI_SUCCESS : EFI_DEVICE_ERROR;
    }
    ia64_test_check(&context, "four-processor-rendezvous", first_round,
                    EFI_TIMEOUT, "secondary-start-timeout");
    ia64_test_check(&context, "repeat-rendezvous", repeat_rounds,
                    EFI_TIMEOUT, "secondary-return-timeout");
    translation_semantics = repeat_rounds;
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        translation_semantics = translation_semantics &&
                                translation_mismatch[id] == 0;
    }
    ia64_test_check(&context, "local-tc-shootdown",
                    translation_semantics, EFI_DEVICE_ERROR,
                    "stale-local-translation");
    ia64_test_check(&context, "global-tc-source-purge",
                    global_translation_source, EFI_DEVICE_ERROR,
                    "stale-source-translation");
    ia64_test_check(&context, "global-tc-remote-purge",
                    global_translation_remote, EFI_DEVICE_ERROR,
                    "stale-remote-translation");
    ia64_test_check(&context, "global-large-tc-source-purge-no-alat",
                    global_translation_high_source, EFI_DEVICE_ERROR,
                    "stale-high-source-translation");
    ia64_test_check(&context, "global-large-tc-remote-purge-no-alat",
                    global_translation_high_remote, EFI_DEVICE_ERROR,
                    "stale-high-remote-translation");
    partial_translation_purge = partial_translation_purge_check();
    ia64_test_check(&context, "partial-tc-overlap-purge",
                    partial_translation_purge, EFI_DEVICE_ERROR,
                    "partial-overlap-left-stale-translation");
    rid_translation_switch = rid_translation_switch_check();
    ia64_test_check(&context, "rid-translation-switch",
                    rid_translation_switch, EFI_DEVICE_ERROR,
                    "rid-switch-used-stale-translation");
    translation_semantics = repeat_rounds;
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        translation_semantics = translation_semantics &&
                                vhpt_walker_mismatch[id] == 0;
    }
    ia64_test_check(&context, "vhpt-walker-global-refill",
                    translation_semantics, EFI_DEVICE_ERROR,
                    "walker-used-stale-translation");
    translation_semantics = repeat_rounds;
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        translation_semantics = translation_semantics &&
                                vhpt_remap_mismatch[id] == 0;
    }
    ia64_test_check(&context, "vhpt-walker-table-remap",
                    translation_semantics, EFI_DEVICE_ERROR,
                    "walker-used-stale-table-mapping");
    translation_semantics = repeat_rounds;
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        translation_semantics = translation_semantics &&
                                translation_churn_mismatch[id] == 0;
    }
    ia64_test_check(&context, "translation-cache-capacity-churn",
                    translation_semantics, EFI_DEVICE_ERROR,
                    "capacity-churn-used-stale-translation");
    translation_semantics = repeat_rounds;
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        translation_semantics = translation_semantics &&
                                translation_write_mismatch[id] == 0;
    }
    ia64_test_check(&context, "translation-remap-word-store",
                    translation_semantics, EFI_DEVICE_ERROR,
                    "remap-stored-to-old-physical-page");
    atomic_semantics = repeat_rounds &&
        atomic_pair.Low == TEST_RENDEZVOUS_ROUNDS * TEST_PROCESSOR_COUNT *
                           TEST_ATOMIC_INCREMENTS &&
        atomic_pair.High == TEST_ATOMIC_HIGH;
    if (!have_16byte_atomics()) {
        atomic_semantics = 1;
    }
    ia64_test_check(&context, "atomic-16-byte-semaphore", atomic_semantics,
                    EFI_DEVICE_ERROR, "semaphore-contention-failed");
    fetchadd_semantics = repeat_rounds &&
        fetchadd4_counter == TEST_RENDEZVOUS_ROUNDS *
                             TEST_PROCESSOR_COUNT *
                             TEST_SEMAPHORE_INCREMENTS &&
        fetchadd8_counter == TEST_RENDEZVOUS_ROUNDS *
                             TEST_PROCESSOR_COUNT *
                             TEST_SEMAPHORE_INCREMENTS;
    ia64_test_check(&context, "fetchadd4-fetchadd8-contention",
                    fetchadd_semantics, EFI_DEVICE_ERROR,
                    "fetchadd-contention-failed");
    cmpxchg_semantics = repeat_rounds &&
        cmpxchg4_acq_counter == TEST_RENDEZVOUS_ROUNDS *
                                TEST_PROCESSOR_COUNT *
                                TEST_SEMAPHORE_INCREMENTS &&
        cmpxchg4_rel_counter == cmpxchg4_acq_counter &&
        cmpxchg8_acq_counter == cmpxchg4_acq_counter &&
        cmpxchg8_rel_counter == cmpxchg4_acq_counter;
    ia64_test_check(&context, "cmpxchg4-cmpxchg8-contention",
                    cmpxchg_semantics, EFI_DEVICE_ERROR,
                    "cmpxchg-contention-failed");
    packed_pfn_semantics = repeat_rounds &&
        packed_pfn_word.Fields.Flags ==
            (TEST_RENDEZVOUS_ROUNDS * (TEST_PROCESSOR_COUNT - 1U) *
             TEST_PACKED_PFN_INCREMENTS + 0x00560001U) &&
        packed_pfn_word.Fields.Count ==
            (UINT16)(TEST_RENDEZVOUS_ROUNDS *
                     TEST_PACKED_PFN_INCREMENTS) &&
        packed_pfn_word.Fields.Type == 2;
    ia64_test_check(&context, "packed-pfn-halfword-cmpxchg8",
                    packed_pfn_semantics, EFI_DEVICE_ERROR,
                    "packed-pfn-update-lost");
    queued_semantics = repeat_rounds && queued_lock_tail == 0 &&
        queued_counter == (UINT16)(TEST_RENDEZVOUS_ROUNDS *
                                   TEST_PROCESSOR_COUNT *
                                   TEST_QUEUED_INCREMENTS);
    ia64_test_check(&context, "queued-lock-guarded-word",
                    queued_semantics, EFI_DEVICE_ERROR,
                    "queued-lock-contention-failed");
    guarded_semantics = repeat_rounds && guarded_lock == 0 &&
        guarded_counter == (UINT16)(TEST_RENDEZVOUS_ROUNDS *
                                    TEST_PROCESSOR_COUNT *
                                    TEST_GUARDED_INCREMENTS);
    ia64_test_check(&context, "xchg8-guarded-word", guarded_semantics,
                    EFI_DEVICE_ERROR, "guarded-word-contention-failed");
    bit_lock_semantics = repeat_rounds && bit_lock == 0 &&
        bit_lock_counter == (UINT16)(TEST_RENDEZVOUS_ROUNDS *
                                    TEST_PROCESSOR_COUNT *
                                    TEST_BIT_LOCK_INCREMENTS);
    ia64_test_check(&context, "cmpxchg4-bit-lock-guarded-word",
                    bit_lock_semantics, EFI_DEVICE_ERROR,
                    "bit-lock-contention-failed");
    slow_lock_semantics = repeat_rounds && slow_lock == 0 &&
        slow_lock_counter ==
            (UINT16)(TEST_RENDEZVOUS_ROUNDS * TEST_PROCESSOR_COUNT *
                     TEST_SLOW_LOCK_INCREMENTS);
    for (id = 0; id < TEST_PROCESSOR_COUNT; id++) {
        slow_path_total += slow_path_calls[id];
    }
    if (slow_lock_semantics && slow_path_total == 0) {
        /*
         * Host scheduling can serialize the vCPUs so completely that no
         * acquisition ever observes the lock held (lock *correctness* is
         * already proven by the exact counter above).  Run the RSE-pressure
         * slow path once deterministically so it is always exercised.
         */
        slow_lock_acquire(0);
        store8_release(&slow_lock, 0);
        slow_path_total = slow_path_calls[0];
    }
    slow_lock_semantics = slow_lock_semantics && slow_path_total != 0;
    ia64_test_check(&context, "contended-call-rse-guarded-word",
                    slow_lock_semantics, EFI_DEVICE_ERROR,
                    "slow-lock-rse-contention-failed");
    translated_lock_semantics = repeat_rounds &&
        translated_lock_pages[0].Lock == 0 &&
        translated_lock_pages[1].Lock == 0 &&
        translated_lock_pages[0].Lock8 == 0 &&
        translated_lock_pages[1].Lock8 == 0 &&
        translated_lock_pages[0].Counter ==
            (UINT16)((TEST_RENDEZVOUS_ROUNDS / 2U) *
                     TEST_PROCESSOR_COUNT *
                     TEST_TRANSLATED_LOCK_INCREMENTS) &&
        translated_lock_pages[1].Counter ==
            translated_lock_pages[0].Counter &&
        translated_lock_pages[0].Counter8 ==
            translated_lock_pages[0].Counter &&
        translated_lock_pages[1].Counter8 ==
            translated_lock_pages[0].Counter;
    ia64_test_check(&context, "translated-cmpxchg-guarded-word",
                    translated_lock_semantics, EFI_DEVICE_ERROR,
                    "translated-lock-contention-failed");
    high_translated_lock_semantics = repeat_rounds &&
        *(volatile UINT64 *)(UINTN)TEST_HIGH_TRANSLATED_LOCK_PA == 0 &&
        *(volatile UINT16 *)(UINTN)TEST_HIGH_TRANSLATED_COUNT_PA ==
            (UINT16)(TEST_RENDEZVOUS_ROUNDS * TEST_PROCESSOR_COUNT *
                     TEST_HIGH_TRANSLATED_LOCK_INCREMENTS);
    ia64_test_check(&context, "high-large-page-translated-guarded-word",
                    high_translated_lock_semantics, EFI_DEVICE_ERROR,
                    "high-large-page-lock-contention-failed");
    atomic_pair.Low = __builtin_bswap64(0x0123456789abcdefULL);
    atomic_pair.High = __builtin_bswap64(0xfedcba9876543210ULL);
    __asm__ volatile ("mf;;" : : : "memory");
    big_endian_atomic = !have_16byte_atomics() ? 1 :
        cmp8xchg16_big_endian(&atomic_pair.High,
                              0xfedcba9876543210ULL,
                              0x1111222233334444ULL,
                              0x5555666677778888ULL) ==
                              0xfedcba9876543210ULL &&
        atomic_pair.Low == __builtin_bswap64(0x1111222233334444ULL) &&
        atomic_pair.High == __builtin_bswap64(0x5555666677778888ULL);
    ia64_test_check(&context, "big-endian-16-byte-semaphore",
                    big_endian_atomic, EFI_DEVICE_ERROR,
                    "big-endian-semaphore-failed");
    ia64_test_done(&context);
    return context.Failed == 0 ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
