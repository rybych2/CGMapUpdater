# -*- coding: utf-8 -*-
"""Убирает повторы внутри карт СитиГида (*.cgnet), чтобы карта занимала меньше памяти.

   python cgnet_compact.py карта.cgnet [ещё карты или папки] [-o папка] [--force]

Одинаковые описания объектов (цвет, класс дороги, скорость и так далее) хранятся один раз,
полные копии зданий убираются. Форма объектов, дороги, маршруты, поиск и названия не меняются.
Исходный файл не изменяется: результат пишется в папку «без повторов» рядом с ним."""
import argparse, collections, multiprocessing as mp, os, struct, sys, zlib

OUT_DIR = 'без повторов'
ROADS = ('InfRouter.dcm', 'SubRouter.dcm')
LAYERS = (1, 2, 8000, 24000, 31999)      # площади, здания, линии, подписи, номера домов
BUILDINGS = 2
DAMAGED = 'раздел не распаковывается'
HEAD = 0x198                             # длина заголовка раздела SMCB
# места заголовка SMCB, где лежат пары «смещение, количество»
PAIRS = (0x90, 0x98, 0xa0, 0xa8, 0xb0, 0xb8, 0xc0, 0xc8, 0xd0, 0xd8, 0xe0, 0xe8, 0x138, 0x178, 0x180, 0x188, 0x190)
# вид поля описания -> длина данных
FIELD = {1: 4, 2: 4, 3: 8, 4: 3, 10: 4, 11: 2, 12: 2, 13: 1, 14: 1}


class BadMap(Exception):
    pass


def pair(u, p):
    return struct.unpack_from('<II', u, p)


def align4(x):
    return (x + 3) & ~3


# ---------- файл карты ----------
class Map:
    def __init__(self, path):
        with open(path, 'rb') as f:
            b = self.b = f.read()
        if len(b) < 136 or b[:4] != b'PMGC':
            raise BadMap('это не карта СитиГида (.cgnet) или файл повреждён')
        try:
            h = struct.unpack_from('<34I', b, 0)
            self.dir, count, self.names, self.data = h[10], h[11], h[14], h[23]
            layers = [struct.unpack_from('<iIII4IHH', b, h[8] + 36 * i) for i in range(h[9])]
            self.rec = [struct.unpack_from('<15I', b, self.dir + 60 * i) for i in range(count)]
            self.kind = {}
            for l in layers:
                if l[2] in LAYERS:
                    self.kind.update({i: l[2] for i in range(l[8], l[8] + l[9])})
            for i, r in enumerate(self.rec):
                if r[12] and (r[11] < self.data or r[11] + r[12] > len(b)):
                    raise BadMap('файл повреждён или скачан не полностью')
                if r[12] and self.name(r) in ROADS:
                    self.kind[i] = 'дороги'
        except (struct.error, ValueError, IndexError):
            raise BadMap('файл повреждён или устроен иначе')

    def name(self, r):
        if r[0] == 0xffffffff:
            return ''
        p = self.names + r[0]
        return self.b[p:self.b.index(b'\0', p)].decode('cp1251', 'replace')

    def raw(self, i):
        r = self.rec[i]
        return self.b[r[11]:r[11] + r[12]]


def unpack(d):
    total = struct.unpack_from('<I', d, 4)[0]
    p, out, z = 12, [], zlib.decompressobj()
    while p < len(d):
        if d[p:p + 4] != b'GCPZ':
            raise ValueError('нарушен порядок кусков')
        size, packed = struct.unpack_from('<II', d, p + 4)
        o = z.decompress(d[p + 12:p + 12 + packed])
        if len(o) != size:
            raise ValueError('кусок распаковался не полностью')
        out.append(o)
        p += 12 + packed
    r = b''.join(out)
    if len(r) != total:
        raise ValueError('раздел распаковался не полностью')
    return r


