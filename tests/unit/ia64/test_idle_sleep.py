#!/usr/bin/env python3
"""Tests of the sleep in idle loops (target/ia64/idle.c).

Small programs spin on memory while the test, as a device, writes to it
through the qtest socket.  The trace events ia64_idle_* show the sleeps, the
wakes with their reasons and the refused loops.
"""

from __future__ import annotations

from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import time
import traceback

if __package__:
    from .process import kill_process, terminate_process
    from .qmp import QmpClient, QmpError
    from . import encoding
    from .encoding import *
    from .runner import Completion, MicroProgram, _command, encode_bundles
    from .state import StateExpectation
else:
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    from ia64.process import kill_process, terminate_process
    from ia64.qmp import QmpClient, QmpError
    from ia64 import encoding
    from ia64.encoding import *
    from ia64.runner import (Completion, MicroProgram, _command,
                             encode_bundles)
    from ia64.state import StateExpectation


TIMEOUT_S = 20.0

# Words in RAM.  Each has a page of its own.
WORD_A = 0x8000
WORD_B = 0xc000
WORD_C = 0x10000
BACKING_STORE = 0x20000
IVA = 0x200000
CPU1_ENTRY = 0x100000
CPU1_MAIN = CPU1_ENTRY + 0x30


class Guest:
    def __init__(self, qemu, bundles, *, smp="1", extra=()):
        self.dir = tempfile.TemporaryDirectory()
        self.path = Path(self.dir.name)
        program = MicroProgram(
            name="idle-sleep",
            bundles=encode_bundles(encoding.normalized_bundles(bundles),
                                   encoding.bundle_words),
            entry=0x10, expected=StateExpectation(),
            completion=Completion(None), smp=smp, extra_args=tuple(extra))
        self.stderr = open(self.path / "stderr", "w", encoding="utf-8")
        self.proc = subprocess.Popen(
            _command(qemu, program) + [
                "-trace", "ia64_idle_*",
                "-qtest", f"unix:{self.path}/qtest,server=on,wait=off",
                "-qtest-log", "/dev/null",
            ],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.stderr,
            text=True, bufsize=1)
        self.qtest = None
        self.qmp = QmpClient(self.proc.stdout, self.proc.stdin)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        if self.qtest:
            self.qtest.close()
        if self.proc.poll() is None:
            try:
                self.qmp.execute("quit", timeout_s=1.0)
                self.proc.wait(timeout=2)
            except (QmpError, BrokenPipeError, subprocess.TimeoutExpired):
                kill_process(self.proc)
        if exc[0]:
            sys.stderr.write("".join(self.log().splitlines(True)[-20:]))
        self.stderr.close()
        self.dir.cleanup()

    def command(self, line):
        if not self.qtest:
            self.qtest = socket.socket(socket.AF_UNIX)
            self.qtest.settimeout(TIMEOUT_S)
            self.qtest.connect(str(self.path / "qtest"))
        self.qtest.sendall((line + "\n").encode())
        reply = b""
        while not reply.endswith(b"\n"):
            reply += self.qtest.recv(4096)
        if not reply.startswith(b"OK"):
            raise RuntimeError(f"qtest {line!r}: {reply!r}")
        return reply.decode().split()[1:]

    def write(self, addr, value):
        self.command(f"writeq {addr:#x} {value:#x}")

    def read(self, addr):
        return int(self.command(f"readq {addr:#x}")[0], 0)

    def wait_value(self, addr, value):
        self.wait(lambda: self.read(addr) == value,
                  f"[{addr:#x}] == {value:#x}")

    def log(self):
        return (self.path / "stderr").read_text(encoding="utf-8")

    def events(self, name, cpu=0):
        return re.findall(rf"\bia64_idle_{name} cpu={cpu} (.*)", self.log())

    def wakes(self, reason, cpu=0):
        return sum(f"reason={reason} " in event
                   for event in self.events("wake", cpu))

    def wait(self, condition, what):
        deadline = time.monotonic() + TIMEOUT_S
        while not condition():
            if time.monotonic() > deadline:
                raise RuntimeError(f"timed out waiting for {what}")
            if self.proc.poll() is not None:
                raise RuntimeError(f"QEMU exited while waiting for {what}")
            time.sleep(0.002)

    def wait_sleep(self, cpu=0):
        seen = len(self.events("sleep", cpu))
        self.wait(lambda: len(self.events("sleep", cpu)) > seen,
                  f"a sleep of CPU {cpu}")


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def echo_loop(base, source, echo):
    """Copy @source to @echo whenever it changes, and spin until then."""
    return [
        (base, *movl_mlx(3, source)),
        (base + 0x10, *movl_mlx(4, echo)),
        (base + 0x20, 0x01, adds(5, 0, 0), nop_i(), nop_i()),
        # The loop: a load, a compare and a branch.
        (base + 0x30, 0x01, ld8(6, 3), nop_i(), nop_i()),
        (base + 0x40, 0x01, nop_m(), cmp_eq(7, 8, 5, 6), nop_i()),
        (base + 0x50, 0x10, nop_m(), nop_i(),
         br_cond(base + 0x50, base + 0x30, qp=7)),
        (base + 0x60, 0x01, st8(4, 6), adds(5, 0, 6), nop_i()),
        (base + 0x70, 0x10, nop_m(), nop_i(),
         br_cond(base + 0x70, base + 0x30)),
    ]


