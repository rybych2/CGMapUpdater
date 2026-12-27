/* WiFiInfo - что за драйвер Wi-Fi в магнитоле и как он настроен. Только чтение: реестр и запросы состояния к драйверу.
   Результат - WiFiInfo.txt рядом с программой (UTF-16 с BOM).
   Пароли, имена сетей, адреса и серийные номера в файл не попадают: см. secret() и show_value(). */
#include "plat.h"

#ifndef CGCE
#include <stdio.h>
typedef LONG (WINAPI *PFN_ENUMV)(HKEY, DWORD, LPWSTR, DWORD *, DWORD *, DWORD *, BYTE *, DWORD *);
#define RD KEY_READ
#else
typedef LONG (*PFN_ENUMV)(HKEY, DWORD, LPWSTR, DWORD *, DWORD *, DWORD *, BYTE *, DWORD *);
typedef BOOL (*PFN_IOCTL)(HANDLE, DWORD, void *, DWORD, void *, DWORD, DWORD *, void *);
typedef BOOL (*PFN_COPY)(LPCWSTR, LPCWSTR, BOOL);
#define RD 0
#ifndef FILE_SHARE_WRITE
#define FILE_SHARE_WRITE 2
#endif
#endif

static HANDLE out; static HKEY root; static PFN_ENUMV enumv; static int nlines;
#define MAXLINES 6000

static void line(const WCHAR *fmt, ...)
{
    static WCHAR w[1400]; DWORD wr; va_list ap;
    if (nlines++ > MAXLINES) return;
    va_start(ap, fmt); wvfmt(w, 1390, fmt, ap); va_end(ap); wcat(w, L"\r\n");
    WriteFile(out, w, (DWORD)wlen(w) * 2, &wr, 0);
}
static WCHAR low(WCHAR c) { return c >= 'A' && c <= 'Z' ? (WCHAR)(c + 32) : c; }
static int has(const WCHAR *s, const WCHAR *what)          /* вхождение без учёта регистра */
{
    int i;
    for (; *s; s++) { i = 0; while (what[i] && low(s[i]) == what[i]) i++;
        if (!what[i]) return 1; }
    return 0;
}
static int any(const WCHAR *s, const WCHAR *const *l) { for (; *l; l++) if (has(s, *l)) return 1; return 0; }

static const WCHAR *const secrets[] = { L"key", L"pass", L"psk", L"pwd", L"phrase", L"wep", L"wpa", L"pin", L"secret", L"ssid", L"profile", L"prefer",
    L"static#", L"activeset", L"network", L"addr", L"mac", L"serial", L"ident", L"user", L"login", L"cert", L"cred", L"gateway", L"dns", L"wins",
    L"server", L"domain", L"host", L"mask", L"lease", L"uuid", L"imei", L"token", 0 };
static const WCHAR *const needles[] = { L"ndcuf", L"ufmp", L"unifi", L"wifi", L"wi-fi", L"wlan", L"csr", L"xbv", 0 };
/* числа прячем только там, где это может быть адрес, пароль или номер: иначе пропадают обычные настройки */
static const WCHAR *const secretnum[] = { L"pass", L"psk", L"addr", L"mac", L"serial", L"gateway", L"uuid", L"imei", L"pincode", 0 };
static int secret(const WCHAR *name) { return any(name, secrets); }
/* похоже на адрес или ключ: 8+ шестнадцатеричных цифр подряд (с : и -) либо a.b.c.d */
static int looks_secret(const WCHAR *s)
{
    int hex = 0, dots = 0, dig = 0;
    for (; ; s++) {
        WCHAR c = low(*s);
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) { if (++hex >= 10) return 1; }
        else if (c != ':' && c != '-') hex = 0;
        if (c >= '0' && c <= '9') dig = 1;
        else if (c == '.' && dig) { dots++; dig = 0; }
        else { if (dots == 3 && dig) return 1; dots = 0; dig = 0; }
        if (!c) return 0;
    }
}

