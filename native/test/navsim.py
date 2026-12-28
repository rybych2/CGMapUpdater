# имитация оболочки G3NavHMI и СитиГида. sim.py <сценарий> <папка с exe>
import sys; import hidden      # окна - только на скрытом рабочем столе
import ctypes as C, ctypes.wintypes as W, socket, threading, time, sys, subprocess, os, re
u=C.WinDLL('user32',use_last_error=True); k=C.WinDLL('kernel32',use_last_error=True)
LR=C.c_ssize_t; PROC=C.WINFUNCTYPE(LR,W.HWND,W.UINT,W.WPARAM,W.LPARAM)
u.DefWindowProcW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]; u.DefWindowProcW.restype=LR
u.CreateWindowExW.argtypes=[W.DWORD,W.LPCWSTR,W.LPCWSTR,W.DWORD]+[C.c_int]*4+[W.HWND,W.HMENU,W.HINSTANCE,C.c_void_p]; u.CreateWindowExW.restype=W.HWND
u.FindWindowW.argtypes=[W.LPCWSTR,W.LPCWSTR]; u.FindWindowW.restype=W.HWND
u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]; u.SetWindowPos.argtypes=[W.HWND,W.HWND]+[C.c_int]*4+[W.UINT]
u.GetTopWindow.restype=W.HWND; u.GetWindow.restype=W.HWND; u.GetWindow.argtypes=[W.HWND,W.UINT]; u.GetWindowLongW.argtypes=[W.HWND,C.c_int]
u.GetWindowTextW.argtypes=[W.HWND,W.LPWSTR,C.c_int]; u.IsWindowVisible.argtypes=[W.HWND]; u.IsWindow.argtypes=[W.HWND]; u.IsIconic.argtypes=[W.HWND]; u.GetClientRect.argtypes=[W.HWND,C.POINTER(W.RECT)]
class WC(C.Structure): _fields_=[('style',W.UINT),('proc',PROC),('a',C.c_int),('b',C.c_int),('inst',W.HINSTANCE),('icon',W.HANDLE),('cur',W.HANDLE),('br',W.HANDLE),('menu',W.LPCWSTR),('name',W.LPCWSTR)]
keep=[]; T0=time.time(); 
def log(*a): print('%6.2f'%(time.time()-T0),*a,flush=True)
def window(cls,title,extra,top=True,box=(0,0,800,480)):
    """окно в своём потоке; extra(hwnd,msg,wp)->None"""
    r={}; ev=threading.Event()
    def th():
        def p(h,m,w,l):
            extra(h,m,w)
            if m==2: u.PostQuitMessage(0); return 0
            return u.DefWindowProcW(h,m,w,l)
        P=PROC(p); wc=WC(proc=P,name=cls); keep.append((P,wc)); u.RegisterClassW(C.byref(wc))
        r['h']=u.CreateWindowExW(8 if top else 0,cls,title,0x90000000,*box,None,None,None,None); ev.set()
        m=W.MSG()
        while u.GetMessageW(C.byref(m),None,0,0)>0: u.TranslateMessage(C.byref(m)); u.DispatchMessageW(C.byref(m))
        u.UnregisterClassW(cls,None); r['done']=1      # иначе второе окно получит обработчик первого
    t=threading.Thread(target=th,daemon=True); t.start(); ev.wait(); r['t']=t; return r
def msg(name,arg=''):
    b='%s,%s'%(name,arg); x=0
    for c in b: x^=ord(c)
    return ('$%s*%02X\r\n'%(b,x)).encode()