def wake_cpu1(base):
    """CPU 0 sends the IPI that starts CPU 1 at CPU1_ENTRY."""
    return [
        (base, *movl_mlx(2, (1 << 63) | 0xfee01000)),
        (base + 0x10, 0x01, adds(3, 0xf0, 0), nop_i(), nop_i()),
        (base + 0x20, 0x01, st8(2, 3), nop_i(), nop_i()),
    ]


def cpu1_start():
    """CPU 1 takes the IPI; a pending interrupt would keep it awake."""
    return [
        (CPU1_ENTRY, 0x01, mov_m_cr_gr(2, IA64_CR_SAPIC_IVR), nop_i(),
         nop_i()),
        (CPU1_ENTRY + 0x10, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         nop_i()),
        (CPU1_ENTRY + 0x20, 0x01, srlz_d(), nop_i(), nop_i()),
    ]


def test_device_store_wakes(qemu):
    """A store by a device wakes the vCPU that polls the word."""
    with Guest(qemu, echo_loop(0x10, WORD_A, WORD_B)) as guest:
        guest.qmp.execute("cont")
        for value in range(1, 21):
            guest.wait_sleep()
            guest.write(WORD_A, value)
            guest.wait_value(WORD_B, value)
        check(guest.wakes("store") >= 5, "stores by a device did not wake")


def test_neighbour_store_does_not_wake(qemu):
    """A store to another word of the page is no reason to wake."""
    with Guest(qemu, echo_loop(0x10, WORD_A, WORD_B)) as guest:
        guest.qmp.execute("cont")
        guest.wait_sleep()
        for value in range(1, 200):
            guest.write(WORD_A + 8, value)
        check(guest.wakes("store") == 0, "a store beside the word woke")


def relay_bundles():
    """CPU 1 copies WORD_A to WORD_B, and CPU 0 copies that to WORD_C."""
    return [*wake_cpu1(0x10), *echo_loop(0x40, WORD_B, WORD_C),
            *cpu1_start(), *echo_loop(CPU1_MAIN, WORD_A, WORD_B)]


def _other_cpu_store_wakes(qemu, *extra):
    bundles = relay_bundles()
    with Guest(qemu, bundles, smp="2", extra=extra) as guest:
        guest.qmp.execute("cont")
        for value in range(1, 21):
            guest.wait_sleep(0)
            guest.write(WORD_A, value)
            guest.wait_value(WORD_C, value)
        check(guest.wakes("store", 0) >= 5,
              "stores by the other vCPU did not wake")
        check(guest.wakes("store", 1) >= 5, "stores by a device did not wake")


def test_other_cpu_store_wakes(qemu):
    """A store by another vCPU wakes, with a host thread for each vCPU."""
    _other_cpu_store_wakes(qemu, "-accel", "tcg,thread=multi")


