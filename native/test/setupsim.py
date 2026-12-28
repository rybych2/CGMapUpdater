# -*- coding: utf-8 -*-
"""Проверка установщика с SD-карты на ПК. Окна - на скрытом рабочем столе; случаи можно запускать одновременно, каждый со своей рабочей папкой.
   setupsim.py <pc/CGSetup.exe> <CGMapUpdater.exe> <папка с оригиналами СитиГида> <рабочая папка>
   Оболочка изображается так же, как в G3NavHMI: событие updatet_Navi -> поток ищет UPDATE\\Updater.exe, ждёт его, потом запускает навигатор."""
import sys; import hidden      # окна - только на скрытом рабочем столе
import ctypes as C, ctypes.wintypes as W, os, sys, time, shutil, threading, subprocess, zipfile, io, hashlib, struct
u=C.WinDLL('user32',use_last_error=True); k=C.WinDLL('kernel32',use_last_error=True)
for f in ('FindWindowW','WindowFromPoint','GetDlgItem'): getattr(u,f).restype=W.HWND
u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]; u.GetWindowTextW.argtypes=[W.HWND,W.LPWSTR,C.c_int]; u.GetDlgItem.argtypes=[W.HWND,C.c_int]; u.IsWindowVisible.argtypes=[W.HWND]
k.CreateEventW.restype=W.HANDLE; k.SetEvent.argtypes=[W.HANDLE]; k.WaitForSingleObject.argtypes=[W.HANDLE,W.DWORD]
exe,loader,orig,base=sys.argv[1:5]; bad=[]; LP='LangPack800x480.rsr'; EV='updatet_Navi_%d'%os.getpid()
def chk(n,v,extra=''):
    if not v: bad.append(n)
    print('  [%s] %s %s'%('ok' if v else 'ОШИБКА',n,extra),flush=True)
def waitfor(f,t):
    e=time.time()+t
    while time.time()<e:
        if f(): return True
        time.sleep(.05)
    return False
def rd(p):
    with open(p,'rb') as f: return f.read()
Z=lambda p:zipfile.ZipFile(io.BytesIO(rd(p)))      # файл не держим открытым: установщик не смог бы его заменить
class Unit:                                     # магнитола: папки и поток оболочки
    def __init__(s,name,src=orig,lang=29301,where='SDMMC/CityGuide',nav=None,env={}):
        s.env=env; s.r=os.path.abspath(os.path.join(base,name)); s.cg=s.r+'/'+where; s.up=s.r+'/SDMemory/UPDATE'; os.makedirs(s.cg); os.makedirs(s.up)
        for f in ('default.ini',LP): shutil.copyfile(os.path.join(src,f),s.cg+'/'+f)
        shutil.copyfile(os.path.join(orig,'CityGuideCE.exe'),s.cg+'/CityGuideCE.exe')
        if nav: open(s.cg+'/CityGuideCE.exe','wb').write(nav)
        open(s.cg+'/settings.ini','wb').write(('language=1\r\nlanguage_id=%d\r\n'%lang).encode('utf-16le'))
        shutil.copyfile(exe,s.up+'/Updater.exe'); shutil.copyfile(loader,s.up+'/CGMapUpdater.exe'); s.runs=[]; s.navs=0; s.stop=0
        s.ev=k.CreateEventW(None,False,False,EV); k.WaitForSingleObject(s.ev,0); s.t=threading.Thread(target=s.loop,daemon=True); s.t.start()
    def loop(s):
        while not s.stop:
            if k.WaitForSingleObject(s.ev,100): continue
            if os.path.exists(s.up+'/Updater.exe'):
                p=subprocess.Popen([s.up+'/Updater.exe'],env=dict(os.environ,CGSETUP_ROOT=s.r.replace('/','\\'),CGSETUP_EVENT=EV,**s.env)); t=time.time(); s.p=p; p.wait(); s.runs.append(time.time()-t)
            s.navs+=1
    def tile(s): k.SetEvent(s.ev)
    def wnd(s,t=5): waitfor(lambda:u.FindWindowW('CGSETUP',None) and u.IsWindowVisible(u.FindWindowW('CGSETUP',None)),t); return u.FindWindowW('CGSETUP',None)
    def btns(s):                                # два одинаковых чтения подряд: кнопки скрываются по одной
        a=s._btns()
        while True:
            time.sleep(.06); b=s._btns()
            if a==b: return a
            a=b
    def _btns(s):
        h=s.wnd(); r=[]
        for i in range(3):
            b=u.GetDlgItem(h,200+i); t=C.create_unicode_buffer(80); u.GetWindowTextW(b,t,80)
            if u.IsWindowVisible(b): r.append(t.value)
        return r
    def tick(s): u.PostMessageW(s.wnd(),0x111,210,0); time.sleep(.25)          # галочка «кэш 60 МБ»
    def tap(s,id,x=20,y=20,up=None):            # настоящее касание кнопки или галочки
        h=u.GetDlgItem(s.wnd(),id); u.PostMessageW(h,0x201,1,y<<16|x); u.PostMessageW(h,0x202,0,(up or y)<<16|x); time.sleep(.3)
    def box(s): return bool(u.IsWindowVisible(u.GetDlgItem(s.wnd(),210)))
    def press(s,i): u.PostMessageW(s.wnd(),0x111,200+i,0)
    def shot(s,n):
        if 'hidden' in sys.modules: time.sleep(.2); sys.modules['hidden'].grab(s.wnd()).save(os.path.join(base,n+'.png'))
    def forget(s):                              # будто прошло больше 20 с
        f=s.r+'/Temp/cgsetup.tmp'; os.path.exists(f) and os.remove(f)
    def close(s,n):                             # закрыть и дождаться запуска навигатора
        s.press(n); ok=waitfor(lambda:s.navs>=s.n0+1,5); return ok
    def go(s): s.n0=s.navs; s.tile(); return s.wnd()
    def end(s): s.stop=1; s.t.join()
    def log(s): return rd(s.up+'/CGSetup.log').decode('utf-16')