class Shell:                    # поведение CExternNaviMgr
    def __init__(s):
        s.mx=k.CreateMutexW(None,1,'G3NavHMI'); s.state=0; s.hwnd=0; s.bad=[]; s.got=[]; s.pnb=0; s.dlg=811
        s.sk=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.sk.bind(('127.0.0.1',7780)); threading.Thread(target=s.rx,daemon=True).start()
        s.w=window('FakeShell','shell',lambda *a:0)
        # панель задач под оболочкой числится видимой (журнал с магнитолы); отдельный процесс - как Explorer
        s.bar=subprocess.Popen([sys.executable,'-X','utf8',os.path.abspath(__file__),'bar','-'],stdout=subprocess.PIPE); s.bar.stdout.readline(); s.tb=u.FindWindowW('HHTaskBar',None)
        u.SetWindowPos(s.w['h'],-1,0,0,0,0,0x13)
    def to_windows(s): u.SetWindowPos(s.w['h'],-2,0,0,0,0,3); u.SetWindowPos(s.tb,-1,0,0,0,0,0x13)   # инженерное меню
    def rx(s):
        while 1:
            try: d,a=s.sk.recvfrom(500)
            except OSError: continue
            t=d.decode('latin1'); ok=a==('127.0.0.1',7779) and len(t)>6 and t[0]=='$' and t[-5]=='*'
            if ok:
                x=0
                for c in t[1:-5]: x^=ord(c)
                ok=int(t[-4:-2],16)==x
            log('оболочка <-',repr(t),a,'OK' if ok else 'ОТБРОШЕНО'); s.got.append(t)
            if not ok: s.bad.append(t); continue
            f=t[1:-5].split(',')
            if f[0]=='PNH': s.hwnd=int(f[1]); s.state=3
            if f[0]=='PNF': s.hwnd=0; s.state=5
            if f[0]=='PNB': s.pnb+=1; s.hide(); threading.Timer(1.0,lambda:s.hide() if s.dlg==0 else None).start(); s.dlg=0
    def hide(s):
        if s.hwnd: u.SetWindowPos(s.hwnd,-2,0,0,0,0,3); u.SetWindowPos(s.w['h'],-1,0,0,0,0,3)
    def show(s):
        s.dlg=811
        if s.hwnd: u.PostMessageW(s.hwnd,6,1,0); u.ShowWindow(s.hwnd,5)
def topmost_of(*hs):            # какое из окон выше
    h=u.GetTopWindow(None)
    while h:
        if h in hs and u.IsWindowVisible(h): return h
        h=u.GetWindow(h,2)
def title(h):
    b=C.create_unicode_buffer(99); u.GetWindowTextW(h,b,99); return b.value
class CityGuide:
    def __init__(s,sh): 
        s.sh=sh; s.sk=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.sk.bind(('127.0.0.1',7779)); s.min=0
        s.closing=s.gone=0; s.upd=None; s.miss=0; s.done=threading.Event()
        def ex(h,m,w):
            if m==6 and (w&0xffff)==0 and not s.gone: s.min+=not s.closing; s.gone=s.closing; log('СитиГид: свернулся ($PNB)'); s.tx('PNB')
            if m==0x8001:       # «Обновить»: всё в оконном потоке - пока он спит, на сообщения не отвечает
                s.p=subprocess.Popen([s.exe],cwd=os.path.dirname(s.exe))
                if s.miss: s.upd=u.FindWindowW('UPDATER','Updater')
                time.sleep(2)
                if not s.miss: s.upd=u.FindWindowW('UPDATER','Updater')
                log('СитиГид: окно Updater =',s.upd)
                if s.upd: s.closing=1; u.PostMessageW(h,16,0,0)
                s.done.set()
        s.w=window('CITYGUIDE_CLASS_WND','City Guide CE',ex); s.tx('PNH',s.w['h'])
    def tx(s,*a): s.sk.sendto(msg(*a),('127.0.0.1',7780))
    def bye(s):
        s.w['t'].join(); h=s.upd
        for a in ([('PNH',h),('PNF',)] if sys.argv[1] in('race','minfast') else [('PNF',),('PNH',h)] if h else [('PNF',)]): s.tx(*a)
        time.sleep(2); s.sk.close(); log('СитиГид: процесс завершён')
    def update(s,exe):
        s.exe=exe; u.PostMessageW(s.w['h'],0x8001,0,0); s.done.wait(8); t=threading.Thread(target=s.bye,daemon=True); t.start()
        if s.upd: s.w['t'].join(5); time.sleep(.05)
        return s.p,s.upd
res=[]
def started():
    try: return 'запущен навигатор' in open(os.path.join(sys.argv[2],'CGMapUpdater.log'),'rb').read().decode('utf-16')
    except OSError: return False
def chk(n,c): res.append(bool(c)); log('  [%s] %s'%('ok' if c else 'ОШИБКА',n))
sc,d=sys.argv[1:3]; exe=os.path.join(d,'CGMapUpdater.exe'); mark=os.path.join(d,'nav_started.txt')
def click_min(h):
    r=W.RECT(); u.GetClientRect(h,C.byref(r)); x=r.right-64-46-23; u.PostMessageW(h,0x201,1,x|(20<<16)); u.PostMessageW(h,0x202,0,x|(20<<16))