def test_other_cpu_store_wakes_rr(qemu):
    """The same with one host thread for all vCPUs."""
    _other_cpu_store_wakes(qemu, "-accel", "tcg,thread=single")


PURGE_VA = 0x40000000


def purge_bundles(purges):
    """CPU 0 echoes a word at PURGE_VA, and CPU 1 purges that translation.

    The page holds WORD_A first.  A miss maps it to that of WORD_B.  CPU 1
    issues @purges for each new value of WORD_C, that page the last, and then
    copies the value.
    """
    return [
        (0x10, *movl_mlx(3, IVA)),
        (0x20, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),      # cr.iva
        (0x30, *movl_mlx(3, PURGE_VA)),
        (0x40, *movl_mlx(4, WORD_A | DTR_PTE_WB)),
        (0x50, 0x01, mov_m_gr_cr(3, 20), adds(5, 12 << 2, 0), nop_i()),
        (0x60, 0x01, mov_m_gr_cr(5, 21), nop_i(), nop_i()),
        (0x70, 0x01, itc_d(4), nop_i(), nop_i()),
        *wake_cpu1(0x80),
        (0xb0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_DT)),
        (0xc0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        *echo_loop(0xd0, PURGE_VA, PURGE_VA + 8),
        (IVA + IA64_ALT_DTLB_VECTOR, *movl_mlx(16, WORD_B | DTR_PTE_WB)),
        (IVA + IA64_ALT_DTLB_VECTOR + 0x10, 0x01, adds(17, 12 << 2, 0),
         nop_i(), nop_i()),
        (IVA + IA64_ALT_DTLB_VECTOR + 0x20, 0x01, mov_m_gr_cr(17, 21),
         nop_i(), nop_i()),
        (IVA + IA64_ALT_DTLB_VECTOR + 0x30, 0x01, itc_d(16), nop_i(),
         nop_i()),
        (IVA + IA64_ALT_DTLB_VECTOR + 0x40, 0x11, nop_m(), nop_i(), rfi_b()),
        *cpu1_start(),
        (CPU1_MAIN, *movl_mlx(3, WORD_C)),
        (CPU1_MAIN + 0x10, 0x01, adds(4, 8, 3), adds(5, 0, 0),
         adds(10, 12 << 2, 0)),
        (CPU1_MAIN + 0x20, 0x01, ld8(6, 3), nop_i(), nop_i()),
        (CPU1_MAIN + 0x30, 0x01, nop_m(), cmp_eq(7, 8, 5, 6), nop_i()),
        (CPU1_MAIN + 0x40, 0x10, nop_m(), nop_i(),
         br_cond(CPU1_MAIN + 0x40, CPU1_MAIN + 0x20, qp=7)),
        (CPU1_MAIN + 0x50, *movl_mlx(9, PURGE_VA - (purges - 1) * 0x100000)),
        (CPU1_MAIN + 0x60, *movl_mlx(11, 0x100000)),
        (CPU1_MAIN + 0x70, 0x01, adds(12, purges - 1, 0), nop_i(), nop_i()),
        (CPU1_MAIN + 0x80, 0x01, nop_m(), nop_i(), mov_lc_gr(12)),
        (CPU1_MAIN + 0x90, 0x01, ptc_g(9, 10), nop_i(), nop_i()),
        (CPU1_MAIN + 0xa0, 0x11, add(9, 9, 11), nop_i(),
         br_cloop(CPU1_MAIN + 0xa0, CPU1_MAIN + 0x90)),
        (CPU1_MAIN + 0xb0, 0x01, st8(4, 6), adds(5, 0, 6), nop_i()),
        (CPU1_MAIN + 0xc0, 0x10, nop_m(), nop_i(),
         br_cond(CPU1_MAIN + 0xc0, CPU1_MAIN + 0x20)),
    ]


