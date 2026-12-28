# Translates the game's VU1 programs to C++. Every instruction's timing is worked out here: a node is a
# place in a program plus what is still in flight when it is reached.
import sys,collections
from univ import *
from vudis import lower as lname, upper as uname
DYN=0x69a
MASKLOI=0xFFFFFFFF00000000
def pairinfo(q):
    lo,up=q&0xffffffff,q>>32; P=dict(q=q,lo=lo,up=up,I=up>>31&1,E=up>>30&1); ur=[];uw=None;P['acc']=0
    op=up&63; dest=up>>21&15; fs=up>>11&31; ft=up>>16&31; fd=up>>6&31; bc=lambda c:8>>c
    P.update(ufs=fs,uft=ft,udest=dest); P['clip']=False
    if up>>27&7&~4: raise ValueError('M/D/T bit')
    if op<=0x2f:
        k=op; sp=False; ur=[(fs,dest)]; uw=(fd,dest)
        if op<=0x1b: ur.append((ft,bc(op&3)))
        elif op>=0x28: ur.append((ft,0xe if op==0x2e else dest))
    elif op>=0x3c:
        sp=True; k=(up&3)|(up>>4&0x7c)
        if k<=0xf or 0x18<=k<=0x1c or k==0x1e or 0x20<=k<=0x2a or 0x2c<=k<=0x2e:
            ur=[(fs,dest)]; P['acc']=dest
            if k<=0x1b: ur.append((ft,bc(k&3)))
            elif k>=0x28: ur.append((ft,0xe if k==0x2e else dest))
        elif 0x10<=k<=0x17 or k==0x1d: ur=[(fs,dest)]; uw=(ft,dest)
        elif k==0x1f: ur=[(fs,0xe),(ft,1)]; P['clip']=True
        elif k not in(0x2f,0x30): raise ValueError('upper')
    else: raise ValueError('upper')
    P['uk']=(sp,k); P['ur']=ur; P['uw']=uw if uw and uw[0] else None
    # lower
    n='loi' if P['I'] else lname(lo); P['ln']=n; dl=lo>>21&15; ls=lo>>11&31; lt=lo>>16&31; vs=ls&15; vt=lt&15; vd=lo>>6&15
    imm=((lo&0x7ff)^0x400)-0x400; r=[];w=None;vr=set();vw=set();lat=1;delay=False
    P.update(dl=dl,ls=ls,lt=lt,vs=vs,vt=vt,vd=vd,imm=imm); P['fdiv']=P['efu']=P['waitp']=P['kick']=False; P['br']=None
    if n=='lq': vr={vs}; w=(lt,dl)
    elif n=='sq': vr={vt}; r=[(ls,dl)]
    elif n=='ilw': vr={vs}; vw={vt}; lat=4
    elif n=='isw': vr={vs,vt}
    elif n in('iaddiu','isubiu'):
        P['imm']=(lo&0x7ff)|(lo>>10&0x7800); vr={vs}; vw={vt}; delay=True
    elif n in('fceq','fcand','fcor'): vw={1}
    elif n=='fcset': pass
    elif n=='fcget': vw={vt}
    elif n=='b': P['br']='b'
    elif n=='bal': P['br']='b'; vw={vt}
    elif n=='jr': P['br']='j'; vr={vs}
    elif n=='jalr': P['br']='j'; vr={vs}; vw={vt}
    elif n in('ibeq','ibne'): P['br']='c'; vr={vs,vt}
    elif n in('ibltz','ibgtz','iblez','ibgez'): P['br']='c'; vr={vs}
    elif n in('iadd','isub','iand','ior'): vr={vs,vt}; vw={vd}; delay=True
    elif n=='iaddi': P['imm']=((lo>>6&31)^16)-16; vr={vs}; vw={vt}; delay=True
    elif n=='move': r=[(ls,dl)]; w=(lt,dl)
    elif n=='mr32': r=[(ls,15)]; w=(lt,dl)
    elif n in('lqi','lqd'): vr={vs}; vw={vs}; w=(lt,dl); delay=True
    elif n in('sqi','sqd'): vr={vt}; vw={vt}; r=[(ls,dl)]; delay=True
    elif n=='div': P['fdiv']=True; r=[(ls,8>>(lo>>21&3)),(lt,8>>(lo>>23&3))]
    elif n=='waitq': P['fdiv']=True
    elif n=='mtir': r=[(ls,8>>(lo>>21&3))]; vw={vt}; delay=True
    elif n=='mfir': vr={vs}; w=(lt,dl)
    elif n=='ilwr': vr={vs}; vw={vt}; lat=4
    elif n=='iswr': vr={vs,vt}
    elif n=='mfp': w=(lt,dl)
    elif n in('xtop','xitop'): vw={vt}
    elif n=='xgkick': P['kick']=True; vr={vs}
    elif n in('eleng','erleng'): P['efu']=True; r=[(ls,0xe)]; P['elat']=18 if n=='eleng' else 24
    elif n=='esqrt': P['efu']=True; r=[(ls,8>>(lo>>21&3))]; P['elat']=12
    elif n=='waitp': P['efu']=P['waitp']=True
    elif n in('nop','loi'): pass
    else: raise ValueError('lower '+n)
    P['lr']=r; P['lw']=w if w and w[0] else None; P['vr']=sorted(vr-{0})[:2]; vw-={0}; P['vw']=min(vw) if vw else 0; P['vlat']=lat; P['delay']=delay and P['vw']!=0
    # upper result against what the lower half reads or writes
    P['suppress']=bool(P['uw'] and P['lw'] and P['uw'][0]==P['lw'][0])
    return P
