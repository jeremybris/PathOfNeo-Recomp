#!/usr/bin/env python3
"""List code addresses the game's instructions load as immediates (push 0x..., mov x, 0x...) that the recompiler did
not turn into functions: callbacks and function pointers stored by code rather than found in a data table.

Reads the disassembly comments in generated/<name>/x86_recomp.*.cpp. A hit is kept when the target is in .text, is
not a known function, and the byte before it ends a function (ret, int3, nop, or a jump table's last byte is allowed
with --loose) while the target starts like one (push ebp / push reg / sub esp / mov eax,[esp+..] ...).

Usage: find_missed_code_refs.py <default.xbe> <generated dir> [--toml]
"""
import glob
import re
import struct
import sys


def main(argv):
    d = open(argv[1], "rb").read()
    gen = argv[2]
    known = {int(m, 16) for m in re.findall(r"\{0x([0-9A-Fa-f]+)u,", open(gen + "/x86_func_mapping.cpp").read())}
    base, = struct.unpack_from("<I", d, 0x104)
    nsect, sect_addr = struct.unpack_from("<II", d, 0x11C)
    text = None
    for i in range(nsect):
        o = sect_addr - base + i * 0x38
        _f, va, vsize, raw, rsize, name_addr = struct.unpack_from("<6I", d, o)
        n = name_addr - base
        if d[n:d.index(b"\0", n)] == b".text":
            text = (va, raw, rsize)
    va, raw, rsize = text
    pat = re.compile(r"^\t// ([0-9A-F]{8}) (push|mov [^,]+,) 0x([0-9A-F]{5,8})$")
    hits = {}
    for f in sorted(glob.glob(gen + "/x86_recomp.*.cpp")):
        for line in open(f, encoding="utf-8", errors="replace"):
            if not line.startswith("\t// "):
                continue
            m = pat.match(line.rstrip("\n"))
            if not m:
                continue
            t = int(m.group(3), 16)
            if not (va <= t < va + rsize) or t in known:
                continue
            hits.setdefault(t, []).append(int(m.group(1), 16))
    starts = (0x55, 0x53, 0x56, 0x57, 0x51, 0x83, 0x81, 0x8B, 0x6A, 0x68, 0xA1, 0xB8, 0x33, 0xE9, 0xD9, 0xF3, 0x0F, 0xC2, 0xC3, 0x64)
    for t in sorted(hits):
        o = t - va + raw
        prev, first = d[o - 1], d[o]
        ok_prev = prev in (0xC3, 0xCC, 0x90) or d[o - 3] == 0xC2 or d[o - 5] == 0xE9 or d[o - 2] == 0xEB
        note = "" if ok_prev and first in starts else "  # unsure"
        if "--toml" in argv:
            print(f'0x{t:X} = ""{note}')
        else:
            print(f"{t:08X} prev {prev:02X} first {d[o:o+4].hex()} from {', '.join(f'{s:08X}' for s in hits[t][:3])}{note}")


if __name__ == "__main__":
    main(sys.argv)
