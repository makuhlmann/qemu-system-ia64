#!/usr/bin/env python3
"""IA-64 firmware keyboard input tests driven through QMP."""

# SPDX-License-Identifier: GPL-2.0-or-later

import os
from pathlib import Path
import select
import time

from qemu.machine import QEMUQtestProtocol
from qemu_test import QemuSystemTest

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.media import make_fat_disk


INPUT_CASES = {
    "text-input-ex", "ready-basic", "read-key-stroke",
    "ready-modifier", "modifier-key", "modifier-state", "ready-extended",
    "extended-scan-code", "ready-locks", "lock-keys", "ready-serial",
    "serial-sequences",
}
LOCK_KEYS = (
    ("caps_lock",), ("b",), ("caps_lock",), ("b",), ("ctrl", "c"),
    ("num_lock",), ("kp_7",), ("kp_decimal",), ("num_lock",), ("kp_7",),
    ("kp_multiply",), ("kp_divide",), ("kp_enter",),
)
SERIAL_SEQUENCES = (b"\x1b[A\x1b[K\x1b[@\x1b[P\x1b[?\x1b[/"
                    b"\x1b[OP\x1b[Ow\x1b[OM\x9bB\x9bOQ"
                    b"\x1b1\x1bh\x1bx")


class Ia64Input(Ia64FirmwareTest):
    @staticmethod
    def _send_keys(vm, qcodes):
        vm.cmd("send-key", keys=[
            {"type": "qcode", "data": qcode} for qcode in qcodes
        ], hold_time=50)

    @staticmethod
    def _port(port):
        """The address of an I/O port in the sparse I/O space."""
        return 0xffffc000000 + (port >> 2 << 12 | port)

    def _readb(self, qtest, port):
        reply = qtest.cmd(f"readb {self._port(port):#x}").split()
        self.assertEqual(reply[0], "OK")
        return int(reply[1], 16)

    def run_input_scenario(self, name, machine):
        disk = Path(self.scratch_file(f"input-{name}.img"))
        make_fat_disk(disk, app_path("input"))
        vm = self.launch_ia64(
            name=name, media=disk, machine=machine,
            machine_options="firmware-console=serial,nvram=none")
        sent = set()

        def respond(case):
            if not case.passed or case.case_id in sent:
                return
            if case.case_id == "ready-basic":
                self._send_keys(vm, ("x",))
            elif case.case_id == "ready-modifier":
                self._send_keys(vm, ("shift", "a"))
            elif case.case_id == "ready-extended":
                self._send_keys(vm, ("up",))
            elif case.case_id == "ready-locks":
                for keys in LOCK_KEYS:
                    self._send_keys(vm, keys)
            elif case.case_id == "ready-serial":
                vm.console_socket.sendall(SERIAL_SEQUENCES)
            else:
                return
            sent.add(case.case_id)

        self.wait_ia64_suite(
            vm, "input", INPUT_CASES, timeout=45.0, on_case=respond)
        self.assertEqual(
            sent, {"ready-basic", "ready-modifier", "ready-extended",
                   "ready-locks", "ready-serial"})

    def test_ps2_keyboard(self):
        self.run_input_scenario("ps2", "460gx")

    def test_ps2_keys_at_power_on(self):
        # Keys pressed while the firmware starts must not be taken for the
        # controller's answers: it is found, and the mode byte has both
        # interrupts and both ports on.
        path = os.path.join(self.socket_dir().name, "qtest.sock")
        vm = self.launch_ia64(
            name="ps2-early", boot_timeout=None, machine="460gx",
            machine_options="firmware-console=serial,nvram=none",
            extra_args=("-qtest", f"unix:{path},server=on,wait=off"))
        qtest = QEMUQtestProtocol(path)
        self.addCleanup(qtest.close)
        qtest.connect()
        text = ""
        deadline = time.monotonic() + 60
        while "to change option" not in text:
            self.assertLess(time.monotonic(), deadline, text)
            vm.cmd("send-key", keys=[{"type": "qcode", "data": "a"}],
                   hold_time=1)
            if select.select([vm.console_socket], [], [], 0.005)[0]:
                text += vm.console_socket.recv(4096).decode("utf-8", "replace")
        while True:                         # the menu takes the last keys
            self.assertLess(time.monotonic(), deadline)
            vm.cmd("cont")
            time.sleep(0.5)
            vm.cmd("stop")
            if self._readb(qtest, 0x64) & 1:
                continue
            qtest.cmd(f"writeb {self._port(0x64):#x} 0x20")
            # No answer yet: the controller still pauses after a key.
            if self._readb(qtest, 0x64) & 1:
                break
        self.assertEqual(self._readb(qtest, 0x60), 0x47)
        vm.shutdown()

    def test_usb_keyboard_without_i8042(self):
        self.run_input_scenario("usb", "zx1,i8042=off")


if __name__ == "__main__":
    QemuSystemTest.main()
