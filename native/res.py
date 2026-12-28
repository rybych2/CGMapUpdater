# -*- coding: utf-8 -*-
"""Ресурсы готового exe: значок и сведения о версии. Добавляет последней секцию .rsrc.
   Значок рисуется здесь же (нужен Pillow; без него exe собирается без значка). python res.py значок.png - посмотреть"""
import re, struct, sys
al = lambda x, a: (x + a - 1) // a * a
def draw(n):                                      # синяя плитка, белая метка карты, в ней стрелка «скачать»
    from PIL import Image, ImageDraw
    i = Image.new('RGBA', (1024, 1024)); d = ImageDraw.Draw(i); big = n > 16; m = 24 if big else 0
    d.rounded_rectangle((m, m, 1023 - m, 1023 - m), 190, (22, 104, 186, 255))
    cx, cy, r = 512, 410, 300 if big else 330; w = (255, 255, 255, 255); g = (0, 140, 60, 255)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), w); d.polygon([(cx - r * .86, cy + r * .51), (cx + r * .86, cy + r * .51), (cx, 950)], w)
    t = 62 if big else 80; h = 190 if big else 200                  # половина толщины стрелки, половина высоты
    d.rectangle((cx - t, cy - h, cx + t, cy + 30), g); d.polygon([(cx - h, cy + 10), (cx + h, cy + 10), (cx, cy + h + 20)], g)
    return i.resize((n, n), Image.LANCZOS)
def dib(i, bits):                                 # RGBA -> BITMAPINFOHEADER, палитра, точки снизу вверх, маска прозрачности
    n = i.width; px = i.load(); hole = lambda x, y: px[x, y][3] < 128; mask = b''; up = range(n - 1, -1, -1)
    for y in up:
        r = bytearray(al(n, 32) // 8)
        for x in range(n): r[x >> 3] |= (0x80 >> (x & 7)) if hole(x, y) else 0
        mask += r
    h = struct.pack('<IiiHHIIiiII', 40, n, 2 * n, 1, bits, 0, 0, 0, 0, 0, 0)
    if bits == 32: return h + b''.join(bytes((px[x, y][2], px[x, y][1], px[x, y][0], px[x, y][3])) if px[x, y][3] else bytes(4) for y in up for x in range(n)) + mask
    q = i.convert('RGB').quantize(255, dither=0); p = q.getpalette()[:765]; p += [0] * (765 - len(p)); d = q.load()      # цвет 0 - чёрный под прозрачным местом
    return h + bytes(4) + b''.join(bytes((p[3 * k + 2], p[3 * k + 1], p[3 * k], 0)) for k in range(255)) + b''.join(bytes(0 if hole(x, y) else d[x, y] + 1 for x in range(n)).ljust(al(n, 4), b'\0') for y in up) + mask
def icon():                                       # RT_ICON и RT_GROUP_ICON
    I = [(n, b, dib(draw(n), b)) for b in (8, 32) for n in (48, 32, 16)]
    return [(3, [(k + 1, d) for k, (_, _, d) in enumerate(I)]), (14, [(101, struct.pack('<3H', 0, 1, len(I)) + b''.join(struct.pack('<4B2HIH', n, n, 0, 0, 1, b, len(d), k + 1) for k, (n, b, d) in enumerate(I)))])]
def version(ver, name, desc):                     # VS_VERSIONINFO: то, что видно в свойствах файла
    def node(key, val=b'', kids=(), text=0):
        h = (key + '\0').encode('utf-16le'); b = h.ljust(al(6 + len(h), 4) - 6, b'\0') + val
        for k in kids: b = b.ljust(al(6 + len(b), 4) - 6, b'\0') + k
        return struct.pack('<3H', 6 + len(b), len(val) // 2 if text else len(val), text) + b
    q = ([int(x) for x in ver.split('.')] + [0] * 4)[:4]; n = (q[0] << 16 | q[1], q[2] << 16 | q[3])
    s = [('FileDescription', desc), ('FileVersion', ver), ('InternalName', name), ('LegalCopyright', '© 2026 Alexander Rybalkin'), ('OriginalFilename', name + '.exe'), ('ProductName', 'CGMapUpdater'), ('ProductVersion', ver)]
    f = struct.pack('<13I', 0xFEEF04BD, 0x10000, *n, *n, 0x3F, 0, 4, 1, 0, 0, 0)
    st = node('StringFileInfo', kids=[node('041904B0', kids=[node(k, (v + '\0').encode('utf-16le'), text=1) for k, v in s], text=1)], text=1)
    return [(16, [(1, node('VS_VERSION_INFO', f, [st, node('VarFileInfo', kids=[node('Translation', struct.pack('<2H', 0x419, 1200))], text=1)]))])]
def rsrc(T, va):                                  # каталог: тип -> номер -> язык -> данные
    T = sorted(T); L = [x for _, t in T for x in t]; D = lambda n: struct.pack('<IIHHHH', 0, 0, 0, 0, 0, n)
    o1 = 16 + 8 * len(T); o2 = o1 + sum(16 + 8 * len(t) for _, t in T); o3 = o2 + 24 * len(L); p = al(o3 + 16 * len(L), 16)
    a, b, c, e, blob = D(len(T)), b'', b'', b'', b''; j = 0; q = o1
    for t, items in T:
        a += struct.pack('<II', t, q | 1 << 31); q += 16 + 8 * len(items); b += D(len(items))
        for n, d in items:
            b += struct.pack('<II', n, (o2 + 24 * j) | 1 << 31); c += D(1) + struct.pack('<II', 1049, o3 + 16 * j); e += struct.pack('<4I', va + p + len(blob), len(d), 0, 0); blob += d.ljust(al(len(d), 16), b'\0'); j += 1
    return (a + b + c + e).ljust(p, b'\0') + blob
def add(path, ver, name, desc, with_icon):
    T = version(ver, name, desc)
    if with_icon:
        try: T += icon()
        except ImportError: print('Pillow не установлен: exe без значка')
    f = bytearray(open(path, 'rb').read()); pe = struct.unpack_from('<I', f, 60)[0]; k, oh = struct.unpack_from('<H', f, pe + 6)[0], struct.unpack_from('<H', f, pe + 20)[0]; o = pe + 24 + oh + 40 * k
    size, hd = struct.unpack_from('<II', f, pe + 24 + 56); assert struct.unpack_from('<II', f, pe + 24 + 112) == (0, 0), 'ресурсы уже есть'
    assert size % 0x1000 == 0 and len(f) % 0x200 == 0 and o + 40 <= hd and not any(f[o:o + 40]); d = rsrc(T, size); raw = al(len(d), 0x200)
    f[o:o + 40] = struct.pack('<8sIIIIIIHHI', b'.rsrc', len(d), size, raw, len(f), 0, 0, 0, 0, 0x40000040); struct.pack_into('<H', f, pe + 6, k + 1); struct.pack_into('<I', f, pe + 24 + 56, al(size + len(d), 0x1000)); struct.pack_into('<II', f, pe + 24 + 112, size, len(d))
    open(path, 'wb').write(f + d.ljust(raw, b'\0')); return len(f) + raw
if __name__ == '__main__':
    from PIL import Image
    o = Image.new('RGB', (560, 300), (236, 236, 236)); x = 10
    for n in (48, 32, 16):
        i = draw(n); o.paste(i, (x, 10), i); z = i.resize((n * (5 if n == 48 else 4), ) * 2, Image.NEAREST); o.paste(z, (x, 60), z); x += z.width + 20
    o.save(sys.argv[1])
