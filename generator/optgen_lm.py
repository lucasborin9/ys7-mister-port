#!/usr/bin/env python3
"""optgen2.py <gen> <gen-opt2> [hot-list]: second optimiser for the generated C, same results.
Guest registers live in C locals.  A whole-program analysis decides which ones a function must load, store before
a call or a return, and reload after a call:
  S registers (r16-r23, r26-r31, f20-f31): always written back before calls, returns and yields.
  T registers (the rest): written back only where some later code can read them.
VFPU prefixes that are constant in a straight line are resolved here."""
import os,re,sys
from collections import defaultdict
src,dst=sys.argv[1:3]; hot=[l.split()[0] for l in open(sys.argv[3])] if len(sys.argv)>3 else []
os.makedirs(dst,exist_ok=True)
HI,LO,FC=32,33,34; F0=35; V0=67; NREG=195; ALL=(1<<NREG)-1
def B(*a):
    m=0
    for x in a: m|=1<<x
    return m
S=B(*range(16,24),*range(26,32),*[F0+i for i in range(20,32)]); T=ALL&~S&~1; VALL=((1<<128)-1)<<V0
ABIARG=B(*range(4,12),*range(F0+12,F0+20)); ABIRET=B(2,3,F0,F0+1)
HLEARG=B(*range(4,12)); HLEKILL=B(1,2,*range(4,16),24,25,HI,LO); RET=B(2,3,F0,F0+1)
REG=re.compile(r"s->(?:(r|fi|f|vi|v)\[(\d+)\]|(hi|lo|fpcond)\b)(\s*=(?!=))?")
def rid(m):
    k,n=m.group(1),m.group(2)
    if k is None: return {'hi':HI,'lo':LO,'fpcond':FC}[m.group(3)]
    n=int(n); return n if k=='r' else (F0+n if k[0]=='f' else V0+n)
def lname(i): return f"R{i}" if i<32 else 'HI' if i==HI else 'LO' if i==LO else 'FC' if i==FC else f"F{i-F0}" if i<V0 else f"V{i-V0}"
def sname(i): return f"s->r[{i}]" if i<32 else 's->hi' if i==HI else 's->lo' if i==LO else 's->fpcond' if i==FC else f"s->f[{i-F0}]" if i<V0 else f"s->v[{i-V0}]"
def bits(m):
    while m:
        l=m&-m; yield l.bit_length()-1; m^=l
def loads(m): return ' '.join(f"{lname(i)} = {sname(i)};" for i in bits(m))
def stores(m): return ' '.join(f"{sname(i)} = {lname(i)};" for i in bits(m))
C=['0.0f','1.0f','2.0f','0.5f','3.0f','(1.0f/3.0f)','0.25f','(1.0f/6.0f)']
EAT="s->vfpuCtrl[0]=0xe4u; s->vfpuCtrl[1]=0xe4u; s->vfpuCtrl[2]=0u;"
RD=re.compile(r"sr_vread(_i)?\((\w+),s,\(const uint8_t\[\]\)\{([\d,]+)\},(\d)(?:,([^;]*))?\);")
WR=re.compile(r"sr_vwrite(_i)?\(s,\(const uint8_t\[\]\)\{([\d,]+)\},(\w+),(\d)(?:,([^;]*))?\);")
st=defaultdict(int)
POISON=os.environ.get('POISON')=='1'   # checking build, see patch_gtest.py
def rd(m,p):
    d=m.group(2); ix=m.group(3).split(','); n=int(m.group(4))
    if p==0xe4: return ' '.join(f"{d}[{i}]=s->v[{ix[i]}];" for i in range(n))
    o=[]
    for i in range(n):
        r=p>>2*i&3; a=p>>(8+i)&1; c=p>>(12+i)&1; g=p>>(16+i)&1
        e=C[r+4*a] if c else (f"s->v[{ix[r]}]" if r<n else '0.0f')
        if not c and a: e=f"sr_fabs({e})"
        if g: e=f"sr_fneg({e})"
        o.append(f"{d}[{i}]={e};")
    return ' '.join(o)
def wr(m,p):
    d=m.group(3); ix=m.group(2).split(','); n=int(m.group(4)); o=[]
    for i in range(n):
        if p>>(8+i)&1: continue
        q=p>>2*i&3; e=f"{d}[{i}]"
        if q==1: e=f"sr_clampi({e},0.0f)"
        elif q==3: e=f"sr_clampi({e},-1.0f)"
        o.append(f"s->v[{ix[i]}]={e};")
    return ' '.join(o)
