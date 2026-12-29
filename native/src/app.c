/* Загрузчик карт СитиГид для головного устройства (WinCE, нативный ARM).
   Copyright (c) 2026 Alexander Rybalkin
   Карты OSM для СитиГид 7.9 с Яндекс.Диска peirce.gis-lab.info: Россия и другие страны (настройки, «Страны»).
   Выбор карт запоминается в CGMapUpdater.ini рядом с программой.
   При обновлении текущая карта переносится в <папка карт>_backup, более старая копия удаляется.
   Дополнительно: оптимизация карт на устройстве без потерь (lite.c) и загрузка файла камер SpeedCam.bkm. */
#include "plat.h"
#include "zl.h"
#include "lite.h"
#include "cams.h"
#include "devinfo.h"
#include "nav.h"
#include "selfupd.h"

typedef struct { const char *code; const WCHAR *name; } RegionName;
extern const RegionName g_regions[];
typedef struct { const char *code; const WCHAR *name[3]; } CountryName;
extern const CountryName g_countries[];

#define ROOT_KEY "https://disk.yandex.ru/d/5ZfD7iIQjONyCw"
#define RU_KEY_FALLBACK "https://yadi.sk/d/ijLrvemNMVEvMg"
#define API "https://cloud-api.yandex.net/v1/disk/public/resources?public_key="

/* ================================================================ данные */
#define MAXROWS 320
/* L_OLD - облегчение до 2.8 (упрощён фон, здания только вблизи): такую карту заменяем полной; L_OPT - оптимизация без потерь */
enum { L_NONE, L_OLD, L_OPT };
typedef struct {
    char code[24], file[48];
    const WCHAR *name;
    int remote; DWORD rsize; char rmd5[33]; int ry, rm, rd; char *url;
    int installed; DWORD lsize; char lmd5[33];
    int selected;
    int cam;                    /* строка файла камер SpeedCam.bkm */
    int lite;                   /* установленная карта - переделанная серверная (lmd5 - MD5 исходной): L_OLD или L_OPT */
    int hchk;                   /* заголовок сравнен с серверным: это не облегчённая версия серверной карты */
    int warn;                   /* note - с предупреждением */
    WCHAR busy[64], err[200], note[200];
} Row;
static Row rows[MAXROWS];
static int nrows;
static CRITICAL_SECTION lock;

typedef struct { WCHAR file[48]; DWORD size, tlo, thi; char md5[33]; int lite; } Md5Entry;
static Md5Entry md5cache[MAXROWS];
static int nmd5;

static WCHAR g_mapsdir[MAX_PATH], g_backupdir[MAX_PATH], g_ini[MAX_PATH];
static int g_only_sel, g_sel_saved, g_ini_ver;
#define INI_VER 28                 /* версия формата ini: 2.8 */
static WCHAR g_cammsg[300];        /* итог по камерам для строки состояния */
static char g_sel_codes[MAXROWS][24];
static int g_nsel;

static HWND g_wnd;
static WCHAR g_status[400];
static volatile int g_progress = -1;      /* 0..1000, -1 - не показывать */
static volatile int g_busy, g_stop;
static DWORD g_list_tick;
static int g_list_ok;
static int g_auto;
static volatile int g_offline;            /* 0 - интернет есть или ещё не знаем, 1 - нет сети, 2 - сеть есть, а сервер карт не отвечает */
static DWORD g_off_tick;                  /* когда последний раз пробовали */
static int g_lite;                 /* оптимизировать карты */
static int g_cam_area = 1;         /* камеры только в границах отмеченных карт */
static char g_camurl[1024];        /* запасная ссылка на файл камер (bkm, zip или Navitel txt) */
static char g_osclogin[128], g_oscpass[128];   /* вход на openspeedcam.net (вписывает пользователь) */
static char g_osccountries[64] = "AUTO";       /* страны выгрузки OSC, до 5; AUTO - по отмеченным картам */
/* «OpenSpeedcam Россия для New Navitel» (блог newnavitel), без входа */
#define CAMURL_DEFAULT "https://drive.usercontent.google.com/download?id=1h1H9k4t4mbnKy1WKs5Y9VBApGuW6qwFV&export=download&confirm=t"
#define OSC_SITE "https://openspeedcam.net"
static const char *osc_url(const char *path)
{
    static char u[256]; const char *site = OSC_SITE;
#ifndef CGCE
    if (getenv("CGTEST_OSC")) site = getenv("CGTEST_OSC");      /* только сборка для ПК: поддельный сайт, native/test/ctysim.py */
#endif
    afmt(u, sizeof u, "%s%s", site, path);
    return u;
}
static WCHAR g_nav[MAX_PATH];      /* navigator= - путь к CityGuideCE.exe для перезапуска (пусто - искать самим) */
static int g_winh;                 /* высота окна из ini (0 - по рабочей области экрана) */
static Row *g_cur;
static HWND g_gobtn;               /* кнопка «Скачать»/«Стоп» */
#define CAM_CODE "CAM"


#ifdef CGCE
#define ELL 0          /* DT_END_ELLIPSIS в WinCE может не поддерживаться - не рискуем */
#else
#define ELL DT_END_ELLIPSIS
#endif
#define WM_REFRESH (WM_APP + 1)
#define WM_WORKDONE (WM_APP + 2)
#define WM_QUIET (WM_APP + 3)      /* поток занялся проверкой обновления программы: кнопки снова свободны */

static void refresh(void) { if (g_wnd) PostMessageW(g_wnd, WM_REFRESH, 0, 0); }
static void status(const WCHAR *fmt, ...)
{
    va_list ap; WCHAR t[400];
    va_start(ap, fmt); wvfmt(t, 400, fmt, ap); va_end(ap);
    wcpy(g_status, t); logw(L"%s", t); refresh();
}

static const WCHAR *region_name(const char *code)
{
    int i; static WCHAR tmp[MAXROWS][24]; static int nt; WCHAR c[24];
    for (i = 0; g_regions[i].code; i++) if (!strcmp(g_regions[i].code, code)) return g_regions[i].name;
    a2w(c, code, 24);
    for (i = 0; i < nt; i++) if (!wcmp(tmp[i], c)) return tmp[i];
    if (nt < MAXROWS) { a2w(tmp[nt], code, 24); return tmp[nt++]; }
    return L"?";
}
static int is_selected_code(const char *c) { int i; for (i = 0; i < g_nsel; i++) if (!strcmp(g_sel_codes[i], c)) return 1; return 0; }

/* ---------------- страны: код карты начинается с двух букв страны (CZ-PL, HR-FULL) */
#define MAXCTY 64
typedef struct {
    char code[4]; WCHAR wcode[4]; const WCHAR *const *name;
    int on;                     /* отмечена: её карты в списке и обновляются */
    char key[256];              /* ссылка на папку страны; пусто - не знаем или карта лежит в корне одним файлом */
} Cty;
static Cty g_cty[MAXCTY];
static int g_ncty, g_cty_saved;
static int is_map_code(const char *c) { return c[0] >= 'A' && c[0] <= 'Z' && c[1] >= 'A' && c[1] <= 'Z' && c[2] == '-'; }
static Cty *cty_get(const char *code, int add)      /* по первым двум буквам */
{
    int i; Cty *c;
    for (i = 0; i < g_ncty; i++) if (g_cty[i].code[0] == code[0] && g_cty[i].code[1] == code[1]) return &g_cty[i];
    if (!add || g_ncty >= MAXCTY) return 0;
    c = &g_cty[g_ncty]; memset(c, 0, sizeof *c);
    c->code[0] = code[0]; c->code[1] = code[1]; a2w(c->wcode, c->code, 4);
    g_ncty++;
    return c;
}
static void cty_init(void) { int i; for (i = 0; g_countries[i].code; i++) { Cty *c = cty_get(g_countries[i].code, 1); if (c) c->name = g_countries[i].name; } }
static const WCHAR *cty_name(const Cty *c) { return c->name ? c->name[g_lang] : c->wcode; }
static int cty_on(const char *code) { const Cty *c = cty_get(code, 0); return c && c->on; }
/* отмеченные страны через запятую; возвращает их число */
static int cty_list(char *out, int max)
{
    int i, n = 0, k = 0; out[0] = 0;
    for (i = 0; i < g_ncty; i++) if (g_cty[i].on) { n++; if (k + 4 < max) { afmt(out + k, max - k, "%s%s", k ? "," : "", g_cty[i].code); k = (int)strlen(out); } }
    return n;
}
/* обзорная карта страны: RU-OVRV, CZ-OVRV, RS-OVRV-L */
static int is_ovrv(const char *code) { return strstr(code, "-OVRV") != 0; }

static const WCHAR *cam_name(void) { return T(L"Камеры (SpeedCam.bkm)", L"Speed cameras (SpeedCam.bkm)", L"Blitzer (SpeedCam.bkm)"); }
static Row *row_get(const char *code)
{
    int i; Row *r;
    for (i = 0; i < nrows; i++) if (!strcmp(rows[i].code, code)) return &rows[i];
    if (nrows >= MAXROWS) return 0;
    r = &rows[nrows++]; memset(r, 0, sizeof *r);
    afmt(r->code, sizeof r->code, "%s", code);
    if (!strcmp(code, CAM_CODE)) { r->cam = 1; afmt(r->file, sizeof r->file, "SpeedCam.bkm"); r->name = cam_name(); }
    else { afmt(r->file, sizeof r->file, "%s-OSM.cgnet", code); r->name = region_name(code); }
    r->selected = is_selected_code(code);
    return r;
}
/* Пока рабочий поток держит указатели на строки, переставлять их нельзя: сортировка откладывается */
static volatile int g_rowhold, g_resort;
static void rows_hold(void) { EnterCriticalSection(&lock); g_rowhold = 1; LeaveCriticalSection(&lock); }
/* порядок: камеры, Россия, остальные страны по коду; внутри страны - по названию */
static int row_after(const Row *a, const Row *b)     /* a должна стоять после b? */
{
    int k;
    if (a->cam || b->cam) return b->cam > a->cam;
    k = strncmp(a->code, b->code, 2);
    if (k) return !strncmp(b->code, "RU", 2) || (k > 0 && strncmp(a->code, "RU", 2));
    return wicmp(a->name, b->name) > 0;
}
static void sort_rows(void)         /* под lock */
{
    int i, j;
    if (g_rowhold) { g_resort = 1; return; }
    g_resort = 0;
    for (i = 1; i < nrows; i++) {
        static Row t; t = rows[i];
        for (j = i; j > 0 && row_after(&rows[j - 1], &t); j--) rows[j] = rows[j - 1];
        rows[j] = t;
    }
}
static int row_uptodate(const Row *r) { return r->lite != L_OLD && r->remote && r->installed && (r->lite || r->lsize == r->rsize) && r->lmd5[0] && !strcmp(r->lmd5, r->rmd5); }
static int row_needs_check(const Row *r) { return r->remote && r->installed && !r->lite && !r->lmd5[0] && r->lsize == r->rsize; }
/* размер другой и карта не нами поставлена: это старая версия или оптимизированная нынешняя? (check_md5 -> lite_same) */
static int row_needs_hdr(const Row *r) { return !r->cam && r->remote && r->installed && !r->lite && !r->lmd5[0] && r->lsize != r->rsize && !r->hchk; }
static int row_needs_dl(const Row *r) { return !r->cam && r->remote && !row_uptodate(r) && !row_needs_hdr(r); }
static int row_needs_lite(const Row *r) { return g_lite && !r->cam && row_uptodate(r) && !r->lite; }
static int cam_has_url(void) { return g_camurl[0] && strcmp(g_camurl, "-") != 0; }
/* страны, чьи камеры нужны, - по отмеченным картам, а не по кнопке «Страны». Обзорная карта считается, только если
   областных не отмечено или нужны «Камеры: вся страна» (иначе cam_boxes всё равно отсеет эту страну). Не отмечено ни одной
   карты - страны установленных. Сайт отдаёт не больше 5 за раз. Возвращает число подошедших карт. */
static int cam_countries(char *out, int max)
{
    int pass, i, j, n = 0, maps = 0;
    out[0] = 0;
    for (pass = g_cam_area ? 0 : 1; pass < 3 && !maps; pass++)
        for (i = 0; i < g_ncty; i++) {
            int has = 0, k;
            for (j = 0; j < nrows && !has; j++) {
                const Row *r = &rows[j];
                if (r->cam || strncmp(r->code, g_cty[i].code, 2)) continue;
                has = pass == 2 ? r->installed : r->selected && (pass == 1 || !is_ovrv(r->code));
            }
            if (!has) continue;
            maps++;
            if (n >= 5 || !strcmp(g_cty[i].code, "AB")) continue;       /* Абхазии среди кодов стран сайта нет */
            k = (int)strlen(out); afmt(out + k, max - k, "%s%s", n ? "," : "", g_cty[i].code); n++;
        }
    return maps;
}
/* страны для выгрузки OSC: свой список из ini или (AUTO) по картам */
static void osc_countries(char *out, int max)
{
    if (g_osccountries[0] && strcmp(g_osccountries, "AUTO")) afmt(out, max, "%s", g_osccountries);
    else cam_countries(out, max);
}
/* откуда брать камеры: 1 - OSC, 2 - ссылка, 0 - неоткуда (встроенная ссылка - только Россия) */
static int cam_src(void)
{
    char cc[64], cm[64]; int k = 0;
    osc_countries(cc, sizeof cc); cam_countries(cm, sizeof cm);
    if (g_osclogin[0] && cc[0]) k |= 1;
    if (cam_has_url() && (strstr(cm, "RU") || strstr(cc, "RU") || strcmp(g_camurl, CAMURL_DEFAULT))) k |= 2;
    return k;
}
static const WCHAR *cam_why(void)       /* почему камер не будет (cam_src() == 0) */
{
    char cc[64], cm[64];
    if (!g_osclogin[0] && !cam_has_url()) return T(L"нет источника: логин - в настройках", L"no source: login in settings", L"keine Quelle: Login fehlt");
    osc_countries(cc, sizeof cc);
    if (cc[0]) return T(L"нужен вход на OpenSpeedcam", L"OpenSpeedcam login needed", L"OpenSpeedcam-Login nötig");
    if (!cam_countries(cm, sizeof cm)) return T(L"сначала отметьте карты", L"select maps first", L"erst Karten markieren");
    return T(L"нет базы для отмеченных карт", L"no data for the selected maps", L"keine Daten für die markierten Karten");
}
static const WCHAR *row_state(const Row *r, COLORREF *c)
{
    if (r->busy[0]) { *c = RGB(0, 90, 200); return r->busy; }
    if (r->err[0]) { *c = RGB(200, 0, 0); return r->err; }
    if (r->note[0]) { *c = r->warn ? RGB(200, 100, 0) : RGB(0, 140, 0); return r->note; }
    if (r->cam) {
        if (!r->selected) { *c = RGB(200, 0, 0); return T(L"НЕ отмечены - не обновляются", L"NOT selected - will not be updated", L"NICHT markiert - kein Update"); }
        if (!cam_src()) { *c = RGB(200, 0, 0); return cam_why(); }
        *c = RGB(220, 110, 0);
        return cam_src() & 1 ? T(L"скачаются с OpenSpeedcam", L"will be loaded from OpenSpeedcam", L"werden von OpenSpeedcam geladen") : T(L"скачаются по ссылке", L"will be loaded from the link", L"werden über den Link geladen");
    }
    if (!r->remote) { *c = RGB(128, 128, 128); return r->installed ? (g_list_ok ? T(L"нет на сервере", L"not on the server", L"nicht auf dem Server") : T(L"список не загружен", L"list not loaded", L"Liste nicht geladen")) : T(L"загрузка списка…", L"loading list…", L"Liste wird geladen…"); }
    if (!r->installed) { *c = RGB(128, 128, 128); return T(L"не установлена", L"not installed", L"nicht installiert"); }
    if (row_uptodate(r)) {
        if (r->lite) { *c = RGB(0, 140, 0); return T(L"актуальна, оптимизирована", L"up to date, optimized", L"aktuell, optimiert"); }
        if (row_needs_lite(r) && !r->selected) { *c = RGB(0, 140, 0); return T(L"актуальна, не оптимизирована", L"up to date, not optimized", L"aktuell, nicht optimiert"); }
        if (row_needs_lite(r)) { *c = RGB(220, 110, 0); return T(L"будет оптимизирована", L"will be optimized", L"wird optimiert"); }
        *c = RGB(0, 140, 0); return T(L"актуальна", L"up to date", L"aktuell");
    }
    if (row_needs_check(r) || row_needs_hdr(r)) { *c = RGB(128, 128, 128); return T(L"не проверена", L"not checked", L"nicht geprüft"); }
    *c = RGB(220, 110, 0); return r->lite == L_OLD ? T(L"старое облегчение, нужна полная", L"old slimming, full map needed", L"alt verkleinert, volle nötig") : T(L"есть новая версия", L"new version available", L"neue Version verfügbar");
}