CACHE={}
def info(q):
    if q not in CACHE: CACHE[q]=pairinfo(q)
    return CACHE[q]
# state: (vf ((reg,lane,rem)..), vi ((reg,rem)..), q rem or 0, p (rem..), efu rem, clip (rem..), backup reg)
CLEAN=((),(),0,(),0,(),0)
def aged(s,n):
    """-> new state, commits ('q','p'..)"""
    if not n: return s,[]
    c=[]; vf=tuple((r,l,t-n) for r,l,t in s[0] if t>n); vi=tuple((r,t-n) for r,t in s[1] if t>n); q=s[2]
    if q:
        if q<=n: c.append('q'); q=0
        else: q-=n
    p=[]
    for t in s[3]:
        if t<=n: c.append('p')
        else: p.append(t-n)
    return (vf,vi,q,tuple(p),max(0,s[4]-n),tuple(t-n for t in s[5] if t>n),s[6]),c
# ---- groups ------------------------------------------------------------------------------------------
def same(a,b): # equal apart from constants the game rewrites
    if a==b: return True
    if a>>32!=b>>32: return False
    if a>>63: return True
    x,y=a&0xffffffff,b&0xffffffff
    return x>>25==y>>25==8 and (x>>11&0x3ff)==(y>>11&0x3ff)
def buildgroups():
    S=[x for x in universe() if x[0]<DYN]; D=dumps(); have=[x for x in S if x[2]]
    runs=[]
    for s,e,v,n in have:
        if runs and runs[-1][1]==s: runs[-1][1]=e
        else: runs.append([s,e])
    G=[]; patched=set()
    for s,e in runs:
        cont=[]
        cand=[tuple(d[s:e]) for d in D]
        for c in cand:
            if not all(c): continue
            for k in cont:
                if all(same(a,b) for a,b in zip(c,k)):
                    for i,(a,b) in enumerate(zip(c,k)):
                        if a!=b and not a>>63: patched.add(s+i)
                    break
            else: cont.append(c)
        if not cont: # never loaded so far: take it from the game file
            c=[]
            for a,b,v,n in have:
                if s<=a and b<=e: c+=list(v[0])
            cont=[tuple(c)]
        G.append((s,e,cont))
    return G,patched
G,PATCHED=buildgroups()
if __name__=='__main__' and len(sys.argv)>1 and sys.argv[1]=='groups':
    for s,e,c in G: print(hex(s),hex(e),len(c))
    print('patched',[hex(x) for x in sorted(PATCHED)]); sys.exit()
# ---- nodes -------------------------------------------------------------------------------------------
class Node: pass
STATES={}; STATELIST=[]
def sid(s):
    if s not in STATES: STATES[s]=len(STATELIST); STATELIST.append(s)
    return STATES[s]
sid(CLEAN)
STARTS=sorted({s for s,e,c in G}|{(a+((lo&0x7ff)^0x400)-0x400+1)&2047 for d in dumps() for a in range(DYN,DYN+40) for lo in [d[a]&0xffffffff] if lo>>25==0x21})
def leaders(s,e,code):
    L=set(STARTS)
    for i,q in enumerate(code):
        P=info(q)
        if P['br'] in('b','c'): L.add((s+i+1+P['imm'])&2047)
        if P['br']: L.add(s+i+2)
    return {x for x in L if s<=x<e}