def pack(r, block=500000):
    z = zlib.compressobj(9)
    out = [b'GCPZ' + struct.pack('<II', len(r), 65539)]
    n = max(1, (len(r) + block - 1) // block)
    for i in range(n):
        x = r[i * block:(i + 1) * block]
        c = z.compress(x) + z.flush(zlib.Z_FINISH if i == n - 1 else zlib.Z_SYNC_FLUSH)
        out.append(b'GCPZ' + struct.pack('<II', len(x), len(c)) + c)
    return b''.join(out)


# ---------- раздел с объектами ----------
class Section:
    """objects: (тип, число, место формы, место описания)"""
    def __init__(self, u):
        if u[:4] != b'SMCB' or pair(u, 0x90)[0] != HEAD:
            raise ValueError('незнакомое устройство раздела')
        self.u = u
        n = self.n = pair(u, 0x90)[1]
        self.o1, self.l1 = pair(u, 0xb8)
        self.o2, self.l2 = pair(u, 0xc0)
        self.shapes = u[self.o1:self.o1 + self.l1]
        self.attrs = u[self.o2:self.o2 + self.l2]
        P = [u[HEAD + k * n:HEAD + k * n + n] for k in range(9)]
        C = [a | b << 8 for a, b in zip(P[1], P[2])]
        A = [a | b << 8 | c << 16 for a, b, c in zip(*P[3:6])]
        B = [a | b << 8 | c << 16 for a, b, c in zip(*P[6:9])]
        self.objects = list(zip(P[0], C, A, B))
        a = sorted({o[2] for o in self.objects if o[0]})
        self.next = dict(zip(a, a[1:] + [self.l1]))

    def shape(self, o):
        return self.shapes[o[2]:self.next[o[2]]]

    def attr(self, o):
        return self.attrs[o[3]:o[3] + attr_len(self.attrs, o[3])]


def attr_len(a, p):
    """длина описания: код 2 байта, число полей, поля (код 2 байта, вид 1 байт, данные)"""
    q = p + 3
    for _ in range(a[p + 2]):
        t = a[q + 2]
        q += 3
        if t in FIELD:
            q += FIELD[t]
        elif t == 6:
            q += 2 + 2 * (a[q] | a[q + 1] << 8)
        elif t == 15:
            q = a.index(0, q) + 1
        else:
            raise ValueError('незнакомый вид поля %d' % t)
    if q > len(a):
        raise ValueError('описание выходит за край раздела')
    return q - p


def planes(values, count):
    return b''.join(bytes(v >> k & 255 for v in values) for k in range(0, 8 * count, 8))


def drop_copies(u):
    """убирает здания, у которых и форма, и описание совпадают с уже встреченным"""
    if pair(u, 0xb0)[1]:
        return u, 0   # карты с готовыми треугольниками: у каждого здания своё место в их списке
    s = Section(u)
    seen, keep = set(), []
    for o in s.objects:
        if o[0]:
            k = (o[0], o[1], s.shape(o), s.attr(o))
            if k not in seen:
                seen.add(k)
                keep.append(o)
    live = sum(1 for o in s.objects if o[0])
    if len(keep) == live:
        return u, 0
    ends = sorted({o[3] for o in s.objects if o[0]})
    after = dict(zip(ends, ends[1:] + [s.l2]))
    shapes, attrs = bytearray(), bytearray(s.attrs[:ends[0]])
    T, C, A, B = [0], [0], [0], [0]
    for o in keep:
        T.append(o[0]); C.append(o[1]); A.append(len(shapes)); B.append(len(attrs))
        shapes += s.shape(o)
        attrs += s.attrs[o[3]:after[o[3]]]
    n = len(T)
    n1 = align4(HEAD + 9 * n)
    n2 = align4(n1 + len(shapes))
    new_tail, tail = align4(n2 + len(attrs)), align4(s.o2 + s.l2)
    h = bytearray(u[:HEAD])
    for p in PAIRS:
        v, c = pair(u, p)
        if p == 0x90:
            c = n
        elif v == 0:
            continue
        elif p == 0xc0:
            v, c = n2, len(attrs)
        elif v == s.o1:
            v, c = n1, len(shapes) if p == 0xb8 else c
        elif v >= tail:
            v += new_tail - tail
        else:
            raise ValueError('незнакомый блок 0x%x' % p)
        struct.pack_into('<II', h, p, v, c)
    body = bytes(T) + planes(C, 2) + planes(A, 3) + planes(B, 3)
    r = (bytes(h) + body.ljust(n1 - HEAD, b'\0') + bytes(shapes).ljust(n2 - n1, b'\0')
         + bytes(attrs).ljust(new_tail - n2, b'\0') + u[tail:])
    return r, live - len(keep)


def share_attrs(u):
    """хранит одинаковые описания один раз"""
    s = Section(u)
    n, tail = s.n, align4(s.o2 + s.l2)
    live = [o[3] for o in s.objects if o[0]]
    if not live:
        return u
    first = min(live)
    out, pool, B = bytearray(s.attrs[:first]), {}, [0] * n
    for i, o in enumerate(s.objects):
        if not o[0] and o[3] <= first:
            B[i] = o[3]
            continue
        a = s.attr(o)
        if a not in pool:
            pool[a] = len(out)
            out += a
        B[i] = pool[a]
    new_tail = align4(s.o2 + len(out))
    h = bytearray(u[:HEAD])
    for p in PAIRS:
        v, c = pair(u, p)
        if p == 0xc0:
            c = len(out)
        elif v >= tail:
            v += new_tail - tail
        elif v > s.o2:
            raise ValueError('незнакомый блок 0x%x' % p)
        struct.pack_into('<II', h, p, v, c)
    b = HEAD + 6 * n
    return (bytes(h) + u[HEAD:b] + planes(B, 3) + u[b + 3 * n:s.o2]
            + bytes(out).ljust(new_tail - s.o2, b'\0') + u[tail:])


def check(u, r):
    """сверяет переписанный раздел с исходным: те же объекты, формы, описания и остальные блоки"""
    s, z = Section(u), Section(r)
    a = [(o[0], o[1], s.shape(o), s.attr(o)) for o in s.objects if o[0]]
    b = [(o[0], o[1], z.shape(o), z.attr(o)) for o in z.objects if o[0]]
    if a != b and (len(b) >= len(a) or list(dict.fromkeys(a)) != b):
        raise ValueError('после обработки объекты не совпали')
    if s.n == z.n:
        for x, y in zip(s.objects, z.objects):
            if not x[0] and x[3] != y[3] and s.attr(x) != z.attr(y):
                raise ValueError('после обработки не совпали пустые объекты')
    if u[align4(s.o2 + s.l2):] != r[align4(z.o2 + z.l2):]:
        raise ValueError('после обработки не совпал конец раздела')
    if pair(u, 0xb0)[1]:
        p, q = pair(u, 0xb0)[0], pair(r, 0xb0)[0]
        if u[p:s.o1] != r[q:z.o1]:
            raise ValueError('после обработки не совпали треугольники')


def work(job):
    """один раздел -> новые данные, размер в памяти до и после, убрано копий, ошибка"""
    kind, d = job
    if d[:4] != b'GCPZ':
        return None, len(d), len(d), 0, ''
    size = struct.unpack_from('<I', d, 4)[0]
    try:
        u = unpack(d)
    except (ValueError, struct.error, zlib.error):
        return None, size, size, 0, DAMAGED
    if kind is None:
        return None, size, size, 0, ''
    try:
        r, copies = drop_copies(u) if kind == BUILDINGS else (u, 0)
        r = share_attrs(r)
        if r == u:
            return None, size, size, 0, ''
        check(u, r)
        return pack(r), size, len(r), copies, ''
    except Exception as e:      # раздел остаётся как был
        return None, size, size, 0, '%s: %s' % (type(e).__name__, e)


# ---------- карта целиком ----------
def convert(src, dst, pool):
    m = Map(src)
    ids = [i for i, r in enumerate(m.rec) if r[12]]
    ids.sort(key=lambda i: -m.rec[i][12])
    head, errors, before, after, copies, changed, new = bytearray(m.b[:m.data]), [], 0, 0, 0, 0, {}
    jobs = ((m.kind.get(i), m.raw(i)) for i in ids)
    for k, (i, (d, a, b, c, e)) in enumerate(zip(ids, pool.imap(work, jobs, 1)), 1):
        new[i] = d
        before += a; after += b; copies += c; changed += d is not None
        if e == DAMAGED:
            raise BadMap('файл повреждён, скачайте карту ещё раз (раздел %s)' % (m.name(m.rec[i]) or i))
        if e:
            errors.append('%s: %s' % (m.name(m.rec[i]), e))
        if sys.stdout.isatty() and (k % 25 == 0 or k == len(ids)):
            print('\r  готово %d%%' % (100 * k // len(ids)), end='', flush=True)
    if sys.stdout.isatty():
        print('\r' + ' ' * 20 + '\r', end='')
    if errors and len(errors) == sum(1 for i in ids if i in m.kind):
        raise BadMap('карта другого вида, эта программа её не обрабатывает')
    for e in errors[:5]:
        print('  раздел оставлен без изменений:', e)
    if len(errors) > 5:
        print('  и ещё таких разделов:', len(errors) - 5)
    if not changed:
        print('  повторов не найдено, новый файл не нужен')
        return
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    part, pos = dst + '.part', m.data
    try:
        with open(part, 'wb') as f:
            f.write(head)
            for i in sorted(ids, key=lambda i: m.rec[i][11]):
                d = new[i] if new[i] is not None else m.raw(i)
                struct.pack_into('<II', head, m.dir + 60 * i + 44, pos, len(d))
                f.write(d)
                pos += len(d)
            f.seek(0)
            f.write(head)
        os.replace(part, dst)
    except BaseException:
        if os.path.exists(part):
            os.remove(part)
        raise
    mb = lambda x: ('%.1f' % (x / 1e6)).replace('.', ',')
    print('  в памяти: %s -> %s МБ (меньше на %d%%)' % (mb(before), mb(after), round(100 - 100 * after / before)))
    print('  файл:     %s -> %s МБ' % (mb(len(m.b)), mb(pos)))
    if copies:
        print('  убрано копий зданий:', copies)
    print('  сохранено:', dst)


def main():
    for s in (sys.stdout, sys.stderr):
        if s and hasattr(s, 'reconfigure'):
            s.reconfigure(errors='replace')
    ap = argparse.ArgumentParser(description='Убирает повторы внутри карт СитиГида (*.cgnet). Исходные файлы не меняются.')
    ap.add_argument('paths', nargs='+', metavar='карта', help='файл .cgnet или папка с картами')
    ap.add_argument('-o', '--out', metavar='папка', help='куда сохранить; без этого ключа - папка «%s» рядом с картой' % OUT_DIR)
    ap.add_argument('--force', action='store_true', help='заменить готовый файл, если он уже есть')
    a = ap.parse_args()
    files, bad = [], 0
    for p in a.paths:
        p = os.path.abspath(p)
        if os.path.isdir(p):
            f = sorted(os.path.join(p, x) for x in os.listdir(p) if x.lower().endswith('.cgnet'))
            if not f:
                print('В папке нет карт .cgnet:', p); bad += 1
            files += f
        else:
            files.append(p)
    with mp.Pool(max(1, min(6, (os.cpu_count() or 2) - 1))) as pool:
        for src in files:
            print(os.path.basename(src))
            dst = os.path.join(os.path.abspath(a.out) if a.out else os.path.join(os.path.dirname(src), OUT_DIR), os.path.basename(src))
            try:
                if not os.path.isfile(src):
                    raise BadMap('файл не найден: ' + src)
                if os.path.normcase(os.path.realpath(src)) == os.path.normcase(os.path.realpath(dst)):
                    raise BadMap('папка для результата совпадает с папкой исходной карты, выберите другую')
                if os.path.exists(dst) and not a.force:
                    raise BadMap('готовый файл уже есть, удалите его или добавьте ключ --force: ' + dst)
                convert(src, dst, pool)
            except BadMap as e:
                print('  пропущено:', e); bad += 1
            except (OSError, MemoryError) as e:
                print('  ошибка:', e or 'не хватило памяти'); bad += 1
    return 1 if bad else 0


if __name__ == '__main__':
    mp.freeze_support()
    sys.exit(main())