def ini(b): return b.decode('utf-16le').split('\r\n')
EXTRA=[('<!--subseting name="subset_quality"/-->','    <subseting name="subset_quality"/>\r\n')]+[('<!-- <subseting name="%s" info="@%s_info" layout="Action_info"/> -->'%(n,n),'    <subseting name="%s" info="@%s_info" layout="Action_info"/>\r\n'%(n,n)) for n in('screenshot','settings_tracks')]
def opened(t):
    for h,v in EXTRA: t=t.replace(h,v.strip())
    return t
def langpack_ok(a,b,visible=True):
    za,zb=Z(a),Z(b); chk('архив цел',zb.testzip() is None); chk('состав и порядок те же',za.namelist()==zb.namelist())
    diff=[n for n in za.namelist() if za.read(n)!=zb.read(n)]; chk('изменены только меню и надписи',set(diff)<={'general/general.xml','rus/rus.xml','eng/eng.xml','de/de.xml'},diff)
    chk('даты изменённых записей другие',all(za.getinfo(n).date_time!=zb.getinfo(n).date_time for n in diff)); chk('даты остальных прежние',all(za.getinfo(n).date_time==zb.getinfo(n).date_time for n in za.namelist() if n not in diff+['general/general.xml']))
    r=rd(b); pos=0                               # записи идут подряд без дыр, даты в обоих заголовках равны
    for i in zb.infolist():
        lo=i.header_offset; nl,xl=r[lo+26]|r[lo+27]<<8,r[lo+28]|r[lo+29]<<8
        if lo!=pos or r[lo:lo+4]!=b'PK\3\4': chk('запись на месте '+i.filename,False); break
        t=r[lo+10]|r[lo+11]<<8|(r[lo+12]|r[lo+13]<<8)<<16; d=i.date_time
        if t!=(d[0]-1980)<<25|d[1]<<21|d[2]<<16|d[3]<<11|d[4]<<5|d[5]//2: chk('дата в записи '+i.filename,False)
        pos=lo+30+nl+xl+i.compress_size
    else: chk('записи идут подряд',True)
    g=zb.read('general/general.xml').decode('utf-16'); chk('пункт меню '+('открыт' if visible else 'скрыт'),('    <subseting name="cg_update" info="@cg_update_info" layout="Action_info"/>\r\n' in g)==visible); chk('детализация, снимок, треки открыты',all(g.count(v)==1 and h not in g for h,v in EXTRA))
    return za,zb
def title(U,t): return waitfor(lambda:U.btns()==t,5)
T0=time.time(); which=sys.argv[5:]
def case(n):
    if which and n not in which: return False
    print('== %s (%.0f с)'%(n,time.time()-T0),flush=True); return True
O=lambda f:os.path.join(orig,f)
if case('установка'):
    U=Unit('u1'); chk('окно есть',U.go()); chk('кнопки',U.btns()==['Установить','Открыть СитиГид'],U.btns()); U.shot('ru1'); U.press(0)
    chk('готово',waitfor(lambda:U.btns()==['Открыть СитиГид'],15)); U.shot('ru2'); chk('навигатор ещё не запущен',U.navs==0)
    chk('загрузчик на месте',rd(U.cg+'/CGMapUpdater.exe')==rd(loader))
    a,b=ini(rd(O('default.ini'))),ini(rd(U.cg+'/default.ini')); d=[(x,y) for x,y in zip(a,b) if x!=y]; chk('default.ini: одна строка',len(a)==len(b) and len(d)==1 and d[0][1].lower().endswith('\\sdmmc\\cityguide\\cgmapupdater.exe'),d)
    langpack_ok(O(LP),U.cg+'/'+LP); chk('оригиналы сохранены',all(rd(U.cg+'/CGMapUpdater.bak/'+f)==rd(O(f)) for f in ('default.ini',LP)))
    z=Z(U.cg+'/'+LP); chk('надписи',all(w in z.read(n).decode('utf-16') for n,w in (('rus/rus.xml','name="cg_update" value="Обновить карты"'),('eng/eng.xml','name="cg_update" value="Update maps"'),('de/de.xml','name="cg_update" value="Karten laden"'))))
    chk('мусора нет',not [f for f in os.listdir(U.cg) if f.endswith('.new')]); chk('навигатор запущен после выхода',U.close(0))
    U.tile(); time.sleep(1.5); chk('лишнее касание сразу после выхода: окна нет',not u.FindWindowW('CGSETUP',None) and len(U.runs)==2 and U.runs[1]<1.5,U.runs)
    U.forget(); before={f:rd(U.cg+'/'+f) for f in ('default.ini',LP)}; U.go(); chk('второй раз: уже установлено',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1]=='Удалить',U.btns()); U.shot('ru3')
    U.tile(); time.sleep(.6); n=len(U.runs)                         # касание плитки при открытом окне съедается
    chk('само продолжает через 20 с',waitfor(lambda:U.navs>=U.n0+1,24)); time.sleep(.7); chk('второго запуска нет',len(U.runs)==n+1); chk('ничего не переписано',all(rd(U.cg+'/'+f)==b for f,b in before.items()))
    U.forget(); U.go(); U.press(1); chk('удалено',waitfor(lambda:U.btns()==['Открыть СитиГид'],15)); U.shot('ru4'); chk('exe убран',not os.path.exists(U.cg+'/CGMapUpdater.exe'))
    chk('default.ini как был',rd(U.cg+'/default.ini')==rd(O('default.ini'))); za,zb=langpack_ok(O(LP),U.cg+'/'+LP,False); chk('general.xml как был, но три пункта остались',opened(za.read('general/general.xml').decode('utf-16'))==zb.read('general/general.xml').decode('utf-16')); U.close(0)
    U.forget(); U.go(); chk('можно поставить снова',U.btns()==['Установить','Открыть СитиГид'],U.btns()); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); langpack_ok(O(LP),U.cg+'/'+LP); chk('оригинал в копии прежний',rd(U.cg+'/CGMapUpdater.bak/'+LP)==rd(O(LP))); U.close(0); U.end()
