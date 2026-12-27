/* NetTest: проверка сети и TLS на головном устройстве (нативный ARM, свой TLS на BearSSL).
   Результат - в окне и в файле NetTest.txt рядом с программой. */
#include "plat.h"

static WCHAR rep[6000];
static void add(const WCHAR *fmt, ...)
{
    va_list ap; WCHAR t[700];
    va_start(ap, fmt); wvfmt(t, 700, fmt, ap); va_end(ap);
    if (wlen(rep) + wlen(t) < 5900) { wcat(rep, t); wcat(rep, L"\r\n"); }
    logw(L"%s", t);
}
static void test_get(const char *title, const char *url, int show_body)
{
    WCHAR err[300]; int len = 0; DWORD t0 = GetTickCount(); char *b;
    b = http_get_all(url, &len, err, 300);
    if (b) {
        WCHAR ti[80]; net_tls_info(ti, 80);
        add(L"%a: OK, %d байт, %u мс, %s", title, len, (unsigned)(GetTickCount() - t0), ti);
        if (show_body) { char s[160]; int i; for (i = 0; i < 150 && b[i]; i++) s[i] = (b[i] < 32) ? ' ' : b[i]; s[i] = 0; add(L"   %a", s); }
        free(b);
    } else add(L"%a: ОШИБКА %s (%u мс)", title, err, (unsigned)(GetTickCount() - t0));
}
static int run(void)
{
    WCHAR err[300]; char *js; int len;
    add(L"NetTest: свой TLS (BearSSL), без системного HTTPS");
    test_get("howsmyssl (версия TLS)", "https://www.howsmyssl.com/a/check", 1);
    test_get("Сайт peirce.gis-lab.info", "https://peirce.gis-lab.info/maps79.php", 0);
    js = http_get_all("https://cloud-api.yandex.net/v1/disk/public/resources?public_key=https%3A%2F%2Fyadi.sk%2Fd%2FijLrvemNMVEvMg&limit=1&fields=_embedded.items.name%2C_embedded.items.size%2C_embedded.items.file", &len, err, 300);
    if (!js) { add(L"Список карт (Яндекс.Диск): ОШИБКА %s", err); return 0; }
    {
        const char *p = js, *f = 0; char url[1500]; int n = 0;
        while (*p) { if (!strncmp(p, "\"file\"", 6)) { f = p + 6; break; } p++; }
        add(L"Список карт (Яндекс.Диск): OK, %d байт", len);
        if (f) {
            while (*f && *f != '"') f++;
            if (*f) f++;
            while (*f && *f != '"' && n < 1499) url[n++] = *f++;
            url[n] = 0;
        }
        free(js);
        if (n) {
            HttpResp r; static char buf[32768]; int k; unsigned long long got = 0; DWORD t0 = GetTickCount(); char head[5] = { 0 };
            if (http_open(url, 0, &r, err, 300)) add(L"Скачивание: ОШИБКА %s", err);
            else {
                while (got < 1048576 && (k = http_read(&r, buf, sizeof buf)) > 0) { if (!got) memcpy(head, buf, 4); got += (unsigned)k; }
                http_close();
                add(L"Скачивание 1 МБ карты: %u байт, заголовок '%a' (должно быть PMGC), %u КБ/с",
                    (unsigned)got, head, (unsigned)(got * 1000 / (GetTickCount() - t0 + 1) / 1024));
            }
        }
    }
    return 0;
}

static int nt_main(void)
{
    WCHAR p[MAX_PATH];
    GetModuleFileNameW(0, g_exedir, MAX_PATH); path_dir(g_exedir);
    path_join(p, g_exedir, L"NetTest.txt"); DeleteFileW(p); log_init(p);
    net_init();
    run();
    wcat(rep, L"\r\nОтчёт сохранён в NetTest.txt рядом с программой.");
    MessageBoxW(0, rep, L"NetTest", MB_OK);
    return 0;
}
#ifdef CGCE
__attribute__((section(".text.entry"))) int CeEntry(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) { return nt_main(); }
#else
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) { return nt_main(); }
#endif