MUL=re.compile(r"\{ float _a=(s->f\[\d+\]),_b=(s->f\[\d+\]); if\(\(isinf\(_a\).*? s->fi\[(\d+)\]=0x7fc00000u; else s->f\[\d+\]=_a\*_b; \}")
CMP=re.compile(r"\{ float _a=(s->f\[\d+\]),_b=(s->f\[\d+\]); int _u=.*?s->fpcond = \(\(_u&&\((\d+)&1\).*?\}")
OPS={0:'0u',1:'(__builtin_isunordered(a,b)?1u:0u)',2:'(a==b?1u:0u)',3:'(!(a<b||a>b)?1u:0u)',4:'(a<b?1u:0u)',5:'(!(a>=b)?1u:0u)',6:'(a<=b?1u:0u)',7:'(!(a>b)?1u:0u)'}
MEMR=re.compile(r"MEM_(R|W)(8|16|32)\(\(?(s->r\[\d+\]|0u) \+ (0x[0-9a-f]+u|0)\)?(?=[,)])")
def expand(t):
    """register-free rewrites of one statement"""
    t=MUL.sub(lambda m:f"s->f[{m.group(3)}] = sr_fmul({m.group(1)},{m.group(2)});",t)
    def c(m):
        e=OPS[int(m.group(3))&7]; st['cmp']+=1
        return "{ float a="+m.group(1)+",b="+m.group(2)+"; s->fpcond = "+e+"; }"
    return CMP.sub(c,t)
def final(t):
    """registers to locals"""
    t=re.sub(r"s->(f|v)i\[(\d+)\] = MEM_R32\(",r"s->\1[\2] = MEM_RF(",t)
    t=re.sub(r"MEM_W32\(((?:[^,()]|\([^()]*\))*), s->(f|v)i\[(\d+)\]\)",r"MEM_WF(\1, s->\2[\3])",t)
    def g(m):
        o=int(m.group(4),16); return f"G_{m.group(1)}{m.group(2)}({m.group(3)},{o-(1<<32) if o>>31 else o}"
    # with an inner bracket pair, then without: the call's own closing bracket always stays
    t=re.sub(r"MEM_(R|W)(8|16|32|F)\(\((s->r\[\d+\]) \+ (0x[0-9a-f]+)u\)(?=[,)])",g,t)
    t=re.sub(r"MEM_(R|W)(8|16|32|F)\((s->r\[\d+\]) \+ (0x[0-9a-f]+)u(?=[,)])",g,t)
    t=re.sub(r"s->(f|v)i\[(\d+)\] ?= ?([^;=][^;]*);",lambda m:f"{m.group(1).upper()}{m.group(2)} = sr_i2f({m.group(3)});",t)
    t=re.sub(r"s->(f|v)i\[(\d+)\]",lambda m:f"sr_f2i({m.group(1).upper()}{m.group(2)})",t)
    return REG.sub(lambda m:lname(rid(m))+(m.group(4) or ''),t)
class N:   # k: S stmt, L label, Y yield, C call, D dispatch, X raw vfpu, R return, G goto, B branch-if-_cN to body end, H hook, P syscall
    __slots__=('k','t','u','d','tg','succ','nd','vn','up','rq','live','st','ld','dead','line')
    def __init__(o,k,t='',u=0,d=0,tg=None): o.k=k;o.t=t;o.u=u;o.d=d;o.tg=tg;o.succ=();o.nd=0;o.live=0;o.st=0;o.ld=0;o.dead=False
def ud(t):
    u=d=0; cond=t.startswith('if (s->r') or 'if (((s->vfpuCtrl[3]' in t
    for m in REG.finditer(t):
        b=1<<rid(m)
        if m.group(4): d|=b; u|=b if t.startswith('if (s->r') else 0
        else: u|=b
    if 'if(_b!=0)' in t or 'if (_b!=0)' in t: pass    # division: both arms write hi and lo
    return u,d
