# -*- coding: utf-8 -*-
"""Проверка выбора стран на ПК с поддельным Яндекс.Диском; окна - на скрытом рабочем столе.
   ctysim.py <pc/CGMapUpdater.exe> <новая рабочая папка> <настоящая карта .cgnet> [случаи]   (<карта>.old рядом - она же, облегчённая загрузчиком 2.8)
   Случаи можно запускать одновременно, каждый - со своей рабочей папкой: рабочие столы у них разные."""
import os,sys
import hidden,ctypes as C,ctypes.wintypes as W,http.server,threading,json,hashlib,random,subprocess,time,shutil,re
from urllib.parse import unquote
u=C.WinDLL('user32'); u.FindWindowW.restype=u.GetDlgItem.restype=W.HWND; u.GetDlgItem.argtypes=[W.HWND,C.c_int]; u.IsWindowVisible.argtypes=[W.HWND]; u.PostMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]; u.GetWindowTextW.argtypes=[W.HWND,W.LPWSTR,C.c_int]; u.GetClientRect.argtypes=[W.HWND,C.POINTER(W.RECT)]
exe,base,real=sys.argv[1:4]; which=sys.argv[4:]; bad=[]; T0=time.time(); os.makedirs(base,exist_ok=True)
UP,DOWN,BACK,FILTER,RELOAD,LITE,CAMAREA,GO=range(101,109); S_LOGIN,S_PASS,S_DIR,S_CTY,S_BAK,S_VER=range(6)
def chk(n,v,extra=''):
    if not v: bad.append(n)
    print('  [%s] %s %s'%('ok' if v else 'ОШИБКА',n,'' if v else extra),flush=True)
def waitfor(f,t=8):
    e=time.time()+t
    while time.time()<e:
        if f(): return True
        time.sleep(.05)
    return False
class GTI(C.Structure): _fields_=[('cb',W.DWORD),('fl',W.DWORD),('a',W.HWND),('f',W.HWND),('c',W.HWND),('m',W.HWND),('s',W.HWND),('r',W.HWND),('rc',W.RECT)]
u.GetWindowThreadProcessId.argtypes=[W.HWND,C.c_void_p]; u.SendMessageW.argtypes=[W.HWND,W.UINT,W.WPARAM,C.c_void_p]
small=lambda n:random.Random(n).randbytes(20000)
REAL=open(real,'rb').read(); SM=os.path.getsize(real)
ROOT={'RU':['RU-ROS','RU-MOS','RU-OVRV'],'CZ':['CZ-PL','CZ-OVRV'],'RS':['RS-C-L','RS-OVRV','RS-OVRV-L'],'SK':['SK-W','SK-OVRV'],'HR-FULL':0,'ZZ-FULL':0,'QQ':['QQ-1','QQ-OVRV']}
sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..')); import release; KEY=0x1234567890abcdef1234567890abcdef; KPUB=release.pub(KEY).hex()      # ключ только для проверок
class Srv:
    def __init__(s,big=False):
        s.gh={}; s.log=[]; s.fail=set(); s.delay=0; s.slow=0; me=s; s.data={}
        for k,v in ROOT.items():
            for c in (v or [k]): s.data[c]=REAL if big else small(c)
        class H(http.server.BaseHTTPRequestHandler):
            protocol_version='HTTP/1.1'
            def log_message(q,*a): pass
            def do_GET(q):
                b=b''; st=200
                if q.path.startswith('/gh/'):
                    me.log.append('GH '+q.path[4:]); b=me.gh.get(q.path[4:]); time.sleep(me.gh.get('delay',0))
                    if isinstance(b,str): q.send_response(302); q.send_header('Location',b); q.send_header('Content-Length','0'); q.end_headers(); return
                    q.send_response(200 if b is not None else 404); q.send_header('Content-Length',str(len(b or b'')+me.gh.get('cut',0))); q.end_headers()
                    try:
                        for i in range(0,len(b or b''),60000): q.wfile.write(b[i:i+60000]); time.sleep(me.gh.get('slow',0))
                    except OSError: pass
                    if me.gh.get('cut'): q.close_connection=True
                    return
                if q.path.startswith('/api'):
                    key=unquote(q.path.split('k=')[1].split('&')[0]); k='' if '/d/' in key and 'dir-' not in key else key.split('dir-')[-1]
                    if 'ijLrvemNMVEvMg' in key: k='RU'
                    me.log.append(k or 'ROOT'); time.sleep(me.delay)
                    f=lambda c:{'name':c+'-OSM.cgnet','type':'file','size':len(me.data[c]),'md5':hashlib.md5(me.data[c]).hexdigest(),'modified':'2026-11-20T08:00:00+00:00','public_url':'http://x','file':'http://127.0.0.1:%d/f/%s'%(me.port,c)}
                    if (k or 'ROOT') in me.fail: st=500
                    else: b=json.dumps({'_embedded':{'items':[f(c) for c in ROOT[k]] if k else [{'name':d,'type':'dir','public_url':'http://dir-'+d} if v else f(d) for d,v in ROOT.items()]+[{'name':'readme.txt','type':'file','size':3}]}}).encode()
                else: me.log.append('файл '+q.path[3:]); b=me.data[q.path[3:]]
                q.send_response(st); q.send_header('Content-Length',str(len(b))); q.end_headers()
                try:
                    for i in range(0,len(b),65536) if not me.slow else range(0,len(b),2000): q.wfile.write(b[i:i+(2000 if me.slow else 65536)]); time.sleep(me.slow)
                except OSError: pass
        class S(http.server.ThreadingHTTPServer):
            daemon_threads=True
            def handle_error(q,*a): pass
        srv=S(('127.0.0.1',0),H); s.port=srv.server_address[1]; threading.Thread(target=srv.serve_forever,daemon=True).start()