def waitfor(f,t):
    e=time.time()+t
    while time.time()<e:
        if f(): return True
        time.sleep(.05)
    return bool(f())
if sc=='fakecg':
    window('CITYGUIDE_CLASS_WND','City Guide CE',lambda *a:0,top=False); time.sleep(12); os._exit(0)
if sc=='bar':
    window('HHTaskBar','',lambda *a:0,box=(0,454,800,26)); print('ok',flush=True); time.sleep(60); os._exit(0)
if u.FindWindowW('UPDATER',None): print('ОШИБКА: остался загрузчик от прошлого прогона - закройте его'); os._exit(2)
if sc in('shell','again','race'):
    sh=Shell(); time.sleep(.3); cg=CityGuide(sh); time.sleep(.3); chk('навигатор поверх оболочки',topmost_of(sh.w['h'],cg.w['h'])==cg.w['h'])
    p,h=cg.update(exe); S=sh.w['h']
    chk('СитиГид нашёл окно',h); chk('СитиГид не сворачивался, пока ждал',cg.min==0 )
    time.sleep(2.2); chk('загрузчик выше оболочки через 2 с после закрытия СитиГида',topmost_of(S,h)==h)
    n0=len(sh.got); chk('загрузчик сам передал своё окно дважды',waitfor(lambda:len(sh.got)>=n0+2 or sum(x.startswith('$PNH,%d*'%h) for x in sh.got)>=3,6))
    chk('оболочка: навигатор работает, окно - загрузчик',sh.state==3 and sh.hwnd==h); chk('заголовок «%s»'%title(h),title(h)=='Загрузчик карт')
    time.sleep(7.5)   # первые ~9 с загрузчик сам возвращается наверх
    sh.hide(); time.sleep(.8); chk('радио: оболочка выше',topmost_of(S,h)==S)
    sh.show(); chk('кнопка навигации: снова загрузчик',waitfor(lambda:topmost_of(S,h)==h,1))
    if sc=='again':
        cg2=CityGuide(sh); time.sleep(.3); p2,h2=cg2.update(exe); chk('второй запуск нашёл то же окно',h2==h); chk('вторая копия вышла',waitfor(lambda:p2.poll() is not None,3)); chk('снова выше оболочки',waitfor(lambda:topmost_of(S,h)==h,1)); time.sleep(3.5); chk('окно у оболочки прежнее',sh.hwnd==h and sh.state==3)
    u.PostMessageW(h,16,0,0); chk('загрузчик закрылся',waitfor(lambda:p.poll() is not None,8)); chk('оболочка знает о закрытии',sh.state==5 and sh.hwnd==0); chk('навигатор запущен снова',waitfor(started,4)); chk('все сообщения приняты',not sh.bad)
elif sc=='lang':                # язык из settings.ini СитиГида: меняется, пока загрузчик открыт и занят списком
    def lng(i): open(os.path.join(d,'settings.ini'),'wb').write(('2D3D=0\r\nlanguage=1\r\nlanguage_id=%d\r\nZ=0\r\n'%i).encode('utf-16le'))
    def kids(h):
        r=[]; F=C.WINFUNCTYPE(C.c_int,W.HWND,W.LPARAM)(lambda c,l:r.append(title(c)) or 1); u.EnumChildWindows(W.HWND(h),F,0); return r
    lng(29301); sh=Shell(); time.sleep(.3); cg=CityGuide(sh); time.sleep(.3); p,h=cg.update(exe); lng(25966)       # СитиГид закрывается уже с другим языком
    chk('английский заголовок',waitfor(lambda:title(h)=='Map downloader',5)); chk('английские кнопки %s'%kids(h),{'Up','Down','Refresh list','Done'}<=set(kids(h)))
    time.sleep(7); cg2=CityGuide(sh); time.sleep(.3); lng(25701); p2,h2=cg2.update(exe); chk('второй запуск нашёл то же окно',h2==h)
    chk('немецкий заголовок',waitfor(lambda:title(h)=='Karten-Downloader',5)); chk('немецкие кнопки %s'%kids(h),{'Auf','Ab','Liste neu laden','Fertig'}<=set(kids(h))); time.sleep(3)
    u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:p.poll() is not None,8)); chk('навигатор запущен снова',waitfor(started,4)); chk('все сообщения приняты',not sh.bad)