BE=re.compile(r"sr_begin\(s, 0x[0-9a-f]+u, 0x[0-9a-f]+u\);"); EN=re.compile(r"sr_end\(s, (?:[^;]*)\);")
def strip(l): return EN.sub('',BE.sub('',l)).strip()
import marshal
class Store(dict):
    """functions as compact records in one file; a small number of recent ones stay open"""
    def __init__(s): super().__init__(); s.fh=open(os.path.join(dst,'nodes.tmp'),'w+b'); s.last=(None,None); s.imp={}
    def __setitem__(s,k,ns):
        if ns is None or isinstance(ns,str): return
        if not ns or isinstance(ns[0],str): s.imp[k]=ns; dict.__setitem__(s,k,None); return
        ix={id(n):j for j,n in enumerate(ns)}
        b=marshal.dumps([(n.k,n.t,n.u,n.d,ix[id(n.tg)] if isinstance(n.tg,N) else n.tg,tuple(n.succ),n.dead) for n in ns])
        s.fh.seek(0,2); dict.__setitem__(s,k,(s.fh.tell(),len(b))); s.fh.write(b); s.last=(None,None)
    def __getitem__(s,k):
        if k in s.imp: return s.imp[k]
        if s.last[0]==k: return s.last[1]
        at,n=dict.__getitem__(s,k); s.fh.seek(at); ns=[]
        for k_,t,u,d,tg,su,dead in marshal.loads(s.fh.read(n)):
            q=N(k_,t,u,d,tg); q.succ=su; q.dead=dead; ns.append(q)
        for q in ns:
            if q.k=='B': q.tg=ns[q.tg]
        s.last=(k,ns); return ns
funcs=Store(); order=[]; fileof={}; imports=set()
def stmt(ns,t,px):
    """px: [prefix state, pending prefix nodes]"""
    t=t.strip()
    if not t or t=='(void)0;' or t.endswith('*/ (void)0;'): return
    m=re.fullmatch(r"s->vfpuCtrl\[([012])\] = 0x([0-9a-f]+)u;",t)
    if m:
        n=N('S',t); ns.append(n); px[0][int(m.group(1))]=int(m.group(2),16); px[1].append(n); return
    if 'sr_vfpu_ext(' in t:
        w=int(re.search(r'0x([0-9a-f]+)',t).group(1),16)
        if px[2] and px[0]==[0xe4,0xe4,0] and not px[1]:
            q=ext_text(w)
            if q: u,d=ud(q); ns.append(N('S',q,u,d)); st['ext_inline']+=1; return
        u,d=ext_ud(w); ns.append(N('X',t,u|d,d)); px[0]=[0xe4,0xe4,0]; px[1]=[]; px[2]=True; st['ext']+=1; return
    if EAT in t:
        if px[2]:                                   # prefixes known here
            t=t.replace(EAT,'').strip(); P=px[0]
            def val(e): return eval(re.sub(r's->vfpuCtrl\[(\d)\]',lambda q:str(P[int(q.group(1))]),e).replace('u',''))
            t=RD.sub(lambda q:rd(q,0xe4 if q.group(1) else val(q.group(5))),t); t=WR.sub(lambda q:wr(q,0 if q.group(1) else val(q.group(5))),t)
            if not re.search(r'vfpuCtrl\[[012]\]',t):
                for q in px[1]: q.k='Z'; q.t=''
                px[0]=[0xe4,0xe4,0]; px[1]=[]; u,d=ud(t); st['pfx' if P!=[0xe4,0xe4,0] else 'ident']+=1
                ns.append(N('S',t,u,d)); return
            st['odd']+=1; raise SystemExit('odd '+t)
        # unknown prefix: run on the CpuState
        u=d=0
        for q in RD.finditer(t): u|=B(*[V0+int(i) for i in q.group(3).split(',')])
        for q in WR.finditer(t): d|=B(*[V0+int(i) for i in q.group(2).split(',')])
        u2,d2=ud(RD.sub('',WR.sub('',t))); u|=u2; d|=d2
        ns.append(N('X',t,u|d,d)); st['generic']+=1; px[0]=[0xe4,0xe4,0]; px[1]=[]; px[2]=True; return
    t=RD.sub(lambda q:rd(q,0xe4),t); t=WR.sub(lambda q:wr(q,0),t)
    if re.search(r'vfpuCtrl\[[012]\]|sr_v(read|write)\(',t): raise SystemExit('ctrl '+t)
    t=expand(t); u,d=ud(t); ns.append(N('S',t,u,d))
def vidx(reg,size):
    m=(reg>>2)&7; c=reg&3; tr=(reg>>5)&1
    if size==1: tr=0; row=(reg>>5)&3
    elif size==3: row=(reg>>6)&1
    else: row=(reg>>5)&2
    return [m*16+((row+i)&3)*4+c if tr else m*16+c*4+((row+i)&3) for i in range(size)]
def midx(reg,side,j,i):
    m=(reg>>2)&7; c=reg&3; tr=(reg>>5)&1; row=(reg>>6)&1 if side==3 else (reg>>5)&2
    return m*16+((row+i)&3)*4+((c+j)&3) if tr else m*16+((c+j)&3)*4+((row+i)&3)
