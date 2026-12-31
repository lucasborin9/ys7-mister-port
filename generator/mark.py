"""mark.py <functions.toml> <out.toml>: marks the functions the translator cannot do (VFPU control registers as values, not code at all).
Nothing in the program calls them or points to them. The list is what codegen.py left out: tools/gate1/marktrap.py."""
import sys
BAD = '08a1b8ac 08a1b8c4 08a1ccf0 08a1cd9c 08a1d000'.split()
t = open(sys.argv[1]).read()
for b in BAD:
    a = 'addr = 0x%s\nkind = "function"' % b; assert t.count(a) == 1, b; t = t.replace(a, 'addr = 0x%s\nkind = "untranslated"' % b)
open(sys.argv[2], 'w').write(t)
