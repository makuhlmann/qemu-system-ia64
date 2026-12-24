#!/usr/bin/env python3
"""IA-64 firmware: a variable store it cannot read is kept, not reformatted."""

# SPDX-License-Identifier: GPL-2.0-or-later

import struct
from pathlib import Path

from qemu_test import QemuSystemTest, wait_for_console_pattern

from ia64.console import (Ia64FirmwareTest, NVRAM_SIZE, PDH_STORE_SIZE,
                          PDH_STORE_VARS_BASE, PDH_STORE_VARS_OFFSET,
                          STORE_MAGIC, store_slot)
from ia64.efi_build import app_path
from ia64.media import make_fat_disk
from ia64.protocol import open_menu_entry


STORE_AT = "0x%08X" % PDH_STORE_VARS_BASE
PROMPT = "Reset the NVRAM variable store? All old contents are lost. [y/N]"
KEPT = "NVRAM: the variable store stays write-protected for this boot."
RESET = "NVRAM: the variable store was reset."
SLOT_SIZE = len(store_slot("", b""))
SLOT_VALID = SLOT_SIZE - 4


def foreign_store() -> bytes:
    """A sector holding another firmware's variable store header."""
    return (b"vbrl\x01\x00\x00\xff").ljust(NVRAM_SIZE, b"\xff")


def long_boot_order() -> bytes:
    """17 entries and an odd byte: 16 options that do not exist, then
    Boot0000."""
    return struct.pack("<17H", *range(0x0100, 0x0110), 0x0000) + b"\xAA"


def damaged_store() -> bytes:
    """A valid BootOrder slot next to a slot with a torn 'valid' byte."""
    store = (struct.pack("<QII", STORE_MAGIC, 1, 2) +
             store_slot("BootOrder", struct.pack("<HH", 0x0000, 0x00FF)) +
             store_slot("Timeout", struct.pack("<H", 5), valid=0xFF))
    return store.ljust(NVRAM_SIZE, b"\0")


