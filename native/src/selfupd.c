/* Обновление загрузчика с GitHub (Releases репозитория rybych2/CGMapUpdater).
   В выпуске лежат CGMapUpdater.exe и update.txt - версия, размер и SHA-256 программы с подписью ECDSA P-256.
   Сертификаты сайтов мы не проверяем (net.c), поэтому решает только подпись: её открытый ключ ниже, закрытый есть
   только у автора. Без верной подписи ничего не ставится и не запускается, и более старая версия - тоже.
   Свой exe заменить нельзя, пока он работает. Порядок: скачать в CGMapUpdater.exe.new, проверить, сделать копию
   CGMapUpdater.upd.exe и запустить её с /swap; мы выходим, помощник ставит .new на место и запускает новую версию.
   Имя .new - то же, что у установщика: если питание пропало посреди подмены, он её доделает (recover в setup.c). */
#include "plat.h"
#include "bearssl.h"
#include "selfupd.h"

#define UPD_BASE "https://github.com/rybych2/CGMapUpdater/releases"
#define EXE L"CGMapUpdater.exe"
#define EXE_NEW L"CGMapUpdater.exe.new"
#define EXE_HLP L"CGMapUpdater.upd.exe"
#define UPD_MAX (8u * 1024 * 1024)

/* метка сборки: по ней установщик с SD-карты видит, какая версия стоит (build_of в setup.c) */
#define STR2(x) #x
#define STR(x) STR2(x)
const volatile char g_buildmark[] = "CGMU-BUILD=" STR(APP_BUILD) ";";

static const unsigned char g_pub[65] = {
#include "updkey.h"
};

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int unhex(const char *s, unsigned char *out, int n)
{
    int i;
    for (i = 0; i < n; i++) { int a = hexv(s[2 * i]), b = a < 0 ? -1 : hexv(s[2 * i + 1]); if (b < 0) return 0; out[i] = (unsigned char)(a << 4 | b); }
    return 1;
}
static unsigned own_build(void)
{
    unsigned v = 0; int i;
    for (i = 11; g_buildmark[i] >= '0' && g_buildmark[i] <= '9'; i++) v = v * 10 + (unsigned)(g_buildmark[i] - '0');
    return v;
}
static const char *base_url(void)
{
#ifndef CGCE
    if (getenv("CGTEST_UPD")) return getenv("CGTEST_UPD");      /* только сборка для ПК: поддельный GitHub, native/test/ctysim.py */
#endif
    return UPD_BASE;
}
static int sig_ok(const char *t, int n, const char *sighex)
{
    unsigned char key[65], sig[64], h[32]; br_sha256_context c; br_ec_public_key pk;
    memcpy(key, g_pub, 65);
#ifndef CGCE
    if (getenv("CGTEST_KEY") && !unhex(getenv("CGTEST_KEY"), key, 65)) return 0;
#endif
    if (!unhex(sighex, sig, 64)) return 0;
    br_sha256_init(&c); br_sha256_update(&c, t, (size_t)n); br_sha256_out(&c, h);
    pk.curve = BR_EC_secp256r1; pk.q = key; pk.qlen = 65;
    return br_ecdsa_vrfy_raw_get_default()(br_ec_get_default(), h, 32, &pk, sig, 64) == 1;
}
/* значение строки «имя=…» внутри первых n байт */
static int field(const char *t, int n, const char *name, char *out, int max)
{
    int i, k, l = (int)strlen(name);
    for (i = 0; i + l < n; i++) if ((!i || t[i - 1] == '\n') && !strncmp(t + i, name, (size_t)l)) {
        for (k = 0, i += l; i < n && t[i] != '\n' && t[i] != '\r'; i++) { if (k == max - 1) return 0; out[k++] = t[i]; }
        out[k] = 0; return k;
    }
    return 0;
}
static int num(const char *s, unsigned *v) { *v = 0; if (!*s) return 0; for (; *s; s++) { if (*s < '0' || *s > '9' || *v > 100000000u) return 0; *v = *v * 10 + (unsigned)(*s - '0'); } return 1; }

