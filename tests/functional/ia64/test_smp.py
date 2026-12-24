#!/usr/bin/env python3
"""Four-processor firmware rendezvous under multi-threaded TCG."""

# SPDX-License-Identifier: GPL-2.0-or-later

from pathlib import Path

from qemu_test import QemuSystemTest

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.media import make_fat_disk


SAL_CASES = {
    "sal-ap-wake", "sal-rendezvous-checksum", "sal-per-processor-reentry",
    "sal-pci-config-mp-safe",
}

SMP_CASES = SAL_CASES | {
    "four-processor-rendezvous", "repeat-rendezvous",
    "local-tc-shootdown", "global-tc-source-purge",
    "global-tc-remote-purge", "partial-tc-overlap-purge",
    "global-large-tc-source-purge-no-alat",
    "global-large-tc-remote-purge-no-alat",
    "rid-translation-switch", "translation-cache-capacity-churn",
    "translation-remap-word-store",
    "atomic-16-byte-semaphore", "fetchadd4-fetchadd8-contention",
    "cmpxchg4-cmpxchg8-contention", "queued-lock-guarded-word",
    "packed-pfn-halfword-cmpxchg8",
    "xchg8-guarded-word", "cmpxchg4-bit-lock-guarded-word",
    "contended-call-rse-guarded-word",
    "translated-cmpxchg-guarded-word",
    "high-large-page-translated-guarded-word",
    "big-endian-16-byte-semaphore", "vhpt-walker-global-refill", "vhpt-walker-table-remap",
}


class Ia64Smp(Ia64FirmwareTest):
    def test_four_processors_mttcg(self):
        disk = Path(self.scratch_file("smp.img"))
        nvram = self.make_nvram()
        make_fat_disk(disk, app_path("smp"))
        vm = self.launch_ia64(
            media=disk, smp=4, memory="8G",
            machine_options=f"firmware-console=serial,nvram={nvram}",
            extra_args=("-accel", "tcg,thread=multi"))
        # Six seconds alone, but every round needs all four vCPU threads and
        # synced global purges: beside one busy guest thread it took 51 s.
        result = self.wait_ia64_suite(vm, "smp", SMP_CASES, timeout=300.0)
        self.assertSetEqual(set(result.cases), SMP_CASES)

    def test_460gx_two_processors_mttcg(self):
        # The i2000's two sockets, ids 0 and 3: the app runs only its SAL
        # cases, both processors reading their own device through the one
        # CF8h/CFCh pair.
        disk = Path(self.scratch_file("smp-460gx.img"))
        make_fat_disk(disk, app_path("smp"))
        vm = self.launch_ia64(
            media=disk, machine="460gx", smp=2, memory="1G",
            machine_options="firmware-console=serial,nvram=none",
            extra_args=("-accel", "tcg,thread=multi"))
        result = self.wait_ia64_suite(vm, "smp", SAL_CASES, timeout=120.0)
        self.assertSetEqual(set(result.cases), SAL_CASES)


if __name__ == "__main__":
    QemuSystemTest.main()