def ext_text(w):
    op=w>>26; vd=w&127; vs=w>>8&127; vt=w>>16&127; n=((w>>7&1)|(w>>14&2))+1; jump=w>>21&31; sub=w>>16&31
    if op==0x3c and n>1 and (16<=jump<=19 or (jump==28 and not w>>16&15)):
        k='' if jump==28 else f"*_t"; a=[(j,i) for j in range(n) for i in range(n)]
        return '{ float '+('' if jump==28 else f"_t=s->v[{vidx(vt,1)[0]}],")+','.join(f"_m{j}{i}=s->v[{midx(vs,n,j,i)}]{k}" for j,i in a)+'; '+' '.join(f"s->v[{midx(vd,n,j,i)}]=_m{j}{i};" for j,i in a)+' }'
    if op==0x34 and jump==2 and sub in(6,7):
        return '{ float _d=0.0f; '+' '.join(f"_d+=s->v[{i}];" for i in vidx(vs,n))+(f" _d/={n}.0f;" if sub==7 else '')+f" s->v[{vidx(vd,1)[0]}]=_d; }}"
    if op==0x34 and jump==1 and sub==3 and n==1:
        return f"{{ extern uint32_t sr_vrnd_next(CpuState *); s->vi[{vidx(vd,1)[0]}] = (0x40000000u | (sr_vrnd_next(s) & 0x007FFFFFu)); }}"
def ext_ud(w):
    op=w>>26; vd=w&127; vs=w>>8&127; n=((w>>7&1)|(w>>14&2))+1
    if op!=0x34: return VALL,VALL
    return B(*[V0+i for i in vidx(vs,n)+vidx(vs,1)]),B(*[V0+i for z in(1,2,4) for i in vidx(vd,z)]+[V0+i for i in vidx(vd,3)])
def parse(name,lines):
    ns=[]; px=[[0xe4,0xe4,0],[],True]; i=0; bn=0
    while i<len(lines):
        l=lines[i].strip(); i+=1
        if not l: continue
        m=re.match(r"(L_\w+): ;$",l)
        if m:
            if px[1]: px[2]=False; px[1]=[]; st['lab']+=1
            ns.append(N('L',tg=m.group(1))); continue
        if l=='SR_YIELD(s);': ns.append(N('Y')); continue
        m=re.match(r"if \(sr_func_hook\(s, (0x\w+)\)\) return;",l)
        if m: ns.append(N('H',l,0,0)); continue
        m=re.match(r"\{ uint32_t _c = \((.*)\);$",l)
        if m:
            always=m.group(1)=='0u == 0u'; bn+=1; c=expand(m.group(1))
            if not always: u,_=ud(c); ns.append(N('S',f"_c{bn} = {c};",u,0)); 
            while True:
                l=lines[i].strip(); i+=1
                q=re.match(r"if \(_c\) \{ (.*?) ?(SR_YIELD\(s\); )?goto (L_\w+); \} \}$",l)
                if q: break
                assert BE.match(l),l
                stmt(ns,strip(l),px)
            if px[1]: st['pend_branch']+=1; px[2]=False; px[1]=[]
            b=None
            if not always: b=N('B',f"_c{bn}"); ns.append(b)
            if q.group(1): stmt(ns,strip(q.group(1)),px)
            if q.group(2): ns.append(N('Y'))
            ns.append(N('G',tg=q.group(3)))
            if b is not None: e=N('E'); ns.append(e); b.tg=e
            continue
        m=re.match(r"(f_\w+)\(s\);( return;)?$",l)
        if m:
            if px[1]: px[2]=False; px[1]=[]; st['pend_call']+=1
            ns.append(N('C',tg=m.group(1)))
            if m.group(2): ns.append(N('R',tg='tail'))
            continue
        m=re.match(r"\{ uint32_t _t = s->r\[(\d+)\]; dispatch\(s, _t\);( return;)? \}$",l) or re.match(r"dispatch\(s, (0x\w+)\);()$",l)
        if m:
            if px[1]: px[2]=False; px[1]=[]
            g=m.group(1); ns.append(N('D',g if g.startswith('0x') else None,0 if g.startswith('0x') else 1<<int(g)))
            if not g.startswith('0x'): ns[-1].t=f"R{g}"
            if m.group(2): ns[-1].tg='jump'; ns.append(N('R',tg='tail'))
            continue
        if l=='return;': ns.append(N('R')); continue
        m=re.match(r"goto (L_\w+);",l)
        if m: ns.append(N('G',tg=m.group(1))); continue
        assert BE.match(l) or l.startswith('if (sr_patch_on['),(name,l)
        stmt(ns,strip(l),px)
    if not ns or ns[-1].k not in 'RG': ns.append(N('R'))
    # successors, unreachable code out
    pos={n.tg:j for j,n in enumerate(ns) if n.k=='L'}; idx={id(n):j for j,n in enumerate(ns)}
    for j,n in enumerate(ns):
        n.succ=() if n.k=='R' else (pos[n.tg],) if n.k=='G' else (j+1,idx[id(n.tg)]) if n.k=='B' else (j+1,)
    seen=set(); w=[0]
    while w:
        j=w.pop()
        if j in seen: continue
        seen.add(j); w+=ns[j].succ
    for j,n in enumerate(ns):
        if j not in seen: n.dead=True; st['unreach']+=1
    return ns
