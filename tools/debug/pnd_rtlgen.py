#!/usr/bin/env python3
"""pnd_rtlgen.py RUN OUTDIR: a captured frame (YS7_PNDCAP) as mem/ring/info/expect.txt for Pinedra's own whole-core simulation
(sim/core_ring/tb_core_ring.sv, Verilator). Expected: every surface the frame draws, as the bit-exact model leaves it.
NOMODEL=1: not expected but asked for (all zeros): with +allerr the simulation then prints what it drew, for pnd_rtlpng.py (much faster)."""
import glob, os, struct, sys
sys.path.insert(0, os.path.expanduser('~/ys7-mister/pinedra/model'))
from pinedra import Gpu, Memory
from pinedra import commands as C
run, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True); W = 0x30000000; RING = 0x31800000; CTRL = 0x31000000; FENCE = 0x31001000
HEAP, HEAPSZ = 0x28000000, 128 << 20; NOMEM = b'\0' * 8
mem = Memory(0x10000000)
for f in glob.glob(run + '/*.mem'):
    a = int(os.path.basename(f)[:8], 16) - W; d = open(f, 'rb').read(); mem.data[a:a + len(d)] = d
raw = open(run + '/ring.bin', 'rb').read(); ring = list(struct.unpack('<%dI' % (len(raw) // 4), raw)); i = 0; surf = []; last = None; used = []
while i < len(ring):
    op = ring[i] >> 24
    if op == C.OP_FENCE: ring[i + 1] = FENCE; last = ring[i + 2]
    if op == C.OP_SET_FB: surf.append((ring[i + 1], ring[i + 2] >> 16, ring[i + 3]))
    i += C.PACKET_WORDS[op]
if last is None: ring += [C.OP_FENCE << 24, FENCE, 1]; last = 1
if len(ring) & 1: ring.append(0)
before = bytes(mem.data)
m = list(ring); i = 0
while i < len(m):
    op = m[i] >> 24
    for k in {C.OP_DRAW: (1, 3), C.OP_BIND_TEXTURE: (1,), C.OP_SET_FB: (1,), C.OP_FENCE: (1,)}.get(op, ()):
        if m[i + k]: m[i + k] -= W
    i += C.PACKET_WORDS[op]
NM = os.environ.get('NOMODEL')
if not NM: NM = os.environ.get('NOMODEL')
if not NM: NM = os.environ.get('NOMODEL')
if not NM: Gpu(mem).execute(m)
with open(out + '/mem.txt', 'w') as f:
    n = 0
    for p in range(0, len(before), 4096):
        pg = before[p:p + 4096]
        if pg.count(0) == 4096: continue
        for o in range(0, 4096, 8):
            w = pg[o:o + 8]
            if w != NOMEM: f.write('%07x %016x\n' % ((W + p + o) // 8, struct.unpack('<Q', w)[0])); n += 1
    for k in range(0, len(ring), 2): f.write('%07x %016x\n' % ((RING + k * 4) // 8, ring[k] | ring[k + 1] << 32))
    sz = 1 << 16
    while sz < len(ring) * 4 * 2: sz <<= 1
    f.write('%07x %016x\n%07x %016x\n' % ((CTRL + 0x20) // 8, RING | sz << 32, (CTRL + 0x28) // 8, HEAP | HEAPSZ << 32))
with open(out + '/expect.txt', 'w') as f:
    for base, h, stride in sorted(set(surf)):
        for a in range(base - W, base - W + h * stride, 8): f.write('%07x %016x\n' % ((W + a) // 8, 0 if NM else 0 if NM else 0 if NM else struct.unpack('<Q', mem.data[a:a + 8])[0]))
open(out + '/info.txt', 'w').write('%d %x %x\n' % (len(ring), FENCE, last)); open(out + '/ring.txt', 'w').writelines('%08x\n' % w for w in ring)
print(run, len(ring), 'ring words', n, 'memory words', len(surf), 'parts', [hex(s[0]) for s in surf])
