# исполняет одну функцию из ELF (ARMv4, без Thumb): afmt(buf,max,fmt,<u64>) при разном выравнивании стека
import struct,sys,subprocess,re
M=0xffffffff
class E:
    def __init__(s,p):
        d=open(p,'rb').read(); s.m={}; ph,=struct.unpack_from('<I',d,28); n,=struct.unpack_from('<H',d,44); s.seg=[]
        for i in range(n):
            t,o,v,_,fs,ms=struct.unpack_from('<6I',d,ph+32*i)
            if t==1: b=bytearray(ms); b[:fs]=d[o:o+fs]; s.seg.append((v,b))
        s.seg.append((0x7f000000,bytearray(0x10000)))
    def at(s,a):
        for v,b in s.seg:
            if v<=a<v+len(b): return b,a-v
        raise Exception('адрес %x'%a)
    def r(s,a,n): b,o=s.at(a); return int.from_bytes(b[o:o+n],'little')
    def w(s,a,n,x): b,o=s.at(a); b[o:o+n]=(x&((1<<8*n)-1)).to_bytes(n,'little')
    def run(s,pc,R,lim=200000):
        N=Z=C=V=0; R=R+[0]*(16-len(R)); END=0xdead0000; R[14]=END; R[15]=pc
        def sh(v,t,k,c,imm):
            if imm and k==0:
                if t==0: return v,c
                if t in(1,2): k=32
                else: return (c<<31)|(v>>1),v&1
            if k==0: return v,c
            if t==0: return (v<<k)&M if k<32 else 0,(v>>(32-k))&1 if k<=32 else 0
            if t==1: return v>>k if k<32 else 0,(v>>(k-1))&1 if k<=32 else 0
            if t==2:
                q=v-(1<<32) if v>>31 else v; k=min(k,32); return (q>>k)&M,(q>>(k-1))&1
            k&=31; return (((v>>k)|(v<<(32-k)))&M if k else v),((v>>((k-1)&31))&1)
        for _ in range(lim):
            pc=R[15]
            if pc==END: return R[0]
            i=s.r(pc,4); R[15]=pc+8; nx=pc+4; c=i>>28
            ok=[Z,not Z,C,not C,N,not N,V,not V,C and not Z,not C or Z,N==V,N!=V,not Z and N==V,Z or N!=V,1,1][c]
            if ok:
                if i&0x0fffffd0==0x012fff10: nx=R[i&15]&~1; 
                elif i&0x0fc000f0==0x90:
                    v=R[i&15]*R[i>>8&15]+(R[i>>12&15] if i>>21&1 else 0); R[i>>16&15]=v&M
                    if i>>20&1: N=v>>31&1; Z=v&M==0
                elif i&0x0f8000f0==0x00800090:
                    a,b=R[i&15],R[i>>8&15]
                    if i>>22&1: a-=(a>>31)<<32; b-=(b>>31)<<32
                    v=a*b+((R[i>>16&15]<<32|R[i>>12&15]) if i>>21&1 else 0); R[i>>12&15]=v&M; R[i>>16&15]=(v>>32)&M
                elif i>>25&7==0 and i&0x90==0x90:
                    o=(i>>4&0xf0|i&15) if i>>22&1 else R[i&15]; b=R[i>>16&15]; x=b+(o if i>>23&1 else -o)&M; a=x if i>>24&1 else b; k=i>>5&3; rd=i>>12&15
                    if i>>20&1:
                        v=s.r(a,1 if k==2 else 2)
                        if k==2 and v&0x80: v|=0xffffff00
                        if k==3 and v&0x8000: v|=0xffff0000
                    else: s.w(a,2,R[rd])
                    if not i>>24&1 or i>>21&1: R[i>>16&15]=x
                    if i>>20&1: R[rd]=v
                elif i>>26&3==0:
                    op=i>>21&15; S=i>>20&1; rn=R[i>>16&15]; rd=i>>12&15
                    if i>>25&1: k=(i>>8&15)*2; v=i&255; b=((v>>k)|(v<<(32-k)))&M if k else v; sc=b>>31 if k else C
                    elif i>>4&1: b,sc=sh(R[i&15],i>>5&3,R[i>>8&15]&255,C,0)
                    else: b,sc=sh(R[i&15],i>>5&3,i>>7&31,C,1)
                    def add(a,b,c):
                        v=a+b+c; return v&M,v>>32,(~(a^b)&(a^v))>>31&1
                    ar=None; q=int(C)
                    if op in(0,8): v=rn&b
                    elif op in(1,9): v=rn^b
                    elif op in(2,10): v,*ar=add(rn,b^M,1)
                    elif op==3: v,*ar=add(b,rn^M,1)
                    elif op in(4,11): v,*ar=add(rn,b,0)
                    elif op==5: v,*ar=add(rn,b,q)
                    elif op==6: v,*ar=add(rn,b^M,q)
                    elif op==7: v,*ar=add(b,rn^M,q)
                    elif op==12: v=rn|b
                    elif op==13: v=b
                    elif op==14: v=rn&~b&M
                    else: v=b^M
                    if S: N=v>>31; Z=v==0; C,V=ar if ar else (sc,V)
                    if not 8<=op<=11:
                        R[rd]=v
                        if rd==15: nx=v
                elif i>>26&3==1:
                    o=sh(R[i&15],i>>5&3,i>>7&31,C,1)[0] if i>>25&1 else i&0xfff; b=R[i>>16&15]; x=b+(o if i>>23&1 else -o)&M; a=x if i>>24&1 else b; n=1 if i>>22&1 else 4; rd=i>>12&15; v=s.r(a,n) if i>>20&1 else s.w(a,n,R[rd])
                    if not i>>24&1 or i>>21&1: R[i>>16&15]=x
                    if i>>20&1:
                        R[rd]=v
                        if rd==15: nx=v
                elif i>>25&7==4:
                    L=[k for k in range(16) if i>>k&1]; b=R[i>>16&15]; up=i>>23&1; a=b if up else b-4*len(L); a+=4 if (i>>24&1)==up else 0; nb=b+4*len(L)*(1 if up else -1)
                    vals=[]
                    for j,k in enumerate(L):
                        if i>>20&1: vals.append((k,s.r(a+4*j,4)))
                        else: s.w(a+4*j,4,R[k])
                    if i>>21&1: R[i>>16&15]=nb
                    for k,v in vals:
                        R[k]=v
                        if k==15: nx=v
                elif i>>25&7==5:
                    o=i&0xffffff; o-=(o>>23)<<24
                    if i>>24&1: R[14]=pc+4
                    nx=pc+8+4*o
                else: raise Exception('команда %08x @%x'%(i,pc))
            R[15]=nx&M
        raise Exception('слишком долго')
def sym(elf,n):
    o=subprocess.run([__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','tools','llvm','bin','llvm-nm.exe'),elf],capture_output=True,text=True).stdout
    return int(re.search(r'^(\w+) \w %s$'%n,o,re.M).group(1),16)
def call(elf,fmt,words,mis):
    e=E(elf); buf,f,sp=0x7f000100,0x7f000400,0x7f008000-(4 if mis else 0); e.seg[-1][1][0x400:0x400+len(fmt)+1]=fmt+b'\0'
    return e,buf,f,sp,words
if __name__=='__main__':
    elf=sys.argv[1]; a=sym(elf,'afmt'); val=int(sys.argv[2])
    for mis in(0,1):
        e,buf,f,sp,_=call(elf,b'Range: bytes=%U-\r\n',0,mis)
        e.w(sp,4,val&M); e.w(sp+4,4,val>>32)      # так раскладывает вызывающий: r3 пропущен, число - на вершине стека
        R=[buf,200,f,0x12345678]+[0]*9+[sp]; e.run(a,R); b,o=e.at(buf); print('стек %s:'%('сдвинут на 4' if mis else 'выровнен по 8'),bytes(b[o:o+80]).split(b'\0')[0])
