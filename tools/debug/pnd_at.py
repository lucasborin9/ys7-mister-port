# pnd_at.py RUN X Y: every triangle of a captured frame (YS7_PNDCAP) that covers the pixel, with depth, texture and state
import sys,struct,glob,os
run,px,py=sys.argv[1],float(sys.argv[2])+.5,float(sys.argv[3])+.5
M={int(os.path.basename(f)[:8],16):open(f,'rb').read() for f in glob.glob(run+'/*.mem')}
def rd(a,n):
    for b,d in M.items():
        if b<=a<b+len(d): return d[a-b:a-b+n]
    return b'\0'*n
r=open(run+'/ring.bin','rb').read(); r=struct.unpack('<%dI'%(len(r)//4),r); i=0; N={0:1,1:2,2:4,3:1,4:1,5:3,6:9,7:4}; reg={}; tex=(0,0,0); fb=0; dn=0
while i<len(r):
    op=r[i]>>24
    if op==1: reg[r[i]&255]=r[i+1]
    if op==6 : tex=(r[i+1],r[i+2],r[i+4])
    if op==7: fb=r[i+1]; print('--- target %08x'%fb)
    if op==2:
        dn+=1; st=40 if r[i]>>16&1 else 32; n=r[i+2]; ix=struct.unpack('<%dH'%n,rd(r[i+3],n*2))
        for k in range(0,n,3):
            v=[struct.unpack('<iiIfIff',rd(r[i+1]+j*st,28)) for j in ix[k:k+3]]; P=[(p[0]/256,p[1]/256) for p in v]
            A=(P[1][0]-P[0][0])*(P[2][1]-P[0][1])-(P[2][0]-P[0][0])*(P[1][1]-P[0][1])
            if not A: continue
            w=[((P[(q+1)%3][0]-px)*(P[(q+2)%3][1]-py)-(P[(q+2)%3][0]-px)*(P[(q+1)%3][1]-py))/A for q in range(3)]
            if min(w)<0: continue
            q=sum(a*p[3] for a,p in zip(w,v)); s=sum(a*p[3]*p[5] for a,p in zip(w,v))/q; t=sum(a*p[3]*p[6] for a,p in zip(w,v))/q; z=sum(a*(p[2]&0xffffff) for a,p in zip(w,v))
            print('draw %d+%d fl%x z %06x s %.3f t %.3f depth %x blend %x mask %x at %x tex %08x w1 %x |'%(dn,k//3,r[i]>>16&155,int(z),s,t,reg.get(3,0),reg.get(9,0),reg.get(12,0),reg.get(8,0),*tex[:2]),' '.join('%.1f,%.1f z%06x w%.4g %08x s%.2f t%.2f;'%(p[0]/256,p[1]/256,p[2]&0xffffff,p[3],p[4],p[5],p[6]) for p in v))
    i+=N.get(op,1)
