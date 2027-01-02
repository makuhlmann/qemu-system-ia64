#!/usr/bin/env python3
"""IA-64 firmware and EFI application smoke tests."""

# SPDX-License-Identifier: GPL-2.0-or-later

import re
from pathlib import Path

from qemu_test import QemuSystemTest

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.media import make_el_torito_iso, make_fat_disk


SMOKE_CASES = {
    "entry", "system-table", "loaded-image", "device-path",
    "acpi-enable", "agp-aperture", "pci-post-460gx", "pci-roots",
    "console-output",
}

# zx1: the BARs the HP POST gives each layout (rx2600_231.bin on -M zx1,
# zx1 reference section 8.5), (bus, device, function, BAR) -> base.  The
# core I/O: the OHCI, the CMD649, the 82559 and both 53C1030 functions.
HP_CORE_BARS = {
    (0x00, 1, 0, 0): 0x80021000,
    (0x00, 2, 0, 0): 0xD58, (0x00, 2, 0, 1): 0xD64, (0x00, 2, 0, 2): 0xD50,
    (0x00, 2, 0, 3): 0xD60, (0x00, 2, 0, 4): 0xD40,
    (0x00, 3, 0, 0): 0x80020000, (0x00, 3, 0, 1): 0xD00,
    (0x00, 3, 0, 2): 0x80000000,
    (0x20, 1, 0, 0): 0x2100, (0x20, 1, 0, 1): 0x90830000,
    (0x20, 1, 0, 3): 0x90820000,
    (0x20, 1, 1, 0): 0x2000, (0x20, 1, 1, 1): 0x90810000,
    (0x20, 1, 1, 3): 0x90800000,
}
HP_RV100_BARS = {
    (0x80, 1, 0, 0): 0xC8000000, (0x80, 1, 0, 1): 0x8000,
    (0x80, 1, 0, 2): 0xCC020000,
}
HP_SLOT2_MACH64_BARS = {
    (0x60, 1, 0, 0): 0xB0000000, (0x60, 1, 0, 1): 0x6000,
    (0x60, 1, 0, 2): 0xB1010000,
}
HP_AGP_NV15GL_BARS = {
    (0x80, 0, 0, 0): 0xD0000000, (0x80, 0, 0, 1): 0xC8000000,
}
# A display card on rope 0 and one on rope 1, an e1000 at 00:06 and a
# 53C895A at 20:05: every memory BAR and ROM of a rope sorted by size.
HP_CARD_ARGS = ("-device", "secondary-vga,bus=pci,addr=0",
                "-device", "secondary-vga,bus=rope1,addr=0",
                "-device", "e1000,bus=pci,addr=6",
                "-device", "lsi53c895a,bus=rope1,addr=5")
HP_CARD_BARS = {
    (0x00, 0, 0, 0): 0x80000000, (0x00, 0, 0, 2): 0x81082000,
    (0x00, 1, 0, 0): 0x81081000,
    (0x00, 2, 0, 0): 0xD98, (0x00, 2, 0, 1): 0xDA4, (0x00, 2, 0, 2): 0xD90,
    (0x00, 2, 0, 3): 0xDA0, (0x00, 2, 0, 4): 0xD80,
    (0x00, 3, 0, 0): 0x81080000, (0x00, 3, 0, 1): 0xD40,
    (0x00, 3, 0, 2): 0x81060000,
    (0x00, 6, 0, 0): 0x81040000, (0x00, 6, 0, 2): 0xD00,
    (0x20, 0, 0, 0): 0x90000000, (0x20, 0, 0, 2): 0x91843000,
    (0x20, 1, 0, 0): 0x2200, (0x20, 1, 0, 1): 0x91830000,
    (0x20, 1, 0, 3): 0x91820000,
    (0x20, 1, 1, 0): 0x2100, (0x20, 1, 1, 1): 0x91810000,
    (0x20, 1, 1, 3): 0x91800000,
    (0x20, 5, 0, 0): 0x2000, (0x20, 5, 0, 1): 0x91842000,
    (0x20, 5, 0, 2): 0x91840000,
    **HP_RV100_BARS,
}

# 460gx: the BARs the i2000's POST gives each layout (bios130.BIN on
# -M 460gx, 460GX reference section 6), as far from the top of our DSDT's
# window of the root as there; the display's own window is ours.
SDV_CORE_BARS = {
    (0, 2, 0, 0): 0xEFFCEF00, (0, 3, 1, 4): 0x1070, (0, 3, 2, 4): 0x1040,
    (0, 3, 3, 4): 0x1060,
    (0, 5, 0, 0): 0xEFFCF000, (0, 5, 0, 1): 0x1000, (0, 5, 0, 2): 0xEFFE0000,
    (1, 0, 0, 0): 0xB000, (1, 0, 0, 1): 0xFBFFF000,
    (1, 15, 0, 0): 0xFBFFEF00, (2, 15, 0, 0): 0xFDFFFF00,
}
SDV_RAGE128_BARS = {
    (3, 0, 0, 0): 0xF4000000, (3, 0, 0, 1): 0xD000, (3, 0, 0, 2): 0xF3FEC000,
}
SDV_NV15GL_BARS = {
    (3, 0, 0, 0): 0xF9000000, (3, 0, 0, 1): 0xF0000000,
}
# The interrupt line is the PID input that the DSDT's _PRT names.
SDV_CORE_LINES = {
    (0, 2, 0): 39, (0, 3, 2): 47, (0, 3, 3): 46, (0, 5, 0): 44,
    (1, 0, 0): 19, (1, 15, 0): 56, (2, 15, 0): 57, (3, 0, 0): 55,
}
SDV_CARD_ARGS = ("-nic", "none", "-device", "e1000,bus=pci,addr=6",
                 "-device", "lsi53c895a,bus=wxb1,addr=0")
