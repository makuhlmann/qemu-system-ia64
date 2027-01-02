#!/usr/bin/env python3
"""External EFI client coverage for IA-64 boot and runtime services."""

# SPDX-License-Identifier: GPL-2.0-or-later

import re
import struct
from pathlib import Path

from qemu_test import QemuSystemTest

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.media import make_fat_disk


SERVICE_CASES = {
    "memory-services", "event-services", "protocol-services",
    "multiple-protocol-services",
    "controller-services", "image-services", "start-image-connect",
    "memory-primitives", "time-services", "variable-services",
    "block-disk-protocols", "pci-root-io", "pci-io", "pci-io-scsi-seat",
    "graphics-output", "tcg-no-tpm", "sal-state-info-no-log",
    "sal-os-init",
}
EXITBS_CASES = {
    "memory-map", "timer-tick-stopped", "exit-boot-services",
    "system-table-handoff",
    "system-table-crc",
    "runtime-pointer-ranges", "runtime-function-ranges",
    "configuration-table-ranges", "configuration-tables-preserved",
    "legacy-text-handoff", "usb-controller-halted",
    "convert-pointer-reserved-bits",
    "runtime-get-time", "runtime-monotonic-count",
    "virtual-address-map-hole", "virtual-address-map",
}
CORE_CASES = {
    "reinstall-connects", "uninstall-refused-connects",
    "disconnect-other-handle", "driver-cleanup",
    "notify-forgets-uninstalled", "notify-finds-new",
    "locate-protocol-registration", "install-multiple-notify",
    "install-multiple-device-path",
    "event-tpl-high-level", "event-count",
    "load-image-directory", "load-image-two-nodes",
    "locate-path-file-only", "locate-path-drive-only",
    "crc-parameters", "pages-out-of-resources",
    "monotonic-high", "monotonic-high-at-boot", "wakeup-time",
    "no-platform-lang", "edd30", "console-input", "variable-new-attributes",
}
TIMER_CASES = {
    "notify-without-service-call", "notify-context", "registers-preserved",
    "tpl-callback", "tpl-high-level", "notify-nests", "translated-image",
    "service-loop", "debug-periodic-callback", "one-shot",
}
CONSOLE_CASES = {
    "status", "position-after-line-feed", "position-after-full-line",
    "position-on-last-row",
}
BUS_CASES = {
    "pci", "pci-root-extended-register", "pci-root-allocate-buffer",
    "pci-io-config-range", "pci-io-dma", "pci-io-bar-index",
    "pci-io-attributes", "decompress-info",
    "scsi-pass-thru", "scsi-no-time-limit", "scsi-sense", "scsi-wide-target",
    "scsi-timeout", "scsi-after-timeout",
    "usb-strings", "usb-controller", "usb-control-short",
    "usb-control-request-length", "usb-bulk-out",
    "usb-bulk-short", "usb-bulk-next", "usb-interrupt-packet-size",
    "usb-reset-halts",
}
# The bytes on the serial line: EFI 1.10 Table B-2, as the rx2600 sends them.
CONSOLE_OUTPUT = {
    "position": "\x1b[06;11H",
    "position-last": "\x1b[25;80H",
    "attribute-yellow": "\x1b[1m\x1b[33m\x1b[40m",
    "attribute-white-on-blue": "\x1b[1m\x1b[37m\x1b[44m",
    "attribute-black-on-grey": "\x1b[0m\x1b[30m\x1b[47m",
    "attribute-normal": "\x1b[0m\x1b[37m\x1b[40m",
    "clear": "\x1b[2J\x1b[01;01H",
    "set-mode": "\x1b[2J\x1b[01;01H",
    "reset": "\x1b[=3h\x1b[2J\x1b[01;01H",
    "cursor": "",
    "line-feed": "a\nb",
    "box": "/-+-\\|| /-+-\\|| \\-+-/",
    "arrows-and-blocks": "^v<> ^v<> *+",
    "not-ascii": "????[7m",
}