static BYTE vbuf[8196];
static void show_value(const WCHAR *ind, const WCHAR *name, DWORD type, DWORD sz)
{
    const WCHAR *n = name[0] ? name : L"(по умолчанию)"; WCHAR *s = (WCHAR *)vbuf; DWORD v, i;
    vbuf[sz] = vbuf[sz + 1] = vbuf[sz + 2] = 0; if (sz & 1) vbuf[sz - 1] = 0;
    /* Key в Drivers\Active - путь ветки драйвера, а не ключ сети */
    if (type == REG_DWORD ? any(name, secretnum) : secret(name) && !(wicmp(name, L"Key") == 0 && type == REG_SZ && has(s, L"drivers\\"))) { line(L"%s%s = <скрыто>", ind, n); return; }
    if (type == REG_DWORD && sz >= 4) { memcpy(&v, vbuf, 4); line(L"%s%s = %u (0x%x)", ind, n, (unsigned)v, (unsigned)v); return; }
    if (type == REG_SZ || type == 2 || type == REG_MULTI_SZ) {
        if (type == REG_MULTI_SZ) for (i = 0; i + 1 < sz / 2; i++) if (!s[i] && s[i + 1]) s[i] = '|';
        if (looks_secret(s)) line(L"%s%s = <скрыто: похоже на адрес или ключ>", ind, n);
        else line(L"%s%s = «%s»", ind, n, s);
        return;
    }
    line(L"%s%s = <данные, вид %u, %u байт>", ind, n, (unsigned)type, (unsigned)sz);
}

static const WCHAR *indent(int d) { static const WCHAR sp[] = L"                    "; int k = 2 * d + 2; return sp + (20 - (k > 20 ? 20 : k)); }

/* ветка целиком */
static void dump(const WCHAR *path, int depth)
{
    HKEY k; DWORD i, ns, type, sz; WCHAR name[260], sub[520]; LONG e = RegOpenKeyExW(root, path, 0, RD, &k);
    if (e) { if (!depth) line(L"[%s] - нет (ошибка %u)", path, (unsigned)e); return; }
    line(L"%s[%s]", indent(depth - 1), depth ? path_name(path) : path);
    for (i = 0; i < 300 && enumv; i++) {
        ns = 260; sz = sizeof vbuf - 4; name[0] = 0;
        e = enumv(k, i, name, &ns, 0, &type, vbuf, &sz);
        if (e == 234) { line(L"%s<значение %u длиннее 8 КБ, пропущено>", indent(depth), (unsigned)i); continue; }
        if (e) break;
        show_value(indent(depth), name, type, sz);
    }
    for (i = 0; i < 200; i++) {
        ns = 260;
        if (RegEnumKeyExW(k, i, name, &ns, 0, 0, 0, 0)) break;
        if (secret(name) || looks_secret(name)) { line(L"%s[<ветка скрыта>]", indent(depth)); continue; }
        if (depth >= 5 || wlen(path) + ns > 500) { line(L"%s[%s] ...", indent(depth), name); continue; }
        wcpy(sub, path); wcat(sub, L"\\"); wcat(sub, name);
        dump(sub, depth + 1);
    }
    RegCloseKey(k);
}

/* искать ветки, где в имени или в строковом значении упомянут Wi-Fi драйвер; найденную - целиком */
static int nfound;
static void search(const WCHAR *path, int depth)
{
    HKEY k; DWORD i, ns, type, sz; WCHAR name[260], sub[520]; int hit = any(path_name(path), needles);
    if (RegOpenKeyExW(root, path, 0, RD, &k)) return;
    for (i = 0; i < 100 && enumv && !hit; i++) {
        ns = 260; sz = sizeof vbuf - 4;
        if (enumv(k, i, name, &ns, 0, &type, vbuf, &sz)) break;
        vbuf[sz] = vbuf[sz + 1] = vbuf[sz + 2] = 0;
        if ((type == REG_SZ || type == 2 || type == REG_MULTI_SZ) && any((WCHAR *)vbuf, needles)) hit = 1;
    }
    if (hit) { nfound++; dump(path, 0); }
    else if (depth < 6) for (i = 0; i < 400; i++) {
        ns = 260;
        if (RegEnumKeyExW(k, i, name, &ns, 0, 0, 0, 0)) break;
        if (wlen(path) + ns > 500) continue;
        wcpy(sub, path); wcat(sub, L"\\"); wcat(sub, name);
        search(sub, depth + 1);
    }
    RegCloseKey(k);
}
static int get_sz(const WCHAR *path, const WCHAR *name, WCHAR *o, int max)
{
    HKEY k; DWORD type = 0, sz = sizeof vbuf - 4; int ok = 0; o[0] = 0;
    if (RegOpenKeyExW(root, path, 0, RD, &k)) return 0;
    if (RegQueryValueExW(k, name, 0, &type, vbuf, &sz) == 0 && (type == REG_SZ || type == 2 || type == REG_MULTI_SZ)) {
        vbuf[sz] = vbuf[sz + 1] = vbuf[sz + 2] = 0; wfmt(o, max, L"%s", (WCHAR *)vbuf); ok = o[0] != 0;
    }
    RegCloseKey(k); return ok;
}

