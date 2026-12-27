#!/usr/bin/env python3
"""Guest-visible EFI, ACPI, SAL, and SMBIOS table validation."""

# SPDX-License-Identifier: GPL-2.0-or-later

import re
import struct
from pathlib import Path

from qemu_test import QemuSystemTest, wait_for_console_pattern

from ia64.console import Ia64FirmwareTest
from ia64.efi_build import app_path
from ia64.media import make_fat_disk


TABLE_CASES = {
    "configuration-tables", "acpi-root-tables", "acpi-table-bounds",
    "acpi-fadt-links-gas", "acpi-topology", "acpi-spmi", "acpi-ipmi-device",
    "acpi-cpep",
    "acpi-no-mcfg",
    "acpi-console-tables", "acpi-aml-crs", "acpi-pci-routing",
    "platform-memory-descriptors", "pci-root-resources",
    "debug-image-info", "sal-smbios-tables", "sal-system-table",
    "sal-translation-register",
}


def sdt_at(data: bytes, base: int, address: int):
    """The checksummed table at address in a RAM dump that starts at base."""
    offset = address - base
    if offset < 0 or offset + 36 > len(data):
        return None
    length = struct.unpack_from("<I", data, offset + 4)[0]
    body = data[offset:offset + length]
    if len(body) != length or sum(body) & 0xff:
        return None
    return body


def xsdt_tables(data: bytes, base: int):
    """The tables the XSDT lists, from a RAM dump that starts at base."""
    def table(address):
        return sdt_at(data, base, address)

    offset = data.find(b"RSD PTR ")
    while offset >= 0:
        rsdp = data[offset:offset + 36]
        if (len(rsdp) == 36 and rsdp[15] >= 2 and sum(rsdp[:20]) & 0xff == 0
                and sum(rsdp) & 0xff == 0):
            xsdt = table(struct.unpack_from("<Q", rsdp, 24)[0])
            if xsdt is not None and xsdt[:4] == b"XSDT":
                tables = {}
                for entry in range(36, len(xsdt) - 7, 8):
                    body = table(struct.unpack_from("<Q", xsdt, entry)[0])
                    if body is not None:
                        tables[body[:4]] = body
                return tables
        offset = data.find(b"RSD PTR ", offset + 8)
    return {}


def aml_buffers(aml: bytes, name: bytes):
    """The contents of every Name (name, Buffer ()) in an AML stream."""
    pattern = b"\x08" + name + b"\x11"
    buffers = []
    offset = aml.find(pattern)
    while offset >= 0:
        cursor = offset + len(pattern)
        cursor += 1 + (aml[cursor] >> 6)
        prefix = aml[cursor]
        if prefix == 0x0a:
            size, cursor = aml[cursor + 1], cursor + 2
        elif prefix == 0x0b:
            size, cursor = struct.unpack_from("<H", aml, cursor + 1)[0], cursor + 3
        else:
            size, cursor = struct.unpack_from("<I", aml, cursor + 1)[0], cursor + 5
        buffers.append(aml[cursor:cursor + size])
        offset = aml.find(pattern, cursor)
    return buffers


def address_descriptors(resources: bytes):
    """(tag, resource type, type-specific flags, translation offset) of each
    Word (88h), DWord (87h) and QWord (8Ah) address space descriptor."""
    descriptors = []
    offset = 0
    while offset < len(resources):
        tag = resources[offset]
        if tag & 0x80 == 0:
            if tag >> 3 == 0x0f:
                break
            offset += 1 + (tag & 7)
            continue
        length = struct.unpack_from("<H", resources, offset + 1)[0]
        width = {0x88: 2, 0x87: 4, 0x8a: 8}.get(tag)
        if width is not None:
            body = resources[offset:offset + 3 + length]
            translation = int.from_bytes(
                body[6 + 3 * width:6 + 4 * width], "little")
            descriptors.append((tag, body[3], body[5], translation))
        offset += 3 + length
    return descriptors


