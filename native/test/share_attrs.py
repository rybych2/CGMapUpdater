# -*- coding: utf-8 -*-
"""Хранит одинаковые атрибуты объектов один раз (фон и дороги). Объекты, их форма и сами атрибуты не меняются;
   выбрасываются только байты между записями, до которых навигатор не доходит.
   python share_attrs.py исходная.cgnet результат.cgnet"""
import sys,os,struct,collections,multiprocessing as mp
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from cgfile import *; from cggeo import *
ROADS=('InfRouter.dcm','SubRouter.dcm')
SIZE={1:4,2:4,3:8,4:3,10:4,11:2,12:2,13:1,14:1}  # длины полей - как их читает навигатор (CityGuideCE.exe, 0x3020f4)
def reclen(a,p=0):
    """точная длина записи атрибутов: код 2 байта, число полей, поля (код 2, вид 1, данные)"""
    c=a[p+2]; q=p+3
    for _ in range(c):
        t=a[q+2]; q+=3
        if t in SIZE: q+=SIZE[t]
        elif t==6: q+=2+2*(a[q]|a[q+1]<<8)
        elif t==15: q=a.index(0,q)+1
        else: raise ValueError('вид поля %d'%t)
    if q>len(a): raise ValueError('запись длиннее места')
    return q-p
def share(u):
    s=Smcb(u); h=s.h; n=s.n; o2,l2=h[48],h[49]; tail=al4(o2+l2); live=[o[3] for o in s.o if o[0]]
    if not live: return u
    m0=min(live); out=bytearray(s.s2[:m0]); pool={}; B=[0]*n
    for i,o in enumerate(s.o):
        if not o[0] and o[3]<=m0: B[i]=o[3]; continue
        a=s.attr(o) if o[0] else s.s2[o[3]:]  # пустые объекты есть в середине кусков исходных карт
        a=a[:reclen(a)]; p=pool.get(a)  # хвосты, на которые никто не ссылается, не переносятся
        if p is None: p=pool[a]=len(out); out+=a
        B[i]=p
    nt=al4(o2+len(out)); d=nt-tail; H=bytearray(u[:0x198])
    for p in PAIRS:
        v,c=struct.unpack_from('<II',H,p)
        if p==0xc0: c=len(out)
        elif v>=tail: v+=d
        else: assert v<=o2,(hex(p),v,o2)
        struct.pack_into('<II',H,p,v,c)
    b=0x198+6*n; planes=b''.join(bytes(x>>k&255 for x in B) for k in(0,8,16))
    return bytes(H)+u[0x198:b]+planes+u[b+3*n:o2]+bytes(out).ljust(nt-o2,b'\0')+u[tail:]
def job(d):
    u=unpack(d)[3]; r=share(u)
    if len(r)>=len(u): return d,len(u),len(u)
    return pack(r),len(u),len(r)
def sections(m):
    """номер секции -> вид: 1 площади, 2 здания, 8000 линии, 24000 подписи, 'дороги'"""
    J={}
    for l in m.L:
        if l[2] in(1,2,8000,24000): J.update({i:l[2] for i in range(l[8],l[8]+l[9]) if m.R[i][12]})
    J.update({i:'дороги' for i in range(m.rc) if m.R[i][12] and m.name(m.R[i]) in ROADS}); return J
def main(src,dst):
    assert os.path.abspath(src)!=os.path.abspath(dst)
    m=Cg(src); hdr=bytearray(m.b[:m.do]); J=sections(m); ids=list(J)
    with mp.Pool() as p: res=dict(zip(ids,p.map(job,[m.raw(m.R[i]) for i in ids],chunksize=4)))
    S=collections.defaultdict(lambda:[0]*4); pos=m.do; data=[]
    for i in sorted((i for i in range(m.rc) if m.R[i][12]),key=lambda i:m.R[i][11]):
        old=m.raw(m.R[i]); new=old
        if i in res: new,a,b=res[i]; S[J[i]]=[x+y for x,y in zip(S[J[i]],(a,b,len(old),len(new)))]
        struct.pack_into('<II',hdr,m.ro+60*i+44,pos,len(new)); data.append(new); pos+=len(new)
    os.makedirs(os.path.dirname(os.path.abspath(dst)),exist_ok=True)
    with open(dst+'.part','wb') as f: f.write(hdr); f.writelines(data)
    os.replace(dst+'.part',dst)
    N={1:'площади',2:'здания',8000:'линии',24000:'подписи','дороги':'дороги'}
    for k in N:
        if k in S: a=[x/1e6 for x in S[k]]; print('%-8s в памяти %6.1f > %-6.1f МБ   в файле %6.2f > %-6.2f МБ'%(N[k],*a))
    T=[sum(v[q] for v in S.values())/1e6 for q in range(4)]; print('%-8s в памяти %6.1f > %-6.1f МБ   в файле %6.2f > %-6.2f МБ'%('всего',*T)); print('Файл карты: %.1f > %.1f МБ'%(len(m.b)/1e6,pos/1e6))
if __name__=='__main__': main(sys.argv[1],sys.argv[2])
