# -*- coding: utf-8 -*-
"""Сборка нативных программ для WinCE (ARM) и для ПК (проверка).

  python build.py ce  <имя> <файлы.c ...>   -> ../bin/<имя>.exe   (WinCE, ARMv4T, импорт из COREDLL/WS2 по имени)
  python build.py pc  <имя> <файлы.c ...>   -> pc/<имя>.exe       (Windows x64, для проверки на ПК)

Цепочка для WinCE: clang (armv4t-none-eabi, ELF) -> ld.lld (скрипт компоновки) -> elf2pe (этот файл).
"""
import os, struct, subprocess, sys, glob, re, res

HERE = os.path.dirname(os.path.abspath(__file__))
LLVM = os.path.join(HERE, 'tools', 'llvm', 'bin')
BEAR = os.path.join(HERE, 'tools', 'bearssl-0.6')
OUT_CE = os.path.join(HERE, '..', 'bin')
OUT_PC = os.path.join(HERE, 'pc')
OBJ = os.path.join(HERE, 'obj')
BASE = 0x10000

BEAR_DEFS = ['-DBR_USE_URANDOM=0', '-DBR_USE_WIN32_RAND=0', '-DBR_USE_UNIX_TIME=0',
             '-DBR_USE_WIN32_TIME=0', '-DBR_ARMEL_CORTEXM_GCC=0']

def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode != 0:
        sys.stderr.write(' '.join(cmd)[:600] + '\n' + r.stdout + r.stderr)
        sys.exit(1)
    if r.stderr.strip():
        sys.stderr.write(r.stderr)
    return r.stdout

def bear_sources():
    return sorted(glob.glob(os.path.join(BEAR, 'src', '**', '*.c'), recursive=True))

# ---------------------------------------------------------------- импорт
def read_imports():
    """imports.txt: строки 'DLL имя'. Имена сверяются со списками экспорта CeGCC (defs/*.def)."""
    exports = {}
    for dll, f in (('COREDLL.dll', 'coredll.def'), ('WS2.dll', 'ws2.def')):
        names = set()
        for l in open(os.path.join(HERE, 'defs', f), encoding='latin-1'):
            l = l.strip()
            if l and not l.startswith(';') and l not in ('EXPORTS',) and not l.startswith('LIBRARY'):
                names.add(l.split()[0])
        exports[dll] = names
    imp = {}
    for l in open(os.path.join(HERE, 'imports.txt'), encoding='utf-8'):
        l = l.split('#')[0].strip()
        if not l: continue
        dll, name = l.split()
        if name not in exports[dll]:
            sys.exit('нет такого экспорта в %s: %s' % (dll, name))
        imp.setdefault(dll, []).append(name)
    return imp

def gen_import_stubs(imp, path):
    s = ['    .syntax unified', '    .arm']
    for dll, names in imp.items():
        for n in names:
            s += ['    .section .text.imp.%s,"ax",%%progbits' % n, '    .global %s' % n, '    .type %s, %%function' % n,
                  '%s:' % n, '    ldr ip, .Lp_%s' % n, '    ldr pc, [ip]', '.Lp_%s: .word __imp_%s' % (n, n)]
    s.append('    .section .idata,"aw",%progbits')
    s.append('    .balign 4')
    for k, (dll, names) in enumerate(imp.items()):
        s += ['    .global __iat_%d' % k, '__iat_%d:' % k]
        for n in names:
            s += ['    .global __imp_%s' % n, '__imp_%s: .word 0' % n]
        s.append('    .word 0')
    open(path, 'w').write('\n'.join(s) + '\n')

LINK_LD = """
ENTRY(CeEntry)
SECTIONS {
  . = 0x11000;
  .text : { *(.text.entry) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.*) }
  .data : { *(.data .data.*) }
  .idata : { KEEP(*(.idata)) }
  . = ALIGN(0x1000);
  __bss_start = .;
  .bss : { *(.bss .bss.*) *(COMMON) }
  . = ALIGN(0x1000);
  __bss_end = .;
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.ARM.attributes) *(.comment) *(.note*) }
}
"""

