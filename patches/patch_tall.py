#!/usr/bin/env python3
"""patch_tall.py <folder with the generated C>: the game's perspective builder and its world-to-screen function call src/tall.c. Safe to run again."""
import glob, os, sys, uuid
Y = 'G_WF(R16,20, F1);'; YN = 'G_WF(R16,20, ({ extern float ys7_tall_y(float, float); ys7_tall_y(F1, F22); }));'      # F1 = 1 / tan(fov / 2), F22 = F1 / aspect
W = 'G_WF(R17,0, F1);'; WN = W + ' { extern void ys7_tall_w2s(uint32_t, uint32_t, uint32_t); ys7_tall_w2s(G_R32(R29,484), R17, R21); }'    # the last store of the result
todo = {'08928210': (Y, YN), '08927184': (W, WN), '08927384': (W, WN)}
for p in sorted(glob.glob(sys.argv[1] + '/recomp_*.c')):
    s = old = open(p).read()
    for fn, (a, b) in list(todo.items()):
        i = s.find(f'void f_{fn}(CpuState *restrict s) {{')
        if i < 0: continue
        j = s.index('\n}\n', i); f = s[i:j]; del todo[fn]
        if b in f: continue
        k = f.rindex(a); assert (fn != '08928210') or (f.count(a) == 1 and f.index('F22 = F1 / F22;') < k), (p, fn)
        s = s[:i] + f[:k] + b + f[k + len(a):] + s[j:]
    if s != old:      # renamed into place: the x64 and the ARM build may run at the same time
        t = f'{p}.{uuid.uuid4().hex}.part'; open(t, 'w').write(s); os.replace(t, p)
assert not todo, todo
