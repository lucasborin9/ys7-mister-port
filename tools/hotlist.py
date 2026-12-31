#!/usr/bin/env python3
"""hotlist.py <program> <SR_PROF file> [n]: the game functions (f_...) a run spent its time in, most first; for generator/hot.txt.
   With "-" as n: a table of all functions, the game's and the runtime's, the graphics thread (GE) apart."""
import bisect, collections, struct, subprocess, sys
prog, prof = sys.argv[1:3]; n = sys.argv[3] if len(sys.argv) > 3 else '1000'
sy = sorted((int(l.split()[0], 16), l.split()[2]) for l in subprocess.run(['nm', prog], capture_output=True, text=True).stdout.splitlines() if len(l.split()) == 3 and l.split()[1] in 'tT')
base = 0x10000000; at = [a - base for a, _ in sy]; d = open(prof, 'rb').read(); c = collections.Counter(); g = [0, 0]
for (p,) in struct.iter_unpack('<I', d):
    i = bisect.bisect_right(at, p & ~1) - 1; name = sy[i][1] if 0 <= i and (p & ~1) < at[-1] + 65536 else 'library'
    c[(p & 1, name)] += 1; g[p & 1] += 1
if n == '-':
    print('samples: game thread %d, graphics thread %d' % tuple(g))
    for (t, f), k in c.most_common(45): print('%5.1f%% %s %s' % (100 * k / g[t], 'GE  ' if t else 'game', f))
else:
    for (t, f), k in c.most_common():
        if f.startswith('f_') and not t: print(f, k)
        if f.startswith('f_') and not t: n = int(n) - 1
        if int(n) <= 0: break