class App:
    def __init__(s,name,ini='',maps=(),lang=0,srv=None):
        s.n=name; s.d=os.path.join(os.path.abspath(base),name); s.m=s.d+'/CityGuide/CGMaps'; os.makedirs(s.m); s.srv=srv or Srv(); shutil.copyfile(exe,s.d+'/CGMapUpdater.exe')
        for c in maps: open(s.m+'/'+c+('' if '.' in c else '-OSM.cgnet'),'wb').write(s.srv.data.get(c,b'old'))
        if lang: open(s.d+'/CityGuide/settings.ini','wb').write(('language_id=%d\r\n'%lang).encode('utf-16le'))
        s.iniw(ini)
    def iniw(s,t): 
        if t: open(s.d+'/CGMapUpdater.ini','w',encoding='utf-16',newline='').write('mapsdir=%s\r\nnavigator=-\r\n'%s.m.replace('/','\\')+t)
    def run(s,*a):
        s.pos=len(s.log()); s.p=subprocess.Popen([s.d+'/CGMapUpdater.exe',*a],cwd=s.d,env=dict(os.environ,CGTEST_API='http://127.0.0.1:%d/api?k='%s.srv.port,CGTEST_UPD='http://127.0.0.1:%d/gh'%s.srv.port,CGTEST_KEY=KPUB))
        if a: s.p.wait(60)
        else: waitfor(lambda:s.w()); time.sleep(.2)
        return s
    def w(s): return u.FindWindowW('UPDATER',None)
    def log(s):
        try: return open(s.d+'/CGMapUpdater.log','rb').read().decode('utf-16','ignore')
        except OSError: return ''
    def seen(s,t,sec=8): return waitfor(lambda:t in s.log()[s.pos:],sec)
    def mark(s): s.pos=len(s.log())
    def ini(s): return dict(l.split('=',1) for l in open(s.d+'/CGMapUpdater.ini',encoding='utf-16').read().split('\n') if '=' in l and l[0]!='#')
    def sel(s): return {x for x in s.ini()['selected'].split(',') if x}
    def btn(s,i): t=C.create_unicode_buffer(80); u.GetWindowTextW(u.GetDlgItem(s.w(),i),t,80); return t.value
    def cmd(s,i): u.PostMessageW(s.w(),0x111,i,0); time.sleep(.25)
    def vis(s,i): return bool(u.IsWindowVisible(u.GetDlgItem(s.w(),i)))
    def click(s,x,y,t=.12): p=int(y)<<16|int(x); u.PostMessageW(s.w(),0x201,1,p); u.PostMessageW(s.w(),0x202,0,p); time.sleep(t)
    def gear(s): r=W.RECT(); u.GetClientRect(s.w(),C.byref(r)); s.click(r.right-64-46-46-23,20,.25)
    def item(s,i): s.click(100,40+(i-(i>S_DIR and not s.dirs()))*64+30,.25)      # строка настроек
    def dirs(s): return os.path.isdir(s.d+'/CGMaps')     # папок с картами несколько: есть пункт «Папка карт»
    def cty(s):                                 # открыть выбор стран / закрыть его и вернуться к списку
        if s.vis(BACK): s.cmd(BACK); s.vis(BACK) and s.cmd(BACK)
        else: s.gear(); s.item(S_CTY)
    def ed(s,i): return u.GetDlgItem(s.w(),201+i)
    def edt(s,i): t=C.create_unicode_buffer(200); u.SendMessageW(s.ed(i),0xD,200,C.cast(t,C.c_void_p)); return t.value
    def typ(s,i,t,clear=True):                  # ткнуть в поле и набрать, как это делает системная клавиатура
        u.PostMessageW(s.ed(i),0x201,1,10<<16|300); u.PostMessageW(s.ed(i),0x202,0,10<<16|300); time.sleep(.15)
        if clear: u.SendMessageW(s.ed(i),0xB1,0,C.c_void_p(-1))
        for ch in t: u.PostMessageW(s.ed(i),0x102,ord(ch),0)
        time.sleep(.25)
    def enter(s,i): u.PostMessageW(s.ed(i),0x100,13,0); u.PostMessageW(s.ed(i),0x102,13,0); time.sleep(.25)
    def focus(s): g=GTI(); g.cb=C.sizeof(g); u.GetGUIThreadInfo(u.GetWindowThreadProcessId(s.w(),None),C.byref(g)); return next((i for i in(0,1) if g.f==s.ed(i)),None)
    def tap(s,row):                             # строка списка; прокрутка - кнопкой «Вниз»
        r=W.RECT(); u.GetClientRect(s.w(),C.byref(r)); H=r.bottom-84
        for _ in range(6): u.PostMessageW(s.w(),0x111,UP,0); time.sleep(.03)      # между нажатиями окно перерисовывается, как на магнитоле
        off=0; top=s.rows*64-H
        while row*64+40-off>H-5: u.PostMessageW(s.w(),0x111,DOWN,0); time.sleep(.04); off=min(off+H-64,max(top,0))
        y=40+row*64+30-off; p=y<<16|100; u.PostMessageW(s.w(),0x201,1,p); u.PostMessageW(s.w(),0x202,0,p); time.sleep(.25)
    def shot(s,n): time.sleep(.15); hidden.grab(s.w()).save(os.path.join(base,n+'.png'))
    def close(s): u.PostMessageW(s.w(),0x10,0,0); s.p.wait(10); time.sleep(.1)
src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','src','regions.c'),encoding='utf-8').read()
NAMES={m[0]:m[1:] for m in re.findall(r'\{"(\w\w)", \{L"([^"]+)", L"([^"]+)", L"([^"]+)"',src)}
low=lambda t:t.lower().replace('ё','е')
def order(on,lang=0,extra=()): n={**{c:v[lang] for c,v in NAMES.items()},**{c:c for c in extra}}; return sorted(n,key=lambda c:(c not in on,low(n[c])))
def case(n):
    if which and n not in which: return False
    print('== %s (%.0f с)'%(n,time.time()-T0),flush=True); return True
