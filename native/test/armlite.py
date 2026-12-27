"""Оптимизация карты (do_sec) из ARM-сборки загрузчика в эмуляторе armrun: секции настоящей карты должны получиться
   байт в байт как у сборки для ПК. armlite.py <CGMapUpdater.elf> <исходная карта> <она же, оптимизированная на ПК> [сколько секций каждого вида]"""
import sys,os,time,tempfile; H=os.path.dirname(os.path.abspath(__file__)); sys.path[:0]=[H]
from armrun import *; from cgfile import *
elf,A,B=sys.argv[1:4]; K=int(sys.argv[4]) if len(sys.argv)>4 else 4; T=H+'/../tools/llvm/bin/'; HEAP=0x60000000; ST=0x7f001000; T0=time.time()
S={m[1]:int(m[0],16) for m in re.findall(r'^(\w+) \w (\S+)$',subprocess.run([T+'llvm-nm.exe',elf],capture_output=True,text=True).stdout,re.M)}
# malloc/realloc: выдача подряд, начало свободного места - в HEAP; free - пустая
src='''typedef unsigned u; __attribute__((section(".a"))) void *ma(u n){u*h=(u*)0x60000000;u p=*h;*h=p+((n+15)&~15u);return (void*)p;}
__attribute__((section(".b"))) void *re(unsigned char*o,u n){u*h=(u*)0x60000000;u p=*h,i;volatile unsigned char*d=(void*)p;*h=p+((n+15)&~15u);if(o)for(i=0;i<n;i++)d[i]=o[i];return (void*)p;}'''
d=tempfile.mkdtemp(); open(d+'/s.c','w').write(src); subprocess.run([T+'clang.exe','--target=armv4t-none-eabi','-marm','-Os','-ffreestanding','-c',d+'/s.c','-o',d+'/s.o'],check=True)
def code(n): subprocess.run([T+'llvm-objcopy.exe','-O','binary','--only-section='+n,d+'/s.o',d+'/o.bin'],check=True); return open(d+'/o.bin','rb').read()
MA,RE=code('.a'),code('.b')
def arm(raw,builds):
    e=E(elf); e.seg.insert(0,(HEAP,bytearray(0xC00000)))
    for a,c in((ST,MA),(ST+0x200,RE)): b,o=e.at(a); b[o:o+len(c)]=c
    for n,a in(('malloc',ST),('realloc',ST+0x200)): e.w(S[n],4,0xE51FF004); e.w(S[n]+4,4,a)
    e.w(S['free'],4,0xE12FFF1E); e.w(HEAP,4,HEAP+0x200000); b,o=e.at(HEAP+0x1000); b[o:o+len(raw)]=raw
    r=e.run(S['do_sec'],[HEAP+0x1000,len(raw),builds]+[0]*10+[0x7f00f000],400000000); p,n=e.r(S['nsm'],4),e.r(S['nsm']+4,4); b,o=e.at(p) if p else (b'',0); return r-(1<<32) if r>>31 else r,bytes(b[o:o+n])
a,b=Cg(A),Cg(B); import share_attrs; J=share_attrs.sections(a); C={}
for i in range(a.rc):
    x,y=a.raw(a.R[i]),b.raw(b.R[i])
    if x and i in J: C.setdefault(J[i],[]).append((len(x),i,x,y))
bad=n=0
for k,L in C.items():
    for _,i,x,y in sorted(L)[:K]:
        ux,uy=unpack(x)[3],unpack(y)[3]; r,o=arm(ux,int(k==2)); n+=1; ok=(o==uy if x!=y else r in(1,-1)); bad+=not ok
        print('ok    ' if ok else 'ОШИБКА',k,'секция',i,len(ux),'->',len(uy),'код',r,'%.0f с'%(time.time()-T0),flush=True)
print('ИТОГ','ok' if n and not bad else 'ОШИБКИ',n); sys.exit(bad>0 or not n)
