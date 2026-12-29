/* HTTPS-клиент: Winsock + BearSSL (свой TLS, не зависит от системного).
   Сертификаты не проверяются (как и в прежней версии): на старом устройстве нет
   актуальных корневых сертификатов и часто неверные часы. Целостность карт
   проверяется по MD5 из списка Яндекс.Диска. */
#include "plat.h"
#include "bearssl.h"

/* ---------------- X.509: принять любой сертификат, взять из него ключ ---------------- */
typedef struct {
    const br_x509_class *vtable;
    br_x509_decoder_context dec;
    int depth;
} x509_any;

static void xa_start_chain(const br_x509_class **ctx, const char *name) { (void)name; ((x509_any *)(void *)ctx)->depth = 0; }
static void xa_start_cert(const br_x509_class **ctx, uint32_t len)
{
    x509_any *x = (x509_any *)(void *)ctx; (void)len;
    if (x->depth == 0) br_x509_decoder_init(&x->dec, 0, 0);
}
static void xa_append(const br_x509_class **ctx, const unsigned char *buf, size_t len)
{
    x509_any *x = (x509_any *)(void *)ctx;
    if (x->depth == 0) br_x509_decoder_push(&x->dec, buf, len);
}
static void xa_end_cert(const br_x509_class **ctx) { ((x509_any *)(void *)ctx)->depth++; }
static unsigned xa_end_chain(const br_x509_class **ctx)
{
    x509_any *x = (x509_any *)(void *)ctx;
    if (br_x509_decoder_last_error(&x->dec)) return BR_ERR_X509_INVALID_VALUE;
    if (!br_x509_decoder_get_pkey(&x->dec)) return BR_ERR_X509_UNSUPPORTED;
    return 0;
}
static const br_x509_pkey *xa_get_pkey(const br_x509_class *const *ctx, unsigned *usages)
{
    x509_any *x = (x509_any *)(void *)ctx;
    if (usages) *usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
    return br_x509_decoder_get_pkey(&x->dec);
}
static const br_x509_class x509_any_vtable = {
    sizeof(x509_any), xa_start_chain, xa_start_cert, xa_append, xa_end_cert, xa_end_chain, xa_get_pkey
};

/* ---------------- соединение ---------------- */
static br_ssl_client_context sc;
static br_x509_minimal_context xmin;
static x509_any xany;
static unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];
static br_sslio_context ioc;
static SOCKET sock = INVALID_SOCKET;
static int net_ready;
static volatile int aborting;
int net_wait_s = 30;
static volatile DWORD io_tick;         /* когда последний раз были данные */
static int io_sel = 1, io_err;
static int use_tls = 1;        /* https - свой TLS, http - просто сокет */

/* ---- что с сетью: адаптер, счётчики, ответ шлюза. Таблицы iphlpapi без указателей - одинаковы на ПК и WinCE */
int net_diag_on;
typedef struct { WCHAR name[256]; DWORD index, type, mtu, speed, physlen; unsigned char phys[8]; DWORD admin, oper, lastchange,
    inoct, inuc, innuc, indisc, inerr, inunk, outoct, outuc, outnuc, outdisc, outerr, outq, dlen; char descr[256]; } IfRow;