# Ys Seven: the VFPU control register as a value is not supported here; no call, jump or pointer leads to these: they stop the program
TRAP={'f_08a1d80c','f_08a1da38','f_08a1db2c'}
for f in sorted(os.listdir(src)):
    if not re.match(r'recomp_\d+\.c$',f): continue
    cur=None
    for l in open(os.path.join(src,f)):
        l=l.rstrip('\n')
        # lv.q/sv.q: the low two bits of the instruction are a register bit and a cache hint, not part of the offset, which the
        # recomp's generator adds (three sv.q in f_08bfdca8 wrote a matrix one byte off; a bus error on the ARM)
        l=re.sub(r'(0x[df]8[0-9a-f]{6}u\); \{ uint32_t _a = \(s->r\[\d+\] \+ 0x[0-9a-f]{7})([0-9a-f])u',lambda m:m[1]+'%xu'%(int(m[2],16)&12),l)
        m=re.match(r"void (f_\w+)\(CpuState \*s\) \{(.*)",l)
        if m: cur=m.group(1); buf=[]; order.append(cur); fileof[cur]=f; imp='import' in m.group(2); continue
        if cur and l=='}':
            if imp: imports.add(cur); funcs[cur]=[q for q in buf if 'sr_syscall' in q]
            elif cur in TRAP: imports.add(cur); funcs[cur]=['{ extern void ys7_trap(uint32_t); ys7_trap(0x%su); }'%cur[2:]]
            else: funcs[cur]=parse(cur,buf)
            cur=None; continue
        if cur: buf.append(l)
print(len(order),'functions',len(imports),'imports',dict(st)); sys.stdout.flush()
real=[f for f in order if f not in imports]
# ---- whole-program facts
hook=set()
MAY={f:0 for f in order}; own={}; callees={}
class Blk: __slots__=('s','succ','lin')
def mkblocks(f):
    ns=funcs[f]; live=[j for j,n in enumerate(ns) if not n.dead]
    lead={live[0]}
    for j in live:
        n=ns[j]
        if n.k in 'BGR' or len(n.succ)>1:
            for q in n.succ: lead.add(q)
            if j+1<len(ns): lead.add(j+1)
        if n.k in 'LE': lead.add(j)
    lead=sorted(q for q in lead if q<len(ns)); at={q:i for i,q in enumerate(lead)}; bl=[]
    for i,q in enumerate(lead):
        e=lead[i+1] if i+1<len(lead) else len(ns); b=Blk(); b.s=[]; b.lin=0; last=None; u=d=0
        for j in range(q,e):
            n=ns[j]
            if n.dead: continue
            last=n
            if n.k in 'CDR':
                if u or d: b.s.append(('U',u,d)); u=d=0
                b.s.append((n.k,n.tg,n.u))
            else: u|=n.u&~d; d|=n.d if n.k!='X' and n.k!='H' else 0
        if u or d: b.s.append(('U',u,d))
        b.succ=[at[x] for x in last.succ] if last is not None else []; bl.append(b)
    return bl
callers=defaultdict(set); blocks={}
for f in real:
    d=0; cs=set(); al=any(n.k=='H' for n in funcs[f])
    if al: hook.add(f)
    for n in funcs[f]:
        if n.dead: continue
        d|=n.d
        if n.k=='C': cs.add(n.tg)
        if n.k=='D': al=True
    own[f]=ALL if al else d; callees[f]=cs; blocks[f]=mkblocks(f)
    for c in cs: callers[c].add(f)
for f in imports: MAY[f]=ALL
for f in real: MAY[f]=own[f]
ch=True
while ch:
    ch=False
    for f in reversed(real):
        m=MAY[f]
        for c in callees[f]: m|=MAY[c]
        if m!=MAY[f]: MAY[f]=m; ch=True