class Ia64EfiServices(Ia64FirmwareTest):
    def test_services(self):
        disk = Path(self.scratch_file("services.img"))
        nvram = self.make_nvram()
        make_fat_disk(
            disk, app_path("services"),
            extra_boot_files=((b"START   EFI",
                               app_path("start-image-child")),))
        vm = self.launch_ia64(
            media=disk,
            machine_options=(
                f"firmware-console=serial,nvram={nvram}"))
        result = self.wait_ia64_suite(
            vm, "services", SERVICE_CASES, timeout=35.0)
        self.assertSetEqual(set(result.cases), SERVICE_CASES)
        vm.shutdown()

        # time-services set TimeZone 60 and Daylight 1: the NVRAM keeps them
        # in the time zone record, with no clock offset (the clock is the RTC).
        contents = nvram.read_bytes()
        record = contents.find(b"IRT64OFT")
        self.assertGreaterEqual(record, 0)
        version, reserved, offset, nanosecond, zone, daylight, pad = \
            struct.unpack_from("<IIqIhBB", contents, record + 8)
        self.assertEqual((version, reserved, offset, nanosecond, pad),
                         (1, 0, 0, 0, 0))
        self.assertEqual((zone, daylight), (60, 1))

    def run_core_services(self, name, machine, nvram):
        disk = Path(self.scratch_file(f"core-{name}.img"))
        make_fat_disk(disk, app_path("core"), layout="gpt")
        counts = []
        for boot in range(2):
            vm = self.launch_ia64(
                name=f"{name}-{boot}", media=disk, machine=machine,
                machine_options=f"firmware-console=serial,nvram={nvram}")
            self.wait_ia64_suite(vm, "core", CORE_CASES, timeout=35.0)
            vm.shutdown()
            contents = nvram.read_bytes()
            record = contents.find(b"IA64MONC")
            self.assertGreaterEqual(record, 0)
            entries = struct.unpack_from("<62I", contents, record + 8)
            counts.append([n for n in entries if n != 0xffffffff])
        # Each reset adds 1 to the high half of the monotonic count.
        self.assertEqual(counts, [[1], [1, 2]])

    def test_core_services(self):
        self.run_core_services("zx1", "ia64-vpc", self.make_nvram())
        # The 460GX board's store is in its flash: QEMU makes the file.
        self.run_core_services("sdv", "460gx",
                               Path(self.scratch_file("flash.bin")))

    def test_exit_boot_services(self):
        disk = Path(self.scratch_file("exitbs.img"))
        make_fat_disk(disk, app_path("exitbs"))
        vm = self.launch_ia64(
            media=disk,
            machine_options="firmware-console=vga,nvram=none")
        self.wait_ia64_suite(vm, "exitbs", EXITBS_CASES, timeout=35.0)

    def test_terminal_output(self):
        disk = Path(self.scratch_file("console.img"))
        make_fat_disk(disk, app_path("console"))
        vm = self.launch_ia64(
            media=disk,
            machine_options="firmware-console=serial,nvram=none")
        result = self.wait_ia64_suite(
            vm, "console", CONSOLE_CASES, timeout=35.0)
        output = dict(re.findall(r"<([a-z-]+):(.*?):>\r\n",
                                 result.raw_console, re.DOTALL))
        self.assertEqual(output, CONSOLE_OUTPUT)
        vm.shutdown()

    def run_bus_protocols(self, name, adapter):
        disk = Path(self.scratch_file(f"bus-{name}.img"))
        make_fat_disk(disk, app_path("bus"))
        vm = self.launch_ia64(
            name=name,
            drive_args=(
                "-drive", f"file={disk},format=raw,if=scsi,index=0",
                "-drive", "driver=null-co,read-zeroes=on,size=16M,if=scsi,"
                          "index=1,throttling.iops-total=10",
                "-drive", "driver=null-co,read-zeroes=on,size=16M,if=none,"
                          "id=stick",
                "-device", "usb-storage,port=3,drive=stick"),
            machine_options=(
                f"firmware-console=serial,nvram=none,scsi={adapter}"))
        self.wait_ia64_suite(vm, "bus", BUS_CASES, timeout=35.0)
        vm.shutdown()

    def test_bus_protocols(self):
        self.run_bus_protocols("mpt", "lsi53c1030")
        self.run_bus_protocols("lsi", "lsi53c895a")
        self.run_bus_protocols("isp", "isp12160")

    def test_timer_events(self):
        disk = Path(self.scratch_file("timer.img"))
        make_fat_disk(disk, app_path("timer"))
        vm = self.launch_ia64(
            media=disk,
            machine_options="firmware-console=serial,nvram=none",
            extra_args=("-no-reboot",))
        self.wait_ia64_suite(vm, "timer", TIMER_CASES, timeout=35.0)
        # The application now hangs: only the EFI watchdog ends the run.
        vm.wait(timeout=30)


if __name__ == "__main__":
    QemuSystemTest.main()
