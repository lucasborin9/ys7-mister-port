# sheet.py out.png cols shot...: contact sheet of PPM shots (no PIL needed)
import sys,zlib,struct
out,c=sys.argv[1],int(sys.argv[2]); im=[]
for f in sys.argv[3:]:
    d=open(f,'rb').read(); im.append(d[15:15+480*272*3])
r=(len(im)+c-1)//c; W,H=480*c,272*r; rows=[]
for y in range(H):
    b=bytearray()
    for x in range(c):
        i=y//272*c+x; o=(y%272)*1440; b+=im[i][o:o+1440] if i<len(im) else bytes(1440)
    rows.append(b'\0'+bytes(b))
ch=lambda t,d:struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
open(out,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',W,H,8,2,0,0,0))+ch(b'IDAT',zlib.compress(b''.join(rows)))+ch(b'IEND',b''))
