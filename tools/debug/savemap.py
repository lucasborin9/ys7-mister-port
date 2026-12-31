"""savemap.py <SAVEDATA.DAT copy> mp_0001:<x>,<y>,<z>: a save written by the port itself (not encrypted) starts in this map, at this place. What YS7_SAVEMAP
does for a PSP's save (src/savecrypt.c). Places: entries.py. Only on a copy."""
import struct, sys
p, a = sys.argv[1:]; m, x = a.split(':'); x = struct.pack('<4f', *map(float, x.split(',')), 1.0); d = bytearray(open(p, 'rb').read()); i = 0; n = 0
while (i := d.find(b'map/mp_', i)) >= 0:
    d[i + 4:i + 11] = d[i + 12:i + 19] = m.encode(); n += 1
    if i >= 0x67f4:
        for k in range(3): o = i - 0x67f4 + 0x1054 + 16 * k; d[o:o + 16] = x
    i += 20
assert n, 'no map in it'; e = len(d) - 8; w = struct.unpack('<%dI' % (e // 4), d[:e]); struct.pack_into('<2I', d, e, sum(w) & 0xFFFFFFFF, sum(~v & 0xFFFFFFFF for v in w) & 0xFFFFFFFF); open(p, 'wb').write(d)
