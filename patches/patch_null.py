"""patch_null.py <generated C>: a fault of the game itself. When an event starts (0x08978100 or so), the party turns to the character it is about
(leader + 1120). If that one isn't active (flag 2 at +84) the game takes none, and then reads through the empty pointer. Now nobody turns."""
import re, sys, glob
new = '  if (R17 == 0u) { extern void ys7_noface(uint32_t); ys7_noface(G_R32(R30 + 0x100000u, 180)); goto L_noface; }\n'
n = 0
for f in glob.glob(sys.argv[1] + '/recomp_*.c'):
    t = open(f).read()
    if 'L_08978550: ;' not in t or 'L_noface' in t: n += t.count('L_noface: ;'); continue
    a = t.count('  L_08978550: ;\n'); t = t.replace('  L_08978550: ;\n', new + '  L_08978550: ;\n', a)
    # the way back into the loop also passes the label; R17 isn't empty there
    t, b = re.subn(r'(  goto L_08978550;\n  \}\n)', r'\1  L_noface: ;\n', t)
    assert a == b and a, (f, a, b); open(f, 'w').write(t); n += a
assert n, 'patch_null: not found'; print('patch_null:', n)