class Group:
    def __init__(g,s,e,code,index):
        g.s,g.e,g.code,g.index=s,e,code,index; g.nodes={}; g.order=[]; g.entries={}; g.work=[]; g.lead=leaders(s,e,code)
        g.returns=[s+i+2 for i,q in enumerate(code) if lname(q&0xffffffff) in('bal','jalr') and not q>>63]
        # places whose number is loaded into a register: where a register jump can land
        g.consts=sorted({info(q)['imm'] for q in code if info(q)['ln']=='iaddiu' and info(q)['vs']==0 and s<=info(q)['imm']<e})
    def node(g,pc,st,kd=False):
        if st[6]:
            P=info(g.code[pc-g.s]); keep=P['br'] in('c','j') and st[6] in P['vr']
            if not keep: st=st[:6]+(0,)
        key=(pc,st,kd)
        if key not in g.nodes:
            n=Node(); n.key=key; n.id=len(g.order); n.pc=pc; n.st=st; n.kd=kd; g.nodes[key]=n; g.order.append(n); g.work.append(n)
        return g.nodes[key]
    def entry(g,pc,st):
        n=g.node(pc,st); g.entries[(pc,sid(n.st))]=n; return n
DYNSEEN=set(); GROUPS=[]
def arrive(st): # a program came back to the list of calls: every stage can be next
    st=st[:6]+(0,)
    if st in DYNSEEN: return
    DYNSEEN.add(st); a,_=aged(st,2)
    sid(st)
    for g in GROUPS:
        for t in STARTS:
            if g.s<=t<g.e: g.entry(t,a)
def expand(g,n):
    """walks one block and records its steps"""
    st=n.st; pc=n.pc; kd=n.kd; n.steps=[]; off=0; pend=None; endin=None; n.out=[]
    first=True
    while True:
        if pc>=g.e: # falls out of the group
            n.out.append(('exit',pc,st)); n.off=off
            if pc>=DYN: arrive(st)
            return
        if not first and pend is None and endin is None and pc in g.lead:
            n.out.append(('go',g.node(pc,st))); n.off=off; return
        first=False
        P=info(g.code[pc-g.s])
        stall=0; vf={(r,l):t for r,l,t in st[0]}; vi=dict(st[1])
        for reg,lanes in P['ur']+P['lr']:
            for l in range(4):
                if lanes>>(3-l)&1: stall=max(stall,vf.get((reg,l),0))
        for reg in P['vr']: stall=max(stall,vi.get(reg,0))
        if P['fdiv'] and st[2]: stall=max(stall,st[2])
        if P['efu']: stall=max(stall,st[4])
        if P['waitp'] and st[3]: stall=max(stall,max(st[3]))
        step=dict(P=P,pc=pc,commit=[]); off+=stall; st,c=aged(st,stall); step['commit']+=c; step['off']=off
        if P['kick'] and not kd:
            if pend is not None or endin is not None: raise SystemExit('kick in a delay slot at %x'%pc)
            # how long the previous packet still blocks is only known when it runs
            step['kickwait']=True; n.steps.append(step); n.off=off; seen={}; d=0; alts=[]
            while True:
                a,cc=aged(st,d); alts.append((d,cc,g.node(pc,a,True)))
                if a[:6]==CLEAN[:6] or d>60: break
                d+=1
            n.out.append(('kick',alts)); return
        kd=False
        step['clipn']=len(st[5]); step['backup']=st[6]
        step['qpend']=st[2]
        # results in flight
        vf={(r,l):t for r,l,t in st[0]}; vi=dict(st[1]); q=st[2]; p=list(st[3]); efu=st[4]; clip=list(st[5]); bk=0
        for w in ((None if P['suppress'] else P['lw']),P['uw']):
            if w:
                for l in range(4):
                    if w[1]>>(3-l)&1: vf[(w[0],l)]=4
        if P['vw']: vi[P['vw']]=P['vlat']
        if P['ln']=='div': q=7
        if P['ln'] in('eleng','erleng','esqrt'): p.append(P['elat']); efu=P['elat']-1
        if P['clip'] and P['ln']!='fcset': clip.append(4)
        if P['ln']=='fcset': clip.append(4)
        if len(clip)>4 or len(p)>2: raise SystemExit('queue at %x'%pc)
        if p!=sorted(p): raise SystemExit('efu order at %x'%pc)
        if P['delay']: bk=P['vw']
        st=(tuple(sorted((r,l,t) for (r,l),t in vf.items())),tuple(sorted(vi.items())),q,tuple(p),efu,tuple(clip),bk)
        st,c=aged(st,1); off+=1; step['after']=c; n.steps.append(step); pc+=1
        if endin is not None:
            endin-=1
            if endin==0: n.out.append(('end',pc,st)); n.off=off; return
        elif P['E']:
            if P['br'] or pend is not None: raise SystemExit('branch with E at %x'%(pc-1))
            endin=1; continue
        if pend is not None:
            kind,t,back=pend; n.off=off
            if kind=='c':
                n.out.append(('if',target(g,t,st),target(g,pc,st)))
            elif kind=='b': n.out.append(target(g,t,st))
            else:
                n.out.append(('jump',[(x,g.node(x,st)) for x in t],st))
                if back: arrive(st)
            return
        if P['br']:
            if P['br'] in('b','c'): pend=(P['br'],(pc-1+1+P['imm'])&2047,False)
            elif P['ln']=='jalr': pend=('j',g.consts,False)
            else: pend=('j',[r for r in g.returns if (g.code[r-2-g.s]>>16&15)==P['vs']],P['vs']==15)
