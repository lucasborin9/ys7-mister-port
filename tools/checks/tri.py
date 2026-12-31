# triangles that lie on one drawn before in the same part (same 3 corners within 6/256 px): identical, only turned, or with other values.
# Both 'turned' and 'values' have to be 0: the core rounds from a triangle's first corner, so the same corners in another order can lie one step deeper.
# 'nearer': the upper layer is closer, which is right (pnd_state moves layers that do not write depth by 32 steps, enough for corners 1/256 pixel apart)
import sys,struct,glob,os
src=open(os.path.dirname(os.path.abspath(__file__))+'/hit.py').read().split("r=open(run")[0]
for run in sys.argv[1:]:
    sys.argv=['x',run,'0','0']; exec(src)
    r=open(run+'/ring.bin','rb').read(); r=struct.unpack('<%dI'%(len(r)//4),r); i=0; N={0:1,1:2,2:4,3:1,4:1,5:3,6:9,7:4}; dn=0; seen={}; C={'same':0,'turned':0,'values':0,'nearer':0}; ex=[]; part=0; reg={}
    while i<len(r):
        op=r[i]>>24
        if op==1: reg[r[i]&255]=r[i+1]
        if op==7: seen={}; part+=1
        if op==2:
            dn+=1; n=r[i+2]; ix=struct.unpack('<%dH'%n,rd(r[i+3],n*2)) if not r[i]>>16&1 and reg.get(3,0)&1 else []
            for k in range(0,len(ix),3):
                v=[struct.unpack('<iiIfI',rd(r[i+1]+j*32,20)) for j in ix[k:k+3]]; v=[(a[0],a[1],a[2]&0xffffff,a[3]) for a in v]; key=tuple(sorted((a[0]+128>>8,a[1]+128>>8) for a in v)); hit=0
                for e,u in seen.get(key,[]):
                    if e==dn: continue
                    for t in range(3):
                        w=u[t:]+u[:t]
                        if all(abs(a[0]-b[0])<=6 and abs(a[1]-b[1])<=6 and abs(a[2]-b[2])<200 and abs(a[3]/b[3]-1)<1e-4 for a,b in zip(v,w)):
                            q='values' if any(a[2]>b[2] or (a[:2]!=b[:2] and b[2]-a[2]<24) for a,b in zip(v,w)) else 'turned' if t and any(b[2]-a[2]<4 for a,b in zip(v,w)) else 'nearer' if any(a[2]<b[2] for a,b in zip(v,w)) else 'turned' if t else 'same'; hit=1; C[q]+=1
                            if q=='values' and len(ex)<4: ex.append((part,e,dn,[(a[0]/256,a[1]/256,[x-y for x,y in zip(a[:3],b[:3])],a[3]/b[3]-1) for a,b in zip(v,w)]))
                            break
                    if hit: break
                if reg.get(3,0)&16: seen.setdefault(key,[]).append((dn,v))      # only what writes depth can hide something
        i+=N.get(op,1)
    print(run,C); [print('   ',e) for e in ex]