SDV_CARD_BARS = {
    (0, 1, 0, 4): 0x1060, (0, 1, 0, 5): 0xEFF8E000,
    (0, 2, 0, 0): 0xEFF8DF00, (0, 3, 1, 4): 0x1090, (0, 3, 2, 4): 0x1040,
    (0, 3, 3, 4): 0x1080,
    (0, 4, 0, 0): 0xEFF8F000, (0, 4, 0, 1): 0xEFF90000,
    (0, 6, 0, 0): 0xEFFA0000, (0, 6, 0, 2): 0x1000,
    (1, 0, 0, 0): 0xB000, (1, 0, 0, 1): 0xFBFFF000,
    (1, 15, 0, 0): 0xFBFFEF00,
    (2, 0, 0, 0): 0xE000, (2, 0, 0, 1): 0xFDFFDC00, (2, 0, 0, 2): 0xFDFFE000,
    (2, 15, 0, 0): 0xFDFFDB00,
    **SDV_RAGE128_BARS,
}
SDV_CARD_LINES = {
    (0, 1, 0): 35, (0, 2, 0): 39, (0, 3, 2): 47, (0, 3, 3): 46,
    (0, 4, 0): 45, (0, 6, 0): 62, (1, 0, 0): 19, (1, 15, 0): 56,
    (2, 0, 0): 27, (2, 15, 0): 57, (3, 0, 0): 55,
}
# Two functions of one card, and an e1000 beside it.
SDV_DUAL_ARGS = ("-nic", "none", "-device", "e1000,bus=wxb1,addr=1",
                 "-device",
                 "lsi53c1030,bus=wxb1,addr=0.0,multifunction=on",
                 "-device", "lsi53c1030,bus=wxb1,addr=0.1")