X=('ZZ','QQ')
if case('первый запуск'):
    a=App('a',srv=Srv()); a.iniw('camurl=-\r\n'); a.run(); chk('список России',a.seen('карт: 3 (RU)'),a.log()[-600:]); chk('в списке нет «Готово»',not a.vis(BACK) and a.vis(GO)); chk('только Россия запрошена',[x for x in a.srv.log if 'GH' not in x]==['ROOT','RU'],a.srv.log); a.shot('a1')
    a.cty(); chk('кнопка «Готово»',a.btn(BACK)=='Готово' and a.vis(BACK) and not a.vis(GO)); a.shot('a2'); o=order({'RU'},extra=X); a.rows=len(o); a.tap(o.index('CZ')); a.shot('a3'); a.tap(o.index('HR')); a.mark(); a.cty()
    chk('три страны загружены',a.seen('карт: 6 (RU,CZ,HR)'),a.log()[a.pos:]); chk('снова список',a.vis(GO) and not a.vis(BACK)); a.shot('a4'); chk('в ini',a.ini()['countries']=='RU,CZ,HR',a.ini()['countries'])
    a.rows=7; a.tap(5); chk('отмечена CZ-PL',a.sel()=={'CAM','CZ-PL'} or a.sel()=={'CAM','CZ-OVRV'},a.sel()); a.tap(4); chk('обе чешские',a.sel()=={'CAM','CZ-PL','CZ-OVRV'},a.sel()); a.shot('a5')
    a.cty(); o=order({'RU','CZ','HR'},extra=X); a.rows=len(o); a.shot('a6'); a.tap(o.index('CZ')); a.mark(); a.cty(); chk('без Чехии',a.seen('карт: 4 (RU,HR)')); chk('галочки сохранены в ini',{'CZ-PL','CZ-OVRV'}<=a.sel(),a.sel())
    a.srv.log.clear(); a.mark(); a.cmd(GO); chk('убранная страна не качается',a.seen('Карты актуальны') and not [x for x in a.srv.log if 'файл' in x],a.srv.log)
    a.cty(); a.cty(); a.mark(); time.sleep(.4); chk('без изменений список не перечитывается',not a.log()[a.pos:],a.log()[a.pos:])
    a.cty(); o=order({'RU','HR'},extra=X); a.tap(o.index('CZ')); a.mark(); a.cty(); chk('Чехия вернулась',a.seen('карт: 6 (RU,CZ,HR)')); time.sleep(.3); a.mark(); a.cmd(GO); chk('скачаны',a.seen('Обновлено карт: 2'),a.log()[a.pos:]); chk('файлы целы',all(open(a.m+'/%s-OSM.cgnet'%c,'rb').read()==a.srv.data[c] for c in('CZ-PL','CZ-OVRV'))); a.shot('a7')
    a.cty(); o=order({'RU','HR','CZ'},extra=X); [a.tap(o.index(c)) for c in('RU','HR','CZ')]; a.shot('a8'); a.mark(); a.cty(); chk('пустой выбор: подсказка',a.seen('Страны не выбраны')); a.shot('a9'); a.close()
    a.run(); chk('пустой выбор помнится',a.seen('Страны не выбраны')); a.cty(); o=order(set()); a.rows=len(o); a.tap(o.index('CZ')); a.close(); chk('закрытие крестиком сохраняет выбор',a.ini()['countries']=='CZ',a.ini()['countries'])
if case('переход с 2.7'):
    a=App('b','version=25\r\ncamurl=-\r\nosccountries=RU\r\nselected=CAM,RU-ROS,\r\n',['RU-ROS','CZ-PL']); a.run(); chk('страны по картам',a.seen('(RU,CZ)'),a.log()[-500:]); time.sleep(.3); a.close(); i=a.ini(); chk('ini',(i['countries'],i['osccountries'],i['version'])==('RU,CZ','auto','28') and a.sel()=={'CAM','RU-ROS'},i)
    a=App('b2','version=25\r\ncamurl=-\r\nosccountries=RU,BY\r\nselected=RU-ROS,\r\n'); a.run(); a.seen('(RU)'); a.close(); i=a.ini(); chk('свой список OSC не тронут',(i['countries'],i['osccountries'])==('RU','RU,BY') and a.sel()=={'RU-ROS'},(i['countries'],i['osccountries'],a.sel()))
    a.iniw('version=28\r\ncountries=ru, cz;x,,HRV,rs\r\nosccountries=RU\r\ncamurl=-\r\nselected=CAM,\r\n'); a.run(); chk('правка руками',a.seen('(RU,RS)'),a.log()[-300:]); a.close(); chk('osccountries=RU в новом ini - выбор человека',a.ini()['osccountries']=='RU')
if case('немецкий'):
    a=App('c',lang=25701); a.iniw('camurl=-\r\n'); a.run(); chk('сразу выбор стран',waitfor(lambda:a.vis(BACK) and a.btn(BACK)=='Fertig'),a.btn(BACK)); a.shot('c1'); o=order({'RU'},2); a.rows=len(o); a.tap(o.index('RU')); o1=o; a.seen('(RU)')
    a.tap(o1.index('CZ')); a.shot('c2'); a.mark(); a.cmd(BACK); chk('список Чехии, сразу без настроек',a.seen('(CZ)') and a.vis(GO),a.log()[a.pos:]); a.shot('c3'); a.close(); a.run(); time.sleep(.5); chk('второй раз не спрашивает',a.vis(GO) and a.ini()['countries']=='CZ'); a.close()
    a=App('c4',lang=25966,maps=['CZ-PL']); a.iniw('camurl=-\r\n'); a.run(); time.sleep(.6); chk('карты есть - не спрашивает',a.vis(GO) and a.ini()['countries']=='CZ'); a.shot('c4'); a.close()
