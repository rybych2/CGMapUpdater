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
    def patch(s): u.PostMessageW(s.wnd(),0x111,210,0)                           # кнопка патча
    def ptxt(s): t=C.create_unicode_buffer(80); u.GetWindowTextW(u.GetDlgItem(s.wnd(),210),t,80); return t.value if s.box() else ''
    def tap(s,id,x=20,y=20,up=None):            # настоящее касание кнопки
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
CGU='<subseting name="cg_update" info="@cg_update_info" layout="Action_info"/>'
inmaps=lambda g:g.count(CGU)==1 and g[g.index('<setting name="settings_map"'):].split('\r\n')[2].strip()==CGU and '<!--'+CGU[1:-1]+'-->' in g[g.index('<setting name="settings1"'):g.index('<setting name="settings_map"')]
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
    g=zb.read('general/general.xml').decode('utf-16'); chk('пункт меню '+('открыт' if visible else 'скрыт'),('    <subseting name="cg_update" info="@cg_update_info" layout="Action_info"/>\r\n' in g)==visible); chk('он вторым в разделе «Карты», заводской скрытый не тронут',not visible or inmaps(g)); chk('детализация, снимок, треки открыты',all(g.count(v)==1 and h not in g for h,v in EXTRA))
    return za,zb
def title(U,t): return waitfor(lambda:U.btns()==t,5)
T0=time.time(); which=sys.argv[5:]
def case(n):
    if which and n not in which: return False
    print('== %s (%.0f с)'%(n,time.time()-T0),flush=True); return True
O=lambda f:os.path.join(orig,f)
if case('установка'):
    U=Unit('u1'); chk('окно есть',U.go()); chk('кнопки',U.btns()==['Установить загрузчик','Открыть СитиГид'],U.btns()); U.shot('ru1'); U.press(0)
    chk('готово',waitfor(lambda:U.btns()==['Открыть СитиГид'],15)); U.shot('ru2'); chk('навигатор ещё не запущен',U.navs==0)
    chk('загрузчик на месте',rd(U.cg+'/CGMapUpdater.exe')==rd(loader))
    a,b=ini(rd(O('default.ini'))),ini(rd(U.cg+'/default.ini')); d=[(x,y) for x,y in zip(a,b) if x!=y]; chk('default.ini: одна строка',len(a)==len(b) and len(d)==1 and d[0][1].lower().endswith('\\sdmmc\\cityguide\\cgmapupdater.exe'),d)
    langpack_ok(O(LP),U.cg+'/'+LP); chk('оригиналы сохранены',all(rd(U.cg+'/CGMapUpdater.bak/'+f)==rd(O(f)) for f in ('default.ini',LP)))
    z=Z(U.cg+'/'+LP); chk('надписи',all(w in z.read(n).decode('utf-16') for n,w in (('rus/rus.xml','name="cg_update" value="Обновить карты"'),('eng/eng.xml','name="cg_update" value="Update maps"'),('de/de.xml','name="cg_update" value="Karten laden"'))))
    chk('мусора нет',not [f for f in os.listdir(U.cg) if f.endswith('.new')]); chk('навигатор запущен после выхода',U.close(0))
    U.tile(); time.sleep(1.5); chk('лишнее касание сразу после выхода: окна нет',not u.FindWindowW('CGSETUP',None) and len(U.runs)==2 and U.runs[1]<1.5,U.runs)
    U.forget(); before={f:rd(U.cg+'/'+f) for f in ('default.ini',LP)}; U.go(); chk('второй раз: уже установлено',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1]=='Удалить загрузчик',U.btns()); U.shot('ru3')
    U.tile(); time.sleep(.6); n=len(U.runs)                         # касание плитки при открытом окне съедается
    chk('само продолжает через 20 с',waitfor(lambda:U.navs>=U.n0+1,24)); time.sleep(.7); chk('второго запуска нет',len(U.runs)==n+1); chk('ничего не переписано',all(rd(U.cg+'/'+f)==b for f,b in before.items()))
    U.forget(); U.go(); U.press(1); chk('удалено',waitfor(lambda:U.btns()==['Открыть СитиГид'],15)); U.shot('ru4'); chk('exe убран',not os.path.exists(U.cg+'/CGMapUpdater.exe'))
    chk('default.ini как был',rd(U.cg+'/default.ini')==rd(O('default.ini'))); za,zb=langpack_ok(O(LP),U.cg+'/'+LP,False); chk('general.xml как был, но три пункта остались',opened(za.read('general/general.xml').decode('utf-16'))==zb.read('general/general.xml').decode('utf-16')); U.close(0)
    U.forget(); U.go(); chk('можно поставить снова',U.btns()==['Установить загрузчик','Открыть СитиГид'],U.btns()); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); langpack_ok(O(LP),U.cg+'/'+LP); chk('оригинал в копии прежний',rd(U.cg+'/CGMapUpdater.bak/'+LP)==rd(O(LP))); U.close(0); U.end()