if case('скрытые пункты'):
    def edit(U,f):                              # правка general.xml в файле «магнитолы»
        z=Z(U.cg+'/'+LP); b=io.BytesIO(); o=zipfile.ZipFile(b,'w',zipfile.ZIP_DEFLATED)
        for i in z.infolist(): d=z.read(i); o.writestr(zipfile.ZipInfo(i.filename,i.date_time),b'\xff\xfe'+f(d.decode('utf-16')).encode('utf-16le') if i.filename=='general/general.xml' else d,zipfile.ZIP_DEFLATED)
        o.close(); open(U.cg+'/'+LP,'wb').write(b.getvalue())
    G=lambda U:Z(U.cg+'/'+LP).read('general/general.xml').decode('utf-16'); H,V='<!--subseting name="subset_quality"/-->','<subseting name="subset_quality"/>'
    U=Unit('q1'); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); U.close(0); edit(U,lambda t:t.replace(V,H)); chk('спрятали обратно',H in G(U)); U.forget(); U.go(); chk('без неё предлагает доустановить',U.btns()==['Обновить','Удалить','Открыть СитиГид'],U.btns()); U.press(0); chk('доустановлено',waitfor(lambda:U.btns()==['Открыть СитиГид'],15) and V in G(U)); U.close(0); U.end()
    HT,VT=EXTRA[2][0],EXTRA[2][1].strip(); U=Unit('q4'); edit(U,lambda t:opened(t).replace(VT,HT)); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); chk('открывает только недостающий',G(U).count(VT)==1 and HT not in G(U) and G(U).count(V)==1); U.close(0); U.end()
    U=Unit('q2'); edit(U,lambda t:t.replace(H,V)); t=G(U); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); chk('уже открытую не трогает',G(U).count(V)==1 and H not in G(U)); U.close(0); U.end()
    A='    <subseting name="cg_update" info="@cg_update_info" layout="Action_info"/>\r\n'; ALL=lambda t:opened(t).replace('<!--subseting name="cg_update" info="@cg_update_info" layout="Action_info"/-->',A.strip())
    U=Unit('q5'); edit(U,ALL); t=G(U); U.go(); U.tick(); U.press(0); chk('всё уже открыто: установлено',title(U,['Открыть СитиГид'])); chk('пункты не изменены и не задвоены',G(U)==t and G(U).count('<subseting name="cg_update"')==1); U.close(0); b=rd(U.cg+'/'+LP); U.forget(); U.go(); chk('второй запуск: всё стоит',U.btns()[1:]==['Удалить'],U.btns()); U.close(0); chk('файл меню больше не переписывается',rd(U.cg+'/'+LP)==b); U.end()
    U=Unit('q6'); edit(U,lambda t:t.replace('    <!--subseting name="cg_update"',A+'    <!--subseting name="cg_update"').replace('    '+H,'    '+H+'\r\n    '+V)); t=G(U); U.go(); U.tick(); U.press(0); chk('открыт отдельной строкой: дубля нет',title(U,['Открыть СитиГид']) and all(G(U).count('<subseting name="%s"'%n)==1 for n in('cg_update','subset_quality')),t!=''); U.close(0); U.end()
    U=Unit('q3'); edit(U,lambda t:t.replace('    '+H+'\r\n','')); U.go(); U.press(0); chk('версия без этого пункта: загрузчик ставится',waitfor(lambda:U.btns()==['Открыть СитиГид'],15) and 'subset_quality' not in G(U) and VT in G(U) and 'треки: -1 1 1' in U.log()); U.close(0); U.end()
if case('отказ'):
    U=Unit('u2'); U.go(); chk('СитиГид запущен',U.close(1)); chk('ничего не тронуто',sorted(os.listdir(U.cg))==sorted(['default.ini',LP,'CityGuideCE.exe','settings.ini']) and rd(U.cg+'/'+LP)==rd(O(LP))); U.end()
