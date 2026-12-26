#!/usr/bin/env python3
"""IA-64 firmware boot manager and interactive EFI shell tests."""

# SPDX-License-Identifier: GPL-2.0-or-later

import select
import struct
import time
from datetime import datetime, timezone
from pathlib import Path

from qemu_test import QemuSystemTest, wait_for_console_pattern

from ia64.console import (Ia64FirmwareTest, NVRAM_SIZE,
                          PDH_STORE_VARS_OFFSET, STORE_MAGIC, store_slot)
from ia64.efi_build import app_path
from ia64.media import make_fat_disk
from ia64.protocol import (open_menu_entry, strip_terminal,
                           wait_for_menu)


SMOKE_CASES = {
    "entry", "system-table", "loaded-image", "device-path",
    "console-output",
}

BOOT_HEADER = "EFI Boot Manager ver 1.10 [1.0]"
MAINT_HEADER = "EFI Boot Maintenance Manager ver 1.10 [1.0]"
FOOTER = "to change option"
BOOTNEXT_SCREEN = "Manage BootNext setting.  Select an Operation"
BROWSE_SCREEN = "Select file or change to new directory:"
UP = b"\x1b[A"
DOWN = b"\x1b[B"
SHELL_GUID = bytes((0x8c, 0x6b, 0x5a, 0xd6, 0xe5, 0x71, 0xf0, 0x4d,
                    0xa9, 0x09, 0xf0, 0xd2, 0x99, 0x2b, 0x5a, 0xa9))


def shell_load_option(description: str) -> bytes:
    """An active EFI_LOAD_OPTION for the built-in shell."""
    path = (struct.pack("<BBH", 0x01, 0x04, 20) + SHELL_GUID +
            struct.pack("<BBH", 0x7F, 0xFF, 4))
    return (struct.pack("<IH", 1, len(path)) +
            (description + "\0").encode("utf-16le") + path)


def option_label(index: int) -> str:
    return "Menu Option %02d" % index


def frames(text: str, header: str, screen: str = "") -> list[str]:
    """The redraws of one screen: without the cursor positions, each redraw
    is the text from its header to its footer."""
    return [part for part in strip_terminal(text).split(header)[1:]
            if FOOTER in part and screen in part]