typedef DWORD (WINAPI *TblFn)(void *, DWORD *, BOOL);
typedef HANDLE (WINAPI *IcmpOpenFn)(void);
typedef BOOL (WINAPI *IcmpCloseFn)(HANDLE);
typedef DWORD (WINAPI *IcmpEchoFn)(HANDLE, DWORD, void *, WORD, void *, void *, DWORD, DWORD);
typedef DWORD (WINAPI *TcpStatFn)(DWORD *);
#ifdef CGCE
#define PROC(n) GetProcAddressW(h, L##n)
#else
#define PROC(n) GetProcAddress(h, n)
#endif
static DWORD *get_table(TblFn f, DWORD *err)         /* таблица нужного размера (malloc) или 0 и код ошибки */
{
    DWORD n = 0, *t; int k;
    for (k = 0; k < 3; k++) {
        *err = f(0, &n, FALSE);
        if (*err != 122 && *err != 111) return 0;    /* ERROR_INSUFFICIENT_BUFFER, ERROR_BUFFER_OVERFLOW */
        n += 1024;
        t = (DWORD *)malloc(n); if (!t) { *err = 14; return 0; }
        if ((*err = f(t, &n, FALSE)) == 0) return t;
        free(t);
    }
    return 0;
}
static HMODULE ip_dll(void) { static HMODULE h; static int t; if (!t) { t = 1; h = LoadLibraryW(L"iphlpapi.dll"); } return h; }
/* есть ли маршрут в интернет (подключена ли магнитола к сети): 1 - да, 0 - нет, -1 - узнать нельзя */
int net_route(void)
{
    static TblFn prt; static int tried; DWORD *rt, e = 0, i, n; int gw = 0; HMODULE h = ip_dll();
#ifndef CGCE
    { const char *p = getenv("CGTEST_OFFLINE"); if (p) return GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES; }     /* сборка для ПК: «сети нет», пока есть этот файл */
#endif
    if (!tried) { tried = 1; if (h) prt = (TblFn)PROC("GetIpForwardTable"); }
    if (!prt) return -1;
    rt = get_table(prt, &e);
    if (!rt) return e == 232 || e == 0 ? 0 : -1;         /* 232 - таблица пуста */
    for (i = 0, n = rt[0]; i < n; i++) if (rt[1 + i * 14] == 0 && rt[1 + i * 14 + 3] != 0) gw = 1;
    free(rt);
    return gw;
}
int net_offline;        /* чем кончилось последнее обращение: 0 - сервер ответил или дело не в сети, 1 - сети нет, 2 - сеть есть, а до сервера не достучаться */
/* имя не найдено или соединения нет: понятный текст ошибки */
static void net_down(WCHAR *err, int max)
{
    net_offline = net_route() == 0 ? 1 : 2;
    if (net_offline == 1 && err) wfmt(err, max, T(L"нет подключения к интернету", L"no internet connection", L"keine Internetverbindung"));
}
void net_diag(const WCHAR *when)
{
    static HMODULE h; static int tried; static TblFn pif, prt; static IcmpOpenFn io; static IcmpCloseFn ic; static IcmpEchoFn ie; static TcpStatFn ts;
    DWORD *rt, *ift, e1 = 0, e2 = 0; static DWORD oin, oout, osr, ot, rep[64];
    DWORD n, i, best = 0, gw = 0, idx = 0, now = GetTickCount(), st[15]; IfRow *r = 0; WCHAR ping[60];
    if (!tried) {
        tried = 1; h = ip_dll();
        if (h) { pif = (TblFn)PROC("GetIfTable"); prt = (TblFn)PROC("GetIpForwardTable"); ts = (TcpStatFn)PROC("GetTcpStatistics");
                 io = (IcmpOpenFn)PROC("IcmpCreateFile"); ic = (IcmpCloseFn)PROC("IcmpCloseHandle"); ie = (IcmpEchoFn)PROC("IcmpSendEcho"); }
    }
    if (!pif || !prt) { logw(L"сеть (%s): iphlpapi недоступна", when); return; }
    rt = get_table(prt, &e1);
    if (!rt && e1 != 232 && e1 != 0) logw(L"сеть (%s): таблица маршрутов не читается (ошибка %u)", when, (unsigned)e1);     /* 232 - таблица пуста */
    n = rt ? rt[0] : 0;
    for (i = 0; i < n; i++) {
        DWORD *q = rt + 1 + i * 14;
        if (q[0] == 0 && (!gw || q[9] < best)) { gw = q[3]; idx = q[4]; best = q[9]; }       /* маршрут по умолчанию с меньшей метрикой */
    }
    free(rt);
    if (!gw) { if (e1 == 0 || e1 == 232) logw(L"сеть (%s): нет маршрута в интернет - связь с точкой доступа потеряна", when); return; }
    ift = get_table(pif, &e2);
    if (ift) for (i = 0; i < ift[0]; i++) { IfRow *q = (IfRow *)(ift + 1) + i; if (q->index == idx) r = q; }
    wcpy(ping, L"не проверен");
    if (io && ie && ic) {
        HANDLE p = io();
        if (p != INVALID_HANDLE_VALUE) {
            memset(rep, 0, sizeof rep);
            if (ie(p, gw, (void *)"cgmap", 5, 0, rep, sizeof rep, 1000) && rep[1] == 0) wfmt(ping, 60, L"отвечает за %u мс", (unsigned)rep[2]);
            else wcpy(ping, L"НЕ отвечает 1 с");
            ic(p);
        }
    }
    memset(st, 0, sizeof st); if (ts) ts(st);
    if (r) {
        r->descr[r->dlen < 60 ? r->dlen : 60] = 0;
        logw(L"сеть (%s): %a, тип %u, %u Мбит/с, состояние %u; за %u с принято %u КБ, отправлено %u КБ; ошибок приёма %u, отброшено %u; повторов TCP %u; шлюз %s", when, r->descr,
             (unsigned)r->type, (unsigned)(r->speed / 1000000), (unsigned)r->oper, (unsigned)(ot ? (now - ot) / 1000 : 0), (unsigned)(ot ? (r->inoct - oin) / 1024 : 0),
             (unsigned)(ot ? (r->outoct - oout) / 1024 : 0), (unsigned)r->inerr, (unsigned)r->indisc, (unsigned)(st[11] - osr), ping);
        oin = r->inoct; oout = r->outoct; ot = now; osr = st[11];
    } else logw(L"сеть (%s): адаптер %u не найден (ошибка %u); шлюз %s", when, (unsigned)idx, (unsigned)e2, ping);
    free(ift);
}

