#!/usr/bin/env python3
"""IA-64 firmware storage, partition, and optical boot tests."""

# SPDX-License-Identifier: GPL-2.0-or-later

import json
import struct
from pathlib import Path

from qemu_test import QemuSystemTest

from ia64.console import (Ia64FirmwareTest, NVRAM_SIZE, STORE_MAGIC,
                          store_slot)
from ia64.efi_build import app_path
from ia64.media import (ISO_SECTOR_SIZE, file_sha256, make_el_torito_iso,
                        make_fat_disk, make_mbr_cd, make_udf_bridge_iso)


# A CD's MBR partition: a 512-byte logical partition of the 2048-byte media.
MBR_CD_CASES = ("logical-partition-handle", "mbr-partition-number",
                "cd-node-partitions", "block-read-consistency")

COMMON_CASES = {
    "loaded-protocols", "block-media", "media-layout", "bulk-read",
    "block-error-contracts", "disk-read", "simple-filesystem",
    "file-protocol-contracts", "file-open-attributes",
    "reinstall-same-interface", "unicode-collation", "device-path-controller",
}

MEDIA_CASES = {
    "drive-and-partition", "first-disc", "ready-change", "old-id-refused",
    "second-disc", "partition-old-id-refused", "partition-new-id",
    "reset-same-disc", "ready-reset", "reset-new-disc", "third-disc",
    "read-error-keeps-id", "read-after-error", "ready-eject", "ejected",
}


