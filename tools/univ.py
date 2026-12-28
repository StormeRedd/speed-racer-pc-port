# the VU1 programs of the game: address intervals and the different contents each one can hold
import struct,glob,os
SC=os.environ.get('SR_WORK','.').replace('\\','/').rstrip('/')+'/' # the folder with disc/, vudump/ and ps2recomp/
def elf_blocks():
    d=open(SC+'disc/SLUS_218.12','rb').read(); out=[]; i=0
    while i+8<=len(d):
        if d[i+3]in(0x4A,0xCA):
            w=struct.unpack_from('<I',d,i)[0]; num=(w>>16)&255 or 256; imm=w&0xffff
            if imm+num<=2048 and i+4+num*8<=len(d) and num>1:
                ok=0
                for k in range(num):
                    lo,up=struct.unpack_from('<II',d,i+4+k*8)
                    if (up&0x07FFFFFF)==0x2FF or ((up>>25&3)==0 and up!=0): ok+=1
                if ok>=num*0.95: out.append((imm,[struct.unpack_from('<Q',d,i+4+k*8)[0] for k in range(num)],i)); i+=4+num*8; continue
        i+=4
    return out
def dumps(): return [struct.unpack('<2048Q',open(f,'rb').read()) for f in sorted(glob.glob(SC+'vudump/*.vu'))]
def universe():
    b=elf_blocks(); D=dumps(); cuts={0,2048}
    for a,w,_ in b: cuts|={a,a+len(w)}
    cuts=sorted(cuts); seg=[]
    for s,e in zip(cuts,cuts[1:]):
        v=[]
        for a,w,_ in b:
            if a<=s and e<=a+len(w):
                c=tuple(w[s-a:e-a])
                if c not in v: v.append(c)
        fromelf=len(v)
        for d in D:
            c=tuple(d[s:e])
            if any(c) and c not in v: v.append(c)
        seg.append((s,e,v,fromelf))
    return seg
if __name__=='__main__':
    S=universe(); print(len(S),'intervals')
    for s,e,v,n in S: print(hex(s),e-s,'variants',len(v),'from game file',n)