print('leaf-ish functions (known effects)',sum(1 for f in real if MAY[f]!=ALL)); sys.stdout.flush()
# block form: nodes merged into (use,def) runs
# definitely written on every return
ABIKILL=T&~ABIRET&~B(HI,LO,FC)&~VALL | VALL
SITES={}; ABIKILL0=ABIKILL
if os.environ.get('ABIDEAD')!='1': ABIKILL=0   # a proven read after a computed call always counts
MUST={f:ALL for f in order}
for f in imports: MUST[f]=HLEKILL
def must(f):
    if f in hook: return 0
    bl=blocks[f]; IN=[None]*len(bl); IN[0]=0; out=ALL; w=[0]
    while w:
        i=w.pop(); m=IN[i]; ended=False
        for k,a,b in bl[i].s:
            if k=='U': m|=b
            elif k=='C': m|=MUST[a]
            elif k=='D' and a!='jump': m|=ABIKILL
            elif k=='R': ended=True
        for q in bl[i].succ:
            n=m if IN[q] is None else IN[q]&m
            if n!=IN[q]: IN[q]=n; w.append(q)
        bl[i].lin=m
    for i,b in enumerate(bl):
        if IN[i] is not None and any(k=='R' for k,_,_ in b.s): out&=b.lin
    return out
w=list(real); inw=set(w)
while w:
    f=w.pop(); inw.discard(f); m=must(f)
    if m!=MUST[f]:
        MUST[f]=m
        for c in callers[f]:
            if c not in inw: inw.add(c); w.append(c)
print('must done'); sys.stdout.flush()
# T registers read at entry (EL), and possibly read after return (OUT)
EL={f:0 for f in order}; OUT={f:RET for f in order}
ELA={f:0 for f in order}
for f in imports: ELA[f]=HLEARG
for f in hook: ELA[f]=HLEARG|B(F0+12,F0+13,F0+14,F0+15)
OUTD=RET
def OUTD_J(o):
    global OUTD
    OUTD|=o&T; return 0
rnd=0; todo=set(real)
while todo:
    rnd+=1; nxt=set(); outd0=OUTD
    for f in real:
        if f not in todo: continue
        bl=blocks[f]; n=len(bl); lin=[0]*n; lia=[0]*n
        ch=True
        while ch:
            ch=False
            for i in range(n-1,-1,-1):
                b=bl[i]; L=A=0
                for q in b.succ: L|=lin[q]; A|=lia[q]
                for k,a,u in reversed(b.s):
                    if k=='U': L=(L&~u)|a; A&=~u
                    elif k=='R': L=OUT[f]; A=0
                    elif k=='C':
                        if L&T&MAY[a]&~OUT[a]:
                            if len(sys.argv)>4 and MAY[a]!=ALL and L&T&MAY[a]&~OUT[a]&~VALL and rnd<3 and st['dbg']<40: st['dbg']+=1; print('live',f,'->',a,[lname(x) for x in bits(L&T&MAY[a]&~OUT[a])][:20])
                            if len(sys.argv)>4 and MAY[a]==ALL and L&T&~ABIRET&~OUT[a] and rnd<3 and st['dbg2']<60: st['dbg2']+=1; print('LIVE',f,'->',a,[lname(x) for x in bits(L&T&~OUT[a])][:20])
                            OUT[a]|=L&T&MAY[a]
                            if a not in imports: nxt.add(a)
                        L=(L&~MUST[a])|EL[a]; A=(A&~MAY[a])|ELA[a]
                    else:
                        if a=='jump': OUTD_J(OUT[f]); L=u; A=T
                        else:
                            if L&ABIKILL0: SITES[f]=L&ABIKILL0
                            L=(L&~ABIKILL)|u; A=ABIARG
                L&=T; A&=T&~L
                if L!=lin[i] or A&~lia[i]: lin[i]|=L; lia[i]|=A; ch=True
        e=lin[0]|EL[f]; ea=lia[0]|ELA[f]
        if e!=EL[f] or ea!=ELA[f]:
            EL[f]=e; ELA[f]=ea; nxt|=callers[f]
    if OUTD!=outd0:
        for f in real:
            if OUTD&~OUT[f]: OUT[f]|=OUTD; nxt.add(f)
    todo=nxt
for f in real:
    if EL[f]&VALL and len(sys.argv)>4: print(f,[lname(i) for i in bits(EL[f]&VALL)][:12])
