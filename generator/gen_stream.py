"""gen_stream.py <EBOOT.elf> <functions.toml> <out dir> --base=HEX --hooks=...
The recomp's codegen.py and split_recomp.py in one pass that keeps one function in memory instead of the whole 160 MB program
(the MiSTer has about 440 MB). codegen.py's own main() runs; only its list of lines is replaced by a writer that cuts the
files where split_recomp.py does. Same files, byte for byte (checked by check_gen.sh)."""
import os,re,sys,builtins,resource
import codegen
elf,toml,dst=sys.argv[1:4]; opts=sys.argv[4:]
BODY=re.compile(r"^void f_[0-9a-fA-F]+\(CpuState \*s\)\s*\{"); LIMIT=4*1024*1024; HEAD='#include "recomp_prelude.h"\n\n'
os.makedirs(dst,exist_ok=True)
for f in os.listdir(dst):
    if re.match(r'recomp_.*\.[ch]$',f): os.unlink(os.path.join(dst,f))
class Out(list):
    """append / extend as codegen's `out`; lines may hold newlines"""
    def __init__(s,first=()):
        super().__init__(); s.pre=[]; s.state=0; s.depth=0; s.cur=None; s.size=0; s.n=0; s.fh=None; s.tail=[]; s.extend(first)
    def extend(s,ls):
        for l in ls: s.append(l)
    def append(s,t):
        for l in t.split('\n'): s.line(l)
    def line(s,l):
        if s.state==0:
            if not BODY.match(l): s.pre.append(l); return
            p=re.sub(r"^static (?!inline)","static inline ","\n".join(s.pre),flags=re.M)
            open(os.path.join(dst,'recomp_prelude.h'),'w').write("#pragma once\n"+p+"\n"); s.pre=[]; s.state=1
        if s.state==2: s.tail.append(l); return
        if s.depth==0 and l.strip():
            if not BODY.match(l): s.state=2; s.tail.append(l); return
            s.cur=[]
        if s.cur is not None: s.cur.append(l)
        s.depth+=l.count('{')-l.count('}')
        if s.depth==0 and l.startswith('}'):
            b="\n".join(s.cur); s.cur=None
            if s.fh is None: s.fh=open(os.path.join(dst,f'recomp_{s.n:03d}.c'),'w'); s.fh.write(HEAD); s.fh.write(b)
            else: s.fh.write('\n'+b)
            s.size+=len(b)
            if s.size>=LIMIT: s.close(); print(f'{s.n} files',flush=True)
    def close(s):
        if s.fh: s.fh.write('\n'); s.fh.close(); s.fh=None; s.n+=1; s.size=0
    def done(s):
        if s.depth: raise SystemExit('unbalanced braces')
        s.close(); open(os.path.join(dst,'recomp_tail.c'),'w').write(HEAD+"\n".join(s.tail)+"\n"); print(s.n,'files and the table')
import inspect
src=inspect.getsource(codegen.main)
def r(a,b):
    global src
    assert src.count(a)==1,('codegen.py changed',a); src=src.replace(a,b)
r('    out = [\n','    out = Out([\n'); r('        SR_TO_W,\n        "",\n    ]\n','        SR_TO_W,\n        "",\n    ])\n')
r('    with open(args[1], "w", encoding="ascii", newline="\\n") as f:\n        f.write("\\n".join(out))\n','    out.done()\n')
codegen.Out=Out; exec(compile(src,'codegen.main','exec'),codegen.__dict__)
rc=codegen.main(['codegen',elf,os.path.join(dst,'x'),'--toml='+toml]+opts)
print('peak memory %d MB'%(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss//1024)); sys.exit(rc)
