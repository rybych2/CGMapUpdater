/* Установщик загрузчика карт с SD-карты, без инженерного меню.
   © 2026 Alexander Rybalkin

   Как он запускается (разбор G3NavHMI.exe): плитка «Навигация» -> Navi_Softkey_MAP (0x48a6a4). Если навигатор
   ещё не работает, поднимается событие "updatet_Navi", и поток 0x433f38 ищет \SDMemory\UPDATE\Updater.exe.
   Нашёл - запускает, ждёт завершения и только потом запускает навигатор. Имя и папка зашиты в оболочке.
   \SDMemory - это SD-карта; USB-флешка видна как \USBDevice, с неё так запустить нельзя.

   Что делает: копирует CGMapUpdater.exe (лежит рядом) в папку СитиГида, в default.ini пишет путь к нему
   (UpdaterPath=), в LangPack800x480.rsr открывает закомментированные пункты меню cg_update (подписывая его)
   и ещё три полезных: «Детализация карты», «Снимок экрана», «Треки» (g_extra).
   По желанию (галочка) увеличивает кэш объектов карты в CityGuideCE.exe с 9 до 60 МБ: одна константа, и только если
   это в точности версия 7.9.7.240 (exe_look). Правятся файлы, которые уже стоят на магнитоле, свои версии взамен
   не подкладываются.
   Если оболочка другая или SD-карты нет, Updater.exe запускают руками из проводника (g_hand). СитиГид на других
   магнитолах лежит в другой папке, поэтому папку ищем (find_cg).

   Замена файла: пишем рядом X.new, перечитываем и сверяем, затем удаляем X и переименовываем X.new.
   Если питание пропало между двумя последними шагами, X нет, а X.new заведомо целый - recover() доделает. */
#include "plat.h"
#include "zl.h"

#define SETUP_CLASS L"CGSETUP"
#define NAV_CLASS L"CITYGUIDE_CLASS_WND"
#define STOCK_UPD L"\\ResidentFlash\\CityGuide\\updater.exe"
/* Номер установщика - свой. Номер загрузчика (APP_VER в plat.h) поднимаем, только когда меняется сам загрузчик:
   иначе всем предложится обновление, в котором ничего нового. */
#define SETUP_VER L"2.9.6"
#define LANGPACK L"LangPack800x480.rsr"
#define LOADER L"CGMapUpdater.exe"
#define ID_B0 200
#define ID_CHK 210
#ifndef WM_SETTEXT
#define WM_SETTEXT 0x000C
#endif
#define BTN_CLASS L"CGSETUP_BTN"
#define AGAIN_MS 20000                  /* столько после выхода повторный запуск считаем лишним касанием плитки */
#define AUTO_S 20                       /* всё уже установлено - сами продолжаем через столько секунд */

typedef unsigned char u8;
typedef unsigned u32;

static WCHAR g_cg[MAX_PATH], g_src[MAX_PATH], g_target[MAX_PATH], g_mark[MAX_PATH];
static HWND g_wnd, g_btn[3], g_chk, g_down;          /* g_chk - галочка «кэш 60 МБ», g_down - что сейчас нажато */
static HFONT g_ft, g_fb, g_fbs, g_fbtn, g_fb2, g_fb3, g_fsub;
static WCHAR g_root[MAX_PATH];           /* пусто; при проверке на ПК - папка, изображающая корень магнитолы */
static int g_hand, g_chkvis, g_want;    /* запустили руками; галочка показана; она отмечена */
static WCHAR g_title[120], g_body[1400];
static int g_act[3], g_nbtn, g_bad, g_count;
static DWORD g_born, g_tick;
static WCHAR g_why[300];                /* причина неудачи */

enum { A_NONE, A_INSTALL, A_REMOVE, A_EXIT, A_MAPS, A_ASIDE, A_ASKDEL, A_DEL, A_BACK, A_START };

/* ---------------------------------------------------------------- системные функции, которых нет в imports.txt */
typedef HANDLE (WINAPI *CreateEvent_t)(void *, BOOL, BOOL, LPCWSTR);
typedef DWORD (WINAPI *Wait_t)(HANDLE, DWORD);
typedef BOOL (WINAPI *Flush_t)(HANDLE);
typedef BOOL (WINAPI *RmDir_t)(LPCWSTR);
static CreateEvent_t pCreateEvent; static Wait_t pWait; static Flush_t pFlush; static RmDir_t pRmDir;
static HANDLE g_ev;                     /* событие оболочки: плитку «Навигация» нажали ещё раз */

static void sys_init(void)
{
#ifdef CGCE
    HINSTANCE h = GetModuleHandleW(L"coredll.dll");
    if (!h) h = LoadLibraryW(L"coredll.dll");
    if (!h) return;
    pCreateEvent = (CreateEvent_t)GetProcAddressW(h, L"CreateEventW");
    pWait = (Wait_t)GetProcAddressW(h, L"WaitForSingleObject");
    pFlush = (Flush_t)GetProcAddressW(h, L"FlushFileBuffers");
    pRmDir = (RmDir_t)GetProcAddressW(h, L"RemoveDirectoryW");
#else
    pCreateEvent = (CreateEvent_t)CreateEventW; pWait = WaitForSingleObject; pFlush = FlushFileBuffers; pRmDir = RemoveDirectoryW;
#endif
}
/* Съесть повторное нажатие плитки: иначе оболочка, дождавшись нас, запустит установщик ещё раз. */
static int tile_again(void) { return g_ev && pWait && pWait(g_ev, 0) == 0; }

