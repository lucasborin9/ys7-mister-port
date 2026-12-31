# who mentions an address (jal / lui+addiu pairs via relocations)
import sys,struct; sys.path.insert(0,'../recomp/runtime/tools')
from analyze import *
e=Elf('EBOOT.elf',base=0x08804000); p=e.reloc; d=e.data; w=[int(x,16) for x in sys.argv[1:]]
for s in p.sections:
    if s['typ']!=0x700000A0: continue
    hi={}
    for i in range(s['size']//8):
        o,f=struct.unpack_from('<II',d,s['off']+8*i); a=o+p.seg_vaddr[(f>>8)&255]; v=p.r32(a); t=f&15
        if t==2 and v in w: print('ptr at',hex(a),hex(v))
        if t==4 and ((v&0x3ffffff)<<2|0x8000000) in w: print('jump at',hex(a),hex((v&0x3ffffff)<<2|0x8000000))
        if t==5: hi[(v>>16)&31]=(v&0xffff)<<16
        if t==6:
            r=(v>>21)&31
            if r in hi:
                x=hi[r]+((v&0xffff)-(0x10000 if v&0x8000 else 0))
                if x in w: print('hi/lo at',hex(a),hex(x),'op',v>>26)