def target(g,pc,st):
    if g.s<=pc<g.e: return ('go',g.node(pc,st))
    if pc>=DYN: arrive(st)
    else: raise SystemExit('jump between groups %x'%pc)
    return ('exit',pc,st)
for s,e,cont in G:
    for c in cont: GROUPS.append(Group(s,e,c,len(GROUPS)))
arrive(CLEAN)
for g in GROUPS:
    for t in STARTS:
        if g.s<=t<g.e: g.entry(t,CLEAN)
while True:
    busy=False
    for g in GROUPS:
        while g.work: expand(g,g.work.pop()); busy=True
    if not busy: break
# ---- which lanes certainly hold ordinary numbers ----------------------------------------------------------
def flow(n,known,steps=None):
    k=dict(known)
    for s in n.steps:
        if s.get('kickwait'): continue
        P=s['P']; w=P['lw']; ln=P['ln']; lowbits=0; m=0
        if w:
            m=w[1]
            if ln=='move': lowbits=k.get(P['ls'],0)&m
            elif ln=='mr32':
                src=k.get(P['ls'],0); lowbits=((src<<1)&15|(src>>3))&m
            elif ln=='mfp': lowbits=m
        s['known']=dict(k)
        if w and not P['suppress']: k[w[0]]=(k.get(w[0],0)&~m)|lowbits
        u=P['uw']
        if u:
            sp,op=P['uk']; good=not(sp and 0x14<=op<=0x17)
            k[u[0]]=(k.get(u[0],0)&~u[1])|(u[1] if good else 0)
    return k
def analyse(g):
    IN={n.id:None for n in g.order}
    for n in g.entries.values(): IN[n.id]={0:15}
    work=list({n.id for n in g.entries.values()})
    def succ(n):
        for o in n.out:
            if o[0]=='go': yield o[1]
            elif o[0]=='if':
                for x in o[1:]:
                    if x[0]=='go': yield x[1]
            elif o[0]=='jump':
                for _,x in o[1]: yield x
            elif o[0]=='kick':
                for _,_,x in o[1]: yield x
    while work:
        i=work.pop(); n=g.order[i]; out=flow(n,IN[i]); out[0]=15
        for x in succ(n):
            old=IN[x.id]
            new=dict(out) if old is None else {r:old.get(r,0)&out.get(r,0) for r in old}
            new={r:b for r,b in new.items() if b}
            if new!=old: IN[x.id]=new; work.append(x.id)
    for n in g.order: flow(n,IN[n.id] or {0:15})
