# -*- coding: utf-8 -*-
"""Проверка PE-файла для WinCE: заголовок, секции, импорт."""
import struct, sys
b = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', b, 0x3c)[0]
m, ns, _, _, _, osz, ch = struct.unpack_from('<HHIIIHH', b, pe + 4)
o = pe + 24
ep, = struct.unpack_from('<I', b, o + 16); ib, = struct.unpack_from('<I', b, o + 28)
sub, = struct.unpack_from('<H', b, o + 68); isz, hsz = struct.unpack_from('<II', b, o + 56)
print('machine %#x sections %d chars %#x entry %#x imagebase %#x subsystem %d sizeofimage %#x' % (m, ns, ch, ep, ib, sub, isz))
S = []
for i in range(ns):
    p = o + osz + 40 * i
    n = b[p:p + 8].rstrip(b'\0').decode(); vs, va, rs, ro = struct.unpack_from('<4I', b, p + 8); fl, = struct.unpack_from('<I', b, p + 36)
    S.append((va, vs, ro, rs)); print('  %-7s va %#07x vsize %#07x raw %#07x@%#07x flags %#x' % (n, va, vs, rs, ro, fl))
def off(rva):
    for va, vs, ro, rs in S:
        if va <= rva < va + rs: return rva - va + ro
    raise ValueError('RVA %#x вне файла' % rva)
ia, isz2 = struct.unpack_from('<II', b, o + 96 + 8)
p = off(ia); tot = 0
while True:
    ilt, _, _, nm, iat = struct.unpack_from('<5I', b, p); p += 20
    if not nm: break
    dll = b[off(nm):b.index(b'\0', off(nm))].decode(); names = []; q = off(ilt); q2 = off(iat)
    while True:
        e, = struct.unpack_from('<I', b, q); e2, = struct.unpack_from('<I', b, q2); q += 4; q2 += 4
        if not e: break
        assert e == e2, 'IAT != ILT'
        names.append(b[off(e) + 2:b.index(b'\0', off(e) + 2)].decode())
    tot += len(names); print('  %s: %d функций, напр. %s' % (dll, len(names), ', '.join(names[:5])))
assert off(ep - 0) >= 0
print('OK, всего импортов', tot)
