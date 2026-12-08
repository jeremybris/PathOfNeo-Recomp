#!/usr/bin/env python3
"""Minimal XDVDFS (Xbox ISO) reader: list files, extract one or all.

Usage:
  xiso.py list <iso>
  xiso.py extract <iso> <outdir> [name-glob ...]   (globs match the full path, case-insensitive)
"""
import fnmatch
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
# XDVDFS volume may sit at one of these offsets (plain xiso, redump game partition variants)
BASES = (0, 0x18300000, 0x0FD90000, 0x02080000)


def find_base(f):
    for base in BASES:
        f.seek(base + 32 * SECTOR)
        if f.read(20) == MAGIC:
            return base
    raise SystemExit("not an XDVDFS image (no volume descriptor found)")


def walk(f, base, dir_sector, dir_size, prefix=""):
    """Yield (path, sector, size, is_dir) for every entry under a directory table."""
    if dir_size == 0:
        return
    f.seek(base + dir_sector * SECTOR)
    table = f.read(dir_size)
    stack = [0]
    seen = set()
    while stack:
        off = stack.pop()
        if off in seen or off + 14 > len(table):
            continue
        seen.add(off)
        left, right, sector, size, attr, nlen = struct.unpack_from("<HHIIBB", table, off)
        if left == 0xFFFF:  # padding
            continue
        name = table[off + 14:off + 14 + nlen].decode("latin-1")
        path = prefix + name
        is_dir = bool(attr & 0x10)
        yield path, sector, size, is_dir
        if is_dir:
            yield from walk(f, base, sector, size, path + "/")
        if left:
            stack.append(left * 4)
        if right:
            stack.append(right * 4)


def entries(f):
    base = find_base(f)
    f.seek(base + 32 * SECTOR + 20)
    root_sector, root_size = struct.unpack("<II", f.read(8))
    return base, sorted(walk(f, base, root_sector, root_size))


def main(argv):
    if len(argv) < 3 or argv[1] not in ("list", "extract"):
        raise SystemExit(__doc__)
    with open(argv[2], "rb") as f:
        base, items = entries(f)
        if argv[1] == "list":
            total = 0
            for path, _sector, size, is_dir in items:
                if is_dir:
                    print(f"{'<dir>':>12}  {path}/")
                else:
                    total += size
                    print(f"{size:>12}  {path}")
            print(f"{total:>12}  TOTAL ({sum(1 for i in items if not i[3])} files)")
            return
        outdir = argv[3]
        globs = [g.lower() for g in argv[4:]]
        for path, sector, size, is_dir in items:
            if is_dir:
                continue
            if globs and not any(fnmatch.fnmatch(path.lower(), g) for g in globs):
                continue
            dest = os.path.join(outdir, *path.split("/"))
            os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
            f.seek(base + sector * SECTOR)
            remaining = size
            with open(dest, "wb") as out:
                while remaining:
                    chunk = f.read(min(remaining, 1 << 22))
                    if not chunk:
                        raise SystemExit(f"short read in {path}")
                    out.write(chunk)
                    remaining -= len(chunk)
            print(f"{size:>12}  {path}")


if __name__ == "__main__":
    main(sys.argv)
