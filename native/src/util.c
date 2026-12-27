/* Строки, форматирование, пути, журнал. Без CRT: работает и на WinCE. */
#include "plat.h"

WCHAR g_exedir[MAX_PATH];
int g_lang;

int wlen(const WCHAR *s) { int n = 0; while (s[n]) n++; return n; }
void wcpy(WCHAR *d, const WCHAR *s) { while ((*d++ = *s++) != 0) ; }
void wcat(WCHAR *d, const WCHAR *s) { wcpy(d + wlen(d), s); }
int wcmp(const WCHAR *a, const WCHAR *b) { while (*a && *a == *b) { a++; b++; } return (int)*a - (int)*b; }
static WCHAR wlow(WCHAR c)
{
    if (c >= 'A' && c <= 'Z') return (WCHAR)(c + 32);
    if (c >= 0x410 && c <= 0x42F) return (WCHAR)(c + 32);
    return c;
}
int wicmp(const WCHAR *a, const WCHAR *b)
{
    while (*a && wlow(*a) == wlow(*b)) { a++; b++; }
    return (int)wlow(*a) - (int)wlow(*b);
}
void a2w(WCHAR *d, const char *s, int max) { int i = 0; while (s[i] && i < max - 1) { d[i] = (unsigned char)s[i]; i++; } d[i] = 0; }
void w2a(char *d, const WCHAR *s, int max) { int i = 0; while (s[i] && i < max - 1) { d[i] = s[i] < 128 ? (char)s[i] : '?'; i++; } d[i] = 0; }

int w2utf8(char *d, const WCHAR *s, int max)
{
    int n = 0;
    for (; *s; s++) {
        unsigned c = *s;
        if (c < 0x80) { if (n + 1 >= max) break; d[n++] = (char)c; }
        else if (c < 0x800) { if (n + 2 >= max) break; d[n++] = (char)(0xC0 | (c >> 6)); d[n++] = (char)(0x80 | (c & 63)); }
        else { if (n + 3 >= max) break; d[n++] = (char)(0xE0 | (c >> 12)); d[n++] = (char)(0x80 | ((c >> 6) & 63)); d[n++] = (char)(0x80 | (c & 63)); }
    }
    d[n] = 0; return n;
}
int utf82w(WCHAR *d, const char *s, int max)
{
    int n = 0; const unsigned char *p = (const unsigned char *)s;
    while (*p && n < max - 1) {
        unsigned c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) { c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = ((c & 31) << 6) | (p[0] & 63); p += 1; }
        d[n++] = (WCHAR)c;
    }
    d[n] = 0; return n;
}

static int put_u(WCHAR *o, int n, int max, unsigned long long v, int base)
{
    WCHAR t[24]; int k = 0;
    do { int dgt = (int)(v % (unsigned)base); t[k++] = (WCHAR)(dgt < 10 ? '0' + dgt : 'a' + dgt - 10); v /= (unsigned)base; } while (v);
    while (k && n < max - 1) o[n++] = t[--k];
    return n;
}
int wvfmt(WCHAR *o, int max, const WCHAR *f, va_list ap)
{
    int n = 0;
    for (; *f && n < max - 1; f++) {
        if (*f != '%') { o[n++] = *f; continue; }
        f++;
        switch (*f) {
        case 's': { const WCHAR *s = va_arg(ap, const WCHAR *); if (!s) s = L"(null)"; while (*s && n < max - 1) o[n++] = *s++; break; }
        case 'a': { const char *s = va_arg(ap, const char *); WCHAR tmp[512]; if (!s) s = "(null)"; utf82w(tmp, s, 512);
                    { const WCHAR *q = tmp; while (*q && n < max - 1) o[n++] = *q++; } break; }
        case 'd': { int v = va_arg(ap, int); if (v < 0 && n < max - 1) { o[n++] = '-'; v = -v; } n = put_u(o, n, max, (unsigned)v, 10); break; }
        case 'u': n = put_u(o, n, max, va_arg(ap, unsigned), 10); break;
        case 'x': n = put_u(o, n, max, va_arg(ap, unsigned), 16); break;
        case 'M': { unsigned b = va_arg(ap, unsigned); unsigned t = (unsigned)(((unsigned long long)b * 10 + 524288) / 1048576);
                    n = put_u(o, n, max, t / 10, 10); if (n < max - 3) { o[n++] = g_lang == 1 ? '.' : ','; o[n++] = (WCHAR)('0' + t % 10); }
                    { const WCHAR *q = T(L" МБ", L" MB", L" MB"); while (*q && n < max - 1) o[n++] = *q++; } break; }
        case '%': o[n++] = '%'; break;
        default: o[n++] = *f; break;
        }
    }
    o[n] = 0; return n;
}
int wfmt(WCHAR *o, int max, const WCHAR *f, ...) { va_list ap; int r; va_start(ap, f); r = wvfmt(o, max, f, ap); va_end(ap); return r; }

int afmt(char *o, int max, const char *f, ...)
{
    va_list ap; int n = 0; va_start(ap, f);
    for (; *f && n < max - 1; f++) {
        if (*f != '%') { o[n++] = *f; continue; }
        f++;
        if (*f == 's') { const char *s = va_arg(ap, const char *); while (*s && n < max - 1) o[n++] = *s++; }
        else if (*f == 'u' || *f == 'd') {
            unsigned long long v; char t[24]; int k = 0;
            if (*f == 'd') { int x = va_arg(ap, int); if (x < 0) { o[n++] = '-'; x = -x; } v = (unsigned)x; }
            else v = va_arg(ap, unsigned);
            do { t[k++] = (char)('0' + (int)(v % 10)); v /= 10; } while (v);
            while (k && n < max - 1) o[n++] = t[--k];
        }
        /* 64-битных чисел здесь нет намеренно: через «...» clang читает их по адресу, кратному 8, а WinCE
           обещает стек, кратный только 4. Из-за этого «Range: bytes=» уходил с мусором (HTTP 416). См. u64_str */
        else o[n++] = *f;
    }
    va_end(ap); o[n] = 0; return n;
}