/* ---- сетевые ветки: у кого есть ImagePath - тот драйвер ---- */
static WCHAR drv[8][80]; static int ndrv;         /* файлы, похожие на драйвер Wi-Fi */
static void add_drv(const WCHAR *f) { int i; f = path_name(f); if (!f[0]) return; for (i = 0; i < ndrv; i++) if (!wicmp(drv[i], f)) return; if (ndrv < 8) wfmt(drv[ndrv++], 80, L"%s", f); }
static void comm(void)
{
    HKEY k; DWORD i, ns; WCHAR name[260], p[320], img[260];
    line(L""); line(L"== Сетевые драйверы (HKLM\\Comm) ==");
    if (RegOpenKeyExW(root, L"Comm", 0, RD, &k)) { line(L"ветки нет"); return; }
    for (i = 0; i < 300; i++) {
        ns = 260;
        if (RegEnumKeyExW(k, i, name, &ns, 0, 0, 0, 0)) break;
        wcpy(p, L"Comm\\"); wcat(p, name);
        if (get_sz(p, L"ImagePath", img, 260)) { line(L"  %s: файл %s", name, img); if (any(name, needles) || any(img, needles)) add_drv(img); }
    }
    RegCloseKey(k);
}

/* ---- файлы: зашит ли драйвер в образ (0x2000 = ROMMODULE, 0x40 = INROM) и открывается ли ---- */
static void files(void)
{
    WIN32_FIND_DATAW fd; HANDLE h, f; WCHAR p[MAX_PATH], d[MAX_PATH]; int n = 0, rom = 0, i, k;
    line(L""); line(L"== Файлы в \\Windows ==");
#ifdef CGCE
    h = FindFirstFileW(L"\\Windows\\*", &fd);
#else
    { WCHAR t[MAX_PATH]; if (!GetEnvironmentVariableW(L"CGTEST_WIN", t, MAX_PATH - 4)) return; wcat(t, L"\\*"); h = FindFirstFileW(t, &fd); }
#endif
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            n++; if (fd.dwFileAttributes & 0x2000) rom++;
            for (k = i = 0; i < ndrv; i++) if (!wicmp(drv[i], fd.cFileName)) k = 1;
            if (!k && !any(fd.cFileName, needles) && !has(fd.cFileName, L"ufmib")) continue;
            wfmt(p, MAX_PATH, L"\\Windows\\%s", fd.cFileName);
#ifndef CGCE
            GetEnvironmentVariableW(L"CGTEST_WIN", p, MAX_PATH - 100); wcat(p, L"\\"); wcat(p, fd.cFileName);
#endif
            f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
            i = f == INVALID_HANDLE_VALUE ? (int)GetLastError() : 0;
            if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
            line(L"  %s: %u байт, атрибуты 0x%x%s, %s (%d)", fd.cFileName, (unsigned)fd.nFileSizeLow, (unsigned)fd.dwFileAttributes,
                 (fd.dwFileAttributes & 0x2000) ? L" - модуль в образе" : L"", i ? L"НЕ открывается" : L"открывается", i);
            if (!i && (has(fd.cFileName, L".dll") || has(fd.cFileName, L".exe"))) {
                path_join(d, g_exedir, L"wifi-"); wcat(d, fd.cFileName);
#ifdef CGCE
                { PFN_COPY cp = (PFN_COPY)GetProcAddressW(GetModuleHandleW(L"coredll.dll"), L"CopyFileW");
                  line(L"    копия рядом с программой: %s", cp && cp(p, d, FALSE) ? L"сделана" : L"не вышла"); }
#else
                line(L"    копия рядом с программой: %s", CopyFileW(p, d, FALSE) ? L"сделана" : L"не вышла");
#endif
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    line(L"  всего файлов %d, из них модулей в образе %d", n, rom);
    for (i = 0; i < ndrv; i++) line(L"  драйвер по реестру: %s", drv[i]);
}

/* ---- запросы к самому драйверу через NDISUIO: только чтение ---- */
#ifdef CGCE
static union { struct { const WCHAR *dev; DWORD oid; BYTE data[512]; } q; DWORD align[132]; } oq;
static HANDLE uio; static PFN_IOCTL ioc; static DWORD oerr;
static int oid(const WCHAR *dev, DWORD id, DWORD want)      /* 1 - ответ в oq.q.data */
{
    DWORD got = 0;
    memset(&oq, 0, sizeof oq); oq.q.dev = dev; oq.q.oid = id;
    if (!ioc(uio, 0x0012C804 /* IOCTL_NDISUIO_QUERY_OID_VALUE */, &oq, 8 + want, &oq, 8 + want, &got, 0)) { oerr = GetLastError(); return 0; }
    oq.q.data[511] = 0; return 1;
}
static void num(const WCHAR *dev, DWORD id, const WCHAR *title)
{
    int v;
    if (oid(dev, id, 4)) { memcpy(&v, oq.q.data, 4); line(L"  %s: %d", title, v); }
    else line(L"  %s: не сообщает (ошибка %u)", title, (unsigned)oerr);
}
static void ask(const WCHAR *dev)
{
    static const WCHAR *const pm[] = { L"выключено (постоянно на связи)", L"максимальное", L"быстрое" };
    DWORD v; int i, r; DWORD c[8];
    line(L""); line(L"== Что сообщает драйвер %s ==", dev);
    if (!ioc || uio == INVALID_HANDLE_VALUE) { line(L"  NDISUIO недоступен"); return; }
    if (oid(dev, 0x0001010D, 256)) line(L"  описание: %a", (char *)oq.q.data); else line(L"  описание: не сообщает (ошибка %u)", (unsigned)oerr);
    if (oid(dev, 0x00010116, 4)) { memcpy(&v, oq.q.data, 4); line(L"  версия драйвера: 0x%x", (unsigned)v); }
    if (oid(dev, 0x0D010216, 4)) { memcpy(&v, oq.q.data, 4); line(L"  энергосбережение: %u - %s", (unsigned)v, v < 3 ? pm[v] : L"неизвестный режим"); }
    else line(L"  энергосбережение: не сообщает (ошибка %u)", (unsigned)oerr);
    num(dev, 0x0D010204, L"вид сети (0 - FH, 1 - 11b, 2 - 5 ГГц, 3 - 2,4 ГГц g/n)");
    if (oid(dev, 0x0D010211, 32)) { memcpy(c, oq.q.data, 32); line(L"  частота: %u кГц, маяк каждые %u", (unsigned)c[3], (unsigned)c[1]); }
    for (i = 0; i < 5; i++) {
        WCHAR a[40], b[40];
        if (oid(dev, 0x0D010206, 4)) { memcpy(&r, oq.q.data, 4); wfmt(a, 40, L"%d дБм", r); } else wfmt(a, 40, L"ошибка %u", (unsigned)oerr);
        if (oid(dev, 0x00010107, 4)) { memcpy(&v, oq.q.data, 4); wfmt(b, 40, L"%u Мбит/с", (unsigned)(v / 10000)); } else wfmt(b, 40, L"ошибка %u", (unsigned)oerr);
        line(L"  замер %d: сигнал %s, скорость связи %s", i + 1, a, b);
        if (i < 4) Sleep(1000);
    }
}
static void adapters(void)
{
    HMODULE m = GetModuleHandleW(L"coredll.dll");
    ioc = (PFN_IOCTL)GetProcAddressW(m, L"DeviceIoControl");
    uio = CreateFileW(L"UIO1:", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    /* NDISUIO привязан не к самому адаптеру, а к фильтру над ним: OriginalUpperBind в Comm\\WFIL\\NDCUFMP2\\Parms */
    ask(L"WFIL\\NDCUFMP2");
    if (uio != INVALID_HANDLE_VALUE) CloseHandle(uio);
}
#endif

static int wi_main(void)
{
    WCHAR p[MAX_PATH], msg[400]; DWORD wr; SYSTEMTIME t;
    GetModuleFileNameW(0, g_exedir, MAX_PATH); path_dir(g_exedir);
    path_join(p, g_exedir, L"WiFiInfo.txt");
    out = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (out == INVALID_HANDLE_VALUE) { MessageBoxW(0, L"Не удалось создать WiFiInfo.txt рядом с программой", L"WiFiInfo", MB_OK); return 1; }
    WriteFile(out, "\xFF\xFE", 2, &wr, 0);
    root = HKEY_LOCAL_MACHINE;
#ifdef CGCE
    enumv = (PFN_ENUMV)GetProcAddressW(GetModuleHandleW(L"coredll.dll"), L"RegEnumValueW");
#else
    enumv = RegEnumValueW;
    { WCHAR hv[MAX_PATH]; LONG (WINAPI *la)(LPCWSTR, HKEY *, REGSAM, DWORD, DWORD) = (void *)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "RegLoadAppKeyW");
      if (GetEnvironmentVariableW(L"CGTEST_HIVE", hv, MAX_PATH) && la) { LONG e = la(hv, &root, KEY_READ, 0, 0); if (e) { line(L"улей: ошибка %u", (unsigned)e); return 2; } } }
#endif
    GetLocalTime(&t);
    line(L"WiFiInfo 1.1, %u.%u.%u %u:%u%u, с включения %u с", t.wDay, t.wMonth, t.wYear, t.wHour, t.wMinute / 10, t.wMinute % 10, (unsigned)(GetTickCount() / 1000));
    line(L"Только чтение. Пароли, имена сетей, адреса и серийные номера заменены на <скрыто>.");
    comm();
    files();
    line(L""); line(L"== Настройки драйвера =="); nfound = 0; search(L"Comm", 0); if (!nfound) line(L"в HKLM\\Comm ничего похожего");
    line(L""); line(L"== Упоминания в HKLM\\Drivers =="); nfound = 0; search(L"Drivers", 0); if (!nfound) line(L"нет");
    line(L""); line(L"== Упоминания в HKLM\\Software =="); nfound = 0; search(L"Software", 0); if (!nfound) line(L"нет");
    line(L""); line(L"== Питание системы =="); dump(L"System\\CurrentControlSet\\Control\\Power", 0);
    line(L""); line(L"== Общие настройки TCP/IP =="); dump(L"Comm\\Tcpip\\Parms", 0);
    CloseHandle(out);                /* если драйвер зависнет на вопросе, всё предыдущее уже на карте */
    out = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (out == INVALID_HANDLE_VALUE) return 3;
    SetFilePointer(out, 0, 0, FILE_END);
#ifdef CGCE
    adapters();
#endif
    line(L""); line(L"== Конец ==");
    CloseHandle(out);
#ifndef CGCE
    if (GetEnvironmentVariableW(L"CGTEST_HIVE", msg, 10)) return 0;
#endif
    wfmt(msg, 400, L"Готово. Файл:\n%s", p);
    MessageBoxW(0, msg, L"WiFiInfo", MB_OK);
    return 0;
}

#ifdef CGCE
__attribute__((section(".text.entry"))) int CeEntry(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) { (void)inst; (void)prev; (void)cmd; (void)show; return wi_main(); }
#else
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) { (void)inst; (void)prev; (void)cmd; (void)show; return wi_main(); }
#endif