elif sc=='selfupd':             # вызвали из СитиГида, загрузчик обновился сам: оболочка должна получить новое окно, а в конце вернуться СитиГид
    import http.server,re; sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..')); import release
    B=open(exe,'rb').read(); N=re.sub(rb'CGMU-BUILD=\d+;',b'CGMU-BUILD=99999;',B); M=release.manifest(77,'9.9',99999,N)
    class Q(http.server.BaseHTTPRequestHandler):
        def log_message(q,*a): pass
        def do_GET(q):
            b=M if q.path.endswith('update.txt') else N if q.path.endswith('.exe') else b'{"_embedded":{"items":[{"name":"RU-ROS-OSM.cgnet","type":"file","size":5,"md5":"0","modified":"2026-11-20T08:00:00+00:00","file":"http://x"}]}}'
            q.send_response(200); q.send_header('Content-Length',str(len(b))); q.end_headers(); q.wfile.write(b)
    hs=http.server.ThreadingHTTPServer(('127.0.0.1',0),Q); threading.Thread(target=hs.serve_forever,daemon=True).start(); H='http://127.0.0.1:%d'%hs.server_address[1]; os.environ.update(CGTEST_API=H+'/api?k=',CGTEST_UPD=H,CGTEST_KEY=release.pub(77).hex())
    L=lambda:open(os.path.join(d,'CGMapUpdater.log'),'rb').read().decode('utf-16','ignore')
    sh=Shell(); S=sh.w['h']; time.sleep(.3); cg=CityGuide(sh); time.sleep(.3); p,h=cg.update(exe); chk('загрузчик на экране, новая версия найдена',waitfor(lambda:topmost_of(S,h)==h and 'есть новая' in L(),12)); time.sleep(4)
    pt=65<<16|200; u.PostMessageW(h,0x201,1,pt); u.PostMessageW(h,0x202,0,pt); time.sleep(.4); u.PostMessageW(h,0x111,108,0); chk('прежняя закрылась',waitfor(lambda:p.poll() is not None,10)); chk('навигатор пока не запущен',not started())
    chk('новая на месте',waitfor(lambda:open(exe,'rb').read()==N,10)); nh=lambda:u.FindWindowW('UPDATER',None); chk('новое окно поверх оболочки',waitfor(lambda:nh() and nh()!=h and topmost_of(S,nh())==nh(),8)); h=nh()
    chk('оболочка получила новое окно',waitfor(lambda:sh.state==3 and sh.hwnd==h,8)); chk('заголовок',waitfor(lambda:title(h)=='Загрузчик карт',3)); time.sleep(9.5); sh.hide(); time.sleep(.6); chk('радио: оболочка выше',topmost_of(S,h)==S); sh.show(); chk('кнопка навигации: снова загрузчик',waitfor(lambda:topmost_of(S,h)==h,1))
    u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:not u.IsWindow(h),8)); chk('навигатор запущен снова',waitfor(started,6)); chk('оболочка знает о закрытии',sh.state==5); chk('все сообщения приняты',not sh.bad)
elif sc in('min','minfast','minalone'):
    sh=Shell(); S=sh.w['h']; time.sleep(.3)
    if sc=='minalone': p=subprocess.Popen([exe],cwd=d); waitfor(lambda:u.FindWindowW('UPDATER','Загрузчик карт'),5); h=u.FindWindowW('UPDATER','Загрузчик карт')
    else: cg=CityGuide(sh); time.sleep(.3); p,h=cg.update(exe)
    chk('загрузчик выше оболочки',waitfor(lambda:topmost_of(S,h)==h,2)); base=sh.pnb
    if sc=='min': chk('окно передано',waitfor(lambda:sum(x.startswith('$PNH,%d*'%h) for x in sh.got)>=3,6)); time.sleep(.3)
    click_min(h); chk('свернулось сразу',waitfor(lambda:topmost_of(S,h)==S,1)); chk('оболочка получила $PNB',waitfor(lambda:sh.pnb>=base+1,6)); chk('окно у оболочки - загрузчик',sh.state==3 and sh.hwnd==h)
    time.sleep(1.5); chk('само не вылезло',topmost_of(S,h)==S); chk('$PNB один',sh.pnb<=base+1)
    for i in (1,2):
        sh.show(); chk('кнопка навигации вернула %d'%i,waitfor(lambda:topmost_of(S,h)==h,1)); time.sleep(.3); n=sh.pnb; click_min(h); chk('снова свёрнуто %d'%i,waitfor(lambda:topmost_of(S,h)==S and sh.pnb==n+1,2)); time.sleep(.8)
    sh.show(); waitfor(lambda:topmost_of(S,h)==h,1); u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:p.poll() is not None,8)); chk('оболочка знает о закрытии',sh.state==5 and sh.hwnd==0); chk('навигатор: %s'%('не трогали' if sc=='minalone' else 'запущен'),(not started()) if sc=='minalone' else waitfor(started,4)); chk('все сообщения приняты',not sh.bad)
