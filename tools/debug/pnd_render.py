#!/usr/bin/env python3
"""pnd_render.py RUN SOFT.ppm OUT.png [SEG_DIR]: a captured frame (the folder RUN) through Pinedra's bit-exact reference model,
beside the software picture. Left: software; right: the core's. Differences in numbers when the view is 1:1 (YS7_PNDVIEW=1)."""
import glob, os, struct, sys, time
sys.path.insert(0, os.path.expanduser('~/ys7-mister/pinedra/model'))
from pinedra import Gpu, Memory
from pinedra.image import write_png
from pinedra import commands as C
run, soft, out = sys.argv[1:4]; seg = sys.argv[4] if len(sys.argv) > 4 else None; W = 0x30000000
mem = Memory(0x10000000)
def load(run):                  # its memory, and its words: the model's memory starts at 0
    for f in glob.glob(run + '/*.mem'):
        a = int(os.path.basename(f)[:8], 16) - W; d = open(f, 'rb').read(); mem.data[a:a + len(d)] = d
    ring = list(struct.unpack('<%dI' % (os.path.getsize(run + '/ring.bin') // 4), open(run + '/ring.bin', 'rb').read())); i = 0
    while i < len(ring):
        op = ring[i] >> 24
        for k in {C.OP_DRAW: (1, 3), C.OP_BIND_TEXTURE: (1,), C.OP_SET_FB: (1,), C.OP_FENCE: (1,)}.get(op, ()):
            if ring[i + k]: ring[i + k] -= W
        i += C.PACKET_WORDS[op]
    return ring
# PRE=dir,dir: captured frames to draw before, for what they leave in the chip's memory (kept pictures, the glow's history)
for r in filter(None, os.environ.get('PRE', '').split(',')): Gpu(mem).execute(load(r))
ring = load(run)
gpu = Gpu(mem); segs = []; t0 = time.time(); old = gpu.frame_end
def end(discard=False, offscreen=False):
    n = dict(gpu.stats); t = time.time(); rec = sum(map(len, gpu.bins.values())); old(discard, offscreen); fb = gpu.fb
    segs.append((fb.base + W, fb.width, fb.height)); print('part %d: %08x %dx%d %s%s triangles %d (culled %d) tiles*records %d pixels %d, %.0f s' % (len(segs), fb.base + W, fb.width, fb.height, 'discard ' if discard else '', 'off-screen' if offscreen else 'shown',
        gpu.stats['triangles'] - last.get('triangles', 0), gpu.stats['culled'] - last.get('culled', 0), rec, gpu.stats['pixels'] - n['pixels'], time.time() - t), flush=True)
    last.update(gpu.stats)
    if seg: write_png('%s/%s_%d.png' % (seg, os.path.basename(out)[:-4], len(segs)), gpu.read_framebuffer())
last = {}; gpu.frame_end = end; gpu.execute(ring)
if os.environ.get('YS7_PICTURE') == 'full': write_png(out, gpu.read_framebuffer()); sys.exit()      # the whole 4:3 picture, the core's only
rows = gpu.read_framebuffer(); s = open(soft, 'rb').read()[-480 * 272 * 3:]; one = all(p & 0xFFFFFF == 0 for y in list(range(0, 104)) + list(range(376, 480)) for p in rows[y])
S = [[s[(y * 480 + x) * 3] << 16 | s[(y * 480 + x) * 3 + 1] << 8 | s[(y * 480 + x) * 3 + 2] for x in range(480)] for y in range(272)]
if one: P = [r[80:560] for r in rows[104:376]]
else: P = rows[59:59 + 363]; S = [[S[min(271, y * 3 // 4)][x * 3 // 4] for x in range(640)] for y in range(363)]
write_png(out, [a + [0xFFFFFF] * 4 + b for a, b in zip(S, P)])
if one:
    d = []; sm = [0] * 6
    for a, b in zip(S, P):
        for p, q in zip(a, b):
            c = [(p >> k & 255, q >> k & 255) for k in (16, 8, 0)]; d.append(max(abs(u - v) for u, v in c))
            for k in range(3): sm[k] += c[k][0]; sm[k + 3] += c[k][1]
    n = len(d); d2 = sorted(d); print('largest channel difference of a pixel: median %d, 90%% %d, 99%% %d; over 16: %.1f%%, over 48: %.1f%% | mean colour software %.1f %.1f %.1f core %.1f %.1f %.1f' % (d2[n // 2], d2[n * 9 // 10], d2[n * 99 // 100], 100 * sum(x > 16 for x in d) / n, 100 * sum(x > 48 for x in d) / n, *[x / n for x in sm]))
print('%.0f s in all' % (time.time() - t0))