if case('обновление'):
    U=Unit('u3',lang=25966); open(U.cg+'/CGMapUpdater.exe','wb').write(b'MZ old'); open(U.cg+'/CGMapUpdater.ini','wb').write(b'keep'); U.go(); chk('кнопки',U.btns()==['Update','Remove','Open CityGuide'],U.btns()); U.shot('en1'); U.press(0)
    chk('готово',waitfor(lambda:U.btns()==['Open CityGuide'],15)); U.shot('en2'); chk('exe новый, ini прежний',rd(U.cg+'/CGMapUpdater.exe')==rd(loader) and rd(U.cg+'/CGMapUpdater.ini')==b'keep'); U.close(0); U.end()
if case('новее на магнитоле'):               # загрузчик обновился сам, а на карте прежний
    L=rd(loader); m=__import__('re').search(rb'CGMU-BUILD=(\d+);',L); assert m; ver=lambda b:L[:m.start()]+b'CGMU-BUILD=%d;'%b+L[m.end():]
    U=Unit('v1'); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); U.close(0); NEW=ver(21007); open(U.cg+'/CGMapUpdater.exe','wb').write(NEW); time.sleep(1); U.forget(); U.go(); chk('новее: «Уже установлено»',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1]=='Удалить',U.btns()); chk('в журнале версия',"новее (2.10.7)" in U.log(),U.log()[-300:]); U.shot('nw1'); U.press(1); chk('удаляется',waitfor(lambda:not os.path.exists(U.cg+'/CGMapUpdater.exe'),10)); U.close(0); U.end()
    U=Unit('v2'); open(U.cg+'/CGMapUpdater.exe','wb').write(NEW); U.go(); chk('новее, но пункта меню нет: чинится',U.btns()[0]=='Обновить',U.btns()); U.press(0); chk('готово',waitfor(lambda:'установка: готово' in U.log(),15)); chk('новая версия не затёрта',rd(U.cg+'/CGMapUpdater.exe')==NEW); time.sleep(.3); U.close(0); U.end()
    U=Unit('v3'); open(U.cg+'/CGMapUpdater.exe','wb').write(ver(20800)); U.go(); U.press(0); chk('старая заменяется',waitfor(lambda:rd(U.cg+'/CGMapUpdater.exe')==L,15)); waitfor(lambda:'установка: готово' in U.log(),10); time.sleep(.3); U.close(0); U.end()
    U=Unit('v4'); open(U.cg+'/CGMapUpdater.exe','wb').write(NEW[:200000]); U.go(); U.press(0); chk('обрезок новой заменяется',waitfor(lambda:rd(U.cg+'/CGMapUpdater.exe')==L,15)); waitfor(lambda:'установка: готово' in U.log(),10); time.sleep(.3); U.close(0); U.end()
if case('обрыв питания'):
    U=Unit('u4',lang=25701); os.rename(U.cg+'/'+LP,U.cg+'/'+LP+'.new'); open(U.cg+'/default.ini.new','wb').write(b'half'); U.go(); chk('меню восстановлено',rd(U.cg+'/'+LP)==rd(O(LP))); chk('недописанный убран',not os.path.exists(U.cg+'/default.ini.new') and rd(U.cg+'/default.ini')==rd(O('default.ini')))
    chk('кнопки',U.btns()==['Installieren','CityGuide öffnen'],U.btns()); U.shot('de1'); U.press(0); waitfor(lambda:U.btns()==['CityGuide öffnen'],15); U.shot('de2'); langpack_ok(O(LP),U.cg+'/'+LP); U.close(0); U.end()
if case('ошибки'):
    U=Unit('u5'); open(U.up+'/CGMapUpdater.exe','wb').write(rd(loader)[:100000]); U.go(); U.press(0); chk('обрезанный exe не ставится',waitfor(lambda:'повреждён' in U.log(),5)); time.sleep(.3); U.shot('ru5'); chk('файлы целы',rd(U.cg+'/'+LP)==rd(O(LP)) and rd(U.cg+'/default.ini')==rd(O('default.ini')) and not os.path.exists(U.cg+'/CGMapUpdater.exe')); U.close(1); U.end()
    U=Unit('u6'); os.remove(U.cg+'/CityGuideCE.exe'); U.go(); chk('нет СитиГида: только выход',U.btns()==['Открыть СитиГид'],U.btns()); U.close(0); U.end()
    U=Unit('u7'); b=rd(U.cg+'/CityGuideCE.exe').replace(b'UpdaterPath=',b'UpdaterPbth='); open(U.cg+'/CityGuideCE.exe','wb').write(b); U.go(); chk('неподходящая версия: только выход',U.btns()==['Открыть СитиГид'],U.btns()); U.shot('ru6'); U.close(0); chk('ничего не тронуто',rd(U.cg+'/'+LP)==rd(O(LP))); U.end()
    U=Unit('u8'); b=bytearray(rd(U.cg+'/'+LP)); z=Z(O(LP)); b[z.getinfo('general/general.xml').header_offset+100]^=255; open(U.cg+'/'+LP,'wb').write(b); U.go(); U.press(0); chk('повреждённое меню: отказ',waitfor(lambda:'НЕ УДАЛАСЬ' in U.log(),8)); chk('файл не переписан',rd(U.cg+'/'+LP)==bytes(b)); time.sleep(.3); U.close(1); U.end()
    U=Unit('u9'); os.chmod(U.cg+'/'+LP,0o444); U.go(); U.press(0); chk('файл не заменить: отказ',waitfor(lambda:'НЕ УДАЛАСЬ' in U.log(),8)); os.chmod(U.cg+'/'+LP,0o666); chk('меню цело',rd(U.cg+'/'+LP)==rd(O(LP))); time.sleep(.3); chk('повтор после ошибки',U.btns()[0] in('Установить','Обновить','Установить снова'),U.btns()); U.press(0); chk('со второго раза готово',waitfor(lambda:U.btns()==['Открыть СитиГид'],15)); U.close(0); U.end()