static int sock_wait(SOCKET s, int write)
{
    fd_set f; struct timeval tv;
    if (net_diag_on && !write && net_wait_s > 3) {      /* сначала 3 с, при тишине - запись о состоянии сети, потом остаток */
        f.fd_count = 1; f.fd_array[0] = s; tv.tv_sec = 3; tv.tv_usec = 0;
        io_sel = select(0, &f, 0, 0, &tv); io_err = io_sel < 0 ? WSAGetLastError() : 0;
        if (io_sel) return io_sel;
        if (aborting) return -1;
        net_diag(L"3 с без данных");
        f.fd_count = 1; f.fd_array[0] = s; tv.tv_sec = net_wait_s - 3; tv.tv_usec = 0;
        io_sel = select(0, &f, 0, 0, &tv); io_err = io_sel < 0 ? WSAGetLastError() : 0;
        if (io_sel > 0) logw(L"сеть: данные пошли снова");
        return io_sel;
    }
    f.fd_count = 1; f.fd_array[0] = s; tv.tv_sec = net_wait_s; tv.tv_usec = 0;
    io_sel = select(0, write ? 0 : &f, write ? &f : 0, 0, &tv);
    io_err = io_sel < 0 ? WSAGetLastError() : 0;
    return io_sel;
}
static int sock_read(void *ctx, unsigned char *buf, size_t len)
{
    SOCKET s = *(SOCKET *)ctx; int r;
    if (aborting) return -1;
    if (sock_wait(s, 0) <= 0) return -1;
    r = recv(s, (char *)buf, (int)len, 0);
    if (r > 0) io_tick = GetTickCount(); else io_err = r < 0 ? WSAGetLastError() : 0;
    return r <= 0 ? -1 : r;
}
static int sock_write(void *ctx, const unsigned char *buf, size_t len)
{
    SOCKET s = *(SOCKET *)ctx; int r;
    if (aborting) return -1;
    if (sock_wait(s, 1) <= 0) return -1;
    r = send(s, (const char *)buf, (int)len, 0);
    return r <= 0 ? -1 : r;
}

