# -*- coding: utf-8 -*-
"""Выпуск загрузчика: подписанное описание для обновления с GitHub и архив для людей.
   python -X utf8 native/release.py key      один раз: завести ключ подписи (открытая часть - src/updkey.h)
   python -X utf8 native/release.py          собрать файлы выпуска в ../публикация/выпуск/<версия>
Закрытый ключ лежит ВНЕ проекта: %USERPROFILE%/.cgmapupdater/signing.key. Без него установленные загрузчики не примут
обновление, а с ним кто угодно может выпустить своё. На GitHub его не выкладывать."""
import hashlib, hmac, os, re, secrets, sys, zipfile
H = os.path.dirname(os.path.abspath(__file__)); R = os.path.dirname(H); KEY = os.path.join(os.path.expanduser('~'), '.cgmapupdater', 'signing.key')
# ---- ECDSA P-256 без сторонних библиотек
P = 2**256 - 2**224 + 2**192 + 2**96 - 1; N = 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551
G = (0x6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296, 0x4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5)
def add(a, b):
    if a is None or b is None: return a or b
    if a[0] == b[0]:
        if (a[1] + b[1]) % P == 0: return None
        l = (3 * a[0] * a[0] - 3) * pow(2 * a[1], -1, P) % P
    else: l = (b[1] - a[1]) * pow(b[0] - a[0], -1, P) % P
    x = (l * l - a[0] - b[0]) % P; return x, (l * (a[0] - x) - a[1]) % P
def mul(k, p):
    r = None
    while k: r = add(r, p) if k & 1 else r; p = add(p, p); k >>= 1
    return r
def pub(d): x, y = mul(d, G); return b'\4' + x.to_bytes(32, 'big') + y.to_bytes(32, 'big')
def sign(d, m):
    h = hashlib.sha256(m).digest(); e = int.from_bytes(h, 'big')
    while 1:                                    # k - случайное, замешанное с ключом и текстом
        k = int.from_bytes(hmac.new(d.to_bytes(32, 'big') + secrets.token_bytes(32), h, hashlib.sha256).digest(), 'big')
        if not 0 < k < N: continue
        r = mul(k, G)[0] % N; s = pow(k, -1, N) * (e + r * d) % N
        if r and s: return r.to_bytes(32, 'big') + s.to_bytes(32, 'big')
def verify(q, m, sg):
    r, s = int.from_bytes(sg[:32], 'big'), int.from_bytes(sg[32:], 'big'); w = pow(s, -1, N); e = int.from_bytes(hashlib.sha256(m).digest(), 'big')
    return add(mul(e * w % N, G), mul(r * w % N, (int.from_bytes(q[1:33], 'big'), int.from_bytes(q[33:], 'big'))))[0] % N == r
NEWS = os.path.join(R, 'публикация', 'что нового.txt')
def news():                                     # [(версия, сборка, {'ru':[...],'en':[...],'de':[...]})], новые сверху
    o = []
    for l in open(NEWS, encoding='utf-8').read().split('\n'):
        l = l.strip()
        if not l or l[0] == '#': continue
        if re.fullmatch(r'\d+(\.\d+){1,2}', l): q = [int(x) for x in l.split('.')] + [0]; o.append((l, q[0] * 10000 + q[1] * 100 + q[2], {'ru': [], 'en': [], 'de': []}))
        else: k, t = l.split(':', 1); o[-1][2][k].append(t.strip())
    for v, b, t in o: assert len(t['ru']) == len(t['en']) == len(t['de']) > 0, 'что нового, %s: в трёх языках разное число строк' % v
    assert [b for _, b, _ in o] == sorted({b for _, b, _ in o}, reverse=True), 'что нового: версии не по порядку'; return o
def plain(t):                                   # инструкция .md -> простой текст для архива
    t = re.sub(r'(?m)^\[(?:English version|Русская версия)\].*\n\n', '', t)
    t = re.sub(r'\[([^\]]+)\]\((https?:[^)]+)\)', lambda m: m[1] if m[1] in m[2] else '%s (%s)' % (m[1], m[2]), t)
    t = re.sub(r'\[([^\]]+)\]\((manual\.\w\w\.md)[^)]*\)', r'\1 (https://github.com/rybych2/CGMapUpdater/blob/main/docs/\2)', t)
    t = re.sub(r'(?m)^\|[-|]+\|\n', '', t); t = re.sub(r'(?m)^\| (.*?) \| (.*?) \|$', r'  \1: \2', t)
    t = re.sub(r'(?m)^# (.*)$', lambda m: m[1].upper() + '\n' + '=' * len(m[1]), t); t = re.sub(r'(?m)^## (.*)$', lambda m: '\n' + m[1] + '\n' + '-' * len(m[1]), t)
    return t.replace('**', '').replace('`', '').rstrip() + '\n\n© 2026 Alexander Rybalkin\n'
def notes(o, room):                             # строки ruСБОРКА=текст; старые версии отбрасываются, если не помещаются
    s = ''
    for v, b, t in o:
        x = ''.join('%s%d=%s\n' % (k, b, l) for k in ('ru', 'en', 'de') for l in t[k])
        if len((s + x).encode()) > room: break
        s += x
    return s
def manifest(d, ver, build, exe, txt=''):
    t = 'CGMapUpdater\nversion=%s\nbuild=%d\nsize=%d\nsha256=%s\n' % (ver, build, len(exe), hashlib.sha256(exe).hexdigest()) + txt
    assert len(t.encode()) < 3900; s = sign(d, t.encode()); assert verify(pub(d), t.encode(), s); return (t + 'sig=' + s.hex() + '\n').encode()