def maps(U,names,osm=()):                       # штатные - случайные байты; OSM - с настоящим словом в заголовке
    m=U.cg+'/CGMaps'; os.makedirs(m+'/Sub',exist_ok=True)
    for n in names: open(m+'/'+n,'wb').write(b'PMGC'+n.encode()*90000)
    for n in osm: open(m+'/'+n,'wb').write(b'PMGC'+b'\0'*0x2600+b'OpenStreetMap (converted by KonTur)\0'+n.encode())
    for n in ('CGMaps.atlas','SpeedCam.bkm','Poi.bkm'): open(m+'/'+n,'wb').write(n.encode())
def tree(d): return {os.path.relpath(os.path.join(p,f),d).replace('\\','/'):rd(os.path.join(p,f)) for p,_,fs in os.walk(d) for f in fs}
STOCK=['77Mos.cgnet','50mos.CGNET','Sub/world.cgnet']; OSM=['RU-ROS-OSM.cgnet','RU-OVRV-OSM.cgnet','moi.cgnet']; SIDE=['SpeedCam.bkm','Poi.bkm']
M3=['Отложить','Удалить совсем','Назад']; B3=['Вернуть','Удалить совсем','Назад']; FIN=['Открыть СитиГид','Назад']
if case('штатные карты'):
    U=Unit('m1'); maps(U,STOCK,OSM); t0=tree(U.cg+'/CGMaps'); U.go(); U.press(0); chk('после установки предлагает карты',title(U,['Открыть СитиГид','Штатные карты'])); U.shot('m_done'); U.press(1); chk('экран карт',title(U,M3),U.btns()); U.shot('m_maps')
    U.press(0); chk('отложены',title(U,FIN)); U.shot('m_aside'); m,a=tree(U.cg+'/CGMaps'),tree(U.cg+'/CGMaps_stock'); chk('в CGMaps только OSM, камеры, закладки',sorted(m)==sorted(OSM+SIDE),sorted(m)); chk('отложенные целы',a=={n:t0[n] for n in STOCK},sorted(a)); chk('остальное не изменено',all(m[n]==t0[n] for n in m))
    U.press(1); waitfor(lambda:len(U.btns())==3,5); chk('уже установлено + карты',U.btns()[1:]==['Удалить','Штатные карты'],U.btns()); U.shot('m_already'); U.press(2); chk('можно вернуть',title(U,B3),U.btns()); U.shot('m_back'); U.press(0); chk('возвращены',title(U,FIN)); m=tree(U.cg+'/CGMaps'); chk('всё как было, без индекса',m=={n:v for n,v in t0.items() if n!='CGMaps.atlas'}); chk('пустая папка',not tree(U.cg+'/CGMaps_stock'))
    U.press(1); waitfor(lambda:[len(b:=U.btns()),*b[1:2]]==[3,'Удалить'],5); U.press(2); title(U,M3); U.press(1); chk('спрашивает',title(U,['Да, удалить','Назад']),U.btns()); U.shot('m_ask'); U.press(1); chk('«Назад» не удаляет',title(U,M3) and len(tree(U.cg+'/CGMaps'))==len(OSM+SIDE+STOCK))
    U.press(1); title(U,['Да, удалить','Назад']); U.press(0); chk('удалены',title(U,FIN)); m=tree(U.cg+'/CGMaps'); chk('осталось только своё',m=={n:t0[n] for n in OSM+SIDE},sorted(m)); U.press(1); chk('кнопки карт больше нет',waitfor(lambda:U.btns()[1:]==['Удалить'],5),U.btns()); U.close(0); U.end()