/* ---------------------------------------------------------------- файлы */
static void why(const WCHAR *what, const WCHAR *path)
{
    DWORD e = GetLastError();
    wfmt(g_why, 300, L"%s: %s (%u)", what, path_name(path), (unsigned)e);
    logw(L"ОШИБКА: %s", g_why);
}
static u8 *load(const WCHAR *p, u32 *n, u32 max)        /* с двумя нулями в конце */
{
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    DWORD sz, got = 0, r; u8 *b;
    if (h == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(h, 0);
    b = sz <= max ? (u8 *)malloc(sz + 2) : 0;
    while (b && got < sz) { if (!ReadFile(h, b + got, sz - got > 65536 ? 65536 : sz - got, &r, 0) || !r) { free(b); b = 0; } else got += r; }
    CloseHandle(h);
    if (!b) return 0;
    b[sz] = b[sz + 1] = 0; *n = sz;
    return b;
}
static int save_plain(const WCHAR *p, const u8 *b, u32 n)
{
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    u32 done = 0; DWORD w; int ok = 1;
    if (h == INVALID_HANDLE_VALUE) return 0;
    while (ok && done < n) { u32 k = n - done > 65536 ? 65536 : n - done; ok = WriteFile(h, b + done, k, &w, 0) && w == k; done += k; }
    if (ok && pFlush) pFlush(h);
    CloseHandle(h);
    return ok;
}
static int file_is(const WCHAR *p, const u8 *b, u32 n)  /* содержимое файла ровно такое */
{
    u32 m; u8 *c = load(p, &m, 0x4000000); int r = c && m == n && !memcmp(b, c, n);
    free(c); return r;
}
static int replace_file(const WCHAR *p, const u8 *b, u32 n)
{
    WCHAR t[MAX_PATH]; wcpy(t, p); wcat(t, L".new");
    if (!save_plain(t, b, n)) { why(T(L"не удалось записать", L"could not write", L"Schreiben fehlgeschlagen"), t); DeleteFileW(t); return 0; }
    if (!file_is(t, b, n)) { why(T(L"записалось с ошибкой", L"was written with errors", L"fehlerhaft geschrieben"), t); DeleteFileW(t); return 0; }
    if (file_exists(p) && !DeleteFileW(p)) { why(T(L"не удалось заменить", L"could not replace", L"Ersetzen fehlgeschlagen"), p); DeleteFileW(t); return 0; }
    if (!MoveFileW(t, p)) { why(T(L"не удалось заменить", L"could not replace", L"Ersetzen fehlgeschlagen"), p); return 0; }
    logw(L"записан %s, %u байт", p, n);
    return 1;
}
static void recover(const WCHAR *name)
{
    WCHAR p[MAX_PATH], t[MAX_PATH]; path_join(p, g_cg, name); wcpy(t, p); wcat(t, L".new");
    if (!file_exists(t)) return;
    if (file_exists(p)) { DeleteFileW(t); logw(L"убран недописанный %s", t); }
    else logw(L"прошлая замена прервалась, %s %s", p, MoveFileW(t, p) ? L"восстановлен" : L"НЕ восстановлен");
}
/* сохранить оригинал один раз: повторная установка его не затирает */
static int backup(const WCHAR *name, const u8 *b, u32 n)
{
    WCHAR d[MAX_PATH], p[MAX_PATH]; u32 m; u8 *c;
    path_join(d, g_cg, L"CGMapUpdater.bak"); CreateDirectoryW(d, 0); path_join(p, d, name);
    if (file_exists(p)) { c = load(p, &m, 0x4000000); free(c); if (c && m) return 1; }
    if (save_plain(p, b, n) && file_is(p, b, n)) { logw(L"оригинал сохранён: %s", p); return 1; }
    why(T(L"не удалось сохранить копию", L"could not back up", L"Sicherung fehlgeschlagen"), p); DeleteFileW(p);
    return 0;
}

/* ---------------------------------------------------------------- ini СитиГида: UTF-16 без метки, с меткой или однобайтный */
typedef struct { WCHAR *t; int n, wide, bom; } Text;
static int text_load(Text *x, const WCHAR *p)
{
    u32 n, i; u8 *b = load(p, &n, 1000000); int k = 0;
    memset(x, 0, sizeof *x);
    if (!b) return 0;
    x->bom = n >= 2 && b[0] == 0xFF && b[1] == 0xFE; x->wide = x->bom || (n >= 2 && !b[1]);
    x->t = (WCHAR *)malloc((n + 600) * sizeof(WCHAR));
    if (x->t) {
        if (x->wide) for (i = x->bom ? 2 : 0; i + 1 < n; i += 2) x->t[k++] = (WCHAR)(b[i] | b[i + 1] << 8);
        else for (i = 0; i < n; i++) x->t[k++] = b[i];
        x->t[k] = 0; x->n = k;
    }
    free(b);
    return x->t != 0;
}
static u8 *text_bytes(const Text *x, u32 *n)
{
    u8 *b = (u8 *)malloc((u32)x->n * 2 + 4); u32 k = 0; int i;
    if (!b) return 0;
    if (x->bom) { b[k++] = 0xFF; b[k++] = 0xFE; }
    for (i = 0; i < x->n; i++) { b[k++] = (u8)x->t[i]; if (x->wide) b[k++] = (u8)(x->t[i] >> 8); }
    *n = k; return b;
}
static int at(const WCHAR *t, const WCHAR *s) { while (*s) if (*t++ != *s++) return 0; return 1; }
static int ini_find(const Text *x, const WCHAR *key)    /* место значения; -1 - строки нет. key - с «=» */
{
    int i;
    for (i = 0; i < x->n; ) {
        if (at(x->t + i, key)) return i + wlen(key);
        while (i < x->n && x->t[i] != '\n') i++;
        i++;
    }
    return -1;
}
static void ini_get(const Text *x, const WCHAR *key, WCHAR *out, int max)
{
    int i = ini_find(x, key), k = 0;
    if (i >= 0) while (k < max - 1 && x->t[i] && x->t[i] != '\r' && x->t[i] != '\n') out[k++] = x->t[i++];
    out[k] = 0;
}
/* заменить [a, b) на s; в буфере есть запас 600 знаков */
static void splice(Text *x, int a, int b, const WCHAR *s)
{
    int k = wlen(s), i, d = k - (b - a);
    if (d > 0) for (i = x->n; i >= b; i--) x->t[i + d] = x->t[i];
    else if (d < 0) for (i = b; i <= x->n; i++) x->t[i + d] = x->t[i];
    for (i = 0; i < k; i++) x->t[a + i] = s[i];
    x->n += d;
}
static void ini_set(Text *x, const WCHAR *key, const WCHAR *val)
{
    int i = ini_find(x, key), e;
    if (i < 0) {
        if (x->n && x->t[x->n - 1] != '\n') splice(x, x->n, x->n, L"\r\n");
        splice(x, x->n, x->n, key); i = x->n; splice(x, i, i, L"\r\n");
    }
    for (e = i; e < x->n && x->t[e] != '\r' && x->t[e] != '\n'; e++) ;
    splice(x, i, e, val);
}

/* ---------------------------------------------------------------- меню внутри LangPack800x480.rsr (это zip) */
static u32 rd16(const u8 *p) { return (u32)(p[0] | p[1] << 8); }
static u32 rd32(const u8 *p) { return rd16(p) | rd16(p + 2) << 16; }
static void wr16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void wr32(u8 *p, u32 v) { wr16(p, v); wr16(p + 2, v >> 16); }
static u32 crc32(const u8 *p, u32 n)
{
    static u32 t[256]; u32 c = 0xFFFFFFFFu, i, k;
    if (!t[1]) for (i = 0; i < 256; i++) { for (c = i, k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; t[i] = c; }
    for (c = 0xFFFFFFFFu; n--; ) c = t[(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}
static int find(const Text *x, const WCHAR *s, int from)
{
    int i; for (i = from; i < x->n; i++) if (x->t[i] == s[0] && at(x->t + i, s)) return i;
    return -1;
}
/* место k внутри <!-- ... --> (в том числе многострочного) */
static int in_comment(const Text *x, int k)
{
    for (; k >= 0; k--) { if (at(x->t + k, L"-->")) return 0; if (at(x->t + k, L"<!--")) return 1; }
    return 0;
}
/* начало ближайшего выше тега tag; -1 - нет */
static int above(const Text *x, int k, const WCHAR *tag) { for (; k >= 0; k--) if (at(x->t + k, tag) && !in_comment(x, k)) return k; return -1; }
/* пункт вынесен плиткой в меню «Разное» (так сделано в чужих сборках) */
static int in_other(const Text *x, const WCHAR *name)
{
    int k, m;
    for (k = find(x, name, 0); k >= 0; k = find(x, name, k + 1)) {
        if (k < 6 || !at(x->t + k - 6, L"<item ") || in_comment(x, k)) continue;
        m = above(x, k, L"<menu name=\"");
        if (m >= 0 && at(x->t + m, L"<menu name=\"other\"")) return 1;
    }
    return 0;
}
#define ITEM L"    <subseting name=\"cg_update\" info=\"@cg_update_info\" layout=\"Action_info\"/>\r\n"
#define MAPSET L"<setting name=\"settings_map\""
/* Место для пункта - раздел «Карты», после первого пункта. -1 - такого раздела нет. */
static int menu_place(const Text *x)
{
    int k, e, i;
    for (k = find(x, MAPSET, 0); k >= 0 && in_comment(x, k); k = find(x, MAPSET, k + 1)) ;
    if (k < 0 || (e = find(x, L"</setting>", k)) < 0) return -1;
    for (i = find(x, L"<subseting ", k); i >= 0 && i < e; i = find(x, L"<subseting ", i + 1)) {
        if (in_comment(x, i)) continue;
        while (i < e && x->t[i] != '\n') i++;
        return i < e && !in_comment(x, i) ? i + 1 : -1;
    }
    return -1;
}
/* пункт меню name (вида name="cg_update") в general.xml. show: 1 - открыть, 0 - спрятать, -1 - только посмотреть.
   Возвращает: 1 - виден, 0 - закомментирован (до правки), -1 - пункта нет или он записан незнакомо. */
static int menu_at(Text *x, int k, int show, int *changed)      /* k - место name="..." */
{
    int s, e, q;
    for (s = k; s > 0 && x->t[s] != '<'; s--) ;
    if (at(x->t + s, L"<!--")) {                                /* <!--subseting name="cg_update" .../--> */
        e = find(x, L"-->", k);
        if (e < 0 || x->t[e - 1] != '/') return -1;
        if (show == 1) { splice(x, e, e + 3, L">"); splice(x, s, s + 4, L"<"); *changed = 1; }
        return 0;
    }
    if (!at(x->t + s, L"<subseting")) return -1;
    e = find(x, L"/>", k);
    if (e < 0) return -1;
    for (q = s; q > 0 && x->t[q - 1] == ' '; q--) ;
    if (q >= 4 && at(x->t + q - 4, L"<!--")) {                  /* <!-- <subseting name="cg_update" .../> --> */
        int z = e + 2; while (x->t[z] == ' ') z++;
        if (!at(x->t + z, L"-->")) return -1;
        if (show == 1) { splice(x, e + 2, z + 3, L""); splice(x, q - 4, s, L""); *changed = 1; }
        return 0;
    }
    if (in_comment(x, s)) return -1;                            /* внутри большого закомментированного куска */
    if (show == 0) { splice(x, e, e + 2, L"/-->"); splice(x, s, s + 1, L"<!--"); *changed = 1; }
    return 1;
}
/* Пункт может встретиться дважды: закомментированный заводской и дописанный кем-то открытый. Есть открытый - второй не
   открываем, иначе в меню было бы две одинаковые строки. */
static int menu_item(Text *x, const WCHAR *name, int show, int *changed)
{
    int k, hid = -1;
    for (k = find(x, name, 0); k >= 0; k = find(x, name, k + 1)) {
        int st = menu_at(x, k, -1, 0);
        if (st == 1) return show == 0 ? menu_at(x, k, 0, changed) : 1;
        if (!st && hid < 0) hid = k;
    }
    return hid < 0 ? -1 : menu_at(x, hid, show, changed);
}
static int in_set(const Text *x, int k, const WCHAR *set) { int i = above(x, k, L"<setting "); return i >= 0 && at(x->t + i, set); }
static int g_inmaps;            /* cg_update стоит (или встанет) в разделе «Карты»: 1 - раздел в «Настройках», 2 - плитка в «Разном» */
/* Наш пункт cg_update. Заводской спрятан в общем списке «Настройки» (settings1), а искать его естественнее в «Картах»: туда и
   вписываем строку, заводскую не трогаем. Открытый прежним установщиком в общем списке - прячем и переносим.
   Если чужая сборка держит пункт где-то ещё, там его и оставляем. show - как у menu_item.
   Возвращает, что было: 1 - виден, 2 - виден в общем списке, пора перенести, 0 - скрыт или его нет, но вписать есть куда, -1 - некуда. */
static int menu_cg(Text *x, int show, int *changed)
{
    int k, vis = -1, hid = -1, pl = menu_place(x), res;
    for (k = find(x, L"name=\"cg_update\"", 0); k >= 0; k = find(x, L"name=\"cg_update\"", k + 1)) {
        int st = menu_at(x, k, -1, 0);
        if (st == 1 && vis < 0) vis = k;
        if (!st && hid < 0) hid = k;
    }
    k = vis >= 0 ? vis : hid;
    if (k < 0 && pl < 0) return -1;
    if (pl >= 0 && (k < 0 || in_set(x, k, L"<setting name=\"settings1\""))) {      /* место - в «Картах» */
        g_inmaps = 1; res = vis >= 0 ? 2 : 0;
        if (vis >= 0 && show >= 0) menu_at(x, vis, 0, changed);
        if (show == 1) { pl = menu_place(x); splice(x, pl, pl, ITEM); *changed = 1; }
    } else {
        g_inmaps = in_set(x, k, MAPSET); res = vis >= 0;
        if (show == 0 && vis >= 0) {
            int s = vis; while (s > 0 && x->t[s - 1] != '\n') s--;
            if (g_inmaps && at(x->t + s, ITEM)) { splice(x, s, s + wlen(ITEM), L""); *changed = 1; }        /* вписан нами - убираем строку целиком */
            else menu_at(x, vis, 0, changed);
        }
        if (show == 1 && vis < 0) menu_at(x, hid, 1, changed);
    }
    if (g_inmaps && in_other(x, L"name=\"settings_map\"")) g_inmaps = 2;
    return res;
}
static void label(Text *x, const WCHAR *key, const WCHAR *val, int *changed)
{
    int i = find(x, key, 0), e;
    if (i < 0) {                                                /* надписи нет: вписать строкой ниже «Карт» */
        WCHAR t[160];
        i = find(x, L"<string name=\"settings_map\" ", 0);
        if (i < 0 || in_comment(x, i)) return;
        while (i < x->n && x->t[i] != '\n') i++;
        if (i >= x->n) return;
        wfmt(t, 160, L"      <string %s%s\"/>\r\n", key, val);
        splice(x, i + 1, i + 1, t); *changed = 1; return;
    }
    i += wlen(key);
    for (e = i; e < x->n && x->t[e] != '"'; e++) if (x->t[e] == '\n') return;
    if (e - i == wlen(val) && at(x->t + i, val)) return;
    splice(x, i, e, val); *changed = 1;
}
#define L_NAME L"name=\"cg_update\" value=\""
#define L_INFO L"name=\"cg_update_info\" value=\""
static const struct { const char *entry; const WCHAR *name, *info; } g_ent[4] = {
    { "general/general.xml", 0, 0 },
    { "rus/rus.xml", L"Обновить карты", L"карты и камеры" },
    { "eng/eng.xml", L"Update maps", L"maps and cameras" },
    { "de/de.xml", L"Karten laden", L"Karten und Blitzer" },
};
typedef struct { u32 lo, dataoff, oldc, newc, crc, usize; u8 *data; int ci; } Patch;

static u8 *deflate_raw(const u8 *b, u32 n, u32 *out)            /* поток zlib без заголовка и суммы */
{
    u32 max = n + n / 8 + 1024; u8 *d = (u8 *)malloc(max); int k;
    if (!d) return 0;
    k = zl_deflate(b, (int)n, d, (int)max, 0, 0, 0);
    if (k < 7) { free(d); return 0; }
    *out = (u32)k - 6; memmove(d, d + 2, *out);
    return d;
}
/* Рабочие, но спрятанные разработчиками пункты; g_xst - состояние каждого, как у menu_item. При удалении они
   остаются: выбранная детализация и включённая запись трека продолжают действовать, без пунктов их было бы
   не изменить. Нет пункта в этой версии СитиГида - не беда. */
#define NEXTRA 3
static const WCHAR *const g_extra[NEXTRA] = { L"name=\"subset_quality\"", L"name=\"screenshot\"", L"name=\"settings_tracks\"" };
static int g_xst[NEXTRA];
/* Значок пункта - day_2x/cg_update.bmp и _mask. В чужой сборке его может не быть: тогда кладём под этим именем копию
   значка «скачать карты» из того же архива. */
static const char *const g_ico[2][2] = { { "day_2x/downloadmaps.bmp", "day_2x/cg_update.bmp" }, { "day_2x/downloadmaps_mask.bmp", "day_2x/cg_update_mask.bmp" } };
/* show: 1 - открыть пункты, 0 - спрятать cg_update, -1 - только проверить. Состояние cg_update (как у menu_item) в *state.
   Возвращает 1 - *out новый файл, 0 - менять нечего, -1 - ошибка (g_why). */
static int menu_patch(const u8 *b, u32 n, int show, int *state, u8 **out, u32 *outn)
{
    Patch pt[4]; int np = 0, i, j, res = -1; u32 e, cnt, cd, cdsz, p, k, total = 0, pos, w, ico[2] = { 0, 0 }, add = 0, end; int have = 0; u8 *o = 0, *raw = 0;
    SYSTEMTIME st; u32 now;
    const WCHAR *bad = T(L"меню СитиГида незнакомого вида", L"unknown layout of the CityGuide menu", L"unbekannter Aufbau des CityGuide-Menüs");
    *state = -1; g_why[0] = 0;
    if (n < 22) goto fail;
    for (e = n - 22; rd32(b + e) != 0x06054B50u; e--) if (!e || n - e > 66000) goto fail;
    cnt = rd16(b + e + 10); cdsz = rd32(b + e + 12); cd = rd32(b + e + 16);
    if (cd > e || cdsz > e - cd) goto fail;
    GetLocalTime(&st);
    now = (u32)(((st.wYear < 1980 ? 0 : st.wYear - 1980) & 127) << 9 | st.wMonth << 5 | st.wDay) << 16 | (u32)(st.wHour << 11 | st.wMinute << 5 | st.wSecond / 2);
    for (p = cd, i = 0; i < (int)cnt; i++, p = k) {
        u32 nl, lo, off, csz, usz, m; Text x; int ch = 0; u32 un;
        if (p + 46 > e || rd32(b + p) != 0x02014B50u) goto fail;
        nl = rd16(b + p + 28); k = p + 46 + nl + rd16(b + p + 30) + rd16(b + p + 32);
        if (k > e) goto fail;
        for (j = 0; j < 2; j++) {
            if (nl == strlen(g_ico[j][0]) && !memcmp(b + p + 46, g_ico[j][0], nl)) ico[j] = p;
            if (nl == strlen(g_ico[j][1]) && !memcmp(b + p + 46, g_ico[j][1], nl)) have = 1;
        }
        for (j = 0; j < 4; j++) if (nl == strlen(g_ent[j].entry) && !memcmp(b + p + 46, g_ent[j].entry, nl)) break;
        if (j == 4 || np == 4 || (j && show != 1)) continue;
        lo = rd32(b + p + 42); csz = rd32(b + p + 20); usz = rd32(b + p + 24); m = rd16(b + p + 10);
        if (lo > cd || cd - lo < 30 || rd32(b + lo) != 0x04034B50u || (rd16(b + lo + 6) & 9) || (m != 0 && m != 8) || usz > 4000000) goto fail;
        off = lo + 30 + rd16(b + lo + 26) + rd16(b + lo + 28);
        if (off > cd || csz > cd - off || (m == 0 && csz != usz)) goto fail;
        raw = (u8 *)malloc(usz + 16);
        if (!raw) goto fail;
        if (m) { if (zl_inflate(b + off, (int)csz, raw, (int)usz, 1) != (int)usz) goto fail; }
        else memcpy(raw, b + off, usz);
        if (crc32(raw, usz) != rd32(b + p + 16)) goto fail;
        if (usz < 4 || raw[0] != 0xFF || raw[1] != 0xFE) { if (!j) goto fail; free(raw); raw = 0; continue; }
        memset(&x, 0, sizeof x); x.wide = x.bom = 1;
        x.t = (WCHAR *)malloc(usz + 1200);
        if (!x.t) goto fail;
        for (un = 2; un + 1 < usz; un += 2) x.t[x.n++] = (WCHAR)rd16(raw + un);
        x.t[x.n] = 0; free(raw); raw = 0;
        if (!j) {
            int q;
            *state = menu_cg(&x, show, &ch);
            for (q = 0; q < NEXTRA; q++) g_xst[q] = in_other(&x, g_extra[q]) ? 1 : menu_item(&x, g_extra[q], show == 1 ? 1 : -1, &ch);      /* уже плиткой в «Разном» - второй раз не открываем */
        }
        else { label(&x, L_NAME, g_ent[j].name, &ch); label(&x, L_INFO, g_ent[j].info, &ch); }
        if (ch) {
            Patch *q = &pt[np]; raw = text_bytes(&x, &un); free(x.t);
            if (!raw) goto fail;
            q->lo = lo; q->dataoff = off; q->oldc = csz; q->usize = un; q->crc = crc32(raw, un); q->ci = (int)(p - cd);
            q->data = deflate_raw(raw, un, &q->newc);
            if (!q->data) goto fail;
            np++;
            { u8 *t = (u8 *)malloc(un + 16); int same = t && zl_inflate(q->data, (int)q->newc, t, (int)un, 1) == (int)un && !memcmp(t, raw, un); free(t); if (!same) goto fail; }
            free(raw); raw = 0;
            total += q->newc;
        } else free(x.t);
    }
    if (*state < 0) goto fail;
    if (!np) { res = 0; goto done; }
    for (i = 1; i < np; i++) for (j = i; j > 0 && pt[j].lo < pt[j - 1].lo; j--) { Patch t = pt[j]; pt[j] = pt[j - 1]; pt[j - 1] = t; }
    if (show == 1 && !have && ico[0] && ico[1] && cnt < 65000) for (add = 1, i = 0; i < 2; i++) {
        u32 lo = rd32(b + ico[i] + 42), csz = rd32(b + ico[i] + 20), off;
        if (lo > cd || cd - lo < 30 || rd32(b + lo) != 0x04034B50u || rd16(b + ico[i] + 8) & 1) { add = 0; break; }
        off = lo + 30 + rd16(b + lo + 26) + rd16(b + lo + 28);
        if (off > cd || csz > cd - off) { add = 0; break; }
        total += csz + 256;
    }
    o = (u8 *)malloc(n + total);
    if (!o) goto fail;
    for (pos = 0, w = 0, i = 0; i < np; i++) {
        u8 *h; Patch *q = &pt[i];
        memcpy(o + w, b + pos, q->dataoff - pos); h = o + w + (q->lo - pos); w += q->dataoff - pos;
        wr16(h + 6, 0); wr16(h + 8, 8); wr32(h + 10, now); wr32(h + 14, q->crc); wr32(h + 18, q->newc); wr32(h + 22, q->usize);
        memcpy(o + w, q->data, q->newc); w += q->newc; pos = q->dataoff + q->oldc;
    }
    memcpy(o + w, b + pos, cd - pos); w += cd - pos;
    if (add) for (i = 0; i < 2; i++) {                          /* сами значки: сразу за последней записью */
        const u8 *c = b + ico[i]; u32 lo = rd32(c + 42), csz = rd32(c + 20), nl = (u32)strlen(g_ico[i][1]); u8 *h = o + w;
        memcpy(h, b + lo, 30); wr16(h + 6, rd16(c + 8) & ~8u); wr16(h + 8, rd16(c + 10)); memcpy(h + 10, c + 12, 16); wr16(h + 26, nl); wr16(h + 28, 0);
        memcpy(h + 30, g_ico[i][1], nl); memcpy(h + 30 + nl, b + lo + 30 + rd16(b + lo + 26) + rd16(b + lo + 28), csz);
        ico[i] |= 0x80000000u; add = i ? add : w; if (i) k = w; w += 30 + nl + csz;
    }
    memcpy(o + w, b + cd, n - cd);                              /* оглавление и конец */
    for (p = w, i = 0; i < (int)cnt; i++, p += 46 + rd16(o + p + 28) + rd16(o + p + 30) + rd16(o + p + 32)) {
        u32 lo = rd32(o + p + 42), d = 0;
        for (j = 0; j < np; j++) {
            Patch *q = &pt[j];
            if (q->lo < lo) d += q->newc - q->oldc;
            if (q->lo == lo && q->ci == (int)(p - w)) {
                /* СитиГид перечитывает XML, только если дата записи другая: следим, чтобы она точно изменилась */
                u32 t = now == rd32(o + p + 12) ? now ^ 1 : now;
                wr16(o + p + 8, 0); wr16(o + p + 10, 8); wr32(o + p + 12, t); wr32(o + p + 16, q->crc); wr32(o + p + 20, q->newc); wr32(o + p + 24, q->usize);
            }
        }
        wr32(o + p + 42, lo + d);
    }
    end = n - cd;
    if (add) {                                                  /* и строки о них в конец оглавления */
        u32 sz = 0, at0 = w + cdsz, len[2];
        for (i = 0; i < 2; i++) sz += len[i] = 46 + (u32)strlen(g_ico[i][1]);
        memmove(o + at0 + sz, o + at0, n - cd - cdsz);
        for (i = 0; i < 2; i++) {
            u8 *h = o + at0; memcpy(h, b + (ico[i] & 0x7FFFFFFFu), 46); wr16(h + 8, rd16(h + 8) & ~8u); wr16(h + 28, len[i] - 46); wr32(h + 30, 0); wr32(h + 42, i ? k : add);
            memcpy(h + 46, g_ico[i][1], len[i] - 46); at0 += len[i];
        }
        end += sz; e += sz;
        wr16(o + w + (e - cd) + 8, cnt + 2); wr16(o + w + (e - cd) + 10, cnt + 2); wr32(o + w + (e - cd) + 12, cdsz + sz);
        logw(L"значок пункта добавлен");
    }
    wr32(o + w + (e - cd) + 16, w);
    for (i = 0; i < np; i++) for (p = w, j = 0; j < (int)cnt; j++, p += 46 + rd16(o + p + 28) + rd16(o + p + 30) + rd16(o + p + 32))
        if ((int)(p - w) == pt[i].ci) { wr32(o + rd32(o + p + 42) + 10, rd32(o + p + 12)); break; }     /* та же дата и у самой записи */
    *outn = w + end; *out = o; o = 0; res = 1;
    goto done;
fail:
    if (!g_why[0]) wcpy(g_why, bad);
    logw(L"ОШИБКА: %s", g_why);
done:
    free(raw); free(o);
    for (i = 0; i < np; i++) free(pt[i].data);
    return res;
}

/* ---------------------------------------------------------------- состояние и действия */
static u32 s_newer;             /* загрузчик на магнитоле обновился сам и новее, чем на карте: сборка, иначе 0 */
static int s_exe, s_same, s_path, s_menu, s_extra;              /* загрузчик есть; он тот же; путь прописан; пункт виден на своём месте; остальные пункты открыты */
static int s_move;              /* пункт виден, но в общем списке «Настройки»: его открыл прежний установщик */
static int x_sup;               /* СитиГид умеет UpdaterPath=. Если нет, только копируем загрузчик: запускать его придётся вручную */
static int s_nomenu;            /* пункта cg_update в языковом пакете нет совсем (чужая сборка), пакет незнакомый или его нет */
#define HAND (!x_sup || s_nomenu)       /* из меню загрузчик не открыть: только скопировать, запускать вручную */
#define ALL_SET (s_same && (HAND || (s_path && s_menu && s_extra)))

static void lang_get(void)
{
    static const WCHAR *f[2] = { L"settings.ini", L"default.ini" }; WCHAR p[MAX_PATH], v[16]; int i; Text x;
    for (i = 0; i < 2; i++) {
        path_join(p, g_cg, f[i]);
        if (!text_load(&x, p)) continue;
        ini_get(&x, L"language_id=", v, 16); free(x.t);
        if (!v[0]) continue;
        g_lang = !wcmp(v, L"29301") || !wcmp(v, L"30059") ? 0 : !wcmp(v, L"25701") ? 2 : 1;      /* как в загрузчике: украинский - русские надписи, неизвестный - английские */
        logw(L"язык: %s, language_id=%s", g_lang == 1 ? L"английский" : g_lang == 2 ? L"немецкий" : L"русский", v);
        return;
    }
}
/* CityGuideCE.exe: знает ли он про UpdaterPath= (без этого пункт меню ничего не запустит), какая это версия и можно ли
   увеличить кэш объектов карты. Правка - 5 байт: предел кэша 9 000 000 -> 60 000 000 и последняя цифра строки FileVersion,
   7.9.7.240 -> 7.9.7.241: её СитиГид пишет на экране загрузки, по ней видно, что патч стоит. Файл должен совпадать с
   версией 7.9.7.240 целиком (размер и CRC32, оба места при подсчёте считаются прежними), иначе не трогаем.
   Установщики 2.9-2.9.4 номер не меняли: такой файл узнаём (x_st = 1) и доводим до нового вида. */
#define NAV_EXE L"CityGuideCE.exe"
#define NAV_VER L"7.9.7.240"
#define NAV_SIZE 5407232u
#define NAV_CRC 0xf1e0e2b4u
#define CACHE_AT 0x2b54e0u
#define CACHE_OLD 9000000u
#define CACHE_NEW 60000000u
#define MARK_AT 0x527f58u               /* последняя цифра FileVersion, UTF-16 */
#define NAV_VER2 L"7.9.7.241"
#define RAM_MIN 300                     /* МБ: у Весты 399, у Калины 128 */
static int x_known, x_big, x_ram;               /* это та самая версия; кэш увеличен; памяти, МБ */
static int x_st;                                /* патч: 0 - нет, 1 - прежний, без номера, 2 - полный */
static WCHAR x_ver[40];
#define CAN_CACHE (x_known && (x_big || x_ram >= RAM_MIN))
#define CACHE_DIRTY (CAN_CACHE && x_st != (g_want ? 2 : 0))
/* вернуть в b исходные байты; ответ - состояние патча, -1 - это не наш файл */
static int nav_orig(u8 *b, u32 n)
{
    u32 c, v;
    if (n != NAV_SIZE) return -1;
    c = rd32(b + CACHE_AT); v = b[MARK_AT];
    if ((c != CACHE_OLD && c != CACHE_NEW) || (v != '0' && v != '1')) return -1;
    wr32(b + CACHE_AT, CACHE_OLD); b[MARK_AT] = '0';
    if (crc32(b, n) != NAV_CRC) return -1;
    return c == CACHE_NEW && v == '1' ? 2 : c == CACHE_NEW || v == '1';
}
static void exe_look(void)
{
    WCHAR p[MAX_PATH]; u32 n, i, v = 0; u8 *b; MEMORYSTATUS ms;
    x_sup = x_known = x_big = x_st = 0; x_ver[0] = 0;
    memset(&ms, 0, sizeof ms); ms.dwLength = sizeof ms; GlobalMemoryStatus(&ms); x_ram = (int)(ms.dwTotalPhys >> 20);
#ifndef CGCE
    { WCHAR t[16]; if (GetEnvironmentVariableW(L"CGSETUP_RAM", t, 16)) x_ram = _wtoi(t); }
#endif
    path_join(p, g_cg, NAV_EXE);
    b = load(p, &n, 0x4000000);
    if (!b) { logw(L"не читается %s", p); return; }
    for (i = 0; i + 16 < n; i++) {
        if (b[i] == 'U' && !x_sup) x_sup = !memcmp(b + i, "UpdaterPath=", 12);
        if (b[i] == 0xBD && !v && rd32(b + i) == 0xFEEF04BDu) v = i;            /* VS_FIXEDFILEINFO */
    }
    if (v) wfmt(x_ver, 40, L"%u.%u.%u.%u", (unsigned)rd16(b + v + 10), (unsigned)rd16(b + v + 8), (unsigned)rd16(b + v + 14), (unsigned)rd16(b + v + 12));
    if (n == NAV_SIZE) {
        int big = rd32(b + CACHE_AT) == CACHE_NEW, st = nav_orig(b, n);
        if (st >= 0) { x_known = 1; x_st = st; x_big = big; }
    }
    free(b);
    logw(L"СитиГид: %s, версия %s, %u байт, UpdaterPath %s, кэш: %s; памяти %d МБ", p, x_ver[0] ? x_ver : L"не определена", n, x_sup ? L"есть" : L"нет",
         !x_known ? L"это не та самая 7.9.7.240, не трогаю" : x_st == 2 ? L"60 МБ, номер 7.9.7.241" : x_big ? L"60 МБ, номер прежний" : L"9 МБ", x_ram);
}
static int do_cache(int big)
{
    WCHAR p[MAX_PATH], d[MAX_PATH]; u32 n; u8 *b; int ok;
    if (!x_known || x_st == (big ? 2 : 0)) return 1;
    logw(L"патч СитиГида: %s", big ? L"кэш 60 МБ, номер 7.9.7.241" : L"возвращаю исходный: кэш 9 МБ, номер 7.9.7.240");
    path_join(p, g_cg, NAV_EXE); path_join(d, g_cg, L"CGMapUpdater.bak"); CreateDirectoryW(d, 0); path_join(d, d, NAV_EXE);
    b = load(p, &n, 0x4000000);
    if (!b) { why(T(L"не читается", L"cannot be read", L"nicht lesbar"), p); return 0; }
    ok = nav_orig(b, n) >= 0;                    /* дальше в b - исходный файл */
    if (!ok) wcpy(g_why, T(L"файл СитиГида изменился", L"the CityGuide file has changed", L"die CityGuide-Datei wurde geändert"));
    if (ok && big && !file_is(d, b, n)) {
        ok = save_plain(d, b, n) && file_is(d, b, n);
        if (ok) logw(L"оригинал сохранён: %s", d); else { why(T(L"не удалось сохранить копию", L"could not back up", L"Sicherung fehlgeschlagen"), d); DeleteFileW(d); }
    }
    if (ok) {
        if (big) { wr32(b + CACHE_AT, CACHE_NEW); b[MARK_AT] = '1'; }
        ok = replace_file(p, b, n);
    }
    free(b); exe_look();
    if (ok && (!x_known || x_st != (big ? 2 : 0))) { ok = 0; wcpy(g_why, T(L"проверка файла СитиГида не прошла", L"the CityGuide file check failed", L"Prüfung der CityGuide-Datei fehlgeschlagen")); }
    if (ok && !big) DeleteFileW(d);              /* файл снова как заводской, копия больше не нужна */
    return ok;
}
/* папка СитиГида: сначала известные места, потом такие же на любом носителе. Если их несколько - первая, где есть UpdaterPath= */
#define MAXCG 8
static WCHAR g_cgs[MAXCG][MAX_PATH]; static int g_ncg;
static void cg_try(const WCHAR *top, const WCHAR *sub)
{
    WCHAR d[MAX_PATH], p[MAX_PATH]; int i, ok;
    if (g_ncg >= MAXCG || wlen(g_root) + wlen(top) + wlen(sub) > MAX_PATH - 60) return;
    wcpy(d, g_root); wcat(d, L"\\"); wcat(d, top); wcat(d, sub);
    path_join(p, d, NAV_EXE); ok = file_exists(p);
    if (!ok) { wcat(p, L".new"); ok = file_exists(p); }          /* замена файла прервалась: recover() доделает */
    if (!ok) return;
    for (i = 0; i < g_ncg; i++) if (!wicmp(g_cgs[i], d)) return;
    wcpy(g_cgs[g_ncg++], d);
}
static void recover(const WCHAR *name);
static int find_cg(void)
{
    static const WCHAR *const top[] = { L"SDMMC", L"StaticStore", L"ReadOnlyFlash" }, *const sub[] = { L"\\CityGuide", L"\\Navi\\CityGuide" };
    WCHAR p[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h; int i, j;
    for (i = 0; i < 3; i++) for (j = 0; j < 2; j++) cg_try(top[i], sub[j]);
    wcpy(p, g_root); wcat(p, L"\\*"); h = FindFirstFileW(p, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != '.') for (j = 0; j < 2; j++) cg_try(fd.cFileName, sub[j]); while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (i = 0; i < g_ncg; i++) { wcpy(g_cg, g_cgs[i]); recover(NAV_EXE); exe_look(); if (x_sup) return 1; }
    if (g_ncg > 1) { wcpy(g_cg, g_cgs[0]); exe_look(); }
    return g_ncg > 0;
}
/* сборка загрузчика по метке (g_buildmark в selfupd.c); 0 - версия до 2.9.1 */
static u32 build_of(const u8 *b, u32 n)
{
    static const char key[] = "CGMU-BUILD\0"; u32 i, k, v;          /* «=» отдельно: самой метки в установщике нет */
    for (i = 0; i + 24 < n; i++) if (b[i] == 'C' && !memcmp(b + i, key, 10) && b[i + 10] == '=') {
        for (v = 0, k = i + 11; b[k] >= '0' && b[k] <= '9' && v < 100000000u; k++) v = v * 10 + (u32)(b[k] - '0');
        if (b[k] == ';') return v;
    }
    return 0;
}
static const WCHAR *inst_ver(void)      /* какая версия стоит на магнитоле */
{
    static WCHAR t[20]; const int p = (int)(s_newer % 100);
    if (!s_newer) return APP_VER;
    if (p) wfmt(t, 20, L"%d.%d.%d", (int)(s_newer / 10000), (int)(s_newer / 100 % 100), p); else wfmt(t, 20, L"%d.%d", (int)(s_newer / 10000), (int)(s_newer / 100 % 100));
    return t;
}
static int exe_ok(const u8 *b, u32 n);
static void look(void)
{
    WCHAR p[MAX_PATH], v[MAX_PATH]; u32 n; u8 *b; Text x; int st = -1;
    s_exe = file_exists(g_target); s_same = s_path = s_menu = s_extra = 0; for (n = 0; n < NEXTRA; n++) g_xst[n] = -1;
    s_newer = 0;
    if (s_exe && (b = load(g_src, &n, 0x4000000)) != 0) { s_same = file_is(g_target, b, n); free(b); }
    if (s_exe && !s_same && (b = load(g_target, &n, 0x4000000)) != 0) { u32 v = exe_ok(b, n) ? build_of(b, n) : 0; free(b); if (v > APP_BUILD) { s_newer = v; s_same = 1; logw(L"загрузчик на ММС новее (%s) - не заменяю", inst_ver()); } }
    path_join(p, g_cg, L"default.ini");
    if (text_load(&x, p)) { ini_get(&x, L"UpdaterPath=", v, MAX_PATH); s_path = !wicmp(v, g_target); free(x.t); }
    path_join(p, g_cg, LANGPACK);
    if ((b = load(p, &n, 0x4000000)) != 0) { menu_patch(b, n, -1, &st, 0, 0); free(b); }
    s_menu = st == 1; s_move = st == 2; s_nomenu = st < 0; s_extra = g_xst[0] && g_xst[1] && g_xst[2];
    logw(L"состояние: загрузчик %s, путь %s, пункт меню %s, детализация/снимок/треки: %d %d %d (1 - открыт, 0 - скрыт, -1 - нет)", !s_exe ? L"не установлен" : s_same ? L"тот же" : L"другой",
         s_path ? L"прописан" : L"не прописан", st == 1 ? L"виден" : st == 2 ? L"виден в общем списке" : st == 0 ? L"скрыт" : L"не найден", g_xst[0], g_xst[1], g_xst[2]);
}
static int do_ini(int install)
{
    WCHAR p[MAX_PATH], v[MAX_PATH]; Text x, o; u32 n, m; u8 *b, *orig; int ok = 0;
    path_join(p, g_cg, L"default.ini");
    if (!text_load(&x, p)) { why(T(L"не читается", L"cannot be read", L"nicht lesbar"), p); return 0; }
    ini_get(&x, L"UpdaterPath=", v, MAX_PATH);
    if (install) {
        if (!wicmp(v, g_target)) { free(x.t); return 1; }
        orig = load(p, &m, 1000000); ok = orig && backup(L"default.ini", orig, m); free(orig);
        if (!ok) { free(x.t); return 0; }
        wcpy(v, g_target);
    } else {
        if (wicmp(v, g_target)) { free(x.t); return 1; }       /* путь уже чужой - не трогаем */
        v[0] = 0; path_join(p, g_cg, L"CGMapUpdater.bak\\default.ini");
        if (text_load(&o, p)) { ini_get(&o, L"UpdaterPath=", v, MAX_PATH); free(o.t); }
        if (!v[0] || !wicmp(v, g_target)) wcpy(v, STOCK_UPD);
        path_join(p, g_cg, L"default.ini");
    }
    ini_set(&x, L"UpdaterPath=", v);
    b = text_bytes(&x, &n); free(x.t);
    ok = b && replace_file(p, b, n); free(b);
    return ok;
}
static int do_menu(int show)
{
    WCHAR p[MAX_PATH]; u32 n, m; u8 *b, *o = 0; int st, r;
    path_join(p, g_cg, LANGPACK);
    b = load(p, &n, 0x4000000);
    if (!b) { why(T(L"не читается", L"cannot be read", L"nicht lesbar"), p); return 0; }
    r = menu_patch(b, n, show, &st, &o, &m);
    if (r == 1) r = (!show || backup(LANGPACK, b, n)) && replace_file(p, o, m) ? 1 : -1;
    free(b); free(o);
    return r >= 0;
}
/* файл похож на нашу программу для этой магнитолы, а не на обрезок от недокопированного */
static int exe_ok(const u8 *b, u32 n)
{
    u32 pe, i, s, end = 0;
    if (n < 0x200 || b[0] != 'M' || b[1] != 'Z' || (pe = rd32(b + 0x3C)) > n - 0x100 || rd32(b + pe) != 0x4550) return 0;
#ifdef CGCE
    if (rd16(b + pe + 4) != 0x1C0 && rd16(b + pe + 4) != 0x1C2) return 0;
#endif
    s = pe + 24 + rd16(b + pe + 20);
    for (i = 0; i < rd16(b + pe + 6); i++, s += 40) { if (s + 40 > n) return 0; if (rd32(b + s + 16) && rd32(b + s + 20) + rd32(b + s + 16) > end) end = rd32(b + s + 20) + rd32(b + s + 16); }
    return end <= n;
}
/* Загрузчик, пункт меню и патч не зависят друг от друга: не вышло одно - остальное всё равно делаем.
   Единственная связь: меню не должно вести в никуда, поэтому без загрузчика пункт не открываем и не удаляем загрузчик, пока пункт виден. */
static int r_ldr, r_menu, r_patch;                              /* 1 - сделано или не требовалось, 0 - не вышло */
static WCHAR w_ldr[300], w_menu[300], w_patch[300];             /* почему не вышло */
static int room(int mb)
{
    ULARGE_INTEGER fr, a, c;
    if (!GetDiskFreeSpaceExW(g_cg, &fr, &a, &c) || fr.QuadPart >= (u32)mb * 1000000u) return 1;
    wfmt(g_why, 300, T(L"в памяти ММС мало места, нужно %d МБ", L"not enough free memory on the head unit, %d MB needed", L"zu wenig freier Speicher auf dem Gerät, %d MB nötig"), mb);
    return 0;
}
static int step(int ok, WCHAR *w, const WCHAR *name)
{
    w[0] = 0;
    if (!ok) { wcpy(w, g_why); logw(L"НЕ ВЫШЛО: %s: %s", name, w); }
    g_why[0] = 0;
    return ok;
}
static int do_install(void)
{
    u32 n; u8 *b; int ok;
    logw(L"--- установка"); g_why[0] = 0;
    b = load(g_src, &n, 0x4000000);
    ok = b && exe_ok(b, n);
    if (!ok) wcpy(g_why, T(L"файл UPDATE\\CGMapUpdater.exe на карте повреждён или его нет", L"the file UPDATE\\CGMapUpdater.exe on the card is missing or damaged", L"die Datei UPDATE\\CGMapUpdater.exe auf der Karte fehlt oder ist beschädigt"));
    ok = ok && (s_newer || file_is(g_target, b, n) || (room(9) && replace_file(g_target, b, n)));
    free(b);
    r_ldr = step(ok, w_ldr, L"загрузчик");
    r_menu = 1; w_menu[0] = 0;
    if (!HAND) r_menu = r_ldr && step(do_ini(1) && do_menu(1), w_menu, L"меню");       /* пункт - после загрузчика и пути */
    r_patch = 1; w_patch[0] = 0;
    if (CACHE_DIRTY) r_patch = step((!g_want || room(12)) && do_cache(g_want), w_patch, L"патч");
    look();
    if (r_ldr && r_menu && !ALL_SET) { wcpy(g_why, T(L"проверка после установки не прошла", L"the check after installing failed", L"Prüfung nach der Installation fehlgeschlagen")); r_ldr = s_same; if (r_ldr) r_menu = step(0, w_menu, L"меню"); else step(0, w_ldr, L"загрузчик"); }
    ok = r_ldr && r_menu && r_patch;
    logw(L"установка: %s", ok ? L"готово" : L"НЕ УДАЛАСЬ");
    return ok;
}
static int do_remove(void)
{
    int ok, menu;
    logw(L"--- удаление"); g_why[0] = 0;
    menu = step((!s_menu && !s_move) || do_menu(0), w_menu, L"меню");
    ok = step(!s_path || do_ini(0), w_ldr, L"путь");
    r_patch = step(do_cache(0), w_patch, L"патч");
    if (menu && file_exists(g_target) && !DeleteFileW(g_target)) { why(T(L"не удалось удалить", L"could not delete", L"Löschen fehlgeschlagen"), g_target); ok = step(0, w_ldr, L"загрузчик"); }
    wcpy(g_why, !menu ? w_menu : !ok ? w_ldr : w_patch);
    ok = ok && menu && r_patch;
    logw(L"удаление: %s", ok ? L"готово" : L"НЕ УДАЛОСЬ");
    return ok;
}

/* ---------------------------------------------------------------- штатные карты
   Списка имён штатных карт нет, поэтому отличаем от обратного: карта OSM - это имя «…-OSM.cgnet» или слово
   OpenStreetMap в заголовке файла (там записан источник, около 0x2632). Всё остальное *.cgnet - штатное.
   СитиГид ищет карты в CGMaps вместе с подпапками, поэтому отложенные лежат рядом, в CGMaps_stock.
   CGMaps.atlas - индекс карт: при запуске СитиГид его сверяет, а если его нет (0xa0238), просматривает папку заново.
   Поэтому после перестановки карт индекс убираем. */
#define MAXM 400
#define RELW 128
typedef struct { WCHAR (*rel)[RELW]; int n, mb; } MapSet;       /* mb - размер в мегабайтах */
static MapSet m_cur, m_old;                                     /* штатные в CGMaps; отложенные в CGMaps_stock */
static int m_osm;                                               /* карт OSM без обзорных */
static char m_c[64][2]; static int m_nc, m_ov[64], m_reg[64];   /* страны карт OSM: есть обзорная; есть областные */
static WCHAR g_maps[MAX_PATH], g_aside[MAX_PATH];

static int ends_with(const WCHAR *s, const WCHAR *e) { int a = wlen(s), b = wlen(e); return a >= b && !wicmp(s + a - b, e); }
static int is_osm(const WCHAR *path)                            /* 1 - OSM, 0 - нет, -1 - файл не прочитать */
{
    static u8 b[32768]; DWORD n = 0; u32 i; HANDLE h;
    if (ends_with(path, L"-OSM.cgnet")) return 1;
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return -1;
    if (!ReadFile(h, b, sizeof b, &n, 0)) { CloseHandle(h); return -1; }
    CloseHandle(h);
    for (i = 0; i + 13 <= n; i++) if (b[i] == 'O' && !memcmp(b + i, "OpenStreetMap", 13)) return 1;
    return 0;
}
/* карта OSM: XX-обл., XX-OVRV (обзорная) или XX-FULL (вся страна, обзорная не нужна) */
static void osm_seen(const WCHAR *f)
{
    char a[64]; int i;
    w2a(a, f, 64); for (i = 0; a[i]; i++) if (a[i] >= 'a' && a[i] <= 'z') a[i] -= 32;
    if (!strstr(a, "-OVRV")) m_osm++;
    if (a[0] < 'A' || a[0] > 'Z' || a[1] < 'A' || a[1] > 'Z' || a[2] != '-') return;
    for (i = 0; i < m_nc; i++) if (m_c[i][0] == a[0] && m_c[i][1] == a[1]) break;
    if (i == m_nc) { if (m_nc >= 64) return; m_c[i][0] = a[0]; m_c[i][1] = a[1]; m_ov[i] = m_reg[i] = 0; m_nc++; }
    if (strstr(a, "-OVRV")) m_ov[i] = 1; else if (!strstr(a, "-FULL")) m_reg[i] = 1;
}
/* обзорная карта, которой не хватает (RU-OVRV); 0 - все нужные есть */
static const WCHAR *ovr_missing(void)
{
    static WCHAR t[10]; int i;
    for (i = 0; i < m_nc; i++) if (m_reg[i] && !m_ov[i]) { wcpy(t, L"XX-OVRV"); t[0] = (WCHAR)m_c[i][0]; t[1] = (WCHAR)m_c[i][1]; return t; }
    return 0;
}
static void walk(MapSet *m, const WCHAR *root, const WCHAR *sub, int depth, int all, u32 *kb)
{
    WCHAR d[MAX_PATH], p[MAX_PATH], rel[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h; int o;
    if (sub[0]) path_join(d, root, sub); else wcpy(d, root);
    path_join(p, d, L"*"); h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == '.' && (!fd.cFileName[1] || fd.cFileName[1] == '.')) continue;
        if (wlen(d) + wlen(fd.cFileName) > MAX_PATH - 20) continue;
        if (sub[0]) path_join(rel, sub, fd.cFileName); else wcpy(rel, fd.cFileName);
        if (wlen(rel) >= RELW) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 3) walk(m, root, rel, depth + 1, all, kb); continue; }
        if (!ends_with(fd.cFileName, L".cgnet")) continue;
        path_join(p, root, rel);
        if (!all && (o = is_osm(p)) != 0) {
            if (o < 0) logw(L"не прочитать, не трогаю: %s", p);
            else osm_seen(fd.cFileName);
            continue;
        }
        if (m->n < MAXM) { wcpy(m->rel[m->n++], rel); *kb += fd.nFileSizeLow / 1024 + fd.nFileSizeHigh * 4194304u; }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void maps_look(void)
{
    u32 kb = 0; int i;
    path_join(g_maps, g_cg, L"CGMaps"); path_join(g_aside, g_cg, L"CGMaps_stock");
    if (!m_cur.rel) m_cur.rel = malloc(MAXM * sizeof *m_cur.rel);
    if (!m_old.rel) m_old.rel = malloc(MAXM * sizeof *m_old.rel);
    m_cur.n = m_old.n = m_osm = m_nc = 0;
    if (!m_cur.rel || !m_old.rel) return;
    walk(&m_cur, g_maps, L"", 0, 0, &kb); m_cur.mb = (int)(kb / 1024); kb = 0;
    walk(&m_old, g_aside, L"", 0, 1, &kb); m_old.mb = (int)(kb / 1024);
    logw(L"карты: OSM %d, не хватает обзорной: %s, штатных %d (%d МБ), отложено %d (%d МБ)", m_osm, ovr_missing() ? ovr_missing() : L"нет", m_cur.n, m_cur.mb, m_old.n, m_old.mb);
    for (i = 0; i < m_cur.n; i++) logw(L"  штатная: %s", m_cur.rel[i]);
}
static int drop_index(void)
{
    WCHAR p[MAX_PATH]; path_join(p, g_maps, L"CGMaps.atlas");
    if (!file_exists(p) || DeleteFileW(p)) return 1;
    why(T(L"не удалось удалить", L"could not delete", L"Löschen fehlgeschlagen"), p); return 0;
}
static void make_dirs(const WCHAR *root, const WCHAR *rel)      /* подпапки для root\rel */
{
    WCHAR p[MAX_PATH]; int i, k;
    CreateDirectoryW(root, 0); path_join(p, root, rel); k = wlen(root) + 1;
    for (i = k; p[i]; i++) if (p[i] == '\\') { p[i] = 0; CreateDirectoryW(p, 0); p[i] = '\\'; }
}
static int maps_move(const MapSet *m, const WCHAR *from, const WCHAR *to, int back)
{
    WCHAR a[MAX_PATH], b[MAX_PATH]; int i;
    for (i = 0; i < m->n; i++) {
        path_join(a, from, m->rel[i]); path_join(b, to, m->rel[i]); make_dirs(to, m->rel[i]);
        if (file_exists(b)) {                                   /* такая же уже есть: новее та, что в CGMaps */
            if (back) { logw(L"уже есть, пропускаю: %s", b); continue; }
            DeleteFileW(b);
        }
        if (!MoveFileW(a, b)) { why(T(L"не удалось перенести", L"could not move", L"Verschieben fehlgeschlagen"), a); return 0; }
    }
    return 1;
}
static int maps_del(const MapSet *m, const WCHAR *root)
{
    WCHAR a[MAX_PATH]; int i;
    for (i = 0; i < m->n; i++) {
        path_join(a, root, m->rel[i]);
        if (!DeleteFileW(a)) { why(T(L"не удалось удалить", L"could not delete", L"Löschen fehlgeschlagen"), a); return 0; }
        logw(L"удалена %s", a);
    }
    return 1;
}
static int do_maps(int act)
{
    int ok;
    logw(L"--- штатные карты: %s", act == A_ASIDE ? L"отложить" : act == A_BACK ? L"вернуть" : L"удалить");
    /* индекс - первым: если питание пропадёт посередине, СитиГид всё равно просмотрит папку заново */
    ok = drop_index() && (act == A_ASIDE ? maps_move(&m_cur, g_maps, g_aside, 0) : act == A_BACK ? maps_move(&m_old, g_aside, g_maps, 1)
                                         : maps_del(&m_cur, g_maps) && maps_del(&m_old, g_aside));
    maps_look();
    if (!m_old.n && pRmDir) pRmDir(g_aside);                    /* удалит, только если папка пуста */
    logw(L"штатные карты: %s", ok ? L"готово" : L"НЕ УДАЛОСЬ");
    return ok;
}
static const WCHAR *size_str(int mb)
{
    static WCHAR s[2][40]; static int k; k ^= 1;
    if (mb >= 1000) wfmt(s[k], 40, T(L"%d,%d ГБ", L"%d.%d GB", L"%d,%d GB"), mb / 1024, mb % 1024 * 10 / 1024);
    else wfmt(s[k], 40, T(L"%d МБ", L"%d MB", L"%d MB"), mb);
    return s[k];
}
#define MAPS_BTN (m_cur.n || m_old.n ? A_MAPS : A_NONE)

/* ---------------------------------------------------------------- окно */
static void layout(void)
{
    RECT r; int i, w, gap = 16, y;
    GetClientRect(g_wnd, &r); y = r.bottom - 24 - 72;
    w = g_nbtn ? (r.right - 48 - gap * (g_nbtn - 1)) / g_nbtn : 0;
    if (w > 370) w = 370;
    MoveWindow(g_chk, 24, y - 64, r.right - 48, 54, TRUE); ShowWindow(g_chk, g_chkvis ? SW_SHOW : 0);
    for (i = 0; i < 3; i++) {
        if (i < g_nbtn) { MoveWindow(g_btn[i], 24 + i * (w + gap), y, w, 72, TRUE); ShowWindow(g_btn[i], SW_SHOW); }
        else ShowWindow(g_btn[i], 0);
    }
}
static void btn_text(int i)
{
    WCHAR s[80]; const WCHAR *t = L"";
    if (g_act[i] == A_INSTALL) t = !s_exe ? T(L"Установить", L"Install", L"Installieren") : ALL_SET && CACHE_DIRTY ? T(L"Применить", L"Apply", L"Übernehmen") : ALL_SET ? T(L"Установить снова", L"Reinstall", L"Neu installieren") : T(L"Обновить", L"Update", L"Aktualisieren");
    if (g_act[i] == A_REMOVE) t = T(L"Удалить", L"Remove", L"Entfernen");
    if (g_act[i] == A_EXIT) t = g_hand ? T(L"Закрыть", L"Close", L"Schließen") : T(L"Открыть СитиГид", L"Open CityGuide", L"CityGuide öffnen");
    if (g_act[i] == A_MAPS) t = T(L"Штатные карты", L"Stock maps", L"Originalkarten");
    if (g_act[i] == A_ASIDE) t = T(L"Отложить", L"Set aside", L"Beiseitelegen");
    if (g_act[i] == A_ASKDEL) t = T(L"Удалить совсем", L"Delete for good", L"Endgültig löschen");
    if (g_act[i] == A_DEL) t = T(L"Да, удалить", L"Yes, delete", L"Ja, löschen");
    if (g_act[i] == A_BACK) t = T(L"Вернуть", L"Restore", L"Zurückholen");
    if (g_act[i] == A_START) t = T(L"Назад", L"Back", L"Zurück");
    if (g_act[i] == A_EXIT && g_count > 0) wfmt(s, 80, L"%s (%d)", t, g_count); else wcpy(s, t);
    SetWindowTextW(g_btn[i], s);
}
static void screen(const WCHAR *title, int bad, int a0, int a1, int a2)
{
    int i;
    wcpy(g_title, title); g_bad = bad; g_count = 0; g_chkvis = 0;
    g_act[0] = a0; g_act[1] = a1; g_act[2] = a2; g_nbtn = a2 ? 3 : a1 ? 2 : a0 ? 1 : 0;
    for (i = 0; i < g_nbtn; i++) btn_text(i);
    layout(); InvalidateRect(g_wnd, 0, TRUE); UpdateWindow(g_wnd);
}
#define TAKE_OUT (g_hand ? T(L"Закройте это окно и запустите СитиГид как обычно.", L"Close this window and start CityGuide as usual.", L"Schließen Sie dieses Fenster und starten Sie CityGuide wie gewohnt.") : T(L"Нажмите «Открыть СитиГид» и только потом выньте SD-карту.", L"Press \"Open CityGuide\" and only then take the SD card out.", L"Drücken Sie \"CityGuide öffnen\" und nehmen Sie erst danach die SD-Karte heraus."))
/* показать на этом экране галочку «кэш 60 МБ» */
static void chk_show(void) { g_chkvis = 1; layout(); InvalidateRect(g_wnd, 0, TRUE); InvalidateRect(g_chk, 0, TRUE); }
/* чего не хватит без штатных карт; пусто - всё нужное из OSM уже скачано */
static const WCHAR *maps_warn(void)
{
    if (!m_osm) return T(L"\n\nВнимание: карт OSM на ММС ещё нет, СитиГид останется без карт. Лучше сначала скачать их загрузчиком.",
                         L"\n\nAttention: there are no OSM maps on the head unit yet, CityGuide will have no maps. Better download them first.",
                         L"\n\nAchtung: Es sind noch keine OSM-Karten auf dem Gerät, CityGuide hätte keine Karten. Besser zuerst laden.");
    if (ovr_missing()) {
        static WCHAR t[300];
        wfmt(t, 300, T(L"\n\nВнимание: нет обзорной карты %s. Лучше сначала скачать её загрузчиком.",
                       L"\n\nAttention: the overview map %s is missing. Better download it first.",
                       L"\n\nAchtung: Die Übersichtskarte %s fehlt. Besser zuerst laden."), ovr_missing());
        return t;
    }
    return L"";
}
/* то же, когда карты уже убраны: что сделать теперь */
static const WCHAR *maps_next(void)
{
    if (m_osm && !ovr_missing()) return L"";
    return T(L"\n\nТеперь скачайте загрузчиком карты своих областей и обзорную карту страны (код с OVRV).",
             L"\n\nNow download the maps of your regions and the overview map of the country (code with OVRV).",
             L"\n\nLaden Sie nun die Karten Ihrer Regionen und die Übersichtskarte des Landes (Code mit OVRV).");
}
static void scr_maps(void)
{
    if (m_cur.n) {
        wfmt(g_body, 1400, T(L"Найдено: %d шт., %s. Рядом с картами OSM они мешают: СитиГид снова переключается на них.\n\n«Отложить» - их можно будет вернуть, но место не освободится. «Удалить совсем» - освободит место.%s",
                             L"Found: %d, %s. They get in the way of OSM maps: CityGuide keeps switching back to them.\n\n\"Set aside\" - can be restored, but frees no space. \"Delete for good\" - frees the space.%s",
                             L"Gefunden: %d, %s. Sie stören die OSM-Karten: CityGuide wechselt immer wieder zu ihnen.\n\n\"Beiseitelegen\" - rückgängig machbar, spart keinen Platz. \"Endgültig löschen\" - gibt Platz frei.%s"), m_cur.n, size_str(m_cur.mb), maps_warn());
        screen(T(L"Штатные карты СитиГида", L"Stock CityGuide maps", L"Originalkarten von CityGuide"), 0, A_ASIDE, A_ASKDEL, A_START);
    } else {
        wfmt(g_body, 1400, T(L"Штатные карты отложены: %d шт., %s. СитиГид их не видит.\n\nИх можно вернуть или удалить совсем, чтобы освободить место.%s",
                             L"The stock maps are set aside: %d, %s. CityGuide does not see them.\n\nYou can restore them or delete them for good to free the space.%s",
                             L"Die Originalkarten liegen beiseite: %d, %s. CityGuide sieht sie nicht.\n\nSie können sie zurückholen oder endgültig löschen, um Platz freizugeben.%s"), m_old.n, size_str(m_old.mb), maps_warn());
        screen(T(L"Штатные карты СитиГида", L"Stock CityGuide maps", L"Originalkarten von CityGuide"), 0, A_BACK, A_ASKDEL, A_START);
    }
}
static void scr_askdel(void)
{
    wfmt(g_body, 1400, T(L"Будет удалено карт: %d, освободится %s. Карты OSM, камеры и закладки останутся.\n\nОтменить это нельзя: вернуть штатные карты можно будет только официальным обновлением СитиГида.%s",
                         L"Maps to delete: %d, %s will be freed. OSM maps, cameras and bookmarks stay.\n\nThis cannot be undone: stock maps can be brought back only by an official CityGuide update.%s",
                         L"Zu löschende Karten: %d, %s werden frei. OSM-Karten, Blitzer und Lesezeichen bleiben.\n\nDas ist nicht rückgängig zu machen: Originalkarten gibt es nur über ein offizielles CityGuide-Update.%s"), m_cur.n + m_old.n, size_str(m_cur.mb + m_old.mb), maps_warn());
    screen(T(L"Удалить штатные карты совсем?", L"Delete the stock maps for good?", L"Originalkarten endgültig löschen?"), 1, A_DEL, A_MAPS, 0);
    SetWindowTextW(g_btn[1], T(L"Назад", L"Back", L"Zurück"));    /* на месте «Удалить совсем»: двойное касание ничего не удалит */
}
static void maps_run(int a)
{
    int ok;
    wcpy(g_body, T(L"Не вынимайте SD-карту и не выключайте зажигание.", L"Do not remove the SD card or switch off the ignition.", L"SD-Karte nicht entfernen und Zündung nicht ausschalten."));
    screen(a == A_DEL ? T(L"Удаляю карты…", L"Deleting maps…", L"Karten werden gelöscht…") : T(L"Переношу карты…", L"Moving maps…", L"Karten werden verschoben…"), 0, 0, 0, 0);
    ok = do_maps(a);
    if (!ok) {
        wfmt(g_body, 1400, T(L"Причина: %s.\n\nЧасть карт могла остаться на прежнем месте. Можно попробовать ещё раз. Подробности - в файле CGSetup.log в папке UPDATE на карте.",
                             L"Reason: %s.\n\nSome maps may still be where they were. You can try again. Details are in CGSetup.log in the UPDATE folder on the card.",
                             L"Grund: %s.\n\nEinige Karten liegen evtl. noch am alten Ort. Sie können es erneut versuchen. Details stehen in CGSetup.log im Ordner UPDATE auf der Karte."), g_why);
        screen(T(L"С картами не получилось", L"The maps could not be processed", L"Karten konnten nicht bearbeitet werden"), 1, A_START, A_EXIT, 0);
        return;
    }
    wfmt(g_body, 1400, L"%s\n\n%s%s", a == A_DEL ? T(L"Штатные карты удалены.", L"The stock maps were deleted.", L"Die Originalkarten wurden gelöscht.")
                                    : a == A_BACK ? T(L"Штатные карты снова на месте.", L"The stock maps are back.", L"Die Originalkarten sind wieder da.")
                                    : T(L"Штатные карты отложены. Вернуть их можно здесь же, кнопкой «Штатные карты».", L"The stock maps are set aside. You can restore them here with \"Stock maps\".", L"Die Originalkarten liegen beiseite. Zurückholen können Sie sie hier über \"Originalkarten\"."),
         T(L"Первый запуск СитиГида будет дольше обычного: он заново просмотрит карты.", L"The first start of CityGuide will take longer: it will scan the maps again.", L"Der erste Start von CityGuide dauert länger: Es liest die Karten neu ein."), a == A_BACK ? L"" : maps_next());
    screen(T(L"Готово", L"Done", L"Fertig"), 0, A_EXIT, A_START, 0);
}
static const WCHAR *where(void)
{
    return g_inmaps == 2 ? T(L"Меню → Разное → Карты → «Обновить карты»", L"section \"Maps\" of the CityGuide menu, item \"Update maps\"", L"im CityGuide-Menü unter \"Karten\" der Punkt \"Karten laden\"")
         : g_inmaps ? T(L"Меню → Разное → Настройки → Карты → «Обновить карты»", L"section \"Maps\" of the CityGuide settings, item \"Update maps\"", L"in den CityGuide-Einstellungen unter \"Karten\" der Punkt \"Karten laden\"")
         : T(L"Меню → Разное → Настройки → пролистать вниз → «Обновить карты»", L"in the CityGuide settings list, scroll down to \"Update maps\"", L"in den CityGuide-Einstellungen nach unten blättern bis \"Karten laden\"");
}
/* Из меню загрузчик не открыть (HAND): чем и откуда его запускать */
static void by_hand(void)
{
    WCHAR t[700];
    wfmt(t, 700, T(L"Запускать загрузчик придётся вручную, через инженерное меню: закройте СитиГид, выйдите на рабочий стол Windows и откройте в проводнике файл\n%s", L"You will have to start the downloader by hand, through the engineering menu: close CityGuide, go to the Windows desktop and open this file in the file explorer:\n%s", L"Sie müssen den Downloader von Hand über das Engineering-Menü starten: CityGuide beenden, zum Windows-Desktop wechseln und im Datei-Explorer diese Datei öffnen:\n%s"), g_target);
    wcat(g_body, t);
}
static void scr_copy(void)
{
    if (ALL_SET && x_sup) {
        wfmt(g_body, 1400, T(L"Загрузчик карт %s уже скопирован. В меню этой сборки СитиГида пункта «Обновить карты» нет.\n\n", L"The map downloader %s is already copied. The menu of this CityGuide build has no \"Update maps\" item.\n\n", L"Der Karten-Downloader %s ist bereits kopiert. Das Menü dieser CityGuide-Variante hat keinen Punkt \"Karten laden\".\n\n"), inst_ver());
    } else if (ALL_SET) {
        wfmt(g_body, 1400, T(L"Загрузчик карт %s уже скопирован. Из меню СитиГида (%s) он не открывается: в этой версии нет запуска обновления.\n\n", L"The map downloader %s is already copied. It does not open from the menu of CityGuide (%s): this version cannot start an update.\n\n", L"Der Karten-Downloader %s ist bereits kopiert. Aus dem Menü von CityGuide (%s) lässt er sich nicht öffnen: Diese Version kann keine Aktualisierung starten.\n\n"), inst_ver(), x_ver[0] ? x_ver : L"?");
    }
    if (ALL_SET) {
        by_hand(); screen(T(L"Загрузчик уже скопирован", L"The downloader is already copied", L"Downloader bereits kopiert"), 0, A_EXIT, A_REMOVE, MAPS_BTN);
        if (!g_hand) { g_count = AUTO_S; g_tick = GetTickCount(); btn_text(0); }
        return;
    }
    if (x_sup) wcpy(g_body, T(L"В меню этой сборки СитиГида нет пункта «Обновить карты». Загрузчик можно только скопировать в папку СитиГида.\n\n", L"The menu of this CityGuide build has no \"Update maps\" item. The downloader can only be copied to the CityGuide folder.\n\n", L"Das Menü dieser CityGuide-Variante hat keinen Punkt \"Karten laden\". Der Downloader kann nur in den CityGuide-Ordner kopiert werden.\n\n"));
    else wfmt(g_body, 1400, T(L"В этой версии СитиГида (%s) нет запуска обновления, поэтому пункта «Обновить карты» в меню не будет. Загрузчик можно только скопировать в папку СитиГида.\n\n", L"This version of CityGuide (%s) cannot start an update, so there will be no \"Update maps\" item in its menu. The downloader can only be copied to the CityGuide folder.\n\n", L"Diese CityGuide-Version (%s) kann keine Aktualisierung starten, daher gibt es keinen Menüpunkt \"Karten laden\". Der Downloader kann nur in den CityGuide-Ordner kopiert werden.\n\n"), x_ver[0] ? x_ver : L"?");
    by_hand(); screen(T(L"Загрузчик не откроется из меню СитиГида", L"The downloader must be started by hand", L"Downloader nicht über das CityGuide-Menü startbar"), 1, A_INSTALL, A_EXIT, s_exe ? A_REMOVE : 0);
}
static void scr_start(void)
{
    look(); maps_look();
    g_want = CAN_CACHE && !ALL_SET ? 1 : x_big;         /* при установке патч предлагаем сразу; когда всё стоит - показываем, как есть */
    if (HAND && !(ALL_SET && x_st == 1)) { scr_copy(); if (x_sup) chk_show(); return; }
    if (!s_exe && !s_path) {
        wfmt(g_body, 1400, T(L"Программа скачивает карты России и других стран и базу камер через Wi-Fi прямо на ММС.\n\nОна добавится в меню СитиГида: %s.%s Ваши карты, маршруты и настройки не изменятся.",
                             L"The program downloads maps of Russia and 32 other countries and the speed camera database over Wi-Fi right on the head unit.\n\nWhere it will appear: %s.%s Your maps, routes and settings will not change.",
                             L"Das Programm lädt Karten von Russland und 32 weiteren Ländern sowie die Blitzerdatenbank per WLAN direkt auf das Gerät.\n\nSo finden Sie es später: %s.%s Ihre Karten, Routen und Einstellungen bleiben unverändert."),
             g_inmaps ? where() : T(L"Меню → Разное → Настройки → «Обновить карты»", L"\"Update maps\" in the CityGuide settings list", L"\"Karten laden\" in den CityGuide-Einstellungen"),
             s_extra ? L"" : T(L" Ещё откроются скрытые пункты «Детализация карты», «Снимок экрана» и «Треки».", L" The hidden items \"Detalisation level\", \"Screenshot\" and \"Tracks\" will be opened too.", L" Auch die versteckten Punkte \"Detaillierte Karte\", \"Bildschirmabzug\" und \"Tracks\" werden freigeschaltet."));
        screen(T(L"Установить загрузчик карт?", L"Install the map downloader?", L"Karten-Downloader installieren?"), 0, A_INSTALL, A_EXIT, 0);
    } else if (ALL_SET && x_st == 1) {                   /* патч от установщика 2.9-2.9.4: осталось сменить номер */
        g_want = 1;
        wfmt(g_body, 1400, T(L"Загрузчик карт %s установлен, патч для СитиГида тоже стоит, но поставлен прежней версией установщика.\n\nНажмите «Применить», и на экране загрузки СитиГида вместо 7.9.7.240 будет 7.9.7.241. Так видно, что патч применён. Больше ничего не изменится.",
                             L"The map downloader %s is installed. The CityGuide patch is applied too, but by an earlier version of the installer.\n\nPress \"Apply\", and the CityGuide loading screen will show 7.9.7.241 instead of 7.9.7.240, so you can see that the patch is applied. Nothing else will change.",
                             L"Der Karten-Downloader %s ist installiert. Auch der CityGuide-Patch ist angewendet, aber von einer früheren Version des Installers.\n\nMit \"Übernehmen\" zeigt der Startbildschirm von CityGuide 7.9.7.241 statt 7.9.7.240. So sehen Sie, dass der Patch aktiv ist. Sonst ändert sich nichts."), inst_ver());
        screen(T(L"Обновить патч для СитиГида?", L"Update the CityGuide patch?", L"CityGuide-Patch aktualisieren?"), 0, A_INSTALL, A_EXIT, A_REMOVE);
    } else if (ALL_SET) {
        wfmt(g_body, 1400, g_hand ? T(L"Загрузчик карт %s уже установлен, делать ничего не нужно.\n\n%s", L"The map downloader %s is already installed, nothing to do.\n\n%s", L"Der Karten-Downloader %s ist bereits installiert.\n\n%s") : T(L"Загрузчик карт %s уже установлен, делать ничего не нужно.\n\n%s Пока она вставлена, это окно будет появляться при каждом запуске навигации.",
                             L"The map downloader %s is already installed, nothing to do.\n\n%s While it is inserted, this window will appear at every start of navigation.",
                             L"Der Karten-Downloader %s ist bereits installiert.\n\n%s Solange sie eingelegt ist, erscheint dieses Fenster bei jedem Start der Navigation."), inst_ver(), TAKE_OUT);
        if (m_cur.n && m_osm) wcat(g_body, T(L"\n\nШтатные карты ещё на месте и мешают картам OSM, их можно убрать.", L"\n\nThe stock maps are still there and get in the way of OSM maps; you can remove them.", L"\n\nDie Originalkarten sind noch da und stören die OSM-Karten; Sie können sie entfernen."));
        screen(T(L"Уже установлено", L"Already installed", L"Bereits installiert"), 0, A_EXIT, A_REMOVE, MAPS_BTN);
        if (!g_hand) { g_count = AUTO_S; g_tick = GetTickCount(); btn_text(0); }
    } else {
        if (s_same && s_move && s_path) wfmt(g_body, 1400, T(L"Загрузчик карт %s установлен. Пункт «Обновить карты» переедет из общего списка настроек в раздел «Карты»:\n%s.", L"The map downloader %s is installed. The item \"Update maps\" will move from the general settings list to the \"Maps\" section:\n%s.", L"Der Karten-Downloader %s ist installiert. Der Punkt \"Karten laden\" zieht aus der allgemeinen Liste in den Abschnitt \"Karten\" um:\n%s."), inst_ver(), where());
        else wfmt(g_body, 1400, s_exe && !s_same ? T(L"На ММС стоит другая версия загрузчика карт, на карте - %s.\n\nНастройки загрузчика и отмеченные карты сохранятся.", L"The head unit has a different version of the map downloader; the card has %s.\n\nThe downloader settings and selected maps will be kept.", L"Auf dem Gerät ist eine andere Version des Karten-Downloaders, auf der Karte ist %s.\n\nEinstellungen und markierte Karten bleiben erhalten.")
                                             : T(L"Загрузчик карт установлен не полностью: например, СитиГид обновили и пункт меню пропал. Версия на карте - %s.\n\nНастройки загрузчика и отмеченные карты сохранятся.", L"The map downloader is only partly installed: for example, CityGuide was updated and the menu item is gone. Version on the card: %s.\n\nThe downloader settings and selected maps will be kept.", L"Der Karten-Downloader ist nur teilweise installiert, z. B. weil CityGuide aktualisiert wurde. Version auf der Karte: %s.\n\nEinstellungen und markierte Karten bleiben erhalten."), APP_VER);
        screen(T(L"Обновить загрузчик карт?", L"Update the map downloader?", L"Karten-Downloader aktualisieren?"), 0, A_INSTALL, A_REMOVE, A_EXIT);
    }
    chk_show();
}
static void chk_tap(void)
{
    if (!g_chkvis || !CAN_CACHE) return;
    g_want = !g_want; g_count = 0;
    if (ALL_SET) g_act[0] = CACHE_DIRTY ? A_INSTALL : A_EXIT;   /* всё уже стоит - менять только кэш */
    btn_text(0); InvalidateRect(g_chk, 0, TRUE);
}
static void run_action(int a)
{
    int ok, was = x_big, only = ALL_SET && CACHE_DIRTY, hand = HAND;
    g_count = 0;
    if (a == A_EXIT) { PostMessageW(g_wnd, WM_CLOSE, 0, 0); return; }
    if (a == A_MAPS) { scr_maps(); return; }
    if (a == A_START) { scr_start(); return; }
    if (a == A_ASKDEL) { scr_askdel(); return; }
    if (a == A_ASIDE || a == A_BACK || a == A_DEL) { maps_run(a); return; }
    if (a != A_INSTALL && a != A_REMOVE) return;
    wcpy(g_body, T(L"Это займёт несколько секунд. Не вынимайте SD-карту и не выключайте зажигание.", L"This takes a few seconds. Do not remove the SD card or switch off the ignition.", L"Das dauert einige Sekunden. SD-Karte nicht entfernen und Zündung nicht ausschalten."));
    screen(a == A_INSTALL ? T(L"Устанавливаю…", L"Installing…", L"Wird installiert…") : T(L"Удаляю…", L"Removing…", L"Wird entfernt…"), 0, 0, 0, 0);
    ok = a == A_INSTALL ? do_install() : do_remove();
    if (!ok && a == A_INSTALL) {                                /* по строке на каждую часть: что вышло, что нет и почему */
        static const WCHAR *const no[3] = { L"не вышло", L"failed", L"fehlgeschlagen" }; const WCHAR *yes = T(L"готово", L"done", L"fertig");
        WCHAR t[420];
        g_body[0] = 0;
        if (r_ldr) wfmt(t, 420, L"%s: %s.\n", T(L"Загрузчик карт", L"Map downloader", L"Karten-Downloader"), yes); else wfmt(t, 420, L"%s: %s, %s.\n", T(L"Загрузчик карт", L"Map downloader", L"Karten-Downloader"), no[g_lang], w_ldr);
        wcat(g_body, t);
        if (r_ldr && !HAND) { if (r_menu) wfmt(t, 420, L"%s: %s.\n", T(L"Пункт в меню", L"Menu item", L"Menüpunkt"), yes); else wfmt(t, 420, L"%s: %s, %s.\n", T(L"Пункт в меню", L"Menu item", L"Menüpunkt"), no[g_lang], w_menu); wcat(g_body, t); }
        if (!r_patch) { wfmt(t, 420, L"%s: %s, %s.\n", T(L"Патч СитиГида", L"CityGuide patch", L"CityGuide-Patch"), no[g_lang], w_patch); wcat(g_body, t); }
        else if (x_big != was) { wfmt(t, 420, L"%s: %s.\n", T(L"Патч СитиГида", L"CityGuide patch", L"CityGuide-Patch"), x_big ? yes : T(L"убран", L"removed", L"entfernt")); wcat(g_body, t); }
        wcat(g_body, L"\n");
        if (r_ldr && (!r_menu || HAND)) by_hand();
        else wcat(g_body, T(L"СитиГид продолжит работать. Можно попробовать ещё раз. Подробности - в файле CGSetup.log в папке UPDATE на карте.", L"CityGuide will keep working. You can try again. Details are in CGSetup.log in the UPDATE folder on the card.", L"CityGuide funktioniert weiter. Sie können es erneut versuchen. Details stehen in CGSetup.log im Ordner UPDATE auf der Karte."));
        screen(!r_ldr && x_big == was ? T(L"Установить не удалось", L"Installation failed", L"Installation fehlgeschlagen") : T(L"Установлено не всё", L"Not everything was installed", L"Nicht alles wurde installiert"), 1, A_INSTALL, A_EXIT, 0);
        return;
    }
    if (!ok) {
        wfmt(g_body, 1400, T(L"Причина: %s.\n\nСитиГид продолжит работать. Можно попробовать ещё раз. Подробности - в файле CGSetup.log в папке UPDATE на карте.",
                             L"Reason: %s.\n\nCityGuide will keep working. You can try again. Details are in CGSetup.log in the UPDATE folder on the card.",
                             L"Grund: %s.\n\nCityGuide funktioniert weiter. Sie können es erneut versuchen. Details stehen in CGSetup.log im Ordner UPDATE auf der Karte."), g_why);
        look();                                                 /* затирает g_why, поэтому после текста */
        screen(T(L"Удалено не всё", L"Not everything was removed", L"Nicht alles wurde entfernt"), 1, A_REMOVE, A_EXIT, 0);
        return;
    }
    if (a == A_INSTALL && only) {
        if (x_big) wfmt(g_body, 1400, T(L"Кэш объектов карты увеличен. На экране загрузки СитиГид теперь пишет версию 7.9.7.241.\n\nЕсли СитиГид станет закрываться сам или не запустится, вставьте эту карту снова и снимите галочку: вернётся исходный СитиГид.\n\n%s",
                             L"The map object cache is larger now. The CityGuide loading screen now shows version 7.9.7.241.\n\nIf it starts closing by itself or does not start, insert this card again and clear the check mark: the original CityGuide will be restored.\n\n%s",
                             L"Der Cache für Kartenobjekte ist jetzt größer. Der Startbildschirm von CityGuide zeigt nun Version 7.9.7.241.\n\nFalls es sich von selbst schließt oder nicht startet, diese Karte erneut einlegen und das Häkchen entfernen: Das originale CityGuide wird wiederhergestellt.\n\n%s"), TAKE_OUT);
        else wfmt(g_body, 1400, T(L"Программа СитиГид снова такая, какой была.\n\n%s", L"The CityGuide program is back to the original.\n\n%s", L"Das Programm CityGuide ist wieder im Originalzustand.\n\n%s"), TAKE_OUT);
        screen(x_big ? T(L"Готово, патч применён", L"Done, the patch is applied", L"Fertig, Patch angewendet") : T(L"Готово, патч убран", L"Done, the patch is removed", L"Fertig, Patch entfernt"), 0, A_EXIT, A_START, 0);
    } else if (a == A_INSTALL && HAND) {
        g_body[0] = 0; by_hand(); if (x_big && !was) wcat(g_body, T(L"\n\nПатч для СитиГида применён, на экране загрузки будет версия 7.9.7.241.", L"\n\nThe CityGuide patch is applied, its loading screen will show version 7.9.7.241.", L"\n\nDer CityGuide-Patch ist angewendet, der Startbildschirm zeigt Version 7.9.7.241.")); wcat(g_body, L"\n\n"); wcat(g_body, TAKE_OUT);
        screen(T(L"Готово, загрузчик карт скопирован", L"Done, the map downloader is copied", L"Fertig, der Karten-Downloader ist kopiert"), 0, A_EXIT, 0, 0);
    } else if (a == A_INSTALL) {
        wfmt(g_body, 1400, T(L"%s\n\nГде искать: %s. Для скачивания нужен Wi-Fi, например точка доступа на телефоне.",
                             L"%s\n\nWhere to find it: %s. Downloading needs Wi-Fi, for example a hotspot on your phone.",
                             L"%s\n\nSo finden Sie es: %s. Zum Laden wird WLAN benötigt, z. B. ein Hotspot vom Telefon."), TAKE_OUT, where());
        if (!m_cur.n) wcat(g_body, T(g_inmaps == 2 ? L"\n\nЕсли карта рисуется медленно: Карты → Вид → «Детализация карты», выберите пониже." : L"\n\nЕсли карта рисуется медленно: Настройки → Карты → Вид → «Детализация карты», выберите пониже.", L"\n\nIf the map draws slowly, choose a lower \"Detalisation level\" in the map view settings.", L"\n\nWird die Karte langsam gezeichnet: in den Ansichtseinstellungen der Karte \"Detaillierte Karte\" niedriger wählen."));      /* оба абзаца сразу не помещаются */
        else wcat(g_body, T(L"\n\nКогда скачаете новые карты, вставьте эту SD-карту снова и уберите штатные карты: они мешают.", L"\n\nAfter downloading new maps, insert this SD card again and remove the stock maps: they interfere.", L"\n\nNach dem Laden neuer Karten diese SD-Karte erneut einlegen und die Originalkarten entfernen: Sie stören."));
        if (x_big && !was) wcat(g_body, T(L"\n\nПатч для СитиГида применён, на экране загрузки будет версия 7.9.7.241. Если СитиГид станет закрываться сам, вставьте эту карту снова и снимите галочку.", L"\n\nThe CityGuide patch is applied, its loading screen will show version 7.9.7.241. If CityGuide starts closing by itself, insert this card again and clear the check mark.", L"\n\nDer Patch für CityGuide ist angewendet, der Startbildschirm zeigt Version 7.9.7.241. Falls CityGuide sich von selbst schließt, diese Karte erneut einlegen und das Häkchen entfernen."));
        screen(T(L"Готово, загрузчик карт установлен", L"Done, the map downloader is installed", L"Fertig, der Karten-Downloader ist installiert"), 0, A_EXIT, MAPS_BTN, 0);
    } else {
        wfmt(g_body, 1400, hand ? T(L"Программа удалена. Скачанные карты и настройки загрузчика остались.%s\n\n%s", L"The program is gone. Downloaded maps and the downloader settings are kept.%s\n\n%s", L"Das Programm wurde entfernt. Geladene Karten und die Einstellungen bleiben.%s\n\n%s") : T(L"Пункт меню убран, программа удалена. Скачанные карты и настройки загрузчика остались.%s\n\n%s", L"The menu item and the program are gone. Downloaded maps and the downloader settings are kept.%s\n\n%s", L"Menüpunkt und Programm wurden entfernt. Geladene Karten und die Einstellungen bleiben.%s\n\n%s"),
             was && !x_big ? T(L" Патч убран, СитиГид снова исходный.", L" The patch is removed, CityGuide is the original again.", L" Der Patch ist entfernt, CityGuide ist wieder original.") : L"", TAKE_OUT);
        screen(T(L"Загрузчик карт удалён", L"The map downloader was removed", L"Der Karten-Downloader wurde entfernt"), 0, A_EXIT, 0, 0);
    }
}
/* Окно оболочки всегда «поверх всех» - встаём выше тем же способом, что и сам навигатор. */
static void front(void)
{
    SetWindowPos(g_wnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    if (GetForegroundWindow() != g_wnd) SetForegroundWindow(g_wnd);
}
static void tick(void)
{
    static int n;
    if (tile_again()) { logw(L"плитку нажали снова - окно вперёд"); front(); }
    /* первые секунды оболочка может дорисовывать своё меню поверх; дальше не спорим (камера заднего вида) */
    if (GetTickCount() - g_born < 3000) {
        RECT r; POINT p; HWND o; DWORD a = 0, b = 0;
        GetWindowRect(g_wnd, &r); p.x = (r.left + r.right) / 2; p.y = (r.top + r.bottom) / 2; o = WindowFromPoint(p);
        GetWindowThreadProcessId(g_wnd, &a); if (o) GetWindowThreadProcessId(o, &b);
        if (a != b) { if (n++ < 10) logw(L"окно перекрыто - поднимаю"); front(); }
    }
    if (g_count > 0 && GetTickCount() - g_tick >= 1000) {
        g_tick += 1000;
        if (!--g_count) { logw(L"время вышло - продолжаю"); PostMessageW(g_wnd, WM_CLOSE, 0, 0); return; }
        btn_text(0);
    }
}
/* Вид - под оболочку магнитолы и штатный Updater СитиГида: чёрный фон, светло-зелёные заголовки, оранжевые кнопки. */
#define C_TITLE RGB(180, 240, 190)
#define C_BAD RGB(255, 120, 90)
#define C_TEXT RGB(225, 225, 225)
#define C_DIM RGB(150, 150, 150)
static void fill(HDC dc, int l, int t, int r, int b, COLORREF c)
{
    RECT q; HBRUSH h = CreateSolidBrush(c); q.left = l; q.top = t; q.right = r; q.bottom = b; FillRect(dc, &q, h); DeleteObject(h);
}
static void paint(HDC dc)
{
    RECT r, t, c; HGDIOBJ of; int top = 80, bot;
    GetClientRect(g_wnd, &r); fill(dc, 0, 0, r.right, r.bottom, RGB(0, 0, 0));
    SetBkMode(dc, TRANSPARENT);
    t.left = 24; t.right = r.right - 24; t.top = 12; t.bottom = 60;
    of = SelectObject(dc, g_ft); SetTextColor(dc, g_bad ? C_BAD : C_TITLE);
    DrawTextW(dc, g_title, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    fill(dc, 24, 65, r.right - 24, 66, g_bad ? RGB(150, 60, 40) : RGB(95, 125, 100));
    bot = r.bottom - 24 - 72 - (g_chkvis ? 70 : 12);
    /* длинный текст, который не помещается, - шрифтом помельче */
    c = t; c.top = 0; c.bottom = 0; SelectObject(dc, g_fb); DrawTextW(dc, g_body, -1, &c, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    if (c.bottom > bot - top) SelectObject(dc, g_fbs);
    SetTextColor(dc, C_TEXT); t.top = top; t.bottom = bot; DrawTextW(dc, g_body, -1, &t, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, g_fbtn); SetTextColor(dc, RGB(110, 110, 110)); t.top = r.bottom - 21; t.bottom = r.bottom - 2;
    DrawTextW(dc, T(L"Установщик " SETUP_VER L"   " APP_COPY, L"Installer " SETUP_VER L"   " APP_COPY, L"Installer " SETUP_VER L"   " APP_COPY), -1, &t, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, of);
}
static void paint_btn(HWND w, HDC dc)
{
    WCHAR s[80]; RECT r; HGDIOBJ of; int y, dn = g_down == w;
    GetClientRect(w, &r);
    for (y = 0; y < r.bottom; y += 2) {                         /* оранжевый перелив; нажатая - темнее */
        int k = y * 256 / r.bottom; if (dn) k = 256 - k / 3;
        fill(dc, 0, y, r.right, y + 2, RGB(255 - 35 * k / 256, 185 - 85 * k / 256, 80 - 75 * k / 256));
    }
    fill(dc, 0, 0, r.right, 1, RGB(255, 225, 170)); fill(dc, 0, r.bottom - 1, r.right, r.bottom, RGB(120, 50, 0));
    GetWindowTextW(w, s, 80); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(0, 0, 0)); of = SelectObject(dc, g_nbtn == 3 ? g_fb3 : g_fb2);
    DrawTextW(dc, s, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); SelectObject(dc, of);
}
static void paint_chk(HWND w, HDC dc)
{
    RECT r, t; WCHAR s[200]; int can = CAN_CACHE; HGDIOBJ of, op; COLORREF c = can ? C_TITLE : RGB(110, 110, 110);
    GetClientRect(w, &r); fill(dc, 0, 0, r.right, r.bottom, g_down == w && can ? RGB(50, 60, 52) : RGB(26, 30, 27));
    fill(dc, 10, 10, 44, 44, c); fill(dc, 12, 12, 42, 42, RGB(0, 0, 0));
    if (g_want) {
        HPEN p = CreatePen(PS_SOLID, 5, c); POINT q[3]; q[0].x = 17; q[0].y = 27; q[1].x = 24; q[1].y = 35; q[2].x = 37; q[2].y = 18;
        op = SelectObject(dc, p); Polyline(dc, q, 3); SelectObject(dc, op); DeleteObject(p);
    }
    SetBkMode(dc, TRANSPARENT); t = r; t.left = 58; t.right -= 8; t.top = 4; t.bottom = 30;
    of = SelectObject(dc, g_fb3); SetTextColor(dc, can ? C_TEXT : C_DIM);
    DrawTextW(dc, T(L"Применить патч для СитиГида: увеличить кэш объектов карты", L"Patch CityGuide: enlarge the map object cache", L"CityGuide patchen: Cache für Kartenobjekte vergrößern"), -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (x_big) wcpy(s, T(L"Патч применён. Снимите галочку, чтобы вернуть исходный СитиГид.", L"The patch is applied. Clear the check mark to restore the original CityGuide.", L"Patch ist angewendet. Häkchen entfernen, um das originale CityGuide wiederherzustellen."));
    else if (can) wcpy(s, T(L"Будет изменена сама программа СитиГид. Исходная сохранится, её можно вернуть.", L"The CityGuide program itself will be changed. The original is kept and can be restored.", L"Das Programm CityGuide selbst wird geändert. Das Original bleibt gesichert."));
    else if (x_known) wcpy(s, T(L"Недоступно: на этой ММС слишком мало памяти.", L"Not available: this head unit has too little memory.", L"Nicht verfügbar: Dieses Gerät hat zu wenig Speicher."));
    else if (!wcmp(x_ver, NAV_VER)) wcpy(s, T(L"Недоступно: версия 7.9.7.240, но её файл кем-то изменён. Нужен исходный.", L"Not available: version 7.9.7.240, but its file was modified. The original is needed.", L"Nicht verfügbar: Version 7.9.7.240, aber die Datei wurde verändert."));
    else wfmt(s, 200, T(L"Недоступно: нужен СитиГид 7.9.7.240, а здесь %s.", L"Not available: CityGuide 7.9.7.240 is needed, this one is %s.", L"Nicht verfügbar: CityGuide 7.9.7.240 nötig, hier ist %s."), x_ver[0] ? x_ver : T(L"другая версия", L"another version", L"eine andere Version"));
    SelectObject(dc, g_fsub); SetTextColor(dc, can ? C_DIM : C_BAD); t.top = 29; t.bottom = 50;
    DrawTextW(dc, s, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); SelectObject(dc, of);
}
/* кнопки и галочка; id окна - ID_B0 + номер, у галочки ID_CHK */
static LRESULT CALLBACK btnproc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps; RECT r; int i, x = (short)(lp & 0xFFFF), y = (short)(lp >> 16 & 0xFFFF);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: BeginPaint(w, &ps); if (w == g_chk) paint_chk(w, ps.hdc); else paint_btn(w, ps.hdc); EndPaint(w, &ps); return 0;
    case WM_SETTEXT: { LRESULT k = DefWindowProcW(w, m, wp, lp); InvalidateRect(w, 0, TRUE); return k; }
    case WM_LBUTTONDOWN: g_down = w; SetCapture(w); InvalidateRect(w, 0, TRUE); return 0;
    case WM_LBUTTONUP:
        if (g_down != w) return 0;
        g_down = 0; ReleaseCapture(); InvalidateRect(w, 0, TRUE); GetClientRect(w, &r);
        if (x < 0 || y < 0 || x >= r.right || y >= r.bottom) return 0;          /* палец увели с кнопки - передумали */
        if (w == g_chk) PostMessageW(g_wnd, WM_COMMAND, ID_CHK, 0);
        for (i = 0; i < 3; i++) if (w == g_btn[i]) PostMessageW(g_wnd, WM_COMMAND, (WPARAM)(ID_B0 + i), 0);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
static HFONT mkfont(int h, int bold)
{
    LOGFONTW lf; memset(&lf, 0, sizeof lf);
    lf.lfHeight = -h; lf.lfWeight = bold ? FW_BOLD : FW_NORMAL; lf.lfCharSet = DEFAULT_CHARSET;
    return CreateFontIndirectW(&lf);
}
static LRESULT CALLBACK wndproc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps; int i;
    switch (m) {
    case WM_CREATE:
        g_ft = mkfont(30, 1); g_fb = mkfont(23, 0); g_fbs = mkfont(19, 0); g_fsub = mkfont(17, 0); g_fbtn = mkfont(15, 0);
        g_fb2 = mkfont(22, 1); g_fb3 = mkfont(19, 1);
        for (i = 0; i < 3; i++) g_btn[i] = CreateWindowExW(0, BTN_CLASS, L"", WS_CHILD, 0, 0, 10, 10, w, (HMENU)(uintptr_t)(ID_B0 + i), 0, 0);
        g_chk = CreateWindowExW(0, BTN_CLASS, L"", WS_CHILD, 0, 0, 10, 10, w, (HMENU)(uintptr_t)ID_CHK, 0, 0);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(BeginPaint(w, &ps)); EndPaint(w, &ps); return 0;
    case WM_TIMER: tick(); return 0;
    case WM_COMMAND: i = (int)(wp & 0xFFFF) - ID_B0; if (i == ID_CHK - ID_B0) chk_tap(); if (i >= 0 && i < g_nbtn) run_action(g_act[i]); return 0;
    case WM_CLOSE: DestroyWindow(w); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static int again(void)                  /* только что закрылись? */
{
    u32 n, t; u8 *b = load(g_mark, &n, 64); if (!b) return 0;
    t = n == 4 ? rd32(b) : 0; free(b);
    return n == 4 && (u32)GetTickCount() - t < AGAIN_MS;
}
static void mark(void) { u8 b[4]; WCHAR d[MAX_PATH]; wcpy(d, g_mark); path_dir(d); CreateDirectoryW(d, 0); wr32(b, (u32)GetTickCount()); save_plain(g_mark, b, 4); }

static int app_main(HINSTANCE inst)
{
    WNDCLASSW wc; MSG msg; WCHAR p[MAX_PATH]; HANDLE h; int W, H, nav, found;
    sys_init();
    GetModuleFileNameW(0, g_exedir, MAX_PATH); path_dir(g_exedir);
    path_join(g_src, g_exedir, LOADER);
    g_root[0] = 0;
    wcpy(p, g_exedir); if (wlen(p) > 16) p[16] = 0;
    g_hand = wicmp(p, L"\\SDMemory\\UPDATE") != 0;           /* не оттуда, откуда запускает оболочка Весты */
#ifndef CGCE
    { WCHAR t[8]; if (!GetEnvironmentVariableW(L"CGSETUP_ROOT", g_root, MAX_PATH)) return 3; g_hand = GetEnvironmentVariableW(L"CGSETUP_HAND", t, 8) != 0; }
#endif
    wcpy(g_cg, g_root); wcat(g_cg, L"\\SDMMC\\CityGuide"); wcpy(g_mark, g_root); wcat(g_mark, L"\\Temp\\cgsetup.tmp");
    path_join(p, g_exedir, L"CGSetup.log");             /* журнал - на карту; не пишется (защёлка) - к СитиГиду */
    h = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) path_join(p, g_cg, L"CGSetup.log"); else CloseHandle(h);
    log_init(p);
    logw(L"---- установщик %s (загрузчик на карте %s), %s, из %s", SETUP_VER, APP_VER, APP_COPY, g_exedir);
    if (FindWindowW(SETUP_CLASS, 0)) { logw(L"установщик уже открыт - выхожу"); return 0; }
    nav = FindWindowW(NAV_CLASS, 0) != 0;
    if (nav && !g_hand) { logw(L"навигатор уже работает - выхожу"); return 0; }
    if (!g_hand && again()) { logw(L"только что закрылись - лишнее касание плитки, выхожу"); return 0; }
    {
        const WCHAR *ev = L"updatet_Navi";
#ifndef CGCE
        static WCHAR te[64]; if (GetEnvironmentVariableW(L"CGSETUP_EVENT", te, 64)) ev = te;      /* проверки идут параллельно */
#endif
        if (pCreateEvent) g_ev = pCreateEvent(0, FALSE, FALSE, ev);
    }
    found = nav ? 1 : find_cg();                /* пока СитиГид работает, его файлы не трогаем */
    path_join(g_target, g_cg, LOADER);

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc; wc.hInstance = inst; wc.lpszClassName = SETUP_CLASS;
    RegisterClassW(&wc);
    wc.lpfnWndProc = btnproc; wc.lpszClassName = BTN_CLASS; RegisterClassW(&wc);
    W = GetSystemMetrics(SM_CXSCREEN); H = GetSystemMetrics(SM_CYSCREEN);
#ifndef CGCE
    W = 800; H = 480;
#endif
    g_wnd = CreateWindowExW(0, SETUP_CLASS, L"CGSetup", WS_POPUP | 0x02000000UL /*WS_CLIPCHILDREN*/, 0, 0, W, H, 0, 0, inst, 0);
    if (!g_wnd) { logw(L"окно не создано (%u)", (unsigned)GetLastError()); return 1; }
    g_born = GetTickCount();
    if (nav) {
        wcpy(g_body, T(L"Навигатор СитиГид сейчас открыт, его файлы заняты. Выйдите из него и запустите Updater.exe снова.", L"CityGuide is running and its files are in use. Exit it and start Updater.exe again.", L"CityGuide läuft gerade, seine Dateien sind belegt. Beenden Sie es und starten Sie Updater.exe erneut."));
        logw(L"СитиГид открыт - прошу закрыть");
        screen(T(L"Сначала закройте СитиГид", L"Close CityGuide first", L"Bitte zuerst CityGuide schließen"), 1, A_EXIT, 0, 0);
    } else if (!found) {
        wcpy(g_body, T(L"Ни на одном носителе нет папки CityGuide с файлом CityGuideCE.exe. Загрузчик карт работает только вместе с навигатором СитиГид на этой ММС.", L"No CityGuide folder with CityGuideCE.exe was found. The map downloader works only with the CityGuide navigator on this head unit.", L"Es wurde kein Ordner CityGuide mit CityGuideCE.exe gefunden. Der Karten-Downloader arbeitet nur mit dem Navigator CityGuide auf diesem Gerät."));
        logw(L"СитиГид не найден");
        screen(T(L"СитиГид не найден", L"CityGuide not found", L"CityGuide nicht gefunden"), 1, A_EXIT, 0, 0);
    } else {
        lang_get();
        recover(LOADER); recover(L"default.ini"); recover(LANGPACK);
        if (!x_sup) logw(L"в CityGuideCE.exe нет UpdaterPath= - только копирую загрузчик, запуск вручную");
        scr_start();
    }
    ShowWindow(g_wnd, SW_SHOW); front(); UpdateWindow(g_wnd);
    SetTimer(g_wnd, 1, 200, 0);
    while (GetMessageW(&msg, 0, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    tile_again(); if (!g_hand) mark();
    logw(L"выход");
    return 0;
}

#ifdef CGCE
__attribute__((section(".text.entry"))) int CeEntry(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)prev; (void)show; (void)inst; (void)cmd;
    return app_main(GetModuleHandleW(0));
}
#else
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)prev; (void)show; (void)cmd;
    return app_main(inst);
}
#endif
