#!/usr/bin/env python3
"""pnd_rtlpng.py SIMOUT BASE(hex) OUT.png: the surface at BASE (640 x 480, rows of 4096 bytes) from the simulation's +allerr output
of a NOMODEL=1 frame (pnd_rtlgen.py)."""
import struct, sys, zlib
base = int(sys.argv[2], 16) // 8; fb = bytearray(4096 * 480)
for l in open(sys.argv[1], errors='replace'):
    if l.startswith('ERROR: word '):
        p = l.split(); a = int(p[2][:-1], 16) - base
        if 0 <= a < len(fb) // 8: fb[a * 8:a * 8 + 8] = struct.pack('<Q', int(p[4], 16))
rows = b''.join(b'\0' + b''.join(bytes(fb[y * 4096 + x * 4 + k] for k in (2, 1, 0)) for x in range(640)) for y in range(480))
c = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
open(sys.argv[3], 'wb').write(b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', 640, 480, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(rows)) + c(b'IEND', b''))