if case('настройки'):
    I='version=28\r\ncountries=RU,CZ\r\ncamurl=-\r\nselected=CAM,\r\n'; I2=40+2*64+30
    a=App('s',I,['RU-ROS']); os.makedirs(a.d+'/CGMaps'); [open(a.d+'/CGMaps/%s-OSM.cgnet'%c,'wb').write(a.srv.data[c]) for c in('CZ-PL','RU-MOS')]
    a.run(); a.seen('(RU,CZ)'); a.shot('s0'); fields=lambda:[bool(u.IsWindowVisible(a.ed(i))) for i in(0,1)]; chk('в списке полей ввода нет',fields()==[False]*2)
    a.gear(); chk('настройки открыты, поля видны',a.vis(BACK) and not a.vis(GO) and not a.vis(UP) and fields()==[True]*2); a.shot('s1'); a.gear(); chk('шестерёнка закрывает',a.vis(GO) and fields()==[False]*2); a.gear()
    a.item(S_DIR); chk('папки: есть прокрутка и «Готово», полей нет',a.vis(UP) and a.vis(BACK) and fields()==[False]*2); a.click(100,40+64+30,.2); a.shot('s3'); a.mark(); a.cmd(BACK); chk('папка сменилась',a.seen('Папка карт: ') and a.ini()['mapsdir'].endswith('\\s\\CGMaps'),a.ini()['mapsdir'])
    P='aB3 #;%&=~]|"Ёжz\\/'; val=lambda k:a.ini()[k].rstrip('\r'); chk('галочки целы',a.sel()=={'CAM'},a.sel())
    a.typ(0,'  Test.User_1@mail-x '); chk('фокус в логине',a.focus()==0,a.focus()); a.shot('s5'); a.enter(0); chk('Enter ведёт в пароль, логин сохранён без пробелов',a.focus()==1 and val('osclogin')=='Test.User_1@mail-x',(a.focus(),val('osclogin'))); a.typ(1,P); chk('пароль виден',a.edt(1)==P); a.shot('s7'); a.enter(1); chk('Enter в пароле убирает фокус и сохраняет',a.focus() is None and val('oscpassword')==P,a.focus())
    chk('в журнале пароля и логина нет',P not in a.log() and 'Test.User' not in a.log()); a.typ(0,'2',False); a.click(500,400,.2); chk('нажатие мимо поля сохраняет',a.focus() is None and '2' in val('osclogin') and len(val('osclogin'))==19,(a.focus(),val('osclogin'))); a.typ(0,'user3'); a.gear(); chk('шестерёнка сохраняет',val('osclogin')=='user3' and a.vis(GO)); a.gear(); chk('поля заполнены',a.edt(0)=='user3' and a.edt(1)==P)
    a.typ(1,'q'*70); a.cmd(BACK); chk('«Готово» сохраняет, не длиннее 60',val('oscpassword')=='q'*60 and a.vis(GO),len(val('oscpassword'))); a.gear(); a.typ(0,'user4'); a.close(); chk('крестик сохраняет',val('osclogin')=='user4'); a.run(); a.seen('(RU,CZ)'); a.gear(); chk('после перезапуска на месте',a.edt(0)=='user4')
    a.typ(0,'\b'); a.cmd(BACK); chk('логин можно стереть',val('osclogin')=='',val('osclogin')); a.gear(); a.item(S_DIR); a.click(100,40+64+30,.2); a.close(); chk('крестик сохраняет выбранную папку',a.ini()['mapsdir'].endswith('CityGuide\\CGMaps'),a.ini()['mapsdir'])
    # поддельная системная клавиатура под окном загрузчика: должна оказаться над ним
    a.run(); a.seen('(RU,CZ)'); a.gear(); r=W.RECT(); u.GetWindowRect(W.HWND(a.w()),C.byref(r)); k32=C.WinDLL('kernel32'); WP=C.WINFUNCTYPE(C.c_ssize_t,W.HWND,W.UINT,W.WPARAM,W.LPARAM)
    class WC(C.Structure): _fields_=[('style',W.UINT),('proc',WP),('a',C.c_int),('b',C.c_int),('inst',W.HANDLE),('icon',W.HANDLE),('cur',W.HANDLE),('br',W.HANDLE),('menu',W.LPCWSTR),('name',W.LPCWSTR)]
    u.DefWindowProcW.argtypes=[W.HWND,W.UINT,W.WPARAM,W.LPARAM]; u.DefWindowProcW.restype=C.c_ssize_t; pr=WP(lambda h,m,w,l:u.DefWindowProcW(h,m,w,l)); ready=threading.Event(); K={}
    def sipwin():
        c=WC(); c.proc=pr; c.name='SipWndClass'; c.br=6; u.RegisterClassW(C.byref(c)); u.CreateWindowExW.restype=W.HWND
        K['h']=u.CreateWindowExW(0x08000000,'SipWndClass','',C.c_uint(0x90000000),r.left+150,r.bottom-180,500,170,None,None,None,None); u.SetWindowPos(W.HWND(K['h']),W.HWND(1),0,0,0,0,0x13); ready.set(); m=W.MSG()
        while u.GetMessageW(C.byref(m),None,0,0)>0: u.DispatchMessageW(C.byref(m))
    threading.Thread(target=sipwin,daemon=True).start(); ready.wait(5); u.WindowFromPoint.restype=W.HWND; u.WindowFromPoint.argtypes=[W.POINT]; top=lambda:u.WindowFromPoint(W.POINT(r.left+400,r.bottom-90)); chk('клавиатура сначала под окном',top()!=K['h']); a.typ(0,'x'); chk('поднята над окном',waitfor(lambda:top()==K['h'],3),(top(),K,a.w(),a.focus(),a.log()[-300:])); chk('поле ввода ею не закрыто',r.bottom-180>r.top+30+40+2*64); a.close()
    s=Srv(); s.delay=1.5; a=App('s_2',I,['RU-ROS'],srv=s); os.makedirs(a.d+'/CGMaps'); open(a.d+'/CGMaps/CZ-PL-OSM.cgnet','wb').write(b'x'); a.run(); a.gear(); a.item(S_DIR); a.click(100,40+64+30,.2); s.delay=0; a.mark(); a.cmd(BACK); chk('папка меняется и во время загрузки списка',a.seen('(RU,CZ)',10) and a.ini()['mapsdir'].endswith('s_2\\CGMaps'),a.log()[a.pos:]); a.close()
    s=Srv(); s.slow=.3; a=App('s_3','version=28\r\ncountries=CZ\r\ncamurl=-\r\nosclogin=keep\r\nselected=CZ-PL,\r\n',srv=s); a.run(); a.seen('(CZ)'); a.seen('Карт к загрузке'); time.sleep(.3); a.cmd(GO); time.sleep(.5); a.gear(); a.mark(); chk('при скачивании поля закрыты',not u.IsWindowEnabled(W.HWND(a.ed(0))) and not u.IsWindowEnabled(W.HWND(a.ed(1)))); a.item(S_DIR); chk('и папка тоже',a.seen('сначала нажмите «Стоп»') and fields()==[True]*2,a.log()[a.pos:]); a.shot('s10'); chk('после скачивания поля открываются',waitfor(lambda:u.IsWindowEnabled(W.HWND(a.ed(0))),20)); a.close(); chk('логин цел',val('osclogin')=='keep')