if case('карты без OSM'):
    U=Unit('m2',lang=25701); maps(U,STOCK); U.go(); U.press(0); waitfor(lambda:[len(b:=U.btns()),*b[1:2]]==[2,'Originalkarten'],15); U.shot('m_de0'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.shot('m_de1'); U.press(1); waitfor(lambda:len(U.btns())==2,5); U.shot('m_de2'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.press(0); waitfor(lambda:len(U.btns())==2,5); U.shot('m_de3'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.shot('m_de4'); U.close(0); U.end()
    U=Unit('m3',lang=25966); maps(U,STOCK,['RU-ROS-OSM.cgnet']); U.go(); U.press(0); waitfor(lambda:[len(b:=U.btns()),*b[1:2]]==[2,'Stock maps'],15); U.shot('m_en0'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.shot('m_en1')
    f=open(U.cg+'/CGMaps/Sub/world.cgnet','rb'); U.press(1); waitfor(lambda:len(U.btns())==2,5); U.press(0); chk('занятый файл: честная ошибка',waitfor(lambda:U.btns()==['Back','Open CityGuide'],5),U.btns()); U.shot('m_en2'); f.close(); chk('занятый остался',os.path.exists(U.cg+'/CGMaps/Sub/world.cgnet')); U.close(1); U.end()
if case('обзорные других стран'):
    for i,(osm,miss) in enumerate(((['CZ-PL-OSM.cgnet','RU-OVRV-OSM.cgnet'],'CZ-OVRV'),(['HR-FULL-OSM.cgnet'],'нет'),(['RS-C-L-OSM.cgnet','RS-OVRV-L-OSM.cgnet'],'нет'),(['cz-pl-OSM.cgnet','CZ-OVRV-OSM.cgnet','RU-ROS-OSM.cgnet'],'RU-OVRV'),(['RU-OVRV-OSM.cgnet'],'нет'))):
        U=Unit('o%d'%i); maps(U,STOCK,osm); U.go(); U.press(0); title(U,['Открыть СитиГид','Штатные карты']); chk('%s: не хватает %s'%(osm,miss),'не хватает обзорной: %s,'%miss in U.log(),[l for l in U.log().split('\n') if 'обзорн' in l]); U.press(1); title(U,M3)
        if i==0: U.shot('o_cz')
        U.press(2); chk('назад',waitfor(lambda:U.btns()[1:]==['Удалить','Штатные карты'],5)); U.close(0); U.end()
if case('карт нет вовсе'):
    U=Unit('m4'); maps(U,[],OSM); U.go(); U.press(0); chk('лишней кнопки нет',title(U,['Открыть СитиГид'])); U.close(0); chk('индекс не тронут',os.path.exists(U.cg+'/CGMaps/CGMaps.atlas')); U.end()
if case('журнал'):
    U=Unit('l1'); lg,old=U.up+'/CGSetup.log',U.up+'/CGSetup.old.log'; day=time.strftime('%Y-%m-%d'); enc=lambda t:b'\xff\xfe'+t.encode('utf-16le')
    def run(a,b=None):                          # положить журнал и копию, запустить, вернуть, что стало
        for f,x in ((lg,a),(old,b)):
            if os.path.exists(f): os.remove(f)
            if x is not None: open(f,'wb').write(x)
        U.forget(); U.go(); U.press(1); waitfor(lambda:U.navs>=U.n0+1,5); return rd(lg),(rd(old) if os.path.exists(old) else None)
    Y=enc('2026-01-05 10:00:00  вчерашнее\r\n'); N=enc(day+' 00:00:01  сегодняшнее\r\n'); fresh=lambda x:x[:2]==b'\xff\xfe' and x.decode('utf-16').startswith(day) and '---- установщик' in x.decode('utf-16').splitlines()[0]
    a,b=run(None); chk('журнала не было: новый, копии нет',fresh(a) and b is None)
    a,b=run(N,b'old'); chk('тот же день: дописан, копия прежняя',a.startswith(N) and len(a)>len(N) and b==b'old')
    a,b=run(Y,None); chk('другой день: новый, прежний в копии',fresh(a) and b==Y)
    a,b=run(Y,b'old'); chk('старая копия заменена, она одна',fresh(a) and b==Y and [f for f in sorted(os.listdir(U.up)) if 'log' in f]==['CGSetup.log','CGSetup.old.log'])
    for d in ('2005-01-01','2006-06-01','2041-01-01'):      # часы магнитолы сбились или вернулись: важно только совпадение даты
        S=enc(d+' 00:00:05  сбитые часы\r\n'); a,b=run(S,N); chk('дата '+d+': новый журнал, прежний в копии',fresh(a) and b==S)
    big=N+enc(day+' 00:00:02  '+'x'*90+'\r\n')[2:]*5000; a,b=run(big); chk('за день больше 600 КБ - не обрезан',a.startswith(big) and b is None,len(a))
    a,b=run(N+enc('2026-01-05 10:00:00  вчера')[2:]); chk('считается первая запись',b is None)
    a,b=run((day+' 09:00:00  строка\r\n').encode()); chk('UTF-8 этого дня переведён и дописан',a.startswith(enc(day+' 09:00:00  строка\r\n')) and b is None)
    a,b=run('2026-01-05 09:00:00  строка\r\n'.encode()); chk('UTF-8 другого дня - в копию',fresh(a) and b==enc('2026-01-05 09:00:00  строка\r\n'))
    a,b=run(b'\xff\xfe?'); chk('обрывок - в копию',fresh(a) and b==b'\xff\xfe?')
    os.remove(lg); open(lg,'wb').write(Y); open(old,'wb').write(b'busy'); f=open(old,'rb'); U.forget(); U.go(); U.press(1); waitfor(lambda:U.navs>=U.n0+1,5); f.close(); a=rd(lg); chk('копия занята: журнал не потерян',a.startswith(Y) and 'не переименован' in a.decode('utf-16')); U.end()
EXE=rd(O('CityGuideCE.exe')); sha=lambda b:hashlib.sha256(b).hexdigest(); OLD='9b63221d8635d0d238f04779601c812c85f8324a79d1736546ca111504931be0'; OLDP='68b50a1fd1bb3d21cd7373fc12428dd3c94e8eb6ef27b0d1c46abecfc764b466'
def mod(at,b): return EXE[:at]+b+EXE[at+len(b):]
BIG=mod(0x2b54e0,struct.pack('<I',60000000)); FULL=BIG[:0x527f48]+'7.9.7.241'.encode('utf-16le')+BIG[0x527f48+18:]; NEW=sha(FULL); FIN1=['Открыть СитиГид']; INST=['Установить','Открыть СитиГид']; nav=lambda U:sha(rd(U.cg+'/CityGuideCE.exe')); BAK=lambda U:U.cg+'/CGMapUpdater.bak/CityGuideCE.exe'
if case('кэш'):
    chk('образцы те',sha(EXE)==OLD and sha(BIG)==OLDP and [i for i in range(len(EXE)) if EXE[i]!=FULL[i]]==[0x2b54e0,0x2b54e1,0x2b54e2,0x2b54e3,0x527f58])
    U=Unit('k1'); U.go(); chk('галочка есть',U.box()); U.shot('k1a'); U.tap(210); U.shot('k1b'); U.tap(210); U.tap(200,up=200); time.sleep(.3); chk('палец увели с кнопки - ничего',U.btns()==INST,U.btns()); U.tap(200); chk('установлено с кэшем',title(U,FIN1)); chk('файл байт в байт как проверенный',nav(U)==NEW); chk('оригинал сохранён',sha(rd(BAK(U)))==OLD); chk('на итоге галочки нет',not U.box()); U.shot('k1c'); U.close(0)
    U.forget(); U.go(); chk('уже установлено',U.btns()[1:]==['Удалить'] and 'кэш: 60 МБ' in U.log(),U.btns()); U.shot('k1d'); U.tick(); chk('сняли - «Применить»',U.btns()==['Применить','Удалить'],U.btns()); U.tick(); chk('вернули - применять нечего, отсчёт не идёт',U.btns()==['Открыть СитиГид','Удалить'],U.btns()); U.tick(); U.press(0); chk('кэш возвращён',title(U,['Открыть СитиГид','Назад']) and nav(U)==OLD and not os.path.exists(BAK(U))); U.shot('k1e')
    U.press(1); waitfor(lambda:U.btns()[1:]==['Удалить'],5); U.tick(); U.press(0); chk('и снова включён',title(U,['Открыть СитиГид','Назад']) and nav(U)==NEW); U.shot('k1f'); U.press(1); waitfor(lambda:U.btns()[1:]==['Удалить'],5); U.press(1); chk('удаление возвращает исходный СитиГид',title(U,FIN1) and nav(U)==OLD and not os.path.exists(BAK(U))); U.shot('k1g'); chk('мусора нет',not [f for f in os.listdir(U.cg) if f.endswith('.new')]); U.close(0); U.end()
if case('кэш: отказы'):
    U=Unit('k2'); U.go(); U.tick(); U.press(0); title(U,FIN1); chk('без галочки СитиГид не тронут',nav(U)==OLD and not os.path.exists(BAK(U))); U.close(0); U.forget(); U.go(); chk('отказались от патча - потом не навязывается, отсчёт идёт',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1:]==['Удалить'],U.btns()); U.shot('k2'); U.close(0); U.end()
    U=Unit('kl',lang=26220); U.go(); chk('неизвестный язык - английский',U.btns()==['Install','Open CityGuide'],U.btns()); U.shot('kl'); U.close(1); U.end(); U=Unit('ku',lang=30059); U.go(); chk('украинский - русские надписи',U.btns()==INST,U.btns()); U.close(1); U.end()
    U=Unit('k3',nav=BIG,lang=25966); U.go(); chk('уже увеличенный узнан',U.box() and 'кэш: 60 МБ' in U.log()); U.shot('k3'); U.press(0); chk('и доведён до 7.9.7.241',title(U,['Open CityGuide']) and nav(U)==NEW and sha(rd(BAK(U)))==OLD); U.close(0); U.end()
    for n,b,e,w,lang in (('k4',mod(0x527e50+8,struct.pack('<4H',9,7,218,5)),{},'версия 7.9.5.218',29301),('k5',mod(0x100000,bytes([EXE[0x100000]^1])),{},'версия 7.9.7.240',29301),('k6',EXE+b'\0',{},'версия 7.9.7.240',25701),('k7',EXE,{'CGSETUP_RAM':'128'},'памяти 128 МБ',29301)):
        U=Unit(n,nav=b,env=e,lang=lang); U.go(); chk(n+': '+w,w in U.log(),U.log()[-300:]); U.tick(); U.shot(n); U.press(0); chk('патч заблокирован, загрузчик встал',waitfor(lambda:len(U.btns())==1,15) and rd(U.cg+'/CityGuideCE.exe')==b and not os.path.exists(BAK(U)) and rd(U.cg+'/CGMapUpdater.exe')==rd(loader)); U.close(0); U.end()
    U=Unit('ka'); U.go(); U.tick(); U.press(0); title(U,FIN1); U.close(0); open(U.cg+'/CityGuideCE.exe','wb').write(BIG); U.forget(); U.go(); chk('прежний патч при стоящем загрузчике: предлагает обновить',U.btns()==['Применить','Открыть СитиГид','Удалить'],U.btns()); U.shot('ka1'); time.sleep(1.2); chk('отсчёта нет, само не ставит',U.btns()[0]=='Применить' and nav(U)==OLDP)
    U.press(0); chk('номер сменён, исходный сохранён',title(U,['Открыть СитиГид','Назад']) and nav(U)==NEW and sha(rd(BAK(U)))==OLD); U.shot('ka2'); U.press(1); waitfor(lambda:U.btns()[1:]==['Удалить'],5); chk('больше не предлагает',U.btns()[1:]==['Удалить'],U.btns()); U.close(0); open(U.cg+'/CityGuideCE.exe','wb').write(BIG); U.forget(); U.go(); U.tick(); U.press(0); chk('прежний патч тоже убирается',title(U,['Открыть СитиГид','Назад']) and nav(U)==OLD); U.close(0); U.end()
    for q,l in(('de',25701),('en',25966)): U=Unit('kb'+q,lang=l); U.go(); U.tick(); U.press(0); waitfor(lambda:len(U.btns())==1,15); U.close(0); open(U.cg+'/CityGuideCE.exe','wb').write(BIG); U.forget(); U.go(); U.shot('kb1'+q); U.press(0); chk(q+': обновлён',waitfor(lambda:nav(U)==NEW,15)); time.sleep(.4); U.shot('kb2'+q); U.close(0); U.end()
    U=Unit('k8'); os.rename(U.cg+'/CityGuideCE.exe',U.cg+'/CityGuideCE.exe.new'); U.go(); chk('обрыв при замене СитиГида: доделано',nav(U)==OLD and U.btns()==INST); U.close(1); U.end()
    U=Unit('k9'); os.chmod(U.cg+'/CityGuideCE.exe',0o444); U.go(); U.press(0); chk('файл не заменить: честная ошибка',waitfor(lambda:'НЕ УДАЛАСЬ' in U.log(),10)); os.chmod(U.cg+'/CityGuideCE.exe',0o666); time.sleep(.3); U.shot('k9'); chk('СитиГид цел, загрузчик стоит',nav(U)==OLD and rd(U.cg+'/CGMapUpdater.exe')==rd(loader)); U.press(0); chk('повтор довёл до конца',title(U,['Открыть СитиГид','Назад']) and nav(U)==NEW,U.btns()); U.close(0); U.end()
if case('калина'):                              # запуск руками, СитиГид в другой папке
    H={'CGSETUP_HAND':'1','CGSETUP_RAM':'128'}
    for n,w in (('n1','StaticStore/CityGuide'),('n2','SDMMC/Navi/CityGuide'),('n3','ReadOnlyFlash/CityGuide'),('n4','USBDevice1/Navi/CityGuide')):
        U=Unit(n,where=w,env=H,nav=mod(0x527e50+8,struct.pack('<4H',9,7,218,5))); U.go(); chk(w+': найден',U.btns()==['Установить','Закрыть'],U.btns())
        if n=='n1': U.shot('n1a')
        U.press(0); chk('установлен',title(U,['Закрыть'])); v=[l for l in ini(rd(U.cg+'/default.ini')) if l.startswith('UpdaterPath=')]; chk('путь в default.ini настоящий',len(v)==1 and v[0].lower().endswith(w.lower().replace('/','\\')+'\\cgmapupdater.exe') and '\\\\' not in v[0],v)
        if n=='n1': U.shot('n1b')
        U.close(0); U.go(); chk('сразу второй раз открывается',U.btns()==['Закрыть','Удалить'],U.btns())
        if n=='n1': U.shot('n1c')
        U.press(1); chk('удалён',title(U,['Закрыть']) and rd(U.cg+'/default.ini')==rd(O('default.ini'))); U.close(0); U.end()
    U=Unit('n5',env=H,nav=EXE.replace(b'UpdaterPath=',b'UpdaterPbth=')); d=U.r+'/StaticStore/CityGuide'; shutil.copytree(U.cg,d); open(d+'/CityGuideCE.exe','wb').write(EXE); U.go(); chk('из двух папок выбрана подходящая',U.btns()==['Установить','Закрыть'] and 'StaticStore' in U.log().split('СитиГид:')[-1].split('\n')[0],U.log()[-400:]); U.close(1); U.end()
    class WC(C.Structure): _fields_=[('st',W.UINT),('fn',C.c_void_p),('a',C.c_int),('b',C.c_int),('i',W.HANDLE),('ic',W.HANDLE),('cu',W.HANDLE),('br',W.HANDLE),('mn',W.LPCWSTR),('cl',W.LPCWSTR)]
    U=Unit('n6',env=H); wc=WC(fn=C.cast(u.DefWindowProcW,C.c_void_p).value,cl='CITYGUIDE_CLASS_WND'); u.RegisterClassW(C.byref(wc)); u.CreateWindowExW.restype=W.HWND; hw=u.CreateWindowExW(0,'CITYGUIDE_CLASS_WND','x',0x80000000,0,0,10,10,None,None,None,None); U.go(); chk('СитиГид открыт: просит закрыть',hw and U.btns()==['Закрыть'] and 'прошу закрыть' in U.log(),U.btns()); U.shot('n6'); U.close(0); u.DestroyWindow(W.HWND(hw)); U.end()
print('ИТОГ','ok' if not bad else 'ОШИБКИ: %s'%bad,'за %.0f с'%(time.time()-T0)); sys.stdout.flush(); os._exit(1 if bad else 0)
