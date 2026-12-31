"""Entry points of the game's maps: python3 entries.py <ISO> > list      lines: <map> <x> <y> <z> <name of the entry point> -> <where it leads>
For YS7_SAVEMAP=mp_<map>:<x>,<y>,<z>. The .ent files are packed: 16-bit flag words, copies out of the last 8 KB."""
import struct, sys

def unpack(d, size):
    out = bytearray(); p = 0
    while len(out) < size:
        end = p + struct.unpack_from('<H', d, p)[0]; at = [p + 2]
        def u8(): at[0] += 1; return d[at[0] - 1]
        w = [0, 0]
        w[0] = struct.unpack_from('<H', d, at[0])[0] >> 8; w[1] = 8; at[0] += 2
        def bit():
            if not w[1]: w[0] = struct.unpack_from('<H', d, at[0])[0]; at[0] += 2; w[1] = 16
            b = w[0] & 1; w[0] >>= 1; w[1] -= 1; return b
        def bits(n):
            v = 0
            for _ in range(n): v = v << 1 | bit()
            return v
        while True:
            if not bit(): out.append(u8()); continue
            if bit():
                run = bits(5); b = u8()
                if run == 0 and b <= 2:
                    if b == 0: break
                    long = bit(); n = bits(4)
                    if long: n = n << 8 | u8()
                    out += bytes([u8()]) * (n + 14); continue
                off = run << 8 | b
            else: off = u8()
            n = 2
            while n < 6 and not bit(): n += 1
            if n == 6: n = 6 + bits(3) if bit() else 14 + u8()
            for _ in range(n): out.append(out[-off])
        p = end + (1 if end < len(d) and d[end:end + 1] else 0)
        if p >= len(d) - 2: break
    return bytes(out)

def files(f, at, n, path):
    f.seek(at * 2048); d = f.read(n); i = 0; r = []
    while i < len(d):
        if not d[i]: i = (i // 2048 + 1) * 2048; continue
        e = d[i:i + d[i]]; i += d[i]; a, s = struct.unpack('<I', e[2:6])[0], struct.unpack('<I', e[10:14])[0]; name = e[33:33 + e[32]].decode('latin1')
        if name not in ('\0', '\1'): r += files(f, a, s, path + name + '/') if e[25] & 2 else [(path + name, a, s)]
    return r

if __name__ == '__main__':
    f = open(sys.argv[1], 'rb'); f.seek(16 * 2048); v = f.read(2048)[156:190]
    for name, a, s in files(f, struct.unpack('<I', v[2:6])[0], struct.unpack('<I', v[10:14])[0], '/'):
        if '/map/entry/' not in name: continue
        f.seek(a * 2048); d = f.read(s); count, packed, size, _ = struct.unpack_from('<4I', d); u = unpack(d[16:16 + packed], size); step = len(u) // max(count, 1)
        if len(u) != size: print('#', name, 'size', len(u), size)
        for k in range(count):
            r = u[k * step:]; x, y, z = struct.unpack_from('<3f', r, 36); i = r[:step].find(b'mp_')
            print(name[-8:-4], '%.1f %.1f %.1f' % (x, y, z), r[:32].split(b'\0')[0].decode('cp932', 'replace').replace(' ', '_'), '->', r[i + 3:i + 7].decode('latin1') if i >= 0 else '-')