if case('медленная связь'):
    s=Srv(); s.delay=2; a=App('d','version=28\r\ncountries=RU\r\ncamurl=-\r\nselected=CAM,\r\n',srv=s); a.run(); a.cty(); o=order({'RU'}); a.rows=len(o); a.tap(o.index('CZ')); a.mark(); s.delay=0; a.cty(); chk('старая загрузка прервана, новая сделана',a.seen('(RU,CZ)',12),a.log()[a.pos:]); chk('ini',a.ini()['countries']=='RU,CZ'); a.close()
    s=Srv(); s.slow=.3; a=App('d2','version=28\r\ncountries=CZ\r\ncamurl=-\r\nselected=CZ-PL,\r\n',srv=s); a.run(); a.seen('(CZ)'); time.sleep(4); a.mark(); a.cmd(GO); a.seen('качаю'); a.cty(); chk('при скачивании выбор закрыт',a.seen('сначала нажмите «Стоп»') and not a.vis(UP),a.log()[a.pos:]); a.close()
if case('ошибки списка'):
    s=Srv(); s.fail={'ROOT'}; a=App('e','version=28\r\ncountries=RU\r\ncamurl=-\r\nselected=CAM,\r\n',srv=s); a.run(); chk('корень недоступен: Россия по запасной ссылке',a.seen('(RU)',15),a.log()[-400:]); a.close()
    s=Srv(); a=App('e2','version=28\r\ncountries=RU,TH,QQ\r\ncamurl=-\r\nselected=CAM,\r\n',srv=s); a.run(); chk('страны нет на сервере - не ошибка; новая страна видна',a.seen('карт: 5 (RU,TH,QQ)') and 'TH на сервере нет' in a.log(),a.log()[-400:]); a.close()
    s=Srv(); s.fail={'CZ'}; a=App('e3','version=28\r\ncountries=RU,CZ\r\ncamurl=-\r\nselected=CAM,\r\n',srv=s); a.run(); chk('папка страны не ответила: ошибка видна',a.seen('Не удалось получить список',15)); s.fail=set(); s.log.clear(); time.sleep(.3); a.mark(); a.cmd(RELOAD); chk('повтор удаётся, корень перечитан',a.seen('карт: 5 (RU,CZ)') and s.log[0]=='ROOT',s.log); a.close()
if case('обзорные'):
    s=Srv(True); O=['RU-OVRV','CZ-OVRV','RS-OVRV','RS-OVRV-L']; a=App('f','version=28\r\nlite=1\r\ncountries=RU,CZ,RS\r\ncamurl=-\r\nselected=CZ-PL,%s\r\n'%','.join(O),srv=s); a.run('/auto'); L=a.log()
    N=[open(a.m+'/%s-OSM.cgnet'%c,'rb').read() for c in O+['CZ-PL']]; chk('обзорные оптимизированы так же, как областная',len(set(N))==1 and len(N[0])<len(REAL)); lt=[l for l in L.split('\n') if 'оптимизирована за' in l]; chk('оптимизированы все пять',len(lt)==5,lt)
    m=[l.strip() for l in open(a.d+'/CGMapUpdater.ini',encoding='utf-16') if l.startswith('md5=')]; chk('пометка |1 у всех',len(m)==5 and all(l.endswith('|1') for l in m),m)
    a.pos=0; a.run('/auto'); L=a.log()[a.pos:]; chk('второй раз делать нечего',len([l for l in a.log().split('\n') if 'оптимизирована за' in l])==5 and 'к загрузке/оптимизации карт: 0' in L,L[-900:])
if case('язык'):
    for n,l,t in (('l1',26220,'Map downloader'),('l2',30059,'Загрузчик карт'),('l3',25701,'Karten-Downloader'),('l4',29301,'Загрузчик карт')): a=App(n,'version=28\r\ncountries=RU\r\ncamurl=-\r\nselected=CAM,\r\n',lang=l); a.run(); b=C.create_unicode_buffer(80); u.GetWindowTextW(W.HWND(a.w()),b,80); chk('language_id=%d: %s'%(l,t),b.value==t,b.value); a.close()
