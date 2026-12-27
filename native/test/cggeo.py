import struct
def u24(b,p): return b[p]|b[p+1]<<8|b[p+2]<<16
def p24(v): return bytes((v&255,v>>8&255,v>>16&255))
def rd(b,p,w): return (b[p]|b[p+1]<<8 if w==2 else b[p]|b[p+1]<<8|b[p+2]<<16)
def wr(v,w): return v.to_bytes(w,'little')
def rings_dec(d,p,n,w):
    """n points total; returns list of rings"""
    x=rd(d,p,w); y=rd(d,p+w,w); p+=2*w; P=[(x,y)]; R=[P]; c_=1
    while c_<n:
        c=d[p]
        if c==0xff:
            x=rd(d,p+1,w); y=rd(d,p+1+w,w); p+=1+2*w; P=[(x,y)]; R.append(P); c_+=1; continue
        if c>0xc0:
            m=c-0xc0
            for q in d[p+1:p+1+m]:
                a=q&15; b=q>>4
                x+=a-16 if a&8 else a; y+=b-16 if b&8 else b; P.append((x,y))
            p+=1+m; c_+=m; continue
        for ax in (0,1):
            c=d[p]
            if c<0x80: v=c-128 if c&0x40 else c; p+=1
            elif c<0xc0:
                v=(c&0x3f)<<8|d[p+1]; v=v-0x4000 if v&0x2000 else v; p+=2
            else:
                assert c==0xc0,c
                v=rd(d,p+1,w)-(y if ax else x); p+=1+w
            if ax: y+=v
            else: x+=v
        P.append((x,y)); c_+=1
    assert c_==n
    return R,p
def v_enc(v,absv,w):
    if -63<=v<=63: return bytes((v&0x7f,))
    if -8192<=v<=8191: v&=0x3fff; return bytes((0x80|v>>8,v&255))
    return b'\xc0'+wr(absv,w)
MAXRUN=62
def rings_enc(R,w):
    out=[]
    for ri,P in enumerate(R):
        if ri: out.append(b'\xff')
        out.append(wr(P[0][0],w)+wr(P[0][1],w)); n=len(P)
        D=[(P[k][0]-P[k-1][0],P[k][1]-P[k-1][1]) for k in range(1,n)]
        k=0
        while k<n-1:
            j=k
            while j<n-1 and j-k<MAXRUN and -7<=D[j][0]<=7 and -7<=D[j][1]<=7: j+=1
            if j>k:
                out.append(bytes((0xc0+j-k,))+bytes((a&15)|(b&15)<<4 for a,b in D[k:j])); k=j
            else:
                a,b=D[k]; out.append(v_enc(a,P[k+1][0],w)+v_enc(b,P[k+1][1],w)); k+=1
    return b''.join(out)
def bbox(R):
    xs=[a for P in R for a,_ in P]; ys=[b for P in R for _,b in P]; return (min(xs),min(ys),max(xs),max(ys))
def bb_enc(b): return b''.join(map(p24,b))
class Smcb:
    def __init__(s,u):
        s.u=u; s.h=h=list(struct.unpack_from('<102I',u,0)); assert u[:4]==b'SMCB' and h[36]==0x198
        n=s.n=h[37]; o=0x198; P=[u[o+k*n:o+k*n+n] for k in range(9)]
        s.s1=u[h[46]:h[46]+h[47]]; s.s2=u[h[48]:h[48]+h[49]]; s.w=2 if h[25]==1 else 3
        T=P[0]; C=[a|b<<8 for a,b in zip(P[1],P[2])]
        A=[a|b<<8|c<<16 for a,b,c in zip(*P[3:6])]; B=[a|b<<8|c<<16 for a,b,c in zip(*P[6:9])]
        s.o=[(T[i],C[i],A[i],B[i]) for i in range(n)]
        a=sorted({q[2] for q in s.o if q[0]}); s.n1=dict(zip(a,a[1:]+[len(s.s1)]))
        a=sorted({q[3] for q in s.o if q[0]}); s.n2=dict(zip(a,a[1:]+[len(s.s2)]))
    def geo(s,o): return s.s1[o[2]:s.n1[o[2]]]
    def attr(s,o): return s.s2[o[3]:s.n2[o[3]]]
    def dec(s,o):
        d=s.geo(o); w=s.w
        if o[0]==44: hd=d[12:15]; n=d[15]|d[16]<<8; R,p=rings_dec(d,17,n,w)
        elif o[0]==42: hd=b''; n=o[1]; R,p=rings_dec(d,12,n,w)
        else: return None
        return hd,R,p,len(d)
    def enc(s,t,hd,R):
        n=sum(map(len,R)); b=bb_enc(bbox(R))
        return b+(hd+struct.pack('<H',n) if t==44 else b'')+rings_enc(R,s.w)

PAIRS=[0x90,0x98,0xa0,0xa8,0xb0,0xb8,0xc0,0xc8,0xd0,0xd8,0xe0,0xe8,0x138,0x178,0x180,0x188,0x190]
def al4(x): return (x+3)&~3
def rebuild(s,objs):
    """objs: list of (type,count,geo bytes,attr bytes) without the leading null object -> new SMCB bytes"""
    h=s.h; u=s.u; o1,l1,o2,l2=h[46],h[47],h[48],h[49]; tail=al4(o2+l2)
    n=len(objs)+1; T=bytearray(n); C=[0]*n; A=[0]*n; B=[0]*n; g=[]
    a0=s.s2[:min([o[3] for o in s.o if o[0]]+[l2])]; a=[a0]; pg=0; pa=len(a0)  # attributes of the null object 0
    for i,(t,c,ge,at) in enumerate(objs,1):
        T[i]=t; C[i]=c; A[i]=pg; B[i]=pa; g.append(ge); a.append(at); pg+=len(ge); pa+=len(at)
    planes=bytes(T)+b''.join(bytes(v>>sh&255 for v in V) for V,k in ((C,2),(A,3),(B,3)) for sh in range(0,8*k,8))
    n1=al4(0x198+9*n); n2=al4(n1+pg); nt=al4(n2+pa); d=nt-tail
    body=planes.ljust(n1-0x198,b'\0')+b''.join(g).ljust(n2-n1,b'\0')+b''.join(a).ljust(nt-n2,b'\0')+u[tail:]
    H=bytearray(u[:0x198])
    for p in PAIRS:
        v,c=struct.unpack_from('<II',H,p)
        if p==0x90: c=n
        elif v==0: continue
        elif v==o1 and p!=0xc0: v=n1; c=pg if p==0xb8 else c
        elif p==0xc0: v=n2; c=pa
        else:
            assert v>=tail,(hex(p),v,tail); v+=d
        struct.pack_into('<II',H,p,v,c)
    return bytes(H)+body