int upd_check(UpdInfo *u, WCHAR *err, int max)
{
    char url[400], b[24]; const char *s; char *t; int n = 0, i, r = -1;
    memset(u, 0, sizeof *u);
    afmt(url, sizeof url, "%s/latest/download/update.txt", base_url());
    t = http_get_all(url, &n, err, max);
    if (!t) { logw(L"обновление программы: проверить не удалось: %s", err); return -1; }
    s = strstr(t, "\nsig=");
    if (n < 4096 && s && !strncmp(t, "CGMapUpdater\n", 13) && sig_ok(t, (int)(s + 1 - t), s + 5)) {
        n = (int)(s + 1 - t);
        if (field(t, n, "version=", u->ver, sizeof u->ver) && field(t, n, "build=", b, sizeof b) && num(b, &u->build)
            && field(t, n, "size=", b, sizeof b) && num(b, &u->size) && u->size && u->size <= UPD_MAX && field(t, n, "sha256=", u->sha, sizeof u->sha) == 64) {
            memcpy(u->notes, t, (size_t)n); u->notes[n] = 0;
            for (r = 1, i = 0; u->ver[i]; i++) if (u->ver[i] != '.' && (u->ver[i] < '0' || u->ver[i] > '9')) r = -1;      /* пойдёт в адрес */
        }
    }
    free(t);
    if (r < 0) { wcpy(err, T(L"подпись обновления неверна", L"the update signature is wrong", L"Signatur der Aktualisierung ist falsch")); logw(L"обновление программы: update.txt не принят (подпись или формат)"); return -1; }
    r = u->build > own_build();
    logw(L"обновление программы: в выпуске %a (сборка %u), у нас %s (%u)%s", u->ver, u->build, APP_VER, own_build(), r ? L" - есть новая" : L"");
    return r;
}

/* строки «ru20902=текст»: язык, сборка, одно изменение */
const char *upd_note(const char *p, unsigned *build, WCHAR *out, int max)
{
    static const char lg[] = "ruende"; char b[600]; int k;
    while (*p) {
        const char *s = p; unsigned v = 0;
        while (*p && *p != '\n') p++;
        if (*p) p++;
        if (s[0] != lg[2 * g_lang] || s[1] != lg[2 * g_lang + 1]) continue;
        for (s += 2; *s >= '0' && *s <= '9' && v < 100000000u; s++) v = v * 10 + (unsigned)(*s - '0');
        if (*s != '=' || v <= own_build()) continue;
        for (s++, k = 0; *s && *s != '\n' && *s != '\r' && k < (int)sizeof b - 1; ) b[k++] = *s++;
        b[k] = 0; utf82w(out, b, max); *build = v;
        return p;
    }
    return 0;
}

static void flush(HANDLE h)         /* на диск, а не в кэш: сразу после подмены могут выключить зажигание */
{
    typedef BOOL (WINAPI *Fl)(HANDLE); Fl f;
#ifdef CGCE
    f = (Fl)GetProcAddressW(GetModuleHandleW(L"coredll.dll"), L"FlushFileBuffers");
#else
    f = FlushFileBuffers;
#endif
    if (f) f(h);
}
/* размер и SHA-256 файла те, что в подписанном описании; copy - заодно переписать его туда */
static int file_ok(const WCHAR *p, const UpdInfo *u, const WCHAR *copy)
{
    static unsigned char b[16384]; unsigned char want[32], h[32]; br_sha256_context c; DWORD k, w; unsigned n = 0; int ok = 1;
    HANDLE o = INVALID_HANDLE_VALUE, f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (copy && (o = CreateFileW(copy, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0)) == INVALID_HANDLE_VALUE) { CloseHandle(f); return 0; }
    br_sha256_init(&c);
    for (;;) {
        if (!ReadFile(f, b, sizeof b, &k, 0)) { ok = 0; break; }
        if (!k) break;
        n += k; br_sha256_update(&c, b, k);
        if (copy && (!WriteFile(o, b, k, &w, 0) || w != k)) { ok = 0; break; }
    }
    CloseHandle(f); if (copy) { flush(o); CloseHandle(o); }
    br_sha256_out(&c, h);
    return ok && n == u->size && unhex(u->sha, want, 32) && !memcmp(h, want, 32);
}

