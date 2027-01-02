#!/usr/bin/env python3
"""The TLB miss handlers of the IA-64 firmware and its report of a fault."""

# SPDX-License-Identifier: GPL-2.0-or-later

import re
import time
from pathlib import Path

from qemu_test import QemuSystemTest, wait_for_console_pattern

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.media import make_fat_disk


APP_BASE = 0x4000000
ISR_R = 1 << 34
ISR_NI = 1 << 39
PSR_TRANSLATED = (1 << 17) | (1 << 27) | (1 << 36)
MISS_CASES = {
    "region-bits", "instruction-fetch", "address", "ram-cacheable",
    "io-uncacheable", "speculative-load", "probe", "page-size",
    "register-stack",
}
NESTED = "PSR.ic was 0: iip to iha are not from this fault, except isr."


class Ia64FirmwareFault(Ia64FirmwareTest):
    def fault(self, machine, key):
        """Returns the site, the vector, the registers, the whole report and
        whether the display shows it."""
        disk = Path(self.scratch_file("fault.img"))
        make_fat_disk(disk, app_path("fault"))
        vm = self.launch_ia64(
            name=f"{machine}-{key}", media=disk, machine=machine,
            machine_options="firmware-console=serial,nvram=none")
        wait_for_console_pattern(self, "Which fault?", vm=vm)
        vm.console_socket.sendall(key.encode("ascii"))
        text = wait_for_console_pattern(self, "The processor stops.", vm=vm)
        if isinstance(text, bytes):
            text = text.decode("utf-8", "replace")
        self.log.info("%s", text)
        site = int(re.search(r"site=([0-9a-f]+)", text)[1], 16)
        vector = re.search(r"Unexpected fault: (.*) vector \((\w+)\)", text)
        registers = {name: int(value, 16) for name, value in
                     re.findall(r"(\w+) *= 0x([0-9A-F]{16})", text)}
        # The display gets its text after the serial line.  TPR.mmi set: the
        # processor has reached its last loop.
        deadline = time.monotonic() + 20
        while " TPR: 0x0000000000010000" not in vm.cmd(
                "human-monitor-command", command_line="info registers"):
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.1)
        cells = re.findall(r"0x([0-9a-f]{4})\b", vm.cmd(
            "human-monitor-command", command_line="xp /2000xh 0xb8000"))
        screen = "".join(chr(int(cell, 16) & 0x7f) for cell in cells)
        vm.shutdown()
        return (site, (vector[1], int(vector[2], 16)), registers, text,
                "The processor stops." in screen)

    def test_tlb_misses(self):
        for machine in ("zx1", "460gx"):
            disk = Path(self.scratch_file("miss.img"))
            make_fat_disk(disk, app_path("miss"))
            vm = self.launch_ia64(
                name=f"{machine}-miss", media=disk, machine=machine,
                machine_options="firmware-console=serial,nvram=none")
            self.wait_ia64_suite(vm, "miss", MISS_CASES, timeout=35.0)
            vm.shutdown()

    def test_physical_mode(self):
        for machine in ("zx1", "460gx"):
            site, vector, registers, text, shown = self.fault(machine, "b")
            self.assertEqual(vector, ("Break Instruction", 0x2C00))
            self.assertEqual(registers["iip"], site)
            self.assertEqual(registers["iim"], 0x1ABCD)
            self.assertEqual(registers["isr"] & ISR_NI, 0)
            self.assertNotIn("PSR.ic", text)
            self.assertTrue(shown)

    def test_translations_on(self):
        for machine in ("zx1", "460gx"):
            site, vector, registers, _, shown = self.fault(machine, "t")
            self.assertEqual(vector, ("Alternate Data TLB", 0x1000))
            self.assertEqual(registers["iip"], site)
            self.assertEqual(registers["ifa"], 0x3FFC000000001238)
            self.assertEqual(registers["isr"], ISR_R)
            self.assertEqual(registers["sp"], 0x3FFC000000ABCDE0)
            self.assertEqual(registers["ipsr"] & PSR_TRANSLATED,
                             PSR_TRANSLATED)
            self.assertTrue(shown)

    def test_collection_off(self):
        _, vector, registers, text, _ = self.fault("zx1", "n")
        self.assertEqual(vector, ("General Exception", 0x5400))
        self.assertEqual(registers["isr"], ISR_NI)
        self.assertEqual(registers["b0"] >> 20, APP_BASE >> 20)
        self.assertIn(NESTED, text)

    def test_after_exit_boot_services(self):
        """The display is not the firmware's any more."""
        site, vector, registers, _, shown = self.fault("zx1", "x")
        self.assertEqual(vector, ("Break Instruction", 0x2C00))
        self.assertEqual(registers["iip"], site)
        self.assertFalse(shown)


if __name__ == "__main__":
    QemuSystemTest.main()
