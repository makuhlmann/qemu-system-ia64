#!/usr/bin/env python3
"""Tests of the FAT driver of the IA-64 firmware, which can write."""

# SPDX-License-Identifier: GPL-2.0-or-later

from dataclasses import replace
from pathlib import Path

from qemu_test import QemuSystemTest

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.fatcheck import FatVolume
from ia64.media import (fat_directory_entry, make_fat32_one_table,
                        make_fat_disk, make_floppy, make_large_sector_disk)


FAT_CASES = {
    "volume", "create", "contents", "size", "names", "extra", "directories",
    "rename", "delete", "attributes", "label", "full", "notification",
}
ARCHIVE = 0x20
HIDDEN_SYSTEM = 0x06


def pattern(size: int) -> bytes:
    return bytes((i * 7 + i // 251) & 0xFF for i in range(size))


class Ia64Fat(Ia64FirmwareTest):
    def run_fat(self, disk: Path, kind: int, offset: int = 0,
                extra: dict | None = None,
                drive_args: tuple[str, ...] | None = None) -> None:
        before = FatVolume(disk, offset)
        self.assertEqual(before.kind, kind)
        vm = self.launch_ia64(
            media=disk, machine_options="firmware-console=serial,nvram=none",
            drive_args=drive_args)
        self.wait_ia64_suite(vm, "fat", FAT_CASES, timeout=60.0)
        vm.shutdown()

        volume = FatVolume(disk, offset)
        self.assertEqual(volume.label, "NEW LABEL")
        self.assertEqual(volume.boot_label, b"NEW LABEL  ")
        self.assertEqual(volume.unused, before.unused)
        files = volume.files
        for name, expected in (extra or {}).items():
            old = before.files.pop(name, None)
            entry = files.pop(name)
            if old is not None:
                self.assertEqual(replace(old, **expected), entry)
            for key, value in expected.items():
                self.assertEqual(getattr(entry, key), value)
        for name, entry in before.files.items():
            self.assertEqual(entry, files.pop(name))
        root = {name[1:]: entry for name, entry in files.items()
                if name.count("/") == 1}
        below = {name: entry for name, entry in files.items()
                 if name.count("/") > 1}

        big = bytearray(pattern(50000))
        big[510:514] = b"over"
        long_names = [f"Long Name {i:02}.text" for i in range(12)]
        contents = {
            "hello.txt": b"hello, world",
            "UPPER.TXT": b"8.3",
            "AbC.TxT": b"case",
            "trimmed": b"",
            "big.bin": bytes(big),
            "hole.bin": bytes(3000) + b"end",
            "size.bin": b"0123" + bytes(8996),
            "empty.bin": b"",
            "a+b;c,d=e[f]": b"+",
            ".profile": b".",
            "x.y.z": b"xyz",
            "n" * 255: b"255",
            "delete me": b"a new file",
            "too much": b"",
            "readonly": b"locked",
            "sub": b"",
        }
        contents |= {name: name.encode() for name in long_names}
        # The short name of another file opens that file.
        contents[long_names[2]] = b"alias" + long_names[2].encode()[5:]
        self.assertEqual(
            {name: entry.data for name, entry in root.items()}, contents)

        names = [f"A long file name {i:02}" for i in range(40)]
        contents = {f"/sub/{name}": name.encode() for name in names}
        contents["/sub/Moved.txt"] = b"Renamed"
        contents["/sub/Moved Tree"] = b""
        contents["/sub/Moved Tree/leaf"] = b"leaf"
        self.assertEqual(
            {name: entry.data for name, entry in below.items()}, contents)

        self.assertIsNone(root["UPPER.TXT"].long_name)
        self.assertEqual(
            {name: root[name].short_name for name in (
                "hello.txt", "AbC.TxT", "Long Name 00.text",
                "Long Name 08.text", "Long Name 11.text", "a+b;c,d=e[f]",
                ".profile", "x.y.z")},
            {
                "hello.txt": b"HELLO   TXT",
                "AbC.TxT": b"ABC     TXT",
                "Long Name 00.text": b"LONGNA~1TEX",
                "Long Name 08.text": b"LONGNA~9TEX",
                "Long Name 11.text": b"LONGN~12TEX",
                "a+b;c,d=e[f]": b"A_B_C_~1   ",
                ".profile": b"PROFIL~1   ",
                "x.y.z": b"XY~1    Z  ",
            })

        self.assertEqual(root["hello.txt"].attributes, ARCHIVE)
        locked = root["readonly"]
        self.assertEqual(locked.attributes, HIDDEN_SYSTEM)
        date = (2003 - 1980) << 9 | 4 << 5 | 25
        time = 13 << 11 | 14 << 5 | 14 // 2
        self.assertEqual(locked.created, (date, time, 100))
        self.assertEqual(locked.modified, (date, time))
        self.assertGreater(locked.accessed, date)

    def test_fat12(self):
        disk = Path(self.scratch_file("fat12.img"))
        make_floppy(disk, app_path("fat"))
        self.run_fat(disk, 12)

    def test_fat16_partition(self):
        disk = Path(self.scratch_file("fat16.img"))
        make_fat_disk(disk, app_path("fat"), layout="gpt")
        self.run_fat(disk, 16, 63 * 512)

    def test_fat32(self):
        disk = Path(self.scratch_file("fat32.img"))
        make_fat_disk(disk, app_path("fat"), fat32=True)
        self.run_fat(disk, 32)

    def test_fat32_one_table(self):
        disk = Path(self.scratch_file("fat32.img"))
        make_fat32_one_table(disk, app_path("fat"))
        self.run_fat(disk, 32)

    def test_large_sectors(self):
        """Sectors of 4096 bytes, and names with up to 9999 in use."""
        disk = Path(self.scratch_file("fat16.img"))
        numbers = (str(i).encode() for i in range(1, 10000))
        make_large_sector_disk(disk, app_path("fat"), (
            fat_directory_entry(b"ORDINAL    ", long_name="Wrong ordinal",
                                ordinal_bits=0x20),
            fat_directory_entry(b"TYPE       ", long_name="Another type",
                                kind=1),
            fat_directory_entry(b"RESERVED   ", 0xE0),
            *(fat_directory_entry(
                b"NUMBER"[:7 - len(number)] + b"~" + number + b"   ")
              for number in numbers)))
        self.run_fat(
            disk, 16,
            extra={
                "/EXTRA/RESERVED": {"attributes": 0xC2},
                "/EXTRA/Number of a file": {
                    "short_name": b"NU~10000   ", "data": b"10000"},
            },
            drive_args=(
                "-drive", f"if=none,id=disk,format=raw,file={disk}",
                "-device", "scsi-hd,drive=disk,logical_block_size=4096,"
                           "physical_block_size=4096"))


if __name__ == "__main__":
    QemuSystemTest.main()