def madt_overrides(madt: bytes):
    """(ISA IRQ, global interrupt, MPS INTI flags) of each interrupt source
    override."""
    overrides = []
    offset = 44
    while offset + 2 <= len(madt):
        kind, length = madt[offset], madt[offset + 1]
        if length < 2:
            break
        if kind == 2:
            overrides.append((madt[offset + 3],
                              *struct.unpack_from("<IH", madt, offset + 4)))
        offset += length
    return overrides


class SmbiosStructure:
    def __init__(self, formatted: bytes, strings):
        self.kind, self.length, self.handle = struct.unpack_from(
            "<BBH", formatted)
        self.formatted = formatted
        self.strings = strings

    def get(self, form: str, offset: int):
        return struct.unpack_from("<" + form, self.formatted, offset)[0]

    def string(self, offset: int):
        number = self.formatted[offset]
        return self.strings[number - 1] if number else None


def smbios_table(data: bytes, base: int):
    """The 32-bit entry point and the structures behind it, from a RAM dump
    that starts at base (DSP0134 5.2.1, 6.1)."""
    offset = data.find(b"_SM_")
    while offset >= 0:
        entry = data[offset:offset + 31]
        if len(entry) == 31 and entry[5] == 31 and sum(entry) & 0xff == 0 \
                and entry[16:21] == b"_DMI_" and sum(entry[16:]) & 0xff == 0:
            break
        offset = data.find(b"_SM_", offset + 16)
    else:
        return None, []
    length, address = struct.unpack_from("<HI", entry, 22)
    table = data[address - base:address - base + length]
    structures = []
    cursor = 0
    while cursor < length:
        end = cursor + table[cursor + 1]
        stop = table.index(b"\0\0", end)
        structures.append(SmbiosStructure(
            table[cursor:end],
            table[end:stop].split(b"\0") if stop > end else []))
        cursor = stop + 2
    return entry, structures


def sal_memory_descriptors(data: bytes):
    """The SST's type 1 entries in a RAM dump, as tuples of (NeedVaReg,
    current attribute, access rights, supported attributes, memory type,
    usage, address, pages)."""
    sizes = {0: 48, 1: 32, 2: 16, 3: 32, 4: 16, 5: 16}
    offset = data.find(b"SST_")
    while offset >= 0:
        length, _, count = struct.unpack_from("<IHH", data, offset + 4)
        body = data[offset:offset + length]
        if 96 <= length <= 4096 and len(body) == length and \
                sum(body) & 0xff == 0:
            descriptors = []
            entry = 96
            for _ in range(count):
                if entry >= length or body[entry] not in sizes:
                    break
                if body[entry] == 1:
                    descriptors.append(
                        struct.unpack_from("<xBBBBxBBQI", body, entry))
                entry += sizes[body[entry]]
            if entry == length:
                return descriptors
        offset = data.find(b"SST_", offset + 4)
    return None


def madt_iosapics(madt: bytes):
    """(id, global interrupt base, address) of each I/O SAPIC entry."""
    iosapics = []
    offset = 44
    while offset + 2 <= len(madt):
        kind, length = madt[offset], madt[offset + 1]
        if length < 2:
            break
        if kind == 6:
            iosapics.append((madt[offset + 2],
                             *struct.unpack_from("<IQ", madt, offset + 4)))
        offset += length
    return iosapics


def enabled_madt_lsapic_ids(madt: bytes):
    ids = []
    offset = 44
    while offset + 2 <= len(madt):
        kind, length = madt[offset], madt[offset + 1]
        if length < 2:
            break
        if kind == 7 and struct.unpack_from("<I", madt, offset + 8)[0] & 1:
            ids.append((madt[offset + 3], madt[offset + 4]))
        offset += length
    return ids


