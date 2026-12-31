# direct callers of each import stub, with the constant arguments set just before the call
import re,sys,struct; sys.path.insert(0,'recomp/runtime/tools')
from analyze import Elf,load_toml; from imports import parse_imports
e=Elf('EBOOT.elf',base=0x08804000); imp=parse_imports(e)
nm={int(a,16):b for a,b in re.findall(r'\{0x([0-9a-fA-F]{8})u?,\s*"(\w+)"\}',open('recomp/runtime/src/rt/nid_names.h').read())}
F=sorted(f['addr'] for f in load_toml('functions.toml')['functions']); import bisect
t=e.sec('.text'); b=e.read_at_vaddr(t['addr'],t['size']); W=struct.unpack('<%dI'%(len(b)//4),b[:len(b)//4*4])
C={}
for i,w in enumerate(W):
    if w>>26 in(2,3):
        v=0x08000000|((w&0x3ffffff)<<2); C.setdefault(v,[]).append(t['addr']+4*i)
def fn(a): return F[bisect.bisect_right(F,a)-1]
want=sys.argv[1].split(',')
for a,(l,n) in sorted(imp.items(),key=lambda x:x[1]):
    if any(w in nm.get(n,hex(n)) or w==l for w in want):
        cs=C.get(a,[]); print(l,nm.get(n,hex(n)),hex(a),'calls',len(cs),' '.join('%x(in %x)'%(c,fn(c)) for c in cs[:6]))
        for c in cs[:3]:
            f=fn(c); print('     callers of',hex(f),[hex(x) for x in C.get(f,[])[:6]])
            i=(c-t['addr'])//4; r=[]
            for w in W[i-8:i+2]:
                if w>>26==9 and (w>>21)&31==0: r.append('r%d=%d'%((w>>16)&31,(w&0xffff)-(0x10000 if w&0x8000 else 0)))
            if r: print('     args',r)
