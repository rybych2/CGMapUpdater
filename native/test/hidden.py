# -*- coding: utf-8 -*-
"""import hidden первой строкой проверки: она перезапускает себя на отдельном невидимом рабочем столе Windows, на экран пользователя ничего не выводится.
   Все её программы собраны в задание: закончилась или убита проверка - закрылись и они. grab(hwnd) - снимок окна без экрана (PrintWindow)."""
import ctypes, os, subprocess, sys
from ctypes import wintypes as W
k = ctypes.WinDLL('kernel32', use_last_error=True); u = ctypes.WinDLL('user32', use_last_error=True); g = ctypes.WinDLL('gdi32')
class SI(ctypes.Structure): _fields_ = [('cb', W.DWORD), ('r', W.LPWSTR), ('desk', W.LPWSTR), ('title', W.LPWSTR)] + [(x, W.DWORD) for x in ('x', 'y', 'w', 'h', 'cw', 'ch', 'fa', 'flags')] + [('show', W.WORD), ('r2', W.WORD), ('r3', W.LPVOID)] + [(x, W.HANDLE) for x in ('i', 'o', 'e')]
class PI(ctypes.Structure): _fields_ = [('p', W.HANDLE), ('t', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]
def desk():                                    # имя рабочего стола этого потока
    u.GetThreadDesktop.restype = W.HANDLE; n = ctypes.create_unicode_buffer(100); u.GetUserObjectInformationW(W.HANDLE(u.GetThreadDesktop(k.GetCurrentThreadId())), 2, n, 200, None); return n.value
def grab(h):
    from PIL import Image
    for f in (u.GetDC, g.CreateCompatibleDC, g.CreateCompatibleBitmap, g.SelectObject): f.restype = W.HANDLE
    r = W.RECT(); u.GetWindowRect(W.HWND(h), ctypes.byref(r)); w, q = r.right - r.left, r.bottom - r.top; d = u.GetDC(None); m = g.CreateCompatibleDC(W.HDC(d)); b = g.CreateCompatibleBitmap(W.HDC(d), w, q); g.SelectObject(W.HDC(m), W.HANDLE(b))
    u.PrintWindow(W.HWND(h), W.HDC(m), 0); hd = (ctypes.c_uint32 * 10)(40, w, ctypes.c_uint32(-q).value, 1 | 32 << 16); a = ctypes.create_string_buffer(w * q * 4); g.GetDIBits(W.HDC(m), W.HANDLE(b), 0, q, a, hd, 0)
    g.DeleteDC(W.HDC(m)); g.DeleteObject(W.HANDLE(b)); u.ReleaseDC(None, W.HDC(d)); return Image.frombuffer('RGB', (w, q), a.raw, 'raw', 'BGRX', 0, 1)
if not desk().startswith('aatest_'):
    os.environ['AASUF'] = str(os.getpid()); os.environ['AAUDP'] = str(20000 + os.getpid() % 10000 * 2)      # у каждой проверки свои имена и порт оболочки: можно запускать одновременно
    name = 'aatest_%d' % os.getpid(); u.CreateDesktopW.restype = W.HANDLE; hd = u.CreateDesktopW(name, None, None, 0, 0x1FF, None)
    if not hd: sys.exit('скрытый рабочий стол не создан, ошибка %d: проверку не запускаю' % ctypes.get_last_error())
    k.CreateJobObjectW.restype = W.HANDLE; job = k.CreateJobObjectW(None, None); L = ctypes.create_string_buffer(144 if ctypes.sizeof(ctypes.c_void_p) == 8 else 112); ctypes.c_uint32.from_buffer(L, 16).value = 0x2000
    if not k.SetInformationJobObject(W.HANDLE(job), 9, L, len(L)): sys.exit('задание не настроено, ошибка %d' % ctypes.get_last_error())
    sys.stdout.flush(); si = SI(cb=ctypes.sizeof(SI), desk='WinSta0\\' + name, flags=0x101, show=1); k.GetStdHandle.restype = W.HANDLE
    for f, n in (('i', -10), ('o', -11), ('e', -12)): h = k.GetStdHandle(n); h and k.SetHandleInformation(W.HANDLE(h), 1, 1); setattr(si, f, h)
    pi = PI(); cmd = ctypes.create_unicode_buffer(subprocess.list2cmdline([sys.executable] + sys.argv))
    if not k.CreateProcessW(None, cmd, None, None, True, 0x08000004, None, None, ctypes.byref(si), ctypes.byref(pi)): sys.exit('проверка не запустилась, ошибка %d' % ctypes.get_last_error())
    k.AssignProcessToJobObject(W.HANDLE(job), W.HANDLE(pi.p)); k.ResumeThread(W.HANDLE(pi.t))
    try:
        while k.WaitForSingleObject(W.HANDLE(pi.p), 200) == 258: pass
    except KeyboardInterrupt: pass
    c = W.DWORD(1); k.GetExitCodeProcess(W.HANDLE(pi.p), ctypes.byref(c)); k.TerminateJobObject(W.HANDLE(job), 1); sys.stdout.flush(); os._exit(c.value if c.value != 259 else 1)