if case('скрытые пункты'):
    def edit(U,f):                              # правка general.xml в файле «магнитолы»
        z=Z(U.cg+'/'+LP); b=io.BytesIO(); o=zipfile.ZipFile(b,'w',zipfile.ZIP_DEFLATED)
        for i in z.infolist(): d=z.read(i); o.writestr(zipfile.ZipInfo(i.filename,i.date_time),b'\xff\xfe'+f(d.decode('utf-16')).encode('utf-16le') if i.filename=='general/general.xml' else d,zipfile.ZIP_DEFLATED)
        o.close(); open(U.cg+'/'+LP,'wb').write(b.getvalue())
    G=lambda U:Z(U.cg+'/'+LP).read('general/general.xml').decode('utf-16'); H,V='<!--subseting name="subset_quality"/-->','<subseting name="subset_quality"/>'
    U=Unit('q1'); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); U.close(0); edit(U,lambda t:t.replace(V,H)); chk('спрятали обратно',H in G(U)); U.forget(); U.go(); chk('без неё предлагает доустановить',U.btns()==['Обновить загрузчик','Удалить загрузчик','Открыть СитиГид'],U.btns()); U.press(0); chk('доустановлено',waitfor(lambda:U.btns()==['Открыть СитиГид'],15) and V in G(U)); U.close(0); U.end()
    HT,VT=EXTRA[2][0],EXTRA[2][1].strip(); U=Unit('q4'); edit(U,lambda t:opened(t).replace(VT,HT)); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); chk('открывает только недостающий',G(U).count(VT)==1 and HT not in G(U) and G(U).count(V)==1); U.close(0); U.end()
    U=Unit('q2'); edit(U,lambda t:t.replace(H,V)); t=G(U); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); chk('уже открытую не трогает',G(U).count(V)==1 and H not in G(U)); U.close(0); U.end()
    A='    <subseting name="cg_update" info="@cg_update_info" layout="Action_info"/>\r\n'; ALL=lambda t:opened(t).replace('<!--subseting name="cg_update" info="@cg_update_info" layout="Action_info"/-->',A.strip())
    U=Unit('q5'); edit(U,ALL); t=G(U); U.go(); U.press(0); chk('всё уже открыто в общем списке: установлено',title(U,['Открыть СитиГид'])); chk('пункт переехал в «Карты», остальное не изменено',inmaps(G(U)) and G(U).replace('    '+CGU+'\r\n','')==opened(Z(O(LP)).read('general/general.xml').decode('utf-16'))); U.close(0); b=rd(U.cg+'/'+LP); U.forget(); U.go(); chk('второй запуск: всё стоит',U.btns()[1:]==['Удалить загрузчик'],U.btns()); U.close(0); chk('файл меню больше не переписывается',rd(U.cg+'/'+LP)==b); U.end()
    U=Unit('q6'); edit(U,lambda t:t.replace('    <!--subseting name="cg_update"',A+'    <!--subseting name="cg_update"').replace('    '+H,'    '+H+'\r\n    '+V)); t=G(U); U.go(); U.press(0); chk('открыт отдельной строкой: дубля нет',title(U,['Открыть СитиГид']) and all(G(U).count('<subseting name="%s"'%n)==1 for n in('cg_update','subset_quality')) and G(U).index(CGU)>G(U).index('<setting name="settings_map"'),t!=''); U.close(0); U.end()
    U=Unit('q3'); edit(U,lambda t:t.replace('    '+H+'\r\n','')); U.go(); U.press(0); chk('версия без этого пункта: загрузчик ставится',waitfor(lambda:U.btns()==['Открыть СитиГид'],15) and 'subset_quality' not in G(U) and VT in G(U) and 'треки: -1 1 1' in U.log()); U.close(0); U.end()
if case('отказ'):
    U=Unit('u2'); U.go(); chk('СитиГид запущен',U.close(1)); chk('ничего не тронуто',sorted(os.listdir(U.cg))==sorted(['default.ini',LP,'CityGuideCE.exe','settings.ini']) and rd(U.cg+'/'+LP)==rd(O(LP))); U.end()
if case('обновление'):
    U=Unit('u3',lang=25966); open(U.cg+'/CGMapUpdater.exe','wb').write(b'MZ old'); open(U.cg+'/CGMapUpdater.ini','wb').write(b'keep'); U.go(); chk('кнопки',U.btns()==['Update downloader','Remove downloader','Open CityGuide'],U.btns()); U.shot('en1'); U.press(0)
    chk('готово',waitfor(lambda:U.btns()==['Open CityGuide'],15)); U.shot('en2'); chk('exe новый, ini прежний',rd(U.cg+'/CGMapUpdater.exe')==rd(loader) and rd(U.cg+'/CGMapUpdater.ini')==b'keep'); U.close(0); U.end()
if case('новее на магнитоле'):               # загрузчик обновился сам, а на карте прежний
    L=rd(loader); m=__import__('re').search(rb'CGMU-BUILD=(\d+);',L); assert m; ver=lambda b:L[:m.start()]+b'CGMU-BUILD=%d;'%b+L[m.end():]
    U=Unit('v1'); U.go(); U.press(0); waitfor(lambda:U.btns()==['Открыть СитиГид'],15); U.close(0); NEW=ver(21007); open(U.cg+'/CGMapUpdater.exe','wb').write(NEW); time.sleep(1); U.forget(); U.go(); chk('новее: «Уже установлено»',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1]=='Удалить загрузчик',U.btns()); chk('в журнале версия',"новее (2.10.7)" in U.log(),U.log()[-300:]); U.shot('nw1'); U.press(1); chk('удаляется',waitfor(lambda:not os.path.exists(U.cg+'/CGMapUpdater.exe'),10)); U.close(0); U.end()
    U=Unit('v2'); open(U.cg+'/CGMapUpdater.exe','wb').write(NEW); U.go(); chk('новее, но пункта меню нет: чинится',U.btns()[0]=='Обновить загрузчик',U.btns()); U.press(0); chk('готово',waitfor(lambda:'установка: готово' in U.log(),15)); chk('новая версия не затёрта',rd(U.cg+'/CGMapUpdater.exe')==NEW); time.sleep(.3); U.close(0); U.end()
    U=Unit('v3'); open(U.cg+'/CGMapUpdater.exe','wb').write(ver(20800)); U.go(); U.press(0); chk('старая заменяется',waitfor(lambda:rd(U.cg+'/CGMapUpdater.exe')==L,15)); waitfor(lambda:'установка: готово' in U.log(),10); time.sleep(.3); U.close(0); U.end()
    U=Unit('v4'); open(U.cg+'/CGMapUpdater.exe','wb').write(NEW[:200000]); U.go(); U.press(0); chk('обрезок новой заменяется',waitfor(lambda:rd(U.cg+'/CGMapUpdater.exe')==L,15)); waitfor(lambda:'установка: готово' in U.log(),10); time.sleep(.3); U.close(0); U.end()
