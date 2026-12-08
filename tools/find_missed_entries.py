#!/usr/bin/env python3
"""List code pointers stored in the XBE's data that the recompiler did not turn into functions.

Scans .rdata/.data (4-byte aligned) for values that point into a code section and are missing from
generated/<name>/x86_func_mapping.cpp. Runs of such pointers (vtables, static-initialiser tables)
are the reliable ones; isolated hits are often coincidences, so they are reported separately.

Usage: find_missed_entries.py <default.xbe> <x86_func_mapping.cpp> [--min-run N] [--toml]
"""
import re
import struct
import sys

CODE = (".text", "D3D", "XGRPH", "DSOUND", "PSFD_I", "PSFD_B", "PSFD_P", "PSFD00", "XPP")
DATA = (".rdata", ".data")


def sections(d):
    base, = struct.unpack_from("<I", d, 0x104)
    nsect, sect_addr = struct.unpack_from("<II", d, 0x11C)
    out = {}
    for i in range(nsect):
        o = sect_addr - base + i * 0x38
        _flags, va, _vsize, raw, rsize, name_addr = struct.unpack_from("<6I", d, o)
        n = name_addr - base
        out[d[n:d.index(b"\0", n)].decode()] = (va, raw, rsize)
    return out


def main(argv):
    d = open(argv[1], "rb").read()
    known = {int(m, 16) for m in re.findall(r"\{0x([0-9A-Fa-f]+)u,", open(argv[2]).read())}
    min_run = int(argv[argv.index("--min-run") + 1]) if "--min-run" in argv else 1
    secs = sections(d)
    code = [(secs[n][0], secs[n][0] + secs[n][2]) for n in CODE if n in secs]

    def is_code(v):
        return any(lo <= v < hi for lo, hi in code)

    missed = {}  # target -> (where first seen, length of the pointer run it sits in)
    for name in DATA:
        va, raw, rsize = secs[name]
        vals = struct.unpack_from(f"<{rsize // 4}I", d, raw)
        i = 0
        while i < len(vals):
            if not is_code(vals[i]):
                i += 1
                continue
            j = i
            while j < len(vals) and (is_code(vals[j]) or vals[j] == 0):
                j += 1
            run = sum(1 for v in vals[i:j] if v)
            for k in range(i, j):
                v = vals[k]
                if v and v not in known and (v not in missed or missed[v][1] < run):
                    missed[v] = (va + k * 4, run)
            i = j

    picked = sorted(t for t, (_w, run) in missed.items() if run >= min_run)
    if "--toml" in argv:
        for t in picked:
            print(f'0x{t:X} = ""')
        return
    for t in picked:
        where, run = missed[t]
        o = next(raw + t - va for va, raw, rsize in secs.values() if va <= t < va + rsize)
        print(f"{t:#010x}  ref at {where:#010x}  run {run:>4}  bytes {d[o:o + 8].hex(' ')}")
    print(f"{len(picked)} missed targets (of {len(missed)} at any run length)", file=sys.stderr)


if __name__ == "__main__":
    main(sys.argv)
