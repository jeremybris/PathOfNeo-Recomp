# Counts strongly green pixels in 8-bit RGB/RGBA PNG files and prints their bounding box: pnggreen.py a.png [b.png ...]
import struct, sys, zlib
def load(p):
    d = open(p, 'rb').read(); i = 8; idat = b''
    while i < len(d):
        n, t = struct.unpack('>I4s', d[i:i+8])
        if t == b'IHDR': w, h, bd, ct = struct.unpack('>IIBB', d[i+8:i+18])
        if t == b'IDAT': idat += d[i+8:i+8+n]
        i += 12 + n
    bpp = 4 if ct == 6 else 3; raw = zlib.decompress(idat); st = w * bpp; prev = bytearray(st); rows = []
    for y in range(h):
        f = raw[y*(st+1)]; cur = bytearray(raw[y*(st+1)+1:(y+1)*(st+1)])
        for x in range(st):
            a = cur[x-bpp] if x >= bpp else 0; b = prev[x]; c = prev[x-bpp] if x >= bpp else 0
            if f == 1: cur[x] = (cur[x] + a) & 255
            elif f == 2: cur[x] = (cur[x] + b) & 255
            elif f == 3: cur[x] = (cur[x] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2*c)
                cur[x] = (cur[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(cur); prev = cur
    return w, h, bpp, rows
for p in sys.argv[1:]:
    w, h, bpp, rows = load(p); n = 0; x0 = y0 = 10**9; x1 = y1 = -1
    for y in range(h):
        r = rows[y]
        for x in range(w):
            R, G, B = r[x*bpp], r[x*bpp+1], r[x*bpp+2]
            if G > 150 and G > R + 50 and G > B + 50:
                n += 1; x0 = min(x0, x); x1 = max(x1, x); y0 = min(y0, y); y1 = max(y1, y)
    print(p[-40:], n, (x0, y0, x1, y1))
