# Converts uncompressed 24/32-bit BMP files to PNG (no extra modules): bmp2png.py a.bmp [b.bmp ...]
import struct, sys, zlib
def conv(p):
    d = open(p, 'rb').read()
    off, = struct.unpack_from('<I', d, 10)
    w, h, _, bpp = struct.unpack_from('<iiHH', d, 18)
    flip = h > 0; h = abs(h); n = bpp // 8; row = (w * n + 3) & ~3
    out = bytearray()
    for y in range(h):
        sy = h - 1 - y if flip else y
        r = d[off + sy * row: off + sy * row + w * n]
        px = bytearray(w * 3)
        px[0::3] = r[2::n]; px[1::3] = r[1::n]; px[2::3] = r[0::n]
        out += b'\0' + px
    def ch(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    png = b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(bytes(out), 6)) + ch(b'IEND', b'')
    open(p[:-4] + '.png', 'wb').write(png)
    print(p, w, h, bpp)
for p in sys.argv[1:]: conv(p)
