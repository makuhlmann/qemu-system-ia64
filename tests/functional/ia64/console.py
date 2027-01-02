"""QEMU launch helpers for IA-64 firmware functional tests."""

# SPDX-License-Identifier: GPL-2.0-or-later

import logging
import struct
import time
from pathlib import Path

from qemu.machine.machine import QEMUMachineError
from qemu.qmp import QMPError
from qemu_test import QemuSystemTest

from ia64.efi_build import firmware_path
from ia64.protocol import ProtocolError, wait_for_suite


SOURCE_ROOT = Path(__file__).resolve().parents[3]

# The zx1 board's nvram= file images its battery-backed SRAM, and the
# firmware's own variable store sits at a fixed offset in it.
PDH_STORE_SIZE = 0x80000
PDH_STORE_VARS_OFFSET = 0x20000
PDH_STORE_VARS_BASE = 0xFF420000


NVRAM_SIZE = 0x10000
STORE_MAGIC = int.from_bytes(b"IVARSTOR", "little")
EFI_GLOBAL_VARIABLE = bytes((0x61, 0xdf, 0xe4, 0x8b, 0xca, 0x93, 0xd2, 0x11,
                             0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c))
NV_BS_RT = 0x7


def store_slot(name: str, data: bytes, valid: int = 1) -> bytes:
    """One 1192-byte slot of the firmware's IVARSTOR variable store."""
    encoded = (name + "\0").encode("utf-16le")
    return (encoded.ljust(128, b"\0") + struct.pack("<Q", len(encoded)) +
            EFI_GLOBAL_VARIABLE + data.ljust(1024, b"\0") +
            struct.pack("<QIBB2x", len(data), NV_BS_RT, valid, 0))


class Ia64FirmwareTest(QemuSystemTest):
    """Base class that boots the in-tree IA-64 firmware and test media."""

    def make_nvram(self, name: str = "nvram.bin",
                   sector: bytes | None = None) -> Path:
        """A store for the default board, which keeps it in the PDH: blank,
        or with the given variable-store sector."""
        store = bytearray(PDH_STORE_SIZE)
        if sector is not None:
            store[PDH_STORE_VARS_OFFSET:
                  PDH_STORE_VARS_OFFSET + NVRAM_SIZE] = sector
        path = Path(self.scratch_file(name))
        path.write_bytes(bytes(store))
        return path

    def launch_ia64(self, *, name: str = "default", media: Path | None = None,
                    optical: bool = False, machine: str = "ia64-vpc",
                    machine_options: str = "",
                    memory: str = "512M", smp: int = 1,
                    boot_timeout: int | None = 1,
                    extra_args: tuple[str, ...] = (),
                    drive_args: tuple[str, ...] | None = None):
        vm = self.get_vm(name=name)
        if machine_options:
            machine += "," + machine_options
        # By default give the boot manager a short auto-boot countdown
        # (firmware-boot-timeout=1s) so a test's media boots without any
        # interactive menu selection -- the wait-forever default (0xFFFF) would
        # require driving the menu over serial, which races under load.  A 1s
        # countdown (not 0/immediate) uses the same clear-screen + BootOrder
        # path as a real timed auto-boot, so the OS-handoff state matches.  A
        # test that needs the menu (e.g. to reach the shell) passes
        # boot_timeout=None to keep the machine default.
        if boot_timeout is not None:
            machine += f",firmware-boot-timeout={boot_timeout}"
        vm.set_machine(machine)
        vm.set_console()
        # QEMUMachine starts with ``-vga none`` for generic headless tests.
        # Keep the display backend headless, but restore this machine's
        # guest-visible default adapter so firmware graphics and PCI paths
        # are exercised.
        vm.add_args("-vga", "ati", "-smp", str(smp), "-m", memory,
                    "-bios", str(firmware_path()),
                    "-monitor", "none", "-L", str(SOURCE_ROOT / "pc-bios"))
        if drive_args is not None:
            vm.add_args(*drive_args)
        elif media is not None:
            drive = f"file={media},format=raw"
            if optical:
                drive += ",media=cdrom,readonly=on"
            vm.add_args("-drive", drive)
        if extra_args:
            vm.add_args(*extra_args)
        vm.launch()
        return vm

    def log_console(self, raw_console: str) -> None:
        logger = logging.getLogger("console")
        for line in raw_console.replace("\r", "").splitlines():
            logger.debug(line)

    def guest_state(self, vm) -> str:
        """What tells apart a guest that loops, one that halts and a vCPU
        thread that gets no time or no lock."""
        def hmp(command):
            return vm.cmd("human-monitor-command", command_line=command)

        def threads():
            """Name, state, user and system time of QEMU's threads."""
            state = []
            for stat in Path(f"/proc/{vm.get_pid()}/task").glob("*/stat"):
                name, _, rest = stat.read_text().partition(") ")
                fields = rest.split()
                state.append(f"{name}) {fields[0]} {fields[11]} {fields[12]}")
            return state

        state = threads() + [hmp("info status"), hmp("info registers")]
        for _ in range(8):
            time.sleep(0.05)
            state += [line for line in hmp("info registers").splitlines()
                      if line.startswith("IP:")]
        return "\n".join(state + threads())

    def wait_ia64_suite(self, vm, suite: str, required_cases,
                        timeout: float = 25.0, on_case=None,
                        read_pause: float = 0.0):
        # launch_ia64() sets a short firmware-boot-timeout, so the medium
        # auto-boots; no menu interaction is needed here.
        try:
            result = wait_for_suite(
                vm.console_socket, suite, required_cases, timeout,
                on_case=on_case, process_alive=vm.is_running,
                read_pause=read_pause)
        except ProtocolError as error:
            self.log_console(getattr(error, "raw_console", ""))
            try:
                state = self.guest_state(vm)
            except (QMPError, QEMUMachineError, OSError) as failure:
                state = f"no guest state: {failure!r}"
            raise ProtocolError(f"{error}\n{state}") from None
        self.log_console(result.raw_console)
        # Deliberately no liveness assertion here.  wait_for_suite() already
        # fails if the process exits before the suite completes, and it
        # validates every required case plus DONE, so the result is known
        # good by this point.  Whether the guest is still running afterwards
        # is incidental -- it has returned from StartImage and the firmware
        # may finish shutting down first -- and asserting on it made the
        # functional tests fail intermittently.
        return result