if case('камеры'):                       # поддельный OpenSpeedcam: вход тестовый, отвечает строками PocketGis
    class Osc:
        def __init__(s,pts):
            s.asked=[]; me=s
            class H(http.server.BaseHTTPRequestHandler):
                protocol_version='HTTP/1.1'
                def log_message(q,*a): pass
                def do_POST(q):
                    d=json.loads(q.rfile.read(int(q.headers['Content-Length']))); b=b'{}'
                    if 'export' in q.path: me.asked.append(d['country']); b=('IDX,X,Y,TYPE,SPEED,DIRTYPE,DIRECTION,DISTANCE\r\n'+''.join('%d,%s,%s,1,50,1,90,300\r\n'%(n,x,y) for n,(c,x,y) in enumerate(pts) if c in d['country'])).encode()
                    q.send_response(200); q.send_header('Content-Length',str(len(b))); q.end_headers(); q.wfile.write(b)
            s.srv=http.server.ThreadingHTTPServer(('127.0.0.1',0),H); s.srv.daemon_threads=True; threading.Thread(target=s.srv.serve_forever,daemon=True).start(); os.environ['CGTEST_OSC']='http://127.0.0.1:%d'%s.srv.server_address[1]
    IN='osclogin=test\r\noscpassword=test\r\n'; bkm=lambda a:open(a.m+'/SpeedCam.bkm','rb').read()
    def go(n,cty,sel,pts=(),maps=(),ini=IN): o=Osc(list(pts)); a=App(n,'version=28\r\ncountries=%s\r\nselected=CAM,%s\r\n%s'%(cty,sel,ini),['SpeedCam.bkm',*maps]); a.run('/auto'); return o.asked,a,a.log()[-700:]
    q,a,L=go('g','RU,SK','SK-W,',ini=''); chk('без входа: объяснение, российская ссылка не берётся, файл цел',not q and 'без входа на OpenSpeedcam' in L and 'по ссылке' not in L and bkm(a)==b'old',L); a.run(); time.sleep(.6); a.shot('g2'); a.close()
    P=[('SK','17.10','48.15'),('SK','21.25','48.72'),('CZ','14.4','50.1')]
    q,a,L=go('g3','RU,CZ,SK,HR','SK-W,',P); chk('отмечены 4 страны, карта одна - запрошена только Словакия',q==[['SK']] and bkm(a).count(b'|48.')==2 and b'50.1' not in bkm(a),(q,L))
    q,a,L=go('g4','RU,CZ,SK','SK-W,CZ-OVRV,',P); chk('обзорная рядом с областной страну не добавляет',q==[['SK']],(q,L))
    q,a,L=go('g5','RU,CZ,SK','SK-W,CZ-OVRV,',P,ini=IN+'cams_area=0\r\n'); chk('«Камеры: все» - обзорная считается',q and sorted(q[0])==['CZ','SK'],(q,L))
    q,a,L=go('g6','RU,CZ,SK','CZ-OVRV,',P); chk('только обзорная - её страна',q==[['CZ']],(q,L))
    q,a,L=go('g7','RU,CZ,SK','',P,['CZ-PL']); chk('карты не отмечены - страна установленной',q==[['CZ']],(q,L))
    q,a,L=go('g8','RU,CZ,SK','',P); chk('карт нет вовсе - ничего не запрошено, файл цел',not q and 'сначала отметьте карты' in L and bkm(a)==b'old',(q,L)); a.run(); time.sleep(.6); a.shot('g8'); a.close()
    q,a,L=go('g9','SK','SK-W,'); chk('точек нет - прежний файл цел',q==[['SK']] and 'нет камер' in L and bkm(a)==b'old',(q,L))
    q,a,L=go('g10','RU,CZ,RS,SK,HR,ZZ','RU-ROS,CZ-PL,RS-C-L,SK-W,HR-FULL,ZZ-FULL,',P); chk('не больше пяти',q and len(q[0])==5,(q,L))
    q,a,L=go('g11','RU,SK','SK-W,',P,ini=IN+'osccountries=RU,BY\r\ncamurl=-\r\n'); chk('свой список главнее',q==[['RU','BY']],(q,L))
    q,a,L=go('h2','RU,CZ,SK','',P,['CZ-PL'],ini=IN+'cams_area=0\r\n'); chk('«все», карты не отмечены - тоже страна установленной',q==[['CZ']],(q,L))
if case('без сети'):
    s=Srv(); off=os.path.join(os.path.abspath(base),'offline.flag'); open(off,'w').close(); os.environ['CGTEST_OFFLINE']=off
    a=App('n1','version=28\r\ncountries=RU\r\nselected=CAM,RU-ROS,\r\n',['RU-ROS'],srv=s); a.run(); chk('сразу сказано, что интернета нет',a.seen('Нет интернета: список карт не загружен',3),a.log()[-500:]); chk('к серверу не обращались',not s.log); a.shot('n1'); a.mark(); a.cmd(GO); chk('«Скачать» без сети: то же',a.seen('Нет интернета',4) and 'Камеры' not in a.log()[a.pos:],a.log()[a.pos:])
    a.gear(); a.shot('n2'); a.gear(); a.mark(); os.remove(off); chk('связь появилась - список загрузился сам',a.seen('сеть появилась',12) and a.seen('карт: 3 (RU)'),a.log()[a.pos:]); a.seen('Начать'); a.shot('n3')
    open(off,'w').close(); a.mark(); a.cmd(RELOAD); chk('снова пропала',a.seen('Нет интернета',4)); a.close(); os.remove(off)
    p=s.port; s.port=9; a=App('n4','version=28\r\ncountries=RU\r\ncamurl=-\r\nselected=CAM,\r\n',srv=s); a.run(); chk('сеть есть, сервер недоступен',a.seen('интернет не отвечает',30),a.log()[-600:]); a.shot('n4'); a.close(); s.port=p
if case('свои карты'):                   # пользователь сам скачал и скопировал карты
    s=Srv(True); O=open(real+'.old','rb').read(); s.data['RU-MOS']=small('RU-MOS'); a=App('w','version=28\r\nlite=0\r\ncountries=RU,CZ,SK\r\ncamurl=-\r\nselected=CAM,RU-ROS,CZ-PL,\r\n',['RU-ROS','RU-MOS','RU-OVRV','SK-W'],srv=s); open(a.m+'/CZ-PL-OSM.cgnet','wb').write(O); open(a.m+'/SK-W-OSM.cgnet','wb').write(REAL[:-7]+b'changed')
    a.run(); chk('список и проверка прошли',a.seen('Начать',20),a.log()[-900:]); L=a.log(); nm=lambda c:[l for l in L.split('\n') if 'MD5' in l and c in l]; md=lambda:{l[4:].split('-OSM')[0]:(l.strip().split('|')[4],l.strip().split('|')[5:]) for l in open(a.d+'/CGMapUpdater.ini',encoding='utf-16') if l.startswith('md5=')}
    M=md(); H=hashlib.md5(REAL).hexdigest(); chk('отмеченная и неотмеченные узнаны',M['RU-ROS']==(H,[]) and M['RU-OVRV']==(H,[]) and 'RU-MOS' in M,M); chk('чужая того же размера отличена',M['SK-W'][0]!=H,M); chk('старое облегчение узнано',M['CZ-PL']==(H,['L']),M); a.shot('w1')
    a.mark(); a.cmd(LITE); s.log.clear(); a.mark(); a.cmd(GO); chk('готово',a.seen('Перезапустите',30),a.log()[a.pos:]); chk('своя карта не качалась, старая облегчённая заменена полной',[x for x in s.log if 'файл' in x]==['файл CZ-PL'],s.log); M=md(); chk('обе оптимизированы',M['RU-ROS']==(H,['1'])==M['CZ-PL'],M); n=open(a.m+'/RU-ROS-OSM.cgnet','rb').read(); chk('одинаковый результат, меньше исходной',n==open(a.m+'/CZ-PL-OSM.cgnet','rb').read() and len(n)<len(REAL)); chk('неотмеченная обзорная цела',open(a.m+'/RU-OVRV-OSM.cgnet','rb').read()==REAL); a.shot('w2'); a.close()
    t=open(a.d+'/CGMapUpdater.ini',encoding='utf-16').read(); open(a.d+'/CGMapUpdater.ini','w',encoding='utf-16',newline='').write('\n'.join(l for l in t.split('\n') if not l.startswith('md5='))); a.pos=0; a.run(); chk('ini забыт: оптимизированная узнана по заголовку',a.seen('стоит оптимизированная карта') and a.seen('Карты актуальны',20),a.log()[a.pos:]); a.close()
    b=App('w2','version=28\r\nlite=1\r\ncountries=RU\r\ncamurl=-\r\nselected=RU-ROS,\r\n',srv=s); open(b.m+'/RU-ROS-OSM.cgnet','wb').write(O); os.makedirs(b.m+'_backup'); open(b.m+'_backup/RU-ROS-OSM.cgnet','wb').write(REAL); s.log.clear(); b.run('/auto'); chk('полная взята из резерва без скачивания','качаю с' not in b.log() and 'нашлась в резерве' in b.log() and open(b.m+'/RU-ROS-OSM.cgnet','rb').read()==n,b.log()[-900:]); chk('в резерве прежняя',open(b.m+'_backup/RU-ROS-OSM.cgnet','rb').read()==O)
