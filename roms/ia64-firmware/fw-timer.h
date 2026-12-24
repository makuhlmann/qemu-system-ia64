/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The timer interrupt behind the EFI timer events (EFI 1.10 5.1): the
 * constants for entry.S and firmware.c, the interface for the other modules.
 */
#ifndef FW_TIMER_H
#define FW_TIMER_H

/* What HP's rx2600 firmware uses; Intel's SDV firmware has the same vector. */
#define IA64_FW_TIMER_VECTOR        0x80
#define FW_TIMER_PERIOD_US          5000U
/* What cr.ivr reads without a pending interrupt (SDM Vol. 2 5.8.3.2). */
#define IA64_FW_SPURIOUS_VECTOR     15

/*
 * The memory stack (from the top) and the register backing store (from the
 * bottom) of the tick handler and of the notification functions it calls.
 */
#define IA64_FW_TIMER_STACK_SIZE    0x10000

#ifndef __ASSEMBLER__
#include "fw-base.h"

/* A tick came while firmware code ran, which it does not interrupt. */
extern volatile BOOLEAN mTimerTickPending;

void fw_timer_start(void);
void fw_timer_stop(void);
/* Boot services time: register bank 1, interrupts on. */
void fw_timer_enable_interrupts(void);
BOOLEAN fw_timer_running(void);
/* Reads the interrupt; for the tick, sets the next deadline and returns 1. */
BOOLEAN fw_timer_acknowledge(void);
/* The debug agent's handler has its context on, and cannot nest. */
void fw_timer_tick_masked(UINT64 Iip);
void fw_poll_timers(void);

/* For firmware code that waits, or that an image calls again and again. */
static inline void fw_timer_service(void)
{
    if (mTimerTickPending) {
        fw_poll_timers();
    }
}
#endif

#endif
