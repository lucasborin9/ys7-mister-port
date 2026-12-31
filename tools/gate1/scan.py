# Every file: extension/magic summary, plus a raw search for module headers (~PSP, ELF, ~SCE, module names)
import sys,re,collections; sys.path.insert(0,'recomp/tools')
from iso_info import Iso
iso=Iso(sys.argv[1]); c=collections.defaultdict(lambda:[0,0,collections.Counter()]); hits=[]
pat=re.compile(rb'~PSP|\x7fELF|~SCE|\.prx|\.PRX|PSAR')
for p,l,s in iso.walk():
    ext=p.rsplit('.',1)[-1].lower() if '.' in p.rsplit('/',1)[-1] else '(none)'
    d=iso.read(l,s); e=c[ext]; e[0]+=1; e[1]+=s; e[2][d[:4]]+=1
    for m in pat.finditer(d): hits.append((p,m.start(),d[max(0,m.start()-20):m.end()+30]))
for k,v in sorted(c.items(),key=lambda x:-x[1][1]): print(k,v[0],v[1],v[2].most_common(4))
print(len(hits))
for h in hits[:40]: print(h)