SDV_DUAL_BARS = {
    (2, 0, 0, 0): 0xE100, (2, 0, 0, 1): 0xFD760000, (2, 0, 0, 3): 0xFD770000,
    (2, 0, 1, 0): 0xE000, (2, 0, 1, 1): 0xFD780000, (2, 0, 1, 3): 0xFD790000,
    (2, 1, 0, 0): 0xFD7A0000, (2, 1, 0, 2): 0xE200,
    (2, 15, 0, 0): 0xFD75FF00,
    **SDV_NV15GL_BARS,
}
SDV_DUAL_LINES = {
    (2, 0, 0): 27, (2, 0, 1): 26, (2, 1, 0): 31,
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

    def assert_hp_bar_order(self, console: str) -> int:
        # zx1: our POST assigns the BARs in the HP POST's order (zx1
        # reference section 8.5), places all of them and reads them back.
        match = re.search(r"PCI Allocation:       HP order, (\d+) BARs "
                          r"read back as planned", console)
        self.assertIsNotNone(match, "no complete BAR assignment")
        return int(match.group(1))

    def assert_bars_apart(self, vm) -> None:
        # No two decoded BARs of one space overlap.
        spans = []
        for root in vm.cmd("query-pci"):
            for dev in root["devices"]:
                for region in dev["regions"]:
                    if region["address"] >= 0:
                        spans.append((region["type"], region["address"],
                                      region["address"] + region["size"]))
        spans.sort()
        for (kind, start, end), (next_kind, next_start, _) in zip(spans,
                                                                spans[1:]):
            if kind == next_kind:
                self.assertLessEqual(end, next_start,
                                     "%s 0x%x overlaps" % (kind, next_start))

    def assert_sdv_pci(self, vm, console, bars, lines) -> None:
        # 460gx: our POST gives the BARs and the interrupt lines.
        self.assertRegex(console, r"PCI Allocation:       i2000 order, \d+ "
                                  r"BARs read back as planned")
        self.assert_bars(vm, bars)
        self.assert_bars_apart(vm)
        irqs = {(dev["bus"], dev["slot"], dev["function"]): dev["irq"]
                for root in vm.cmd("query-pci") for dev in root["devices"]
                if "irq" in dev}
        self.assertEqual({key: irqs.get(key) for key in lines}, lines)

    def assert_bars(self, vm, expected) -> None:
        # The BARs as our POST left them, against the vendor POST's.
        bars = {}
        for root in vm.cmd("query-pci"):
            for dev in root["devices"]:
                for region in dev["regions"]:
                    bars[(dev["bus"], dev["slot"], dev["function"],
                          region["bar"])] = region["address"]
        for key, base in expected.items():
            self.assertEqual(bars.get(key), base,
                             "%02x:%02x.%x BAR%d" % key)

    def test_cold_boot_and_reset(self):
        vm = self.launch_ia64(
            media=self.make_disk(),
            machine_options="firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        count = self.assert_hp_bar_order(result.raw_console)
        self.assert_bars(vm, {**HP_CORE_BARS, **HP_RV100_BARS})
        vm.cmd("system_reset")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assertEqual(self.assert_hp_bar_order(result.raw_console), count)
        self.assert_bars(vm, {**HP_CORE_BARS, **HP_RV100_BARS})

    def test_minimum_ram_cold_boot(self):
        # 128 MiB: the firmware's DRAM probe finds nothing above its start.
        vm = self.launch_ia64(
            media=self.make_disk(), memory="128M",
            machine_options="firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)

    def test_460gx_cold_boot(self):
        # 4 GiB: the DRAM band then reaches the variable gap that holds the
        # AGP aperture.
        vm = self.launch_ia64(
            machine="460gx", media=self.make_disk("460gx.img"),
            machine_options="firmware-console=serial,nvram=none",
            memory="4G")
        for boot in range(2):
            if boot:
                vm.cmd("system_reset")
            result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
            self.assert_post_self_tests_pass(result.raw_console)
            self.assert_sdv_pci(vm, result.raw_console,
                                {**SDV_CORE_BARS, **SDV_RAGE128_BARS},
                                SDV_CORE_LINES)

    def test_460gx_nv15gl_cold_boot(self):
        # The Quadro2 holds the display seat: its frame buffer is BAR 1.
        vm = self.launch_ia64(
            machine="460gx", media=self.make_disk("nv15gl.img"),
            machine_options="vga=nv15gl,firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_sdv_pci(vm, result.raw_console,
                            {**SDV_CORE_BARS, **SDV_NV15GL_BARS},
                            SDV_CORE_LINES)

    def check_460gx_cards(self, name, options, args, bars, lines) -> None:
        vm = self.launch_ia64(
            machine="460gx", media=self.make_disk(f"{name}.img"),
            machine_options=f"{options},firmware-console=serial,nvram=none",
            extra_args=args)
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_sdv_pci(vm, result.raw_console, bars, lines)

    def test_460gx_bar_order_with_cards(self):
        self.check_460gx_cards("cards", "ahci=on,audio=on", SDV_CARD_ARGS,
                               SDV_CARD_BARS, SDV_CARD_LINES)

    def test_460gx_bar_order_dual_function_card(self):
        self.check_460gx_cards("dual", "vga=nv15gl", SDV_DUAL_ARGS,
                               SDV_DUAL_BARS, SDV_DUAL_LINES)

    def test_vga_none_cold_boot(self):
        # No display adapter: the checks that read the frame buffer back skip.
        vm = self.launch_ia64(
            media=self.make_disk("vga-none.img"),
            machine_options="vga=none,firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assertRegex(result.raw_console,
                         r"Graphics Output: +none, no display adapter")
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
        self.assert_bars(vm, {**HP_CORE_BARS, **HP_SLOT2_MACH64_BARS})

    def test_agp_nv15gl_cold_boot(self):
        # The Quadro2 in the AGP slot: its 16 MiB registers are placed after
        # its 128 MiB frame buffer.
        vm = self.launch_ia64(
            media=self.make_disk("agp-nv15gl.img"),
            machine_options="backplane=agp,vga=nv15gl,"
                            "firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_hp_bar_order(result.raw_console)
        self.assert_bars(vm, {**HP_CORE_BARS, **HP_AGP_NV15GL_BARS})

    def test_hp_bar_order_with_cards(self):
        # Added cards move the board's own BARs: the HP POST sorts every BAR
        # and ROM of a rope by size, not one device after the other.
        vm = self.launch_ia64(
            media=self.make_disk("cards.img"),
            machine_options="firmware-console=serial,nvram=none",
            extra_args=HP_CARD_ARGS)
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_hp_bar_order(result.raw_console)
        self.assert_bars(vm, HP_CARD_BARS)

    def test_hp_bar_order_optional_devices(self):
        # The opt-in AHCI and CS4281, a QLogic and two more LANs on rope 0,
        # which the rx2600 does not have: all placed, none on another.
        vm = self.launch_ia64(
            media=self.make_disk("optional.img"),
            machine_options="ahci=on,audio=on,"
                            "firmware-console=serial,nvram=none",
            extra_args=("-device", "isp12160-scsi,bus=pci",
                        "-device", "i82550,bus=pci",
                        "-device", "e1000,bus=pci"))
        result = self.wait_ia64_suite(vm, "smoke", SMOKE_CASES)
        self.assert_post_self_tests_pass(result.raw_console)
        self.assert_hp_bar_order(result.raw_console)
        self.assert_bars_apart(vm)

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
