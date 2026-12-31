"""eboot.py <iso> <out.elf>   reads PSP_GAME/SYSDIR/EBOOT.BIN from the player's own ISO and writes the program in it, decrypted. Plain Python 3.
After eboot_decrypt of The 3rd Birthday Recomp: PPSSPP's PrxDecrypter.cpp (GPL 2 or later) and libkirk (GPL 3 or later), so GPL 3 or later.
Only the kind of header this game has (type 2, tag D91613F0, the same as The 3rd Birthday). The AES works on whole columns of blocks at once, which makes it fast without a library."""
import hashlib, struct, sys
TAG = 0xD91613F0
TAG_KEY = bytes.fromhex('EBFF40D8B41AE166913B8F64B6FCB712')
KIRK_5D = bytes.fromhex('115A5D20D53A8DD39CC5AF410F0F186F')
KIRK1 = bytes.fromhex('98C940975C1D10E87FE60EA3FD03A8BA')

def mul(a, b):
    r = 0
    while b:
        if b & 1: r ^= a
        a = a << 1 ^ (0x11b if a & 128 else 0); b >>= 1
    return r
def tables():
    s = [0] * 256; p = q = 1
    while True:                                                 # p runs through all numbers, q is its inverse
        p = p ^ p << 1 & 255 ^ (0x1b if p & 128 else 0); q ^= q << 1; q ^= q << 2; q ^= q << 4; q &= 255; q ^= 9 if q & 128 else 0
        s[p] = q ^ (q << 1 | q >> 7) & 255 ^ (q << 2 | q >> 6) & 255 ^ (q << 3 | q >> 5) & 255 ^ (q << 4 | q >> 4) & 255 ^ 0x63
        if p == 1: break
    s[0] = 0x63; i = bytearray(256)
    for a, b in enumerate(s): i[b] = a
    return bytes(s), bytes(i), {m: bytes(mul(a, m) for a in range(256)) for m in (9, 11, 13, 14)}
S, INV, MUL = tables()

def cbc(key, data):
    """AES-128 CBC decryption, first block against zeros"""
    n = len(data) // 16; w = [key[i:i + 4] for i in range(0, 16, 4)]; rc = 1
    for i in range(4, 44):
        t = w[-1]
        if i % 4 == 0: t = bytes([S[t[1]] ^ rc, S[t[2]], S[t[3]], S[t[0]]]); rc = mul(rc, 2)
        w.append(bytes(a ^ b for a, b in zip(w[i - 4], t)))
    k = b''.join(w); num = lambda b: int.from_bytes(b, 'little'); ones = num(b'\1' * n)
    col = [data[i::16] for i in range(16)]; st = [num(col[i]) ^ ones * k[160 + i] for i in range(16)]
    for r in range(9, -1, -1):
        b = [st[(i - 4 * (i % 4)) % 16].to_bytes(n, 'little').translate(INV) for i in range(16)]; st = [num(b[i]) ^ ones * k[16 * r + i] for i in range(16)]
        if r:
            b = [x.to_bytes(n, 'little') for x in st]; m = [{f: num(x.translate(MUL[f])) for f in MUL} for x in b]
            st = [m[c][14] ^ m[c - c % 4 + (c + 1) % 4][11] ^ m[c - c % 4 + (c + 2) % 4][13] ^ m[c - c % 4 + (c + 3) % 4][9] for c in range(16)]
    out = bytearray(16 * n)
    for i in range(16): out[i::16] = (st[i] ^ num(b'\0' + col[i][:-1])).to_bytes(n, 'little')
    return bytes(out)

def xor(a, b): return bytes(x ^ y for x, y in zip(a, b))

def decrypt(b):
    if b[:4] == b'\x7fELF': return b
    if b[:4] != b'~PSP' or struct.unpack_from('<I', b, 0xD0)[0] != TAG: raise SystemExit('this is not the program of the US version')
    size = struct.unpack_from('<I', b, 0xB0)[0]; seed = cbc(KIRK_5D, b''.join(bytes([i]) + TAG_KEY[1:] for i in range(9)))
    rest = cbc(KIRK_5D, b[0x140:0x150] + b[0x12C:0x140] + b[0x80:0xB0] + b[0xC0:0xCC]); head = rest[36:96] + b[0xCC:0xD0]       # identity, checksum, header
    check = hashlib.sha1(b[0xD0:0xD4] + seed[:16] + bytes(0x58) + rest[:16] + head + b[0xB0:0xC0] + b[:0x80]).digest()
    if check != rest[16:36]: raise SystemExit('the program in the ISO is damaged')
    head = xor(cbc(KIRK_5D, xor(head, seed[16:80])), seed[80:144]); keys = cbc(KIRK1, head[:32])
    data, offset = struct.unpack_from('<II', b, 0xB0); body = (b[:0x80] + b[0x150:])[offset:offset + (data + 15 & ~15)]
    return cbc(keys[:16], body)[:size]

def iso_file(f, path):
    f.seek(16 * 2048); v = f.read(2048)
    if v[1:6] != b'CD001': raise SystemExit('this is not an ISO')
    at, size = struct.unpack_from('<I', v, 158)[0], struct.unpack_from('<I', v, 166)[0]
    for name in path.split('/'):
        f.seek(at * 2048); d = f.read(size); o = 0
        while True:
            if o >= len(d): raise SystemExit('no %s in the ISO' % path)
            if not d[o]: o = (o // 2048 + 1) * 2048; continue
            if d[o + 33:o + 33 + d[o + 32]].split(b';')[0].upper() == name.encode(): at, size = struct.unpack_from('<I', d, o + 2)[0], struct.unpack_from('<I', d, o + 10)[0]; break
            o += d[o]
    f.seek(at * 2048); return f.read(size)

if __name__ == '__main__':
    with open(sys.argv[1], 'rb') as f: b = iso_file(f, 'PSP_GAME/SYSDIR/EBOOT.BIN')
    p = decrypt(b); open(sys.argv[2], 'wb').write(p); print('program of %d bytes' % len(p))
