/*
 * QEMU TCG Single Threaded vCPUs implementation
 *
 * Copyright 2020 SUSE LLC
 *
 * This work is licensed under the terms of the GNU GPL, version 2 or later.
 * See the COPYING file in the top-level directory.
 */

#ifndef TCG_ACCEL_OPS_RR_H
#define TCG_ACCEL_OPS_RR_H

#define TCG_KICK_PERIOD (NANOSECONDS_PER_SECOND / 10)
/*
 * How long each other vCPU runs after one yielded (EXCP_YIELD), until the
 * round is back at the yielder.  Kept below host timer resolution: the
 * deadline has passed by the time the main loop wakes for the timer change,
 * so it kicks at once and does not sleep on a host timer (a VMware guest woke
 * 15 ms late for a 100 us one).  Under icount it is exact virtual time.
 */
#define TCG_YIELD_SLICE (NANOSECONDS_PER_SECOND / 100000)

/* Kick all RR vCPUs. */
void rr_kick_vcpu_thread(CPUState *unused);

/* start the round robin vcpu thread */
void rr_start_vcpu_thread(CPUState *cpu);

#endif /* TCG_ACCEL_OPS_RR_H */
