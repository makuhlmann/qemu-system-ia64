"""Read a FAT volume in a disk image and check its structure."""

# SPDX-License-Identifier: GPL-2.0-or-later

from dataclasses import dataclass, field, replace
from pathlib import Path
import struct

from ia64.media import LFN_POSITIONS

ATTR_LABEL = 0x08
ATTR_DIRECTORY = 0x10
ATTR_LONG_NAME = 0x0F


class FatError(AssertionError):
    pass


@dataclass
class FatEntry:
    short_name: bytes
    long_name: str | None
    attributes: int
    cluster: int
    size: int
    created: tuple[int, int, int]       # date, time, tenths
    accessed: int
    modified: tuple[int, int]           # date, time
    reserved: int
    data: bytes = b""

    @property
    def name(self) -> str:
        if self.long_name is not None:
            return self.long_name
        base = self.short_name[:8].rstrip(b" ").decode("latin-1")
        extension = self.short_name[8:].rstrip(b" ").decode("latin-1")
        return f"{base}.{extension}" if extension else base


@dataclass
class FatVolume:
    """Every file by its path; a structure that is not correct raises."""

    path: Path
    offset: int = 0                     # of the volume, in bytes
    kind: int = 0
    label: str | None = None
    boot_label: bytes = b""
    # What a driver must leave as it is: an FSInfo sector with a wrong
    # signature, tables that are not in use, and long name entries that belong
    # to no file.
    unused: list[bytes] = field(default_factory=list)
    free_clusters: int = 0
    cluster_size: int = 0
    files: dict[str, FatEntry] = field(default_factory=dict)

    def __post_init__(self) -> None:
        self.image = Path(self.path).read_bytes()[self.offset:]
        self._read_geometry()
        self._owner: dict[int, str] = {}
        if self.kind == 32:
            root = b"".join(self._cluster(c) for c in
                            self._chain(self.root_cluster, "/"))
        else:
            root = self.image[self.root_start:self.data_start]
        self._read_directory(root, "", 0)
        self._check_free_space()

    def _read_geometry(self) -> None:
        image = self.image
        sector, spc, reserved, fats, root_entries, small = \
            struct.unpack_from("<HBHBHH", image, 11)
        self.sector_size = sector
        if sector not in (512, 1024, 2048, 4096) or \
                image[510:512] != b"\x55\xaa":
            raise FatError("no FAT boot sector")
        fat_sectors = struct.unpack_from("<H", image, 22)[0] or \
            struct.unpack_from("<I", image, 36)[0]
        sectors = small or struct.unpack_from("<I", image, 32)[0]
        self.cluster_size = spc * sector
        self.root_start = (reserved + fats * fat_sectors) * sector
        self.data_start = self.root_start + root_entries * 32
        self.clusters = (sectors * sector - self.data_start) // \
            self.cluster_size
        self.kind = (12 if self.clusters < 4085 else
                     16 if self.clusters < 65525 else 32)
        self.root_cluster = struct.unpack_from("<I", image, 44)[0]
        at = 71 if self.kind == 32 else 43
        self.boot_label = image[at:at + 11]
        copies = [image[(reserved + i * fat_sectors) * sector:
                        (reserved + (i + 1) * fat_sectors) * sector]
                  for i in range(fats)]
        if self.kind == 32:
            flags = struct.unpack_from("<H", image, 40)[0]
            if flags & 0x80:
                used = copies.pop(flags & 15)
                self.unused += copies
                copies = [used]
            info, backup = struct.unpack_from("<HH", image, 48)
            self.info = image[info * sector:(info + 1) * sector]
            if (self.info[:4], self.info[484:488], self.info[508:512]) != \
                    (b"RRaA", b"rrAa", b"\0\0\x55\xaa"):
                self.unused.append(self.info)
                self.info = None
            if image[:512] != image[backup * sector:backup * sector + 512]:
                raise FatError("the copy of the boot sector differs")
        for copy in copies[1:]:
            if copy != copies[0]:
                raise FatError("the FAT copies differ")
        self.table = [self._table_entry(copies[0], i)
                      for i in range(self.clusters + 2)]

    def _table_entry(self, fat: bytes, cluster: int) -> int:
        if self.kind == 12:
            pair = struct.unpack_from("<H", fat, cluster + cluster // 2)[0]
            return pair >> 4 if cluster & 1 else pair & 0xFFF
        if self.kind == 16:
            return struct.unpack_from("<H", fat, cluster * 2)[0]
        return struct.unpack_from("<I", fat, cluster * 4)[0] & 0x0FFFFFFF

    def _chain(self, cluster: int, name: str) -> list[int]:
        end = {12: 0xFF8, 16: 0xFFF8, 32: 0x0FFFFFF8}[self.kind]
        chain = []
        while cluster < end:
            if not 2 <= cluster < self.clusters + 2:
                raise FatError(f"{name}: cluster {cluster:#x} in the chain")
            if cluster in self._owner:
                raise FatError(f"{name}: shares cluster {cluster:#x} with "
                               f"{self._owner[cluster]}")
            self._owner[cluster] = name
            chain.append(cluster)
            cluster = self.table[cluster]
        return chain

    def _cluster(self, cluster: int) -> bytes:
        at = self.data_start + (cluster - 2) * self.cluster_size
        return self.image[at:at + self.cluster_size]

    def _read_directory(self, raw: bytes, parent: str, cluster: int) -> None:
        long_parts: list[bytes] = []
        names: set[str] = set()
        entries = []
        for at in range(0, len(raw), 32):
            slot = raw[at:at + 32]
            if slot[0] == 0:
                break
            if slot[0] == 0xE5:
                if long_parts:
                    raise FatError(f"{parent}/: long name without an entry")
                continue
            if slot[11] == ATTR_LONG_NAME:
                if slot[12] or slot[0] & 0xA0:
                    self.unused.append(slot)
                else:
                    long_parts.append(slot)
                continue
            entries.append((slot, long_parts))
            long_parts = []
        if long_parts:
            raise FatError(f"{parent}/: long name without an entry")
        dots = [e for e, _ in entries if e[:1] == b"."]
        if parent and [e[:11] for e in dots] != [b".          ",
                                                 b"..         "]:
            raise FatError(f"{parent}/: no '.' and '..'")
        for slot, parts in entries:
            entry = self._entry(slot, parts, parent)
            if entry.attributes & ATTR_LABEL:
                if parent or self.label is not None:
                    raise FatError("more than one volume label")
                self.label = slot[:11].rstrip(b" ").decode("latin-1")
                continue
            if slot[:1] == b".":
                own = slot[1:2] != b"."
                target = cluster if own else self._parent_cluster(parent)
                if entry.cluster != target or not \
                        entry.attributes & ATTR_DIRECTORY:
                    raise FatError(f"{parent}/{entry.name}: cluster "
                                   f"{entry.cluster:#x}, not {target:#x}")
                continue
            for name in {entry.name.upper(),
                         replace(entry, long_name=None).name.upper()}:
                if name in names:
                    raise FatError(f"{parent}/{name}: more than one entry")
                names.add(name)
            self._read_file(entry, f"{parent}/{entry.name}")

    def _parent_cluster(self, parent: str) -> int:
        above = parent.rpartition("/")[0]
        return self.files[above].cluster if above else 0

    def _entry(self, slot: bytes, parts: list[bytes],
               parent: str) -> FatEntry:
        (attributes, reserved, tenths, create_time, create_date, access,
         high, time, date, low, size) = struct.unpack_from("<BBBHHHHHHHI",
                                                           slot, 11)
        long_name = None
        if parts:
            checksum = 0
            for byte in slot[:11]:
                checksum = (((checksum & 1) << 7) + (checksum >> 1) +
                            byte) & 0xFF
            units = []
            for index, part in enumerate(reversed(parts), 1):
                last = index == len(parts)
                if part[0] != index | (0x40 if last else 0) or \
                        part[13] != checksum or part[26:28] != b"\0\0":
                    raise FatError(f"{parent}/: long name entry {part.hex()}")
                units += [struct.unpack_from("<H", part, p)[0]
                          for p in LFN_POSITIONS]
            if 0 in units:
                end = units.index(0)
                if any(u != 0xFFFF for u in units[end + 1:]) or \
                        len(units) - end > 13:
                    raise FatError(f"{parent}/: long name padding")
                units = units[:end]
            long_name = struct.pack(f"<{len(units)}H",
                                    *units).decode("utf-16le")
        cluster = low | (high << 16 if self.kind == 32 else 0)
        return FatEntry(slot[:11], long_name, attributes, cluster, size,
                        (create_date, create_time, tenths), access,
                        (date, time), reserved)

    def _read_file(self, entry: FatEntry, name: str) -> None:
        self.files[name] = entry
        chain = self._chain(entry.cluster, name) if entry.cluster else []
        data = b"".join(self._cluster(c) for c in chain)
        if entry.attributes & ATTR_DIRECTORY:
            if entry.size or not chain:
                raise FatError(f"{name}: directory with size {entry.size} "
                               f"and {len(chain)} clusters")
            self._read_directory(data, name, entry.cluster)
            return
        needed = -(-entry.size // self.cluster_size)
        if len(chain) != needed:
            raise FatError(f"{name}: {len(chain)} clusters for "
                           f"{entry.size} bytes")
        entry.data = data[:entry.size]

    def _check_free_space(self) -> None:
        used = {c for c in range(2, self.clusters + 2) if self.table[c]}
        lost = used - set(self._owner)
        if lost:
            raise FatError(f"{len(lost)} clusters belong to no file")
        self.free_clusters = self.clusters - len(used)
        if self.kind == 32 and self.info is not None:
            count = struct.unpack_from("<I", self.info, 488)[0]
            if count not in (0xFFFFFFFF, self.free_clusters):
                raise FatError(f"FSInfo has {count} free clusters, "
                               f"not {self.free_clusters}")