def _global_purge(qemu, purges, *extra, sleeps=True, limit=False):
    with Guest(qemu, purge_bundles(purges), smp="2", extra=extra) as guest:
        guest.qmp.execute("cont")
        guest.write(WORD_A, 1)
        guest.wait_value(WORD_A + 8, 1)
        if sleeps:
            guest.wait_sleep(0)
        guest.write(WORD_C, 1)
        guest.wait_value(WORD_C + 8, 1)
        if not limit:
            guest.write(WORD_A, 2)
        guest.write(WORD_B, 3)
        guest.wait_value(WORD_B + 8, 3)
        check(guest.read(WORD_A + 8) == 1,
              "CPU 0 used a translation that CPU 1 had purged")
        check(not limit or guest.wakes("limit", 0) > 0,
              "something else ended the sleep")


def test_global_purge_of_sleeper(qemu):
    """A global purge does not wake, and the sleep still ends soon."""
    _global_purge(qemu, 1, limit=True)


def test_global_purge_before_wake(qemu):
    """A vCPU that wakes does the purge before it goes on."""
    _global_purge(qemu, 1)


def test_global_purges_before_wake_overflow(qemu):
    """The same with more purges than a vCPU keeps."""
    _global_purge(qemu, 40)


def test_global_purge_before_wake_rr(qemu):
    """The same with one host thread for all vCPUs."""
    _global_purge(qemu, 1, "-accel", "tcg,thread=single")


def test_global_purge_of_running(qemu):
    """A vCPU that runs does it before ptc.g ends."""
    _global_purge(qemu, 1, "-global", "ia64-cpu.idle-sleep=off", sleeps=False)


def test_global_purges_of_running(qemu):
    _global_purge(qemu, 40, "-global", "ia64-cpu.idle-sleep=off",
                  sleeps=False)


def timer_bundles(period_ms, main):
    """@main with an interval timer whose handler counts in WORD_B."""
    period = period_ms * IA64_ITC_TICKS_PER_MILLISECOND
    return [
        (0x10, *movl_mlx(3, IVA)),
        (0x20, 0x01, mov_m_gr_cr(3, 2), nop_i(), nop_i()),      # cr.iva
        (0x30, 0x01, srlz_i(), nop_i(), nop_i()),
        (0x40, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_TPR), adds(3, 0x40, 0),
         nop_i()),
        (0x50, 0x01, mov_m_gr_cr(3, IA64_CR_ITV), nop_i(), nop_i()),
        (0x60, *movl_mlx(4, period)),
        (0x70, 0x01, mov_m_ar_gr(3, 44), nop_i(), nop_i()),
        (0x80, 0x01, nop_m(), add(3, 3, 4), nop_i()),
        (0x90, 0x01, mov_m_gr_cr(3, IA64_CR_ITM), nop_i(), nop_i()),
        (0xa0, 0x01, srlz_d(), nop_i(), nop_i()),
        (0xb0, *movl_mlx(19, IA64_PSR_IC | IA64_PSR_I | IA64_PSR_BN)),
        (0xc0, 0x08, mov_gr_psr_full(19), srlz_d(), nop_i()),
        *main,
        (IVA + 0x3000, 0x01, mov_m_cr_gr(16, IA64_CR_SAPIC_IVR), nop_i(),
         nop_i()),
        (IVA + 0x3010, *movl_mlx(18, WORD_B)),
        (IVA + 0x3020, 0x01, ld8(19, 18), nop_i(), nop_i()),
        (IVA + 0x3030, 0x01, adds(19, 1, 19), nop_i(), nop_i()),
        (IVA + 0x3040, 0x01, st8(18, 19), nop_i(), nop_i()),
        (IVA + 0x3050, *movl_mlx(17, period)),
        (IVA + 0x3060, 0x01, mov_m_ar_gr(20, 44), nop_i(), nop_i()),
        (IVA + 0x3070, 0x01, nop_m(), add(20, 20, 17), nop_i()),
        (IVA + 0x3080, 0x01, mov_m_gr_cr(20, IA64_CR_ITM), nop_i(), nop_i()),
        (IVA + 0x3090, 0x01, mov_m_gr_cr(0, IA64_CR_SAPIC_EOI), nop_i(),
         nop_i()),
        (IVA + 0x30a0, 0x01, srlz_d(), nop_i(), nop_i()),
        (IVA + 0x30b0, 0x11, nop_m(), nop_i(), rfi_b()),
    ]


