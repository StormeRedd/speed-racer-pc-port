import sys
from univ import *
LO={0:'lq',1:'sq',4:'ilw',5:'isw',8:'iaddiu',9:'isubiu',0x10:'fceq',0x11:'fcset',0x12:'fcand',0x13:'fcor',0x14:'fseq',0x15:'fsset',0x16:'fsand',0x17:'fsor',0x18:'fmeq',0x1a:'fmand',0x1b:'fmor',0x1c:'fcget',0x20:'b',0x21:'bal',0x24:'jr',0x25:'jalr',0x28:'ibeq',0x29:'ibne',0x2c:'ibltz',0x2d:'ibgtz',0x2e:'iblez',0x2f:'ibgez'}
S1={0x30:'iadd',0x31:'isub',0x32:'iaddi',0x34:'iand',0x35:'ior'}
S2={0x30:'move',0x31:'mr32',0x34:'lqi',0x35:'sqi',0x36:'lqd',0x37:'sqd',0x38:'div',0x39:'sqrt',0x3a:'rsqrt',0x3b:'waitq',0x3c:'mtir',0x3d:'mfir',0x3e:'ilwr',0x3f:'iswr',0x40:'rnext',0x41:'rget',0x42:'rinit',0x43:'rxor',0x64:'mfp',0x68:'xtop',0x69:'xitop',0x6c:'xgkick',0x70:'esadd',0x71:'ersadd',0x72:'eleng',0x73:'erleng',0x74:'eatanxy',0x75:'eatanxz',0x76:'esum',0x78:'esqrt',0x79:'ersqrt',0x7a:'ercpr',0x7b:'waitp',0x7c:'esin',0x7d:'eatan',0x7e:'eexp'}
def lower(w):
    if w==0x8000033C: return 'nop'
    op=w>>25; 
    if op!=0x40: return LO.get(op,'?%x'%op)
    if (w&63) in S1: return S1[w&63]
    if (w&63)>=0x3c: return S2.get((w&3)|(w>>4&0x7c),'?')
    return '?'
U={0x1c:'mulq',0x1d:'maxi',0x1e:'muli',0x1f:'minii',0x20:'addq',0x21:'maddq',0x22:'addi',0x23:'maddi',0x24:'subq',0x25:'msubq',0x26:'subi',0x27:'msubi',0x28:'add',0x29:'madd',0x2a:'mul',0x2b:'max',0x2c:'sub',0x2d:'msub',0x2e:'opmsub',0x2f:'mini'}
def upper(w):
    op=w&63
    if op<0x3c:
        if op<0x1c: return ['add','sub','madd','msub','max','mini','mul'][op>>2]+'xyzw'[op&3]
        return U.get(op,'?')
    k=(w&3)|(w>>4&0x7c)
    if k<0x10: return ['adda','suba','madda','msuba'][k>>2]+'xyzw'[k&3]
    if k<0x18: return ['itof0','itof4','itof12','itof15','ftoi0','ftoi4','ftoi12','ftoi15'][k-0x10]
    if k<0x1c: return 'mula'+'xyzw'[k&3]
    return {0x1c:'mulaq',0x1d:'abs',0x1e:'mulai',0x1f:'clip',0x20:'addaq',0x21:'maddaq',0x22:'addai',0x23:'maddai',0x24:'subaq',0x25:'msubaq',0x26:'subai',0x27:'msubai',0x28:'adda',0x29:'madda',0x2a:'mula',0x2c:'suba',0x2d:'msuba',0x2e:'opmula',0x2f:'nop',0x30:'nop2'}.get(k,'?')
def show(pc,q):
    lo,up=q&0xffffffff,q>>32; d=''.join(c for c,b in zip('xyzw',(8,4,2,1)) if up>>21&b); dl=''.join(c for c,b in zip('xyzw',(8,4,2,1)) if lo>>21&b)
    f=''.join(c for c,b in zip('IEMDT',(31,30,29,28,27)) if up>>b&1)
    imm=((lo&0x7ff)^0x400)-0x400; t=''
    if (lo>>25) in range(0x20,0x30): t=' ->%x'%((pc+1+imm)&2047)
    return '%03x %-3s %-7s.%-4s fd%-2d fs%-2d ft%-2d | %s'%(pc,f,upper(up),d,up>>6&31,up>>11&31,up>>16&31, ('loi %08x'%lo) if up>>31 else '%-6s.%-4s it%-2d is%-2d id%-2d imm%d%s'%(lower(lo),dl,lo>>16&31,lo>>11&31,lo>>6&31,imm,t))
if __name__=='__main__':
    S=universe()
    if sys.argv[1]=='ops':
        import collections; L=collections.Counter(); H=collections.Counter(); fl=collections.Counter()
        for s,e,v,n in S:
            for c in v:
                for q in c:
                    if not q: continue
                    L['loi' if q>>63 else lower(q&0xffffffff)]+=1; H[upper(q>>32)]+=1
                    for b,nm in((62,'E'),(61,'M'),(60,'D'),(59,'T')): fl[nm]+=q>>b&1
        print(dict(L)); print(dict(H)); print(dict(fl))
    elif sys.argv[1]=='dyn':
        for s,e,v,n in S:
            if s==0x69a:
                for c in v[int(sys.argv[2]):int(sys.argv[3])]:
                    print('--'); [print(show(s+i,q)) for i,q in enumerate(c[:14]) if q]
    else:
        a,b=int(sys.argv[1],16),int(sys.argv[2],16)
        for s,e,v,n in S:
            for k,c in enumerate(v):
                if s<b and e>a: print('== %x variant %d%s'%(s,k,'' if k<n else ' (runtime)')); [print(show(s+i,q)) for i,q in enumerate(c) if a<=s+i<b]