def version():
    s = open(os.path.join(H, 'src', 'plat.h'), encoding='utf-8').read(); v = re.search(r'APP_VER L"([\d.]+)"', s)[1]; b = int(re.search(r'APP_BUILD (\d+)', s)[1])
    q = [int(x) for x in v.split('.')] + [0, 0]; assert b == q[0] * 10000 + q[1] * 100 + q[2], 'APP_BUILD не соответствует APP_VER'; return v, b
def setup_version(): return re.search(r'SETUP_VER L"([\d.]+)"', open(os.path.join(H, 'src', 'setup.c'), encoding='utf-8').read())[1]
if __name__ == '__main__':
    if sys.argv[1:] == ['key']:
        if os.path.exists(KEY): sys.exit('ключ уже есть: ' + KEY)
        d = secrets.randbelow(N - 1) + 1; os.makedirs(os.path.dirname(KEY), exist_ok=True); open(KEY, 'x').write('%064x\n' % d); q = pub(d)
        open(os.path.join(H, 'src', 'updkey.h'), 'w', newline='\n').write('/* открытый ключ подписи обновлений (P-256); закрытый - только у автора, см. release.py */\n' + ''.join('    ' + ' '.join('0x%02x,' % c for c in q[i:i + 13]) + '\n' for i in range(0, 65, 13)))
        print('ключ создан:', KEY); sys.exit()
    d = int(open(KEY).read(), 16); v, b = version(); rel = setup_version()     # выпуск называется по установщику; загрузчик может остаться прежним
    assert [int(x) for x in rel.split('.')] >= [int(x) for x in v.split('.')], 'SETUP_VER в setup.c меньше версии загрузчика'; D = os.path.join(R, 'публикация', 'выпуск', rel); K = os.path.join(R, 'установка с карты')
    assert bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]{2})', open(os.path.join(H, 'src', 'updkey.h')).read())) == pub(d), 'ключ не тот, что в src/updkey.h'
    exe = open(os.path.join(R, 'bin', 'CGMapUpdater.exe'), 'rb').read()
    assert b'CGMU-BUILD=%d;' % b in exe and v.encode('utf-16le') in exe, 'bin/CGMapUpdater.exe - другой версии: сначала собрать'
    assert exe == open(os.path.join(K, 'UPDATE', 'CGMapUpdater.exe'), 'rb').read(), 'в комплекте для SD-карты другой загрузчик: запустить mksetup.py'
    o = news(); assert o[0][0] == rel, 'что нового.txt: нет описания версии ' + rel
    os.makedirs(D, exist_ok=True)
    if rel == v: upd = manifest(d, v, b, exe, notes(o, 3600))
    else:                                       # загрузчик не менялся: файлы обновления - те же, что в его выпуске, никому ничего не предложится
        old = os.path.join(R, 'публикация', 'выпуск', v); upd = open(os.path.join(old, 'update.txt'), 'rb').read()
        assert exe == open(os.path.join(old, 'CGMapUpdater.exe'), 'rb').read(), 'загрузчик %s отличается от выпущенного: поднять APP_VER' % v
    open(os.path.join(D, 'update.txt'), 'wb').write(upd)
    U = 'https://github.com/rybych2/CGMapUpdater/blob/main/docs/'
    open(os.path.join(D, 'описание.md'), 'w', encoding='utf-8', newline='\n').write(
        '**Что нового**\n\n' + ''.join('- %s\n' % l for l in o[0][2]['ru']) + '\n**Установка:** скачайте `CGMapUpdater-' + rel + '.zip` и следуйте [инструкции](' + U + 'installation.ru.md). Файлы `CGMapUpdater.exe` и `update.txt` нужны для автоматического обновления, вручную их качать не надо.\n\n---\n\n'
        '**What is new**\n\n' + ''.join('- %s\n' % l for l in o[0][2]['en']) + '\n**Installation:** download `CGMapUpdater-' + rel + '.zip` and follow the [guide](' + U + 'installation.en.md). `CGMapUpdater.exe` and `update.txt` are used for automatic updates, you do not need to download them.\n')
    for f, l in (('README.txt', 'ru'), ('README.en.txt', 'en')): open(os.path.join(K, f), 'wb').write(b'\xff\xfe' + plain(open(os.path.join(R, 'публикация', 'docs', 'installation.%s.md' % l), encoding='utf-8').read()).replace('\n', '\r\n').encode('utf-16le'))
    open(os.path.join(D, 'CGMapUpdater.exe'), 'wb').write(exe)
    rd = lambda *p: open(os.path.join(R, *p), encoding='utf-8').read()
    lic = '\ufeffCGMapUpdater\n\n' + rd('..', 'github-загрузчик', 'LICENSE') + '\n\n' + rd('..', 'github-загрузчик', 'THIRD-PARTY.md').replace('```\n', '')
    with zipfile.ZipFile(os.path.join(D, 'CGMapUpdater-%s.zip' % rel), 'w', zipfile.ZIP_DEFLATED) as z:
        for n in ('UPDATE/Updater.exe', 'UPDATE/CGMapUpdater.exe', 'README.txt', 'README.en.txt'): z.write(os.path.join(K, n), n)
        z.writestr('LICENSE.txt', lic.replace('\n', '\r\n').encode('utf-8'))
    print('готово:', os.path.normpath(D), {f: os.path.getsize(os.path.join(D, f)) for f in sorted(os.listdir(D))})
