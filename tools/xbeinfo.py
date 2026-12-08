#!/usr/bin/env python3
"""Dump an XBE's header, certificate, sections, library versions and kernel imports.

Usage: xbeinfo.py <default.xbe>
"""
import struct
import sys

EP_KEYS = {"retail": 0xA8FC57AB, "debug": 0x94859D4B}
KT_KEYS = {"retail": 0x5B6D40B6, "debug": 0xEFB1F152}


def main(path):
    d = open(path, "rb").read()
    if d[:4] != b"XBEH":
        raise SystemExit("not an XBE")
    (base, hdr_size, img_size, img_hdr_size, timedate, cert_addr, nsect, sect_addr,
     init_flags, ep_enc, tls_addr, stack_commit, heap_res, heap_commit, pe_base,
     pe_size, pe_csum, pe_time, dbg_path, dbg_file, dbg_ufile, kt_enc, nonkern_imp,
     nlib, lib_addr, klib_addr, xapilib_addr, logo_addr, logo_size) = struct.unpack_from("<29I", d, 0x104)

    def off(va):
        """VA -> file offset (header region or section)."""
        if base <= va < base + hdr_size:
            return va - base
        for s in sections:
            if s["va"] <= va < s["va"] + s["rsize"]:
                return va - s["va"] + s["raw"]
        return None

    def cstr(va):
        o = off(va)
        return d[o:d.index(b"\0", o)].decode("latin-1") if o is not None else "?"

    sections = []
    for i in range(nsect):
        o = sect_addr - base + i * 0x38
        flags, va, vsize, raw, rsize, name_addr = struct.unpack_from("<6I", d, o)
        sections.append(dict(flags=flags, va=va, vsize=vsize, raw=raw, rsize=rsize, name_addr=name_addr))
    for s in sections:
        s["name"] = cstr(s["name_addr"])

    # pick the key pair that lands the entry point inside the image
    mode = next((m for m in EP_KEYS if base <= (ep_enc ^ EP_KEYS[m]) < base + img_size), "retail")
    ep = ep_enc ^ EP_KEYS[mode]
    kt = kt_enc ^ KT_KEYS[mode]

    c = cert_addr - base
    cert_size, cert_time, title_id = struct.unpack_from("<III", d, c)
    title = d[c + 0x0C:c + 0x5C].decode("utf-16-le").rstrip("\0")
    media, region, rating, disc, cert_ver = struct.unpack_from("<5I", d, c + 0x9C)

    print(f"Title:        {title}  (ID {title_id:08X}, region mask {region:#x}, {mode})")
    print(f"Base:         {base:#010x}   image size {img_size:#x}")
    print(f"Entry point:  {ep:#010x}")
    print(f"Kernel thunk: {kt:#010x}")
    print(f"TLS dir:      {tls_addr:#010x}")
    print(f"Debug path:   {cstr(dbg_path)}")
    print(f"Stack commit {stack_commit:#x}, heap reserve {heap_res:#x}, heap commit {heap_commit:#x}")
    print(f"Init flags:   {init_flags:#x}")

    print(f"\nSections ({nsect}):")
    print(f"  {'name':<12}{'VA':>10}{'vsize':>10}{'raw':>10}{'rsize':>10}  flags")
    for s in sections:
        f = s["flags"]
        fl = "".join(ch for bit, ch in ((1, "W"), (2, "P"), (4, "X"), (8, "I"), (16, "H"), (32, "T")) if f & bit)
        print(f"  {s['name']:<12}{s['va']:>#10x}{s['vsize']:>#10x}{s['raw']:>#10x}{s['rsize']:>#10x}  {fl}")

    print(f"\nLibraries ({nlib}):")
    for i in range(nlib):
        o = lib_addr - base + i * 0x10
        name = d[o:o + 8].rstrip(b"\0").decode("latin-1")
        major, minor, build, flags = struct.unpack_from("<HHHH", d, o + 8)
        print(f"  {name:<10}{major}.{minor}.{build}.{flags & 0x1FFF}  approved={(flags >> 13) & 3} debug={flags >> 15}")

    o = off(kt)
    ords = []
    while True:
        (v,) = struct.unpack_from("<I", d, o)
        if v == 0:
            break
        ords.append(v & 0x7FFFFFFF)
        o += 4
    print(f"\nKernel imports ({len(ords)}): " + " ".join(str(x) for x in sorted(ords)))


if __name__ == "__main__":
    main(sys.argv[1])