void net_init(void)
{
    WSADATA wd;
    if (net_ready) return;
    WSAStartup(0x0202, &wd);
    br_ssl_client_init_full(&sc, &xmin, 0, 0);
    /* табличный AES быстрее «постоянного по времени» на слабом ARM; для скачивания карт этого достаточно */
    br_ssl_engine_set_aes_cbc(&sc.eng, &br_aes_big_cbcenc_vtable, &br_aes_big_cbcdec_vtable);
    br_ssl_engine_set_aes_ctr(&sc.eng, &br_aes_big_ctr_vtable);
    xany.vtable = &x509_any_vtable;
    br_ssl_engine_set_x509(&sc.eng, &xany.vtable);
    br_ssl_engine_set_buffer(&sc.eng, iobuf, sizeof iobuf, 1);
    net_ready = 1;
}

static void add_entropy(void)
{
    /* Энтропия: счётчики, время, адреса, разброс времени выполнения циклов */
    uint32_t pool[48]; SYSTEMTIME t; int i; volatile uint32_t x = 0;
    GetLocalTime(&t);
    pool[0] = GetTickCount(); pool[1] = (uint32_t)(uintptr_t)&t; pool[2] = t.wMilliseconds | (t.wSecond << 16);
    pool[3] = t.wDay | (t.wHour << 8) | (t.wMinute << 16); pool[4] = (uint32_t)(uintptr_t)pool;
    for (i = 5; i < 48; i++) {
        uint32_t t0 = GetTickCount(); int k;
        for (k = 0; k < 2000 + (int)(t0 & 255); k++) x = x * 1103515245u + 12345u + (uint32_t)k;
        pool[i] = x ^ (GetTickCount() << 7) ^ t0;
        if ((i & 7) == 0) Sleep(1);
    }
    br_ssl_engine_inject_entropy(&sc.eng, pool, sizeof pool);
}

void net_abort(void) { aborting = 1; if (sock != INVALID_SOCKET) closesocket(sock), sock = INVALID_SOCKET; }

DWORD net_idle_ms(void) { return sock == INVALID_SOCKET ? 0 : GetTickCount() - io_tick; }
void net_kick(void) { SOCKET s = sock; if (s != INVALID_SOCKET) { sock = INVALID_SOCKET; io_tick = GetTickCount(); closesocket(s); } }
const WCHAR *net_io_note(void)
{
    static WCHAR t[80];
    if (io_sel == 0) wfmt(t, 80, T(L"данных нет %d с", L"no data for %d s", L"keine Daten seit %d s"), net_wait_s);
    else if (io_err) wfmt(t, 80, T(L"ошибка сети %d", L"network error %d", L"Netzwerkfehler %d"), io_err);
    else wcpy(t, T(L"соединение закрыто", L"connection closed", L"Verbindung geschlossen"));
    return t;
}

void http_close(void)
{
    if (sock != INVALID_SOCKET) { closesocket(sock); sock = INVALID_SOCKET; }
}

static void set_err(WCHAR *err, int max, const WCHAR *fmt, ...)
{
    va_list ap;
    if (!err) return;
    va_start(ap, fmt); wvfmt(err, max, fmt, ap); va_end(ap);
}

static int tls_err_text(WCHAR *err, int max, const WCHAR *what)
{
    int e = br_ssl_engine_last_error(&sc.eng);
    if (!use_tls) set_err(err, max, T(L"%s: обрыв соединения%s", L"%s: connection lost%s", L"%s: Verbindung abgebrochen%s"), what, aborting ? T(L" (остановлено)", L" (stopped)", L" (gestoppt)") : L"");
    else set_err(err, max, T(L"%s: ошибка TLS %d%s", L"%s: TLS error %d%s", L"%s: TLS-Fehler %d%s"), what, e, aborting ? T(L" (остановлено)", L" (stopped)", L" (gestoppt)") : L"");
    http_close();
    return -1;
}