if case('прежние версии'):                # удаление резервных карт
    I='version=28\r\ncountries=RU\r\ncamurl=-\r\nselected=CAM,\r\n'
    for q,l in(('ru',0),('en',25966),('de',25701)):
        a=App('p_'+q,I,['RU-ROS'],lang=l); b=a.d+'/CityGuide/CGMaps_backup'; a.run(); a.seen('карт: 3'); time.sleep(.3); a.gear(); a.shot('p0'+q); a.item(S_BAK); chk('удалять нечего: экран не открывается',not a.vis(GO)); a.gear()
        os.makedirs(b,exist_ok=True); W_={'RU-ROS-OSM.cgnet':3000000,'RU-MOS-OSM.cgnet':5<<20,'CZ-PL-OSM.cgnet':70000,'своя карта.cgnet':9,'SpeedCam.bkm':50,'RU-MOS-OSM.cgnet.part':60}; [open(b+'/'+f,'wb').write(b'x'*n) for f,n in W_.items()]
        a.gear(); a.shot('p1'+q); a.item(S_BAK); chk('экран удаления',a.vis(GO) and a.vis(BACK) and not a.vis(FILTER) and a.btn(GO)=={'ru':'Удалить','en':'Delete','de':'Löschen'}[q],a.btn(GO)); a.shot('p2'+q); a.click(100,200); chk('касание списка ничего не удаляет',len(os.listdir(b))==6)
        a.cmd(BACK); chk('«Отмена»: назад в настройки, всё цело',not a.vis(GO) and a.vis(BACK) and len(os.listdir(b))==6); a.item(S_BAK); a.mark(); a.cmd(GO); chk('удалены только карты',sorted(os.listdir(b))==['RU-MOS-OSM.cgnet.part','SpeedCam.bkm'],os.listdir(b)); chk('установленная карта цела',os.listdir(a.m)==['RU-ROS-OSM.cgnet']); chk('в журнале',a.log()[a.pos:].count('прежняя версия удалена')==4); a.shot('p3'+q); a.cmd(BACK); chk('список на месте',a.btn(GO) in('Скачать','Download','Laden')); a.close()
    a=App('p_x',I,['RU-ROS']); b=a.d+'/CityGuide/CGMaps_backup'; os.makedirs(b); [open(b+'/Q%02d-OSM.cgnet'%i,'wb').write(b'x') for i in range(30)]; f=open(b+'/Q05-OSM.cgnet','rb'); a.run(); a.seen('карт: 3'); time.sleep(.3); a.gear(); a.item(S_BAK); a.cmd(DOWN); a.cmd(DOWN); a.shot('p4'); a.cmd(GO); chk('занятый файл: честно',os.listdir(b)==['Q05-OSM.cgnet'],os.listdir(b)); a.shot('p5'); f.close(); a.item(S_BAK); a.cmd(GO); chk('повтор убрал и его',not os.listdir(b)); a.close()
    s=Srv(); s.slow=.4; a=App('p_y','version=28\r\ncountries=CZ\r\ncamurl=-\r\nselected=CZ-PL,\r\n',srv=s); b=a.d+'/CityGuide/CGMaps_backup'; os.makedirs(b); open(b+'/RU-ROS-OSM.cgnet','wb').write(b'x'); a.run(); a.seen('(CZ)'); time.sleep(.4); a.cmd(GO); time.sleep(.2); a.gear(); a.item(S_BAK); chk('во время скачивания не открывается','Обновлено карт' not in a.log() and not a.vis(GO) and os.path.exists(b+'/RU-ROS-OSM.cgnet')); a.close()