print('liveness rounds',rnd,'live after jump tables',bin(OUTD).count('1'),[lname(i) for i in bits(OUTD)][:40]); sys.stdout.flush()
print('proven reads across computed calls in',len(SITES),'functions'); print(' '.join(f+':'+','.join(lname(i) for i in list(bits(m))[:6]) for f,m in list(SITES.items())[:40]))
blocks.clear(); callers.clear()
tot=defaultdict(int)
def emit(f):
    ns=funcs[f]; J=[j for j,n in enumerate(ns) if not n.dead]; isC='CD'
    preds=defaultdict(list)
    for j in J:
        for q in ns[j].succ: preds[q].append(j)
    def eff(n): return (EL[n.tg]|ELA[n.tg],MAY[n.tg],MUST[n.tg]) if n.k=='C' else (T,ALL,0) if n.tg=='jump' else (ABIARG,ALL,ABIKILL)
    # liveness of T (real uses only)
    live={j:0 for j in J}      # live-in
    def lout(j):
        L=0
        for q in ns[j].succ: L|=live.get(q,0)
        return L
    out=(OUT[f]&T)|S; SD=S
    # dirty (forward) needs the stores, the stores need liveness: S first
    dirtyS={}; 
    def fwd(stf):
        D={j:0 for j in J}; w=list(reversed(J)); iw=set(w)
        while w:
            j=w.pop(); iw.discard(j); n=ns[j]; d=D[j]
            o=stf(j,n,d)
            for q in n.succ:
                if o&~D[q]:
                    D[q]|=o
                    if q not in iw: iw.add(q); w.append(q)
        return D
    # T liveness including calls
    def back(extra):
        for j in J: live[j]=0
        w=list(J); iw=set(w)
        while w:
            j=w.pop(); iw.discard(j); n=ns[j]; L=lout(j)
            if n.k=='R': L=0 if n.tg=='tail' else OUT[f]&T
            elif n.k in isC:
                e,m,mu=eff(n); L=(L&T&~mu)|((EL[n.tg] if n.k=='C' else 0)&T)|n.u|(L&S&~m)
            elif n.k=='X': L=L|n.u
            elif n.k=='H': pass
            else: L=(L&~n.d)|n.u
            L|=extra.get(j,0)
            if L!=live[j]:
                live[j]=L
                for q in preds[j]:
                    if q not in iw: iw.add(q); w.append(q)
    # tail returns: what the caller needs goes through the callee
    back({})
    def stepS(j,n,d):
        if n.k in 'CDR': return 0
        if n.k=='X': return d&~n.u
        return (d|n.d)
    DS=fwd(lambda j,n,d:stepS(j,n,d)&S)
    glob=dict(live)
    for _ in range(1):
        # T stores: before a call what the callee or later code reads back from the CpuState
        def gout(j):
            L=0
            for q in ns[j].succ: L|=glob.get(q,0)
            return L
        def need(j,n,d):
            if n.k=='R': return 0 if n.tg=='tail' else d&(S|OUT[f])
            if n.k in isC:
                e,m,mu=eff(n); after=gout(j)
                if n.succ and ns[n.succ[0]].k=='R' and ns[n.succ[0]].tg=='tail': after|=OUT[f]&T
                return d&(S|e|(m&~mu&after))
            if n.k=='X': return d&n.u
            return 0
        def step(j,n,d):
            nd=need(j,n,d)
            if n.k in isC: return (d&~nd)&~eff(n)[1]
            if n.k=='X': return d&~n.d
            if n.k=='H': return 0
            return d|n.d
        D=fwd(step); ex={}
        for j in J:
            n=ns[j]; ex[j]=need(j,n,D[j])
            if n.k=='Y': ex[j]=D[j]&(S|gout(j))
        break
    glob=dict(live)
    def back2():
        for j in J: live[j]=0
        w=list(J); iw=set(w)
        while w:
            j=w.pop(); iw.discard(j); n=ns[j]; L=lout(j)
            if n.k=='R': L=0
            elif n.k in isC: L=(L&~eff(n)[1])|n.u
            elif n.k=='H': L=0
            else: L=(L&~n.d)|n.u
            if n.k=='X': L&=~n.u
            L|=ex.get(j,0)
            if L!=live[j]:
                live[j]=L
                for q in preds[j]:
                    if q not in iw: iw.add(q); w.append(q)
    back2()
    # loads: at entry and after calls
    text=[]; used=0; nc=0; started=False; entry=[]
    ent=live[J[0]]
    # first point after a leading yield / hook
    k=0; pre=[]
    while k<len(J) and ns[J[k]].k in 'YH':
        pre.append('SR_YIELD(s);' if ns[J[k]].k=='Y' else ns[J[k]].t); k+=1
    first=live[J[k]] if k<len(J) else 0
    text+=pre
    if first: text.append(loads(first)); used|=first; tot['entry_loads']+=bin(first).count('1')
    for j in J[k:]:
        n=ns[j]; t=None
        if n.k=='S':
            # dead T results of plain loads and moves are left to the compiler
            t=final(n.t); used|=n.u|n.d
            if n.t.startswith('_c'): nc=max(nc,int(re.match(r'_c(\d+)',n.t).group(1)))
        elif n.k=='L': t=n.tg+': ;'
        elif n.k=='E': t='}'
        elif n.k=='B': t=f"if ({n.t}) {{"
        elif n.k=='G': t=f"goto {n.tg};"
        elif n.k=='Y':
            q=ex[j]; used|=q; t='SR_YIELD_(s, '+stores(q)+');'; tot['yield']+=1
        elif n.k in isC or n.k=='X':
            q=need(j,n,D[j]); used|=q; e,m,mu=eff(n) if n.k!='X' else (0,n.d,0)
            r=lout(j)&m; used|=r
            tot['call_st']+=bin(q).count('1'); tot['call_ld']+=bin(r).count('1'); tot['calls']+=1
            c=f"{n.tg}(s);" if n.k=='C' else f"SR_DISPATCH(s, {n.t});" if n.k=='D' else re.sub(r's->v\b','s->v',n.t)
            if n.k=='D' and n.t.startswith('R'): used|=n.u
            if POISON and n.k in isC and n.tg!='jump' and not (n.succ and ns[n.succ[0]].k=='R' and ns[n.succ[0]].tg=='tail'):
                x=m&T&~gout(j)
                if x: c+=' sr_poison(s, '+', '.join(hex(x>>64*i&(1<<64)-1)+'ull' for i in range(4))+');'
            t=(stores(q)+' ' if q else '')+c+(' '+loads(r) if r else '')
        elif n.k=='R':
            q=need(j,n,D[j]); used|=q; tot['ret_st']+=bin(q).count('1'); tot['rets']+=1; t=(stores(q)+' ' if q else '')+'return;'
        if t: text.append(t)
    decl=[]
    r=[lname(i) for i in bits(used&((1<<F0)-1))]; fl=[lname(i) for i in bits(used>>F0<<F0)]
    if r: decl.append('uint32_t '+', '.join(r)+';')
    if fl: decl.append('float '+', '.join(fl)+';')
    cs=sorted({int(x) for x in re.findall(r'^_c(\d+) =', '\n'.join(text),re.M)})
    if cs: decl.append('uint32_t '+', '.join(f'_c{i}' for i in cs)+';')
    return f"void {f}(CpuState *restrict s) {{\n  "+'\n  '.join(decl+text)+"\n}\n"