class Ia64NvramProtection(Ia64FirmwareTest):
    SHELL_BANNER = "EFI Shell version 1.10"

    def _nvram_file(self, name: str, sector: bytes) -> Path:
        return self.make_nvram(name, sector)

    def _sector(self, path: Path) -> bytes:
        contents = path.read_bytes()
        start = PDH_STORE_VARS_OFFSET
        return contents[start:start + NVRAM_SIZE]

    def _open_shell(self, vm):
        sock = vm.console_socket
        open_menu_entry(
            sock,
            lambda: sock.sendall(b"\x1b[A\x1b[A\x1b[A\x1b[B\r"),
            self.SHELL_BANNER)

    def _command(self, vm, command, expected):
        vm.console_socket.sendall((command + "\r").encode("ascii"))
        return wait_for_console_pattern(self, expected, vm=vm)

    def test_damaged_store_kept_on_no(self):
        sector = damaged_store()
        nvram = self._nvram_file("damaged.nvram", sector)
        vm = self.launch_ia64(
            name="damaged", boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_console_pattern(self, "variable store at %s is damaged"
                                 % STORE_AT, vm=vm)
        wait_for_console_pattern(self, PROMPT, vm=vm)
        vm.console_socket.sendall(b"n")
        wait_for_console_pattern(self, KEPT, vm=vm)
        self._open_shell(vm)
        # The slot that passes the checks is still read.
        self._command(vm, "bootorder", "BootOrder: Boot0000 Boot00FF")
        self._command(vm, "info", "NVRAM backing:  write-protected")
        self._command(vm, "bootorder Boot0000",
                      "NVRAM is write-protected; not saved.")
        vm.shutdown()
        self.assertEqual(self._sector(nvram), sector)

    def test_foreign_store_kept_on_timeout(self):
        sector = foreign_store()
        nvram = self._nvram_file("foreign-timeout.nvram", sector)
        vm = self.launch_ia64(
            name="foreign-timeout",
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_console_pattern(self, "variable store at %s is not "
                                 "recognized" % STORE_AT, vm=vm)
        wait_for_console_pattern(self, "76 62 72 6C 01 00 00 FF", vm=vm)
        wait_for_console_pattern(self, PROMPT, vm=vm)
        wait_for_console_pattern(self, "(timed out)", vm=vm)
        wait_for_console_pattern(self, KEPT, vm=vm)
        vm.shutdown()
        self.assertEqual(self._sector(nvram), sector)

    def test_four_byte_timeout_boots(self):
        """A 4-byte Timeout counts as its first UINT16 (EFI 1.10).

        OpenVMS V8.4 U700's BOOT_OPTIONS writes Timeout with 4 bytes; with
        no fallback timeout the menu must still boot by itself.
        """
        store = (struct.pack("<QII", STORE_MAGIC, 1, 1) +
                 store_slot("Timeout", struct.pack("<I", 1)))
        nvram = self._nvram_file("timeout4.nvram",
                                 store.ljust(NVRAM_SIZE, b"\0"))
        vm = self.launch_ia64(
            name="timeout4", boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_console_pattern(self, "trying Boot", vm=vm)
        vm.shutdown()

    def _valid_slot(self, sector: bytes, name: str) -> bool:
        encoded = (name + "\0").encode("utf-16le")
        for at in range(16, len(sector) - SLOT_SIZE + 1, SLOT_SIZE):
            if (sector[at:at + len(encoded)] == encoded and
                    sector[at + SLOT_VALID] == 1):
                return True
        return False

    def test_four_byte_bootnext_boots(self):
        """A 4-byte BootNext counts as its first UINT16 (EFI 1.10).

        With no Timeout the menu waits for a key, so the smoke app runs only
        through BootNext, which is deleted before it boots.
        """
        disk = Path(self.scratch_file("bootnext4.img"))
        make_fat_disk(disk, app_path("smoke"))
        store = (struct.pack("<QII", STORE_MAGIC, 1, 1) +
                 store_slot("BootNext", struct.pack("<I", 0)))
        nvram = self._nvram_file("bootnext4.nvram",
                                 store.ljust(NVRAM_SIZE, b"\0"))
        self.assertTrue(self._valid_slot(self._sector(nvram), "BootNext"))
        vm = self.launch_ia64(
            name="bootnext4", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_console_pattern(self, "IA64TEST suite=smoke status=DONE",
                                 vm=vm)
        vm.shutdown()
        self.assertFalse(self._valid_slot(self._sector(nvram), "BootNext"))

    def test_long_boot_order_boots(self):
        """BootOrder has no 16-entry limit, and an odd last byte is dropped
        (EFI 1.10 BmVarCleanup).  Timeout 0 boots through BootOrder at once;
        without its 17th entry only the removable-media fallback would run.
        """
        disk = Path(self.scratch_file("bootorder17.img"))
        make_fat_disk(disk, app_path("smoke"))
        store = (struct.pack("<QII", STORE_MAGIC, 1, 2) +
                 store_slot("BootOrder", long_boot_order()) +
                 store_slot("Timeout", struct.pack("<H", 0)))
        nvram = self._nvram_file("bootorder17.nvram",
                                 store.ljust(NVRAM_SIZE, b"\0"))
        vm = self.launch_ia64(
            name="bootorder17", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_console_pattern(self, "trying Boot0000000000000000",
                                 failure_message="BootOrder boot failed",
                                 vm=vm)
        wait_for_console_pattern(self, "IA64TEST suite=smoke status=DONE",
                                 vm=vm)
        vm.shutdown()

    def test_device_option_boots_once(self):
        """An option that ends at the SCSI disk boots BOOTIA64.EFI from its
        file system (EFI 1.10 3.4.1.1).  The image returns EFI_SUCCESS, so the
        BootOrder ends and the menu comes, also with Timeout 0 (3.1).
        """
        disk = Path(self.scratch_file("bootdevice.img"))
        make_fat_disk(disk, app_path("smoke"), layout="mbr")
        file_path = (struct.pack("<BBHII", 2, 1, 12, 0x0A0341D0, 0x20) +
                     struct.pack("<BBHBB", 1, 1, 6, 0, 1) +
                     struct.pack("<BBHHH", 3, 2, 8, 0, 0) +
                     struct.pack("<BBH", 0x7F, 0xFF, 4))
        option = (struct.pack("<IH", 1, len(file_path)) +
                  "SCSI disk\0".encode("utf-16le") + file_path)
        store = (struct.pack("<QII", STORE_MAGIC, 1, 3) +
                 store_slot("Boot0005", option) +
                 store_slot("BootOrder", struct.pack("<H", 5)) +
                 store_slot("Timeout", struct.pack("<H", 0)))
        nvram = self._nvram_file("bootdevice.nvram",
                                 store.ljust(NVRAM_SIZE, b"\0"))
        vm = self.launch_ia64(
            name="bootdevice", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_console_pattern(self, "trying Boot0000000000000005",
                                 failure_message="BootOrder boot failed",
                                 vm=vm)
        wait_for_console_pattern(self, "IA64TEST suite=smoke status=DONE",
                                 failure_message="BootOrder boot failed",
                                 vm=vm)
        wait_for_console_pattern(self, "EFI Boot Manager ver",
                                 failure_message="trying Boot", vm=vm)
        vm.shutdown()

    def test_long_boot_order_in_shell(self):
        store = (struct.pack("<QII", STORE_MAGIC, 1, 1) +
                 store_slot("BootOrder", long_boot_order()))
        nvram = self._nvram_file("bootorder17-shell.nvram",
                                 store.ljust(NVRAM_SIZE, b"\0"))
        vm = self.launch_ia64(
            name="bootorder17-shell", boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        self._open_shell(vm)
        listed = " ".join("Boot%04X" % n for n in range(0x0100, 0x0110))
        self._command(vm, "bootorder", "BootOrder: %s Boot0000" % listed)
        vm.shutdown()

    def test_foreign_store_reset_on_yes(self):
        nvram = self._nvram_file("foreign-reset.nvram", foreign_store())
        vm = self.launch_ia64(
            name="foreign-reset", boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_console_pattern(self, PROMPT, vm=vm)
        vm.console_socket.sendall(b"y")
        wait_for_console_pattern(self, RESET, vm=vm)
        self._open_shell(vm)
        self._command(vm, "info",
                      "NVRAM backing:  nonvolatile variable store")
        self._command(vm, "bootorder Boot0000", "BootOrder saved to NVRAM.")
        vm.shutdown()
        sector = self._sector(nvram)
        self.assertEqual(sector[:8], b"IVARSTOR")
        self.assertIn("BootOrder".encode("utf-16le") + b"\0\0", sector)


if __name__ == "__main__":
    QemuSystemTest.main()
