"""Random play: python3 monkey.py <seed> <from> <to> [fight|talk|menu] > file.pad      walks about and presses buttons; the same seed gives the same file"""
import random, sys
seed, a, z = map(int, sys.argv[1:4]); kind = sys.argv[4] if len(sys.argv) > 4 else 'fight'; r = random.Random(seed)
X, O, T, Q, L, R, START, SELECT = 0x4000, 0x2000, 0x1000, 0x8000, 0x100, 0x200, 8, 1
sets = {'fight': [X] * 8 + [Q, O, R | X, R | Q, R | T, R | O, T, L], 'talk': [X] * 8 + [O, O, 0x40, 0x10, 0x80, 0x20], 'menu': [X] * 4 + [O] * 3 + [START, SELECT, 0x40, 0x40, 0x10, 0x80, 0x20, L, R, T, Q]}[kind]
while a < z:
    n = r.randint(40, 160); lx, ly = r.choice([(128, 0), (128, 255), (0, 128), (255, 128), (38, 38), (218, 38), (38, 218), (218, 218)]) if kind != 'menu' or r.random() < .4 else (128, 128)
    print(a, min(z, a + n), r.choice([12, 20, 30]), 6, '%x' % r.choice(sets), lx, ly); a += n
