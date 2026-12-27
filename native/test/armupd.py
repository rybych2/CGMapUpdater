"""Проверка подписи обновления в ARM-сборке загрузчика (эмулятор armrun). armupd.py <CGMapUpdater.elf> [случай 0-2]   Нужен ключ подписи автора (release.py)."""
import sys,os,time; H=os.path.dirname(os.path.abspath(__file__)); sys.path[:0]=[H,os.path.join(H,'..')]
from armrun import *; import release
elf=sys.argv[1]; T0=time.time(); d=int(open(release.KEY).read(),16); bad=0
S={m[1]:int(m[0],16) for m in re.findall(r'^(\w+) \w (\S+)$',subprocess.run([os.path.join(H,'..','tools','llvm','bin','llvm-nm.exe'),elf],capture_output=True,text=True).stdout,re.M)}
M=release.manifest(d,'9.9',99999,b'x'*1000,'ru99999=Новое\n')
def go(m):
    e=E(elf); A=0x60000000; e.seg.insert(0,(A,bytearray(0x30000))); b,o=e.at(A+0x4000); b[o:o+len(m)+1]=m+b'\0'; a=S['http_get_all']      # вместо сети: r0 = текст, *r1 = длина
    for i,w in enumerate((0xE59F2008,0xE5812000,0xE59F0004,0xE12FFF1E,len(m),A+0x4000)): e.w(a+4*i,4,w)
    for n in('logw','free'): e.w(S[n],4,0xE12FFF1E)
    r=e.run(S['upd_check'],[A,A+0x8000,300]+[0]*10+[0x7f00f000],2000000000); return r-(1<<32) if r>>31 else r,e.r(A,4)
i=M.index(b'sig=')+4
CASES=(('верная подпись',M,1),('чужая подпись',M[:i]+release.sign(5,M[:i-4]).hex().encode()+b'\n',-1),('правленый текст',M.replace(b'99999',b'99998'),-1))
for n,m,w in CASES if len(sys.argv)<3 else [CASES[int(sys.argv[2])]]:
    r=go(m); ok=r[0]==w and (w<0 or r[1]==99999); bad+=not ok; print('  [%s] %s %s %.0f с'%('ok' if ok else 'ОШИБКА',n,r,time.time()-T0),flush=True)
print('ИТОГ','ok' if not bad else 'ОШИБКИ'); sys.exit(bad>0)