/* разбор http(s)://host[:port]/path; use_tls - по схеме */
static unsigned char pbuf[4096];
static int ppos, plen;
static int parse_url(const char *url, char *host, int hmax, int *port, const char **path)
{
    const char *p; int n = 0;
    if (strncmp(url, "https://", 8) == 0) { p = url + 8; *port = 443; use_tls = 1; }
    else if (strncmp(url, "http://", 7) == 0) { p = url + 7; *port = 80; use_tls = 0; }
    else return -1;
    while (*p && *p != '/' && *p != ':' && n < hmax - 1) host[n++] = *p++;
    host[n] = 0;
    if (*p == ':') { int v = 0; p++; while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0'); *port = v; }
    *path = *p ? p : "/";
    return n ? 0 : -1;
}

/* чтение: >0 байт, 0 - соединение закрыто (только без TLS), -1 - ошибка */
static int io_read(void *buf, int n)
{
    int r;
    if (use_tls) return br_sslio_read(&ioc, buf, (size_t)n);
    if (ppos < plen) { if (n > plen - ppos) n = plen - ppos; memcpy(buf, pbuf + ppos, (size_t)n); ppos += n; return n; }
    if (aborting || sock_wait(sock, 0) <= 0) return -1;
    if (n >= (int)sizeof pbuf) {
        r = recv(sock, (char *)buf, n, 0);
        if (r > 0) io_tick = GetTickCount(); else io_err = r < 0 ? WSAGetLastError() : 0;
        return r < 0 ? -1 : r;
    }
    r = recv(sock, (char *)pbuf, sizeof pbuf, 0);
    if (r > 0) io_tick = GetTickCount(); else io_err = r < 0 ? WSAGetLastError() : 0;
    if (r <= 0) return r < 0 ? -1 : 0;
    plen = r; ppos = 0;
    return io_read(buf, n);
}
static int io_write_all(const char *p, int n)
{
    if (use_tls) return br_sslio_write_all(&ioc, p, (size_t)n) || br_sslio_flush(&ioc) ? -1 : 0;
    while (n > 0) { int r = sock_write(&sock, (const unsigned char *)p, (size_t)n); if (r <= 0) return -1; p += r; n -= r; }
    return 0;
}
static int read_line(char *buf, int max)
{
    int n = 0; unsigned char c;
    for (;;) {
        if (io_read(&c, 1) != 1) return -1;
        if (c == '\n') break;
        if (c != '\r' && n < max - 1) buf[n++] = (char)c;
    }
    buf[n] = 0; return n;
}
static int hdr_is(const char *line, const char *name)
{
    int i;
    for (i = 0; name[i]; i++) {
        char a = line[i], b = name[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (a != b) return 0;
    }
    return line[i] == ':';
}
static const char *hdr_val(const char *line) { const char *p = strchr(line, ':'); p++; while (*p == ' ') p++; return p; }
static unsigned long long parse_u64(const char *p) { unsigned long long v = 0; while (*p >= '0' && *p <= '9') v = v * 10 + (unsigned)(*p++ - '0'); return v; }

static char cur_url[2048];
int net_last_status;   /* HTTP-код последнего ответа (0 - не дошли до ответа) */

/* cookie: одна «банка» на один хост (для входа на сайт выгрузки камер) */
static char ck_host[256], ck_jar[2048];
void net_cookies_clear(void) { ck_host[0] = ck_jar[0] = 0; }
static void cookie_store(const char *host, const char *v)
{
    char name[128], tmp[2048]; int n = 0, i; const char *p, *e;
    if (strcmp(ck_host, host) != 0) { afmt(ck_host, sizeof ck_host, "%s", host); ck_jar[0] = 0; }
    while (v[n] && v[n] != '=' && v[n] != ';' && n < (int)sizeof name - 2) { name[n] = v[n]; n++; }
    if (v[n] != '=') return;
    name[n] = '='; name[n + 1] = 0;
    /* убрать старое значение с тем же именем */
    tmp[0] = 0; p = ck_jar;
    while (*p) {
        e = strstr(p, "; "); i = e ? (int)(e - p) : (int)strlen(p);
        if (strncmp(p, name, (size_t)n + 1) != 0) {
            int t = (int)strlen(tmp);
            if (t && t + 2 < (int)sizeof tmp) { strcpy(tmp + t, "; "); t += 2; }
            if (t + i < (int)sizeof tmp) { memcpy(tmp + t, p, (size_t)i); tmp[t + i] = 0; }
        }
        p += i; if (*p) p += 2;
    }
    i = 0; while (v[i] && v[i] != ';') i++;
    if (i > n + 1) {   /* пустое значение = удаление */
        int t = (int)strlen(tmp);
        if (t && t + 2 < (int)sizeof tmp) { strcpy(tmp + t, "; "); t += 2; }
        if (t + i < (int)sizeof tmp) { memcpy(tmp + t, v, (size_t)i); tmp[t + i] = 0; }
    }
    strcpy(ck_jar, tmp);
}

int http_open(const char *url, unsigned long long range_from, HttpResp *r, WCHAR *err, int errmax)
{
    return http_request(url, range_from, 0, 0, r, err, errmax);
}

int http_request(const char *url, unsigned long long range_from, const char *body, const char *ctype, HttpResp *r, WCHAR *err, int errmax)
{
    int hop;
    aborting = 0; net_last_status = 0;
    net_init();
    afmt(cur_url, sizeof cur_url, "%s", url);
    for (hop = 0; hop < 6; hop++) {
        char host[256], req[2600], line[2100], loc[2048]; int port; const char *path;
        struct hostent *he; struct sockaddr_in sa;
        loc[0] = 0;
        http_close();
        if (parse_url(cur_url, host, sizeof host, &port, &path)) { set_err(err, errmax, T(L"неподдерживаемый адрес: %a", L"unsupported address: %a", L"nicht unterstützte Adresse: %a"), cur_url); return -1; }
#ifndef CGCE
        if (net_route() == 0) { net_offline = 1; set_err(err, errmax, T(L"нет подключения к интернету", L"no internet connection", L"keine Internetverbindung")); return -1; }
#endif
        he = gethostbyname(host);
        if (!he || !he->h_addr_list || !he->h_addr_list[0]) { set_err(err, errmax, T(L"не найден адрес %a (DNS, ошибка %d)", L"address %a not found (DNS, error %d)", L"Adresse %a nicht gefunden (DNS, Fehler %d)"), host, WSAGetLastError()); net_down(err, errmax); return -1; }
        io_tick = GetTickCount(); io_sel = 1; io_err = 0;
        sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) { set_err(err, errmax, T(L"socket: ошибка %d", L"socket: error %d", L"socket: Fehler %d"), WSAGetLastError()); return -1; }
        memset(&sa, 0, sizeof sa);
        sa.sin_family = AF_INET; sa.sin_port = htons((unsigned short)port);
        memcpy(&sa.sin_addr, he->h_addr_list[0], 4);
        if (connect(sock, (struct sockaddr *)&sa, sizeof sa) != 0) { set_err(err, errmax, T(L"нет соединения с %a (ошибка %d)", L"no connection to %a (error %d)", L"keine Verbindung zu %a (Fehler %d)"), host, WSAGetLastError()); http_close(); net_down(err, errmax); return -1; }
        add_entropy();
        ppos = plen = 0;
        if (use_tls) {
            if (!br_ssl_client_reset(&sc, host, 0)) return tls_err_text(err, errmax, L"TLS");
            br_sslio_init(&ioc, &sc.eng, sock_read, &sock, sock_write, &sock);
        }
        {
            char extra[2300]; int k = 0;
            extra[0] = 0;
            if (range_from) { char num[24]; k += afmt(extra + k, sizeof extra - k, "Range: bytes=%s-\r\n", u64_str(range_from, num)); }
            if (ck_jar[0] && strcmp(ck_host, host) == 0) k += afmt(extra + k, sizeof extra - k, "Cookie: %s\r\n", ck_jar);
            if (body) k += afmt(extra + k, sizeof extra - k, "Accept-Encoding: identity\r\nContent-Type: %s\r\nContent-Length: %d\r\n", ctype ? ctype : "application/json", (int)strlen(body));
            afmt(req, sizeof req, "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: CGMapUpdater (WinCE)\r\nAccept: */*\r\n%sConnection: close\r\n\r\n",
                 body ? "POST" : "GET", path, host, extra);
        }
        if (io_write_all(req, (int)strlen(req)) || (body && io_write_all(body, (int)strlen(body)))) return tls_err_text(err, errmax, host[0] ? T(L"отправка запроса", L"sending the request", L"Anfrage senden") : L"");
        if (read_line(line, sizeof line) < 0) return tls_err_text(err, errmax, T(L"ответ сервера", L"server response", L"Antwort des Servers"));
        memset(r, 0, sizeof *r); r->length = -1; r->range_from = -1;
        if (strncmp(line, "HTTP/1.", 7) != 0 || strlen(line) < 12) { set_err(err, errmax, T(L"странный ответ: %a", L"unexpected response: %a", L"unerwartete Antwort: %a"), line); return -1; }
        r->status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
        net_last_status = r->status; net_offline = 0;
        for (;;) {
            int n = read_line(line, sizeof line);
            if (n < 0) return tls_err_text(err, errmax, T(L"заголовки ответа", L"response headers", L"Antwort-Header"));
            if (n == 0) break;
            if (hdr_is(line, "content-length")) r->length = (long long)parse_u64(hdr_val(line));
            else if (hdr_is(line, "transfer-encoding") && strchr(hdr_val(line), 'c')) r->chunked = 1;
            else if (hdr_is(line, "location")) afmt(loc, sizeof loc, "%s", hdr_val(line));
            else if (hdr_is(line, "content-range")) { const char *p = strchr(line, '/'); if (p) r->range_total = parse_u64(p + 1); p = strchr(line, ':'); while (*p && !(*p >= '0' && *p <= '9') && *p != '*') p++; if (*p >= '0' && *p <= '9') r->range_from = (long long)parse_u64(p); }
            else if (hdr_is(line, "set-cookie")) cookie_store(host, hdr_val(line));
            else if (hdr_is(line, "content-type")) afmt(r->ctype, sizeof r->ctype, "%s", hdr_val(line));
        }
        if (r->status >= 300 && r->status < 400 && loc[0]) {
            if (loc[0] == '/') { char tmp[2048]; afmt(tmp, sizeof tmp, "%s://%s%s", use_tls ? "https" : "http", host, loc); afmt(cur_url, sizeof cur_url, "%s", tmp); }
            else afmt(cur_url, sizeof cur_url, "%s", loc);
            if (r->status != 307 && r->status != 308) body = 0;   /* после POST - GET */
            continue;
        }
        if (r->status >= 400) { set_err(err, errmax, T(L"сервер ответил HTTP %d", L"the server returned HTTP %d", L"Server meldet HTTP %d"), r->status); http_close(); return -1; }
        return 0;
    }
    set_err(err, errmax, T(L"слишком много перенаправлений", L"too many redirects", L"zu viele Weiterleitungen"));
    return -1;
}

int http_read(HttpResp *r, void *buf, int n)
{
    int k;
    if (r->eof) return 0;
    if (r->chunked) {
        if (r->chunk_left == 0) {
            char line[64]; long long v = 0; const char *p;
            if (read_line(line, sizeof line) < 0) return -1;
            if (line[0] == 0 && read_line(line, sizeof line) < 0) return -1;   /* CRLF после предыдущего куска */
            for (p = line; *p; p++) {
                int d = (*p >= '0' && *p <= '9') ? *p - '0' : (*p >= 'a' && *p <= 'f') ? *p - 'a' + 10 : (*p >= 'A' && *p <= 'F') ? *p - 'A' + 10 : -1;
                if (d < 0) break;
                v = v * 16 + d;
            }
            if (v == 0) { r->eof = 1; return 0; }
            r->chunk_left = v;
        }
        if (n > r->chunk_left) n = (int)r->chunk_left;
        k = io_read(buf, n);
        if (k <= 0) return -1;
        r->chunk_left -= k;
        return k;
    }
    if (r->length >= 0) {
        if (r->length == 0) { r->eof = 1; return 0; }
        if (n > r->length) n = (int)r->length;
    }
    k = io_read(buf, n);
    if (k <= 0) {
        if (r->length < 0 && (use_tls ? br_ssl_engine_current_state(&sc.eng) == BR_SSL_CLOSED && br_ssl_engine_last_error(&sc.eng) == 0 : k == 0)) { r->eof = 1; return 0; }
        return -1;
    }
    if (r->length > 0) r->length -= k;
    return k;
}

char *http_get_all(const char *url, int *len, WCHAR *err, int errmax) { return http_post_all(url, 0, len, err, errmax); }
char *http_post_all(const char *url, const char *body, int *len, WCHAR *err, int errmax)
{
    HttpResp r; char *buf; int cap = 65536, n = 0, k;
    if (http_request(url, 0, body, 0, &r, err, errmax)) return 0;
    if (r.length > 8 * 1024 * 1024) { set_err(err, errmax, T(L"слишком большой ответ", L"response too large", L"Antwort zu groß")); http_close(); return 0; }
    buf = (char *)malloc((size_t)cap + 1);
    for (;;) {
        if (n == cap) { if (cap >= 8 * 1024 * 1024) { set_err(err, errmax, T(L"слишком большой ответ", L"response too large", L"Antwort zu groß")); free(buf); http_close(); return 0; } cap *= 2; buf = (char *)realloc(buf, (size_t)cap + 1); }
        if (!buf) { set_err(err, errmax, T(L"нет памяти", L"out of memory", L"zu wenig Speicher")); http_close(); return 0; }
        k = http_read(&r, buf + n, cap - n);
        if (k == 0) break;
        if (k < 0) { tls_err_text(err, errmax, T(L"чтение ответа", L"reading the response", L"Antwort lesen")); free(buf); http_close(); return 0; }
        n += k;
    }
    http_close();
    buf[n] = 0; if (len) *len = n;
    return buf;
}

void net_tls_info(WCHAR *out, int max)
{
    unsigned v = br_ssl_engine_get_version(&sc.eng);
    unsigned cs = sc.eng.session.cipher_suite;
    wfmt(out, max, T(L"TLS 1.%u, шифр 0x%x", L"TLS 1.%u, cipher 0x%x", L"TLS 1.%u, Chiffre 0x%x"), v >= 0x0301 ? v - 0x0301 : 0, cs);
}

void url_escape(char *d, const char *s, int max)
{
    static const char hx[] = "0123456789ABCDEF"; int n = 0;
    for (; *s && n < max - 4; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') d[n++] = (char)c;
        else { d[n++] = '%'; d[n++] = hx[c >> 4]; d[n++] = hx[c & 15]; }
    }
    d[n] = 0;
}

/* ---------------- MD5 ---------------- */
void md5_hex(const unsigned char *h, char out[33])
{
    static const char hx[] = "0123456789abcdef"; int i;
    for (i = 0; i < 16; i++) { out[2 * i] = hx[h[i] >> 4]; out[2 * i + 1] = hx[h[i] & 15]; }
    out[32] = 0;
}
int md5_file(const WCHAR *path, char out[33], volatile int *stop)
{
    static unsigned char buf[65536];
    br_md5_context m; unsigned char h[16]; DWORD rd;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return -1;
    br_md5_init(&m);
    for (;;) {
        if (stop && *stop) { CloseHandle(f); return -1; }
        if (!ReadFile(f, buf, sizeof buf, &rd, 0)) { CloseHandle(f); return -1; }
        if (rd == 0) break;
        br_md5_update(&m, buf, rd);
    }
    CloseHandle(f);
    br_md5_out(&m, h); md5_hex(h, out);
    return 0;
}