class Ia64BootShell(Ia64FirmwareTest):
    # 'EFI Shell [Built-in]' is the second boot-menu entry (after 'Removable
    # Media Boot'); the third is the maintenance menu.
    SHELL_BANNER = "EFI Shell version 1.10"

    def _open_shell(self, vm):
        """Open the built-in EFI shell from the boot menu over the serial
        console: re-anchor to the top entry (Up clamps), step down one entry to
        'EFI Shell [Built-in]', and select it.  open_menu_entry() re-sends the
        sequence until the shell banner appears, so a loaded host that drops the
        first keystrokes -- leaving the wait-forever menu sitting idle -- does
        not wedge the test for the full harness timeout."""
        sock = vm.console_socket
        open_menu_entry(
            sock,
            lambda: sock.sendall(b"\x1b[A\x1b[A\x1b[A\x1b[B\r"),
            self.SHELL_BANNER)

    def _command(self, vm, command, expected):
        vm.console_socket.sendall((command + "\r").encode("ascii"))
        return wait_for_console_pattern(self, expected, vm=vm)

    def test_shell_commands_and_persistence(self):
        disk = Path(self.scratch_file("shell.img"))
        nvram = self.make_nvram("shell.nvram")
        make_fat_disk(disk, app_path("smoke"))

        vm = self.launch_ia64(
            name="shell-first", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        self._open_shell(vm)
        self._command(vm, "info", "NVRAM backing:  nonvolatile variable store")
        self._command(vm, "map", "fs0:")
        self._command(vm, r"ls fs0:\EFI\BOOT", "BOOTIA64.EFI")
        self._command(vm, "date 2024-02-29", "2024-02-29")
        self._command(vm, "time 12:34:56", "12:34:56")
        self._command(vm, "bootorder Boot0000",
                      "BootOrder saved to NVRAM")
        self._command(vm, "bootnext Boot0000",
                      "BootNext saved to NVRAM")
        self._command(vm, r"cd fs0:\EFI\BOOT", r"fs0:\EFI\BOOT>")
        self._command(vm, "pwd", r"fs0:\EFI\BOOT")
        self._command(vm, "run BOOTIA64.EFI",
                      "IA64TEST suite=smoke status=DONE")
        wait_for_console_pattern(self, r"fs0:\EFI\BOOT>", vm=vm)
        vm.shutdown()

        contents = nvram.read_bytes()
        self.assertIn("BootOrder".encode("utf-16le") + b"\0\0", contents)
        # The date and time live in the CMOS clock, not in the NVRAM: setting
        # them with the time zone unchanged writes no time record.
        self.assertNotIn(b"IRT64OFT", contents)

        # BootNext=Boot0000 boots before the menu, even with the default
        # Timeout (wait for the user), and is deleted first: the smoke app
        # boots once with no menu input at all.
        vm = self.launch_ia64(
            name="shell-bootnext", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        self.wait_ia64_suite(vm, "smoke", SMOKE_CASES, timeout=60.0)
        vm.shutdown()

        # Reopen the shell: BootOrder persisted, and the one-shot BootNext was
        # consumed by the boot above, so the menu shows.  The date set in the
        # first run did not persist: QEMU starts the clock from the host clock
        # (-rtc base=utc) at every start, and the firmware keeps no offset.
        vm = self.launch_ia64(
            name="shell-verify", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        self._open_shell(vm)
        self._command(vm, "date",
                      datetime.now(timezone.utc).strftime("%Y-%m-%d"))
        self._command(vm, "bootorder", "BootOrder: Boot0000")
        self._command(vm, "bootnext", "BootNext is not set")
        vm.shutdown()

    def test_usb_menu_and_device_boot(self):
        # Drive the menu with a USB keyboard (i8042 disabled): open the shell
        # from the menu, then boot a device from the shell.
        disk = Path(self.scratch_file("device-boot.img"))
        make_fat_disk(disk, app_path("smoke"))
        vm = self.launch_ia64(
            name="device-boot", media=disk, boot_timeout=None,
            machine_options="i8042=off,firmware-console=serial,nvram=none")

        def send_nav():
            # Re-anchor to the top entry (Up clamps), then step down once to
            # the shell.  Re-sent until the banner shows, so a dropped key on a
            # loaded host is retried rather than wedging the test.
            for qcode in ("up", "up", "up", "down", "ret"):
                vm.cmd("send-key", keys=[{"type": "qcode", "data": qcode}],
                       hold_time=50)

        open_menu_entry(vm.console_socket, send_nav, self.SHELL_BANNER)
        self._command(vm, "boot fs0:",
                      "IA64TEST suite=smoke status=DONE")


    def _console_until(self, vm, done, keys=None, timeout=60.0):
        """Read the console until done(text) holds.  The keys are sent first
        and re-sent every 3 s while done() fails, so they must lead to the
        same state when repeated."""
        sock = vm.console_socket
        deadline = time.monotonic() + timeout
        next_send = time.monotonic()
        text = ""
        while time.monotonic() < deadline:
            if keys is not None and time.monotonic() >= next_send:
                sock.sendall(keys)
                next_send = time.monotonic() + 3.0
            readable, _, _ = select.select([sock], [], [], 0.5)
            if not readable:
                continue
            data = sock.recv(4096)
            if not data:
                break
            text += data.decode("utf-8", errors="replace")
            if done(text):
                return text
        self.fail("console condition not met\n" + text[-3000:])

    def _shows(self, frame, first, last, count):
        for index in range(1, count + 1):
            label = option_label(index)
            if (first <= index <= last) != (label in frame):
                return False
        return True

    def test_long_menus_scroll(self):
        # 20 options before Boot0000: the boot menu shows 14 rows (as the
        # EFI 1.10 sample, down to row ScreenHeight - 8) and the BootNext
        # screen 9, with its four actions below them.
        disk = Path(self.scratch_file("menu-scroll.img"))
        make_fat_disk(disk, app_path("smoke"))
        numbers = list(range(0x0100, 0x0114))
        store = struct.pack("<QII", STORE_MAGIC, 1, len(numbers) + 1)
        for index, number in enumerate(numbers, 1):
            store += store_slot("Boot%04X" % number,
                                shell_load_option(option_label(index)))
        store += store_slot("BootOrder",
                            struct.pack("<%dH" % (len(numbers) + 1),
                                        *numbers, 0x0000))
        nvram = self.make_nvram("menu-scroll.nvram",
                                store.ljust(NVRAM_SIZE, b"\0"))
        vm = self.launch_ia64(
            name="menu-scroll", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        wait_for_menu(vm.console_socket)
        time.sleep(0.5)

        # Down clamps on the maintenance entry (23rd), two up is Boot0000:
        # the window then starts at the 10th entry.
        def scrolled(text):
            drawn = frames(text, BOOT_HEADER)
            return bool(drawn) and self._shows(drawn[-1], 10, 20, 20)
        text = self._console_until(vm, scrolled, b"v" * 30 + b"^" * 2)
        last = frames(text, BOOT_HEADER)[-1]
        self.assertIn("EFI Shell [Built-in]", last)
        self.assertIn("Boot option maintenance menu", last)
        first = frames(text, BOOT_HEADER)[0]
        self.assertTrue(self._shows(first, 1, 14, 20), first)

        vm.console_socket.sendall(b"v" * 2 + b"\r")
        self._console_until(
            vm, lambda t: frames(t, MAINT_HEADER, "Main Menu"))
        vm.console_socket.sendall(DOWN * 4 + b"\r")
        text = self._console_until(
            vm, lambda t: frames(t, MAINT_HEADER, BOOTNEXT_SCREEN))
        first = frames(text, MAINT_HEADER, BOOTNEXT_SCREEN)[0]
        self.assertTrue(self._shows(first, 1, 9, 20), first)
        self.assertIn("Reset BootNext Setting", first)
        self.assertIn("Exit", first)

        # The 21st entry (Boot0000) selected: options 13 to 20 above it.
        vm.console_socket.sendall(DOWN * 20)

        def bottom(text):
            drawn = frames(text, MAINT_HEADER, BOOTNEXT_SCREEN)
            return bool(drawn) and self._shows(drawn[-1], 13, 20, 20)
        text = self._console_until(vm, bottom)
        last = frames(text, MAINT_HEADER, BOOTNEXT_SCREEN)[-1]
        self.assertIn("Reset BootNext Setting", last)
        self.assertIn("Save Settings to NVRAM", last)
        vm.shutdown()

    def test_change_boot_order(self):
        # Change Boot Order moves the first option down one and saves; the
        # boot menu shows the new order right after Cold Reset.
        store = struct.pack("<QII", STORE_MAGIC, 1, 3)
        for index in (1, 2):
            store += store_slot("Boot%04X" % (0x0100 + index),
                                shell_load_option(option_label(index)))
        store += store_slot("BootOrder",
                            struct.pack("<3H", 0x0101, 0x0102, 0x0000))
        nvram = self.make_nvram("boot-order.nvram",
                                store.ljust(NVRAM_SIZE, b"\0"))
        vm = self.launch_ia64(
            name="boot-order", boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        sock = vm.console_socket
        main_menu = "Main Menu. Select an Operation"
        order_screen = "Change boot order.  Select an Operation"

        def positions(text, header, screen=""):
            frame = frames(text, header, screen)[-1]
            return [frame.find(option_label(index)) for index in (1, 2)]

        open_menu_entry(sock, lambda: sock.sendall(b"v" * 6 + b"\r"),
                        main_menu)
        sock.sendall(DOWN * 3 + b"\r")
        text = self._console_until(
            vm, lambda t: frames(t, MAINT_HEADER, order_screen))
        first, second = positions(text, MAINT_HEADER, order_screen)
        self.assertTrue(0 <= first < second, text)
        sock.sendall(b"d")
        text = self._console_until(
            vm, lambda t: frames(t, MAINT_HEADER, order_screen))
        first, second = positions(text, MAINT_HEADER, order_screen)
        self.assertTrue(0 <= second < first, text)

        # The moved option is the second of three: "Save Settings to NVRAM"
        # is two down, "Exit" two more, "Cold Reset" the tenth operation.
        sock.sendall(DOWN * 2 + b"\r" + DOWN * 2 + b"\r")
        self._console_until(vm, lambda t: frames(t, MAINT_HEADER, main_menu))
        sock.sendall(b"\x1b[A" * 11 + DOWN * 9 + b"\r")
        text = self._console_until(vm, lambda t: frames(t, BOOT_HEADER))
        first, second = positions(text, BOOT_HEADER)
        self.assertTrue(0 <= second < first, text)
        vm.shutdown()
        self.assertEqual(self._store_variables(nvram)["BootOrder"],
                         struct.pack("<3H", 0x0102, 0x0101, 0x0000))

    def test_file_browser_scrolls(self):
        # The root holds EFI and 20 applications; with "Exit" below them the
        # browser shows 16 at a time.
        disk = Path(self.scratch_file("browse-scroll.img"))
        filler = Path(self.scratch_file("filler.efi"))
        filler.write_bytes(b"x")
        files = tuple((b"F%02d     EFI" % index, filler)
                      for index in range(1, 21))
        make_fat_disk(disk, app_path("smoke"), root_files=files)
        vm = self.launch_ia64(
            name="browse-scroll", media=disk, boot_timeout=None,
            machine_options="firmware-console=serial,nvram=none")
        sock = vm.console_socket
        open_menu_entry(sock, lambda: sock.sendall(b"v" * 5 + b"\r"),
                        "Main Menu. Select an Operation")
        sock.sendall(b"\r")                 # Boot from a File
        names = ["<DIR>  EFI"] + ["F%02d.EFI" % i for i in range(1, 21)]
        text = self._console_until(
            vm, lambda t: frames(t, MAINT_HEADER, BROWSE_SCREEN))
        first = frames(text, MAINT_HEADER, BROWSE_SCREEN)[0]
        self.assertEqual([n in first for n in names],
                         [True] * 16 + [False] * 5, first)
        self.assertIn("Exit", first)

        sock.sendall(DOWN * 20)

        def bottom(text):
            drawn = frames(text, MAINT_HEADER, BROWSE_SCREEN)
            return bool(drawn) and "F20.EFI" in drawn[-1]
        text = self._console_until(vm, bottom)
        last = frames(text, MAINT_HEADER, BROWSE_SCREEN)[-1]
        self.assertEqual([n in last for n in names],
                         [False] * 5 + [True] * 16, last)
        self.assertIn("Exit", last)
        vm.shutdown()

    def test_long_file_names(self):
        # A directory read returns the VFAT long name, as the EFI 1.10
        # sample's FAT driver does; a long-name run whose checksum does not
        # fit its short entry leaves the 8.3 name.  Both names open a file,
        # and the file browser lists the long name, cut at its field.
        disk = Path(self.scratch_file("long-names.img"))
        smoke = app_path("smoke")
        long_name = ("a-very-long-file-name-that-is-longer-than-the-"
                     "field-of-the-browser.efi")
        files = (((b"LONGNA~1EFI", "long-name-loader.efi"), smoke),
                 ((b"ORPHAN  EFI", "orphaned-long-name.efi", False), smoke),
                 ((b"VERYLO~1EFI", long_name), smoke))
        make_fat_disk(disk, smoke, root_files=files)
        vm = self.launch_ia64(
            name="long-names", media=disk, boot_timeout=None,
            machine_options="firmware-console=serial,nvram=none")
        self._open_shell(vm)
        vm.console_socket.sendall(b"ls fs0:\\\r")
        text = self._console_until(vm, lambda t: long_name in t)
        self.assertIn("long-name-loader.efi", text)
        self.assertIn("ORPHAN.EFI", text)
        self.assertNotIn("orphaned-long-name.efi", text)
        self.assertNotIn("LONGNA~1.EFI", text)
        self._command(vm, "fs0:\\long-name-loader.efi",
                      "IA64TEST suite=smoke status=DONE")
        self._command(vm, "fs0:\\LONGNA~1.EFI",
                      "IA64TEST suite=smoke status=DONE")
        vm.shutdown()

        vm = self.launch_ia64(
            name="long-names-browse", media=disk, boot_timeout=None,
            machine_options="firmware-console=serial,nvram=none")
        sock = vm.console_socket
        open_menu_entry(sock, lambda: sock.sendall(b"v" * 5 + b"\r"),
                        "Main Menu. Select an Operation")
        sock.sendall(b"\r")                 # Boot from a File
        text = self._console_until(
            vm, lambda t: frames(t, MAINT_HEADER, BROWSE_SCREEN))
        first = frames(text, MAINT_HEADER, BROWSE_SCREEN)[0]
        self.assertIn("       long-name-loader.efi", first)
        self.assertIn("       ORPHAN.EFI", first)
        self.assertIn("       " + long_name[:57], first)
        self.assertNotIn(long_name[:58], first)
        sock.sendall(DOWN + b"\r")          # long-name-loader.efi
        self._console_until(
            vm, lambda t: "IA64TEST suite=smoke status=DONE" in t)
        vm.shutdown()


    @staticmethod
    def _store_variables(nvram):
        """The valid variables of a store, name to data."""
        sector = nvram.read_bytes()[PDH_STORE_VARS_OFFSET:
                                    PDH_STORE_VARS_OFFSET + NVRAM_SIZE]
        slot = len(store_slot("", b""))
        found = {}
        for at in range(16, len(sector) - slot + 1, slot):
            if not sector[at + slot - 4]:
                continue
            name = sector[at:at + 128].decode("utf-16le").split("\0")[0]
            length = struct.unpack_from("<Q", sector, at + 1176)[0]
            found[name] = bytes(sector[at + 152:at + 152 + length])
        return found

    def test_add_boot_option_load_options(self):
        # Add a Boot Option asks for the option's data as the EFI 1.10
        # sample does (Maint/boot.c): ASCII, Unicode or none, then "Save
        # changes to NVRAM".  The data follows the file path, and the boot
        # manager passes it to the image as its LoadOptions.
        disk = Path(self.scratch_file("load-options.img"))
        nvram = self.make_nvram("load-options.nvram")
        make_fat_disk(disk, app_path("smoke"))
        vm = self.launch_ia64(
            name="load-options", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        sock = vm.console_socket
        main_menu = "Main Menu. Select an Operation"
        open_menu_entry(sock, lambda: sock.sendall(b"v" * 5 + b"\r"),
                        main_menu)
        cases = (("Smoke ascii", b"a", b"flags 0,1\r", b"y"),
                 ("Smoke unicode", b"u", b"uni\r", b"y"),
                 ("Smoke none", b"n", b"", b"y"),
                 ("Smoke unsaved", b"n", b"", b"n"))
        for description, kind, data, save in cases:
            sock.sendall(b"\x1b[A" * 12 + DOWN + b"\r")
            self._console_until(vm, lambda t: "<DIR>  EFI" in t)
            sock.sendall(b"\r")
            self._console_until(vm, lambda t: "<DIR>  BOOT" in t)
            sock.sendall(b"\r")
            self._console_until(vm, lambda t: "BOOTIA64.EFI" in t)
            sock.sendall(b"\r")
            self._console_until(vm, lambda t: "Enter New Description:" in t)
            sock.sendall(description.encode("ascii") + b"\r")
            self._console_until(
                vm, lambda t: "Enter BootOption Data Type" in t)
            sock.sendall(kind)
            if data:
                self._console_until(
                    vm, lambda t: "Enter BootOption Data [" in t)
                sock.sendall(data)
            self._console_until(vm, lambda t: "Save changes to NVRAM" in t)
            sock.sendall(save)
            if save == b"y":
                self._console_until(vm, lambda t: "Boot option saved" in t)
                sock.sendall(b" ")
            self._console_until(vm, lambda t: main_menu in t)
        vm.shutdown()

        options = {}
        for name, value in self._store_variables(nvram).items():
            if not name.startswith("Boot") or len(name) != 8:
                continue
            path_length = struct.unpack_from("<H", value, 4)[0]
            text = value[6:].decode("utf-16le", errors="replace")
            label = text.split("\0")[0]
            rest = value[6 + (len(label) + 1) * 2 + path_length:]
            options[label] = (name, rest)
        self.assertEqual(options["Smoke ascii"][1], b"flags 0,1\0")
        self.assertEqual(options["Smoke unicode"][1],
                         "uni\0".encode("utf-16le"))
        self.assertEqual(options["Smoke none"][1], b"")
        self.assertNotIn("Smoke unsaved", options)

        variables = self._store_variables(nvram)
        order = struct.unpack("<%dH" % (len(variables["BootOrder"]) // 2),
                              variables["BootOrder"])
        position = order.index(int(options["Smoke ascii"][0][4:], 16))
        vm = self.launch_ia64(
            name="load-options-boot", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        sock = vm.console_socket
        open_menu_entry(
            sock,
            lambda: sock.sendall(b"\x1b[A" * (len(order) + 2) +
                                 DOWN * position + b"\r"),
            "SMOKE load-options=" + b"flags 0,1\0".hex())
        wait_for_console_pattern(self, "IA64TEST suite=smoke status=DONE",
                                 vm=vm)
        vm.shutdown()

    def test_bcfg(self):
        # bcfg as in the EFI 1.10 shell: the OpenVMS V8.1 release notes add
        # their boot option with "bcfg boot add 1 fs0:\efi\vms\vms_loader.efi
        # "hp OpenVMS I64""; addp stores the short form from the hard drive
        # node on.  Both options boot; dump -v shows load options, and rm
        # deletes the option and its BootOrder entry.
        disk = Path(self.scratch_file("bcfg.img"))
        store = struct.pack("<QII", STORE_MAGIC, 1, 2)
        store += store_slot("Boot0100",
                            shell_load_option("Preset") + b"\x01\x02\x03")
        store += store_slot("BootOrder", struct.pack("<H", 0x0100))
        nvram = self.make_nvram("bcfg.nvram", store.ljust(NVRAM_SIZE, b"\0"))
        smoke = app_path("smoke")
        make_fat_disk(disk, smoke, layout="gpt",
                      root_files=(((b"VMS_LO~1EFI", "vms_loader.efi"),
                                   smoke),))
        partition = "HD(Part1,Sig12345678-9ABC-DEF0-1234-56789ABCDEF0)"
        vm = self.launch_ia64(
            name="bcfg", media=disk, boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        self._open_shell(vm)
        self._command(vm, 'bcfg boot add 1 fs0:\\vms_loader.efi '
                      '"hp OpenVMS I64"', "bcfg: Add boot option as 1")
        self._command(vm, 'bcfg boot addp 2 fs0:\\EFI\\BOOT\\BOOTIA64.EFI '
                      '"short form"', "bcfg: Add boot option as 2")
        self._command(vm, "bcfg boot mv 2 1",
                      "bcfg: boot option 2 moved to 1")
        self._command(vm, "bcfg boot dump",
                      '01. ' + partition +
                      '/\\EFI\\BOOT\\BOOTIA64.EFI "short form"')
        wait_for_console_pattern(
            self, partition + '/\\vms_loader.efi "hp OpenVMS I64"', vm=vm)
        self._command(vm, "bcfg boot dump -v",
                      '03. VenHw(D65A6B8C-71E5-4DF0-A909-F0D2992B5AA9) '
                      '"Preset" OPT')
        wait_for_console_pattern(self, "    01 02 03", vm=vm)
        self._command(vm, "bcfg boot rm 3", "bcfg: boot option 3 removed")
        self._command(vm, "bcfg boot rm 9", "not removed.  Value is out of "
                      "range")
        self._command(vm, "bcfg driver dump", "loads no Driver#### options")
        vm.shutdown()

        variables = self._store_variables(nvram)
        self.assertNotIn("Boot0100", variables)
        order = struct.unpack("<%dH" % (len(variables["BootOrder"]) // 2),
                              variables["BootOrder"])
        self.assertNotIn(0x0100, order)
        self.assertEqual(len(order), 2, order)

        for name, downs in (("bcfg-short", 0), ("bcfg-full", 1)):
            vm = self.launch_ia64(
                name=name, media=disk, boot_timeout=None,
                machine_options=f"firmware-console=serial,nvram={nvram}")
            sock = vm.console_socket
            open_menu_entry(
                sock,
                lambda: sock.sendall(b"\x1b[A" * 8 + DOWN * downs + b"\r"),
                "IA64TEST suite=smoke status=DONE")
            vm.shutdown()

    def test_console_devices_460gx(self):
        # ConOutDev and ConInDev as the SDV firmware (bios130.BIN) holds them:
        # the display adapter or the keyboard, which are active, then the UART
        # Acpi(PNP0500,3F8h) as a PC-ANSI and as a VT-100 terminal.
        vm = self.launch_ia64(
            name="console-460gx", boot_timeout=None, machine="460gx",
            machine_options="firmware-console=serial,nvram=none")
        sock = vm.console_socket
        open_menu_entry(sock, lambda: sock.sendall(b"v" * 5 + b"\r"),
                        "Main Menu. Select an Operation")
        uart = "  Acpi(PNP0500,3F8)/Uart(115200 N81)/VenMsg(%s)"
        for row, screen, first in (
                (6, "Select the Console Output Device(s)",
                 "* Acpi(PNP0A03,3)/Pci(0|0)"),
                (7, "Select the Console Input Device(s)",
                 "* Acpi(PNP0303,0)")):
            sock.sendall(UP * 12 + DOWN * row + b"\r")
            text = self._console_until(
                vm, lambda t: frames(t, MAINT_HEADER, screen))
            drawn = frames(text, MAINT_HEADER, screen)[0]
            lines = [first, uart % "PcAnsi", uart % "Vt100"]
            for line in lines:
                self.assertIn(line, drawn)
            self.assertEqual(sorted(lines, key=drawn.index), lines)
            self.assertEqual(drawn.count("Acpi("), len(lines))
            sock.sendall(b"\x1b")
            self._console_until(
                vm, lambda t: "Main Menu. Select an Operation" in t)
        vm.shutdown()

    def test_console_output_selection(self):
        # Select Active Console Output Devices lists ConOutDev: the UART
        # once per terminal type, then the display adapter; ConOut (the
        # UART with VT-100 and the display) is marked.  A second terminal
        # type of the UART is refused; dropping the display and saving
        # leaves ConOut with the UART alone, as OpenVMS V8.1 requires.
        nvram = self.make_nvram("console-select.nvram")
        vm = self.launch_ia64(
            name="console-select", boot_timeout=None,
            machine_options=f"firmware-console=serial,nvram={nvram}")
        sock = vm.console_socket
        open_menu_entry(sock, lambda: sock.sendall(b"v" * 5 + b"\r"),
                        "Main Menu. Select an Operation")
        sock.sendall(DOWN * 6 + b"\r")
        screen = "Select the Console Output Device(s)"
        text = self._console_until(
            vm, lambda t: frames(t, MAINT_HEADER, screen))
        first = frames(text, MAINT_HEADER, screen)[0]
        uart = "Acpi(PNP0501,0)/Uart(115200 N81)/VenMsg(%s)"
        for terminal, active in (("PcAnsi", False), ("Vt100", True),
                                 ("Vt100+", False), ("VtUtf8", False)):
            marked = ("* " if active else "  ") + uart % terminal
            self.assertIn(marked, first)
        self.assertIn("* Acpi(PNP0A03,", first)

        sock.sendall(b"\r")                 # PcAnsi while Vt100 is active
        self._console_until(
            vm, lambda t: "active with another terminal type" in t)
        sock.sendall(b"\r")                 # any key
        sock.sendall(DOWN * 4 + b"\r")       # the display adapter off
        sock.sendall(DOWN + b"\r")           # Save Settings to NVRAM
        sock.sendall(DOWN + b"\r")           # Exit

        def saved(text):
            drawn = frames(text, MAINT_HEADER, screen)
            return len(drawn) >= 3 and \
                "  Acpi(PNP0A03," in drawn[-1] and \
                "Main Menu. Select an Operation" in text.split(screen)[-1]
        self._console_until(vm, saved)
        vm.shutdown()

        sector = nvram.read_bytes()[PDH_STORE_VARS_OFFSET:
                                    PDH_STORE_VARS_OFFSET + NVRAM_SIZE]
        name = "ConOut".encode("utf-16le") + b"\0\0"
        slot = len(store_slot("", b""))
        stored = None
        for at in range(16, len(sector) - slot + 1, slot):
            if sector[at:at + len(name)] == name and sector[at + slot - 4]:
                length = struct.unpack_from("<Q", sector, at + 1176)[0]
                stored = sector[at + 152:at + 152 + length]
        vt100 = bytes.fromhex("6560a6df19b4d3119a2d0090273fc14d")
        self.assertIsNotNone(stored)
        self.assertEqual(len(stored), 55)
        self.assertEqual(stored[:4], bytes((0x02, 0x01, 12, 0)))
        self.assertEqual(stored[35:51], vt100)
        self.assertEqual(stored[51:], bytes((0x7F, 0xFF, 4, 0)))


if __name__ == "__main__":
    QemuSystemTest.main()
