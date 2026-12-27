"""Правка меню (menu_patch) из ARM-сборки установщика, в эмуляторе armrun: маленький архив -> открыть пункт -> спрятать обратно."""
import sys,io,zipfile,time; sys.path.insert(0,sys.path[0]); from armrun import *
elf=sys.argv[1]; HEAP=0x60000000; T0=time.time()
names=subprocess.run([__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','tools','llvm','bin','llvm-nm.exe'),elf],capture_output=True,text=True).stdout
S={m[1]:int(m[0],16) for m in re.findall(r'^(\w+) \w (\S+)$',names,re.M)}
def patch(z,show):
    e=E(elf); e.seg.insert(0,(HEAP,bytearray(0x400000))); L=lambda a,*c:[e.w(a+4*i,4,x) for i,x in enumerate(c)]
    # malloc: простая выдача подряд; free, logw, GetLocalTime - пустые
    L(0x7f000800,0xE59F1018,0xE5912000,0xE280000F,0xE3C0000F,0xE0823000,0xE5813000,0xE1A00002,0xE12FFF1E,HEAP); L(S['malloc'],0xE51FF004,0x7f000800)       # ldr pc,[pc,#-4]: сама функция короче заглушки
    for n in ('free','logw','GetLocalTime'): L(S[n],0xE12FFF1E)
    e.w(HEAP,4,HEAP+0x100000); b,o=e.at(HEAP+0x1000); b[o:o+len(z)]=z; sp=0x7f00e000; L(sp,HEAP+0x20,HEAP+0x24)
    r=e.run(S['menu_patch'],[HEAP+0x1000,len(z),show&M,HEAP+0x28]+[0]*9+[sp],30000000); st=e.r(HEAP+0x28,4)
    b,o=e.at(e.r(HEAP+0x20,4)) if r==1 else (b'',0); return r,st,bytes(b[o:o+e.r(HEAP+0x24,4)])
u=lambda s:b'\xff\xfe'+s.encode('utf-16le'); X=''.join('    <!-- <subseting name="%s" info="@%s_info"/> -->\r\n'%(n,n) for n in('screenshot','settings_tracks')); XO=X.replace('<!-- ','').replace(' -->',''); it='    <!--subseting name="cg_update" info="@cg_update_info" layout="Action_info"/-->\r\n    <!--subseting name="subset_quality"/-->\r\n'+X
src={'a.bin':bytes(range(256)),'rus/rus.xml':u('<string name="cg_update" value="Обновить"/>\r\n<string name="cg_update_info" value="Версию программы"/>\r\n'),'general/general.xml':u('<menu>\r\n'+'  <item name="x"/>\r\n'*12+it+'</menu>\r\n'),'z.bin':b'q'*99}
f=io.BytesIO(); z=zipfile.ZipFile(f,'w',zipfile.ZIP_DEFLATED); [z.writestr(zipfile.ZipInfo(n,(2017,1,2,3,4,6)),d,zipfile.ZIP_DEFLATED) for n,d in src.items()]; z.close(); bad=0
def chk(n,v):
    global bad; bad+=not v; print('  [%s] %s (%.0f с)'%('ok' if v else 'ОШИБКА',n,time.time()-T0),flush=True)
r,st,o=patch(f.getvalue(),1); chk('открыто: 1, был скрыт',(r,st)==(1,0)); z=zipfile.ZipFile(io.BytesIO(o)); chk('архив цел',z.testzip() is None and z.namelist()==list(src))
chk('все пункты открыты',z.read('general/general.xml')==src['general/general.xml'].replace(X.encode('utf-16le'),XO.encode('utf-16le')).replace('<!--'.encode('utf-16le'),'<'.encode('utf-16le')).replace('/-->'.encode('utf-16le'),'/>'.encode('utf-16le')))
chk('надписи',z.read('rus/rus.xml')==src['rus/rus.xml'].replace('Обновить'.encode('utf-16le'),'Обновить карты'.encode('utf-16le')).replace('Версию программы'.encode('utf-16le'),'карты и камеры'.encode('utf-16le')))
chk('чужое не тронуто',all(z.read(n)==src[n] for n in('a.bin','z.bin')))
r,st,o2=patch(o,0); z=zipfile.ZipFile(io.BytesIO(o2)); chk('спрятан cg_update, остальные остались',(r,st)==(1,1) and z.testzip() is None and z.read('general/general.xml')==src['general/general.xml'].replace(X.encode('utf-16le'),XO.encode('utf-16le')).replace(*('<!--subseting name="subset_quality"/-->'.encode('utf-16le'),'<subseting name="subset_quality"/>'.encode('utf-16le'))))
r,st,_=patch(o,-1); chk('просмотр: виден, менять нечего',(r,st)==(0,1)); print('ИТОГ','ok' if not bad else 'ОШИБКИ'); sys.exit(bad>0)