def test_interrupt_wakes(qemu):
    """An interrupt wakes, and the loop sleeps again after its rfi.

    The loop holds what idle loops of operating systems hold: PSR.i is off
    around the test of the word, and the test is in a function.
    """
    bundles = timer_bundles(4, [
        (0xd0, *movl_mlx(9, WORD_A)),
        (0xe0, 0x01, nop_m(), alloc(32, 2, 2, 0, 0), nop_i()),
        (0xf0, 0x01, rsm(IA64_PSR_I), nop_i(), nop_i()),
        (0x100, 0x10, nop_m(), nop_i(), br_call(0, 0x100, 0x200)),
        (0x110, 0x01, ssm(IA64_PSR_I), nop_i(), nop_i()),
        (0x120, 0x01, srlz_d(), nop_i(), nop_i()),
        (0x130, 0x10, nop_m(), nop_i(), br_cond(0x130, 0xf0, qp=7)),
        (0x140, 0x10, nop_m(), nop_i(), br_cond(0x140, 0x140)),

        (0x200, 0x01, nop_m(), alloc(32, 4, 4, 0, 0), nop_i()),
        (0x210, 0x01, ld8(33, 9), nop_i(), nop_i()),
        (0x220, 0x01, nop_m(), cmp_eq(7, 8, 0, 33), nop_i()),
        (0x230, 0x10, nop_m(), nop_i(), br_ret(0)),
    ])
    with Guest(qemu, bundles) as guest:
        guest.qmp.execute("cont")
        guest.wait(lambda: guest.read(WORD_B) >= 100, "100 ticks")
        check(guest.wakes("interrupt") >= 10, "interrupts did not wake")


def test_sleep_is_bounded(qemu):
    """A sleep ends after a while even if nothing happens."""
    with Guest(qemu, [
            (0x10, 0x10, nop_m(), nop_i(), br_cond(0x10, 0x10))]) as guest:
        guest.qmp.execute("cont")
        guest.wait(lambda: guest.wakes("limit") >= 3, "the limit of a sleep")


def test_property_turns_it_off(qemu):
    """idle-sleep=off."""
    with Guest(qemu, echo_loop(0x10, WORD_A, WORD_B),
               extra=("-global", "ia64-cpu.idle-sleep=off")) as guest:
        guest.qmp.execute("cont")
        time.sleep(0.3)
        guest.write(WORD_A, 1)
        guest.wait_value(WORD_B, 1)
        check("ia64_idle_" not in guest.log(), "a loop was probed")


UC = 1 << 63
SPILL_FRAME = [
    # The loop's frame of 40 registers and the function's 96 do not fit into
    # the physical file together: each call spills and each return fills.
    (0x20, 0x01, mov_m_gr_ar(3, 18), nop_i(), nop_i()),         # ar.bspstore
    (0x30, 0x01, nop_m(), alloc(32, 40, 40, 0, 0), nop_i()),
    (0x40, 0x10, nop_m(), nop_i(), br_call(0, 0x40, 0x100)),
    (0x50, 0x10, nop_m(), nop_i(), br_cond(0x50, 0x40)),
    (0x100, 0x01, nop_m(), alloc(32, 96, 96, 0, 0), nop_i()),
    (0x110, 0x10, nop_m(), nop_i(), br_ret(0)),
]


def _spin(*bundle):
    """The program that repeats one bundle with r3 = WORD_A."""
    return [
        (0x10, *movl_mlx(3, WORD_A)),
        (0x20, 0x01, *bundle),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x20)),
    ]