# ---- C++ ---------------------------------------------------------------------------------------------------
REV=[0,8,4,12,2,10,6,14,1,9,5,13,3,11,7,15]
def V(r): return 'v%d'%r
def blend(old,new,dest): return new if dest==15 else '_mm_blend_ps(%s, %s, %d)'%(old,new,REV[dest])
def norm(expr,reg,lanes,known): return expr if (known.get(reg,0)&lanes)==lanes else 'norm(%s)'%expr
def upperexpr(P,known):
    sp,k=P['uk']; fs,ft,dest=P['ufs'],P['uft'],P['udest']
    if sp and k in(0x2f,0x30): return None
    a=norm(V(fs),fs,dest,known)
    def bc(l,z=False):
        x=V(ft)
        ok=known.get(ft,0)>>(3-l)&1
        if not ok: x=('normZero(%s)' if z else 'norm(%s)')%x
        return '_mm_shuffle_ps(%s, %s, %d)'%(x,x,l*0x55) if ok else 'splat<%d>(%s)'%(l,x)
    kind=None
    if k<0x10: kind='+-MS'[k>>2]; b=bc(k&3)
    elif 0x18<=k<=0x1b: kind='*'; b=bc(k&3)
    elif k in(0x1c,0x1e,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27):
        kind={0x1c:'*',0x1e:'*',0x20:'+',0x21:'M',0x22:'+',0x23:'M',0x24:'-',0x25:'S',0x26:'-',0x27:'S'}[k]; b='I' if k in(0x1e,0x22,0x23,0x26,0x27) else 'q'
    elif k in(0x28,0x29,0x2a,0x2c,0x2d): kind={0x28:'+',0x29:'M',0x2a:'*',0x2c:'-',0x2d:'S'}[k]; b=norm(V(ft),ft,dest,known)
    elif k==0x2e: raise SystemExit('cross product')
    if kind:
        if kind=='+': return '_mm_add_ps(%s, %s)'%(a,b)
        if kind=='-': return '_mm_sub_ps(%s, %s)'%(a,b)
        if kind=='*': return '_mm_mul_ps(%s, %s)'%(a,b)
        return '%s(acc, _mm_mul_ps(%s, %s))'%('_mm_add_ps' if kind=='M' else '_mm_sub_ps',a,b)
    if not sp:
        a='normZero(%s)'%V(fs) if (known.get(fs,0)&dest)!=dest else V(fs)
        ismax=0x10<=k<=0x13 or k in(0x1d,0x2b)
        if k<=0x17: b=bc(k&3,True)
        elif k in(0x1d,0x1f): b='I'
        else: b='normZero(%s)'%V(ft) if (known.get(ft,0)&dest)!=dest else V(ft)
        return '%s(%s, %s)'%('_mm_max_ps' if ismax else '_mm_min_ps',a,b)
    if k<=0x13: return 'itof<%d>(%s)'%({0x10:0,0x11:4,0x12:12,0x13:15}[k],V(fs))
    if k<=0x17: return 'ftoi<%d>(%s)'%({0x14:0,0x15:4,0x16:12,0x17:15}[k],a)
    if k==0x1d: return '_mm_andnot_ps(_mm_set1_ps(-0.0f), normZero(%s))'%V(fs)
    raise SystemExit('upper %x'%k)
def commits(c):
    o=[]
    for x in c: o.append('q = qn;' if x=='q' else 'p = pn0; pn0 = pn1;')
    return ' '.join(o)