if case('обрыв питания'):
    U=Unit('u4',lang=25701); os.rename(U.cg+'/'+LP,U.cg+'/'+LP+'.new'); open(U.cg+'/default.ini.new','wb').write(b'half'); U.go(); chk('меню восстановлено',rd(U.cg+'/'+LP)==rd(O(LP))); chk('недописанный убран',not os.path.exists(U.cg+'/default.ini.new') and rd(U.cg+'/default.ini')==rd(O('default.ini')))
    chk('кнопки',U.btns()==['Downloader installieren','CityGuide öffnen'],U.btns()); U.shot('de1'); U.press(0); waitfor(lambda:U.btns()==['CityGuide öffnen'],15); U.shot('de2'); langpack_ok(O(LP),U.cg+'/'+LP); U.close(0); U.end()
if case('ошибки'):
    U=Unit('u5'); open(U.up+'/CGMapUpdater.exe','wb').write(rd(loader)[:100000]); U.go(); U.press(0); chk('обрезанный exe не ставится',waitfor(lambda:'повреждён' in U.log(),5)); time.sleep(.3); U.shot('ru5'); chk('файлы целы',rd(U.cg+'/'+LP)==rd(O(LP)) and rd(U.cg+'/default.ini')==rd(O('default.ini')) and not os.path.exists(U.cg+'/CGMapUpdater.exe')); U.close(1); U.end()
    U=Unit('u6'); os.remove(U.cg+'/CityGuideCE.exe'); U.go(); chk('нет СитиГида: только выход',U.btns()==['Открыть СитиГид'],U.btns()); U.close(0); U.end()
    NOUP=lambda U:open(U.cg+'/CityGuideCE.exe','wb').write(rd(O('CityGuideCE.exe')).replace(b'UpdaterPath=',b'UpdaterPbth=')); keep=('CityGuideCE.exe','default.ini',LP); snap=lambda U:[rd(U.cg+'/'+f) for f in keep]
    U=Unit('u7'); NOUP(U); z=snap(U); U.go(); chk('нет запуска из меню: предлагает скопировать',U.btns()==['Установить загрузчик','Открыть СитиГид'] and not U.box(),U.btns()); U.shot('ru6'); chk('само ничего не ставит',not os.path.exists(U.cg+'/CGMapUpdater.exe')); U.press(0); chk('скопирован',title(U,['Открыть СитиГид']) and rd(U.cg+'/CGMapUpdater.exe')==rd(loader)); U.shot('ru7'); chk('СитиГид и меню не тронуты',snap(U)==z and not os.path.exists(U.cg+'/CGMapUpdater.bak')); U.close(0)
    U.forget(); U.go(); chk('второй раз: уже скопирован, отсчёт',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1:]==['Удалить загрузчик'],U.btns()); U.shot('ru8'); U.press(1); chk('удаляется',title(U,['Открыть СитиГид']) and not os.path.exists(U.cg+'/CGMapUpdater.exe') and snap(U)==z); U.close(0); U.end()
    U=Unit('uh'); U.go(); U.press(0); title(U,['Открыть СитиГид']); U.close(0); NOUP(U); U.forget(); U.go(); U.press(1); chk('СитиГид сменили после установки: удаление чистит меню и путь',waitfor(lambda:not os.path.exists(U.cg+'/CGMapUpdater.exe'),10) and not [l for l in ini(rd(U.cg+'/default.ini')) if 'cgmapupdater' in l.lower()]); U.close(0); U.end()
    for q,l in(('de',25701),('en',25966)): U=Unit('uj'+q,lang=l); NOUP(U); U.go(); U.shot('n1'+q); U.press(0); chk(q+': скопирован',waitfor(lambda:len(U.btns())==1,10)); U.shot('n2'+q); U.close(0); U.end()
    U=Unit('u8'); b=bytearray(rd(U.cg+'/'+LP)); z=Z(O(LP)); b[z.getinfo('general/general.xml').header_offset+100]^=255; open(U.cg+'/'+LP,'wb').write(b); U.go(); U.press(0); chk('повреждённое меню: загрузчик всё равно скопирован',title(U,['Открыть СитиГид']) and rd(U.cg+'/CGMapUpdater.exe')==rd(loader)); chk('файл не переписан',rd(U.cg+'/'+LP)==bytes(b)); U.close(0); U.end()
    U=Unit('u9'); os.chmod(U.cg+'/'+LP,0o444); U.go(); U.press(0); chk('файл не заменить: отказ',waitfor(lambda:'НЕ УДАЛАСЬ' in U.log(),8)); time.sleep(.3); U.shot('ru9'); chk('но загрузчик стоит',rd(U.cg+'/CGMapUpdater.exe')==rd(loader)); os.chmod(U.cg+'/'+LP,0o666); chk('меню цело',rd(U.cg+'/'+LP)==rd(O(LP))); time.sleep(.3); chk('повтор после ошибки',U.btns()[0] in('Установить загрузчик','Обновить загрузчик','Установить снова'),U.btns()); U.press(0); chk('со второго раза готово',waitfor(lambda:U.btns()==['Открыть СитиГид'],15)); U.close(0); U.end()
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
    U.press(1); waitfor(lambda:len(U.btns())==3,5); chk('уже установлено + карты',U.btns()[1:]==['Удалить загрузчик','Штатные карты'],U.btns()); U.shot('m_already'); U.press(2); chk('можно вернуть',title(U,B3),U.btns()); U.shot('m_back'); U.press(0); chk('возвращены',title(U,FIN)); m=tree(U.cg+'/CGMaps'); chk('всё как было, без индекса',m=={n:v for n,v in t0.items() if n!='CGMaps.atlas'}); chk('пустая папка',not tree(U.cg+'/CGMaps_stock'))
    U.press(1); waitfor(lambda:[len(b:=U.btns()),*b[1:2]]==[3,'Удалить загрузчик'],5); U.press(2); title(U,M3); U.press(1); chk('спрашивает',title(U,['Да, удалить','Назад']),U.btns()); U.shot('m_ask'); U.press(1); chk('«Назад» не удаляет',title(U,M3) and len(tree(U.cg+'/CGMaps'))==len(OSM+SIDE+STOCK))
    U.press(1); title(U,['Да, удалить','Назад']); U.press(0); chk('удалены',title(U,FIN)); m=tree(U.cg+'/CGMaps'); chk('осталось только своё',m=={n:t0[n] for n in OSM+SIDE},sorted(m)); U.press(1); chk('кнопки карт больше нет',waitfor(lambda:U.btns()[1:]==['Удалить загрузчик'],5),U.btns()); U.close(0); U.end()