class Ia64PlatformTables(Ia64FirmwareTest):
    def test_runtime_tables(self):
        disk = Path(self.scratch_file("tables.img"))
        debug_log = self.scratch_file("debugcon.log")
        nvram = self.make_nvram()
        make_fat_disk(disk, app_path("tables"))
        # The default machine (ia64-vpc == zx1, the PCI-X riser) with the
        # nested HWP0001 IOC DSDT: this validates the table set against the
        # zx1 profile.
        vm = self.launch_ia64(
            media=disk, smp=4,
            machine_options=f"firmware-console=serial,nvram={nvram}",
            extra_args=("-debug-port", f"file:{debug_log}"))
        result = self.wait_ia64_suite(
            vm, "tables", TABLE_CASES, timeout=35.0)
        self.assertSetEqual(set(result.cases), TABLE_CASES)

    def run_agp_tables(self, name: str, vga: str):
        disk = Path(self.scratch_file(f"tables-{name}.img"))
        debug_log = self.scratch_file(f"debugcon-{name}.log")
        nvram = self.make_nvram()
        make_fat_disk(disk, app_path("tables"))
        vm = self.launch_ia64(
            media=disk, smp=4,
            machine_options=(f"backplane=agp,vga={vga},"
                             f"firmware-console=serial,nvram={nvram}"),
            extra_args=("-debug-port", f"file:{debug_log}"))
        result = self.wait_ia64_suite(
            vm, "tables", TABLE_CASES, timeout=35.0)
        self.assertSetEqual(set(result.cases), TABLE_CASES)

    def test_runtime_tables_agp_slot2(self):
        # The PCI/AGP riser with a PCI display adapter: it sits in slot 2,
        # behind rope 3's root, and the console tables follow it.
        self.run_agp_tables("agp-slot2", "mach64")

    def test_runtime_tables_agp(self):
        # The PCI/AGP riser with an AGP display adapter in the AGP slot.
        self.run_agp_tables("agp", "rage128gl")

    def test_460gx_processor_ids(self):
        # The SDV's two sockets answer to ids 0 and 3: PAL hands SAL that id
        # in GR33, the firmware makes it the LID, and the MADT must publish
        # the LIDs the processors checked in with, or an OS sends its
        # wake-up IPI to a processor that does not exist.
        self.check_460gx_processor_ids()

    def test_460gx_processor_ids_round_robin(self):
        # One host thread runs both vCPUs in turn.  The firmware waits 20 ms
        # for the application processors to check in, spinning on hint
        # @pause; a pause that did not yield let the boot processor use the
        # whole wait before processor 3 ran again, so the tables showed one
        # processor and Windows never started the other.  Whether a boot
        # lost the processor depended on the round-robin kick timer (7 of 10
        # boots did), so check three boots.
        self.check_460gx_processor_ids("-accel", "tcg,thread=single",
                                       boots=3)

    def test_zx1_processor_ids(self):
        # The rx2600's two processors have the geographic ids 0 and 6 and
        # the LIDs 0 and 1 (capture 2026-10-10, CPU-18; its MADT, ACPI-6):
        # the firmware must not take the geographic id for the LID there.
        # Eight processors check that no two get the same LID.
        for smp in (2, 8):
            tables = self.zx1_tables(smp)
            self.assertEqual(enabled_madt_lsapic_ids(tables[b"APIC"]),
                             [(i, 0) for i in range(smp)], f"-smp {smp}")

    def zx1_tables(self, smp: int):
        vm = self.launch_ia64(
            name=f"smp{smp}", machine="zx1", smp=smp, memory="1G",
            machine_options="firmware-console=serial,nvram=none")
        dump = Path(self.scratch_file(f"zx1-smp{smp}.bin"))
        wait_for_console_pattern(self, "ACPI Table Checks:", vm=vm)
        vm.cmd("pmemsave", val=0x3c000000, size=0x4000000,
               filename=str(dump))
        vm.shutdown()
        return xsdt_tables(dump.read_bytes(), 0x3c000000)

    def ram_top_sal_descriptors(self, machine: str):
        vm = self.launch_ia64(
            machine=machine, memory="1G",
            machine_options="firmware-console=serial,nvram=none")
        dump = Path(self.scratch_file(f"sst-{machine}.bin"))
        wait_for_console_pattern(self, "ACPI Table Checks:", vm=vm)
        vm.cmd("pmemsave", val=0x3c000000, size=0x4000000,
               filename=str(dump))
        vm.shutdown()
        descriptors = sal_memory_descriptors(dump.read_bytes())
        self.assertIsNotNone(descriptors, "no valid SAL system table")
        # The four the Windows HAL picks by usage: PAL code, SAL code, SAL
        # data and firmware code, the last of their kinds.
        self.assertEqual([(d[4], d[5]) for d in descriptors[-4:]],
                         [(0, 1), (0, 4), (0, 5), (4, 0)])
        return descriptors

    def test_460gx_sal_memory_descriptors(self):
        # SAL 245359-001 3.2.7.2: the memory descriptors cover the whole
        # address space, as the i2000's SAL 3.0 does.  AIX 5L sizes memory
        # from the REGULAR ones and finds the IPI block and the port window
        # here.
        descriptors = self.ram_top_sal_descriptors("460gx")
        platform, hal = descriptors[:-4], descriptors[-4:]
        ranges = [(d[6], d[6] + d[7] * 4096) for d in platform]
        # The PAL buffer and the firmware image are the HAL's.
        ranges += [(d[6], d[6] + d[7] * 4096) for d in (hal[0], hal[3])]
        cursor = 0
        for start, end in sorted(ranges):
            self.assertEqual(start, cursor, f"gap or overlap at {start:#x}")
            cursor = end
        self.assertEqual(cursor, 1 << 44)
        kinds = [(d[4], d[6], d[7]) for d in platform]
        self.assertIn((2, 0xfee00000, 0x200), kinds)
        self.assertIn((3, 0xffffc000000, 0x4000), kinds)
        regular = sum(d[7] for d in platform if d[4] == 0)
        regular += sum(d[7] for d in hal[:3])
        self.assertGreater(regular * 4096, (1 << 30) - (8 << 20))
        self.assertLessEqual(regular * 4096, 1 << 30)

    def acpi_tables(self, machine: str):
        """The XSDT's tables and the DSDT behind the FADT's X_DSDT."""
        name = "acpi-" + re.sub(r"\W", "-", machine)
        vm = self.launch_ia64(
            name=name, machine=machine, memory="1G",
            machine_options="firmware-console=serial,nvram=none")
        dump = Path(self.scratch_file(f"{name}.bin"))
        wait_for_console_pattern(
            self, "ACPI Table Checks:    checksums verified", vm=vm)
        vm.cmd("pmemsave", val=0x3c000000, size=0x4000000,
               filename=str(dump))
        vm.shutdown()
        data = dump.read_bytes()
        tables = xsdt_tables(data, 0x3c000000)
        dsdt = sdt_at(data, 0x3c000000,
                      struct.unpack_from("<Q", tables[b"FACP"], 140)[0])
        self.assertIsNotNone(dsdt, "no valid DSDT behind X_DSDT")
        return tables, dsdt

    def test_acpi_2_0_rules_460gx(self):
        self.check_acpi_2_0_rules("460gx")

    def test_acpi_2_0_rules_zx1(self):
        self.check_acpi_2_0_rules("zx1")

    def test_acpi_2_0_rules_zx1_agp(self):
        self.check_acpi_2_0_rules("zx1,backplane=agp")

    def check_acpi_2_0_rules(self, machine: str):
        """What ACPI 2.0 (July 2000) asks of the tables and the namespace."""
        tables, dsdt = self.acpi_tables(machine)
        # Table 5-14.
        self.assertEqual(tables[b"APIC"][8], 1)
        # 5.2.10.8: an identity-mapped input "with a non-standard polarity"
        # needs an override too.  The IFB's SCI is active high, level.
        self.assertEqual(madt_overrides(tables[b"APIC"]),
                         [(9, 9, 0x000d)] if machine == "460gx" else [])
        for aml in (dsdt[36:], tables[b"SSDT"][36:]):
            # 5.3: no name with a leading '_' that the specification does
            # not define.
            names = set(re.findall(rb"_[A-Z][A-Z0-9_]{2}", aml))
            names |= set(re.findall(rb"_S5_", aml))
            self.assertLessEqual(names, {
                b"_ADR", b"_BBN", b"_CID", b"_CRS", b"_HID", b"_PRT",
                b"_S5_", b"_SB_", b"_SEG", b"_STA", b"_UID"})
            # 6.1.2: a compatible ID is an EISA ID or a "PCI\\" string.
            self.assertNotIn(b"_CID\x0dPNP", aml)
        # Table 6-28 _MEM: no bus window is cacheable; the EFI map gives the
        # VGA window as uncached.
        crs = [c for name in (b"_CRS", b"CRSV", b"CRSN")
               for c in aml_buffers(dsdt[36:], name)]
        memory = [d for c in crs for d in address_descriptors(c) if d[1] == 0]
        self.assertGreater(len(memory), 5)
        self.assertEqual([d[2] & 6 for d in memory], [0] * len(memory))

    def test_460gx_i2000_acpi_forms(self):
        # The i2000's DSDT forms: the four PCI roots with an EISA ID _HID and
        # no QWord window, the I/O ones untranslated, and EISA ID _HIDs on
        # the serial ports too.  With a string _HID AIX 5L walks no PCI bus
        # (roots) or never sets up the keyboard (serial ports); with a QWord
        # window it assigns no BAR.
        tables, dsdt = self.acpi_tables("460gx")
        aml = dsdt[36:]
        self.assertEqual(aml.count(b"\x08_HID\x0c\x41\xd0\x0a\x03"), 4)
        self.assertNotIn(b"\x08_HID\x0dPNP0A03", aml)
        buffers = aml_buffers(aml, b"_CRS")
        self.assertEqual(len(buffers), 4)
        windows = [d for crs in buffers for d in address_descriptors(crs)]
        self.assertNotIn(0x8a, [d[0] for d in windows])
        io = [(flags & 0x30, translation)
              for _, kind, flags, translation in windows if kind == 1]
        self.assertEqual(io, [(0, 0)] * 8)
        self.assertEqual(len([d for d in windows if d[1] == 0]), 6)
        ssdt = tables[b"SSDT"][36:]
        self.assertEqual(ssdt.count(b"\x08_HID\x0c\x41\xd0\x05\x01"), 2)
        self.assertNotIn(b"\x08_HID\x0d", ssdt)

    def smbios_structures(self, name: str, machine: str, smp: int,
                          memory: str):
        """The SMBIOS structures by type, after the checks that DSP0134
        3.3.0 Annex A makes on every table."""
        vm = self.launch_ia64(
            name=name, machine=machine, smp=smp, memory=memory,
            machine_options="firmware-console=serial,nvram=none")
        dump = Path(self.scratch_file(f"{name}.bin"))
        wait_for_console_pattern(
            self, "SMBIOS Table Checks:  entry point verified", vm=vm)
        vm.cmd("pmemsave", val=0x3c000000, size=0x4000000,
               filename=str(dump))
        vm.shutdown()
        entry, structures = smbios_table(dump.read_bytes(), 0x3c000000)
        self.assertIsNotNone(entry, "no SMBIOS entry point")
        self.assertEqual(struct.unpack_from("<H", entry, 28)[0],
                         len(structures))
        handles = [s.handle for s in structures]
        self.assertEqual(len(set(handles)), len(handles))
        self.assertEqual(structures[-1].kind, 127)
        kinds = {}
        for structure in structures:
            kinds.setdefault(structure.kind, []).append(structure)
        for kind in (0, 1, 16, 32, 127):
            self.assertEqual(len(kinds[kind]), 1, f"type {kind}")

        bios = kinds[0][0]
        self.assertEqual(bios.get("I", 0x0a) & 0x0f, 0)
        self.assertNotEqual(bios.get("I", 0x0a) >> 4, 0)
        self.assertRegex(bios.string(8), rb"^\d\d/\d\d/\d{4}$")
        # The firmware publishes ACPI tables; it is not UEFI.
        self.assertEqual(bios.formatted[0x12] & 1, 1)
        self.assertEqual(bios.formatted[0x13] & 8, 0)

        for cpu in kinds[4]:
            self.assertTrue(cpu.string(4))
            self.assertEqual(cpu.formatted[5], 3)
            self.assertNotEqual(cpu.get("H", 0x14), 0)
            self.assertNotIn(cpu.formatted[0x19], (0, 2))
            for cache in (0x1a, 0x1c, 0x1e):
                self.assertEqual(cpu.get("H", cache), 0xffff)
            if cpu.formatted[0x18] & 0x40:
                self.assertTrue(cpu.string(7))
                self.assertNotIn(cpu.formatted[6], (0, 2))
                self.assertNotEqual(cpu.get("H", 0x16), 0)
                self.assertNotEqual(cpu.formatted[0x18] & 7, 0)

        array = kinds[16][0]
        self.assertEqual(array.formatted[5], 3)
        for field in (4, 6):
            self.assertNotIn(array.formatted[field], (0, 2))
        self.assertEqual(array.get("H", 0x0d), len(kinds[17]))
        self.assertEqual(len({d.string(0x10) for d in kinds[17]}),
                         len(kinds[17]))
        ram = self.dimm_mb(kinds)
        for device, size in zip(kinds[17], ram):
            self.assertEqual(device.get("H", 4), array.handle)
            self.assertNotIn(device.formatted[0x0e], (0, 2))
            self.assertNotEqual(device.formatted[0x0f], 0xff)
            self.assertEqual(
                (device.get("H", 8), device.get("H", 0x0a)),
                (72, 64) if size else (0, 0))
        self.assertGreaterEqual(array.get("I", 7), sum(ram) << 10)

        mapped = 0
        last = -1
        for area in kinds[19]:
            start, end = area.get("I", 4), area.get("I", 8)
            self.assertGreater(start, last)
            self.assertGreater(end, start)
            self.assertEqual(area.get("H", 0x0c), array.handle)
            self.assertNotEqual(area.formatted[0x0e], 0)
            mapped += end + 1 - start
            last = end
        self.assertEqual(mapped, sum(ram) << 10)
        self.assertEqual(sum(ram), int(memory[:-1]) *
                         {"G": 1024, "M": 1}[memory[-1]])
        return kinds

    @staticmethod
    def dimm_mb(kinds):
        return [device.get("H", 0x0c) for device in kinds[17]]

    def test_smbios_460gx(self):
        """The i2000: two sockets, sixteen sites in groups of four."""
        kinds = self.smbios_structures("smbios-460gx", "460gx", 1, "1G")
        self.assertEqual(kinds[0][0].formatted[9], 0x3f)
        # Itanium, 133 MHz bus, 800 MHz; the second socket is empty.
        self.assertEqual(
            [(c.formatted[6], c.get("H", 0x12), c.get("H", 0x14),
              c.get("H", 0x16), c.formatted[0x18]) for c in kinds[4]],
            [(0x82, 133, 800, 800, 0x41), (0x02, 133, 800, 0, 0x00)])
        # What CPUID gives the IA-32 instruction set.
        self.assertEqual(kinds[4][0].get("Q", 8), 0x4383fbbf00000708)
        array = kinds[16][0]
        self.assertEqual((array.formatted[4], array.formatted[6],
                          array.get("I", 7)), (9, 5, 16 << 20))
        self.assertEqual(self.dimm_mb(kinds), [256] * 4 + [0] * 12)
        self.assertEqual([d.formatted[0x0f] for d in kinds[17]],
                         [1] * 4 + [2] * 4 + [3] * 4 + [4] * 4)
        self.assertEqual(kinds[17][8].string(0x10), b"Card B DIMM 1")
        self.assertEqual({d.formatted[0x12] for d in kinds[17]}, {0x0f})

    def test_smbios_zx1(self):
        """The rx2600: two sockets, twelve slots in pairs."""
        kinds = self.smbios_structures("smbios-zx1", "zx1", 2, "3G")
        self.assertEqual(kinds[0][0].formatted[9], 0x7f)
        # Itanium 2, 200 MHz bus, 1.3 GHz; the ID is CR.LID.
        self.assertEqual(
            [(c.formatted[6], c.get("H", 0x12), c.get("H", 0x14),
              c.get("H", 0x16), c.formatted[0x18], c.get("Q", 8))
             for c in kinds[4]],
            [(0xb8, 200, 1300, 1300, 0x41, 0),
             (0xb8, 200, 1300, 1300, 0x41, 0x01000000)])
        array = kinds[16][0]
        self.assertEqual((array.formatted[4], array.formatted[6],
                          array.get("I", 7)), (3, 6, 24 << 20))
        self.assertEqual(self.dimm_mb(kinds),
                         [1024, 1024, 512, 512] + [0] * 8)
        self.assertEqual([d.string(0x10) for d in kinds[17]],
                         [b"DIMM %d%c" % (n // 2, 65 + n % 2)
                          for n in range(12)])
        self.assertEqual({d.formatted[0x12] for d in kinds[17]}, {0x12})

    def test_smbios_zx1_odd_ram(self):
        """RAM that no module set makes up is described all the same."""
        kinds = self.smbios_structures("smbios-odd", "zx1,backplane=agp", 1,
                                       "1001M")
        self.assertEqual(self.dimm_mb(kinds),
                         [256, 256, 244, 245] + [0] * 8)
        # AGP is supported where the riser has the port.
        self.assertEqual(kinds[0][0].formatted[0x12] & 4, 4)

    def test_zx1_isa_iosapic_with_i8042(self):
        # The rx2600 has no ISA (capture ACPI-5, ACPI-7; the tables app
        # checks that default).  i8042=on adds a PS/2 controller and the
        # stand-in I/O SAPIC for its ISA inputs, and Linux routes those only
        # with PCAT_COMPAT.
        vm = self.launch_ia64(
            memory="1G",
            machine_options="i8042=on,firmware-console=serial,nvram=none")
        dump = Path(self.scratch_file("madt-zx1-i8042.bin"))
        wait_for_console_pattern(
            self, "ACPI Table Checks:    checksums verified", vm=vm)
        vm.cmd("pmemsave", val=0x3c000000, size=0x4000000,
               filename=str(dump))
        vm.shutdown()
        madt = xsdt_tables(dump.read_bytes(), 0x3c000000)[b"APIC"]
        self.assertEqual(struct.unpack_from("<I", madt, 40)[0], 1)
        self.assertEqual(madt_iosapics(madt), [
            (8, 0, 0xfec00000), (0, 16, 0xfed20800), (1, 27, 0xfed22800),
            (2, 38, 0xfed24800), (3, 49, 0xfed26800), (4, 60, 0xfed28800),
            (6, 71, 0xfed2c800)])

    def check_460gx_processor_ids(self, *extra_args, boots=1):
        vm = self.launch_ia64(
            machine="460gx", smp=2, memory="1G",
            machine_options="firmware-console=serial,nvram=none",
            extra_args=extra_args)
        dump = Path(self.scratch_file("ram-top.bin"))
        for boot in range(boots):
            if boot:
                vm.cmd("system_reset")
            wait_for_console_pattern(self, "ACPI Table Checks:", vm=vm)
            vm.cmd("pmemsave", val=0x3c000000, size=0x4000000,
                   filename=str(dump))
            tables = xsdt_tables(dump.read_bytes(), 0x3c000000)
            # The i2000's XSDT: its firmware's table catalog (bios130.BIN
            # file offset 0x100430) and the XSDT it builds on the model.
            self.assertEqual(list(tables), [b"FACP", b"APIC", b"SSDT"],
                             f"boot {boot + 1}")
            self.assertEqual(enabled_madt_lsapic_ids(tables[b"APIC"]),
                             [(0, 0), (3, 0)], f"boot {boot + 1}")


if __name__ == "__main__":
    QemuSystemTest.main()
