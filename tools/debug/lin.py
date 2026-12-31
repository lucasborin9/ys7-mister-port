# lin.py from to: translated code by address, whatever function it is in
import re,sys,os
os.chdir(os.path.expanduser('~/ys7-mister/gate1')); a,b=int(sys.argv[1],16),int(sys.argv[2],16)
names={int(x,16):n for x,n in re.findall(r'\{0x([0-9a-fA-F]{8})u?,\s*"(\w+)"\}',open('../rt/nid_names.h').read())}
t=open('g2/recomp.c').read(); imp={x:names.get(int(n,16),l) for x,l,n in re.findall(r'void f_(\w+)\(CpuState \*s\) \{  /\* import: (\S+) nid 0x(\w+)',t)}
cur=0; seen={}
for l in t.split('\n'):
    m=re.search(r'sr_begin\(s, 0x(\w+)u',l)
    if m:
        cur=int(m[1],16)
    if a<=cur<b and not l.startswith(('void','}')):
        k=(cur,re.sub(r'\s+',' ',l)); 
        if k in seen: continue
        seen[k]=1; l=re.sub(r'sr_begin\(s, 0x(\w+)u, \w+\);',lambda q:q[1][-6:]+':',l); l=re.sub(r' ?sr_end\([^;]*\);','',l).replace('s->r[','r[').replace('0x000000','').replace('0xffff','-')
        l=re.sub(r'f_(\w{8})\(s\);',lambda q:'CALL '+imp.get(q[1],q[1]),l)
        if l.strip() and not re.match(r'\s*\w{6}:\s*(\(void\)0;)?\s*$',l): seen[k]=re.sub(r'\s+',' ',l)
for k,v in sorted(((k,v) for k,v in seen.items() if v!=1),key=lambda x:x[0][0]): print(v)
