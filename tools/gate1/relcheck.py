# Do the relocations name code addresses that analyze.py did not find? (relocation = certain pointer)
import sys,struct,collections; sys.path.insert(0,'recomp/runtime/tools')
from analyze import Elf,load_toml,exec_ranges,in_ranges
e=Elf('EBOOT.elf',base=0x08804000); p=e.reloc
F={f['addr'] for f in load_toml(sys.argv[1])['functions']}
rg=exec_ranges(e); d=e.data; ty=collections.Counter(); miss=collections.defaultdict(set); badhi=0
def secof(a):
    for s in e.sections:
        if s['typ'] in(1,8) and s['addr']<=a<s['addr']+s['size']: return s['nm']
for s in p.sections:
    if s['typ']!=0x700000A0: continue
    r=[struct.unpack_from('<II',d,s['off']+8*i) for i in range(s['size']//8)]
    pend=[]
    for i,(o,inf) in enumerate(r):
        t=inf&15; ty[t]+=1; a=o+p.seg_vaddr[(inf>>8)&255]
        if t==2:
            v=p.r32(a)
            if in_ranges(v,rg) and v not in F: miss[('ptr',secof(a))].add(v)
        elif t==4:
            w=p.r32(a); v=(a&0xF0000000)|((w&0x3ffffff)<<2)
            if v not in F: miss[('jump op%d'%(w>>26),secof(a))].add(v)
        elif t==5: pend.append(a)
        elif t==6:
            w=p.r32(a); lo=(w&0xffff)-(0x10000 if w&0x8000 else 0)
            if pend: last=pend
            for h in last[-1:]:
                hw=p.r32(h); v=((hw&0xffff)<<16)+lo
                if ((hw>>16)&31)!=((w>>21)&31): badhi+=1
                if (w>>26)==9 and in_ranges(v,rg) and v&3==0 and v not in F: miss[('hi/lo',secof(a))].add(v)
            pend=[]
print('reloc types',ty,'hi/lo register mismatch',badhi)
for k,v in sorted(miss.items(),key=str): print(k,len(v),[hex(x) for x in sorted(v)[:5]])