hotset=[f for f in dict.fromkeys(hot) if f in funcs and f not in imports]; hs=set(hotset); out=defaultdict(list)
hotb={}; was=None
def put(n,b): open(os.path.join(dst,n),'w').write('#include "recomp_prelude.h"\n'+'\n'.join(b))
for i,f in enumerate(order):
    if fileof[f]!=was:
        if was in out: put(was,out.pop(was))
        was=fileof[f]
    if f in imports: out[fileof[f]].append(f"void {f}(CpuState *s) {{ {funcs[f][0].strip()} }}\n"); continue
    b=emit(f)
    if f in hs: hotb[f]=b
    else: out[fileof[f]].append(b)
    if i%500==0: print('progress',i*100//len(order),flush=True)
NH=4; per=(len(hotset)+NH-1)//NH or 1
for i in range(0,len(hotset),per): out[f"recomp_hot{i//per}.c"]=[hotb[f] for f in hotset[i:i+per]]
for n,b in out.items(): put(n,b)
funcs.fh.close(); os.unlink(os.path.join(dst,'nodes.tmp'))
for h in('opt2.h','opt2w.h'): open(os.path.join(dst,h),'w').write(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),h)).read())
p=open(os.path.join(src,'recomp_prelude.h')).read(); p=p[:p.index('static inline uint32_t sr_to_w')]+'#include "opt2.h"\n'+p[p.index('static inline uint32_t sr_to_w'):].replace('sr_to_w(','sr_to_w_ref(',1)+'\n#include "opt2w.h"\n'
open(os.path.join(dst,'recomp_prelude.h'),'w').write(p)
open(os.path.join(dst,'recomp_tail.c'),'w').write(open(os.path.join(src,'recomp_tail.c')).read())
print(dict(tot))

import resource; print('peak memory %d MB'%(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss//1024))