int upd_fetch(const UpdInfo *u, volatile int *stop, void (*prog)(unsigned, unsigned), WCHAR *err, int max)
{
    static unsigned char buf[16384]; WCHAR part[MAX_PATH], hlp[MAX_PATH]; char url[400]; int att, k;
    path_join(part, g_exedir, EXE_NEW); path_join(hlp, g_exedir, EXE_HLP);
    afmt(url, sizeof url, "%s/download/v%s/CGMapUpdater.exe", base_url(), u->ver);
    for (att = 1; att <= 3 && !*stop; att++) {
        HttpResp r; HANDLE f; DWORD w; unsigned have = 0; int bad = 0;
        if (att > 1) Sleep(1500);
        if (http_open(url, 0, &r, err, max)) { logw(L"обновление программы: попытка %d: %s", att, err); continue; }
        f = CreateFileW(part, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (f == INVALID_HANDLE_VALUE) { http_close(); wfmt(err, max, T(L"не создать файл (ошибка %u)", L"cannot create the file (error %u)", L"Datei lässt sich nicht anlegen (Fehler %u)"), (unsigned)GetLastError()); return -1; }
        while (!*stop && (k = http_read(&r, buf, sizeof buf)) != 0) {
            if (k < 0) { wfmt(err, max, T(L"обрыв связи (%s)", L"connection lost (%s)", L"Verbindung abgebrochen (%s)"), net_io_note()); bad = 1; break; }
            if (have + (unsigned)k > u->size) { bad = 2; break; }
            if (!WriteFile(f, buf, (DWORD)k, &w, 0) || w != (DWORD)k) { wcpy(err, T(L"ошибка записи (мало места?)", L"write error (disk full?)", L"Schreibfehler (Speicher voll?)")); bad = 3; break; }
            have += (unsigned)k; prog(have, u->size);
        }
        http_close(); flush(f); CloseHandle(f);
        if (*stop) break;
        if (bad == 3) { DeleteFileW(part); logw(L"обновление программы: %s", err); return -1; }
        if (!bad && have == u->size && file_ok(part, u, 0)) {
            if (file_ok(part, u, hlp) && file_ok(hlp, u, 0)) { logw(L"обновление программы: версия %a скачана и проверена, %u байт", u->ver, have); return 1; }
            wcpy(err, T(L"ошибка записи (мало места?)", L"write error (disk full?)", L"Schreibfehler (Speicher voll?)")); logw(L"обновление программы: копия для подмены не записалась");
            DeleteFileW(part); DeleteFileW(hlp); return -1;
        }
        if (bad != 1) wcpy(err, T(L"скачанный файл повреждён", L"the downloaded file is damaged", L"die geladene Datei ist beschädigt"));
        logw(L"обновление программы: попытка %d: %s, %u из %u байт", att, err, have, u->size);
    }
    DeleteFileW(part);
    return *stop ? 0 : -1;
}

static int run_exe(const WCHAR *name, const WCHAR *args)
{
    WCHAR p[MAX_PATH], a[64]; PROCESS_INFORMATION pi;
#ifdef CGCE
    void *si = 0; wcpy(a, args);                        /* в WinCE имени программы в строке нет */
#else
    STARTUPINFOW sb, *si = &sb; memset(&sb, 0, sizeof sb); sb.cb = sizeof sb; wcpy(a, L"x "); wcat(a, args);
#endif
    path_join(p, g_exedir, name); memset(&pi, 0, sizeof pi);
    if (!CreateProcessW(p, a, 0, 0, FALSE, 0, 0, 0, si, &pi)) { logw(L"не удалось запустить %s (ошибка %u)", p, (unsigned)GetLastError()); return 0; }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return 1;
}
int upd_launch(int nav) { return run_exe(EXE_HLP, nav ? L"/swap /nav" : L"/swap"); }
int upd_arg(const WCHAR *c, const WCHAR *a)
{
    int i, n = wlen(a);
    for (; c && *c; c++) { for (i = 0; i < n && c[i] == a[i]; i++) {} if (i == n) return 1; }
    return 0;
}
int upd_swap(int nav)
{
    WCHAR p[MAX_PATH], t[MAX_PATH]; HANDLE h; int i, ok = 0;
    path_join(p, g_exedir, EXE); path_join(t, g_exedir, EXE_NEW);
    logw(L"обновление программы: подмена на %s", APP_VER);
    Sleep(300);
    if (file_exists(t)) for (i = 0; i < 100 && !ok; i++) {       /* ждём, пока прежняя версия закроется: до 20 с */
        if (!file_exists(p)) ok = MoveFileW(t, p) != 0;
        else if ((h = CreateFileW(p, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0)) != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            if (DeleteFileW(p)) ok = MoveFileW(t, p) != 0;
        }
        if (!ok) Sleep(200);
    }
    if (ok) logw(L"обновление программы: установлена %s", APP_VER); else logw(L"обновление программы: подменить не удалось (ошибка %u)", (unsigned)GetLastError());
    run_exe(EXE, nav ? L"/done /nav" : L"/done");
    return 0;
}
void upd_clean(void)
{
    WCHAR p[MAX_PATH];
    path_join(p, g_exedir, EXE); if (!file_exists(p)) return;       /* запущены не под своим именем - ничего не трогаем */
    path_join(p, g_exedir, EXE_HLP); DeleteFileW(p);
    path_join(p, g_exedir, EXE_NEW); DeleteFileW(p);
}
