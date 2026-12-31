# show.py f_addr...: the translated C of functions, without trace calls
import re,sys,glob,os
os.chdir(os.path.expanduser('~/ys7-mister/gate1'))
t=open('g2/recomp.c').read()
nm={a:b for a,b in re.findall(r'void f_(\w+)\(CpuState \*s\) \{  /\* import: (\S+ nid 0x\w+)',t)}
names={int(a,16):b for a,b in re.findall(r'\{0x([0-9a-fA-F]{8})u?,\s*"(\w+)"\}',open('../rt/nid_names.h').read())}
def nn(a): 
    x=nm.get(a); return names.get(int(x.split('0x')[1],16),x) if x else None
lim=int(os.environ.get('LIM','120'))
for a in sys.argv[1:]:
    m=re.search(r'void f_'+a+r'\(CpuState \*s\) \{\n.*?\n\}\n',t,re.S); print('=====',a)
    if not m: print('none'); continue
    o=[]
    for l in m.group(0).split('\n'):
        l=re.sub(r'sr_begin\(s, 0x(\w+)u, \w+\);',lambda q:q[1][-5:]+':',l); l=re.sub(r' ?sr_end\([^;]*\);','',l).replace('s->r[','r[').replace('0x000000','').replace('0xffff','-')
        l=re.sub(r'f_(\w{8})\(s\);',lambda q:'CALL '+(nn(q[1]) or q[1]),l)
        if l.strip() and not re.match(r'\s*\w{5}:\s*(\(void\)0;)?\s*$',l) : o.append(re.sub(r'\s+',' ',l))
    print('\n'.join(o[:lim]))