elif sc=='missed':              # СитиГид не заметил окно - загрузчик закрывает его сам
    sh=Shell(); S=sh.w['h']; time.sleep(.3); cg=CityGuide(sh); cg.miss=1; time.sleep(.3); p,h=cg.update(exe); chk('СитиГид окна не нашёл',not h)
    h=u.FindWindowW('UPDATER','Updater'); chk('окно загрузчика есть, но скрыто',h and not u.IsWindowVisible(h))
    chk('СитиГид закрыт загрузчиком',waitfor(lambda:not cg.w['t'].is_alive(),5)); time.sleep(1.5); chk('загрузчик выше оболочки',topmost_of(S,h)==h)
    chk('окно передано оболочке',waitfor(lambda:sh.state==3 and sh.hwnd==h,6)); time.sleep(9); sh.hide(); time.sleep(.5); chk('радио: оболочка выше',topmost_of(S,h)==S); sh.show(); chk('кнопка навигации: загрузчик',waitfor(lambda:topmost_of(S,h)==h,1))
    u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:p.poll() is not None,8)); chk('навигатор запущен снова',waitfor(started,4)); chk('все сообщения приняты',not sh.bad)
elif sc=='winmode':              # вышли из оболочки в Windows, она в фоне
    sh=Shell(); S=sh.w['h']; sh.to_windows(); time.sleep(.3); cg=CityGuide(sh); time.sleep(.3); u.SetWindowPos(cg.w['h'],-2,0,0,0,0,3)
    sh.hide=lambda:None; p,h=cg.update(exe); time.sleep(2.5); chk('загрузчик на экране',topmost_of(S,h)==h); chk('панель задач не закрыта насовсем',u.IsWindowVisible(sh.tb))
    waitfor(lambda:sum(x.startswith('$PNH,%d*'%h) for x in sh.got)>=3,6); n=sh.pnb; click_min(h); chk('свёрнуто на панель задач',waitfor(lambda:u.IsIconic(h),2)); time.sleep(1); chk('оболочку не вызывал',sh.pnb==n); chk('само не вернулось',u.IsIconic(h))
    p2=subprocess.Popen([exe],cwd=d); chk('повторный запуск вернул окно',waitfor(lambda:not u.IsIconic(h),4)); waitfor(lambda:p2.poll() is not None,3)
    u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:p.poll() is not None,8)); chk('навигатор запущен снова',waitfor(started,4))
elif sc=='minexp':
    p=subprocess.Popen([exe],cwd=d); waitfor(lambda:u.FindWindowW('UPDATER','Загрузчик карт'),5); h=u.FindWindowW('UPDATER','Загрузчик карт'); time.sleep(1)
    click_min(h); chk('свёрнуто',waitfor(lambda:u.IsIconic(h),2)); time.sleep(1); chk('само не вернулось',u.IsIconic(h))
    p2=subprocess.Popen([exe],cwd=d); chk('повторный запуск вернул окно',waitfor(lambda:not u.IsIconic(h),4)); chk('вторая копия вышла',waitfor(lambda:p2.poll() is not None,3))
    u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:p.poll() is not None,8))