# ---------------------------------------------------------------- ELF -> PE
def elf_read(path):
    b = open(path, 'rb').read()
    assert b[:4] == b'\x7fELF' and b[4] == 1 and b[5] == 1, 'ожидался ELF32 LE'
    e_type, e_machine, _, e_entry, e_phoff, e_shoff, _, _, phentsize, phnum, shentsize, shnum, shstrndx = struct.unpack_from('<HHIIIIIHHHHHH', b, 16)
    assert e_machine == 40, 'не ARM'
    segs = []
    for i in range(phnum):
        p_type, off, vaddr, _, filesz, memsz, flags, _ = struct.unpack_from('<8I', b, e_phoff + i * phentsize)
        if p_type == 1 and vaddr >= BASE + 0x1000: segs.append((vaddr, b[off:off + filesz], memsz))   # сегмент с ELF-заголовками пропускаем
    secs = [struct.unpack_from('<10I', b, e_shoff + i * shentsize) for i in range(shnum)]
    syms = {}
    for s in secs:
        if s[1] == 2:  # SYMTAB
            strtab = secs[s[6]]
            for k in range(s[5] // 16):
                nm, val, size, info, other, shndx = struct.unpack_from('<IIIBBH', b, s[4] + 16 * k)
                o = strtab[4] + nm
                name = b[o:b.index(b'\0', o)].decode()
                if name: syms[name] = val
        if s[1] == 9 or s[1] == 4:
            sys.exit('в ELF остались релокации: нужна статическая компоновка')
    return e_entry, segs, syms

def elf2pe(elf, out, imp, stack=0x40000):
    entry, segs, syms = elf_read(elf)
    lo = min(v for v, _, _ in segs)
    assert lo == BASE + 0x1000
    init_end = max(v + len(d) for v, d, _ in segs)
    bss0, bss1 = syms['__bss_start'], syms['__bss_end']
    assert init_end <= bss0 and bss0 % 0x1000 == 0 and bss1 % 0x1000 == 0
    img = bytearray(init_end - lo)
    for v, d, m in segs:
        if v < bss0: img[v - lo:v - lo + len(d)] = d
    # таблицы импорта - отдельная секция после .bss
    idata_va = bss1
    blob = bytearray(); fix = []
    def put(data, align=4):
        while len(blob) % align: blob.append(0)
        o = len(blob); blob.extend(data); return idata_va + o
    desc_va = put(b'\0' * (20 * (len(imp) + 1)))
    for k, (dll, names) in enumerate(imp.items()):
        iat = syms['__iat_%d' % k]
        ilt = put(b'\0' * (4 * (len(names) + 1)))
        name_va = put(dll.encode() + b'\0')
        for j, n in enumerate(names):
            hn = put(struct.pack('<H', 0) + n.encode() + b'\0', 2)
            assert syms['__imp_' + n] == iat + 4 * j
            struct.pack_into('<I', img, iat + 4 * j - lo, hn - BASE)          # IAT (перезапишет загрузчик)
            struct.pack_into('<I', blob, ilt - idata_va + 4 * j, hn - BASE)   # ILT
        struct.pack_into('<5I', blob, desc_va - idata_va + 20 * k, ilt - BASE, 0, 0, name_va - BASE, iat - BASE)
    iat_lo = syms['__iat_0']
    iat_hi = max(syms['__imp_' + n] for names in imp.values() for n in names) + 8
    FA, SA = 0x200, 0x1000
    al = lambda x, a: (x + a - 1) // a * a
    sections = [  # имя, VA, данные, виртуальный размер, флаги
        (b'.text', lo, bytes(img), bss0 - lo, 0xE0000060),
        (b'.bss', bss0, b'', bss1 - bss0, 0xC0000080),
        (b'.idata', idata_va, bytes(blob), al(len(blob), SA), 0xC0000040),
    ]
    sections = [s for s in sections if s[3] > 0]
    hdr_size = 0x400
    raw = []; fp = hdr_size; sh = b''
    for name, va, data, vs, fl in sections:
        rs = al(len(data), FA)
        sh += struct.pack('<8sIIIIIIHHI', name, vs, va - BASE, rs, fp if rs else 0, 0, 0, 0, 0, fl)
        raw.append(data.ljust(rs, b'\0')); fp += rs
    size_img = al(sections[-1][1] + sections[-1][3] - BASE, SA)
    code_size = al(len(img), FA)
    dirs = [(0, 0)] * 16
    dirs[1] = (desc_va - BASE, 20 * (len(imp) + 1))
    dirs[12] = (iat_lo - BASE, iat_hi - iat_lo)
    dos = bytearray(0x40); dos[0:2] = b'MZ'; struct.pack_into('<I', dos, 0x3C, 0x40)
    fh = struct.pack('<4sHHIIIHH', b'PE\0\0', 0x1C0, len(sections), 0, 0, 0, 0xE0, 0x0103)
    oh = struct.pack('<HBBIIIIIIIIIHHHHHHIIIIHHIIIIII', 0x10B, 9, 0, code_size, 0, 0, entry - BASE, 0x1000, 0x1000,
                     BASE, SA, FA, 4, 20, 0, 0, 4, 20, 0, size_img, hdr_size, 0, 9, 0,
                     stack, 0x1000, 0x100000, 0x1000, 0, 16)
    oh += b''.join(struct.pack('<II', *d) for d in dirs)
    h = (bytes(dos) + fh + oh + sh).ljust(hdr_size, b'\0')
    open(out, 'wb').write(h + b''.join(raw))
    return len(h) + sum(map(len, raw))

# ---------------------------------------------------------------- сборка
CE_FLAGS = ['--target=armv4t-none-eabi', '-marm', '-mfloat-abi=soft', '-Os', '-ffreestanding', '-fshort-wchar',
            '-fno-common', '-ffunction-sections', '-fdata-sections', '-fno-unwind-tables',
            '-fno-asynchronous-unwind-tables', '-fno-stack-protector', '-finput-charset=UTF-8',
            '-Wall', '-Wno-unused-function', '-DCGCE=1', '-I' + os.path.join(HERE, 'include')]

def compile_ce(src, tag):
    os.makedirs(OBJ, exist_ok=True)
    o = os.path.join(OBJ, tag + '_' + os.path.basename(src) + '.o')
    if os.path.exists(o) and os.path.getmtime(o) > os.path.getmtime(src) and 'bearssl' in src:
        return o
    extra = BEAR_DEFS + ['-I' + os.path.join(BEAR, 'inc'), '-I' + os.path.join(BEAR, 'src')]
    if 'bearssl' in src: extra += ['-Wno-everything']
    run([os.path.join(LLVM, 'clang.exe')] + CE_FLAGS + extra + ['-c', src, '-o', o])
    return o

EXE_INFO = {'CGMapUpdater': ('plat.h', 'APP_VER', 'CGMapUpdater', 'Загрузчик карт СитиГида', True),
            'CGSetup': ('setup.c', 'SETUP_VER', 'Updater', 'Установщик загрузчика карт СитиГида', False)}
def build_ce(name, srcs, use_bear):
    imp = read_imports()
    os.makedirs(OBJ, exist_ok=True)
    stubs = os.path.join(OBJ, 'imports.S'); gen_import_stubs(imp, stubs)
    ld = os.path.join(OBJ, 'link.ld'); open(ld, 'w').write(LINK_LD)
    objs = [compile_ce(s, 'ce') for s in srcs + [os.path.join(HERE, 'src', 'rt.c'), os.path.join(HERE, 'src', 'rt_arm.S'), stubs]]
    if use_bear: objs += [compile_ce(s, 'bear') for s in bear_sources()]
    elf = os.path.join(OBJ, name + '.elf')
    run([os.path.join(LLVM, 'ld.lld.exe'), '-T', ld, '--gc-sections', '-static', '-o', elf] + objs)
    os.makedirs(OUT_CE, exist_ok=True)
    out = os.path.join(OUT_CE, name + '.exe')
    n = elf2pe(elf, out, imp)
    if name in EXE_INFO:                          # значок и сведения о версии в свойствах файла
        f, tag, orig, desc, ic = EXE_INFO[name]
        n = res.add(out, re.search(tag + r' L"([\d.]+)"', open(os.path.join(HERE, 'src', f), encoding='utf-8').read())[1], orig, desc, ic)
    print('WinCE ARM:', os.path.normpath(out), n, 'байт')

def build_pc(name, srcs, use_bear):
    os.makedirs(OUT_PC, exist_ok=True)
    out = os.path.join(OUT_PC, name + '.exe')
    cmd = [os.path.join(LLVM, 'x86_64-w64-mingw32-clang.exe'), '-O2', '-municode', '-mwindows', '-finput-charset=UTF-8',
           '-Wall', '-Wno-unused-function', '-o', out] + srcs
    if use_bear:
        cmd += BEAR_DEFS + ['-I' + os.path.join(BEAR, 'inc'), '-I' + os.path.join(BEAR, 'src')] + bear_sources()
    cmd += ['-lws2_32', '-lgdi32', '-luser32']
    run(cmd)
    print('ПК x64:', os.path.normpath(out))

if __name__ == '__main__':
    mode, name, srcs = sys.argv[1], sys.argv[2], [os.path.abspath(s) for s in sys.argv[3:]]
    use_bear = any('net' in os.path.basename(s) for s in srcs)
    (build_ce if mode == 'ce' else build_pc)(name, srcs, use_bear)