if case('обновление'):                    # программа обновляет сама себя: новая версия - та же сборка с другой меткой
    E=open(exe,'rb').read(); own=re.search(rb'CGMU-BUILD=(\d+);',E)[1]; N=E.replace(b'CGMU-BUILD='+own+b';',b'CGMU-BUILD=99999;')+b'\0'*64; assert N!=E
    NT=''.join('%s%d=%s\n'%(l,b,t) for l,q in(('ru',('Новое','Длинная строка, которая не помещается в ширину экрана магнитолы и должна перенестись на вторую','Среднее','СТАРОЕ')),('en',('New one','A long line that does not fit the width of the head unit screen and must wrap to the second line','Middle','OLD')),('de',('Neu','Eine lange Zeile, die nicht in die Breite des Bildschirms passt und umbrochen werden muss','Mitte','ALT'))) for b,t in zip((99999,99999,30000,20000),q)); man=lambda ver='9.99.99',b=99999,e=N,key=KEY,nt=NT: release.manifest(key,ver,b,e,nt); LU='latest/download/update.txt'; DU='download/v9.99.99/CGMapUpdater.exe'
    def pub(s,m,e=N): s.gh.clear(); s.gh.update({LU:'http://127.0.0.1:%d/gh/asset?%s'%(s.port,'x'*900),'asset?'+'x'*900:m,DU:e})      # с перенаправлением на длинный адрес, как на GitHub
    I='version=28\r\ncountries=RU\r\ncamurl=-\r\nselected=CAM,\r\n'; bar=lambda a:(a.click(520,65,.3),a.cmd(GO)); cur=lambda a:open(a.d+'/CGMapUpdater.exe','rb').read(); junk=lambda a:[f for f in os.listdir(a.d) if f.endswith(('.new','.upd.exe'))]
    s=Srv(); a=App('g0',I,srv=s); a.run(); chk('выпуска нет: молча',a.seen('проверить не удалось') and a.btn(GO)=='Скачать',a.log()[-400:]); a.gear(); a.shot('g0'); a.gear(); a.mark(); s.log.clear(); a.cmd(RELOAD); a.seen('Начать'); time.sleep(.5); chk('само второй раз не проверяет',not [x for x in s.log if 'GH' in x],s.log)
    pub(s,man()); a.gear(); a.mark(); a.item(S_VER); chk('проверка из настроек',a.seen('есть новая')); time.sleep(.3); a.shot('g1'); a.gear(); a.shot('g2'); s.log.clear(); a.click(520,65,.3); chk('сначала «Что нового», само не ставится',a.btn(GO)=='Обновить' and a.btn(BACK)=='Позже' and a.vis(BACK) and a.vis(GO) and not a.vis(FILTER) and not s.log,(a.btn(GO),s.log)); a.shot('g5'); a.click(100,200); a.cmd(BACK); chk('«Позже»: назад к списку',a.btn(GO)=='Скачать' and a.vis(FILTER) and not a.vis(BACK) and 'CAM' in a.sel()); a.gear(); a.item(S_VER); chk('из настроек - туда же',a.btn(GO)=='Обновить'); a.cmd(BACK); a.mark(); old=a.p; s.gh['slow']=.15; bar(a); time.sleep(.35); a.shot('g3')
    chk('помощник подменил программу',a.seen('установлена',15),a.log()[a.pos:]); chk('старый процесс закрылся',waitfor(lambda:old.poll() is not None)); chk('новая запущена и работает',a.seen('---- запуск',8) and waitfor(a.w) and a.seen('Начать',10),a.log()[a.pos:]); chk('файл новый',cur(a)==N); chk('настройки прежние',a.ini()['countries']=='RU'); chk('мусор убран',waitfor(lambda:not junk(a),12),junk(a)); chk('повторно не предлагает','у нас' in a.log()[a.pos:] and '(99999)' in a.log()[a.pos:] and 'есть новая' not in a.log()[a.pos:],a.log()[a.pos:]); a.shot('g4'); u.PostMessageW(a.w(),0x10,0,0); waitfor(lambda:not a.w()); time.sleep(.4)
    def no(n,m,e,word,first=False):
        s=Srv(); pub(s,m,e); a=App(n,I,srv=s); a.run(); chk(n+': '+word,a.seen('не принят' if first else 'есть новая',10),a.log()[-300:])
        if not first: a.mark(); bar(a); chk('  отказ',a.seen('Обновить загрузчик не удалось',20),a.log()[a.pos:]); time.sleep(.3); a.shot('g_'+n)
        chk('  прежняя цела и работает',cur(a)==E and a.p.poll() is None and not junk(a),junk(a)); a.close()
    no('чужая подпись',man(key=77),N,'не принято',True); no('правленое описание',man().replace(b'build=99999',b'build=99998'),N,'не принято',True); no('подмена программы',man(),N[:-1]+b'!','описание верное'); no('короткий файл',man(),N[:-500],'описание верное')
    s=Srv(); pub(s,man(b=int(own))); a=App('g8',I,srv=s); a.run(); chk('та же сборка: не предлагает',a.seen('обновление программы: в выпуске') and 'есть новая' not in a.log()); a.close()
    for q,l in(('de',25701),('en',25966)): s=Srv(); pub(s,man()); a=App('g_'+q,I,lang=l,srv=s); a.run(); a.seen('есть новая'); time.sleep(.4); a.shot('g_'+q); a.click(520,65,.3); a.shot('g5_'+q); a.close()
    s=Srv(); pub(s,man(nt=''.join('ru%d=Изменение номер %d, строка подлиннее, чтобы занять место\n'%(90000-i//3,i) for i in range(24)))); a=App('g12',I,srv=s); a.run(); a.seen('есть новая'); time.sleep(.3); a.click(520,65,.3); a.shot('g6'); a.cmd(DOWN); a.cmd(DOWN); a.shot('g7'); a.close()
    s=Srv(); pub(s,man(nt='')); a=App('g13',I,srv=s); a.run(); a.seen('есть новая'); time.sleep(.3); a.click(520,65,.3); a.shot('g8'); a.close()
    s=Srv(); pub(s,man()); s.gh['delay']=3; a=App('g9',I,srv=s); a.run(); chk('список готов',a.seen('Начать')); time.sleep(.4); chk('пока проверяет, кнопка «Скачать» свободна',a.btn(GO)=='Скачать',a.btn(GO)); a.mark(); t=time.time(); a.cmd(GO); chk('«Скачать» не ждёт проверки',a.seen('Карты актуальны',2.5) or a.seen('«Скачать»: оптимизация',.1),a.log()[a.pos:]); a.seen('Камеры не обнов',5); a.close()
    s=Srv(); pub(s,man()); s.gh['slow']=1; a=App('g10',I,srv=s); a.run(); a.seen('есть новая'); time.sleep(.3); bar(a); time.sleep(.8); a.mark(); a.cmd(GO); chk('«Стоп» посреди обновления',a.seen('Остановлено',5)); time.sleep(.3); chk('прежняя цела',cur(a)==E and not junk(a)); a.close()
    s=Srv(); pub(s,man()); a=App('g11',I,srv=s); a.run('/auto'); chk('в режиме /auto не проверяет',not [x for x in s.log if 'GH' in x],s.log)
print('ИТОГ','ok' if not bad else 'ОШИБКИ: %s'%bad,'за %.0f с'%(time.time()-T0)); sys.stdout.flush(); os._exit(1 if bad else 0)