def iv(r): return 'i%d'%r if r else '0'
def emit_node(g,n,out):
    w=out.append; w('L%d: { // %03x'%(n.id,n.pc)); nsteps=n.steps
    for j,s in enumerate(nsteps):
        P=s['P']; ln=P['ln']; off=s['off']; T='now + %d'%off if off else 'now'; line=[]
        if s['commit']: line.append(commits(s['commit']))
        if s.get('kickwait'):
            w('  '+' '.join(line)+' const uint32_t wait = kickWait(r, %s); now += %d + wait;'%(T,off)); alts=n.out[0][1]
            w('  switch (std::min(wait, %du)) {'%alts[-1][0])
            for d,c,x in alts: w('  %s: %s goto L%d;'%('default' if d==alts[-1][0] else 'case %d'%d,commits(c),x.id))
            w('  } }'); return
        known=s['known']; u=upperexpr(P,known) if not P['clip'] else None
        # what the next branch may still see of the register this pair changes
        nxt=nsteps[j+1]['P'] if j+1<len(nsteps) else None
        needbk=P['delay'] and (nxt is None or (nxt['br'] in('c','j') and P['vw'] in nxt['vr']))
        if P['clip'] and ln!='fcset': pre='const uint32_t clip%d = ((c0 << 6) | clipBits(%s, %s)) & 0xFFFFFFu;'%(j,V(P['ufs']),V(P['uft'])); line.append(pre)
        assign=[]
        if u:
            direct=not(P['uw'] and (any(r==P['uw'][0] for r,_ in P['lr'])))
            tgt=V(P['uw'][0]) if P['uw'] else ('acc' if P['acc'] else None); dest=P['udest']
            if tgt is None: u=None
            else:
                if direct or not P['uw']:
                    line.append('%s = %s;'%(tgt,blend(tgt,u,dest)))
                else: line.append('const __m128 u%d = %s;'%(j,u)); assign.append('%s = %s;'%(tgt,blend(tgt,'u%d'%j,dest)))
        # careful: the upper half ran first above, so a register it changed must not be read below unless saved
        if needbk: line.append('bk = %s;'%iv(P['vw']))
        vs,vt,vd,imm,dl=P['vs'],P['vt'],P['vd'],P['imm'],P['dl']; L=None
        def adr(r,i=0): return 'static_cast<uint32_t>(%s + %d)'%(iv(r),i) if i or not r else 'static_cast<uint32_t>(%s)'%iv(r)
        def ld(a):
            if P['lw'] and not P['suppress']: return '%s = %s;'%(V(P['lw'][0]),blend(V(P['lw'][0]),'load(d, %s)'%a,P['lw'][1]))
            return ''
        def st(a,v,lanes): return 'beforeStore(r, %s, %s); store<%d>(d, %s, %s);'%(T,a,REV[lanes],a,v)
        def setw(v):
            if P['lw'] and not P['suppress']: return '%s = %s;'%(V(P['lw'][0]),blend(V(P['lw'][0]),v,P['lw'][1]))
            return ''
        def bv(r): return 'bk' if r and s['backup']==r else iv(r)
        if ln=='lq': L=ld(adr(vs,imm))
        elif ln=='sq': L=st(adr(vt,imm),V(P['ls']),dl)
        elif ln=='lqi': L=ld('static_cast<uint16_t>(%s)'%iv(vs))+(' i%d = static_cast<int16_t>(i%d + 1);'%(vs,vs) if vs else '')
        elif ln=='lqd': L=(' i%d = static_cast<int16_t>(i%d - 1);'%(vs,vs) if vs else '')+ld('static_cast<uint16_t>(%s)'%iv(vs))
        elif ln=='sqi': L=st('static_cast<uint16_t>(%s)'%iv(vt),V(P['ls']),dl)+(' i%d = static_cast<int16_t>(i%d + 1);'%(vt,vt) if vt else '')
        elif ln=='sqd': L=(' i%d = static_cast<int16_t>(i%d - 1);'%(vt,vt) if vt else '')+st('static_cast<uint16_t>(%s)'%iv(vt),V(P['ls']),dl)
        elif ln in('ilw','ilwr'):
            lane=0 if dl&8 else 1 if dl&4 else 2 if dl&2 else 3
            L='i%d = loadInt(d, %s, %d);'%(vt,adr(vs,imm) if ln=='ilw' else 'static_cast<uint16_t>(%s)'%iv(vs),lane) if vt else ''
        elif ln in('isw','iswr'): L=st(adr(vs,imm) if ln=='isw' else 'static_cast<uint16_t>(%s)'%iv(vs),'word(%s & 0xFFFF)'%iv(vt),dl)
        elif ln in('iaddiu','isubiu','iaddi'):
            sign='-' if ln=='isubiu' else '+'; val='codeImm(r.code, 0x%xu)'%s['pc'] if s['pc'] in PATCHED and ln=='iaddiu' else '%d'%(imm if ln!='iaddiu' and ln!='isubiu' else imm-0x10000 if imm>0x7fff else imm)
            L='i%d = static_cast<int16_t>(%s %s %s);'%(vt,iv(vs),sign,val) if vt else ''
        elif ln in('iadd','isub'): L='i%d = static_cast<int16_t>(%s %s %s);'%(vd,iv(vs),'+' if ln=='iadd' else '-',iv(vt)) if vd else ''
        elif ln in('iand','ior'): L='i%d = %s %s %s;'%(vd,iv(vs),'&' if ln=='iand' else '|',iv(vt)) if vd else ''
        elif ln=='move': L=setw(V(P['ls']))
        elif ln=='mr32': L=setw('_mm_shuffle_ps(%s, %s, _MM_SHUFFLE(0, 3, 2, 1))'%(V(P['ls']),V(P['ls'])))
        elif ln=='mtir': L='i%d = lowHalf<%d>(%s);'%(vt,P['lo']>>21&3,V(P['ls'])) if vt else ''
        elif ln=='mfir': L=setw('word(static_cast<int16_t>(%s))'%iv(vs))
        elif ln=='mfp': L=setw('p')
        elif ln=='xtop': L='i%d = r.top;'%vt if vt else ''
        elif ln=='xitop': L='i%d = r.itop;'%vt if vt else ''
        elif ln=='loi': L='I = codeFloat(r.code, 0x%xu);'%s['pc']
        elif ln=='div': L='qn = divide(splat<%d>(%s), splat<%d>(%s));'%(P['lo']>>21&3,V(P['ls']),P['lo']>>23&3,V(P['lt']))
        elif ln in('eleng','erleng'): L='%s = %s(%s);'%('pn%d'%len([0 for _ in range(0)]) if False else 'PN','elength' if ln=='eleng' else 'erlength',V(P['ls']))
        elif ln=='esqrt': L='PN = esqrt(splat<%d>(%s));'%(P['lo']>>21&3,V(P['ls']))
        elif ln in('fcand','fcor','fceq'):
            c='c%d'%s['clipn']; m=P['lo']&0xffffff
            L='i1 = '+{'fcand':'(%s & 0x%xu) != 0u'%(c,m),'fcor':'(%s | 0x%xu) == 0xFFFFFFu'%(c,m),'fceq':'%s == 0x%xu'%(c,m)}[ln]+' ? 1 : 0;'
        elif ln=='fcget': L='i%d = static_cast<int32_t>(c%d & 0xFFFu);'%(vt,s['clipn']) if vt else ''
        elif ln=='fcset': L='c4 = c3; c3 = c2; c2 = c1; c1 = c0; c0 = 0x%xu;'%(P['lo']&0xffffff)
        elif ln=='xgkick': L='kickStart(r, static_cast<uint16_t>(%s), %s);'%(iv(vs),T)
        elif P['br']=='c':
            a,b='static_cast<int16_t>(%s)'%bv(vs),'static_cast<int16_t>(%s)'%bv(vt)
            L='const bool take = '+{'ibeq':a+' == '+b,'ibne':a+' != '+b,'ibltz':a+' < 0','ibgtz':a+' > 0','iblez':a+' <= 0','ibgez':a+' >= 0'}[ln]+';'
        elif P['br']=='j':
            L='const uint32_t to = static_cast<uint32_t>(static_cast<uint16_t>(%s)) & 0x7FFu;'%bv(vs)
            if ln=='jalr' and vt: L+=' i%d = 0x%x;'%(vt,s['pc']+2)
        elif ln=='bal': L='i%d = 0x%x;'%(vt,s['pc']+2) if vt else ''
        elif ln in('nop','waitq','waitp','b'): L=''
        else: raise SystemExit('lower '+ln)
        if ln in('eleng','erleng','esqrt'): L=L.replace('PN','pn%d'%s['pq'])
        if L: line.append(L)
        if P['clip'] and ln!='fcset': line.append('c4 = c3; c3 = c2; c2 = c1; c1 = c0; c0 = clip%d;'%j)
        line+=assign
        if s['after']: line.append(commits(s['after']))
        if line: w('  '+' '.join(x for x in line if x))
    if n.off: w('  now += %d;'%n.off)
    def go(o):
        if o[0]=='go':
            t=o[1]
            if t.pc<=n.pc: return 'if (now >= r.budget) { r.pc = 0x%xu; r.state = %du; goto leave; } goto L%d;'%(t.pc,sid(t.st),t.id)
            return 'goto L%d;'%t.id
        if o[0]=='exit': return 'r.pc = 0x%xu; r.state = %du; goto leave;'%(o[1],sid(o[2]))
        raise SystemExit(o)
    o=n.out[0]
    if o[0] in('go','exit'): w('  '+go(o)+' }')
    elif o[0]=='if': w('  if (take) { %s } %s }'%(go(o[1]),go(o[2])))
    elif o[0]=='end': w('  r.pc = 0x%xu; r.state = %du; r.tail = %du; ended = true; goto leave; }'%(o[1],sid(o[2]),max([0]+[t for _,_,t in o[2][0]]+[t for _,t in o[2][1]]+list(o[2][5]))))
    elif o[0]=='jump':
        w('  switch (to) {')
        for x,t in o[1]: w('  case 0x%x: goto L%d;'%(x,t.id))
        w('  default: r.pc = to; r.state = %du; goto leave;'%sid(o[2])); w('  } }')