elif sc.startswith('vesta'):    # VestaHome вместо штатной оболочки: ни мьютекса, ни UDP; завершился процесс СитиГида - выходит вперёд
    class N: pnb=0
    vh=window('VestaHome_Wnd','VestaHome',lambda *a:0); V=vh['h']; front=lambda:(u.SetWindowPos(V,-2,0,0,0,0,0x13),u.SetWindowPos(V,-1,0,0,0,0,3)); front()
    L=lambda:open(os.path.join(d,'CGMapUpdater.log'),'rb').read().decode('utf-16','ignore')
    # «навигатор», который запустит загрузчик: обычное окно, ложится под VestaHome
    cmd=os.path.join(d,'cg.cmd'); open(cmd,'w',encoding='oem').write('@"%s" -X utf8 "%s" fakecg -\n'%(sys.executable,os.path.abspath(__file__))); ini=os.path.join(d,'CGMapUpdater.ini'); t=open(ini,encoding='utf-16').read(); open(ini,'w',encoding='utf-16',newline='').write(re.sub('navigator=.*',lambda m:'navigator='+cmd,t))
    cg=CityGuide(N); time.sleep(.3); chk('СитиГид поверх VestaHome',topmost_of(V,cg.w['h'])==cg.w['h'])
    if sc=='vestacam': cam=window('VestaHome_Rvc','camera',lambda *a:0)
    p,h=cg.update(exe); chk('СитиГид нашёл окно',h); chk('СитиГид не сворачивался, пока ждал',cg.min==0)
    if sc=='vestacam':
        time.sleep(2); c=cam['h']; chk('камера видна, загрузчик её не закрыл',topmost_of(c,h,V)==c and not u.IsWindowVisible(h)); u.PostMessageW(c,16,0,0); cam['t'].join(3)
    chk('загрузчик выше VestaHome',waitfor(lambda:topmost_of(V,h)==h,2))
    for i in (1,2): time.sleep(1.5); front(); chk('VestaHome вышла вперёд, загрузчик вернулся %d'%i,topmost_of(V,h)==V and waitfor(lambda:topmost_of(V,h)==h,1))
    chk('заголовок',title(h)=='Загрузчик карт')
    if sc=='vestamin':
        click_min(h); chk('свернулось',waitfor(lambda:topmost_of(V,h)==V and not u.IsWindowVisible(h),2)); time.sleep(1.5); chk('само не вылезло',not u.IsWindowVisible(h))
        p2=subprocess.Popen([exe],cwd=d); chk('повторный запуск вернул окно',waitfor(lambda:topmost_of(V,h)==h,4)); chk('вторая копия вышла',waitfor(lambda:p2.poll() is not None,3))
        u.ShowWindow(h,0); time.sleep(1.5); chk('MUTE дважды: спрятано и не вылезло',not u.IsWindowVisible(h))
        cg2=CityGuide(N); time.sleep(.3); p3,h3=cg2.update(exe); chk('из СитиГида: то же окно',h3==h); chk('снова выше VestaHome',waitfor(lambda:topmost_of(V,h)==h,3)); time.sleep(3)
    u.PostMessageW(h,16,0,0); chk('загрузчик закрылся',waitfor(lambda:not u.IsWindow(h),8)); G=lambda:u.FindWindowW('CITYGUIDE_CLASS_WND',None)
    chk('СитиГид запущен и выше VestaHome',waitfor(lambda:G() and topmost_of(V,G())==G(),8)); front(); chk('удержан, если VestaHome вышла вперёд',waitfor(lambda:topmost_of(V,G())==G(),1)); chk('процесс загрузчика завершился',waitfor(lambda:p.poll() is not None,8)); chk('в журнале VestaHome',"оболочка VestaHome на экране" in L() and 'выведен поверх VestaHome' in L())
elif sc=='explorer':            # без оболочки
    class N: pnb=0
    cg=CityGuide(N); time.sleep(.3); p,h=cg.update(exe); chk('СитиГид нашёл окно',h); chk('окно видно',u.IsWindowVisible(h)); time.sleep(1.5)
    chk('не «поверх всех»',not u.GetWindowLongW(h,-20)&8); chk('заголовок',title(h)=='Загрузчик карт'); time.sleep(2)
    u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:p.poll() is not None,8)); chk('навигатор запущен снова',waitfor(started,4))
elif sc=='alone':               # сам по себе, оболочка на экране
    sh=Shell(); p=subprocess.Popen([exe],cwd=d); chk('окно есть',waitfor(lambda:u.FindWindowW('UPDATER','Загрузчик карт'),5)); h=u.FindWindowW('UPDATER','Загрузчик карт'); chk('выше оболочки',waitfor(lambda:topmost_of(sh.w['h'],h)==h,1)); time.sleep(1)
    u.PostMessageW(h,16,0,0); chk('закрылся',waitfor(lambda:p.poll() is not None,8)); chk('оболочке ничего не слал',not sh.got); time.sleep(1); chk('навигатор не запускался',not started())
if 'sh' in globals(): sh.bar.kill()
print('ИТОГ',sc,flush=True,*('ok' if all(res) else 'ЕСТЬ ОШИБКИ',len(res))); os._exit(0 if all(res) else 1)