class Ia64Storage(Ia64FirmwareTest):
    def run_scenario(self, name, media, *, optical=False,
                     machine_options="", drive_args=None, ide_mode=None,
                     required_cases=(), machine="ia64-vpc", nvram="none",
                     boot_timeout=1, console_expect=(), console_reject=()):
        media = Path(media)
        before_data = media.read_bytes()
        before = file_sha256(media)
        extra_args = ()
        if ide_mode is not None:
            extra_args = ("-trace", "enable=bmdma_cmd_writeb")
        vm = self.launch_ia64(
            name=name, media=media, optical=optical, machine=machine,
            machine_options=(
                f"firmware-console=serial,nvram={nvram}" +
                ("," + machine_options if machine_options else "")),
            drive_args=drive_args, extra_args=extra_args,
            boot_timeout=boot_timeout)
        required = set(COMMON_CASES)
        required.add("read-only-media" if optical else "write-read-restore")
        required.update(required_cases)
        try:
            self.wait_ia64_suite(vm, "storage", required, timeout=40.0)
        finally:
            try:
                vm.shutdown()
            finally:
                after = file_sha256(media)
                if after != before:
                    # Preserve the scratch fixture even when a failing guest
                    # transfer only completed part of its write.
                    media.write_bytes(before_data)
                self.assertEqual(
                    before, after,
                    f"{name}: media was not restored exactly")
        if console_expect or console_reject:
            console = Path(self.console_log_name).read_text(errors="replace")
            for text in console_expect:
                self.assertIn(text, console)
            for text in console_reject:
                self.assertNotIn(text, console)
        if ide_mode is not None:
            trace = vm.get_log() or ""
            if ide_mode == "dma":
                self.assertIn("bmdma_cmd_writeb val: 0x00000009", trace)
                self.assertIn("bmdma_cmd_writeb val: 0x00000001", trace)
            else:
                self.assertNotIn("bmdma_cmd_writeb", trace)

    def run_scsi_layout(self, layout, *, fat32=False, machine_options=""):
        app = app_path("storage")
        suffix = "-fat32" if fat32 else ""
        media = Path(self.scratch_file(f"scsi-{layout}{suffix}.img"))
        extra_files = (() if layout == "whole" or fat32 else
                       ((b"START   EFI", app_path("start-image-child")),))
        make_fat_disk(media, app, layout=layout, fat32=fat32,
                      extra_boot_files=extra_files)
        required = []
        if layout != "whole":
            required.extend(("logical-partition-handle",
                             "partition-driver-contracts"))
            if not fat32:
                required.append("short-form-hard-drive-path")
            if layout.startswith("mbr"):
                required.append("mbr-partition-number")
        if fat32:
            required.append("fat32-filesystem")
        name = f"scsi-{layout}{suffix}"
        if machine_options:
            name += "-" + machine_options.replace("=", "-")
        self.run_scenario(name, media, machine_options=machine_options,
                          required_cases=required)

    # A hand-attached CMD646 goes to slot 0 of the compatibility bus ("pci").
    # It must name that bus: the zx1 machine has a second PCI root behind
    # Mercury, and without bus= the device lands there, on the slot the
    # graphics adapter holds.  ide=off removes the zx1 board's own CMD649,
    # whose channels would otherwise share the "ide.0" bus name.
    CMD646_DEVICE = "cmd646-ide,id=ide,secondary=1,bus=pci,addr=0"

    def run_ide(self, mode):
        app = app_path("storage")
        media = Path(self.scratch_file(f"ide-{mode}.img"))
        make_fat_disk(media, app)
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", self.CMD646_DEVICE,
            "-device", "ide-hd,drive=testdisk,bus=ide.0,unit=0",
        )
        self.run_scenario(
            f"ide-{mode}", media,
            machine_options=("ide=off,firmware-ide-dma=off"
                             if mode == "pio" else "ide=off"),
            drive_args=drive_args, ide_mode=mode)

    # An empty optical drive at the primary master must not hide a disk or a
    # bootable CD on the secondary channel.
    EMPTY_PRIMARY_CD = ("-drive", "if=ide,index=0,media=cdrom")

    def run_ide_machine(self, *, secondary=False):
        """The ide=on machine option with an auto-attached if=ide disk.

        index 0 lands on the primary master, index 2 on the secondary master,
        exercising both channels of the zx1 board's CMD649.
        """
        app = app_path("storage")
        where = "secondary" if secondary else "primary"
        index = 2 if secondary else 0
        media = Path(self.scratch_file(f"ide-machine-{where}.img"))
        make_fat_disk(media, app)
        drive_args = (
            "-drive", f"file={media},format=raw,if=ide,index={index}",
        ) + (self.EMPTY_PRIMARY_CD if secondary else ())
        self.run_scenario(
            f"ide-machine-{where}", media, machine_options="ide=on",
            drive_args=drive_args)

    def run_ide_optical(self, *, secondary=False, shadow_disk=False,
                        mbr=False):
        """El Torito boot from an IDE ATAPI CD via the ide=on machine option.

        With shadow_disk, a plain data disk sits on the primary master so the
        test also proves a non-bootable disk does not shadow the bootable CD
        elsewhere on the IDE bus (the boot-device selection fix).
        """
        where = "secondary" if secondary else "primary"
        tag = (f"ide-{'mbr-cd' if mbr else 'eltorito'}-{where}" +
               ("-shadowed" if shadow_disk else ""))
        media = Path(self.scratch_file(tag + ".iso"))
        if mbr:
            make_mbr_cd(media, app_path("storage"))
        else:
            make_el_torito_iso(media, app_path("storage"), platform_id=0xEF)
        # CD on the secondary master (index 2) or the primary slave (index 1).
        cd_index = 2 if secondary else 1
        drive_args = [
            "-drive",
            f"file={media},format=raw,if=ide,index={cd_index},"
            "media=cdrom,readonly=on",
        ]
        if shadow_disk:
            disk = Path(self.scratch_file(tag + "-disk.img"))
            make_fat_disk(disk, app_path("storage"))
            drive_args = [
                "-drive", f"file={disk},format=raw,if=ide,index=0",
            ] + drive_args
        elif secondary:
            drive_args.extend(self.EMPTY_PRIMARY_CD)
        self.run_scenario(
            tag, media, optical=True, machine_options="ide=on",
            drive_args=tuple(drive_args),
            required_cases=(MBR_CD_CASES if mbr else ()))

    def run_460gx_ide_optical(self):
        """El Torito boot from an ATAPI CD on the 460gx's 82468GX IDE function
        (00:03.1), secondary master; its device path once named 00:00.0."""
        tag = "460gx-ide-eltorito"
        media = Path(self.scratch_file(tag + ".iso"))
        make_el_torito_iso(media, app_path("storage"), platform_id=0xEF)
        drive_args = (
            "-drive",
            f"file={media},format=raw,if=ide,index=2,media=cdrom,readonly=on",
        )
        self.run_scenario(tag, media, optical=True, machine="460gx",
                          drive_args=drive_args)

    def run_ahci(self, layout):
        app = app_path("storage")
        name = "ahci" if layout == "gpt" else f"ahci-{layout}"
        media = Path(self.scratch_file(name + ".img"))
        required = ("firmware-boot-option",)
        extra_files = ()
        if layout != "whole":
            required += ("logical-partition-handle",
                         "short-form-hard-drive-path",
                         "partition-driver-contracts")
            extra_files = ((b"START   EFI", app_path("start-image-child")),)
        make_fat_disk(media, app, layout=layout, extra_boot_files=extra_files)
        drive_args = (
            "-drive", f"file={media},format=raw,if=ide,index=0",
        )
        self.run_scenario(
            name, media, drive_args=drive_args,
            machine_options="ahci=on,ide=off", required_cases=required)

    def run_empty_cd(self, transport):
        app = app_path("storage")
        media = Path(self.scratch_file(f"{transport}-empty-cd.img"))
        make_fat_disk(media, app)
        drive_args = [
            "-drive", f"file={media},format=raw,if=scsi,index=0",
        ]
        if transport == "scsi":
            # An empty if=scsi CD at ID 1 joins the disk on whichever adapter
            # holds the SCSI seat; the qdev bus name changes with the adapter.
            drive_args.extend((
                "-drive", "if=scsi,index=1,media=cdrom",
            ))
        elif transport == "ahci":
            drive_args.extend((
                "-device", "ide-cd,bus=ide.0,unit=0",
            ))
        elif transport == "ide":
            drive_args.extend((
                "-device", self.CMD646_DEVICE,
                "-device", "ide-cd,bus=ide.0,unit=0",
            ))
        else:
            raise ValueError(f"unknown empty-media transport: {transport}")
        self.run_scenario(
            f"{transport}-empty-cd", media, drive_args=tuple(drive_args),
            machine_options=("ahci=on,ide=off" if transport == "ahci" else
                             "ide=off" if transport == "ide" else ""),
            required_cases=("empty-removable-media",))

    def run_optical(self, name, builder, *, udf=False):
        media = Path(self.scratch_file(name + ".iso"))
        builder(media)
        self.run_scenario(
            name, media, optical=True,
            required_cases=("udf-filesystem",) if udf else ())

    def test_scsi_whole_disk(self):
        self.run_scsi_layout("whole")

    def test_scsi_gpt_esp(self):
        self.run_scsi_layout("gpt")

    def test_scsi_gpt_fat32(self):
        self.run_scsi_layout("gpt", fat32=True)

    def test_scsi_mbr_fat(self):
        self.run_scsi_layout("mbr")

    def test_scsi_mbr_fallback(self):
        self.run_scsi_layout("mbr-fallback")

    def test_scsi_mbr_second_slot(self):
        """The ESP is the MBR's only entry, in the second slot: HD(1,...)."""
        self.run_scsi_layout("mbr-second-slot")

    def test_scsi_mbr_leftovers(self):
        """An empty extended partition and an old GPT signature leave the MBR
        valid, and the volume label "EFI" does not hide the directory."""
        self.run_scsi_layout("mbr-leftovers")

    def test_scsi_lsi53c895a(self):
        """Boot from a disk on the 53C895A, zx1's seat before the 53C1030."""
        self.run_scsi_layout("gpt", machine_options="scsi=lsi53c895a")

    def test_scsi_lsi53c1030_function1(self):
        """Boot from a disk on the 53C1030's second function.

        Function 1 is a controller of its own with its own bus, and the
        boot path has to name it: Pci(1|1) under rope 1's root.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("scsi-mpt-fn1.img"))
        make_fat_disk(media, app)
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=scsi.1,scsi-id=3,drive=testdisk",
        )
        self.run_scenario("scsi-mpt-fn1", media, drive_args=drive_args,
                          required_cases=("scsi-pass-thru-device",))

    def test_scsi_seat_before_added_adapter(self):
        """Boot from the seat's disk while an added QLogic carries a disk too.

        The QLogic is probed before the LSI adapters, but the board's seat
        (the 53C1030) comes first: a blank disk on an adapter added with
        -device must not hide the board's boot disk.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("scsi-seat.img"))
        make_fat_disk(media, app)
        blank = Path(self.scratch_file("scsi-added-blank.img"))
        blank.write_bytes(bytes(16 * 1024 * 1024))
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=scsi.0,drive=testdisk",
            "-device", "isp12160-scsi,id=isp",
            "-drive", f"file={blank},format=raw,if=none,id=blank",
            "-device", "scsi-hd,bus=isp.0,drive=blank",
        )
        self.run_scenario("scsi-seat-first", media, drive_args=drive_args)

    def test_460gx_second_disk(self):
        """Reach a file system on a fixed disk beyond the firmware's disk slot.

        The app boots from a disk on the 460gx's QLogic; an IDE disk carries
        a partitioned FAT volume of its own.  The disk slot takes the SCSI
        disk, so the IDE disk is reachable only through a handle of its own,
        as a boot option for an IDE disk needs it once a SCSI disk is added.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("460gx-second-primary.img"))
        make_fat_disk(media, app)
        second = Path(self.scratch_file("460gx-second-ide.img"))
        make_fat_disk(second, app, layout="mbr")
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=isp12160-scsi.0,scsi-id=0,drive=testdisk",
            "-drive", f"file={second},format=raw,if=ide,index=0",
        )
        self.run_scenario("460gx-second-disk", media, machine="460gx",
                          drive_args=drive_args,
                          required_cases=("second-disk-filesystem",
                                          "second-disk-after-own"))

    def test_460gx_second_disk_whole_fat(self):
        """A further disk with a FAT file system over the whole disk.

        As test_460gx_second_disk, but the IDE disk has no partition table:
        its FAT volume belongs on the disk's own handle.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("460gx-whole-primary.img"))
        make_fat_disk(media, app)
        second = Path(self.scratch_file("460gx-whole-ide.img"))
        make_fat_disk(second, app)
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=isp12160-scsi.0,scsi-id=0,drive=testdisk",
            "-drive", f"file={second},format=raw,if=ide,index=0",
        )
        self.run_scenario("460gx-second-disk-whole", media, machine="460gx",
                          drive_args=drive_args,
                          required_cases=("second-disk-filesystem",
                                          "second-disk-after-own"))

    def test_460gx_further_optical(self):
        """An optical drive beyond the boot drive gets a handle of its own.

        The app boots from a CD on the 460gx's QLogic; a second CD sits in
        the IDE drive.  Only the boot drive held a handle before.
        """
        tag = "460gx-further-optical"
        media = Path(self.scratch_file(tag + ".iso"))
        make_el_torito_iso(media, app_path("storage"), platform_id=0xEF)
        second = Path(self.scratch_file(tag + "-ide.iso"))
        make_el_torito_iso(second, app_path("storage"), platform_id=0xEF)
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=cd,"
                      "media=cdrom,readonly=on",
            "-device", "scsi-cd,bus=isp12160-scsi.0,scsi-id=4,drive=cd",
            "-drive", f"file={second},format=raw,if=ide,index=2,"
                      "media=cdrom,readonly=on",
        )
        self.run_scenario(tag, media, optical=True, machine="460gx",
                          drive_args=drive_args,
                          required_cases=("further-optical-media",))

    def test_460gx_many_further_disks(self):
        """More further disks than the firmware once had records for (8).

        Nine blank disks and a partitioned FAT disk join the boot disk on
        the 460gx's QLogic; the FAT disk, the tenth further disk, must
        still be reachable.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("460gx-many-primary.img"))
        make_fat_disk(media, app)
        last = Path(self.scratch_file("460gx-many-last.img"))
        make_fat_disk(last, app, layout="mbr")
        blank = Path(self.scratch_file("460gx-many-blank.img"))
        blank.write_bytes(bytes(1024 * 1024))
        drive_args = [
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=isp12160-scsi.0,scsi-id=0,drive=testdisk",
        ]
        for target in (1, 2, 3, 4, 5, 6, 8, 9, 10):
            drive_args += [
                "-drive", f"file={blank},format=raw,if=none,id=b{target},"
                          "readonly=on",
                "-device", f"scsi-hd,bus=isp12160-scsi.0,scsi-id={target},"
                           f"drive=b{target}",
            ]
        drive_args += [
            "-drive", f"file={last},format=raw,if=none,id=last",
            "-device", "scsi-hd,bus=isp12160-scsi.0,scsi-id=11,drive=last",
        ]
        self.run_scenario("460gx-many-further-disks", media, machine="460gx",
                          drive_args=tuple(drive_args),
                          required_cases=("second-disk-filesystem",
                                          "second-disk-after-own"))

    def test_460gx_default_boot_further_disk(self):
        """Find the default boot file on a disk beyond the boot slot.

        A blank SCSI disk fills the 460gx's boot slot; the app sits on the
        EFI system partition of an IDE disk.  With no boot option the
        default boot has to search every disk's volumes, not only the boot
        device's.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("460gx-further-ide.img"))
        make_fat_disk(media, app, layout="gpt")
        blank = Path(self.scratch_file("460gx-further-blank.img"))
        blank.write_bytes(bytes(16 * 1024 * 1024))
        drive_args = (
            "-drive", f"file={blank},format=raw,if=none,id=blank",
            "-device", "scsi-hd,bus=isp12160-scsi.0,scsi-id=0,drive=blank",
            "-drive", f"file={media},format=raw,if=ide,index=0",
        )
        self.run_scenario("460gx-default-boot-further-disk", media,
                          machine="460gx", drive_args=drive_args,
                          required_cases=("logical-partition-handle",))

    def test_460gx_second_adapter_disk(self):
        """Reach a disk on an adapter beyond the first one with a device.

        The app boots from a disk on the 460gx's QLogic; an added LSI
        carries a partitioned FAT volume.  The probe has to go on past the
        QLogic so that the LSI's disk becomes a further disk, and each of
        the two adapters has a SCSI Pass Thru that lists its disk.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("460gx-adapter-primary.img"))
        make_fat_disk(media, app)
        second = Path(self.scratch_file("460gx-adapter-lsi.img"))
        make_fat_disk(second, app, layout="mbr")
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=isp12160-scsi.0,scsi-id=0,drive=testdisk",
            "-device", "lsi53c895a,id=lsi",
            "-drive", f"file={second},format=raw,if=none,id=second",
            "-device", "scsi-hd,bus=lsi.0,drive=second",
        )
        self.run_scenario("460gx-second-adapter", media, machine="460gx",
                          drive_args=drive_args,
                          required_cases=("second-disk-filesystem",
                                          "second-disk-after-own",
                                          "scsi-pass-thru-each-adapter"))

    def run_further_adapter_boot(self, name, adapter_args, bus):
        """Boot the app from a disk behind the given further adapter.

        A blank disk fills the boot slot; the app sits on the EFI system
        partition of a disk on ``bus``.  The default boot finds it only
        when the probe takes every adapter of a kind, not the first alone.
        Every disk has SCSI ID 0, so only the adapter tells them apart.
        """
        app = app_path("storage")
        media = Path(self.scratch_file(name + ".img"))
        make_fat_disk(media, app, layout="gpt")
        blank = Path(self.scratch_file(name + "-blank.img"))
        blank.write_bytes(bytes(16 * 1024 * 1024))
        drive_args = adapter_args + (
            "-drive", f"file={blank},format=raw,if=none,id=blank",
            "-device", "scsi-hd,bus=isp12160-scsi.0,scsi-id=0,drive=blank",
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", f"scsi-hd,bus={bus},scsi-id=0,drive=testdisk",
        )
        self.run_scenario(name, media, machine="460gx",
                          drive_args=drive_args,
                          required_cases=("logical-partition-handle",))

    def test_460gx_second_qlogic(self):
        """A second QLogic beside the 460gx's own."""
        self.run_further_adapter_boot(
            "460gx-second-qlogic", ("-device", "isp12160-scsi,id=isp2"),
            "isp2.0")

    def test_460gx_second_lsi(self):
        """The second of two added LSIs."""
        blank = Path(self.scratch_file("460gx-second-lsi-first.img"))
        blank.write_bytes(bytes(16 * 1024 * 1024))
        self.run_further_adapter_boot(
            "460gx-second-lsi", (
                "-device", "lsi53c895a,id=lsi1",
                "-drive", f"file={blank},format=raw,if=none,id=lsi1disk",
                "-device", "scsi-hd,bus=lsi1.0,scsi-id=0,drive=lsi1disk",
                "-device", "lsi53c895a,id=lsi2",
            ), "lsi2.0")

    def test_ahci_second_disk(self):
        """A FAT volume on a second AHCI port after the boot disk's."""
        app = app_path("storage")
        media = Path(self.scratch_file("ahci-second-boot.img"))
        make_fat_disk(media, app, layout="gpt")
        second = Path(self.scratch_file("ahci-second.img"))
        make_fat_disk(second, app, layout="mbr")
        drive_args = (
            "-drive", f"file={media},format=raw,if=ide,index=0",
            "-drive", f"file={second},format=raw,if=none,id=second",
            "-device", "ide-hd,bus=ide.1,drive=second",
        )
        self.run_scenario("ahci-second-disk", media, drive_args=drive_args,
                          machine_options="ahci=on,ide=off",
                          required_cases=("second-disk-filesystem",
                                          "second-disk-after-own"))

    @staticmethod
    def file_device_path(name):
        name = (name + "\0").encode("utf-16le")
        return (struct.pack("<BBH", 4, 4, 4 + len(name)) + name +
                struct.pack("<BBH", 0x7f, 0xff, 4))

    def boot_order_nvram(self, name, file_path):
        """A store whose BootOrder names only Boot0001, with this
        FilePathList."""
        option = (struct.pack("<IH", 1, len(file_path)) +
                  "Test\0".encode("utf-16le") + file_path)
        sector = (struct.pack("<QII", STORE_MAGIC, 1, 2) +
                  store_slot("BootOrder", struct.pack("<H", 0x0001)) +
                  store_slot("Boot0001", option)).ljust(NVRAM_SIZE, b"\0")
        return self.make_nvram(name, sector)

    def stale_boot_order_nvram(self, name):
        """The file of the only boot option is gone."""
        return self.boot_order_nvram(
            name, self.file_device_path("\\EFI\\GONE\\GONE.EFI"))

    def fat_disk_without_boot_file(self, name):
        app = app_path("storage")
        path = Path(self.scratch_file(name))
        make_fat_disk(path, app, layout="gpt")
        image = path.read_bytes()
        self.assertEqual(image.count(b"BOOTIA64EFI"), 1)
        path.write_bytes(image.replace(b"BOOTIA64EFI", b"NOTBOOT EFI"))
        return path

    def test_disk_fallback_searches_further_disks(self):
        """The disk fallback after a failed BootOrder searches every disk.

        BootOrder names only a stale option; the boot device, a blank disk
        at target 0, and the first FAT volume, on target 1, hold no boot
        file; the app sits on target 2.
        """
        media = Path(self.scratch_file("fallback-further.img"))
        make_fat_disk(media, app_path("storage"), layout="gpt")
        blank = Path(self.scratch_file("fallback-blank.img"))
        blank.write_bytes(bytes(16 * 1024 * 1024))
        other = self.fat_disk_without_boot_file("fallback-other.img")
        drive_args = (
            "-drive", f"file={blank},format=raw,if=none,id=blank",
            "-device", "scsi-hd,bus=scsi.0,scsi-id=0,drive=blank",
            "-drive", f"file={other},format=raw,if=none,id=other",
            "-device", "scsi-hd,bus=scsi.0,scsi-id=1,drive=other",
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=scsi.0,scsi-id=2,drive=testdisk",
        )
        self.run_scenario(
            "disk-fallback", media, drive_args=drive_args,
            nvram=self.stale_boot_order_nvram("fallback-nvram.bin"),
            boot_timeout=0, required_cases=("logical-partition-handle",),
            console_expect=("BOOTIA64.EFI loaded from another volume",))

    def test_disk_fallback_after_countdown(self):
        """A BootOrder with only a stale option brings the default media
        boot after the countdown of the menu too."""
        media = Path(self.scratch_file("fallback-countdown.img"))
        make_fat_disk(media, app_path("storage"), layout="gpt")
        self.run_scenario(
            "disk-fallback-countdown", media,
            nvram=self.stale_boot_order_nvram("countdown-nvram.bin"),
            required_cases=("logical-partition-handle",),
            console_expect=("BOOTIA64.EFI loaded",))

    def test_boot_option_with_two_paths(self):
        """The FilePathList of an option can hold more than one path; the
        first one names the image."""
        media = Path(self.scratch_file("two-paths.img"))
        make_fat_disk(media, app_path("storage"), layout="gpt")
        entry = media.read_bytes()[1024:1024 + 128]
        guid = entry[16:32]
        first, last = struct.unpack_from("<QQ", entry, 32)
        paths = (struct.pack("<BBHIQQ16sBB", 4, 1, 42, 1, first,
                             last - first + 1, guid, 2, 2) +
                 self.file_device_path("\\EFI\\BOOT\\BOOTIA64.EFI") +
                 self.file_device_path("\\EFI\\GONE\\GONE.EFI"))
        self.run_scenario(
            "two-paths", media,
            nvram=self.boot_order_nvram("two-paths-nvram.bin", paths),
            required_cases=("logical-partition-handle",),
            console_expect=("trying Boot0000000000000001",),
            console_reject=("Block I/O: BOOTIA64.EFI loaded",))

    def test_disk_fallback_prefers_boot_disk(self):
        """The fallback's own FAT volume stays on the boot disk.

        Both the boot disk and a further disk carry an EFI system
        partition; only the boot disk's holds the boot file.  A further
        disk's EFI system partition must not become the default volume.
        """
        media = Path(self.scratch_file("fallback-boot.img"))
        make_fat_disk(media, app_path("storage"), layout="gpt")
        other = self.fat_disk_without_boot_file("fallback-esp.img")
        drive_args = (
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=scsi.0,scsi-id=0,drive=testdisk",
            "-drive", f"file={other},format=raw,if=none,id=other",
            "-device", "scsi-hd,bus=scsi.0,scsi-id=1,drive=other",
        )
        self.run_scenario(
            "disk-fallback-boot", media, drive_args=drive_args,
            nvram=self.stale_boot_order_nvram("fallback-boot-nvram.bin"),
            boot_timeout=0, required_cases=("logical-partition-handle",),
            console_expect=("Block I/O: BOOTIA64.EFI loaded",),
            console_reject=("loaded from another volume",))

    def test_scsi_lsi_fallback(self):
        """Boot from a disk on an added LSI while the QLogic holds the seat.

        The probe has to fall through to the LSI added with -device rather
        than stopping at the QLogic, which answers but carries no device.
        """
        app = app_path("storage")
        media = Path(self.scratch_file("scsi-lsi.img"))
        make_fat_disk(media, app)
        drive_args = (
            "-device", "lsi53c895a,id=lsi",
            "-drive", f"file={media},format=raw,if=none,id=testdisk",
            "-device", "scsi-hd,bus=lsi.0,drive=testdisk",
        )
        self.run_scenario("scsi-lsi", media, drive_args=drive_args,
                          machine_options="scsi=isp12160")

    def test_cmd646_ide_dma(self):
        self.run_ide("dma")

    def test_cmd646_ide_pio(self):
        self.run_ide("pio")

    def test_ide_machine_option(self):
        self.run_ide_machine()

    def test_ide_machine_secondary_channel(self):
        self.run_ide_machine(secondary=True)

    def test_ide_el_torito_boot(self):
        self.run_ide_optical(shadow_disk=True)

    def test_ide_el_torito_boot_secondary(self):
        self.run_ide_optical(secondary=True)

    def test_460gx_ide_el_torito_boot(self):
        self.run_460gx_ide_optical()

    def test_ahci(self):
        self.run_ahci("gpt")

    def test_ahci_whole_disk(self):
        self.run_ahci("whole")

    def test_scsi_empty_cd(self):
        self.run_empty_cd("scsi")

    def test_ahci_empty_cd(self):
        self.run_empty_cd("ahci")

    def test_ide_empty_cd(self):
        self.run_empty_cd("ide")

    def test_el_torito_efi_platform(self):
        self.run_optical(
            "eltorito-efi",
            lambda path: make_el_torito_iso(
                path, app_path("storage"), platform_id=0xEF))

    def test_el_torito_legacy_platform(self):
        self.run_optical(
            "eltorito-legacy",
            lambda path: make_el_torito_iso(
                path, app_path("storage"), platform_id=0))

    def test_el_torito_entry_past_chain(self):
        """Boot BOOTIA64.EFI whose entry claims more than its FAT chain.

        The image itself lies within the chain, as on the OpenVMS V8.1 DVD.
        """
        self.run_optical(
            "eltorito-overclaim",
            lambda path: make_el_torito_iso(
                path, app_path("storage"), platform_id=0,
                boot_entry_overclaim=1024))

    def test_el_torito_section_entry(self):
        """The EFI image is in a section after the x86 default entry."""
        self.run_optical(
            "eltorito-section",
            lambda path: make_el_torito_iso(
                path, app_path("storage"), section=True))

    def test_mbr_cd(self):
        """A CD with no El Torito whose MBR holds the FAT boot volume."""
        media = Path(self.scratch_file("mbr-cd.iso"))
        make_mbr_cd(media, app_path("storage"))
        self.run_scenario("mbr-cd", media, optical=True,
                          required_cases=MBR_CD_CASES)

    def test_ide_mbr_cd_with_disk(self):
        """The MBR CD boots ahead of a bootable disk on the primary master."""
        self.run_ide_optical(shadow_disk=True, mbr=True)

    def run_media_change(self, name, drive, **launch):
        """Discs of one size change while an app reads the drive."""
        discs = []
        for number in b"123":
            disc = Path(self.scratch_file(f"{name}-{number - 48}.iso"))
            make_mbr_cd(disc, app_path("media"))
            data = bytearray(disc.read_bytes())
            data[-ISO_SECTOR_SIZE] = number
            disc.write_bytes(data)
            discs.append(disc)
        bad_block = len(data) // ISO_SECTOR_SIZE - 3
        damaged = "json:" + json.dumps({
            "driver": "raw",
            "file": {
                "driver": "blkdebug",
                "image": {"driver": "file", "filename": str(discs[2])},
                "inject-error": [{
                    "event": "read_aio", "errno": 5,
                    "sector": bad_block * (ISO_SECTOR_SIZE // 512)}],
            }})
        actions = {
            "ready-change": lambda: vm.cmd(
                "blockdev-change-medium", device="cd0",
                filename=str(discs[1]), format="raw"),
            "ready-reset": lambda: vm.cmd(
                "blockdev-change-medium", device="cd0", filename=damaged),
            "ready-eject": lambda: vm.cmd("eject", device="cd0", force=True),
        }
        vm = self.launch_ia64(
            name=name,
            drive_args=("-drive", f"file={discs[0]},format=raw,{drive},"
                        "id=cd0,media=cdrom,readonly=on"), **launch)

        def respond(case):
            action = actions.pop(case.case_id, None)
            if action is not None:
                action()
                vm.console_socket.sendall(b"x")

        self.wait_ia64_suite(vm, "media", MEDIA_CASES, timeout=40.0,
                             on_case=respond)

    def test_media_change_ide(self):
        self.run_media_change(
            "media-ide", "if=ide,index=0",
            machine_options="firmware-console=serial,nvram=none,ide=on")

    def test_media_change_ahci(self):
        self.run_media_change(
            "media-ahci", "if=ide,index=0",
            machine_options="firmware-console=serial,nvram=none,"
                            "ahci=on,ide=off")

    def test_media_change_mpt(self):
        self.run_media_change(
            "media-mpt", "if=scsi,index=1",
            machine_options="firmware-console=serial,nvram=none")

    def test_media_change_lsi(self):
        self.run_media_change(
            "media-lsi", "if=scsi,index=1",
            machine_options="firmware-console=serial,nvram=none,"
                            "scsi=lsi53c895a")

    def test_media_change_isp12160(self):
        self.run_media_change(
            "media-isp", "if=scsi,index=1", machine="460gx",
            machine_options="firmware-console=serial,nvram=none")

    def test_udf_bridge_filesystem(self):
        self.run_optical(
            "udf-bridge",
            lambda path: make_udf_bridge_iso(path, app_path("storage")),
            udf=True)


if __name__ == "__main__":
    QemuSystemTest.main()