if case('карты без OSM'):
    U=Unit('m2',lang=25701); maps(U,STOCK); U.go(); U.press(0); waitfor(lambda:[len(b:=U.btns()),*b[1:2]]==[2,'Originalkarten'],15); U.shot('m_de0'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.shot('m_de1'); U.press(1); waitfor(lambda:len(U.btns())==2,5); U.shot('m_de2'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.press(0); waitfor(lambda:len(U.btns())==2,5); U.shot('m_de3'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.shot('m_de4'); U.close(0); U.end()
    U=Unit('m3',lang=25966); maps(U,STOCK,['RU-ROS-OSM.cgnet']); U.go(); U.press(0); waitfor(lambda:[len(b:=U.btns()),*b[1:2]]==[2,'Stock maps'],15); U.shot('m_en0'); U.press(1); waitfor(lambda:len(U.btns())==3,5); U.shot('m_en1')
    f=open(U.cg+'/CGMaps/Sub/world.cgnet','rb'); U.press(1); waitfor(lambda:len(U.btns())==2,5); U.press(0); chk('занятый файл: честная ошибка',waitfor(lambda:U.btns()==['Back','Open CityGuide'],5),U.btns()); U.shot('m_en2'); f.close(); chk('занятый остался',os.path.exists(U.cg+'/CGMaps/Sub/world.cgnet')); U.close(1); U.end()
if case('обзорные других стран'):
    for i,(osm,miss) in enumerate(((['CZ-PL-OSM.cgnet','RU-OVRV-OSM.cgnet'],'CZ-OVRV'),(['HR-FULL-OSM.cgnet'],'нет'),(['RS-C-L-OSM.cgnet','RS-OVRV-L-OSM.cgnet'],'нет'),(['cz-pl-OSM.cgnet','CZ-OVRV-OSM.cgnet','RU-ROS-OSM.cgnet'],'RU-OVRV'),(['RU-OVRV-OSM.cgnet'],'нет'))):
        U=Unit('o%d'%i); maps(U,STOCK,osm); U.go(); U.press(0); title(U,['Открыть СитиГид','Штатные карты']); chk('%s: не хватает %s'%(osm,miss),'не хватает обзорной: %s,'%miss in U.log(),[l for l in U.log().split('\n') if 'обзорн' in l]); U.press(1); title(U,M3)
        if i==0: U.shot('o_cz')
        U.press(2); chk('назад',waitfor(lambda:U.btns()[1:]==['Удалить загрузчик','Штатные карты'],5)); U.close(0); U.end()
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
BIG=mod(0x2b54e0,struct.pack('<I',60000000)); FULL=BIG[:0x527f48]+'7.9.7.241'.encode('utf-16le')+BIG[0x527f48+18:]; NEW=sha(FULL); FIN1=['Открыть СитиГид']; FIN2=['Открыть СитиГид','Назад']; SET=lambda U:waitfor(lambda:U.btns()[1:]==['Удалить загрузчик'],5); INST=['Установить загрузчик','Открыть СитиГид']; nav=lambda U:sha(rd(U.cg+'/CityGuideCE.exe')); BAK=lambda U:U.cg+'/CGMapUpdater.bak/CityGuideCE.exe'
def foreign(U,maps=True,tiles=True):            # чужая сборка: пункта cg_update и надписей нет, немецкого нет; maps - есть ли раздел «Карты», tiles - «Карты» и «Треки» плитками в «Разном»
        a=Z(O(LP)); L=[i for i in a.infolist() if i.filename!='de/de.xml' and 'cg_update' not in i.filename]; f=io.BytesIO()
        with zipfile.ZipFile(f,'w',8) as z:
            for i in L:
                d=a.read(i)
                if i.filename.endswith(('general.xml','rus.xml','eng.xml')):
                    t='\r\n'.join(x for x in d.decode('utf-16').split('\r\n') if 'name="cg_update' not in x)
                    if i.filename=='general/general.xml':
                        if not maps: assert '<setting name="settings_map"' in t; t=t.replace('<setting name="settings_map"','<setting name="moi_karty"')
                        if tiles: g0=t.index('<items>',t.index('<menu name="other"'))+9; t=t[:g0]+'\t<item name="settings_map" tip="@settings_map"/>\r\n\t<item name="settings_tracks" tip="@settings_tracks"/>\r\n'+t[g0:]
                    d=b'\xff\xfe'+t.encode('utf-16le')
                z.writestr(i,d)
        open(U.cg+'/'+LP,'wb').write(f.getvalue()); return f.getvalue()
LD=lambda U:os.path.exists(U.cg+'/CGMapUpdater.exe') and rd(U.cg+'/CGMapUpdater.exe')==rd(loader); DI=lambda U:rd(U.cg+'/default.ini')==rd(O('default.ini'))
def difl(a,b,n):                                # строки, которыми отличаются записи n двух архивов
    import difflib; x,y=(zipfile.ZipFile(io.BytesIO(q)).read(n).decode('utf-16').split('\r\n') for q in (a,b)); return [l for l in difflib.ndiff(x,y) if l[0] in '+-']
if case('кэш'):
    chk('образцы те',sha(EXE)==OLD and sha(BIG)==OLDP and [i for i in range(len(EXE)) if EXE[i]!=FULL[i]]==[0x2b54e0,0x2b54e1,0x2b54e2,0x2b54e3,0x527f58])
    U=Unit('k1'); U.go(); chk('у патча своя кнопка',U.ptxt()=='Установить патч',U.ptxt()); U.shot('k1a'); U.tap(200,up=200); U.tap(210,up=200); time.sleep(.3); chk('палец увели с кнопки - ничего',U.btns()==INST and nav(U)==OLD,U.btns()); U.tap(200); chk('установлен только загрузчик',title(U,FIN1) and nav(U)==OLD and not os.path.exists(BAK(U)) and LD(U)); chk('после установки патч предлагается',U.ptxt()=='Установить патч',U.ptxt()); U.shot('k1c')
    U.tap(210); chk('патч поставлен',title(U,FIN2) and nav(U)==NEW and sha(rd(BAK(U)))==OLD); chk('на итоге кнопки патча нет, второе касание ничего не делает',not U.box() and (U.patch(),time.sleep(.4),nav(U)==NEW)[2]); U.shot('k1f'); U.close(0)
    U.forget(); U.go(); chk('уже установлено, отсчёт идёт',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1:]==['Удалить загрузчик'] and 'кэш: 60 МБ' in U.log() and U.ptxt()=='Откатить патч',(U.btns(),U.ptxt())); U.shot('k1d'); U.patch(); chk('откачен, загрузчик остался',title(U,FIN2) and nav(U)==OLD and not os.path.exists(BAK(U)) and LD(U)); U.shot('k1e')
    U.press(1); SET(U); chk('снова «Установить»',U.ptxt()=='Установить патч'); U.patch(); chk('и снова поставлен',title(U,FIN2) and nav(U)==NEW); U.press(1); SET(U); U.press(1); chk('удаление загрузчика патч не трогает',title(U,FIN1) and nav(U)==NEW and os.path.exists(BAK(U)) and not LD(U)); U.shot('k1g'); U.close(0)
    U.forget(); U.go(); chk('без загрузчика патч можно откатить',U.btns()==INST and U.ptxt()=='Откатить патч'); U.shot('k1h'); U.patch(); chk('откачен',title(U,FIN2) and nav(U)==OLD and not os.path.exists(BAK(U))); U.press(1); title(U,INST); U.patch(); chk('патч ставится без загрузчика',title(U,FIN2) and nav(U)==NEW and not LD(U)); chk('мусора нет',not [f for f in os.listdir(U.cg) if f.endswith('.new')]); U.close(0); U.end()
if case('переезд'):                             # прежний установщик (до 2.9.5) открывал пункт в общем списке «Настройки»
    def old(U):
        a=Z(U.cg+'/'+LP); f=io.BytesIO()
        with zipfile.ZipFile(f,'w',8) as z:
            for i in a.infolist():
                d=a.read(i)
                if i.filename=='general/general.xml': t=opened(d.decode('utf-16')); t=t.replace('    '+CGU+'\r\n','').replace('<!--'+CGU[1:-1]+'-->',CGU); assert t.count(CGU)==1; d=b'\xff\xfe'+t.encode('utf-16le')
                z.writestr(i,d)
        a.close(); open(U.cg+'/'+LP,'wb').write(f.getvalue())
    GX=lambda U:Z(U.cg+'/'+LP).read('general/general.xml').decode('utf-16'); ST=opened(Z(O(LP)).read('general/general.xml').decode('utf-16'))
    for n,lang in (('x1',29301),('x2',25966),('x3',25701)):
        U=Unit(n,lang=lang); U.go(); U.press(0); waitfor(lambda:len(U.btns())==1,15); U.close(0); old(U); U.forget(); U.go(); chk(n+': стоит, но пункт в общем списке: предлагает обновить, отсчёта нет',len(U.btns())==3 and '(' not in U.btns()[0],U.btns()); U.shot(n+'a'); U.press(0); chk('переехал',waitfor(lambda:len(U.btns())==1,15) and inmaps(GX(U)) and GX(U).replace('    '+CGU+'\r\n','')==ST); U.shot(n+'b'); U.close(0); U.forget(); U.go(); chk('больше не предлагает',len(U.btns())==2,U.btns()); U.close(0); U.end()
    U=Unit('x4'); U.go(); U.press(0); title(U,['Открыть СитиГид']); U.close(0); old(U); U.forget(); U.go(); U.press(1); chk('удаление убирает и старый пункт',waitfor(lambda:'удаление: готово' in U.log(),10) and GX(U)==ST and not LD(U) and DI(U)); time.sleep(.3); U.close(0); U.end()
if case('чужое меню'):                          # пункт вписывается в раздел «Карты»
    IT='    <subseting name="cg_update" info="@cg_update_info" layout="Action_info"/>'; TR=['- '+EXTRA[2][0],'+ '+EXTRA[2][1].strip()]
    for n,tiles,lang in (('w1',True,29301),('w2',False,29301),('w3',True,25966)):
        U=Unit(n,lang=lang); m=foreign(U,tiles=tiles); U.go(); U.shot(n+'a'); U.press(0); chk(n+': установлено',waitfor(lambda:len(U.btns())==1,15) and LD(U) and nav(U)==OLD and not DI(U)); U.shot(n+'b'); b=rd(U.cg+'/'+LP)
        zb=zipfile.ZipFile(io.BytesIO(b)); za=zipfile.ZipFile(io.BytesIO(m)); chk('архив цел, состав тот же',zb.testzip() is None and zb.namelist()==za.namelist()+['day_2x/cg_update.bmp','day_2x/cg_update_mask.bmp'],zb.namelist()[-3:]); chk('значок - копия «скачать карты»',all(zb.read('day_2x/cg_update%s.bmp'%q)==za.read('day_2x/downloadmaps%s.bmp'%q) for q in ('','_mask'))); chk('изменены только меню и надписи',{i for i in za.namelist() if za.read(i)!=zb.read(i)}=={'general/general.xml','rus/rus.xml','eng/eng.xml'})
        d=difl(m,b,'general/general.xml'); chk('пункт вписан один раз',d.count('+ '+IT)==1,d); g=zb.read('general/general.xml').decode('utf-16'); g0=g.index('<setting name="settings_map"'); chk('он второй в разделе «Карты»',g[g0:].split('\r\n')[2]==IT)
        chk('«Треки» не задвоены',any('settings_tracks' in l for l in d)!=tiles,d)
        chk('надписи',[l[2:].strip() for l in difl(m,b,'rus/rus.xml')]==['<string name="cg_update_info" value="карты и камеры"/>','<string name="cg_update" value="Обновить карты"/>'] and [l[2:].strip() for l in difl(m,b,'eng/eng.xml')]==['<string name="cg_update_info" value="maps and cameras"/>','<string name="cg_update" value="Update maps"/>'],difl(m,b,'rus/rus.xml'))
        U.close(0); U.forget(); U.go(); chk('второй раз: уже установлено',len(U.btns())==2 and '(' in U.btns()[0],U.btns()); U.press(1); chk('удалено',waitfor(lambda:len(U.btns())==1,15) and not LD(U) and DI(U) and nav(U)==OLD); g=rd(U.cg+'/'+LP); chk('вписанная строка убрана',[l for l in difl(b,g,'general/general.xml')]==['- '+IT] and not any('cg_update' in l for l in difl(m,g,'general/general.xml'))); U.close(0)
        U.forget(); U.go(); U.press(0); chk('установка снова: пункт и значок те же, не вторые',waitfor(lambda:len(U.btns())==1,15) and difl(b,rd(U.cg+'/'+LP),'general/general.xml')==[] and Z(U.cg+'/'+LP).namelist()==zb.namelist()); U.close(0); U.end()
if case('независимо'):                          # меню, загрузчик и патч друг другу не мешают
    nomenu=lambda U:foreign(U,maps=False)
    U=Unit('q1'); m=nomenu(U); U.go(); chk('чужое меню: загрузчик и патч предлагаются',U.btns()==INST and U.ptxt()=='Установить патч',U.btns()); U.shot('q1a'); U.press(0); chk('загрузчик встал, патч нет',title(U,FIN1) and LD(U) and nav(U)==OLD and U.ptxt()=='Установить патч'); chk('меню и default.ini не тронуты',rd(U.cg+'/'+LP)==m and DI(U)); U.shot('q1b'); U.patch(); chk('патч встал',title(U,FIN2) and nav(U)==NEW and sha(rd(BAK(U)))==OLD); U.close(0)
    U.forget(); U.go(); chk('второй раз: стоит, отсчёт',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1:]==['Удалить загрузчик'] and U.ptxt()=='Откатить патч',U.btns()); U.shot('q1c'); U.patch(); chk('патч убран, загрузчик остался',title(U,FIN2) and nav(U)==OLD and LD(U)); U.press(1); SET(U); U.press(1); chk('загрузчик удалён',title(U,FIN1) and nav(U)==OLD and not LD(U) and rd(U.cg+'/'+LP)==m and DI(U)); U.shot('q1d'); U.close(0); U.end()
    U=Unit('q2'); os.remove(U.cg+'/'+LP); U.go(); U.press(0); chk('языкового пакета нет: загрузчик встал',title(U,FIN1) and LD(U)); U.patch(); chk('и патч',title(U,FIN2) and nav(U)==NEW); U.close(0); U.end()
    U=Unit('q3'); os.chmod(U.cg+'/'+LP,0o444); U.go(); U.press(0); chk('меню не записать: загрузчик встал',waitfor(lambda:'НЕ УДАЛАСЬ' in U.log(),10) and LD(U)); time.sleep(.3); U.shot('q3'); os.chmod(U.cg+'/'+LP,0o666); U.press(0); chk('повтор дописал меню',title(U,FIN1)); U.patch(); title(U,FIN2); os.chmod(U.cg+'/'+LP,0o444); U.close(0); U.forget(); U.go(); U.press(1); chk('удаление: меню не вышло, загрузчик оставлен под пунктом, патч цел',waitfor(lambda:'НЕ УДАЛОСЬ' in U.log(),10) and nav(U)==NEW and LD(U)); time.sleep(.3); U.shot('q3r'); chk('причина названа','LangPack' in U.log().split('НЕ ВЫШЛО: меню')[-1][:80]); os.chmod(U.cg+'/'+LP,0o666); chk('кнопки после сбоя удаления',U.btns()==['Удалить загрузчик','Открыть СитиГид'],U.btns()); U.press(0); chk('повтор удалил',title(U,FIN1) and not LD(U)); U.close(0); U.end()
    U=Unit('q4'); open(U.up+'/CGMapUpdater.exe','wb').write(rd(loader)[:100000]); U.go(); U.press(0); chk('загрузчик на карте битый: ничего не тронуто',waitfor(lambda:'НЕ УДАЛАСЬ' in U.log(),10) and nav(U)==OLD and rd(U.cg+'/'+LP)==rd(O(LP)) and DI(U) and not LD(U)); time.sleep(.3); U.shot('q4'); U.close(1); U.forget(); U.go(); U.patch(); chk('а патч ставится',title(U,FIN2) and nav(U)==NEW); U.close(0); U.end()
    for q,l in(('de',25701),('en',25966)):
        U=Unit('q6'+q,lang=l); nomenu(U); U.go(); U.shot('q6a'+q); U.press(0); chk(q+': встал',waitfor(lambda:len(U.btns())==1,15) and LD(U)); U.shot('q6b'+q); U.close(0); U.end()
        U=Unit('q7'+q,lang=l); os.chmod(U.cg+'/'+LP,0o444); U.go(); U.press(0); waitfor(lambda:'НЕ УДАЛАСЬ' in U.log(),10); time.sleep(.3); U.shot('q7'+q); os.chmod(U.cg+'/'+LP,0o666); U.close(1); U.end()
if case('кэш: отказы'):
    U=Unit('k2'); U.go(); U.press(0); title(U,FIN1); U.close(0); U.forget(); U.go(); chk('отказались от патча - отсчёт идёт, кнопка остаётся',U.btns()[0].startswith('Открыть СитиГид (') and U.btns()[1:]==['Удалить загрузчик'] and U.ptxt()=='Установить патч' and nav(U)==OLD,U.btns()); U.shot('k2'); U.close(0); U.end()
    U=Unit('kl',lang=26220); U.go(); chk('неизвестный язык - английский',U.btns()==['Install downloader','Open CityGuide'],U.btns()); U.shot('kl'); U.close(1); U.end(); U=Unit('ku',lang=30059); U.go(); chk('украинский - русские надписи',U.btns()==INST,U.btns()); U.close(1); U.end()
    U=Unit('k3',nav=BIG,lang=25966); U.go(); chk('прежний патч узнан',U.ptxt()=='Update patch' and 'кэш: 60 МБ' in U.log(),U.ptxt()); U.shot('k3'); U.press(0); chk('установка его не трогает',title(U,['Open CityGuide']) and nav(U)==OLDP and U.ptxt()=='Update patch'); U.patch(); chk('своя кнопка доводит до 7.9.7.241',title(U,['Open CityGuide','Back']) and nav(U)==NEW and sha(rd(BAK(U)))==OLD); U.press(1); waitfor(lambda:U.ptxt()=='Roll back patch',5); U.patch(); chk('и откат',title(U,['Open CityGuide','Back']) and nav(U)==OLD); U.close(0); U.end()
    U=Unit('k3m',nav=BIG,env={'CGSETUP_RAM':'128'}); U.go(); chk('прежний патч при малой памяти: только откат',U.ptxt()=='Откатить патч'); U.patch(); chk('откачен',title(U,FIN2) and nav(U)==OLD); U.press(1); title(U,INST); chk('и больше не предлагается',not U.box()); U.close(1); U.end()
    for n,b,e,w,lang in (('k4',mod(0x527e50+8,struct.pack('<4H',9,7,218,5)),{},'версия 7.9.5.218',29301),('k5',mod(0x100000,bytes([EXE[0x100000]^1])),{},'версия 7.9.7.240',29301),('k6',EXE+b'\0',{},'версия 7.9.7.240',25701),('k7',EXE,{'CGSETUP_RAM':'128'},'памяти 128 МБ',29301)):
        U=Unit(n,nav=b,env=e,lang=lang); U.go(); chk(n+': '+w,w in U.log(),U.log()[-300:]); U.patch(); time.sleep(.4); chk('кнопки патча нет',not U.box()); U.shot(n); U.press(0); chk('патч заблокирован, загрузчик встал',waitfor(lambda:len(U.btns())==1,15) and rd(U.cg+'/CityGuideCE.exe')==b and not os.path.exists(BAK(U)) and rd(U.cg+'/CGMapUpdater.exe')==rd(loader)); U.close(0); U.end()
    for q,l in(('de',25701),('en',25966)): U=Unit('kb'+q,lang=l); U.go(); U.shot('kb0'+q); U.press(0); waitfor(lambda:len(U.btns())==1,15); U.shot('kb1'+q); U.patch(); chk(q+': патч встал',waitfor(lambda:nav(U)==NEW,15)); time.sleep(.4); U.shot('kb2'+q); U.close(0); U.forget(); U.go(); U.shot('kb3'+q); U.patch(); waitfor(lambda:nav(U)==OLD,15); time.sleep(.4); U.shot('kb4'+q); U.close(0); U.end()
    U=Unit('k8'); os.rename(U.cg+'/CityGuideCE.exe',U.cg+'/CityGuideCE.exe.new'); U.go(); chk('обрыв при замене СитиГида: доделано',nav(U)==OLD and U.btns()==INST); U.close(1); U.end()
    U=Unit('k9'); os.chmod(U.cg+'/CityGuideCE.exe',0o444); U.go(); U.patch(); chk('файл не заменить: честная ошибка',waitfor(lambda:'НЕ ВЫШЛО: патч' in U.log(),10)); os.chmod(U.cg+'/CityGuideCE.exe',0o666); time.sleep(.3); U.shot('k9'); chk('СитиГид цел',nav(U)==OLD and U.btns()==['Назад','Открыть СитиГид'],U.btns()); U.press(0); title(U,INST); U.patch(); chk('повтор довёл до конца',title(U,FIN2) and nav(U)==NEW,U.btns()); U.close(0); U.end()
if case('калина'):                              # запуск руками, СитиГид в другой папке
    H={'CGSETUP_HAND':'1','CGSETUP_RAM':'128'}
    for n,w in (('n1','StaticStore/CityGuide'),('n2','SDMMC/Navi/CityGuide'),('n3','ReadOnlyFlash/CityGuide'),('n4','USBDevice1/Navi/CityGuide')):
        U=Unit(n,where=w,env=H,nav=mod(0x527e50+8,struct.pack('<4H',9,7,218,5))); U.go(); chk(w+': найден',U.btns()==['Установить загрузчик','Закрыть'],U.btns())
        if n=='n1': U.shot('n1a')
        U.press(0); chk('установлен',title(U,['Закрыть'])); v=[l for l in ini(rd(U.cg+'/default.ini')) if l.startswith('UpdaterPath=')]; chk('путь в default.ini настоящий',len(v)==1 and v[0].lower().endswith(w.lower().replace('/','\\')+'\\cgmapupdater.exe') and '\\\\' not in v[0],v)
        if n=='n1': U.shot('n1b')
        U.close(0); U.go(); chk('сразу второй раз открывается',U.btns()==['Закрыть','Удалить загрузчик'],U.btns())
        if n=='n1': U.shot('n1c')
        U.press(1); chk('удалён',title(U,['Закрыть']) and rd(U.cg+'/default.ini')==rd(O('default.ini'))); U.close(0); U.end()
    U=Unit('n5',env=H,nav=EXE.replace(b'UpdaterPath=',b'UpdaterPbth=')); d=U.r+'/StaticStore/CityGuide'; shutil.copytree(U.cg,d); open(d+'/CityGuideCE.exe','wb').write(EXE); U.go(); chk('из двух папок выбрана подходящая',U.btns()==['Установить загрузчик','Закрыть'] and 'StaticStore' in U.log().split('СитиГид:')[-1].split('\n')[0],U.log()[-400:]); U.close(1); U.end()
    class WC(C.Structure): _fields_=[('st',W.UINT),('fn',C.c_void_p),('a',C.c_int),('b',C.c_int),('i',W.HANDLE),('ic',W.HANDLE),('cu',W.HANDLE),('br',W.HANDLE),('mn',W.LPCWSTR),('cl',W.LPCWSTR)]
    U=Unit('n6',env=H); wc=WC(fn=C.cast(u.DefWindowProcW,C.c_void_p).value,cl='CITYGUIDE_CLASS_WND'); u.RegisterClassW(C.byref(wc)); u.CreateWindowExW.restype=W.HWND; hw=u.CreateWindowExW(0,'CITYGUIDE_CLASS_WND','x',0x80000000,0,0,10,10,None,None,None,None); U.go(); chk('СитиГид открыт: просит закрыть',hw and U.btns()==['Закрыть'] and 'прошу закрыть' in U.log(),U.btns()); U.shot('n6'); U.close(0); u.DestroyWindow(W.HWND(hw)); U.end()
print('ИТОГ','ok' if not bad else 'ОШИБКИ: %s'%bad,'за %.0f с'%(time.time()-T0)); sys.stdout.flush(); os._exit(1 if bad else 0)