# efu results queue: position the new value takes
for g in GROUPS:
    for n in g.order:
        st=n.st; p=list(st[3])
        for s in n.steps:
            p=p[s['commit'].count('p'):]
            if s.get('kickwait'): break
            if s['P']['ln'] in('eleng','erleng','esqrt'): s['pq']=len(p); p.append(0)
            p=p[s['after'].count('p'):]
if len(sys.argv)>1 and sys.argv[1]=='count':
    for g in GROUPS: print(hex(g.s),hex(g.e),'nodes',len(g.order),'steps',sum(len(n.steps) for n in g.order),'entries',len(g.entries))
    print('states',len(STATELIST),'dyn',len(DYNSEEN)); sys.exit()
out=[]; w=out.append
w('// Generated by vujit/gen.py from the VU1 programs of the game. Do not edit.'); w('#pragma float_control(precise, on)'); w('#pragma fp_contract(off)'); w('#include "ps2_vu1_native.h"'); w('namespace srvu {'); w('namespace {')
for g in GROUPS:
    analyse(g); regs=set(); vis=set()
    for n in g.order:
        for s in n.steps:
            P=s['P']; regs|={r for r,_ in P['ur']+P['lr']}|{x[0] for x in(P['uw'],P['lw']) if x}|{P['ufs']}|({P['uft']} if not(P['uk'][0] and 0x10<=P['uk'][1]<=0x17) else set()); vis|=set(P['vr'])|{P['vw']}
            if P['ln'] in('fcand','fcor','fceq'): vis.add(1)
    regs-={0}; vis-={0}; g.regs=sorted(regs); g.vis=sorted(vis)
    w('bool group%d(Run &r, uint32_t node)\n{'%g.index)
    w('  VU1State &s = *r.s; uint8_t *const d = r.data; const VU1Interpreter::XgkickPipeline &k = *r.kick; uint32_t now = r.now; bool ended = false; int32_t bk = r.backup;')
    w('  const __m128 v0 = _mm_setr_ps(0.0f, 0.0f, 0.0f, 1.0f); (void)v0; (void)k; (void)d;')
    w('  __m128 acc = _mm_loadu_ps(s.acc), q = r.q, qn = r.qn, p = r.p, pn0 = r.pn0, pn1 = r.pn1, I = r.i; uint32_t c0 = r.clip[0], c1 = r.clip[1], c2 = r.clip[2], c3 = r.clip[3], c4 = r.clip[4];')
    for r in g.regs: w('  __m128 v%d = _mm_loadu_ps(s.vf[%d]);'%(r,r))
    for r in g.vis: w('  int32_t i%d = s.vi[%d];'%(r,r))
    w('  switch (node) {')
    for n in {x.id for x in g.entries.values()}: w('  case %d: goto L%d;'%(n,n))
    w('  default: __assume(0); }')
    for n in g.order: emit_node(g,n,out)
    w('leave:')
    for r in g.regs: w('  _mm_storeu_ps(s.vf[%d], v%d);'%(r,r))
    for r in g.vis: w('  s.vi[%d] = i%d;'%(r,r))
    w('  _mm_storeu_ps(s.acc, acc); r.q = q; r.qn = qn; r.p = p; r.pn0 = pn0; r.pn1 = pn1; r.i = I; r.clip[0] = c0; r.clip[1] = c1; r.clip[2] = c2; r.clip[3] = c3; r.clip[4] = c4;')
    w('  r.now = now; r.backup = bk; return ended;\n}')
