#!/usr/bin/env python3
"""A state saved in IA-32 code goes on with the IA-32 features."""

from __future__ import annotations

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from ia64.encoding import *
from ia64.test_idle_sleep import (Guest, TIMEOUT_S, WORD_A, WORD_B, check,
                                  main)


MADISON = ("-cpu", "madison")


def _echo_program():
    return [
        *ia32_environment_bundles(0x700, 0x20, csd=IA32_TEST_CSD | (1 << 62)),
        (0x10, 0x10, nop_m(), nop_i(), br_cond(0x10, 0x700)),
        (0x20, *movl_mlx(8, 0x100)),
        (0x30, 0x00, nop_m(), mov_br_gr(7, 8), nop_i()),
        (0x40, 0x10, nop_m(), nop_i(), br_indirect(7, btype=1)),
        # CMOVcc is an invalid opcode for a processor without the features.
        ia32_bundle(0x100, bytes.fromhex(
            "a1 00 80 00 00 "       # mov eax,[WORD_A]
            "85 c0 "                # test eax,eax
            "0f 45 d8 "             # cmovne ebx,eax
            "89 1d 00 c0 00 00")),  # mov [WORD_B],ebx
        ia32_bundle(0x110, bytes.fromhex(
            "eb ee")),              # jmp 0x100
    ]


def test_ia32_loop_runs_after_load(qemu):
    with Guest(qemu, _echo_program(), extra=MADISON) as guest:
        state = guest.path / "state"
        guest.write(WORD_A, 5)
        guest.qmp.execute("cont")
        guest.wait_value(WORD_B, 5)
        guest.qmp.execute("stop")
        guest.qmp.wait_event("STOP", timeout_s=TIMEOUT_S)
        guest.qmp.execute("migrate", {"uri": f"file:{state}"})
        guest.wait(lambda: guest.qmp.execute("query-migrate")["status"] ==
                   "completed", "the saved state")
        with Guest(qemu, _echo_program(), extra=(
                *MADISON, "-incoming", f"file:{state}")) as loaded:
            loaded.wait(lambda: loaded.qmp.execute("query-status")["status"]
                        in ("paused", "postmigrate"), "the loaded state")
            check(loaded.read(WORD_B) == 5, "the RAM was not loaded")
            loaded.qmp.execute("cont")
            loaded.write(WORD_A, 7)
            loaded.wait_value(WORD_B, 7)


if __name__ == "__main__":
    raise SystemExit(main([test_ia32_loop_runs_after_load]))