void path_join(WCHAR *d, const WCHAR *dir, const WCHAR *name)
{
    int n;
    if (d != dir) wcpy(d, dir);
    n = wlen(d);
    if (n && d[n - 1] != '\\') { d[n++] = '\\'; d[n] = 0; }
    wcat(d, name);
}
void path_dir(WCHAR *p) { int n = wlen(p); while (n > 0 && p[n - 1] != '\\') n--; if (n > 1) n--; p[n] = 0; }
const WCHAR *path_name(const WCHAR *p) { const WCHAR *r = p; for (; *p; p++) if (*p == '\\') r = p + 1; return r; }
int file_exists(const WCHAR *p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
int dir_exists(const WCHAR *p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }

/* ---- журнал (UTF-16 с BOM: UTF-8 на магнитоле не читается) ---- */
static WCHAR logpath[MAX_PATH];
/* Журнал живёт один день: его дата - дата первой записи. Запустились в другой день - прежний файл становится
   копией X.old.log (она одна, старая копия удаляется), и начинается новый. За день размер не ограничен. */
static int log_today(HANDLE h)
{
    WCHAR w[12], d[16]; DWORD rd = 0; SYSTEMTIME t; int i;
    SetFilePointer(h, 0, 0, FILE_BEGIN);
    if (!ReadFile(h, w, 22, &rd, 0) || rd != 22 || w[0] != 0xFEFF) return 0;
    GetLocalTime(&t);
    wfmt(d, 16, L"%u-%u%u-%u%u", t.wYear, t.wMonth / 10, t.wMonth % 10, t.wDay / 10, t.wDay % 10);
    for (i = 0; i < 10; i++) if (w[i + 1] != d[i]) return 0;
    return 1;
}
void log_init(const WCHAR *path)
{
    HANDLE h; WCHAR old[MAX_PATH]; int n, today;
    wcpy(logpath, path);
    h = CreateFileW(logpath, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD sz = GetFileSize(h, 0), rd = 0, wr; char *u = 0; WCHAR *w = 0; unsigned char b[2] = { 0, 0 };
        if (sz == 0xFFFFFFFFu || !sz) { CloseHandle(h); return; }
        ReadFile(h, b, 2, &rd, 0);
        if (!(rd == 2 && b[0] == 0xFF && b[1] == 0xFE) && sz < 4000000) {
            /* журнал прежних версий в UTF-8 - перевести */
            u = (char *)malloc(sz + 1); w = (WCHAR *)malloc((sz + 2) * sizeof(WCHAR));
            SetFilePointer(h, 0, 0, FILE_BEGIN);
            if (u && w && ReadFile(h, u, sz, &rd, 0)) {
                u[rd] = 0; w[0] = 0xFEFF; n = 1 + utf82w(w + 1, u, (int)sz + 1);
                CloseHandle(h);
                h = CreateFileW(logpath, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
                if (h != INVALID_HANDLE_VALUE) { WriteFile(h, w, (DWORD)n * 2, &wr, 0); CloseHandle(h); }
                h = CreateFileW(logpath, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
            }
            free(u); free(w);
            if (h == INVALID_HANDLE_VALUE) return;
        }
        today = log_today(h);
        CloseHandle(h);
        n = wlen(logpath);
        if (today || n < 5 || n + 5 > MAX_PATH || wicmp(logpath + n - 4, L".log")) return;
        wcpy(old, logpath); wcpy(old + n - 4, L".old.log");
        DeleteFileW(old);
        if (!MoveFileW(logpath, old)) logw(L"прежний журнал не переименован (ошибка %u) - продолжаю в нём", (unsigned)GetLastError());
    }
}
void logw(const WCHAR *fmt, ...)
{
    WCHAR w[1200]; SYSTEMTIME t; HANDLE h; DWORD wr; int n, i;
    va_list ap;
    if (!logpath[0]) return;
    GetLocalTime(&t);
    n = wfmt(w, 64, L"%u-%u%u-%u%u %u%u:%u%u:%u%u  ", t.wYear, t.wMonth / 10, t.wMonth % 10, t.wDay / 10, t.wDay % 10,
             t.wHour / 10, t.wHour % 10, t.wMinute / 10, t.wMinute % 10, t.wSecond / 10, t.wSecond % 10);
    va_start(ap, fmt); wvfmt(w + n, 1100, fmt, ap); va_end(ap);
    wcat(w, L"\r\n");
    for (i = 0; ; i++) {       /* второй поток может как раз писать - подождать, чтобы строка не пропала */
        h = CreateFileW(logpath, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (h != INVALID_HANDLE_VALUE) break;
        if (i == 5) return;
        Sleep(10);
    }
    if (SetFilePointer(h, 0, 0, FILE_END) == 0) { static const WCHAR bom = 0xFEFF; WriteFile(h, &bom, 2, &wr, 0); }
    WriteFile(h, w, (DWORD)wlen(w) * 2, &wr, 0);
    CloseHandle(h);
}

char *u64_str(unsigned long long v, char out[24])
{
    char t[24]; int k = 0, n = 0;
    do { t[k++] = (char)('0' + (int)(v % 10)); v /= 10; } while (v);
    while (k) out[n++] = t[--k];
    out[n] = 0;
    return out;
}
