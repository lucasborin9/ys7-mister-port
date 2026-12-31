"""Half-size contact sheet of 480x272 PPM shots: python3 mont.py out.png <columns> shot..."""
import sys, zlib, struct
out, c = sys.argv[1], int(sys.argv[2]); im = [open(f, 'rb').read()[15:15 + 480 * 272 * 3] for f in sys.argv[3:]]; rows = []
for r in range(0, len(im), c):
    for y in range(0, 272, 2):
        b = bytearray(1)
        for i in range(r, r + c):
            l = im[i][y * 1440:y * 1440 + 1440] if i < len(im) else bytes(1440); h = bytearray(720); h[0::3] = l[0::6]; h[1::3] = l[1::6]; h[2::3] = l[2::6]; b += h
        rows.append(bytes(b))
ch = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', 240 * c, len(rows), 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(b''.join(rows))) + ch(b'IEND', b''))