/* ================================================================ настройки */
static void save_settings(void)
{
    static WCHAR buf[64000]; HANDLE h; DWORD wr; int i; WCHAR line[400];
    buf[0] = 0xFEFF; buf[1] = 0;
    wcat(buf, T(L"# Настройки загрузчика карт\r\n", L"# Map downloader settings\r\n", L"# Einstellungen des Karten-Downloaders\r\n"));
    wfmt(line, 400, L"version=%d\r\n", INI_VER); wcat(buf, line);
    wfmt(line, 400, L"mapsdir=%s\r\nonly_selected=%d\r\nlite=%d\r\ncams_area=%d\r\n", g_mapsdir, g_only_sel, g_lite, g_cam_area); wcat(buf, line);
    if (g_winh) { wfmt(line, 400, L"winheight=%d\r\n", g_winh); wcat(buf, line); }
    {
        char cl[MAXCTY * 3 + 8]; cty_list(cl, sizeof cl);
        wcat(buf, T(L"# страны, карты которых показывать и обновлять (настройки, «Страны»), например RU,BY,KZ\r\ncountries=", L"# countries whose maps are shown and updated (settings, \"Countries\"), for example CZ,SK,AT\r\ncountries=", L"# Länder, deren Karten angezeigt und aktualisiert werden (Einstellungen, \"Länder\"), z. B. AT,CZ,PL\r\ncountries="));
        wfmt(line, 400, L"%a\r\n", cl); wcat(buf, line);
    }
    wfmt(line, 400, T(L"# CityGuideCE.exe для перезапуска после выхода (пусто - найти рядом с папкой карт; «-» - не перезапускать)\r\nnavigator=%s\r\n", L"# CityGuideCE.exe to restart on exit (empty - look next to the map folder; \"-\" - do not restart)\r\nnavigator=%s\r\n", L"# CityGuideCE.exe, die beim Beenden neu gestartet wird (leer - neben dem Kartenordner suchen; \"-\" - kein Neustart)\r\nnavigator=%s\r\n"), g_nav); wcat(buf, line);
    {
        static WCHAR u[1024];
        wcat(buf, T(L"# Камеры. Свежая база с openspeedcam.net: логин и пароль от сайта (пусто - не входить)\r\nosclogin=", L"# Speed cameras. Fresh database from openspeedcam.net: login and password of the site (empty - do not sign in)\r\nosclogin=", L"# Blitzer. Aktuelle Datenbank von openspeedcam.net: Login und Passwort der Website (leer - keine Anmeldung)\r\nosclogin="));
        utf82w(u, g_osclogin, 1024); wcat(buf, u);
        wcat(buf, L"\r\noscpassword="); utf82w(u, g_oscpass, 1024); wcat(buf, u);
        wcat(buf, T(L"\r\n# страны для выгрузки OpenSpeedcam: auto - по отмеченным картам или до 5 через запятую, например RU,BY,KZ\r\nosccountries=", L"\r\n# countries for the OpenSpeedcam export: auto - those of the selected maps, or up to 5, comma separated, for example RU,BY,KZ\r\nosccountries=", L"\r\n# Länder für den OpenSpeedcam-Export: auto - die der markierten Karten, oder bis zu 5, durch Komma getrennt, z. B. RU,BY,KZ\r\nosccountries="));
        utf82w(u, strcmp(g_osccountries, "AUTO") ? g_osccountries : "auto", 1024); wcat(buf, u);
        wcat(buf, T(L"\r\n# запасной источник без входа: ссылка на SpeedCam.bkm, zip с ним или файл камер Navitel (txt); «-» - не использовать\r\ncamurl=", L"\r\n# fallback source without sign-in: link to SpeedCam.bkm, a zip with it or a Navitel camera file (txt); \"-\" - do not use\r\ncamurl=", L"\r\n# Ersatzquelle ohne Anmeldung: Link zu SpeedCam.bkm, einer zip damit oder einer Navitel-Blitzerdatei (txt); \"-\" - nicht verwenden\r\ncamurl="));
        utf82w(u, g_camurl, 1024); wcat(buf, u);
    }
    wcat(buf, L"\r\nselected=");
    /* отмеченные: строки списка + сохранённые коды, которых ещё нет в списке */
    for (i = 0; i < nrows; i++) if (rows[i].selected) { wfmt(line, 400, L"%a,", rows[i].code); wcat(buf, line); }
    for (i = 0; i < g_nsel; i++) {
        int k, known = 0;
        for (k = 0; k < nrows; k++) if (!strcmp(rows[k].code, g_sel_codes[i])) known = 1;
        if (!known) { wfmt(line, 400, L"%a,", g_sel_codes[i]); wcat(buf, line); }
    }
    wcat(buf, L"\r\n");
    for (i = 0; i < nmd5; i++) {
        wfmt(line, 400, L"md5=%s|%u|%u|%u|%a%s\r\n", md5cache[i].file, (unsigned)md5cache[i].size, (unsigned)md5cache[i].tlo, (unsigned)md5cache[i].thi, md5cache[i].md5, md5cache[i].lite == L_OPT ? L"|1" : md5cache[i].lite ? L"|L" : L"");
        wcat(buf, line);
    }
    h = CreateFileW(g_ini, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, buf, (DWORD)(wlen(buf) * 2), &wr, 0);
    CloseHandle(h);
}
static unsigned wtou(const WCHAR **p) { unsigned v = 0; while (**p >= '0' && **p <= '9') v = v * 10 + (unsigned)(*(*p)++ - '0'); return v; }
static void load_settings(void)
{
    static WCHAR buf[64000]; HANDLE h; DWORD rd = 0; WCHAR *p, *e;
    h = CreateFileW(g_ini, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    ReadFile(h, buf, sizeof buf - 2, &rd, 0); CloseHandle(h);
    buf[rd / 2] = 0;
    p = buf; if (*p == 0xFEFF) p++;
    while (*p) {
        WCHAR *v;
        for (e = p; *e && *e != '\r' && *e != '\n'; e++) ;
        if (*e) *e++ = 0;
        v = p; while (*v && *v != '=') v++;
        if (*v == '=') {
            *v++ = 0;
            if (!wcmp(p, L"mapsdir")) wcpy(g_mapsdir, v);
            else if (!wcmp(p, L"version")) { const WCHAR *q = v; g_ini_ver = (int)wtou(&q); }
            else if (!wcmp(p, L"only_selected")) g_only_sel = v[0] == '1';
            else if (!wcmp(p, L"lite")) g_lite = v[0] == '1';
            else if (!wcmp(p, L"cams_area")) g_cam_area = v[0] == '1';
            else if (!wcmp(p, L"navigator")) { WCHAR *q = v; while (*q == ' ') q++; wcpy(g_nav, q); }
            else if (!wcmp(p, L"winheight")) { const WCHAR *q = v; g_winh = (int)wtou(&q); }
            else if (!wcmp(p, L"camurl")) { WCHAR *q = v; while (*q == ' ') q++; w2utf8(g_camurl, q, sizeof g_camurl); }
            else if (!wcmp(p, L"osclogin")) { WCHAR *q = v; while (*q == ' ') q++; w2utf8(g_osclogin, q, sizeof g_osclogin); }
            else if (!wcmp(p, L"oscpassword")) w2utf8(g_oscpass, v, sizeof g_oscpass);
            else if (!wcmp(p, L"osccountries")) { WCHAR *q = v; char *d; while (*q == ' ') q++; w2utf8(g_osccountries, q, sizeof g_osccountries); for (d = g_osccountries; *d; d++) if (*d >= 'a' && *d <= 'z') *d -= 32; }
            else if (!wcmp(p, L"countries")) {
                g_cty_saved = 1;
                while (*v) {
                    char c[3]; int n = 0;
                    while (*v && *v != ',') { WCHAR q = *v++; if (q >= 'a' && q <= 'z') q -= 32; if (q >= 'A' && q <= 'Z') { if (n < 2) c[n] = (char)q; n++; } }
                    if (*v == ',') v++;
                    c[2] = 0;
                    if (n == 2) { Cty *k = cty_get(c, 1); if (k) k->on = 1; }
                }
            }
            else if (!wcmp(p, L"selected")) {
                g_sel_saved = 1;
                while (*v && g_nsel < MAXROWS) {
                    char c[24]; int n = 0;
                    while (*v && *v != ',' && n < 23) c[n++] = (char)*v++;
                    c[n] = 0; if (*v == ',') v++;
                    if (n) afmt(g_sel_codes[g_nsel++], 24, "%s", c);
                }
            } else if (!wcmp(p, L"md5") && nmd5 < MAXROWS) {
                Md5Entry *m = &md5cache[nmd5]; const WCHAR *q = v; int n = 0;
                while (*q && *q != '|' && n < 47) m->file[n++] = *q++;
                m->file[n] = 0;
                if (*q == '|') { q++; m->size = wtou(&q); }
                if (*q == '|') { q++; m->tlo = wtou(&q); }
                if (*q == '|') { q++; m->thi = wtou(&q); }
                if (*q == '|') {
                    int k; q++;
                    for (k = 0; k < 32 && q[k] && q[k] != '|'; k++) m->md5[k] = (char)q[k];
                    m->md5[k] = 0; m->lite = q[k] != '|' ? L_NONE : q[k + 1] == 'L' ? L_OLD : q[k + 1] == '1' ? L_OPT : L_NONE;
                    if (k == 32) nmd5++;
                }
            }
        }
        while (*e == '\r' || *e == '\n') e++;
        p = e;
    }
    /* до 2.8 в ini всегда стояло RU по умолчанию; теперь - по отмеченным странам */
    if (!g_osccountries[0] || (g_ini_ver < 28 && !strcmp(g_osccountries, "RU"))) afmt(g_osccountries, sizeof g_osccountries, "AUTO");
}
static void sync_selection(void)
{
    int i;
    for (i = 0; i < nrows; i++) if (rows[i].selected && !is_selected_code(rows[i].code) && g_nsel < MAXROWS) afmt(g_sel_codes[g_nsel++], 24, "%s", rows[i].code);
    for (i = 0; i < g_nsel; i++) {
        Row *r = 0; int k;
        for (k = 0; k < nrows; k++) if (!strcmp(rows[k].code, g_sel_codes[i])) r = &rows[k];
        if (r && !r->selected) { memmove(g_sel_codes[i], g_sel_codes[i + 1], (size_t)(g_nsel - i - 1) * 24); g_nsel--; i--; }
    }
    save_settings();
}

static int find_info(const WCHAR *path, WIN32_FIND_DATAW *fd)
{
    HANDLE h = FindFirstFileW(path, fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FindClose(h); return 1;
}
static const Md5Entry *md5_known(const WCHAR *file, const WIN32_FIND_DATAW *fd)
{
    int i;
    for (i = 0; i < nmd5; i++)
        if (!wicmp(md5cache[i].file, file) && md5cache[i].size == fd->nFileSizeLow &&
            md5cache[i].tlo == fd->ftLastWriteTime.dwLowDateTime && md5cache[i].thi == fd->ftLastWriteTime.dwHighDateTime)
            return &md5cache[i];
    return 0;
}
static void md5_remember(const WCHAR *path, const char *md5, int lite)
{
    WIN32_FIND_DATAW fd; int i; const WCHAR *file = path_name(path);
    if (!find_info(path, &fd)) return;
    for (i = 0; i < nmd5 && wicmp(md5cache[i].file, file); i++) ;
    if (i == nmd5) { if (nmd5 >= MAXROWS) return; nmd5++; }
    wcpy(md5cache[i].file, file); md5cache[i].size = fd.nFileSizeLow;
    md5cache[i].tlo = fd.ftLastWriteTime.dwLowDateTime; md5cache[i].thi = fd.ftLastWriteTime.dwHighDateTime;
    afmt(md5cache[i].md5, 33, "%s", md5); md5cache[i].lite = lite;
}

/* ================================================================ папка карт */
static int has_maps(const WCHAR *dir)
{
    WCHAR p[MAX_PATH]; WIN32_FIND_DATAW fd;
    path_join(p, dir, L"*.cgnet");
    return find_info(p, &fd);
}
static int candidates(WCHAR out[][MAX_PATH], int max)
{
    WCHAR roots[24][MAX_PATH]; int nr = 0, n = 0, i, k;
    WCHAR p[MAX_PATH];
    wcpy(roots[nr++], g_exedir);
    wcpy(roots[nr], g_exedir); path_dir(roots[nr]); if (roots[nr][0]) nr++;
#ifdef CGCE
    {
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(L"\\*", &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && nr < 24) { wcpy(roots[nr], L"\\"); wcat(roots[nr], fd.cFileName); nr++; }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
#endif
    for (k = 0; k < 2; k++)             /* сначала папки, где уже есть карты */
        for (i = 0; i < nr && n < max; i++) {
            static const WCHAR *subs[] = { L"CityGuide\\CGMaps", L"Navi\\CityGuide\\CGMaps", L"CGMaps", L"" };      /* Navi\CityGuide - Калина, Гранта */
            int s;
            for (s = 0; s < 4 && n < max; s++) {
                int j, dup = 0;
                if (subs[s][0]) path_join(p, roots[i], subs[s]); else wcpy(p, roots[i]);
                if (!dir_exists(p)) continue;
                if ((has_maps(p) ? 0 : 1) != k) continue;
                if (!subs[s][0] && !has_maps(p)) continue;
                for (j = 0; j < n; j++) if (!wicmp(out[j], p)) dup = 1;
                if (!dup) wcpy(out[n++], p);
            }
        }
    return n;
}
static void set_backupdir(void) { wcpy(g_backupdir, g_mapsdir); wcat(g_backupdir, L"_backup"); }

/* сколько карт каждой страны лежит в папке; возвращает общее число */
static int cty_count(short *cnt)
{
    WCHAR p[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h; int i, all = 0;
    for (i = 0; i < MAXCTY; i++) cnt[i] = 0;
    if (!g_mapsdir[0]) return 0;
    path_join(p, g_mapsdir, L"*-OSM.cgnet");
    h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        char a[64]; Cty *c;
        w2a(a, fd.cFileName, 64);
        if (!is_map_code(a) || !(c = cty_get(a, 0))) continue;
        cnt[c - g_cty]++; all++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return all;
}
/* в ini ещё нет countries=: страны уже установленных и отмеченных карт, а если таких нет - Россия.
   Возвращает 1, если выбирать не из чего (первый запуск без карт). */
static int cty_default(void)
{
    short cnt[MAXCTY]; int i, any = 0;
    if (g_cty_saved) return 0;
    cty_count(cnt);
    for (i = 0; i < g_ncty; i++) if (cnt[i]) g_cty[i].on = any = 1;
    for (i = 0; i < g_nsel; i++) if (is_map_code(g_sel_codes[i])) { Cty *c = cty_get(g_sel_codes[i], 0); if (c) c->on = any = 1; }
    if (!any) cty_get("RU", 1)->on = 1;
    return !any;
}

static void scan_local(void)
{
    WCHAR p[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h; int i;
    EnterCriticalSection(&lock);
    for (i = 0; i < nrows; i++) { rows[i].installed = 0; rows[i].lmd5[0] = 0; rows[i].lite = 0; rows[i].hchk = 0; }
    if (g_mapsdir[0]) {
        path_join(p, g_mapsdir, L"*-OSM.cgnet");
        h = FindFirstFileW(p, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                char a[64]; int n; const Md5Entry *k; Row *r;
                w2a(a, fd.cFileName, 64); n = (int)strlen(a);
                if (n < 11 || strcmp(a + n - 10, "-OSM.cgnet")) continue;
                a[n - 10] = 0;
                if (n - 10 > 23 || !is_map_code(a) || !cty_on(a)) continue;
                r = row_get(a);
                if (!r) continue;
                r->installed = 1; r->lsize = fd.nFileSizeLow;
                k = md5_known(fd.cFileName, &fd);
                if (k) { afmt(r->lmd5, 33, "%s", k->md5); r->lite = k->lite; }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        {
            Row *r = row_get(CAM_CODE);
            path_join(p, g_mapsdir, L"SpeedCam.bkm");
            if (r && find_info(p, &fd)) {
                SYSTEMTIME st;
                r->installed = 1; r->lsize = fd.nFileSizeLow;
                if (FileTimeToSystemTime(&fd.ftLastWriteTime, &st)) { r->ry = st.wYear; r->rm = st.wMonth; r->rd = st.wDay; }
            }
        }
    }
    sort_rows();
    LeaveCriticalSection(&lock);
    refresh();
}

/* ================================================================ язык
   Берётся из настроек СитиГида. Тот получает его от оболочки магнитолы ("$LNG,RUS|ENG|GER") и сразу
   пишет в settings.ini (UTF-16 без BOM) строкой language_id= - две буквы языка числом: 29301 - ru,
   25966 - en, 25701 - de, 30059 - uk (для украинского надписи русские, как и в штатном Updater.exe). Любой другой - английские. */
static int lang_read(const WCHAR *dir, const WCHAR *file)      /* -1 - нет файла или строки */
{
    WCHAR p[MAX_PATH]; HANDLE h; DWORD n = 0; unsigned i, k, w; unsigned char *b; char *q; unsigned id = 0; int res = -1;
    path_join(p, dir, file);
    h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return -1;
    b = (unsigned char *)malloc(65536 + 1);
    if (!b) { CloseHandle(h); return -1; }
    ReadFile(h, b, 65536, &n, 0); CloseHandle(h);
    /* UTF-16 -> однобайтные; буквы вне ASCII не нужны */
    w = n > 3 && ((b[0] == 0xFF && b[1] == 0xFE) || !b[1]);
    if (w) { for (i = k = 0; i + 1 < n; i += 2) b[k++] = b[i + 1] ? '?' : b[i]; n = k; }
    b[n] = 0;
    for (q = (char *)b; *q; ) {
        if (*q == '?') q++;                                    /* метка порядка байтов */
        if (!strncmp(q, "language_id=", 12)) { for (q += 12; *q >= '0' && *q <= '9' && id < 100000; q++) id = id * 10 + (unsigned)(*q - '0'); break; }
        while (*q && *q != '\n') q++;
        if (*q) q++;
    }
    free(b);
    if (id == 29301 || id == 30059) res = 0; else if (id == 25701) res = 2; else if (id) res = 1;       /* неизвестный язык - английский */
    if (res >= 0) logw(L"язык: %s (%s, language_id=%u)", res == 1 ? L"английский" : res == 2 ? L"немецкий" : L"русский", p, id);
    return res;
}
static void lang_load(void)
{
    WCHAR d[4][MAX_PATH]; int n = 0, i, k;
    if (g_nav[0] && wcmp(g_nav, L"-")) { wcpy(d[n], g_nav); path_dir(d[n++]); }
    if (g_mapsdir[0]) { wcpy(d[n], g_mapsdir); path_dir(d[n++]); }
    wcpy(d[n++], g_exedir);
    wcpy(d[n++], L"\\SDMMC\\CityGuide");
    for (i = 0; i < n; i++) {
        if (!d[i][0]) continue;
        k = lang_read(d[i], L"settings.ini");
        if (k < 0) k = lang_read(d[i], L"default.ini");
        if (k >= 0) { g_lang = k; return; }
    }
    logw(L"язык: настройки СитиГида не найдены - русский");
    g_lang = 0;
}

static int disk_free_mb(const WCHAR *dir)
{
    ULARGE_INTEGER a, t, f;
    if (!GetDiskFreeSpaceExW(dir, &a, &t, &f)) return -1;
    return (int)(a.QuadPart >> 20);
}

/* ================================================================ JSON списка Яндекс.Диска */
typedef struct { char name[80], type[8], md5[40], modified[32], *file, *public_url; unsigned long long size; } Item;

static const char *jws(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }
static const char *jstr(const char *p, char *out, int max)     /* p на '"' */
{
    int n = 0; p++;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            c = *p++;
            if (c == 'u') { unsigned v = 0; int i; for (i = 0; i < 4 && *p; i++, p++) v = v * 16 + (unsigned)(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10); c = v < 128 ? (char)v : '?'; }
            else if (c == 'n') c = '\n'; else if (c == 't') c = '\t'; else if (c == 'r') c = '\r';
        }
        if (out && n < max - 1) out[n++] = c;
    }
    if (out) out[n] = 0;
    return *p ? p + 1 : p;
}
static const char *jskip(const char *p)
{
    int depth = 0;
    p = jws(p);
    if (*p == '"') return jstr(p, 0, 0);
    if (*p != '{' && *p != '[') { while (*p && *p != ',' && *p != '}' && *p != ']') p++; return p; }
    do {
        if (*p == '"') { p = jstr(p, 0, 0); continue; }
        if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') depth--;
        p++;
    } while (*p && depth > 0);
    return p;
}
static char *jstrdup(const char *p, const char **endp)
{
    const char *e = jstr(p, 0, 0); int len = (int)(e - p);
    char *s = (char *)malloc((size_t)len + 1);
    *endp = jstr(p, s, len + 1);
    return s;
}
static const char *strstr_(const char *h, const char *n)
{
    size_t k = strlen(n);
    for (; *h; h++) if (!strncmp(h, n, k)) return h;
    return 0;
}
/* Разбирает массив items; вызывает cb для каждого элемента. Возвращает число элементов или -1. */
static int parse_items(const char *js, void (*cb)(Item *, void *), void *ctx)
{
    const char *p = strstr_(js, "\"items\"");
    int n = 0;
    if (!p) return -1;
    p = jws(p + 7); if (*p != ':') return -1;
    p = jws(p + 1); if (*p != '[') return -1;
    p++;
    for (;;) {
        Item it;
        p = jws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p != '{') return -1;
        memset(&it, 0, sizeof it); p++;
        for (;;) {
            char key[32];
            p = jws(p);
            if (*p == '}') { p++; break; }
            if (*p == ',') { p++; continue; }
            if (*p != '"') return -1;
            p = jstr(p, key, sizeof key); p = jws(p); if (*p != ':') return -1; p = jws(p + 1);
            if (*p == '"') {
                if (!strcmp(key, "name")) p = jstr(p, it.name, sizeof it.name);
                else if (!strcmp(key, "type")) p = jstr(p, it.type, sizeof it.type);
                else if (!strcmp(key, "md5")) p = jstr(p, it.md5, sizeof it.md5);
                else if (!strcmp(key, "modified")) p = jstr(p, it.modified, sizeof it.modified);
                else if (!strcmp(key, "file")) it.file = jstrdup(p, &p);
                else if (!strcmp(key, "public_url")) it.public_url = jstrdup(p, &p);
                else p = jstr(p, 0, 0);
            } else if (!strcmp(key, "size") && *p >= '0' && *p <= '9') {
                while (*p >= '0' && *p <= '9') it.size = it.size * 10 + (unsigned)(*p++ - '0');
            } else p = jskip(p);
        }
        cb(&it, ctx); n++;
        if (it.file) free(it.file);
        if (it.public_url) free(it.public_url);
    }
    return n;
}

/* после обращения к серверу карт: есть ли интернет. Окно покажет полосу с подсказкой, а когда связь появится - загрузит список само */
static void net_result(void)
{
    int k = g_stop ? g_offline : net_offline;
    if (k != g_offline) logw(k == 1 ? L"интернета нет: ММС не подключена к сети" : k ? L"сеть есть, но сервер карт недоступен" : L"интернет есть");
    g_offline = k; g_off_tick = GetTickCount(); refresh();
}
static char *api_list(const char *key, WCHAR *err, int errmax)
{
    char url[1024], ek[512]; int attempt; const char *api = API;
#ifndef CGCE
    if (getenv("CGTEST_API")) api = getenv("CGTEST_API");      /* только сборка для ПК: поддельный сервер, native/test/dlsim.py */
#endif
    url_escape(ek, key, sizeof ek);
    afmt(url, sizeof url, "%s%s&limit=1000&fields=public_url%%2C_embedded.items.name%%2C_embedded.items.type%%2C_embedded.items.size%%2C_embedded.items.md5%%2C_embedded.items.modified%%2C_embedded.items.file%%2C_embedded.items.public_url", api, ek);
    for (attempt = 1; attempt <= 3 && !g_stop; attempt++) {
        char *js = http_get_all(url, 0, err, errmax);
        net_result();
        if (js) return js;
        logw(L"список: попытка %d: %s", attempt, err);
        if (g_offline == 1) break;          /* без сети повторять незачем - ждём подключения */
        Sleep(2000);
    }
    return 0;
}
typedef struct { Item *items; int n; const char *cty; } ItemList;      /* cty - только эта страна, 0 - любая отмеченная */
static void cb_maps(Item *it, void *ctx)
{
    ItemList *l = (ItemList *)ctx; int n = (int)strlen(it->name);
    if (l->n >= MAXROWS || strcmp(it->type, "file") || !is_map_code(it->name) || n < 11 || n > 33 || strcmp(it->name + n - 10, "-OSM.cgnet")) return;
    if (l->cty ? strncmp(it->name, l->cty, 2) != 0 : !cty_on(it->name)) return;
    l->items[l->n] = *it;
    l->items[l->n].file = l->items[l->n].public_url = 0;
    if (it->file) { l->items[l->n].file = it->file; it->file = 0; }   /* забираем строку себе */
    l->n++;
}
/* корень: у больших стран папка (CZ, PL...), у маленьких - один файл (HR-FULL) прямо здесь */
static void cb_root(Item *it, void *ctx)
{
    const char *n = it->name;
    if (!strcmp(it->type, "dir")) {
        if (n[0] >= 'A' && n[0] <= 'Z' && n[1] >= 'A' && n[1] <= 'Z' && !n[2] && it->public_url) {
            Cty *c; EnterCriticalSection(&lock); c = cty_get(n, 1); LeaveCriticalSection(&lock);
            if (c) afmt(c->key, sizeof c->key, "%s", it->public_url);
        }
        return;
    }
    if (is_map_code(n)) { EnterCriticalSection(&lock); cty_get(n, 1); LeaveCriticalSection(&lock); }
    cb_maps(it, ctx);
}
static int dget(const char *s, int i, int n) { int v = 0; while (n--) { char c = s[i++]; if (c < '0' || c > '9') return 0; v = v * 10 + c - '0'; } return v; }

/* карты из ответа сервера - в строки списка */
static void take_items(ItemList *l)
{
    int i;
    EnterCriticalSection(&lock);
    for (i = 0; i < l->n; i++) {
        Item *it = &l->items[i]; char code[48]; Row *r;
        afmt(code, sizeof code, "%s", it->name); code[strlen(code) - 10] = 0;
        r = row_get(code);
        if (!r) { if (it->file) free(it->file); continue; }
        if (strcmp(r->rmd5, it->md5)) r->hchk = 0;
        r->remote = 1; r->rsize = (DWORD)it->size; afmt(r->rmd5, 33, "%s", it->md5);
        r->ry = dget(it->modified, 0, 4); r->rm = dget(it->modified, 5, 2); r->rd = dget(it->modified, 8, 2);
        if (r->url) free(r->url);
        r->url = it->file;
    }
    LeaveCriticalSection(&lock);
}
/* Загрузить список карт отмеченных стран. Возвращает 0 при успехе. */
static int load_list(void)
{
    WCHAR err[300]; char *js, cl[60]; static Item items[MAXROWS]; ItemList l; int i, n, total = 0, root = 0, rooterr = 0;
    err[0] = 0; l.items = items;
    status(T(L"Загрузка списка карт с Яндекс.Диска…", L"Loading the map list from Yandex.Disk…", L"Kartenliste wird von Yandex.Disk geladen…"));
    for (i = 0; i < g_ncty; i++) if (g_cty[i].on && !g_cty[i].key[0]) root = 1;
    if (root) {
        js = api_list(ROOT_KEY, err, 300);
        if (js) { l.n = 0; l.cty = 0; if (parse_items(js, cb_root, &l) < 0) rooterr = 1; free(js); take_items(&l); total += l.n; } else rooterr = 1;
        if (g_stop) goto stopped;
    }
    for (i = 0; i < g_ncty; i++) {
        Cty *c = &g_cty[i]; const char *key = c->key; int k, have = 0;
        if (!c->on) continue;
        if (!key[0] && !strcmp(c->code, "RU")) key = RU_KEY_FALLBACK;
        if (!key[0]) {
            if (rooterr) goto fail;
            for (k = 0; k < nrows; k++) if (rows[k].remote && !strncmp(rows[k].code, c->code, 2)) have = 1;
            if (!have) logw(L"список: карт страны %a на сервере нет", c->code);
            continue;
        }
        status(T(L"Загрузка списка карт: %s…", L"Loading the map list: %s…", L"Kartenliste wird geladen: %s…"), cty_name(c));
        js = api_list(key, err, 300);
        if (g_stop) { free(js); goto stopped; }
        if (!js) { c->key[0] = 0; goto fail; }       /* в следующий раз ссылку на папку искать заново */
        l.n = 0; l.cty = c->code;
        n = parse_items(js, cb_maps, &l);
        free(js); take_items(&l); total += l.n;
        if (n < 0 || !l.n) { c->key[0] = 0; status(T(L"Не удалось разобрать список карт (%s)", L"Could not read the map list (%s)", L"Kartenliste konnte nicht gelesen werden (%s)"), cty_name(c)); return -1; }
    }
    EnterCriticalSection(&lock);
    sort_rows();
    g_list_ok = 1; g_list_tick = GetTickCount();
    LeaveCriticalSection(&lock);
    if (cty_list(cl, sizeof cl)) status(T(L"Список загружен, карт: %d (%a).", L"List loaded, maps: %d (%a).", L"Liste geladen, Karten: %d (%a)."), total, cl);
    return 0;
fail:
    if (g_offline) status(g_offline == 1 ? T(L"Нет интернета: список карт не загружен. Подключите ММС к Wi-Fi.", L"No internet: the map list is not loaded. Connect the unit to Wi-Fi.", L"Kein Internet: Kartenliste nicht geladen. Gerät mit WLAN verbinden.")
                                      : T(L"Сеть есть, но интернет не отвечает (%s).", L"Connected, but the internet does not respond (%s).", L"Verbunden, aber das Internet antwortet nicht (%s)."), err);
    else status(T(L"Не удалось получить список карт: %s", L"Could not get the map list: %s", L"Kartenliste konnte nicht geladen werden: %s"), err);
    return -1;
stopped:
    status(T(L"Остановлено", L"Stopped", L"Gestoppt"));
    return -1;
}

/* Карта на диске - переделанная (на ПК или здесь, но запись о ней пропала) версия серверной?
   Оптимизация меняет в заголовке только известные поля; остальное (в т.ч. размеры секций адресов, POI, точек дорог)
   совпадает, только если исходная карта та же. С сервера читается лишь заголовок, ~170 КБ.
   L_OPT - да, L_OLD - да, но прежним облегчением, 0 - нет, -1 - не удалось проверить (текст в err). */
static int lite_same(Row *r, const WCHAR *path, WCHAR *err, int errmax)
{
    unsigned char t[136], *a = 0, *b = 0; HANDLE f; DWORD rd = 0; unsigned len, n = 0, ea = 0, eb = 0; HttpResp resp; int rc = 0;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) { wfmt(err, errmax, T(L"файл не открывается (ошибка %u)", L"cannot open the file (error %u)", L"Datei lässt sich nicht öffnen (Fehler %u)"), (unsigned)GetLastError()); return -1; }
    if (!ReadFile(f, t, sizeof t, &rd, 0) || rd != sizeof t || memcmp(t, "PMGC", 4)) { CloseHandle(f); return 0; }
    memcpy(&len, t + 92, 4);
    if (len < 136 || len > 32u * 1024 * 1024 || len > r->lsize) { CloseHandle(f); return 0; }
    a = (unsigned char *)malloc(len); b = (unsigned char *)malloc(len);
    if (!a || !b) { CloseHandle(f); free(a); free(b); wfmt(err, errmax, T(L"нет памяти", L"out of memory", L"zu wenig Speicher")); return -1; }
    SetFilePointer(f, 0, 0, FILE_BEGIN);
    if (!ReadFile(f, a, len, &rd, 0) || rd != len) { CloseHandle(f); free(a); free(b); wfmt(err, errmax, T(L"ошибка чтения файла", L"file read error", L"Lesefehler in der Datei")); return -1; }
    CloseHandle(f);
    if (http_open(r->url, 0, &resp, err, errmax)) { free(a); free(b); return -1; }
    while (n < len && !g_stop) {
        int k = http_read(&resp, b + n, (int)(len - n > 16384 ? 16384 : len - n));
        if (k <= 0) break;
        n += (unsigned)k;
    }
    http_close();
    if (n < len) { wfmt(err, errmax, T(L"обрыв связи при проверке версии", L"connection lost while checking the version", L"Verbindung bei der Versionsprüfung abgebrochen")); rc = -1; }
    else if (memcmp(a, b, len) && !lite_header_norm(a, len, &ea, 0) && !lite_header_norm(b, len, &eb, 0) && ea == r->lsize && eb == r->rsize) {
        if (!memcmp(a, b, len)) rc = L_OPT;
        else if (!lite_header_norm(a, len, &ea, 1) && !lite_header_norm(b, len, &eb, 1) && !memcmp(a, b, len)) rc = L_OLD;
    }
    free(a); free(b);
    return rc;
}

/* Какая карта лежит на диске. Скопированные вручную тоже узнаём: размер как на сервере - по MD5, другой - по заголовку.
   Сначала отмеченные, потом остальные установленные (only_sel - только отмеченные). Итог запоминается в ini. */
static void check_md5(int only_sel)
{
    int i, pass;
    for (pass = 0; pass < (only_sel ? 2 : 4); pass++) for (i = 0; i < nrows && !g_stop; i++) {
        Row *r = &rows[i]; WCHAR path[MAX_PATH], f[64], e[200]; char m[33]; int k;
        if (r->selected != (pass < 2)) continue;
        a2w(f, r->file, 64); path_join(path, g_mapsdir, f);
        if (!(pass & 1)) {
            if (!row_needs_hdr(r)) continue;
            r->err[0] = 0; wcpy(r->busy, T(L"проверка версии…", L"checking version…", L"Version wird geprüft…")); refresh();
            status(T(L"Проверяю версию: %s…", L"Checking version: %s…", L"Version wird geprüft: %s…"), r->name);
            k = r->url ? lite_same(r, path, e, 200) : 0;
            if (k > 0) { afmt(r->lmd5, 33, "%s", r->rmd5); r->lite = k; md5_remember(path, r->rmd5, k); save_settings(); logw(L"%s: стоит %s карта, исходная та же, что на сервере", r->name, k == L_OPT ? L"оптимизированная" : L"облегчённая прежним способом"); }
            else if (k == 0) { r->hchk = 1; logw(L"%s: карта другой версии, чем на сервере", r->name); }
            else if (!g_stop) { wfmt(r->err, 200, T(L"версия не проверена: %s", L"version not checked: %s", L"Version nicht geprüft: %s"), e); logw(L"%s: %s", r->name, r->err); }
        } else {
            if (!row_needs_check(r)) continue;
            wcpy(r->busy, T(L"проверка версии…", L"checking version…", L"Version wird geprüft…")); refresh();
            status(T(L"Проверяю версию: %s (MD5, около минуты)…", L"Checking version: %s (MD5, about a minute)…", L"Version wird geprüft: %s (MD5, etwa eine Minute)…"), r->name);
            if (md5_file(path, m, &g_stop) == 0) { afmt(r->lmd5, 33, "%s", m); md5_remember(path, m, L_NONE); save_settings(); logw(L"%s: MD5 %s", r->name, strcmp(m, r->rmd5) ? L"не такой, как на сервере" : L"как на сервере"); }
            else if (!g_stop) wcpy(r->err, T(L"ошибка чтения файла", L"file read error", L"Lesefehler in der Datei"));
        }
        r->busy[0] = 0; refresh();
    }
}

/* ================================================================ скачивание */
static DWORD file_size(const WCHAR *p) { WIN32_FIND_DATAW fd; return find_info(p, &fd) ? fd.nFileSizeLow : 0xFFFFFFFFu; }

/* Сторож: если ожидание данных не кончилось само (на магнитоле после ухода в радио так и было - минута
   без данных и без ошибки), поток окна рвёт соединение, и скачивание продолжается с того же места. */
#define STALL_WAIT 15          /* с, ждать ответа при соединении */
#define STALL_BODY 6           /* с, ждать данных посреди карты: новое соединение выручает быстрее, чем ожидание */
#define STALL_KICK 25000       /* мс, после чего вмешивается сторож */
static volatile int g_fetching;
static void stall_check(void)
{
    DWORD ms;
    if (!g_fetching || g_stop) return;
    ms = net_idle_ms();
    if (ms > STALL_KICK && ms < 0x7FFFFFFFu) { logw(L"сторож: данных нет %u с, рву соединение", (unsigned)(ms / 1000)); net_kick(); }
}

/* 1 - скачано, 0 - остановлено, -1 - ошибка связи, -2 - ошибка файла (текст в err) */
static int fetch(Row *r, const WCHAR *part, DWORD have, WCHAR *err, int errmax)
{
    static unsigned char buf[32768];
    HttpResp resp; HANDLE f; DWORD t0, tshow = 0, tawake = 0, tlog, tgap, gap = 0, start, wr; int k;
    logw(L"%s: %s с %u КБ из %u", r->name, have ? L"продолжаю" : L"качаю", (unsigned)(have / 1024), (unsigned)(r->rsize / 1024));
    if (http_open(r->url, have, &resp, err, errmax)) return g_stop ? 0 : -1;
    net_result();
    if (have && resp.status != 206) { logw(L"%s: сервер отдаёт файл только с начала", r->name); have = 0; }
    else if (have && resp.range_from != (long long)have) { http_close(); DeleteFileW(part); wfmt(err, errmax, T(L"сервер продолжил не с того места, качаю заново", L"the server resumed at the wrong place, starting over", L"Server setzte an falscher Stelle fort, Neustart")); return -1; }
    f = CreateFileW(part, GENERIC_WRITE, 0, 0, have ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) { http_close(); wfmt(err, errmax, T(L"не открыть файл (ошибка %u)", L"cannot open the file (error %u)", L"Datei lässt sich nicht öffnen (Fehler %u)"), (unsigned)GetLastError()); return -2; }
    if (have) SetFilePointer(f, (LONG)have, 0, FILE_BEGIN);
    t0 = tlog = tgap = GetTickCount(); start = have;
    if (net_wait_s == STALL_WAIT) net_wait_s = STALL_BODY;
    net_diag(L"начало"); net_diag_on = 1;
    for (;;) {
        DWORD now;
        if (g_stop) break;
        k = http_read(&resp, buf, sizeof buf);
        if (k == 0) break;
        if (k < 0) { http_close(); CloseHandle(f); if (g_stop) return 0; wfmt(err, errmax, T(L"обрыв связи на %M (%s)", L"connection lost at %M (%s)", L"Verbindung bei %M abgebrochen (%s)"), (unsigned)have, net_io_note()); return -1; }
        if (!WriteFile(f, buf, (DWORD)k, &wr, 0) || wr != (DWORD)k) { http_close(); CloseHandle(f); wfmt(err, errmax, T(L"ошибка записи (мало места?)", L"write error (disk full?)", L"Schreibfehler (Speicher voll?)")); return -2; }
        have += (DWORD)k;
        now = GetTickCount();
        if (now - tgap > gap) gap = now - tgap;
        tgap = now;
        if (now - tshow > 500) {
            unsigned sp = (unsigned)((unsigned long long)(have - start) * 1000 / (now - t0 + 1));
            int pct = (int)((unsigned long long)have * 1000 / (r->rsize ? r->rsize : 1));
            tshow = now; g_progress = pct;
            wfmt(r->busy, 64, T(L"загрузка %d%%", L"downloading %d%%", L"Download %d%%"), pct / 10);
            wcpy(g_status, L"");
            wfmt(g_status, 400, T(L"%s: %M из %M, %u КБ/с%s", L"%s: %M of %M, %u KB/s%s", L"%s: %M von %M, %u KB/s%s"), r->name, (unsigned)have, (unsigned)r->rsize, sp / 1024, L"");
            if (sp) { WCHAR t[60]; wfmt(t, 60, T(L", осталось ~%u мин", L", ~%u min left", L", noch ~%u min"), (unsigned)((r->rsize - have) / sp / 60 + 1)); wcat(g_status, t); }
            refresh();
        }
        if (now - tlog > 30000) { tlog = now; logw(L"%s: %u КБ, в среднем %u КБ/с, самая долгая пауза %u мс", r->name, (unsigned)(have / 1024), (unsigned)((unsigned long long)(have - start) * 1000 / (now - t0 + 1) / 1024), (unsigned)gap); gap = 0; }
        if (now - tawake > 20000) { tawake = now; SystemIdleTimerReset(); }
    }
    http_close(); CloseHandle(f);
    if (g_stop) return 0;
    if (have < r->rsize) { wfmt(err, errmax, T(L"сервер прервал передачу", L"the server broke off the transfer", L"Server hat die Übertragung abgebrochen")); return -1; }
    return 1;
}

/* Поставить part на место target; прежний target - в backup (более старая копия удаляется). */
static int swap_in(Row *r, const WCHAR *part, const WCHAR *target, const WCHAR *backup)
{
    if (file_exists(target)) {
        HANDLE h = CreateFileW(target, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        if (h == INVALID_HANDLE_VALUE) { wcpy(r->err, T(L"скачана, но файл занят: закройте СитиГид и нажмите «Скачать»", L"downloaded, but the file is in use: close CityGuide and press \"Download\"", L"geladen, aber die Datei ist belegt: CityGuide schließen und \"Laden\" drücken")); return 0; }
        CloseHandle(h);
        if (file_exists(backup)) DeleteFileW(backup);          /* более старая копия больше не нужна */
        if (!MoveFileW(target, backup)) { wfmt(r->err, 200, T(L"не удалось переместить в резерв (ошибка %u)", L"could not move to backup (error %u)", L"Sicherung fehlgeschlagen (Fehler %u)"), (unsigned)GetLastError()); return 0; }
    }
    if (!MoveFileW(part, target)) {
        DWORD e = GetLastError();
        if (!file_exists(target) && file_exists(backup)) MoveFileW(backup, target);   /* вернуть как было */
        wfmt(r->err, 200, T(L"не удалось установить (ошибка %u)", L"could not install (error %u)", L"Installation fehlgeschlagen (Fehler %u)"), (unsigned)e);
        return 0;
    }
    return 1;
}
static int install(Row *r, const WCHAR *part, const WCHAR *target, const WCHAR *backup, const char *md5, int lite)
{
    char m[33];
    afmt(m, 33, "%s", md5);
    if (!swap_in(r, part, target, backup)) return 0;
    md5_remember(target, m, lite);
    r->installed = 1; r->lsize = file_size(target); afmt(r->lmd5, 33, "%s", m); r->lite = lite;
    r->busy[0] = 0; r->err[0] = 0;
    save_settings();
    logw(L"%s: установлена%s, старая версия в резерве", r->name, lite ? L" оптимизированная" : L"");
    return 1;
}

/* ---------------- оптимизация */
static void lite_prog(unsigned d, unsigned t)
{
    int pct = (int)((unsigned long long)d * 1000 / (t ? t : 1));
    g_progress = pct;
    if (g_cur) wfmt(g_cur->busy, 64, T(L"оптимизация %d%%", L"optimizing %d%%", L"Optimierung %d%%"), pct / 10);
    refresh();
}
/* 1 - готово в out, 0 - остановлено, -1 - ошибка (текст в r->err) */
static int make_lite(Row *r, const WCHAR *src, const WCHAR *out, DWORD srcsize, const WCHAR *backup)
{
    WCHAR err[200]; int fm = disk_free_mb(g_backupdir); DWORD t0;
    if (fm >= 0 && (unsigned)fm < srcsize / 1048576 + 4 && file_exists(backup)) { DeleteFileW(backup); fm = disk_free_mb(g_backupdir); }
    if (fm >= 0 && (unsigned)fm < srcsize / 1048576 + 4) { wfmt(r->err, 200, T(L"мало места для оптимизации: нужно %M", L"not enough space for optimizing: %M needed", L"zu wenig Platz zum Optimieren: %M nötig"), (unsigned)srcsize); return -1; }
    g_cur = r; wcpy(r->busy, T(L"оптимизация…", L"optimizing…", L"wird optimiert…")); r->err[0] = 0; g_progress = 0; refresh();
    status(T(L"%s: оптимизация карты, это займёт несколько минут…", L"%s: optimizing the map, this takes a few minutes…", L"%s: Karte wird optimiert, das dauert einige Minuten…"), r->name);
    t0 = GetTickCount();
    if (lite_convert(src, out, &g_stop, lite_prog, err, 200)) {
        g_cur = 0; r->busy[0] = 0; g_progress = -1;
        if (g_stop) return 0;
        wfmt(r->err, 200, T(L"не удалось оптимизировать: %s", L"optimizing failed: %s", L"Optimierung fehlgeschlagen: %s"), err); logw(L"%s: %s", r->name, r->err);
        return -1;
    }
    g_cur = 0; g_progress = -1;
    logw(L"%s: оптимизирована за %u с: %M -> %M, в памяти %M -> %M, убрано копий зданий %u, секций %u (менять нечего %u, не разобрано %u)", r->name,
         (unsigned)((GetTickCount() - t0) / 1000), g_ls.size0, g_ls.size1, g_ls.raw0, g_ls.raw1, g_ls.dup, g_ls.done, g_ls.same, g_ls.kept);
    return 1;
}
/* оптимизировать уже установленную актуальную карту */
static int lite_one(Row *r)
{
    WCHAR target[MAX_PATH], backup[MAX_PATH], lp[MAX_PATH], f[64]; HANDLE h; int k;
    a2w(f, r->file, 64); path_join(target, g_mapsdir, f); path_join(backup, g_backupdir, f);
    wcpy(lp, backup); wcat(lp, L".lite");
    h = CreateFileW(target, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) { wcpy(r->err, T(L"файл занят: закройте СитиГид и нажмите «Скачать»", L"file in use: close CityGuide and press \"Download\"", L"Datei belegt: CityGuide schließen und \"Laden\" drücken")); return 0; }
    CloseHandle(h);
    k = make_lite(r, target, lp, r->lsize, backup);
    if (k <= 0) return 0;
    return install(r, lp, target, backup, r->lmd5, L_OPT);
}

/* ---------------- камеры */
static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned rd32u(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
/* Достать *.bkm (или единственный файл) из zip. Возвращает длину и malloc-буфер в *out, -1 - ошибка. */
static int unzip_bkm(const unsigned char *z, int n, unsigned char **out)
{
    int i, eocd = -1, p, cnt, found = -1; unsigned method = 0, csize = 0, usize = 0, loff = 0;
    for (i = n - 22; i >= 0 && i >= n - 65557; i--) if (rd32u(z + i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) return -1;
    cnt = (int)rd16(z + eocd + 10); p = (int)rd32u(z + eocd + 16);
    for (i = 0; i < cnt; i++) {
        unsigned nl, xl, cl; const unsigned char *nm;
        if (p < 0 || p + 46 > n || rd32u(z + p) != 0x02014b50) return -1;
        nl = rd16(z + p + 28); xl = rd16(z + p + 30); cl = rd16(z + p + 32); nm = z + p + 46;
        if (p + 46 + (int)nl > n) return -1;
        if ((nl >= 4 && nm[nl - 4] == '.' && (((nm[nl - 3] | 32) == 'b' && (nm[nl - 2] | 32) == 'k' && (nm[nl - 1] | 32) == 'm') || ((nm[nl - 3] | 32) == 't' && (nm[nl - 2] | 32) == 'x' && (nm[nl - 1] | 32) == 't'))) || (cnt == 1 && nl && nm[nl - 1] != '/')) {
            method = rd16(z + p + 10); csize = rd32u(z + p + 20); usize = rd32u(z + p + 24); loff = rd32u(z + p + 42); found = i; break;
        }
        p += 46 + (int)(nl + xl + cl);
    }
    if (found < 0 || usize > 32 * 1024 * 1024 || (int)loff < 0 || (int)loff + 30 > n || rd32u(z + loff) != 0x04034b50) return -1;
    p = (int)(loff + 30 + rd16(z + loff + 26) + rd16(z + loff + 28));
    if (p < 0 || csize > (unsigned)(n - p)) return -1;
    *out = (unsigned char *)malloc(usize + 1);
    if (!*out) return -1;
    if (method == 0 && csize == usize) memcpy(*out, z + p, usize);
    else if (method != 8 || zl_inflate(z + p, (int)csize, *out, (int)usize, 1) != (int)usize) { free(*out); *out = 0; return -1; }
    return (int)usize;
}
/* распаковать gzip: OpenSpeedcam отдаёт выгрузку сжатой, хотя его об этом не просят; длина или -1 */
static int ungzip(const unsigned char *z, int n, unsigned char **out)
{
    int p = 10, k; unsigned usize, c = 0xFFFFFFFFu, fl;
    if (n < 18 || z[0] != 0x1F || z[1] != 0x8B || z[2] != 8) return -1;
    fl = z[3];
    if (fl & 4) p += 2 + (int)rd16(z + p);
    if (fl & 8) { while (p < n && z[p]) p++; p++; }
    if (fl & 16) { while (p < n && z[p]) p++; p++; }
    if (fl & 2) p += 2;
    usize = rd32u(z + n - 4);
    if (p > n - 8 || usize > 32 * 1024 * 1024) return -1;
    *out = (unsigned char *)malloc(usize + 1);
    if (!*out) return -1;
    if (zl_inflate(z + p, n - 8 - p, *out, (int)usize, 1) == (int)usize) {
        unsigned i;
        for (i = 0; i < usize; i++) for (c ^= (*out)[i], k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
        if (~c == rd32u(z + n - 8)) return (int)usize;
    }
    free(*out); *out = 0; return -1;
}
/* скачать ответ в файл; 1 - да, 0 - остановлено, -1 - ошибка */
static int dl_to_file(Row *r, const char *url, const char *body, const WCHAR *path, WCHAR *err, int errmax)
{
    static unsigned char buf[32768];
    HttpResp resp; HANDLE f; DWORD have = 0, wr, tshow = 0, tawake = 0; int k;
    if (http_request(url, 0, body, 0, &resp, err, errmax)) return g_stop ? 0 : -1;
    f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) { http_close(); wfmt(err, errmax, T(L"не создать файл (ошибка %u)", L"cannot create the file (error %u)", L"Datei lässt sich nicht anlegen (Fehler %u)"), (unsigned)GetLastError()); return -1; }
    for (;;) {
        DWORD now;
        if (g_stop) break;
        k = http_read(&resp, buf, sizeof buf);
        if (k == 0) break;
        if (k < 0) { http_close(); CloseHandle(f); if (g_stop) return 0; wfmt(err, errmax, T(L"обрыв связи на %u КБ", L"connection lost at %u KB", L"Verbindung bei %u KB abgebrochen"), (unsigned)(have / 1024)); return -1; }
        if (!WriteFile(f, buf, (DWORD)k, &wr, 0) || wr != (DWORD)k) { http_close(); CloseHandle(f); wfmt(err, errmax, T(L"ошибка записи (мало места?)", L"write error (disk full?)", L"Schreibfehler (Speicher voll?)")); return -1; }
        have += (DWORD)k;
        if (have > 64u * 1024 * 1024) { http_close(); CloseHandle(f); wfmt(err, errmax, T(L"слишком большой файл", L"file too large", L"Datei zu groß")); return -1; }
        now = GetTickCount();
        if (now - tshow > 500) { tshow = now; wfmt(r->busy, 64, T(L"загрузка %u КБ", L"downloading %u KB", L"Download %u KB"), (unsigned)(have / 1024)); refresh(); }
        if (now - tawake > 20000) { tawake = now; SystemIdleTimerReset(); }
    }
    http_close(); CloseHandle(f);
    if (!g_stop) logw(L"камеры: скачано %u КБ", (unsigned)((have + 1023) / 1024));
    return g_stop ? 0 : 1;
}

static void json_str(char *d, int max, const char *s)
{
    int n = 0;
    while (*s && n < max - 8) {
        unsigned char c = (unsigned char)*s++;
        if (c == '"' || c == '\\') { d[n++] = '\\'; d[n++] = (char)c; }
        else if (c < 0x20) { d[n++] = '\\'; d[n++] = 'u'; d[n++] = '0'; d[n++] = '0'; d[n++] = "0123456789abcdef"[c >> 4]; d[n++] = "0123456789abcdef"[c & 15]; }
        else d[n++] = (char)c;
    }
    d[n] = 0;
}

/* выгрузка базы с openspeedcam.net в файл (формат PocketGis); 1/0/-1 как dl_to_file */
static int osc_download(Row *r, const WCHAR *path, WCHAR *err, int errmax)
{
    static char body[1024]; char l[300], pw[300], cc[200], cl[64], *d; int n = 0, k; SYSTEMTIME t;
    const char *p;
    if (!g_oscpass[0]) { wfmt(err, errmax, T(L"в ini не заполнен oscpassword=", L"oscpassword= is empty in the ini", L"oscpassword= in der ini ist leer")); return -1; }
    logw(L"камеры: вход на OpenSpeedcam…");
    net_cookies_clear();
    json_str(l, sizeof l, g_osclogin); json_str(pw, sizeof pw, g_oscpass);
    afmt(body, sizeof body, "{\"login\":\"%s\",\"password\":\"%s\"}", l, pw);
    wcpy(r->busy, T(L"вход на OpenSpeedcam…", L"signing in to OpenSpeedcam…", L"Anmeldung bei OpenSpeedcam…")); refresh();
    d = http_post_all(osc_url("/api/auth/login"), body, &n, err, errmax);
    memset(body, 0, sizeof body); memset(pw, 0, sizeof pw);
    if (!d) {
        if (g_stop) return 0;
        if (net_last_status >= 400 && net_last_status < 500) wfmt(err, errmax, T(L"неверный логин или пароль (HTTP %d)", L"wrong login or password (HTTP %d)", L"Login oder Passwort falsch (HTTP %d)"), net_last_status);
        return -1;
    }
    free(d); logw(L"камеры: вход на OpenSpeedcam выполнен");
    /* страны: "RU,BY" -> ["RU","BY"] */
    cc[0] = 0; k = 0;
    osc_countries(cl, sizeof cl);
    for (p = cl; *p && k < 5; ) {
        char c2[8]; int m = 0;
        while (*p == ',' || *p == ' ' || *p == ';') p++;
        while (*p && *p != ',' && *p != ' ' && *p != ';' && m < 7) { if ((*p >= 'A' && *p <= 'Z')) c2[m++] = *p; p++; }
        c2[m] = 0;
        if (m == 2) { afmt(cc + strlen(cc), (int)(sizeof cc - strlen(cc)), "%s\"%s\"", k ? "," : "", c2); k++; }
    }
    if (!k) afmt(cc, sizeof cc, "\"RU\"");
    GetLocalTime(&t);
    /* PocketGis: в отличие от Navitel сохраняет название типа (муляж и видеоконтроль не сливаются со
       стационарной камерой), модель комплекса и дистанцию предупреждения; без id точек - ~6,5 МБ на Россию.
       Засады - только подтверждённые за 2 года. Посты ДПС не берём: СитиГид назвал бы их мобильной камерой. */
    afmt(body, sizeof body, "{\"format\":\"PocketGis\",\"rating\":0,\"country\":[%s],"
         "\"types\":[\"static_cam\",\"control_cam_red\",\"speed_cam\",\"mobile_ambush\",\"traffic_control_ot\"],"
         "\"selectMiddlePoints\":false,\"withIdPoint\":false,\"extended\":false,\"saveToUserExport\":false,\"userExportName\":\"\","
         "\"confirmed\":\"%u-%s%u-%s%u\",\"selectOnlyConfirmed\":true}",
         cc, (unsigned)(t.wYear - 2), t.wMonth < 10 ? "0" : "", (unsigned)t.wMonth, t.wDay < 10 ? "0" : "", (unsigned)(t.wMonth == 2 && t.wDay == 29 ? 28 : t.wDay));
    wcpy(r->busy, T(L"выгрузка OpenSpeedcam…", L"OpenSpeedcam export…", L"OpenSpeedcam-Export…")); refresh();
    status(T(L"Выгрузка камер с OpenSpeedcam (%a)…", L"Exporting cameras from OpenSpeedcam (%a)…", L"Blitzer werden von OpenSpeedcam geholt (%a)…"), cl);
    return dl_to_file(r, osc_url("/api/export/"), body, path, err, errmax);
}

static int files_same(const WCHAR *a, const WCHAR *b)
{
    static unsigned char x[8192], y[8192]; HANDLE fa, fb; DWORD ra, rb; int same = 1;
    fa = CreateFileW(a, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (fa == INVALID_HANDLE_VALUE) return 0;
    fb = CreateFileW(b, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (fb == INVALID_HANDLE_VALUE) { CloseHandle(fa); return 0; }
    if (GetFileSize(fa, 0) != GetFileSize(fb, 0)) same = 0;
    while (same) {
        if (!ReadFile(fa, x, sizeof x, &ra, 0) || !ReadFile(fb, y, sizeof y, &rb, 0) || ra != rb || memcmp(x, y, ra)) { same = 0; break; }
        if (!ra) break;
    }
    CloseHandle(fa); CloseHandle(fb);
    return same;
}

/* начало ответа сервера словами (UTF-8 или cp1251) - показать и записать в журнал, если это не файл камер */
static void answer_text(WCHAR *d, int max, const unsigned char *p, int n)
{
    int i, k = 0, u8 = 1, sp = 1;
    for (i = 0; i < n && i < 400 && u8; i++) {
        int m = p[i] < 0x80 ? 0 : (p[i] & 0xE0) == 0xC0 ? 1 : (p[i] & 0xF0) == 0xE0 ? 2 : -1;
        if (m < 0) u8 = 0;
        while (m-- > 0 && i + 1 < n) if ((p[++i] & 0xC0) != 0x80) { u8 = 0; break; }
    }
    for (i = 0; i < n && k < max - 1; i++) {
        unsigned c = p[i];
        if (u8 && c >= 0xE0) { if (i + 2 >= n) break; c = (c & 15) << 12 | (p[i + 1] & 63) << 6 | (p[i + 2] & 63); i += 2; }
        else if (u8 && c >= 0xC0) { if (i + 1 >= n) break; c = (c & 31) << 6 | (p[i + 1] & 63); i++; }
        else if (c >= 0xC0) c = 0x410 + c - 0xC0;
        else if (c == 0xA8 || c == 0xB8) c = c == 0xA8 ? 0x401 : 0x451;
        else if (c >= 0x7F) c = '?';
        if (c <= ' ') { if (sp) continue; c = ' '; sp = 1; } else sp = 0;
        d[k++] = (WCHAR)c;
    }
    d[k] = 0;
}
static int has_bar(const unsigned char *p, int n) { while (n-- > 0) if (*p++ == '|') return 1; return 0; }
/* привести скачанный файл к SpeedCam.bkm (part); число камер (0 - неизвестно) или -1 */
static int cam_prepare(const WCHAR *dl, const WCHAR *part, WCHAR *err, int errmax)
{
    static unsigned char head[4096]; HANDLE f; DWORD n = 0, size; int i, gz;
    f = CreateFileW(dl, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) { wfmt(err, errmax, T(L"не открыть скачанный файл", L"cannot open the downloaded file", L"geladene Datei lässt sich nicht öffnen")); return -1; }
    size = GetFileSize(f, 0);
    ReadFile(f, head, sizeof head, &n, 0);
    gz = n >= 3 && head[0] == 0x1F && head[1] == 0x8B && head[2] == 8;
    if (gz || (n >= 4 && !memcmp(head, "PK\3\4", 4))) {        /* zip или gzip: распаковать и записать на место dl */
        unsigned char *z = (unsigned char *)malloc(size), *u = 0; DWORD rd = 0, wr; int un;
        if (!z) { CloseHandle(f); wfmt(err, errmax, T(L"нет памяти для zip", L"out of memory for the zip", L"zu wenig Speicher für die zip")); return -1; }
        SetFilePointer(f, 0, 0, FILE_BEGIN); ReadFile(f, z, size, &rd, 0); CloseHandle(f);
        un = rd != size ? -1 : gz ? ungzip(z, (int)size, &u) : unzip_bkm(z, (int)size, &u);
        free(z);
        if (un < 0) { wfmt(err, errmax, T(L"не удалось распаковать файл камер", L"could not unpack the camera file", L"Blitzerdatei lässt sich nicht entpacken")); return -1; }
        logw(L"камеры: распаковано %u -> %u байт", (unsigned)size, (unsigned)un);
        f = CreateFileW(dl, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (f == INVALID_HANDLE_VALUE || !WriteFile(f, u, (DWORD)un, &wr, 0) || wr != (DWORD)un) { if (f != INVALID_HANDLE_VALUE) CloseHandle(f); free(u); wfmt(err, errmax, T(L"ошибка записи (мало места?)", L"write error (disk full?)", L"Schreibfehler (Speicher voll?)")); return -1; }
        CloseHandle(f); free(u);
        return cam_prepare(dl, part, err, errmax);
    }
    CloseHandle(f);
    i = 0; while (i < (int)n && (head[i] == ' ' || head[i] == '\r' || head[i] == '\n' || head[i] == '\t' || head[i] == 0xEF || head[i] == 0xBB || head[i] == 0xBF)) i++;
    { WCHAR a[160]; answer_text(a, 160, head + i, (int)n - i); logw(L"камеры: ответ %u байт, начало: %s", (unsigned)size, a); }
    if (i >= (int)n) { wfmt(err, errmax, T(L"пустой файл", L"empty file", L"leere Datei")); return -1; }
    if (head[i] == '<' || head[i] == '{') { wfmt(err, errmax, T(L"вместо файла камер пришла страница (%a)", L"got a page instead of a camera file (%a)", L"statt der Blitzerdatei kam eine Seite (%a)"), head[i] == '{' ? "JSON" : "HTML"); return -1; }
    if (cams_is_navitel(head + i, (int)n - i)) return cams_convert(dl, part, err, errmax);
    if (head[i] >= '0' && head[i] <= '9' && has_bar(head + i, (int)n - i)) {   /* уже SpeedCam.bkm */
        DeleteFileW(part);
        if (g_ncbox) return cams_filter_bkm(dl, part, err, errmax);
        if (!MoveFileW(dl, part)) { wfmt(err, errmax, T(L"ошибка перемещения файла (%u)", L"could not move the file (%u)", L"Datei lässt sich nicht verschieben (%u)"), (unsigned)GetLastError()); return -1; }
        return 0;
    }
    { WCHAR a[60]; answer_text(a, 60, head + i, (int)n - i);
      wfmt(err, errmax, T(L"вместо файла камер пришло «%s»", L"got \"%s\" instead of a camera file", L"statt der Blitzerdatei kam \"%s\""), a); }
    return -1;
}

/* границы карты из заголовка .cgnet: таблица слоёв, у каждого прямоугольник
   в единицах 2^32/360 градуса (x - долгота, y - широта); берём объединение непустых */
static int map_box(const WCHAR *path, CamBox *b)
{
    static unsigned char h[8192]; HANDLE f; DWORD n = 0; unsigned lo, nl, i; int any = 0;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return 0;
    ReadFile(f, h, sizeof h, &n, 0); CloseHandle(f);
    if (n < 64 || memcmp(h, "PMGC", 4)) return 0;
    memcpy(&lo, h + 32, 4); memcpy(&nl, h + 36, 4);
    if (nl > 200 || lo + nl * 36 > n) return 0;
    for (i = 0; i < nl; i++) {
        int v[4], k;
        memcpy(v, h + lo + i * 36 + 16, 16);
        if (v[2] <= v[0] || v[3] <= v[1]) continue;
        for (k = 0; k < 4; k++) v[k] = (int)(((long long)v[k] * 360000000LL) >> 32);   /* -> миллионные доли градуса */
        if (!any || v[0] < b->x0) b->x0 = v[0];
        if (!any || v[1] < b->y0) b->y0 = v[1];
        if (!any || v[2] > b->x1) b->x1 = v[2];
        if (!any || v[3] > b->y1) b->y1 = v[3];
        any = 1;
    }
    return any;
}
/* область для камер: отмеченные установленные карты (кроме обзорной) с запасом 0,05° */
static void cam_boxes(void)
{
    int i; WCHAR p[MAX_PATH], f[48];
    g_ncbox = 0;
    if (!g_cam_area) return;
    for (i = 0; i < nrows && g_ncbox < CAM_MAXBOX; i++) {
        Row *r = &rows[i]; CamBox b;
        if (r->cam || !r->selected || is_ovrv(r->code)) continue;
        a2w(f, r->file, 48); path_join(p, g_mapsdir, f);
        if (!map_box(p, &b)) continue;
        b.x0 -= 50000; b.y0 -= 50000; b.x1 += 50000; b.y1 += 50000;
        g_cbox[g_ncbox++] = b;
        logw(L"камеры: область %a %d.%d-%d.%d в.д., %d.%d-%d.%d с.ш.", r->code,
             b.x0 / 1000000, b.x0 / 100000 % 10, b.x1 / 1000000, b.x1 / 100000 % 10, b.y0 / 1000000, b.y0 / 100000 % 10, b.y1 / 1000000, b.y1 / 100000 % 10);
    }
    if (!g_ncbox) logw(L"камеры: нет отмеченных установленных карт - берутся все");
}

/* 1 - обновлён, 2 - без изменений, 0 - ошибка/остановлено. Итог словами - в строке камер и в g_cammsg */
static int cam_update(Row *r)
{
    WCHAR err[200], err1[200], target[MAX_PATH], backup[MAX_PATH], part[MAX_PATH], dl[MAX_PATH];
    const WCHAR *src = 0; int k = -1, cnt, rc = 0, from = cam_src();
    r->err[0] = r->note[0] = err1[0] = 0; r->warn = 0;
    if (!g_osclogin[0] && !cam_has_url()) {
        wcpy(r->err, T(L"нет источника: впишите логин и пароль OpenSpeedcam в настройках", L"no source: enter the OpenSpeedcam login and password in the settings", L"keine Quelle: OpenSpeedcam-Login und Passwort in den Einstellungen eintragen"));
        wfmt(g_cammsg, 300, T(L"Камеры НЕ обновлены: %s. ", L"Cameras NOT updated: %s. ", L"Blitzer NICHT aktualisiert: %s. "), r->err); logw(L"камеры: %s", r->err);
        return 0;
    }
    if (!from) {        /* нет входа на OSC, а встроенная ссылка - только Россия */
        char cc[64]; osc_countries(cc, sizeof cc);
        if (cc[0]) wcpy(r->err, T(L"без входа на OpenSpeedcam есть только камеры России (логин - в настройках)", L"without an OpenSpeedcam login only Russia is available (login is in the settings)", L"ohne OpenSpeedcam-Anmeldung nur Russland verfügbar (Login in den Einstellungen)"));
        else wcpy(r->err, cam_why());
        wfmt(g_cammsg, 300, T(L"Камеры НЕ обновлены: %s. ", L"Cameras NOT updated: %s. ", L"Blitzer NICHT aktualisiert: %s. "), r->err); logw(L"камеры: %s", r->err);
        return 0;
    }
    cam_boxes();
    path_join(target, g_mapsdir, L"SpeedCam.bkm"); path_join(backup, g_backupdir, L"SpeedCam.bkm");
    wcpy(part, backup); wcat(part, L".part"); wcpy(dl, backup); wcat(dl, L".dl");
    if (from & 1) {
        k = osc_download(r, dl, err, 200);
        if (k == 0) goto stopped;
        if (k > 0) { r->busy[0] = 0; k = cam_prepare(dl, part, err, 200); if (k >= 0) src = L"OpenSpeedcam"; }
        if (!src) { wfmt(err1, 200, L"OpenSpeedcam: %s", err); logw(L"камеры: %s", err1); }
    }
    if (!src && (from & 2)) {
        wcpy(r->busy, T(L"загрузка…", L"downloading…", L"Download…")); refresh();
        status(T(L"Загрузка файла камер…", L"Downloading the camera file…", L"Blitzerdatei wird geladen…"));
        k = dl_to_file(r, g_camurl, 0, dl, err, 200);
        if (k == 0) goto stopped;
        if (k > 0) { k = cam_prepare(dl, part, err, 200); if (k >= 0) src = T(L"ссылка", L"link", L"Link"); }
        if (!src) logw(L"камеры по ссылке: %s", err);
    }
    r->busy[0] = 0;
    DeleteFileW(dl);
    if (!src) {
        if (err1[0] && (from & 2)) wfmt(r->err, 200, T(L"%s; ссылка: %s", L"%s; link: %s", L"%s; Link: %s"), err1, err);
        else wcpy(r->err, err1[0] ? err1 : err);
        DeleteFileW(part);
        wfmt(g_cammsg, 300, T(L"Камеры НЕ обновлены: %s. ", L"Cameras NOT updated: %s. ", L"Blitzer NICHT aktualisiert: %s. "), r->err); logw(L"камеры: НЕ обновлены: %s", r->err);
        return 0;
    }
    cnt = k;
    if (g_ncbox) { logw(L"камеры: в области %u, вне области отброшено %u", g_cs.n, g_cs.outside); src = src[0] == 'O' ? T(L"OSC, мои регионы", L"OSC, my regions", L"OSC, meine Regionen") : T(L"ссылка, мои регионы", L"link, my regions", L"Link, meine Regionen"); }
    if (files_same(target, part)) { DeleteFileW(part); wfmt(r->note, 200, T(L"проверено, база не изменилась (%s)", L"checked, no changes (%s)", L"geprüft, keine Änderungen (%s)"), src); rc = 2; }
    else if (swap_in(r, part, target, backup)) {
        if (cnt > 0) wfmt(r->note, 200, T(L"обновлены сейчас, камер: %u (%s)", L"updated now, total %u (%s)", L"jetzt aktualisiert, gesamt %u (%s)"), (unsigned)cnt, src);
        else wfmt(r->note, 200, T(L"обновлены сейчас (%s)", L"updated now (%s)", L"jetzt aktualisiert (%s)"), src);
        rc = 1;
    }
    if (rc) {
        SYSTEMTIME t; GetLocalTime(&t);
        r->installed = 1; r->lsize = file_size(target);
        if (rc == 1) { r->ry = t.wYear; r->rm = t.wMonth; r->rd = t.wDay; }
        if (err1[0]) { wcat(r->note, L". "); wcat(r->note, err1); r->warn = 1; }     /* OSC не сработал, взяли запасной - показать почему */
        wfmt(g_cammsg, 300, T(L"Камеры %s. ", L"Cameras: %s. ", L"Blitzer: %s. "), r->note);
    } else wfmt(g_cammsg, 300, T(L"Камеры НЕ обновлены: %s. ", L"Cameras NOT updated: %s. ", L"Blitzer NICHT aktualisiert: %s. "), r->err);
    logw(L"камеры: %s", rc ? r->note : r->err);
    return rc;
stopped:
    r->busy[0] = 0; DeleteFileW(dl);
    wcpy(g_cammsg, T(L"Камеры не обновлены (остановлено). ", L"Cameras not updated (stopped). ", L"Blitzer nicht aktualisiert (gestoppt). ")); logw(L"камеры: остановлено");
    return 0;
}

static int update_one(Row *r)
{
    WCHAR part[MAX_PATH], target[MAX_PATH], backup[MAX_PATH], f[64], err[200]; int attempt, bad = 0, sure = 0; DWORD last = 0, tprog = GetTickCount();
    a2w(f, r->file, 64);
    path_join(target, g_mapsdir, f); path_join(backup, g_backupdir, f);
    wcpy(part, backup); wcat(part, L".part");
    if (file_size(backup) == r->rsize && file_size(part) != r->rsize) {      /* нужная карта уже лежит в резерве - не тратить трафик */
        char m[33];
        wcpy(r->busy, T(L"проверка MD5…", L"checking MD5…", L"MD5 wird geprüft…")); refresh();
        status(T(L"%s: проверяю копию из резерва…", L"%s: checking the backup copy…", L"%s: Sicherungskopie wird geprüft…"), r->name);
        if (md5_file(backup, m, &g_stop) == 0 && !strcmp(m, r->rmd5)) { DeleteFileW(part); sure = MoveFileW(backup, part) != 0; if (sure) logw(L"%s: эта версия нашлась в резерве, качать не нужно", r->name); }
        r->busy[0] = 0;
        if (g_stop) return 0;
    }
    /* Связь в машине пропадает надолго: попытки считаем только подряд без продвижения, а при обрывах
       связи не сдаёмся, пока не пройдёт 15 минут без единого нового килобайта. */
    for (attempt = 1; !g_stop && bad < 3; attempt++) {      /* bad - файл не читается, не пишется или не сошлась сумма */
        DWORD have = file_size(part); int fm, rc; char m[33];
        if (attempt > 6 && ((net_last_status >= 400 && net_last_status != 416) || GetTickCount() - tprog > 15 * 60 * 1000)) break;
        if (GetTickCount() - g_list_tick > 20 * 60 * 1000) load_list();      /* прямые ссылки Яндекса живут недолго */
        if (have == 0xFFFFFFFFu) have = 0;
        if (have > r->rsize) { DeleteFileW(part); have = 0; }
        fm = disk_free_mb(g_backupdir);
        if (fm >= 0 && (unsigned)fm < (r->rsize - have) / 1048576 + 2 && file_exists(backup)) { DeleteFileW(backup); fm = disk_free_mb(g_backupdir); }
        if (fm >= 0 && (unsigned)fm < (r->rsize - have) / 1048576 + 2) { wfmt(r->err, 200, T(L"мало места: нужно %M, свободно %u МБ", L"not enough space: %M needed, %u MB free", L"zu wenig Platz: %M nötig, %u MB frei"), (unsigned)(r->rsize - have), (unsigned)fm); return 0; }
        if (have < r->rsize) {
            wcpy(r->busy, T(L"загрузка…", L"downloading…", L"Download…")); r->err[0] = 0; refresh();
            net_wait_s = STALL_WAIT; g_fetching = 1;
#ifndef CGCE
            if (getenv("CGTEST_WAIT")) net_wait_s = atoi(getenv("CGTEST_WAIT"));
#endif
            rc = fetch(r, part, have, err, 200);
            g_fetching = 0; net_wait_s = 30; net_diag_on = 0;
            net_result();
            if (rc == 0) { r->busy[0] = 0; return 0; }
            if (rc < 0) {
                int i, moved = 0; DWORD now_have = file_size(part);
                if (rc == -2) bad++;
                if (net_last_status == 416) { DeleteFileW(part); logw(L"%s: докачать нельзя (HTTP 416 с %u КБ) - качаю заново", r->name, (unsigned)(have / 1024)); wcpy(err, T(L"докачать нельзя, качаю заново", L"cannot resume, starting over", L"Fortsetzen nicht möglich, Neustart")); }
                else if (now_have != 0xFFFFFFFFu && now_have > last) { attempt = 1; tprog = GetTickCount(); moved = net_last_status == 200 || net_last_status == 206; }
                last = now_have == 0xFFFFFFFFu || net_last_status == 416 ? 0 : now_have;
                logw(L"%s: %s, попытка %d", r->name, err, attempt);
                wfmt(r->err, 200, L"%s", err); r->busy[0] = 0;
                status(T(L"%s: %s, повтор…", L"%s: %s, retrying…", L"%s: %s, neuer Versuch…"), r->name, err);
                if (net_last_status == 403 || net_last_status == 404 || net_last_status == 410) load_list();
                for (i = moved && rc == -1 ? 9 : 0; i < 10 && !g_stop; i++) Sleep(500);     /* только что качалось - сразу заново */
                continue;
            }
        }
        wcpy(r->busy, T(L"проверка MD5…", L"checking MD5…", L"MD5 wird geprüft…")); refresh();
        status(T(L"%s: проверка контрольной суммы…", L"%s: verifying the checksum…", L"%s: Prüfsumme wird geprüft…"), r->name);
        if (sure) afmt(m, 33, "%s", r->rmd5);
        else if (md5_file(part, m, &g_stop)) { if (g_stop) return 0; wcpy(r->err, T(L"ошибка чтения скачанного файла", L"cannot read the downloaded file", L"Lesefehler in der geladenen Datei")); bad++; continue; }
        if (strcmp(m, r->rmd5)) { DeleteFileW(part); wcpy(r->err, T(L"контрольная сумма не совпала, качаю заново", L"checksum mismatch, downloading again", L"Prüfsumme falsch, wird neu geladen")); logw(L"%s: MD5 не совпал", r->name); bad++; last = 0; continue; }
        r->err[0] = 0;
        if (g_lite) {
            WCHAR lp[MAX_PATH]; int k;
            wcpy(lp, backup); wcat(lp, L".lite");
            k = make_lite(r, part, lp, r->rsize, backup);
            if (k == 0) return 0;                         /* остановлено: скачанный файл остаётся, займёмся им в следующий раз */
            if (k > 0) { DeleteFileW(part); return install(r, lp, target, backup, m, L_OPT); }
            {   /* не удалось - ставим обычную карту, ошибку оставляем на виду */
                WCHAR e[200]; wcpy(e, r->err);
                k = install(r, part, target, backup, m, 0);
                if (k) wcpy(r->err, e);
                return k;
            }
        }
        return install(r, part, target, backup, m, 0);
    }
    return 0;
}

static void do_download(void)
{
    int i, ok = 0, fail = 0, lit = 0, queue = 0, cam = -1, listfail = 0;
    WCHAR msg[700]; Row *cr = 0;
    for (i = 0; i < nrows; i++) if (rows[i].cam) cr = &rows[i];
    wcpy(g_cammsg, cr && cr->selected ? T(L"Камеры не обновлялись. ", L"Cameras not updated. ", L"Blitzer nicht aktualisiert. ") : T(L"Камеры НЕ отмечены - не обновлялись. ", L"Cameras NOT selected - not updated. ", L"Blitzer NICHT markiert - nicht aktualisiert. "));
    logw(L"«Скачать»: оптимизация=%d, камеры: отмечены=%d, источник=%s, область=%s", g_lite, cr ? cr->selected : 0, cam_src() & 1 ? L"OpenSpeedcam" : cam_src() ? L"ссылка" : L"нет", g_cam_area ? L"мои карты" : L"все");
    if (!g_mapsdir[0] || !dir_exists(g_mapsdir)) { status(T(L"Папка карт не найдена", L"Map folder not found", L"Kartenordner nicht gefunden")); return; }
    if (!dir_exists(g_backupdir) && !CreateDirectoryW(g_backupdir, 0)) { status(T(L"Не удалось создать папку %s", L"Could not create the folder %s", L"Ordner %s konnte nicht angelegt werden"), g_backupdir); return; }
    /* сначала карты: границы новых карт нужны для отбора камер */
    if ((!g_list_ok || GetTickCount() - g_list_tick > 20 * 60 * 1000) && load_list()) listfail = 1;
    if (listfail && g_offline == 1) return;          /* сети нет - сказано в load_list */
    rows_hold();
    if (!listfail) {
        check_md5(1);
        if (g_stop) goto done;
        for (i = 0; i < nrows; i++) if (rows[i].selected && !rows[i].cam && (row_needs_dl(&rows[i]) || row_needs_lite(&rows[i]))) queue++;
        logw(L"к загрузке/оптимизации карт: %d", queue);
        for (i = 0; i < nrows && !g_stop; i++) {
            Row *r = &rows[i];
            if (!r->selected || r->cam) continue;
            if (row_needs_hdr(r)) fail++;          /* версию проверить не удалось - наугад не качаем, причина в строке */
            else if (row_needs_dl(r)) { if (update_one(r)) { ok++; if (r->lite) lit++; } else if (!g_stop) fail++; }
            else if (row_needs_lite(r)) { if (lite_one(r)) lit++; else if (!g_stop) fail++; }
            r->busy[0] = 0; refresh();
        }
    }
    for (i = 0; i < nrows && !g_stop; i++) if (rows[i].cam) {
        if (rows[i].selected) { cam = cam_update(&rows[i]); refresh(); }
        else logw(L"камеры: строка «Камеры» не отмечена - пропущены");
    }
done:
    g_progress = -1;
    msg[0] = 0;
    if (g_stop) wcat(msg, T(L"Остановлено, продолжится при следующем «Скачать». ", L"Stopped, \"Download\" will continue from here. ", L"Gestoppt, \"Laden\" setzt hier fort. "));
    if (listfail && g_offline) wcat(msg, T(L"Нет интернета. ", L"No internet. ", L"Kein Internet. "));
    if (listfail) wcat(msg, T(L"Список карт не загрузился. ", L"The map list was not loaded. ", L"Kartenliste wurde nicht geladen. "));
    else if (!queue && !fail && !g_stop) wcat(msg, T(L"Карты актуальны. ", L"Maps are up to date. ", L"Karten sind aktuell. "));
    if (ok) { WCHAR t[60]; wfmt(t, 60, T(L"Обновлено карт: %d. ", L"Maps updated: %d. ", L"Karten aktualisiert: %d. "), ok); wcat(msg, t); }
    if (lit) { WCHAR t[60]; wfmt(t, 60, T(L"Оптимизировано: %d. ", L"Optimized: %d. ", L"Optimiert: %d. "), lit); wcat(msg, t); }
    if (fail) { WCHAR t[60]; wfmt(t, 60, T(L"Карт с ошибками: %d. ", L"Maps with errors: %d. ", L"Karten mit Fehlern: %d. "), fail); wcat(msg, t); }
    wcat(msg, g_cammsg);
    if (ok || lit || cam == 1) wcat(msg, T(L"Перезапустите СитиГид.", L"Restart CityGuide.", L"CityGuide neu starten."));
    status(L"%s", msg);
}

/* ---------------- обновление самой программы (selfupd.c) */
static UpdInfo g_upd;
static volatile int g_updst;       /* 0 - ещё не проверяли, 1 - стоит последняя, 2 - есть новая, 3 - проверить не удалось */
static volatile int g_quiet;       /* идёт только эта проверка: любая другая команда её прерывает */
static DWORD g_after;              /* команда, ради которой прервали */
static int g_relaunch;             /* новая версия скачана: закрыться и уступить ей место */
static void upd_probe(void)
{
    WCHAR err[300]; UpdInfo u; int r, w = net_wait_s;
    if (g_stop) return;
    g_quiet = 1; if (g_wnd) PostMessageW(g_wnd, WM_QUIET, 0, 0);
    net_wait_s = 10; err[0] = 0;
    r = upd_check(&u, err, 300);
    net_wait_s = w;
    if (g_stop) return;             /* прервали: проверим после следующей загрузки списка */
    if (r > 0) g_upd = u;
    g_updst = r > 0 ? 2 : r ? 3 : 1;
}
static void upd_prog(unsigned d, unsigned t)
{
    static DWORD last; DWORD now = GetTickCount();
    if (now - last < 300 && d < t) return;
    last = now; g_progress = (int)(d * 100 / t) * 10;
    wfmt(g_status, 400, T(L"Обновление загрузчика: %u из %u КБ", L"Updating the downloader: %u of %u KB", L"Downloader wird aktualisiert: %u von %u KB"), d / 1024, t / 1024); refresh();
}
static void do_selfupd(void)
{
    WCHAR err[300]; int r;
    if (g_updst != 2) return;
    err[0] = 0; status(T(L"Скачиваю загрузчик %a…", L"Downloading version %a…", L"Version %a wird geladen…"), g_upd.ver);
    r = upd_fetch(&g_upd, &g_stop, upd_prog, err, 300);
    if (r > 0) { g_relaunch = 1; status(T(L"Перезапускаюсь…", L"Restarting…", L"Neustart…")); }
    else if (!r) status(T(L"Остановлено", L"Stopped", L"Gestoppt"));
    else status(T(L"Обновить загрузчик не удалось: %s. Работает прежняя версия.", L"Could not update the downloader: %s. The old version keeps working.", L"Aktualisierung fehlgeschlagen: %s. Die alte Version läuft weiter."), err);
}
enum { CMD_LIST = 1, CMD_DOWNLOAD = 2, CMD_MD5 = 3, CMD_UPDCHK = 4, CMD_UPD = 5 };
/* что будет сделано по «Скачать» */
static void ready_status(void)
{
    int i, dl = 0, li = 0, sel = 0; Row *cr = 0; WCHAR t[200]; char cl[8];
    if (!cty_list(cl, sizeof cl)) { status(T(L"Страны не выбраны. Откройте настройки (шестерёнка) и отметьте нужные.", L"No countries selected. Open the settings (gear) and choose.", L"Keine Länder gewählt. Einstellungen (Zahnrad) öffnen und auswählen.")); return; }
    for (i = 0; i < nrows; i++) { Row *r = &rows[i]; if (r->cam) cr = r; else if (r->selected) { sel++; if (row_needs_dl(r)) dl++; else if (row_needs_lite(r)) li++; } }
    if (dl) wfmt(t, 200, T(L"Карт к загрузке: %d.", L"Maps to download: %d.", L"Karten zu laden: %d."), dl); else if (!sel) wcpy(t, T(L"Отметьте нужные карты.", L"Select the maps you need.", L"Bitte Karten markieren.")); else wcpy(t, T(L"Карты актуальны.", L"Maps are up to date.", L"Karten sind aktuell."));
    if (li) { WCHAR u[60]; wfmt(u, 60, T(L" Оптимизировать: %d.", L" To optimize: %d.", L" Zu optimieren: %d."), li); wcat(t, u); }
    status(T(L"%s Камеры: %s. Начать - «Скачать».", L"%s Cameras: %s. Press \"Download\" to start.", L"%s Blitzer: %s. Start mit \"Laden\"."), t, !cr || !cr->selected ? T(L"НЕ отмечены, обновляться не будут", L"NOT selected, will not be updated", L"NICHT markiert, kein Update") : !cam_src() ? cam_why() : T(L"будут скачаны", L"will be downloaded", L"werden geladen"));
}
static DWORD g_cmd;                /* что делает рабочий поток */
static DWORD worker(void *arg)
{
    DWORD cmd = (DWORD)(uintptr_t)arg;
    if (cmd == CMD_LIST) { if (load_list() == 0) { rows_hold(); check_md5(g_auto); if (!g_stop) ready_status(); if (!g_auto && !g_updst) upd_probe(); } }
    else if (cmd == CMD_DOWNLOAD) do_download();
    else if (cmd == CMD_MD5) { rows_hold(); check_md5(0); if (!g_stop) ready_status(); }
    else if (cmd == CMD_UPDCHK) upd_probe();
    else if (cmd == CMD_UPD) do_selfupd();
    g_rowhold = 0; g_quiet = 0; g_busy = 0; g_progress = -1;
    if (g_wnd) PostMessageW(g_wnd, WM_WORKDONE, cmd, 0);
    return 0;
}
static void start(DWORD cmd)
{
    DWORD id;
    if (g_busy && g_quiet) { g_after = cmd; g_stop = 1; net_abort(); return; }      /* начнём, как только поток освободится (WM_WORKDONE) */
    if (g_busy) { status(T(L"Подождите: идёт предыдущая операция (или нажмите «Стоп»).", L"Please wait: the previous operation is running (or press \"Stop\").", L"Bitte warten: der vorige Vorgang läuft noch (oder \"Stopp\" drücken).")); return; }

    g_busy = 1; g_stop = 0; g_cmd = cmd;
    if (!CreateThread(0, 256 * 1024, worker, (void *)(uintptr_t)cmd, STACK_SIZE_PARAM_IS_A_RESERVATION, &id)) { g_busy = 0; status(T(L"Не удалось запустить поток", L"Could not start a thread", L"Thread konnte nicht gestartet werden")); }
    if (g_gobtn) SetWindowTextW(g_gobtn, g_busy ? T(L"Стоп", L"Stop", L"Stopp") : T(L"Скачать", L"Download", L"Laden"));
}

/* ================================================================ интерфейс */
enum { ID_UP = 101, ID_DOWN, ID_BACK, ID_FILTER, ID_RELOAD, ID_LITE, ID_CAMAREA, ID_GO, NBTN = 8 };
/* экраны: список; настройки (шестерёнка) и то, что открывается из них: страны, папка карт */
enum { SC_MAIN, SC_SET, SC_CTY, SC_DIR, SC_KB, SC_NEW, SC_BAK };       /* SC_KB - клавиатура для логина и пароля, SC_NEW - «Что нового» перед обновлением загрузчика, SC_BAK - удаление прежних версий карт */
static int new_h;                   /* высота этого текста */
static int g_scr, g_netbar;         /* g_netbar - полоса над списком: 1 - «Нет интернета», 2 - «Вышла новая версия» */
static int g_info;
static int bar_kind(void) { return g_scr != SC_MAIN || g_info ? 0 : g_offline ? 1 : g_updst == 2 && !g_auto && !g_relaunch && !(g_busy && (g_cmd == CMD_UPD || g_cmd == CMD_DOWNLOAD)) ? 2 : 0; }
#define B(id) btn[(id) - ID_UP]
static HWND btn[NBTN];
static HFONT fName, fInfo, fBtn, fHdr;
static RECT rcNet, rcList, rcHdr, rcStatus, rcBar, rcClose, rcInfo, rcMin, rcGear;
/* окно «i» - сведения об устройстве поверх списка */
static int g_info, info_off, ndi;
static DiLine di[DI_MAXL];
static DiLive g_live;
#define CPUHIST 60
static signed char cpuhist[CPUHIST];
static int ncpuhist;
static HFONT fSec;
#define INFO_LH 24
#define INFO_TOP (4 * INFO_LH + 14)      /* высота блока текущих значений над прокручиваемым списком */
static int RH = 64, offset, drag_y, drag_off, dragging, pressed;
static int vis[MAXROWS], nvis;

static void build_vis(void) { int i; nvis = 0; for (i = 0; i < nrows; i++) if (!g_only_sel || rows[i].selected || rows[i].cam) vis[nvis++] = i; }   /* камеры - не карта, фильтром не прячутся */
static void clamp(void)
{
    int max = nvis * RH - (rcList.bottom - rcList.top);
    if (offset > max) offset = max;
    if (offset < 0) offset = 0;
}
static HFONT mkfont(int h, int bold)
{
    LOGFONTW lf; memset(&lf, 0, sizeof lf);
    lf.lfHeight = -h; lf.lfWeight = bold ? FW_BOLD : FW_NORMAL; lf.lfCharSet = DEFAULT_CHARSET;
    return CreateFontIndirectW(&lf);
}
static void layout(HWND w)
{
    RECT rc; int W, H, bw = 200, top = 40, bottom = 44, g = 4, bh, i, bx;
    GetClientRect(w, &rc); W = rc.right; H = rc.bottom;
    RH = H < 400 ? 56 : 64;
    rcClose.left = W - 64; rcClose.top = 0; rcClose.right = W; rcClose.bottom = top;
    rcInfo.left = W - 64 - 46; rcInfo.top = 0; rcInfo.right = W - 64; rcInfo.bottom = top;
    rcMin.left = rcInfo.left - 46; rcMin.top = 0; rcMin.right = rcInfo.left; rcMin.bottom = top;
    rcGear.left = rcMin.left - 46; rcGear.top = 0; rcGear.right = rcMin.left; rcGear.bottom = top;
    rcHdr.left = 0; rcHdr.top = 0; rcHdr.right = rcGear.left - 4; rcHdr.bottom = top;
    g_netbar = bar_kind();
    rcNet.left = 0; rcNet.top = top; rcNet.right = W - bw - g; rcNet.bottom = top + (g_netbar == 1 ? 78 : g_netbar ? 58 : 0);
    rcList.left = 0; rcList.top = rcNet.bottom; rcList.right = W - bw - g; rcList.bottom = H - bottom;
    rcStatus.left = 0; rcStatus.top = H - bottom; rcStatus.right = W - bw - g; rcStatus.bottom = H;
    rcBar.left = W - bw; rcBar.top = H - bottom + 8; rcBar.right = W - g; rcBar.bottom = H - 8;
    bh = (H - top - bottom - g * (NBTN - 2)) / (NBTN - 2); bx = W - bw;
    MoveWindow(btn[0], bx, top + g, bw / 2 - g, bh, TRUE);
    MoveWindow(btn[1], bx + bw / 2, top + g, bw / 2 - g, bh, TRUE);
    for (i = ID_FILTER; i <= ID_GO; i++) MoveWindow(B(i), bx, top + g + (i - ID_FILTER + 1) * (bh + g), bw - g, bh, TRUE);
    /* «Готово» - на месте «Скачать» */
    MoveWindow(B(ID_BACK), bx, top + g + (g_scr >= SC_NEW ? ID_GO - ID_FILTER : ID_GO - ID_FILTER + 1) * (bh + g), bw - g, bh, TRUE);
    clamp();
}
static void update_filter_btn(void) { SetWindowTextW(B(ID_FILTER), g_only_sel ? T(L"Показать все", L"Show all", L"Alle zeigen") : T(L"Только отмеч.", L"Selected only", L"Nur markierte")); }
static void update_lite_btn(void) { SetWindowTextW(B(ID_LITE), g_lite ? T(L"Оптимизация: да", L"Optimize: yes", L"Optimieren: ja") : T(L"Оптимизация: нет", L"Optimize: no", L"Optimieren: nein")); }
static void update_camarea_btn(void) { SetWindowTextW(B(ID_CAMAREA), g_cam_area ? T(L"Камеры: мои карты", L"Cameras: my maps", L"Blitzer: Auswahl") : T(L"Камеры: вся страна", L"Cameras: country", L"Blitzer: Land")); }
static void update_go_btn(void) { SetWindowTextW(B(ID_GO), g_scr == SC_BAK ? T(L"Удалить", L"Delete", L"Löschen") : g_scr == SC_NEW ? T(L"Обновить", L"Update", L"Aktualisieren") : g_busy && !g_quiet ? T(L"Стоп", L"Stop", L"Stopp") : T(L"Скачать", L"Download", L"Laden")); }

/* выбор стран и папки карт поверх списка */
#define g_cpick (g_scr == SC_CTY)
static int cty_off, ncord, g_cty_apply, g_cty_first;   /* g_cty_apply - выбор сделан, ждём остановки потока; g_cty_first - открыт сам при первом запуске */
static signed char cord[MAXCTY];                        /* порядок показа: сначала отмеченные */
static char csel[MAXCTY];
static short cinst[MAXCTY], cmark[MAXCTY];
#define MAXDIRS 17
static WCHAR g_dirs[MAXDIRS][MAX_PATH];
static short dcnt[MAXDIRS];
static int ndirs, dsel = -1, g_dir_apply, g_dirpick;      /* g_dirpick - папок несколько или ни одной: показывать пункт «Папка карт» */
static int dl_busy(void) { return g_busy && g_cmd == CMD_DOWNLOAD; }
/* Прежние версии карт в резервной папке. Камеры и недокачанные файлы (.part) сюда не входят */
#define MAXBAK 100
static char bak_f[MAXBAK][64]; static DWORD bak_kb[MAXBAK], bak_all; static int nbak;       /* bak_all - КБ, вместе с непоместившимися; nbak - всего */
static void bak_scan(void)
{
    WCHAR p[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h;
    nbak = 0; bak_all = 0;
    if (!g_mapsdir[0]) return;
    path_join(p, g_backupdir, L"*.cgnet"); h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        DWORD kb = fd.nFileSizeLow / 1024 + fd.nFileSizeHigh * 4194304u;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (nbak < MAXBAK) { w2utf8(bak_f[nbak], fd.cFileName, 64); bak_kb[nbak] = kb; }
        nbak++; bak_all += kb;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
#define BAK_MB(kb) ((int)(((kb) + 1023) / 1024))
static void show_scr(int scr)
{
    int i;
    if (scr == SC_SET || scr == SC_BAK) bak_scan();
    g_scr = scr; cty_off = 0; layout(g_wnd);
    for (i = ID_UP; i <= ID_GO; i++) {
        int on = i == ID_BACK ? scr != SC_MAIN && scr != SC_KB : i <= ID_DOWN ? scr != SC_SET && scr != SC_KB : scr == SC_MAIN || (scr >= SC_NEW && i == ID_GO);
        ShowWindow(B(i), on ? SW_SHOW : SW_HIDE);
    }
    SetWindowTextW(B(ID_BACK), scr == SC_BAK ? T(L"Отмена", L"Cancel", L"Abbrechen") : scr == SC_NEW ? T(L"Позже", L"Later", L"Später") : T(L"Готово", L"Done", L"Fertig")); update_go_btn();
    InvalidateRect(g_wnd, 0, FALSE);
}
/* во время скачивания настройки не меняются: ими пользуется рабочий поток */
static int set_locked(void)
{
    if (!g_cty_apply && !g_dir_apply && !dl_busy()) return 0;
    status(T(L"Идёт загрузка: сначала нажмите «Стоп», потом меняйте настройки.", L"Download in progress: press \"Stop\" first, then change the settings.", L"Download läuft: erst \"Stopp\" drücken, dann Einstellungen ändern."));
    return 1;
}
static void update_btns(void)
{
    SetWindowTextW(btn[0], T(L"Вверх", L"Up", L"Auf")); SetWindowTextW(btn[1], T(L"Вниз", L"Down", L"Ab"));
    SetWindowTextW(B(ID_RELOAD), T(L"Обновить список", L"Refresh list", L"Liste neu laden")); SetWindowTextW(B(ID_BACK), T(L"Готово", L"Done", L"Fertig"));
    update_filter_btn(); update_lite_btn(); update_camarea_btn(); update_go_btn();
}
void app_lang(void)
{
    int i, old = g_lang;
    lang_load();
    if (g_lang == old || !btn[0]) return;
    EnterCriticalSection(&lock);
    for (i = 0; i < nrows; i++) if (rows[i].cam) rows[i].name = cam_name();      /* названия карт на всех языках русские, как в СитиГиде */
    LeaveCriticalSection(&lock);
    update_btns(); InvalidateRect(g_wnd, 0, FALSE);
}

static int info_view_h(void) { return rcList.bottom - rcList.top - INFO_TOP; }
static void info_clamp(void)
{
    int max = ndi * INFO_LH + 8 - info_view_h();
    if (info_off > max) info_off = max;
    if (info_off < 0) info_off = 0;
}
static void draw_info(HDC dc, HBRUSH white, HPEN line)
{
    RECT r; int i, y, kx = rcList.left + 12, vx = rcList.left + 196, gw = 180, gh = INFO_TOP - 20;
    WCHAR lk[4][40], lv[4][160]; POINT pt[CPUHIST]; RECT g;
    FillRect(dc, &rcList, white);
    /* текущие значения + график загрузки CPU за минуту */
    g.right = rcList.right - 12; g.left = g.right - gw; g.top = rcList.top + 10; g.bottom = g.top + gh;
    devinfo_live_text(&g_live, lk, lv);
    for (i = 0; i < 4; i++) {
        y = rcList.top + 6 + i * INFO_LH;
        SelectObject(dc, fSec); SetTextColor(dc, RGB(60, 60, 60));
        r.left = kx; r.top = y; r.right = vx - 6; r.bottom = y + INFO_LH; DrawTextW(dc, lk[i], -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, fInfo); SetTextColor(dc, i == 0 && g_live.cpu >= 80 ? RGB(200, 40, 40) : RGB(0, 0, 0));
        r.left = vx; r.right = g.left - 8; DrawTextW(dc, lv[i], -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | ELL);
    }
    {
        HBRUSH gb = CreateSolidBrush(RGB(245, 248, 245)); HPEN gp = CreatePen(PS_SOLID, 2, RGB(0, 140, 60)), fr = CreatePen(PS_SOLID, 1, RGB(170, 170, 170));
        FillRect(dc, &g, gb);
        SelectObject(dc, line);
        for (i = 1; i < 4; i++) { pt[0].x = g.left; pt[0].y = g.top + (g.bottom - g.top) * i / 4; pt[1].x = g.right; pt[1].y = pt[0].y; Polyline(dc, pt, 2); }
        if (ncpuhist > 1) {
            int k;
            for (k = 0; k < ncpuhist; k++) {
                pt[k].x = g.right - 1 - (ncpuhist - 1 - k) * (gw - 2) / (CPUHIST - 1);
                pt[k].y = g.bottom - 1 - cpuhist[k] * (gh - 2) / 100;
            }
            SelectObject(dc, gp); Polyline(dc, pt, ncpuhist);
        }
        SelectObject(dc, fr); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, g.left, g.top, g.right, g.bottom);
        SelectObject(dc, fHdr); SetTextColor(dc, RGB(120, 120, 120));
        r = g; r.left += 4; r.top += 1; r.bottom = r.top + 18; DrawTextW(dc, T(L"CPU, 1 мин", L"CPU, 1 min", L"CPU, 1 min"), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, GetStockObject(BLACK_PEN));
        DeleteObject(gb); DeleteObject(gp); DeleteObject(fr);
    }
    y = rcList.top + INFO_TOP - 3;
    SelectObject(dc, line); pt[0].x = rcList.left; pt[0].y = y; pt[1].x = rcList.right; pt[1].y = y; Polyline(dc, pt, 2);
    /* постоянные сведения - прокручиваются */
    info_clamp();
    for (i = info_off / INFO_LH; i < ndi; i++) {
        y = rcList.top + INFO_TOP + 4 + i * INFO_LH - info_off;
        if (y >= rcList.bottom) break;
        if (y < rcList.top + INFO_TOP - 2) continue;
        r.top = y; r.bottom = y + INFO_LH; r.right = rcList.right - 10;
        if (di[i].head) {
            SelectObject(dc, fSec); SetTextColor(dc, RGB(20, 90, 170));
            r.left = kx - 4; DrawTextW(dc, di[i].k, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | ELL);
        } else {
            SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90));
            r.left = kx + 8; r.right = vx - 6; DrawTextW(dc, di[i].k, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | ELL);
            SetTextColor(dc, RGB(0, 0, 0));
            r.left = di[i].k[0] ? vx : kx + 8; r.right = rcList.right - 10;
            DrawTextW(dc, di[i].v, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | ELL);
        }
    }
    {   /* полоса прокрутки */
        int lh = info_view_h(), tot = ndi * INFO_LH + 8, bh, by;
        if (tot > lh && lh > 0) {
            bh = lh * lh / tot; if (bh < 30) bh = 30;
            by = rcList.top + INFO_TOP + (lh - bh) * info_off / (tot - lh);
            r.left = rcList.right - 7; r.right = rcList.right - 2; r.top = by; r.bottom = by + bh;
            { HBRUSH sb = CreateSolidBrush(RGB(150, 150, 150)); FillRect(dc, &r, sb); DeleteObject(sb); }
        }
    }
}

static void info_sample(void)
{
    devinfo_live(&g_live);
    if (g_live.cpu < 0) return;
    if (ncpuhist == CPUHIST) { memmove(cpuhist, cpuhist + 1, CPUHIST - 1); ncpuhist--; }
    cpuhist[ncpuhist++] = (signed char)(g_live.cpu > 100 ? 100 : g_live.cpu);
}

static void info_toggle(HWND w)
{
    g_info = !g_info; layout(w);
    if (g_info) {
        WCHAR p[MAX_PATH]; HDC dc = GetDC(w);
        memset(di, 0, 4 * sizeof di[0]);
        di[0].head = 1; wcpy(di[0].k, T(L"О программе", L"About", L"Über das Programm"));
        wcpy(di[1].k, L"CGMapUpdater"); wcpy(di[1].v, APP_VER);
        wcpy(di[2].k, T(L"Автор", L"Author", L"Autor")); wcpy(di[2].v, APP_COPY);
        wcpy(di[3].k, L"TLS"); wcpy(di[3].v, L"BearSSL, \x00A9 2016 Thomas Pornin (MIT)");
        ndi = 4 + devinfo_collect(di + 4, DI_MAXL - 6, dc);
        ReleaseDC(w, dc);
        di[ndi].head = 1; wcpy(di[ndi].k, L" "); di[ndi].v[0] = 0; ndi++;
        di[ndi].head = 0; di[ndi].k[0] = 0; wcpy(di[ndi].v, T(L"Закрыть - снова «i». Копия - в CGDeviceInfo.txt", L"Press \"i\" again to close. Copy: CGDeviceInfo.txt", L"Schließen: nochmals \"i\". Kopie: CGDeviceInfo.txt")); ndi++;
        info_off = 0; ncpuhist = 0;
        info_sample();                       /* первая точка отсчёта для загрузки CPU */
        path_join(p, g_exedir, L"CGDeviceInfo.txt");
        if (devinfo_save(di, ndi - 2, &g_live, p) == 0) status(T(L"Сведения об устройстве (копия - в CGDeviceInfo.txt). Закрыть - снова «i».", L"Device information (copy in CGDeviceInfo.txt). Press \"i\" again to close.", L"Geräteinformationen (Kopie in CGDeviceInfo.txt). Schließen: nochmals \"i\"."));
        else status(T(L"Сведения об устройстве. Закрыть - снова «i».", L"Device information. Press \"i\" again to close.", L"Geräteinformationen. Schließen: nochmals \"i\"."));
        logw(L"открыты сведения об устройстве: %d строк", ndi);
        SetTimer(w, 1, 1000, 0);
    } else {
        KillTimer(w, 1);
        status(T(L"Папка карт: %s", L"Map folder: %s", L"Kartenordner: %s"), g_mapsdir[0] ? g_mapsdir : T(L"не найдена", L"not found", L"nicht gefunden"));
    }
    InvalidateRect(w, 0, FALSE);
}

static void draw_scroll(HDC dc, int tot, int off)
{
    int lh = rcList.bottom - rcList.top, bh; RECT r; HBRUSH sb;
    if (tot <= lh) return;
    bh = lh * lh / tot; if (bh < 30) bh = 30;
    r.left = rcList.right - 7; r.right = rcList.right - 2; r.top = rcList.top + (lh - bh) * off / (tot - lh); r.bottom = r.top + bh;
    sb = CreateSolidBrush(RGB(150, 150, 150)); FillRect(dc, &r, sb); DeleteObject(sb);
}

/* ---------------- выбор стран */
static void cty_clamp(void)
{
    int max = (g_scr >= SC_NEW ? new_h : (g_scr == SC_DIR ? ndirs : ncord) * RH) - (rcList.bottom - rcList.top);
    if (cty_off > max) cty_off = max;
    if (cty_off < 0) cty_off = 0;
}
static void cty_open(HWND w)
{
    int i, j;
    if (set_locked()) return;
    if (g_info) info_toggle(w);
    EnterCriticalSection(&lock);
    cty_count(cinst);
    ncord = g_ncty;
    for (i = 0; i < ncord; i++) { csel[i] = (char)g_cty[i].on; cmark[i] = 0; }
    for (i = 0; i < g_nsel; i++) if (is_map_code(g_sel_codes[i])) { Cty *c = cty_get(g_sel_codes[i], 0); if (c) cmark[c - g_cty]++; }
    for (i = 0; i < ncord; i++) {
        for (j = i; j > 0; j--) {
            int a = cord[j - 1];
            if (csel[a] > csel[i] || (csel[a] == csel[i] && wicmp(cty_name(&g_cty[a]), cty_name(&g_cty[i])) <= 0)) break;
            cord[j] = (signed char)a;
        }
        cord[j] = (signed char)i;
    }
    LeaveCriticalSection(&lock);
    show_scr(SC_CTY);
}
/* применить выбор; рабочий поток стоит. Галочки карт убранных стран остаются в g_sel_codes и в ini */
static void cty_apply(void)
{
    int i, k = 0; char cl[MAXCTY * 3 + 8];
    sync_selection();
    EnterCriticalSection(&lock);
    for (i = 0; i < ncord; i++) { if (csel[i] && !g_cty[i].on) g_only_sel = 0; g_cty[i].on = csel[i]; }     /* у новой страны ничего не отмечено - показать весь список */
    g_list_ok = 0;
    for (i = 0; i < nrows; i++) {
        if (!rows[i].cam && !cty_on(rows[i].code)) { if (rows[i].url) free(rows[i].url); continue; }
        if (k != i) rows[k] = rows[i];
        k++;
    }
    nrows = k; offset = 0;
    LeaveCriticalSection(&lock);
    cty_list(cl, sizeof cl); logw(L"страны: %a", cl[0] ? cl : "нет");
    save_settings(); update_filter_btn(); scan_local();
    start(CMD_LIST);
}
/* закрыть выбор; если страны изменились, список перечитывается */
static void cty_close(void)
{
    int i, ch = 0;
    for (i = 0; i < ncord; i++) if (csel[i] != g_cty[i].on) ch = 1;
    if (ch && g_busy) { g_cty_apply = 1; g_stop = 1; net_abort(); }     /* загружался прежний список - дождаться WM_WORKDONE */
    else if (ch) cty_apply();
    show_scr(g_cty_first ? SC_MAIN : SC_SET); g_cty_first = 0;
}
static void draw_cty(HDC dc, HBRUSH white, HBRUSH selb, HPEN line, HPEN box, HPEN tick)
{
    int i; RECT r; POINT pt[3]; WCHAR t[120], u[60];
    FillRect(dc, &rcList, white);
    for (i = cty_off / RH; i < ncord; i++) {
        int k = cord[i], y = rcList.top + i * RH - cty_off, cb = RH - 26, cy = y + 13;
        if (y >= rcList.bottom) break;
        if (csel[k]) { r.left = 0; r.top = y; r.right = rcList.right; r.bottom = y + RH; FillRect(dc, &r, selb); }
        SelectObject(dc, box); SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, 12, cy, 12 + cb, cy + cb);
        if (csel[k]) {
            pt[0].x = 17; pt[0].y = cy + cb / 2; pt[1].x = 12 + cb / 2 - 2; pt[1].y = cy + cb - 6; pt[2].x = 12 + cb - 4; pt[2].y = cy + 5;
            SelectObject(dc, tick); Polyline(dc, pt, 3);
        }
        SelectObject(dc, fName); SetTextColor(dc, RGB(0, 0, 0));
        r.left = 12 + cb + 14; r.top = y + 4; r.right = rcList.right - 10; r.bottom = y + RH / 2 + 4;
        DrawTextW(dc, cty_name(&g_cty[k]), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        wfmt(t, 120, L"%a", g_cty[k].code);
        if (cmark[k]) { wfmt(u, 60, T(L"   отмечено карт: %d", L"   maps selected: %d", L"   Karten markiert: %d"), cmark[k]); wcat(t, u); }
        if (cinst[k]) { wfmt(u, 60, T(L"   установлено: %d", L"   installed: %d", L"   installiert: %d"), cinst[k]); wcat(t, u); }
        SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90));
        r.top = y + RH / 2 + 2; r.bottom = y + RH - 2;
        DrawTextW(dc, t, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        if (!csel[k] && cinst[k]) { SetTextColor(dc, RGB(200, 100, 0)); DrawTextW(dc, T(L"не обновляются", L"not updated", L"kein Update"), -1, &r, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX); }
        SelectObject(dc, line); pt[0].x = 0; pt[0].y = y + RH - 1; pt[1].x = rcList.right; pt[1].y = y + RH - 1; Polyline(dc, pt, 2);
    }
    draw_scroll(dc, ncord * RH, cty_off);
}

/* окружность ломаной: в coredll магнитолы Ellipse и Polygon может не быть */
static const signed char g_circ[17][2] = { { 100, 0 }, { 92, 38 }, { 71, 71 }, { 38, 92 }, { 0, 100 }, { -38, 92 }, { -71, 71 }, { -92, 38 }, { -100, 0 }, { -92, -38 }, { -71, -71 }, { -38, -92 }, { 0, -100 }, { 38, -92 }, { 71, -71 }, { 92, -38 }, { 100, 0 } };
static void ring(HDC dc, int cx, int cy, int rad)
{
    POINT p[17]; int i;
    for (i = 0; i < 17; i++) { p[i].x = cx + (g_circ[i][0] * rad + (g_circ[i][0] < 0 ? -50 : 50)) / 100; p[i].y = cy + (g_circ[i][1] * rad + (g_circ[i][1] < 0 ? -50 : 50)) / 100; }
    Polyline(dc, p, 17);
}
/* ---------------- папка карт: найденные папки и та, что вписана в ini */
static void dir_find(void)
{
    int i, j;
    ndirs = 0; dsel = -1;
    if (g_mapsdir[0]) wcpy(g_dirs[ndirs++], g_mapsdir);
    j = candidates(g_dirs + ndirs, MAXDIRS - 1);
    for (i = 0; i < j; i++) {
        WCHAR *p = g_dirs[(g_mapsdir[0] ? 1 : 0) + i];
        if (g_mapsdir[0] && !wicmp(p, g_mapsdir)) continue;
        if (p != g_dirs[ndirs]) wcpy(g_dirs[ndirs], p);
        ndirs++;
    }
    if (g_mapsdir[0]) dsel = 0;
    g_dirpick = ndirs != 1 || !g_mapsdir[0];
}
static void dir_open(void)
{
    int i;
    if (set_locked()) return;
    dir_find();
    for (i = 0; i < ndirs; i++) {
        WCHAR p[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h;
        dcnt[i] = 0; path_join(p, g_dirs[i], L"*.cgnet");
        h = FindFirstFileW(p, &fd);
        if (h != INVALID_HANDLE_VALUE) { do dcnt[i]++; while (FindNextFileW(h, &fd)); FindClose(h); }
    }
    show_scr(SC_DIR);
}
static void dir_apply(int go)       /* рабочий поток стоит */
{
    if (dsel < 0) return;
    wcpy(g_mapsdir, g_dirs[dsel]); set_backupdir();
    save_settings();
    if (!go) return;
    scan_local();
    status(T(L"Папка карт: %s", L"Map folder: %s", L"Kartenordner: %s"), g_mapsdir);
    start(g_list_ok ? CMD_MD5 : CMD_LIST);
}
static void dir_close(void)
{
    if (dsel >= 0 && wicmp(g_dirs[dsel], g_mapsdir)) {
        if (g_busy) { g_dir_apply = 1; g_stop = 1; net_abort(); } else dir_apply(1);
    }
    show_scr(SC_SET);
}
static void draw_dirs(HDC dc, HBRUSH white, HBRUSH selb, HPEN line, HPEN box, HPEN dot)
{
    int i; RECT r; POINT pt[2]; WCHAR t[80];
    FillRect(dc, &rcList, white);
    if (!ndirs) {
        r = rcList; r.left += 20; r.top += 20; r.right -= 20; SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90));
        DrawTextW(dc, T(L"Папки с картами не найдены. Впишите mapsdir= в CGMapUpdater.ini", L"No map folders found. Set mapsdir= in CGMapUpdater.ini", L"Keine Kartenordner gefunden. mapsdir= in CGMapUpdater.ini eintragen"), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
    for (i = cty_off / RH; i < ndirs; i++) {
        int y = rcList.top + i * RH - cty_off, cb = RH - 32, cy = y + 16;
        if (y >= rcList.bottom) break;
        if (i == dsel) { r.left = 0; r.top = y; r.right = rcList.right; r.bottom = y + RH; FillRect(dc, &r, selb); }
        SelectObject(dc, box); ring(dc, 14 + cb / 2, cy + cb / 2, cb / 2);
        if (i == dsel) { SelectObject(dc, dot); ring(dc, 14 + cb / 2, cy + cb / 2, 4); }
        SelectObject(dc, fSec); SetTextColor(dc, RGB(0, 0, 0));
        r.left = 14 + cb + 16; r.top = y + 8; r.right = rcList.right - 10; r.bottom = y + RH / 2 + 4;
        DrawTextW(dc, g_dirs[i], -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        wfmt(t, 80, T(L"карт: %d", L"maps: %d", L"Karten: %d"), dcnt[i]);
        SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90));
        r.top = y + RH / 2 + 2; r.bottom = y + RH - 2; DrawTextW(dc, t, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, line); pt[0].x = 0; pt[0].y = y + RH - 1; pt[1].x = rcList.right; pt[1].y = y + RH - 1; Polyline(dc, pt, 2);
    }
    draw_scroll(dc, ndirs * RH, cty_off);
}

/* ---------------- клавиатура для логина и пароля: своя, потому что в системной нет русских букв */
enum { K_SHIFT = 1, K_BKSP, K_SYM, K_CYR, K_CANCEL, K_OK, K_EYE, KB_MAX = 60 };
static const WCHAR *const kb_rows[3][4] = {
    { L"1234567890", L"qwertyuiop", L"asdfghjkl@", L"\1zxcvbnm.\2" },
    { L"1234567890", L"йцукенгшщзхъ", L"фывапролджэё", L"\1ячсмитьбю.\2" },
    { L"1234567890", L"!\"#$%&'()*", L"+,/:;<=>?@", L"~[\\]^`{|}\2" } };
static WCHAR kb_text[130];
static int kb_pass, kb_layer, kb_shift, kb_show, kb_down = -1;      /* kb_shift: 1 - на одну букву, 2 - до отмены; kb_down - нажатая клавиша */
static WCHAR kb_case(WCHAR c)
{
    if (!kb_shift) return c;
    if ((c >= 'a' && c <= 'z') || (c >= 0x430 && c <= 0x44F)) return (WCHAR)(c - 32);
    return c == 0x451 ? 0x401 : c;
}
/* n-я клавиша: место и код; 0 - таких больше нет */
static int kb_key(int n, RECT *r)
{
    static const unsigned char bw[7] = { 1, 1, 1, 1, 2, 2, 2 }, bc[7] = { K_SYM, K_CYR, '-', '_', ' ', K_CANCEL, K_OK };
    int W = rcClose.right, top = rcList.top + 52, h = (rcStatus.bottom - 2 - top) / 5, row, i, x;
    if (n == 0) { r->left = W - 126; r->right = W - 4; r->top = rcList.top + 4; r->bottom = top - 4; return kb_pass ? K_EYE : -1; }
    n--;
    for (row = 0; row < 4; row++) {
        const WCHAR *s = kb_rows[kb_layer][row]; int k = wlen(s);
        if (n < k) { r->left = W * n / k + 2; r->right = W * (n + 1) / k - 2; r->top = top + row * h + 2; r->bottom = top + (row + 1) * h - 2; return s[n]; }
        n -= k;
    }
    if (n >= 7) return 0;
    for (i = x = 0; i < n; i++) x += bw[i];
    r->left = W * x / 10 + 2; r->right = W * (x + bw[n]) / 10 - 2; r->top = top + 4 * h + 2; r->bottom = top + 5 * h - 2;
    return bc[n];
}
static void kb_open(int pass)
{
    int i;
    if (set_locked()) return;
    kb_pass = pass; kb_layer = kb_shift = kb_show = 0; kb_down = -1;
    utf82w(kb_text, pass ? g_oscpass : g_osclogin, 130);
    for (i = 0; kb_text[i]; i++) if (kb_text[i] >= 0x400 && kb_text[i] < 0x460) kb_layer = 1;      /* уже вписано по-русски - сразу русские буквы */
    show_scr(SC_KB);
}
/* сохранить введённое; сами значения в журнал не пишутся */
static void kb_save(void)
{
    WCHAR *q = kb_text; char u[128], *d = kb_pass ? g_oscpass : g_osclogin; int n;
    if (!kb_pass) { while (*q == ' ') q++; for (n = wlen(q); n && q[n - 1] == ' '; ) q[--n] = 0; }
    w2utf8(u, q, sizeof u); memset(kb_text, 0, sizeof kb_text);
    if (!strcmp(u, d)) return;
    afmt(d, 128, "%s", u); save_settings(); logw(L"настройки: %s OpenSpeedcam изменён", kb_pass ? L"пароль" : L"логин");
    if (!g_busy && g_list_ok) ready_status();
}
static void kb_tap(int x, int y)
{
    RECT r; int i, c, n = wlen(kb_text);
    for (i = 0; (c = kb_key(i, &r)) != 0; i++) if (x >= r.left - 2 && x < r.right + 2 && y >= r.top - 2 && y < r.bottom + 2) break;
    if (c <= 0) return;
    kb_down = i;
    switch (c) {
    case K_SHIFT: kb_shift = (kb_shift + 1) % 3; break;
    case K_BKSP: if (n) kb_text[n - 1] = 0; break;
    case K_SYM: kb_layer = kb_layer == 2 ? 0 : 2; kb_shift = 0; break;
    case K_CYR: kb_layer = kb_layer == 1 ? 0 : 1; kb_shift = 0; break;
    case K_EYE: kb_show = !kb_show; break;
    case K_CANCEL: memset(kb_text, 0, sizeof kb_text); show_scr(SC_SET); return;
    case K_OK: kb_save(); show_scr(SC_SET); return;
    default:
        if (n < KB_MAX) { kb_text[n] = kb_case((WCHAR)c); kb_text[n + 1] = 0; }
        if (kb_shift == 1) kb_shift = 0;
    }
    InvalidateRect(g_wnd, 0, FALSE);
}
static void draw_kb(HDC dc, HBRUSH white, HPEN box)
{
    HBRUSH kb = CreateSolidBrush(RGB(250, 250, 250)), fb = CreateSolidBrush(RGB(208, 213, 219)), ob = CreateSolidBrush(RGB(0, 140, 60)), db = CreateSolidBrush(RGB(150, 190, 235));
    HPEN ap = CreatePen(PS_SOLID, 3, RGB(40, 40, 40)); RECT r, f; int i, c, n = wlen(kb_text); WCHAR t[132];
    f.left = 4; f.top = rcList.top + 4; f.right = rcClose.right - (kb_pass ? 132 : 4); f.bottom = rcList.top + 48;
    FillRect(dc, &f, white);
    SelectObject(dc, box); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, f.left, f.top, f.right, f.bottom);
    if (kb_pass && !kb_show) { for (i = 0; i < n; i++) t[i] = '*'; t[n] = 0; } else wcpy(t, kb_text);
    wcat(t, L"|");
    SelectObject(dc, fName); SetTextColor(dc, RGB(0, 0, 0));
    f.left += 10; f.right -= 10; r = f;
    DrawTextW(dc, t, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
    DrawTextW(dc, t, -1, &f, (r.right > f.right ? DT_RIGHT : DT_LEFT) | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);      /* длинное - виден конец */
    for (i = 0; (c = kb_key(i, &r)) != 0; i++) {
        const WCHAR *l = t; int fn = c < ' ';
        if (c < 0) continue;
        FillRect(dc, &r, i == kb_down ? db : c == K_OK ? ob : c == K_SHIFT && kb_shift ? (kb_shift == 2 ? ob : db) : fn ? fb : kb);
        t[0] = kb_case((WCHAR)c); t[1] = 0;
        if (c == K_BKSP) {
            POINT a[3]; int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
            SelectObject(dc, ap); a[0].x = cx + 13; a[0].y = cy; a[1].x = cx - 13; a[1].y = cy; Polyline(dc, a, 2);
            a[0].x = cx - 4; a[0].y = cy - 9; a[1].x = cx - 13; a[1].y = cy; a[2].x = cx - 4; a[2].y = cy + 9; Polyline(dc, a, 3);
            continue;
        }
        if (c == K_SHIFT) l = L"Aa"; else if (c == K_SYM) l = kb_layer == 2 ? L"abc" : L"#+="; else if (c == K_CYR) l = kb_layer == 1 ? L"abc" : L"абв";
        else if (c == K_CANCEL) l = T(L"Отмена", L"Cancel", L"Abbrechen"); else if (c == K_OK) l = T(L"Готово", L"Done", L"Fertig");
        else if (c == K_EYE) l = kb_show ? T(L"Скрыть", L"Hide", L"Verbergen") : T(L"Показать", L"Show", L"Anzeigen"); else if (c == ' ') l = T(L"пробел", L"space", L"Leertaste");
        SelectObject(dc, fn || c == ' ' ? fBtn : fName); SetTextColor(dc, c == K_OK || (c == K_SHIFT && kb_shift == 2) ? RGB(255, 255, 255) : c == ' ' ? RGB(130, 130, 130) : RGB(20, 20, 20));
        DrawTextW(dc, l, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, GetStockObject(BLACK_PEN)); SelectObject(dc, GetStockObject(NULL_BRUSH));
    DeleteObject(kb); DeleteObject(fb); DeleteObject(ob); DeleteObject(db); DeleteObject(ap);
}

/* ---------------- настройки */
enum { SET_LOGIN, SET_PASS, SET_DIR, SET_CTY, SET_BAK, SET_VER, SET_N };
static int set_i(int row) { return row >= SET_DIR && !g_dirpick ? row + 1 : row; }      /* строка экрана -> пункт */
static void set_tap(HWND w, int i)
{
    i = set_i(i);
    if (i == SET_DIR) dir_open(); else if (i == SET_CTY) cty_open(w);
    else if (i == SET_BAK) { if (nbak && !set_locked()) show_scr(SC_BAK); }
    else if (i == SET_VER) {
        if (dl_busy()) set_locked(); else if (g_updst == 2) show_scr(SC_NEW);
        else if (!(g_busy && (g_quiet || g_cmd == CMD_UPD))) { g_updst = 0; start(CMD_UPDCHK); refresh(); }
    }
    else if (i == SET_LOGIN || i == SET_PASS) kb_open(i == SET_PASS);
}
static void gear_tap(HWND w)        /* шестерёнка: открыть настройки, а из них - сразу к списку */
{
    if (g_info) info_toggle(w);
    if (g_scr == SC_CTY) { g_cty_first = 0; cty_close(); } else if (g_scr == SC_DIR) dir_close(); else if (g_scr == SC_KB) kb_save();
    if (g_scr == SC_MAIN) dir_find();       /* карту памяти или флешку могли вставить только что */
    show_scr(g_scr == SC_MAIN ? SC_SET : SC_MAIN);
}
static void draw_set(HDC dc, HBRUSH white, HPEN line)
{
    static WCHAR v[600]; int row, i, k, n; RECT r; POINT pt[3]; HPEN ch = CreatePen(PS_SOLID, 3, RGB(130, 130, 130));
    FillRect(dc, &rcList, white);
    for (row = 0; (i = set_i(row)) < SET_N; row++) {
        int y = rcList.top + row * RH, off = 0; const WCHAR *h;
        v[0] = 0;
        if (i <= SET_PASS) {
            h = i == SET_PASS ? T(L"Пароль OpenSpeedcam", L"OpenSpeedcam password", L"OpenSpeedcam-Passwort")
                : T(L"Логин OpenSpeedcam", L"OpenSpeedcam login", L"OpenSpeedcam-Login");
            if (i == SET_LOGIN) utf82w(v, g_osclogin, 130); else if (g_oscpass[0]) wcpy(v, L"********");      /* длину пароля не показываем */
            if (!v[0]) wcpy(v, i == SET_PASS ? T(L"не заполнен", L"empty", L"leer") : T(L"не заполнен - камеры только России, по ссылке", L"empty - cameras for Russia only, by link", L"leer - Blitzer nur für Russland, per Link"));
        }
        else if (i == SET_DIR) { h = T(L"Папка карт", L"Map folder", L"Kartenordner"); if (g_mapsdir[0]) wcpy(v, g_mapsdir); else { wcpy(v, T(L"не найдена", L"not found", L"nicht gefunden")); off = 1; } }
        else if (i == SET_VER) {
            h = T(L"Версия программы", L"Program version", L"Programmversion");
            if (g_updst == 2) wfmt(v, 200, T(L"%s, вышла %a: нажмите, чтобы посмотреть и обновить", L"%s, version %a is out: tap to see and update", L"%s, neu: %a - zum Ansehen und Aktualisieren tippen"), APP_VER, g_upd.ver);
            else wfmt(v, 200, L"%s%s", APP_VER, g_quiet || (g_busy && g_cmd == CMD_UPDCHK) ? T(L", проверяю…", L", checking…", L", wird geprüft…") : g_updst == 1 ? T(L", последняя", L", up to date", L", aktuell") : g_updst == 3 ? T(L", проверить обновление не удалось, нажмите для повтора", L", could not check for an update, tap to retry", L", Prüfung fehlgeschlagen, zum Wiederholen tippen") : T(L", нажмите, чтобы проверить обновление", L", tap to check for an update", L", zum Prüfen tippen"));
        }
        else if (i == SET_BAK) {
            h = T(L"Удалить прежние версии карт", L"Delete previous map versions", L"Frühere Kartenversionen löschen");
            if (nbak) wfmt(v, 200, T(L"карт: %d, занимают %d МБ", L"maps: %d, %d MB", L"Karten: %d, %d MB"), nbak, BAK_MB(bak_all)); else wcpy(v, T(L"удалять нечего", L"nothing to delete", L"nichts zu löschen"));
        }
        else {
            h = T(L"Страны", L"Countries", L"Länder");
            for (k = n = 0; k < g_ncty; k++) if (g_cty[k].on) { if (n++) wcat(v, L", "); wcat(v, cty_name(&g_cty[k])); if (wlen(v) > 100) { wcat(v, L"…"); break; } }
            if (!n) { wcpy(v, T(L"не выбраны", L"none selected", L"keine gewählt")); off = 1; }
        }
        SelectObject(dc, fName); SetTextColor(dc, dl_busy() ? RGB(150, 150, 150) : RGB(0, 0, 0));
        r.left = 16; r.top = y + 4; r.right = rcList.right - 40; r.bottom = y + RH / 2 + 4; DrawTextW(dc, h, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, fInfo); SetTextColor(dc, off ? RGB(200, 0, 0) : RGB(90, 90, 90));
        r.top = y + RH / 2 + 2; r.bottom = y + RH - 2; DrawTextW(dc, v, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        k = rcList.right - 26; n = y + RH / 2;
        SelectObject(dc, ch); pt[0].x = k; pt[0].y = n - 9; pt[1].x = k + 9; pt[1].y = n; pt[2].x = k; pt[2].y = n + 9; Polyline(dc, pt, 3);
        SelectObject(dc, line); pt[0].x = 0; pt[0].y = y + RH - 1; pt[1].x = rcList.right; pt[1].y = y + RH - 1; Polyline(dc, pt, 2);
    }
    SelectObject(dc, GetStockObject(BLACK_PEN)); DeleteObject(ch);
}
/* ---------------- удаление прежних версий карт */
static void bak_delete(void)
{
    WCHAR p[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h; int n = 0, bad = 0; DWORD kb = 0, e = 0;
    if (set_locked()) return;
    path_join(p, g_backupdir, L"*.cgnet"); h = FindFirstFileW(p, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            path_join(p, g_backupdir, fd.cFileName);
            if (DeleteFileW(p)) { n++; kb += fd.nFileSizeLow / 1024 + fd.nFileSizeHigh * 4194304u; logw(L"прежняя версия удалена: %s", p); }
            else { e = GetLastError(); bad++; logw(L"прежняя версия не удалена: %s, ошибка %u", p, (unsigned)e); }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (bad) status(T(L"Удалено карт: %d. Не удалось удалить: %d (ошибка %u).", L"Maps deleted: %d. Could not delete: %d (error %u).", L"Karten gelöscht: %d. Nicht gelöscht: %d (Fehler %u)."), n, bad, (unsigned)e);
    else status(T(L"Удалено прежних версий карт: %d, освобождено %d МБ.", L"Previous map versions deleted: %d, %d MB freed.", L"Frühere Kartenversionen gelöscht: %d, %d MB frei."), n, BAK_MB(kb));
    show_scr(SC_SET);
}
static void draw_bak(HDC dc, HBRUSH white)
{
    RECT r; int i, y = rcList.top + 10 - cty_off, y0 = y; WCHAR t[80];
    FillRect(dc, &rcList, white); SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90));
    r.left = 16; r.right = rcList.right - 16; r.top = r.bottom = y;
    {
        const WCHAR *s = T(L"При обновлении прежняя версия карты сохраняется, чтобы её можно было вернуть. Установленные карты останутся. Удалённое вернуть нельзя.",
                           L"On update the previous version of a map is kept so that you can go back to it. Installed maps will stay. Deleted files cannot be restored.",
                           L"Beim Update bleibt die frühere Version einer Karte erhalten, damit Sie zurück können. Installierte Karten bleiben. Gelöschtes lässt sich nicht wiederherstellen.");
        DrawTextW(dc, s, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT); r.right = rcList.right - 16;
        DrawTextW(dc, s, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX); y = r.bottom + 12;
    }
    for (i = 0; i < nbak && i < MAXBAK; i++, y += 32) {
        char c[64]; int k = (int)strlen(bak_f[i]);
        if (y >= rcList.bottom || y + 32 <= rcList.top) continue;
        afmt(c, sizeof c, "%s", bak_f[i]);
        if (k > 10 && !strcmp(c + k - 10, "-OSM.cgnet")) { c[k - 10] = 0; wfmt(t, 80, L"%s", region_name(c)); } else wfmt(t, 80, L"%a", c);
        r.left = 16; r.right = rcList.right - 110; r.top = y; r.bottom = y + 30; SelectObject(dc, fName); SetTextColor(dc, RGB(0, 0, 0));
        DrawTextW(dc, t, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        wfmt(t, 80, T(L"%d МБ", L"%d MB", L"%d MB"), BAK_MB(bak_kb[i])); r.left = r.right; r.right = rcList.right - 16;
        SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90)); DrawTextW(dc, t, -1, &r, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
    }
    new_h = y - y0 + 20; draw_scroll(dc, new_h, cty_off);
}
/* ---------------- что нового в вышедших версиях загрузчика */
static void draw_new(HDC dc, HBRUSH white)
{
    static WCHAR t[600]; const char *p = g_upd.notes; unsigned b, last = 0; int y = rcList.top + 10 - cty_off, y0 = y; RECT r;
    FillRect(dc, &rcList, white);
    while ((p = upd_note(p, &b, t, 600)) != 0) {
        if (b != last) {
            WCHAR h[60]; int k = (int)(b % 100);
            if (last) y += 8;
            last = b; if (k) wfmt(h, 60, T(L"Версия %d.%d.%d", L"Version %d.%d.%d", L"Version %d.%d.%d"), (int)(b / 10000), (int)(b / 100 % 100), k); else wfmt(h, 60, T(L"Версия %d.%d", L"Version %d.%d", L"Version %d.%d"), (int)(b / 10000), (int)(b / 100 % 100));
            r.left = 16; r.right = rcList.right - 16; r.top = y; r.bottom = y + 28; SelectObject(dc, fName); SetTextColor(dc, RGB(0, 0, 0));
            DrawTextW(dc, h, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX); y += 32;
        }
        SelectObject(dc, fInfo); SetTextColor(dc, RGB(50, 50, 50));
        r.left = 18; r.right = 34; r.top = y; r.bottom = y + 24; DrawTextW(dc, L"\x2013", -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        r.left = 36; r.right = rcList.right - 16; r.top = y; r.bottom = y; DrawTextW(dc, t, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
        r.right = rcList.right - 16; DrawTextW(dc, t, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX); y = r.bottom + 6;
    }
    if (!last) { r = rcList; r.left += 16; r.right -= 16; r.top = y; SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90)); DrawTextW(dc, T(L"Описания изменений нет.", L"No description of the changes.", L"Keine Beschreibung der Änderungen."), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX); y += 24; }
    new_h = y - y0 + 20; draw_scroll(dc, new_h, cty_off);
}
/* шестерёнка: точки 29x29, пробел . + x # - от фона к белому (сглаженный край). Готовая картинка, потому что
   рисовать закрашенный многоугольник в coredll магнитолы может быть нечем */
static const char *const g_gear[29] = {
    "            .+++.            ",
    "            x###x            ",
    "            #####            ",
    "     .+    .#####.    +.     ",
    "    .###+  +#####+  +###.    ",
    "   .#####x.#######.x#####.   ",
    "   +#####################+   ",
    "    #####################    ",
    "    +###################+    ",
    "     x#################x     ",
    "     .######+   +######.     ",
    "   .+######       ######+.   ",
    ".x########+       +########x.",
    "+#########         #########+",
    "+#########         #########+",
    "+#########         #########+",
    ".x########+       +########x.",
    "   .+######       ######+.   ",
    "     .######+   +######.     ",
    "     x#################x     ",
    "    +###################+    ",
    "    #####################    ",
    "   +#####################+   ",
    "   .#####x.#######.x#####.   ",
    "    .###+  +#####+  +###.    ",
    "     .+    .#####.    +.     ",
    "            #####            ",
    "            x###x            ",
    "            .+++.            "
};
static void draw_gear(HDC dc)
{
    static const char LV[] = ".+x#"; COLORREF bc = g_scr ? RGB(20, 70, 150) : RGB(95, 105, 115); HBRUSH b = CreateSolidBrush(bc), lv[4];
    RECT r = rcGear, q; int i, j, k, x0 = (rcGear.left + rcGear.right) / 2 + 1 - 14, y0 = (rcGear.top + rcGear.bottom) / 2 - 14;
    r.left += 4; r.top += 3; r.right -= 2; r.bottom -= 3; FillRect(dc, &r, b);
    for (i = 0; i < 4; i++) {
        int c[3], t; c[0] = (int)(bc & 255); c[1] = (int)(bc >> 8 & 255); c[2] = (int)(bc >> 16 & 255);
        for (t = 0; t < 3; t++) c[t] += (255 - c[t]) * (i + 1) / 4;
        lv[i] = CreateSolidBrush(RGB(c[0], c[1], c[2]));
    }
    for (j = 0; j < 29; j++) for (i = 0; i < 29; i = k) {      /* одинаковые точки подряд - одним прямоугольником */
        char c = g_gear[j][i]; const char *p;
        for (k = i + 1; k < 29 && g_gear[j][k] == c; k++) ;
        if (c == ' ' || !(p = strchr(LV, c))) continue;
        q.left = x0 + i; q.right = x0 + k; q.top = y0 + j; q.bottom = q.top + 1; FillRect(dc, &q, lv[p - LV]);
    }
    for (i = 0; i < 4; i++) DeleteObject(lv[i]);
    DeleteObject(b);
}

static void draw(HDC dc, int W, int H)
{
    HBRUSH bg = CreateSolidBrush(RGB(236, 236, 236)), white = CreateSolidBrush(RGB(255, 255, 255)), selb = CreateSolidBrush(RGB(226, 242, 226));
    HPEN line = CreatePen(PS_SOLID, 1, RGB(205, 205, 205)), box = CreatePen(PS_SOLID, 2, RGB(60, 60, 60)), tick = CreatePen(PS_SOLID, 4, RGB(0, 130, 0));
    RECT r; int i, sel = 0, upd = 0, nlite = 0, fm; unsigned long long sz = 0; WCHAR t[600], hd[600];
    r.left = 0; r.top = 0; r.right = W; r.bottom = H; FillRect(dc, &r, bg);
    SetBkMode(dc, TRANSPARENT);
    EnterCriticalSection(&lock);
    build_vis(); clamp();
    /* заголовок */
    for (i = 0; i < nrows; i++) if (rows[i].selected && !rows[i].cam) {
        sel++;
        if (row_needs_dl(&rows[i])) { upd++; sz += rows[i].rsize; } else if (row_needs_lite(&rows[i])) nlite++;
    }
    fm = g_mapsdir[0] ? disk_free_mb(g_mapsdir) : -1;
    if (g_mapsdir[0]) wfmt(hd, 600, T(L"Свободно: %d МБ   отмечено: %d", L"Free: %d MB   selected: %d", L"Frei: %d MB   markiert: %d"), fm, sel);
    else wfmt(hd, 600, T(L"Папка карт не найдена   отмечено: %d", L"Map folder not found   selected: %d", L"Kartenordner nicht gefunden   markiert: %d"), sel);
    if (upd) { WCHAR u[100]; wfmt(u, 100, T(L", к загрузке %d (%u МБ)", L", to download %d (%u MB)", L", zu laden %d (%u MB)"), upd, (unsigned)(sz >> 20)); wcat(hd, u); }
    if (nlite) { WCHAR u[100]; wfmt(u, 100, T(L", оптимизировать %d", L", to optimize %d", L", zu optimieren %d"), nlite); wcat(hd, u); }
    if (g_info) { draw_info(dc, white, line); goto list_done; }
    if (g_scr == SC_SET) { draw_set(dc, white, line); goto list_done; }
    if (g_scr == SC_KB) goto list_done;
    if (g_scr == SC_NEW) { cty_clamp(); draw_new(dc, white); goto list_done; }
    if (g_scr == SC_BAK) { cty_clamp(); draw_bak(dc, white); goto list_done; }
    if (g_cpick) { cty_clamp(); draw_cty(dc, white, selb, line, box, tick); goto list_done; }
    if (g_scr == SC_DIR) { HPEN dot = CreatePen(PS_SOLID, 9, RGB(0, 130, 0)); cty_clamp(); draw_dirs(dc, white, selb, line, box, dot); SelectObject(dc, line); DeleteObject(dot); goto list_done; }
    /* список */
    FillRect(dc, &rcList, white);
    if (!nvis) { r = rcList; r.left += 20; r.top += 20; SelectObject(dc, fName); SetTextColor(dc, RGB(120, 120, 120));
                 DrawTextW(dc, g_only_sel ? T(L"Нет отмеченных карт", L"No maps selected", L"Keine Karten markiert") : T(L"Список пуст", L"The list is empty", L"Die Liste ist leer"), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX); }
    for (i = offset / RH; i < nvis; i++) {
        Row *w = &rows[vis[i]]; int y = rcList.top + i * RH - offset, cb = RH - 26, cy = y + 13, wide; COLORREF c; const WCHAR *st; POINT pt[3];
        if (y >= rcList.bottom) break;
        if (w->selected) { r.left = 0; r.top = y; r.right = rcList.right; r.bottom = y + RH; FillRect(dc, &r, selb); }
        SelectObject(dc, box); SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, 12, cy, 12 + cb, cy + cb);
        if (w->selected) {
            pt[0].x = 17; pt[0].y = cy + cb / 2; pt[1].x = 12 + cb / 2 - 2; pt[1].y = cy + cb - 6; pt[2].x = 12 + cb - 4; pt[2].y = cy + 5;
            SelectObject(dc, tick); Polyline(dc, pt, 3);
        }
        SelectObject(dc, fName); SetTextColor(dc, RGB(0, 0, 0));
        r.left = 12 + cb + 14; r.top = y + 4; r.right = rcList.right - 10; r.bottom = y + RH / 2 + 4;
        DrawTextW(dc, w->name, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        if (w->cam) {
            if (w->installed && w->ry) wfmt(t, 200, T(L"файл от %u.%u.%u, %u КБ", L"file of %u.%u.%u, %u KB", L"Datei vom %u.%u.%u, %u KB"), w->rd, w->rm, w->ry, (unsigned)((w->lsize + 1023) / 1024));
            else if (w->installed) wfmt(t, 200, T(L"%u КБ", L"%u KB", L"%u KB"), (unsigned)((w->lsize + 1023) / 1024));
            else wfmt(t, 200, T(L"файла нет", L"no file", L"keine Datei"));
        }
        else if (w->remote && w->lite && w->installed) wfmt(t, 200, T(L"%a   %M (было %M)   от %u.%u.%u", L"%a   %M (was %M)   %u.%u.%u", L"%a   %M (vorher %M)   %u.%u.%u"), w->code, (unsigned)w->lsize, (unsigned)w->rsize, w->rd, w->rm, w->ry);
        else if (w->remote) wfmt(t, 200, T(L"%a   %M   от %u.%u.%u", L"%a   %M   %u.%u.%u", L"%a   %M   vom %u.%u.%u"), w->code, (unsigned)w->rsize, w->rd, w->rm, w->ry);
        else if (w->installed) wfmt(t, 200, L"%a   %M", w->code, (unsigned)w->lsize);
        else wfmt(t, 200, L"%a", w->code);
        SelectObject(dc, fInfo); SetTextColor(dc, RGB(90, 90, 90));
        r.top = y + RH / 2 + 2; r.bottom = y + RH - 2;
        st = row_state(w, &c);
        {   /* помещаются ли рядом сведения и статус (по-немецки он длиннее) */
            RECT a = r, b = r;
            DrawTextW(dc, t, -1, &a, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT); DrawTextW(dc, st, -1, &b, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
            wide = (a.right - a.left) + (b.right - b.left) + 12 > r.right - r.left;
        }
        if (wide || wlen(st) > 34) { SetTextColor(dc, c); DrawTextW(dc, st, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL); }   /* длинное сообщение - на всю строку */
        else {
            DrawTextW(dc, t, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            SetTextColor(dc, c); DrawTextW(dc, st, -1, &r, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        }
        SelectObject(dc, line); pt[0].x = 0; pt[0].y = y + RH - 1; pt[1].x = rcList.right; pt[1].y = y + RH - 1; Polyline(dc, pt, 2);
    }
    draw_scroll(dc, nvis * RH, offset);
list_done:
    /* поля сверху и снизу - поверх списка: наполовину прокрученные строки не должны на них заезжать */
    r.left = 0; r.top = 0; r.right = W; r.bottom = rcList.top; FillRect(dc, &r, bg);
    r.top = rcList.bottom; r.bottom = H; FillRect(dc, &r, bg);
    if (g_scr == SC_SET) wcpy(hd, dl_busy() ? T(L"Настройки: идёт загрузка, изменить можно после неё или после «Стоп»", L"Settings: locked until the download ends or is stopped", L"Einstellungen: gesperrt, bis der Download endet oder gestoppt wird") : T(L"Настройки", L"Settings", L"Einstellungen"));
    else if (g_scr == SC_NEW) wfmt(hd, 600, T(L"Новая версия загрузчика: %a, у вас %s", L"New downloader version: %a, you have %s", L"Neue Downloader-Version: %a, installiert: %s"), g_upd.ver, APP_VER);
    else if (g_scr == SC_BAK) wfmt(hd, 600, T(L"Удалить прежние версии карт: %d, %d МБ?", L"Delete previous map versions: %d, %d MB?", L"Frühere Kartenversionen löschen: %d, %d MB?"), nbak, BAK_MB(bak_all));
    else if (g_scr == SC_KB) wcpy(hd, kb_pass ? T(L"Пароль на openspeedcam.net (хранится в ini открытым текстом)", L"Password for openspeedcam.net (stored in the ini as plain text)", L"Passwort für openspeedcam.net (unverschlüsselt in der ini)") : T(L"Логин на openspeedcam.net", L"Login for openspeedcam.net", L"Login für openspeedcam.net"));
    else if (g_scr == SC_DIR) wcpy(hd, T(L"Где лежат карты навигатора", L"Where the navigator keeps its maps", L"Wo die Karten des Navigators liegen"));
    if (g_cpick) wcpy(hd, T(L"Отметьте страны, карты которых нужны, и нажмите «Готово»", L"Select the countries you need, then press \"Done\"", L"Benötigte Länder markieren und \"Fertig\" drücken"));
    SelectObject(dc, fHdr); SetTextColor(dc, RGB(40, 40, 40));
    r = rcHdr; r.left += 8; DrawTextW(dc, hd, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | ELL);
    {   /* крестик закрытия */
        HBRUSH rb = CreateSolidBrush(RGB(200, 55, 55)); HPEN xp = CreatePen(PS_SOLID, 4, RGB(255, 255, 255)); POINT q[2];
        int cx = (rcClose.left + rcClose.right) / 2, cy = (rcClose.top + rcClose.bottom) / 2, d = 10;
        r = rcClose; r.left += 4; r.top += 3; r.right -= 4; r.bottom -= 3; FillRect(dc, &r, rb);
        SelectObject(dc, xp);
        q[0].x = cx - d; q[0].y = cy - d; q[1].x = cx + d; q[1].y = cy + d; Polyline(dc, q, 2);
        q[0].x = cx - d; q[0].y = cy + d; q[1].x = cx + d; q[1].y = cy - d; Polyline(dc, q, 2);
        SelectObject(dc, GetStockObject(BLACK_PEN));
        DeleteObject(rb); DeleteObject(xp);
    }
    if (g_netbar == 2) {        /* вышла новая версия загрузчика; срабатывает вся полоса, но кнопка на ней - чтобы было понятно */
        HBRUSH nb = CreateSolidBrush(RGB(35, 105, 185)), kb = CreateSolidBrush(RGB(245, 140, 20)); int bx = rcNet.right - 170;
        r = rcNet; r.bottom -= 3; FillRect(dc, &r, nb); DeleteObject(nb);
        SetTextColor(dc, RGB(255, 255, 255)); SelectObject(dc, fName);
        r.left += 12; r.right = bx - 8; r.top += 4; DrawTextW(dc, T(L"Вышла новая версия загрузчика", L"New downloader version", L"Neue Downloader-Version"), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        SelectObject(dc, fHdr); r.top += 27; wfmt(t, 200, T(L"%a вместо %s. Карты и настройки останутся.", L"%a instead of %s. Maps and settings are kept.", L"%a statt %s. Karten und Einstellungen bleiben."), g_upd.ver, APP_VER); DrawTextW(dc, t, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | ELL);
        r.left = bx; r.right = rcNet.right - 8; r.top = rcNet.top + 7; r.bottom = rcNet.bottom - 10; FillRect(dc, &r, kb); DeleteObject(kb);
        SelectObject(dc, fName); DrawTextW(dc, T(L"Обновить", L"Update", L"Aktualisieren"), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (g_netbar == 1) {     /* интернета нет: сказать крупно, что делать */
        HBRUSH nb = CreateSolidBrush(g_offline == 1 ? RGB(190, 60, 30) : RGB(180, 105, 0));
        r = rcNet; r.bottom -= 3; FillRect(dc, &r, nb); DeleteObject(nb);
        SetTextColor(dc, RGB(255, 255, 255)); SelectObject(dc, fName);
        r.left += 12; r.right -= 8; r.top += 4; DrawTextW(dc, g_offline == 1 ? T(L"Нет интернета", L"No internet connection", L"Keine Internetverbindung") : T(L"Интернет не отвечает", L"The internet does not respond", L"Das Internet antwortet nicht"), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, fHdr); r.top += 28;
        DrawTextW(dc, g_offline == 1 ? T(L"Подключите ММС к Wi-Fi, например к точке доступа телефона. Список карт загрузится сам, как только появится связь.", L"Connect the unit to Wi-Fi, for example to your phone's hotspot. The map list will load by itself once connected.", L"Gerät mit WLAN verbinden, z. B. mit dem Hotspot des Telefons. Die Kartenliste lädt dann von selbst.")
                                     : T(L"К Wi-Fi ММС подключена, но сервер карт недоступен. Проверьте мобильный интернет на телефоне. Повторяю каждые полминуты.", L"Wi-Fi is connected, but the map server cannot be reached. Check the phone's mobile data. Retrying every 30 seconds.", L"WLAN ist verbunden, aber der Kartenserver ist nicht erreichbar. Mobile Daten am Telefon prüfen. Neuer Versuch alle 30 s."), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
    draw_gear(dc);
    {   /* свернуть */
        HBRUSH mb = CreateSolidBrush(RGB(95, 105, 115)), wb = CreateSolidBrush(RGB(255, 255, 255));
        int cx = (rcMin.left + rcMin.right) / 2 + 1, cy = (rcMin.top + rcMin.bottom) / 2;
        r = rcMin; r.left += 4; r.top += 3; r.right -= 2; r.bottom -= 3; FillRect(dc, &r, mb);
        r.left = cx - 10; r.right = cx + 10; r.top = cy + 6; r.bottom = cy + 10; FillRect(dc, &r, wb);
        DeleteObject(mb); DeleteObject(wb);
    }
    {   /* кнопка «i» - сведения об устройстве */
        HBRUSH ib = CreateSolidBrush(g_info ? RGB(20, 70, 150) : RGB(45, 115, 200)), wb = CreateSolidBrush(RGB(255, 255, 255));
        int cx = (rcInfo.left + rcInfo.right) / 2, cy = (rcInfo.top + rcInfo.bottom) / 2;
        r = rcInfo; r.left += 4; r.top += 3; r.right -= 2; r.bottom -= 3; FillRect(dc, &r, ib);
        if (g_info) { SelectObject(dc, box); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, r.left + 2, r.top + 2, r.right - 2, r.bottom - 2); SelectObject(dc, GetStockObject(BLACK_PEN)); }
        /* «i» рисуем сами: точка и столбик, чтобы не зависеть от шрифтов устройства */
        r.left = cx - 3; r.right = cx + 3; r.top = cy - 11; r.bottom = cy - 5; FillRect(dc, &r, wb);
        r.top = cy - 2; r.bottom = cy + 12; FillRect(dc, &r, wb);
        r.left = cx - 6; r.top = cy - 2; r.bottom = cy + 1; FillRect(dc, &r, wb);
        r.left = cx - 6; r.right = cx + 7; r.top = cy + 10; r.bottom = cy + 12; FillRect(dc, &r, wb);
        DeleteObject(ib); DeleteObject(wb);
    }
    LeaveCriticalSection(&lock);
    if (g_scr == SC_KB) { draw_kb(dc, white, box); goto done; }
    /* строка состояния и прогресс */
    SelectObject(dc, fHdr); SetTextColor(dc, RGB(30, 30, 30));
    r = rcStatus; r.left += 8; if (g_progress < 0) r.right = W - 8;       /* полосы прогресса нет - её место тоже под текст */
    {
        RECT m = r;
        DrawTextW(dc, g_status, -1, &m, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
        if (m.right > r.right) { r.top += 3; DrawTextW(dc, g_status, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX); }   /* в две строки */
        else DrawTextW(dc, g_status, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | ELL);
    }
    if (g_progress >= 0) {
        RECT f = rcBar; HBRUSH pb = CreateSolidBrush(RGB(0, 150, 60));
        SelectObject(dc, box); SelectObject(dc, GetStockObject(NULL_BRUSH));
        FillRect(dc, &rcBar, white);
        f.right = f.left + (rcBar.right - rcBar.left) * (g_progress > 1000 ? 1000 : g_progress) / 1000;
        FillRect(dc, &f, pb); DeleteObject(pb);
        Rectangle(dc, rcBar.left, rcBar.top, rcBar.right, rcBar.bottom);
    }
done:
    DeleteObject(bg); DeleteObject(white); DeleteObject(selb); DeleteObject(line); DeleteObject(box); DeleteObject(tick);
}

/* интернета не было: как только появилась сеть (или через полминуты, если она есть, а сервер молчал) - загрузить список */
static void net_watch(void)
{
    DWORD ms = GetTickCount() - g_off_tick;
    if (!g_offline || g_busy || g_auto || g_cty_apply || g_dir_apply || ms < 5000) return;
    if (g_offline == 1 ? !net_route() : ms < 30000) return;
    logw(g_offline == 1 ? L"сеть появилась - загружаю список" : L"пробую сервер карт снова");
    g_off_tick = GetTickCount(); start(CMD_LIST);
}

static LRESULT CALLBACK wndproc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    LRESULT nr;
    if (nav_msg(w, m, wp, lp, &nr)) return nr;
    switch (m) {
    case WM_CREATE: {
        int i;
        fName = mkfont(22, 1); fInfo = mkfont(17, 0); fBtn = mkfont(18, 1); fHdr = mkfont(16, 0); fSec = mkfont(17, 1);
        for (i = 0; i < NBTN; i++) {
            btn[i] = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, w, (HMENU)(uintptr_t)(ID_UP + i), 0, 0);
            SendMessageW(btn[i], WM_SETFONT, (WPARAM)fBtn, TRUE);
        }
        g_gobtn = B(ID_GO);
        update_btns();
        ShowWindow(B(ID_BACK), SW_HIDE);
        return 0;
    }
    case WM_SIZE: if (wp == 1) return 0; /* свёрнуто */ layout(w); InvalidateRect(w, 0, FALSE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; RECT rc; HDC dc = BeginPaint(w, &ps), mem; HBITMAP bmp, old;
        GetClientRect(w, &rc);
        mem = CreateCompatibleDC(dc); bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom); old = (HBITMAP)SelectObject(mem, bmp);
        draw(mem, rc.right, rc.bottom);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_QUIET: update_go_btn(); InvalidateRect(w, 0, FALSE); return 0;
    case WM_REFRESH: if (g_netbar != bar_kind()) layout(w); InvalidateRect(w, 0, FALSE); return 0;
    case WM_TIMER:
        if (wp == 8) { static int n; if (++n == 3) upd_clean(); stall_check(); net_watch(); return 0; }
        if (g_info) { info_sample(); InvalidateRect(w, &rcList, FALSE); }
        return 0;
    case WM_WORKDONE: {
        DWORD next = g_after; g_after = 0;
        if (g_relaunch) { PostMessageW(w, WM_CLOSE, 0, 0); return 0; }
        if (g_dir_apply && !g_busy) { g_dir_apply = 0; dir_apply(!g_cty_apply); if (!g_cty_apply) return 0; }
        if (g_cty_apply && !g_busy) { g_cty_apply = 0; cty_apply(); return 0; }
        if (g_resort) { EnterCriticalSection(&lock); sort_rows(); LeaveCriticalSection(&lock); }
        update_go_btn(); if (g_netbar != bar_kind()) layout(w);
        InvalidateRect(w, 0, FALSE);
        if (g_auto) { if (wp == CMD_LIST) start(CMD_DOWNLOAD); else PostMessageW(w, WM_CLOSE, 0, 0); }
        else if (next && !g_busy) start(next);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int x = (short)(lp & 0xFFFF), y = (short)((lp >> 16) & 0xFFFF);
        if (x >= rcClose.left && y < rcClose.bottom) { PostMessageW(w, WM_CLOSE, 0, 0); return 0; }
        if (x >= rcMin.left && x < rcMin.right && y < rcMin.bottom) { nav_minimize(w); return 0; }
        if (x >= rcInfo.left && x < rcInfo.right && y < rcInfo.bottom) { if (g_scr) gear_tap(w); info_toggle(w); return 0; }
        if (x >= rcGear.left && x < rcGear.right && y < rcGear.bottom) { gear_tap(w); return 0; }
        if (g_netbar == 2 && x < rcNet.right && y >= rcNet.top && y < rcNet.bottom) { show_scr(SC_NEW); return 0; }
        if (g_scr == SC_KB) { kb_tap(x, y); return 0; }
        if (x < rcList.right && y >= rcList.top && y < rcList.bottom) { pressed = 1; dragging = 0; drag_y = y; drag_off = g_info ? info_off : g_scr ? cty_off : offset; SetCapture(w); }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (pressed) {
            int y = (short)((lp >> 16) & 0xFFFF);
            if (y - drag_y > 12 || drag_y - y > 12) dragging = 1;
            if (dragging && g_info) { info_off = drag_off - (y - drag_y); info_clamp(); InvalidateRect(w, &rcList, FALSE); }
            else if (dragging && g_scr == SC_SET) ;
            else if (dragging && g_scr) { cty_off = drag_off - (y - drag_y); cty_clamp(); InvalidateRect(w, &rcList, FALSE); }
            else if (dragging) { offset = drag_off - (y - drag_y); EnterCriticalSection(&lock); build_vis(); clamp(); LeaveCriticalSection(&lock); InvalidateRect(w, 0, FALSE); }
        }
        return 0;
    case WM_LBUTTONUP:
        if (kb_down >= 0) { kb_down = -1; if (g_scr == SC_KB) InvalidateRect(w, 0, FALSE); }
        if (pressed) {
            int y = (short)((lp >> 16) & 0xFFFF);
            ReleaseCapture(); pressed = 0;
            if (!dragging && g_scr == SC_SET) set_tap(w, y >= rcList.top ? (y - rcList.top) / RH : -1);
            else if (g_scr >= SC_NEW) ;
            else if (!dragging && g_scr == SC_DIR) {
                int i = (y - rcList.top + cty_off) / RH;
                if (y >= rcList.top && i >= 0 && i < ndirs) dsel = i;
                InvalidateRect(w, &rcList, FALSE);
            }
            else if (!dragging && g_cpick) {
                int i = (y - rcList.top + cty_off) / RH;
                if (y >= rcList.top && i >= 0 && i < ncord) csel[cord[i]] = !csel[cord[i]];
                InvalidateRect(w, &rcList, FALSE);
            }
            else if (!dragging && !g_info) {
                int i;
                EnterCriticalSection(&lock); build_vis();
                i = (y - rcList.top + offset) / RH;
                if (y >= rcList.top && i >= 0 && i < nvis) rows[vis[i]].selected = !rows[vis[i]].selected;
                LeaveCriticalSection(&lock);
                sync_selection();
                InvalidateRect(w, 0, FALSE);
            }
        }
        return 0;
    case WM_COMMAND:
        switch (wp & 0xFFFF) {
        case ID_BACK: if (g_scr == SC_CTY) cty_close(); else if (g_scr == SC_DIR) dir_close(); else show_scr(g_scr == SC_BAK ? SC_SET : SC_MAIN); break;
        case ID_UP:
            if (g_info) { info_off -= info_view_h() - INFO_LH; info_clamp(); } else if (g_scr) { cty_off -= (rcList.bottom - rcList.top) - RH; cty_clamp(); } else offset -= (rcList.bottom - rcList.top) - RH;
            InvalidateRect(w, 0, FALSE); break;
        case ID_DOWN:
            if (g_info) { info_off += info_view_h() - INFO_LH; info_clamp(); } else if (g_scr) { cty_off += (rcList.bottom - rcList.top) - RH; cty_clamp(); } else offset += (rcList.bottom - rcList.top) - RH;
            InvalidateRect(w, 0, FALSE); break;
        case ID_FILTER: if (g_info) info_toggle(w);
            g_only_sel = !g_only_sel; offset = 0; update_filter_btn(); save_settings(); InvalidateRect(w, 0, FALSE); break;
        case ID_RELOAD: start(CMD_LIST); break;
        case ID_LITE:
            g_lite = !g_lite; update_lite_btn(); save_settings();
            status(g_lite ? T(L"«Скачать» уберёт из отмеченных карт повторы: памяти нужно меньше, вид карты тот же.", L"\"Download\" will remove duplicates from the selected maps: less memory, same picture.", L"\"Laden\" entfernt Duplikate aus den markierten Karten: weniger Speicher, gleiches Bild.") : T(L"Карты ставятся как на сервере; уже оптимизированные остаются как есть.", L"Maps are installed as they are on the server; already optimized ones stay as they are.", L"Karten werden wie auf dem Server installiert; bereits optimierte bleiben, wie sie sind."));
            InvalidateRect(w, 0, FALSE); break;
        case ID_CAMAREA:
            g_cam_area = !g_cam_area; update_camarea_btn(); save_settings();
            status(g_cam_area ? T(L"Камеры - только в границах отмеченных карт (с запасом ~5 км). Применится при «Скачать».", L"Cameras only within the selected maps (plus ~5 km). Applied at the next \"Download\".", L"Blitzer nur im Gebiet der markierten Karten (plus ~5 km). Gilt ab dem nächsten \"Laden\".") : T(L"Камеры - по всей стране, а если отмечены карты разных стран, то по всем этим странам. Применится при «Скачать».", L"Cameras of the whole country, or of all countries whose maps are selected. Applied at the next \"Download\".", L"Blitzer im ganzen Land bzw. in allen Ländern der markierten Karten. Gilt ab dem nächsten \"Laden\"."));
            break;
        case ID_GO:
            if (g_scr == SC_BAK) { bak_delete(); break; }
            if (g_scr == SC_NEW) { show_scr(SC_MAIN); start(CMD_UPD); break; }
            if (g_busy && !g_quiet) { g_stop = 1; net_abort(); status(T(L"Останавливаю…", L"Stopping…", L"Wird gestoppt…")); }
            else start(CMD_DOWNLOAD);
            break;
        }
        return 0;
    case WM_CLOSE: {
        int i;
        if (g_scr == SC_KB) kb_save();
        if (g_busy) { g_stop = 1; net_abort(); for (i = 0; i < 30 && g_busy; i++) Sleep(100); }
        if (g_info) KillTimer(w, 1);
        if (g_scr == SC_DIR || g_dir_apply) dir_apply(0);
        if (g_cpick || g_cty_apply) for (i = 0; i < ncord; i++) g_cty[i].on = csel[i];
        save_settings();
        DestroyWindow(w);
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static int app_main(HINSTANCE inst, const WCHAR *cmd)
{
    WNDCLASSW wc; MSG msg; WCHAR c[4][MAX_PATH]; int i, fresh, nav = upd_arg(cmd, L"/nav");      /* /nav - обновились, а вызвал нас СитиГид: его надо будет вернуть */
    for (i = 0; cmd && cmd[i]; i++) if (cmd[i] == '/' && cmd[i + 1] == 'a' && cmd[i + 2] == 'u') g_auto = 1;
    GetModuleFileNameW(0, g_exedir, MAX_PATH); path_dir(g_exedir);
    path_join(g_ini, g_exedir, L"CGMapUpdater.ini");
    { WCHAR lp[MAX_PATH]; path_join(lp, g_exedir, L"CGMapUpdater.log"); log_init(lp); }
    if (upd_arg(cmd, L"/swap")) return upd_swap(nav);
    logw(L"---- запуск CGMapUpdater %s (нативный), %s, папка %s", APP_VER, APP_COPY, g_exedir);
    InitializeCriticalSection(&lock);
    if (nav_begin(g_auto, nav)) return 0;
    cty_init();
    load_settings();
    if (!g_camurl[0]) afmt(g_camurl, sizeof g_camurl, "%s", CAMURL_DEFAULT);   /* «-» - без запасной ссылки */
    if (!g_mapsdir[0] || !dir_exists(g_mapsdir)) { if (candidates(c, 4) > 0) wcpy(g_mapsdir, c[0]); else g_mapsdir[0] = 0; }
    lang_load();
    fresh = cty_default();
    row_get(CAM_CODE);
    set_backupdir();
    scan_local();
    if (!g_sel_saved) for (i = 0; i < nrows; i++) if (rows[i].installed || rows[i].cam) rows[i].selected = 1;   /* первый запуск */
    if (g_sel_saved && g_ini_ver < 25)      /* до 2.5 камеры могли остаться без галочки незаметно - один раз ставим сами */
        for (i = 0; i < nrows; i++) if (rows[i].cam && !rows[i].selected) { rows[i].selected = 1; logw(L"камеры не были отмечены - отмечены при переходе на 2.5"); }
    sync_selection();
    logw(L"папка карт: %s", g_mapsdir);

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc; wc.hInstance = inst; wc.lpszClassName = UPD_CLASS;
    RegisterClassW(&wc);
#ifdef CGCE
    {   /* окно - по рабочей области экрана, не заходя под панель задач */
        RECT wa, tr; int x = 0, y = 0, W = GetSystemMetrics(SM_CXSCREEN), H = GetSystemMetrics(SM_CYSCREEN); HWND tb;
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0) && wa.right - wa.left > 200 && wa.bottom - wa.top > 200) { x = wa.left; y = wa.top; W = wa.right - wa.left; H = wa.bottom - wa.top; }
        tb = FindWindowW(L"HHTaskBar", 0);
        if (tb && GetWindowRect(tb, &tr) && tr.top > y + H / 2 && tr.top < y + H) H = tr.top - y;
        if (g_winh > 200 && g_winh < H + y) H = g_winh;
        logw(L"экран %dx%d, окно %d,%d %dx%d", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), x, y, W, H);
        g_wnd = CreateWindowExW(0, UPD_CLASS, nav_was() ? UPD_TITLE : NAV_TITLE, WS_POPUP | (nav_hold() ? 0 : WS_VISIBLE) | 0x02000000UL /*WS_CLIPCHILDREN*/,
                                x, y, W, H, 0, 0, inst, 0);
    }
#else
    {
        RECT r = { 0, 0, 800, 454 };   /* как 800x480 минус панель задач */
        AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE);
        g_wnd = CreateWindowExW(0, UPD_CLASS, nav_was() ? UPD_TITLE : NAV_TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | (nav_hold() ? 0 : WS_VISIBLE) | WS_CLIPCHILDREN,
                                80, 80, r.right - r.left, r.bottom - r.top, 0, 0, inst, 0);
    }
#endif
    if (!g_wnd) { MessageBoxW(0, T(L"Не удалось создать окно", L"Could not create the window", L"Fenster konnte nicht erstellt werden"), T(L"Карты СитиГид", L"CityGuide maps", L"CityGuide-Karten"), MB_OK); return 1; }
    if (!nav_hold()) { ShowWindow(g_wnd, SW_SHOW); UpdateWindow(g_wnd); }
    nav_attach(g_wnd);
    SetTimer(g_wnd, 8, 2000, 0);
    status(T(L"Папка карт: %s", L"Map folder: %s", L"Kartenordner: %s"), g_mapsdir[0] ? g_mapsdir : T(L"не найдена", L"not found", L"nicht gefunden"));
    start(CMD_LIST);
    if (fresh && g_lang && !g_auto) { g_cty_first = 1; cty_open(g_wnd); }      /* карт ещё нет и язык не русский: Россия, скорее всего, не нужна - сразу спросить страны */
    while (GetMessageW(&msg, 0, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    logw(L"выход");
    if (g_relaunch) {
        nav_end(g_nav, g_mapsdir, 0);           /* навигатор вернёт уже новая версия */
        if (upd_launch(nav_was())) return 0;
    }
    nav_end(g_nav, g_mapsdir, !g_auto && wcmp(g_nav, L"-"));
    return 0;
}

#ifdef CGCE
__attribute__((section(".text.entry"))) int CeEntry(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)prev; (void)show; (void)inst;
    return app_main(GetModuleHandleW(0), cmd);
}
#else
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)prev; (void)show;
    return app_main(inst, cmd);
}
#endif