# Loops that end by themselves, that others can see, or that need more than
# RAM to go on.
REFUSED_LOOPS = {
    "the ITC": ("instruction", _spin(mov_m_ar_gr(9, 44), nop_i(), nop_i())),
    "a counter": ("no cycle", _spin(nop_m(), adds(9, 1, 9), nop_i())),
    "a semaphore": ("instruction",
                    _spin(xchg(3, 9, 3, 0), nop_i(), nop_i())),
    "a changing store": ("store", [
        (0x10, *movl_mlx(3, WORD_A)),
        (0x20, 0x01, st8(3, 9), nop_i(), nop_i()),
        (0x30, 0x01, nop_m(), adds(9, 1, 9), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_cond(0x40, 0x20)),
    ]),
    "a device register": ("access outside RAM", [
        (0x10, *movl_mlx(3, UC | 0xfec00000)),
        (0x20, 0x01, ld4(9, 3), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x20)),
    ]),
    "a deferred load": ("instruction", [
        (0x10, *movl_mlx(3, UC | WORD_A)),
        (0x20, 0x01, ld8_s(9, 3), nop_i(), nop_i()),
        (0x30, 0x10, nop_m(), nop_i(), br_cond(0x30, 0x20)),
    ]),
    "the backing store": ("no cycle", [
        (0x10, *movl_mlx(3, BACKING_STORE)), *SPILL_FRAME]),
}


def test_refused_loops(qemu):
    """Loops that a processor must go on with do not sleep."""
    for name, (reason, bundles) in REFUSED_LOOPS.items():
        with Guest(qemu, bundles) as guest:
            guest.qmp.execute("cont")
            guest.wait(lambda: len(guest.events("refuse")) >= 3,
                       f"the probe of {name}")
            wrong = [event for event in guest.events("refuse")
                     if f"reason={reason} " not in event]
            check(not wrong, f"{name}: refused for {wrong[:3]}")
            check(not guest.events("sleep"), f"{name}: the loop slept")


def test_silent_store_sleeps(qemu):
    """A loop may store what the word already holds."""
    with Guest(qemu, _spin(st8(3, 0), nop_i(), nop_i())) as guest:
        guest.qmp.execute("cont")
        guest.wait_sleep()


def test_saved_state_runs(qemu):
    """A state saved during a sleep goes on, also without this feature."""
    bundles = echo_loop(0x10, WORD_A, WORD_B)
    with Guest(qemu, bundles) as guest:
        state = guest.path / "state"
        guest.qmp.execute("cont")
        guest.wait_sleep()
        guest.qmp.execute("stop")
        guest.qmp.wait_event("STOP", timeout_s=TIMEOUT_S)
        guest.qmp.execute("migrate", {"uri": f"file:{state}"})
        guest.wait(lambda: guest.qmp.execute("query-migrate")["status"] ==
                   "completed", "the saved state")
        with Guest(qemu, bundles, extra=(
                "-incoming", f"file:{state}",
                "-global", "ia64-cpu.idle-sleep=off")) as loaded:
            loaded.wait(lambda: loaded.qmp.execute("query-status")["status"]
                        in ("paused", "postmigrate"), "the loaded state")
            loaded.qmp.execute("cont")
            loaded.write(WORD_A, 7)
            loaded.wait_value(WORD_B, 7)
        guest.qmp.execute("cont")
        guest.write(WORD_A, 9)
        guest.wait_value(WORD_B, 9)
        guest.wait_sleep()


def test_reset_ends_the_sleep(qemu):
    """A system reset during sleeps starts all vCPUs like the first one."""
    with Guest(qemu, relay_bundles(), smp="2") as guest:
        guest.qmp.execute("cont")
        for value in range(1, 6):
            guest.write(WORD_A, value)
            guest.wait_value(WORD_C, value)
            guest.wait_sleep(0)
            guest.wait_sleep(1)
            guest.qmp.execute("system_reset")
            guest.qmp.wait_event("RESET", timeout_s=TIMEOUT_S)


TESTS = [value for name, value in list(globals().items())
         if name.startswith("test_")]


def main(tests=TESTS) -> int:
    qemu = sys.argv[1]
    wanted = [test for test in tests
              if len(sys.argv) < 3 or test.__name__ in sys.argv[2:]]
    failed = 0

    print("TAP version 13")
    print(f"1..{len(wanted)}", flush=True)
    for number, test in enumerate(wanted, 1):
        try:
            test(qemu)
            print(f"ok {number} - {test.__name__}", flush=True)
        except Exception:                       # report, then go on
            failed += 1
            traceback.print_exc()
            print(f"not ok {number} - {test.__name__}", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
