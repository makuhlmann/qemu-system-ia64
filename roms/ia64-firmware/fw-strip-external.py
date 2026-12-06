#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Remove the External declarations that iasl compiles into an AML table.

iasl emits each External() as ExternalOp (15h, ACPI 6.0) inside a leading
If (Zero) block.  Our tables stand for the i2000's and the zx1's ACPI 2.0
tables, which have no such opcode, and ACPI CA of that era stops on it
(AE_BAD_CHARACTER in Linux 2.6.8, a failed namespace load in AIX 5L).  The
block never runs, so removing it changes nothing an interpreter evaluates.

Usage: fw-strip-external.py TABLE.aml SOURCE.asl

The table is rewritten in place with its length and checksum fixed.  The
script fails unless the table holds exactly one such block with one
ExternalOp for each External() in the source, or neither.
"""

import re
import struct
import sys

HEADER = 36
IF_OP, ZERO_OP, EXTERNAL_OP = 0xA0, 0x00, 0x15


def fail(message):
    sys.exit(f"fw-strip-external: {sys.argv[1]}: {message}")


def pkg_length(data, at):
    """ACPI 6.0 sec 20.2.4 PkgLength: (value, bytes used)."""
    lead = data[at]
    follow = lead >> 6
    if follow == 0:
        return lead & 0x3F, 1
    value = lead & 0x0F
    for i in range(follow):
        value |= data[at + 1 + i] << (4 + 8 * i)
    return value, follow + 1


def name_string_end(data, at):
    """End offset of the NameString at `at` (ACPI 6.0 sec 20.2.2)."""
    if data[at] == 0x5C:
        at += 1
    else:
        while data[at] == 0x5E:
            at += 1
    if data[at] == 0x00:
        return at + 1
    if data[at] == 0x2E:
        return at + 1 + 8
    if data[at] == 0x2F:
        return at + 2 + 4 * data[at + 1]
    return at + 4


def source_externals(path):
    text = open(path, encoding="utf-8").read()
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return len(re.findall(r"\bExternal\s*\(", text))


def main():
    table_path, source_path = sys.argv[1], sys.argv[2]
    data = bytearray(open(table_path, "rb").read())
    if len(data) < HEADER + 3 or \
            struct.unpack_from("<I", data, 4)[0] != len(data):
        fail("not a complete ACPI table")
    wanted = source_externals(source_path)

    found = 0
    end = HEADER
    if data[HEADER] == IF_OP:
        length, used = pkg_length(data, HEADER + 1)
        block_end = HEADER + 1 + length
        at = HEADER + 1 + used
        if data[at] == ZERO_OP and data[at + 1] == EXTERNAL_OP:
            at += 1
            while at < block_end:
                if data[at] != EXTERNAL_OP:
                    fail(f"If (Zero) block holds opcode {data[at]:02x}h")
                at = name_string_end(data, at + 1) + 2
                found += 1
            if at != block_end:
                fail("ExternalOp list overruns its If (Zero) block")
            end = block_end
    if found != wanted:
        fail(f"{wanted} External() in the source, {found} ExternalOp "
             "in a leading If (Zero) block")
    if found == 0:
        return

    del data[HEADER:end]
    struct.pack_into("<I", data, 4, len(data))
    data[9] = 0
    data[9] = (-sum(data)) & 0xFF
    open(table_path, "wb").write(data)


if __name__ == "__main__":
    main()
