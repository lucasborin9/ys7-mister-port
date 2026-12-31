#!/usr/bin/env python3
"""pnd_list.py RUN [X Y]: the draws of a captured frame (folder RUN, see pnd_render.py) in order: target, box, state, colours. X Y: only draws whose box has that pixel."""
import glob, os, struct, sys
run = sys.argv[1]; at = tuple(map(float, sys.argv[2:4])) if len(sys.argv) > 3 else None; M = {}
for f in glob.glob(run + '/*.mem'): M[int(os.path.basename(f)[:8], 16)] = open(f, 'rb').read()
def rd(a, n):
    for b, d in M.items():
        if b <= a < b + len(d): return d[a - b:a - b + n]
    return b''
r = open(run + '/ring.bin', 'rb').read(); r = struct.unpack('<%dI' % (len(r) // 4), r); R = {}; i = k = seg = 0; fb = bind = (); L = {0: 1, 1: 2, 2: 4, 3: 1, 4: 1, 5: 3, 6: 9, 7: 4}
while i < len(r):
    op = r[i] >> 24
    if op == 1: R[r[i] & 255] = r[i + 1]
    elif op == 7: fb = r[i + 1:i + 4]; print('--- target %08x %dx%d' % (fb[0], fb[1] & 65535, fb[1] >> 16))
    elif op == 6 and not r[i] >> 16 & 1: bind = r[i + 1:i + 5]
    elif op == 3 and not at: print('    CLEAR %x colour %x depth %x' % (r[i] >> 16 & 15, R.get(24, 0), R.get(25, 0)))
    elif op == 4: print('    END %x' % (r[i] >> 16 & 255)); seg += 1
    elif op == 2:
        k += 1; st = 40 if r[i] >> 16 & 1 else 32; n = r[i + 2]; ix = struct.unpack('<%dH' % n, rd(r[i + 3], n * 2)); v = [struct.unpack('<iiIfIff', rd(r[i + 1] + j * st, 28)) for j in sorted(set(ix))]
        x = [q[0] / 256 for q in v]; y = [q[1] / 256 for q in v]; z = [q[2] & 0xFFFFFF for q in v]; c = sorted(set('%08x' % q[4] for q in v))
        if not at or (min(x) <= at[0] <= max(x) and min(y) <= at[1] <= max(y)):
            print('%4d part %d tris %4d fl %x box %.0f %.0f .. %.0f %.0f z %06x..%06x depth %02x blend %03x k %08x atest %05x env %x comb %06x %06x envc %08x mask %x fog %x tex %s col %d %s' % (k, seg + 1, n // 3, r[i] & 0xFFFFFF, min(x), min(y), max(x), max(y), min(z), max(z),
                R.get(3, 0), R.get(9, 0), R.get(10, 0), R.get(8, 0), R.get(16, 0), R.get(17, 0), R.get(18, 0), R.get(19, 0), R.get(12, 0), R.get(13, 0), ' '.join('%x' % b for b in bind[:2]), len(c), ' '.join(c[:4])))
    i += L.get(op, 1)
