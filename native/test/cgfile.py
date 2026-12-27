import struct,zlib
class Cg:
    def __init__(s,f):
        s.b=b=open(f,'rb').read(); s.h=h=struct.unpack_from('<34I',b,0)
        s.nl=h[9]; s.ro,s.rc=h[10],h[11]; s.io=h[12]; s.so,s.sl=h[14],h[15]; s.do=h[23]
        s.L=[struct.unpack_from('<9I'[:2]+'I',b,0) if 0 else struct.unpack_from('<iIII4IHH',b,h[8]+36*i) for i in range(s.nl)]
        s.R=[struct.unpack_from('<15I',b,s.ro+60*i) for i in range(s.rc)]
    def name(s,r):
        if r[0]==0xffffffff: return None
        e=s.b.index(b'\0',s.so+r[0]); return s.b[s.so+r[0]:e].decode('cp1251')
    def raw(s,r): return s.b[r[11]:r[11]+r[12]]
def unpack(d):
    if d[:4]!=b'GCPZ': return None
    tot,fl=struct.unpack_from('<II',d,4); p=12; out=[]; info=[]; z=zlib.decompressobj()
    while p<len(d):
        assert d[p:p+4]==b'GCPZ',p
        a,c=struct.unpack_from('<II',d,p+4); o=z.decompress(d[p+12:p+12+c]); assert len(o)==a,(len(o),a)
        out.append(o); info.append((a,c)); p+=12+c
    r=b''.join(out); assert len(r)==tot; return tot,fl,info,r
def pack(r,level=9,bs=500000):
    z=zlib.compressobj(level); out=[b'GCPZ'+struct.pack('<II',len(r),65539)]
    n=max(1,(len(r)+bs-1)//bs)
    for i in range(n):
        x=r[i*bs:i*bs+bs]; c=z.compress(x)+(z.flush(zlib.Z_FINISH) if i==n-1 else z.flush(zlib.Z_SYNC_FLUSH))
        out.append(b'GCPZ'+struct.pack('<II',len(x),len(c))+c)
    return b''.join(out)