for g in GROUPS:
    w('const uint64_t code%d[] = {%s};'%(g.index,', '.join('0x%xull'%(q if not q>>63 else q&MASKLOI) for q in g.code)))
    w('const Entry entries%d[] = {%s};'%(g.index,', '.join('{0x%x, %d, %d}'%(pc,s,n.id) for (pc,s),n in sorted(g.entries.items(),key=lambda x:x[0]))))
w('const uint16_t patched[] = {%s};'%', '.join('0x%x'%x for x in sorted(PATCHED)))
w('const Group groups[] = {')
for g in GROUPS: w('  {0x%x, 0x%x, group%d, code%d, entries%d, %d},'%(g.s,g.e,g.index,g.index,g.index,len(g.entries)))
w('};')
# states: what is in flight, for the interpreter and for the list of calls
i=0
while i<len(STATELIST): # adds the aged states of the list of calls
    s=STATELIST[i]; i+=1
    if s[:6]+(0,) in DYNSEEN: sid(aged(s[:6]+(0,),2)[0])
w('const InFlight inflight[] = {')
for s in STATELIST:
    a,c=aged(s[:6]+(0,),2)
    w('  {{%s}, %d, {%s}, %d, %d, {%s}, %d, %d, {%s}, %d, %d, %d, %d, %d},'%(', '.join('{%d, %d, %d}'%x for x in s[0]) or '{}',len(s[0]),', '.join('{%d, %d}'%x for x in s[1]) or '{}',len(s[1]),s[2],', '.join(map(str,s[3])) or '0',len(s[3]),s[4],', '.join(map(str,s[5])) or '0',len(s[5]),s[6],STATES.get(a,65535),c.count('q'),c.count('p')))
w('};'); w('}')
w('const Tables tables = {groups, %d, inflight, %d, patched, %d};'%(len(GROUPS),len(STATELIST),len(PATCHED))); w('}')
open(SC+'ps2recomp/ps2xRuntime/src/lib/vu/ps2_vu1_native_code.cpp','w',newline='\n').write('\n'.join(out)+'\n')
print(len(GROUPS),'groups',sum(len(g.order) for g in GROUPS),'nodes',sum(len(n.steps) for g in GROUPS for n in g.order),'steps',len(STATELIST),'states',len(out),'lines')
print('max vf in flight',max(len(s[0]) for s in STATELIST),'vi',max(len(s[1]) for s in STATELIST))
