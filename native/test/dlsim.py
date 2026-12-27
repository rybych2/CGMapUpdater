# поддельный Яндекс.Диск со сбоями. dlsim.py <CGMapUpdater.exe для ПК> <рабочая папка> [случаи]; все случаи идут параллельно
import sys; import hidden      # окна - только на скрытом рабочем столе
import http.server,threading,socket,struct,sys,os,json,hashlib,random,subprocess,time,shutil
exe,base=sys.argv[1:3]
DATA=random.Random(5).randbytes(3_000_000); MD5=hashlib.md5(DATA).hexdigest(); N=len(DATA)
def run(case,out):
    st={'n':0,'log':[],'down':0}; t0=time.time()
    class H(http.server.BaseHTTPRequestHandler):
        protocol_version='HTTP/1.1'
        def log_message(s,*a): pass
        def rst(s): s.wfile.flush(); s.connection.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack('hh',1,0)); s.connection.close(); s.close_connection=True
        def do_GET(s):
            if s.path.startswith('/api'):
                b=json.dumps({'_embedded':{'items':[{'name':'RU-TST-OSM.cgnet','type':'file','size':N,'md5':'0'*32 if case=='md5bad' else MD5,'modified':'2026-11-20T08:00:00+00:00','file':'http://127.0.0.1:%d/f'%port}]}}).encode()
                s.send_response(200); s.send_header('Content-Length',str(len(b))); s.end_headers(); s.wfile.write(b); return
            rg=s.headers.get('Range'); st['n']+=1; n=st['n']; st['log'].append((round(time.time()-t0,1),rg)); a=int(rg[6:-1]) if rg else 0
            if case=='http500': s.send_response(500); s.send_header('Content-Length','0'); s.end_headers(); return
            if rg and (case=='r416' or a>=N): s.send_response(416); s.send_header('Content-Range','bytes */%d'%N); s.send_header('Content-Length','0'); s.end_headers(); return
            if rg and case=='norange': a=0; rg=None
            if case=='wrong' and rg: a+=100
            s.send_response(206 if rg else 200)
            if rg: s.send_header('Content-Range','bytes %d-%d/%d'%(a,N-1,N))
            s.send_header('Content-Length',str(N-a)); s.end_headers()
            brk={'stall':1,'watchdog':1,'reset':3,'r416':1,'norange':1,'wrong':1,'offline':1,'pause':1}.get(case,0)
            if n<=brk:
                s.wfile.write(DATA[a:a+900_000]); s.wfile.flush()
                if case in('stall','watchdog'): time.sleep(45); return
                if case=='pause': time.sleep(4.5); s.wfile.write(DATA[a+900_000:]); return      # короткая пауза - то же соединение
                time.sleep(.3)
                if case=='offline': st['down']=time.time()+20
                s.rst(); return
            s.wfile.write(DATA[a:])
    class S(http.server.ThreadingHTTPServer):
        daemon_threads=True
        def handle_error(s,*a): pass
        def verify_request(s,r,a): return time.time()>st['down']      # «нет сети»: соединение сразу рвётся
    srv=S(('127.0.0.1',0),H); port=srv.server_address[1]; threading.Thread(target=srv.serve_forever,daemon=True).start()
    d=os.path.join(base,case); shutil.rmtree(d,ignore_errors=True); os.makedirs(d+'/maps'); shutil.copy(exe,d+'/CGMapUpdater.exe')
    open(d+'/CGMapUpdater.ini','w',encoding='utf-16',newline='').write('version=25\r\nmapsdir=%s\\maps\r\nnavigator=-\r\ncamurl=-\r\nlite=0\r\nselected=RU-TST\r\n'%os.path.abspath(d))
    env=dict(os.environ,CGTEST_API='http://127.0.0.1:%d/api?k='%port)
    if case=='watchdog': env['CGTEST_WAIT']='1000'
    p=subprocess.Popen([d+'/CGMapUpdater.exe','/auto'],cwd=d,env=env)
    try: p.wait(75)
    except subprocess.TimeoutExpired: p.kill()
    f=d+'/maps/RU-TST-OSM.cgnet'; good=os.path.exists(f) and hashlib.md5(open(f,'rb').read()).hexdigest()==MD5
    want=case not in('md5bad','http500'); L=st['log']
    exp={'ok':1,'pause':1,'stall':2,'watchdog':2,'reset':4,'norange':2,'md5bad':3,'http500':6,'r416':3,'wrong':3}.get(case)
    ok=good==want and p.returncode==0 and (exp is None or len(L)==exp)
    if case in('stall','watchdog','reset','offline'): ok=ok and all(r=='bytes=%d-'%(900_000*min(i,3)) for i,(_,r) in enumerate(L) if i)
    out[case]=(ok,round(time.time()-t0,1),'файл цел' if good else 'файла нет',L)
cases=sys.argv[3:] or ['ok','pause','stall','watchdog','reset','r416','norange','wrong','offline','md5bad','http500']; out={}
T=[threading.Thread(target=run,args=(c,out)) for c in cases]; [t.start() for t in T]; [t.join() for t in T]
for c in cases: print('ok    ' if out.get(c,(0,))[0] else 'ОШИБКА',c,*out.get(c,('не дошёл',))[1:])
sys.exit(0 if all(out.get(c,(0,))[0] for c in cases) else 1)
