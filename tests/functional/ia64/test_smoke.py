#!/usr/bin/env python3
"""IA-64 firmware and EFI application smoke tests."""

# SPDX-License-Identifier: GPL-2.0-or-later

from pathlib import Path

from qemu_test import QemuSystemTest

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.media import make_el_torito_iso, make_fat_disk


SMOKE_CASES = {
    "entry", "system-table", "loaded-image", "device-path",
    "acpi-enable", "agp-aperture", "pci-roots", "console-output",
}


class Ia64FirmwareSmoke(Ia64FirmwareTest):
    def make_disk(self, name: str = "smoke.img") -> Path:
        path = Path(self.scratch_file(name))
        make_fat_disk(path, app_path("smoke"))
        return path

    def assert_post_self_tests_pass(self, console: str) -> None:
        # The firmware checks its own protocols during POST and prints one
        # line per check; nothing else reads those lines.
        failed = [line.strip() for line in console.replace("\r", "").splitlines()
                  if "verification failed" in line or
                  "installation failed" in line]
        self.assertEqual(failed, [])

    def assert_hp_bar_order(self, console: str) -> None:
        # zx1: our firmware's plan of the HP POST's BAR order (zx1 reference
        # section 8.5) must give the board's BARs for the board's own seats.
        self.assertIn("PCI Allocation:       HP order equals the board's BARs",
                      console)

    def test_cold_boot_and_reset(self):
        vm = self.launch_ia64(
            media=self.make_disk(),
            machine_options="firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_hp_bar_order(result.raw_console)
        vm.cmd("system_reset")
        self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)

    def test_460gx_cold_boot(self):
        # 4 GiB: the DRAM band then reaches the variable gap that holds the
        # AGP aperture.
        vm = self.launch_ia64(
            machine="460gx", media=self.make_disk("460gx.img"),
            machine_options="firmware-console=serial,nvram=none",
            memory="4G")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)

    def test_460gx_nv15gl_cold_boot(self):
        # The Quadro2 holds the display seat: a card the firmware does not
        # drive, so its checks skip that seat instead of failing on it.
        vm = self.launch_ia64(
            machine="460gx", media=self.make_disk("nv15gl.img"),
            machine_options="vga=nv15gl,firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)

    def test_vga_none_cold_boot(self):
        # No display adapter: the checks that read the frame buffer back skip.
        vm = self.launch_ia64(
            media=self.make_disk("vga-none.img"),
            machine_options="vga=none,firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_hp_bar_order(result.raw_console)

    def test_pcix_rv100_cold_boot(self):
        # The PCI-X riser with the RV100 in rope 4's slot: the firmware's own
        # checks of the display adapter and of the tables must pass there too.
        vm = self.launch_ia64(
            media=self.make_disk("pcix.img"),
            machine_options="backplane=pcix,vga=rv100,"
                            "firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_hp_bar_order(result.raw_console)

    def test_agp_slot2_cold_boot(self):
        # The PCI/AGP riser with a PCI display adapter in slot 2: rope 3's
        # root decodes the VGA ranges, the AGP slot's root does not, and no
        # two roots share a bus.
        vm = self.launch_ia64(
            media=self.make_disk("agp-slot2.img"),
            machine_options="backplane=agp,vga=mach64,"
                            "firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_hp_bar_order(result.raw_console)

    def test_slow_console_reader(self):
        # The serial backend refuses bytes while its reader is behind, and
        # QEMU's 16550 then holds THRE clear; firmware that writes THR without
        # waiting overwrites the pending byte and loses output (this flaked
        # func-ia64-smp under gate load).  Read slowly and require all of it.
        vm = self.launch_ia64(
            media=self.make_disk("slow-reader.img"),
            machine_options="firmware-console=serial,nvram=none")
        self.wait_ia64_suite(vm, "smoke", SMOKE_CASES, read_pause=0.05)

    def test_icount_boot(self):
        vm = self.launch_ia64(
            media=self.make_disk("icount.img"),
            machine_options="firmware-console=serial,nvram=none",
            extra_args=("-icount", "shift=3"))
        self.wait_ia64_suite(vm, "smoke", SMOKE_CASES, timeout=40.0)

    def test_el_torito_efi_platform(self):
        path = Path(self.scratch_file("efi-platform.iso"))
        make_el_torito_iso(path, app_path("smoke"), platform_id=0xEF)
        vm = self.launch_ia64(
            media=path, optical=True,
            machine_options="firmware-console=serial,nvram=none")
        self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)

    def test_el_torito_legacy_platform(self):
        path = Path(self.scratch_file("legacy-platform.iso"))
        make_el_torito_iso(path, app_path("smoke"), platform_id=0)
        vm = self.launch_ia64(
            media=path, optical=True,
            machine_options="firmware-console=serial,nvram=none")
        self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)


if __name__ == "__main__":
    QemuSystemTest.main()
