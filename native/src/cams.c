/* Перевод базы камер OpenSpeedcam в формате Navitel или PocketGis:
 *   IDX,X,Y,TYPE,SPEED,DirType,Direction[,DISTANCE,ANGLE] [// [id |] тип | модель | признаки...]
 * в SpeedCam.bkm СитиГида:
 *   2|Radars|1251
 *   тип|имя|широта|долгота|1709|скорость|1713|0|1705|напр|1706|дист|[1707|напр2|1708|дист2|]
 * Читается и пишется потоком, памяти почти не нужно. */
#include "plat.h"
#include "cams.h"

#define T_RADAR   18059   /* Radar */
#define T_ADV     18951   /* Advanced Speed radar */
#define T_LIGHT   18952   /* Traffic Light Camera */
#define T_TRIPOD  18958   /* Tripod */

CamStats g_cs;
CamBox g_cbox[CAM_MAXBOX];
int g_ncbox;

/* «55.123456» -> 55123456 (миллионные доли градуса); 0 - не число */
static int udeg(const char *s, int *v)
{
    int neg = 0, w = 0, fr = 0, nf = 0, d = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { if (w < 1000) w = w * 10 + (*s - '0'); s++; d++; }
    if (*s == '.') { s++; while (*s >= '0' && *s <= '9') { if (nf < 6) { fr = fr * 10 + (*s - '0'); nf++; } s++; d++; } }
    if (!d) return 0;
    while (nf < 6) { fr *= 10; nf++; }
    *v = (w * 1000000 + fr) * (neg ? -1 : 1);
    return 1;
}
/* точка (широта, долгота текстом) в области? без области - да */
static int in_area(const char *lat, const char *lon)
{
    int x, y, i;
    if (!g_ncbox) return 1;
    if (!udeg(lat, &y) || !udeg(lon, &x)) return 0;
    for (i = 0; i < g_ncbox; i++)
        if (x >= g_cbox[i].x0 && x <= g_cbox[i].x1 && y >= g_cbox[i].y0 && y <= g_cbox[i].y1) return 1;
    return 0;
}

/* названия типов OpenSpeedcam (cp1251) из комментария строки PocketGis -> тип СитиГида (0 - пропустить) */
static const struct { const char *name; int type; } osc_names[] = {
    { "\xd1\xf2\xe0\xf2\xe8\xf7\xe5\xf1\xea\xe0\xff\x20\xea\xe0\xec\xe5\xf0\xe0", T_RADAR },   /* Статическая камера */
    { "\xca\xee\xed\xf2\xf0\xee\xeb\xfc\x20\xef\xf0\xee\xe5\xe7\xe4\xe0\x20\xed\xe0\x20\xea\xf0\xe0\xf1\xed\xfb\xe9", T_LIGHT },   /* Контроль проезда на красный */
    { "\xca\xee\xed\xf2\xf0\xee\xeb\xfc\x20\xe4\xe2\xe8\xe6\xe5\xed\xe8\xff\x20\xef\xee\x20\xef\xee\xeb\xee\xf1\xe5", T_LIGHT },   /* Контроль движения по полосе */
    { "\xca\xe0\xec\xe5\xf0\xe0\x20\xf1\xf0\xe5\xe4\xed\xe5\xe9\x20\xf1\xea\xee\xf0\xee\xf1\xf2\xe8", T_ADV },   /* Камера средней скорости */
    { "\xcc\xee\xe1\xe8\xeb\xfc\xed\xe0\xff\x20\xe7\xe0\xf1\xe0\xe4\xe0", T_TRIPOD },   /* Мобильная засада */
    { "\xd1\xf2\xe0\xf6\xe8\xee\xed\xe0\xf0\xed\xfb\xe9\x20\xef\xee\xf1\xf2\x20\xc4\xcf\xd1", 0 },   /* Стационарный пост ДПС: своего типа в файле камер нет, пропустить */
    { "\xcc\xf3\xeb\xff\xe6", 0 },   /* Муляж */
    { "\xc2\xe8\xe4\xe5\xee\xea\xee\xed\xf2\xf0\xee\xeb\xfc", 0 },   /* Видеоконтроль */
};
static const char NOT_IN_LIST[] = "\xcd\xe5\xf2\x20\xe2\x20\xf1\xef\xe8\xf1\xea\xe5";   /* Нет в списке */

/* Navitel-тип + скорость -> тип СитиГида и скорость; 0 - точку пропустить */
static int map_type(int t, int s, int *spd)
{
    *spd = s;
    switch (t) {
    case 1:                                   /* стационарная камера */
        if (s >= 160) *spd = 0;               /* «контроль в спину» / без скорости */
        return T_RADAR;
    case 2:                                   /* камера в светофоре */
    case 3:                                   /* камера на красный (скорость 5 - код) */
        if (s <= 5 || s >= 160) *spd = 0;
        return T_LIGHT;
    case 4:                                   /* «Стрелка-СТ» */
        if (s >= 160) *spd = 0;
        return T_RADAR;
    case 5:                                   /* засада: у New Navitel коды на 5 (15..115 - скорость+5), у OSC - сама скорость */
        if (s % 10 == 5) *spd = (s >= 15 && s <= 115) ? s - 5 : 0;
        else if (s >= 160) *spd = 0;
        return T_TRIPOD;
    case 101:                                 /* знаки: особые значения скорости */
        if (s == 25) { *spd = 0; return T_LIGHT; }              /* контроль полосы */
        if (s == 155) { *spd = 0; return T_RADAR; }             /* радарный комплекс */
        if (s % 10 == 5 && s >= 35 && s <= 115) { *spd = s - 5; return T_ADV; }   /* начало участка средней скорости */
        return 0;                             /* ограничения, ж/д, посты, видеонаблюдение - не камеры */
    }
    return 0;                                 /* переходы, лежачие, повороты и пр. */
}

static int warn_dist(int type, int spd)
{
    switch (type) {
    case T_LIGHT: return 250;
    case T_ADV: case T_TRIPOD: return 500;
    }
    return spd >= 90 ? 600 : spd >= 70 ? 500 : 400;
}

static int is_num(const char *s, int dot)
{
    int d = 0;
    if (*s == '-') s++;
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') d++;
        else if (*s == '.' && dot) dot = 0;
        else return 0;
    }
    return d > 0;
}
static int atoi_s(const char *s) { int v = 0, neg = 0; if (*s == '-') neg = 1, s++; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); return neg ? -v : v; }

/* разобрать строку (изменяется на месте); 1 - точка записана в out */
static int conv_line(char *l, char *out, int max, int *outlen)
{
    char *f[10], *cm = 0, *tn = 0, *model = 0, name[48]; int n = 0, t, s, dt, dir, type = 0, spd = 0, dist, i;
    char *p = l;
    /* комментарий PocketGis: «// [id |] тип | модель | признаки» */
    for (i = 0; l[i]; i++) if (l[i] == '/' && l[i + 1] == '/') { l[i] = 0; cm = l + i + 2; break; }
    while (n < 10) {
        char *e;
        while (*p == ' ' || *p == '\t') p++;
        f[n++] = p;
        e = p; while (*e && *e != ',') e++;
        { char *z = e; while (z > p && (z[-1] == ' ' || z[-1] == '\t')) z--; if (*e) { *z = 0; p = e + 1; } else { *z = 0; break; } }
    }
    if (n < 7) return 0;
    if (!is_num(f[1], 1) || !is_num(f[2], 1) || !is_num(f[3], 0) || !is_num(f[4], 0) || !is_num(f[5], 0) || !is_num(f[6], 0)) return 0;
    t = atoi_s(f[3]); s = atoi_s(f[4]); dt = atoi_s(f[5]); dir = ((atoi_s(f[6]) % 360) + 360) % 360;
    if (cm) {   /* разрезать комментарий на части по « | » */
        char *part[4]; int k = 0; char *q = cm;
        while (k < 4) {
            char *e, *z;
            while (*q == ' ') q++;
            part[k++] = q;
            e = q; while (*e && *e != '|') e++;
            z = e; while (z > q && z[-1] == ' ') z--;
            if (*e) { *z = 0; q = e + 1; } else { *z = 0; break; }
        }
        i = 0;
        if (k && strlen(part[0]) == 24) { int h, hex = 1; for (h = 0; h < 24; h++) { char c = part[0][h]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) hex = 0; } if (hex) i = 1; }
        if (i < k) tn = part[i];
        if (i + 1 < k) model = part[i + 1];
    }
    if (tn && tn[0]) {
        int known = 0;
        for (i = 0; i < (int)(sizeof osc_names / sizeof osc_names[0]); i++)
            if (strcmp(tn, osc_names[i].name) == 0) { type = osc_names[i].type; known = 1; break; }
        if (!known) type = map_type(t, s, &spd);
        else if (type) spd = (s >= 160 || s < 0) ? 0 : s;
    } else type = map_type(t, s, &spd);
    if (!type) { g_cs.skipped++; return 0; }
    if (!in_area(f[2], f[1])) { g_cs.outside++; return 0; }
    dist = n >= 8 && is_num(f[7], 0) ? atoi_s(f[7]) : 0;      /* PocketGis: своя дистанция у точки */
    if (dist < 50 || dist > 2000) dist = warn_dist(type, spd);
    g_cs.n++;
    /* имя: модель комплекса (Кордон, Стрелка+...) или OSC-номер; без «|» */
    name[0] = 0;
    if (model && model[0] && strcmp(model, NOT_IN_LIST) != 0 && strcmp(model, "undefined") != 0) {
        int m = 0; const char *q = model;
        while (*q && m < (int)sizeof name - 1) { name[m++] = *q == '|' ? '/' : *q; q++; }
        name[m] = 0;
    }
    if (!name[0]) afmt(name, sizeof name, "OSC-%u", g_cs.n);
    /* широта = Y, долгота = X */
    if (dt == 1)
        *outlen = afmt(out, max, "%d|%s|%s|%s|1709|%d|1713|0|1705|%d|1706|%d|\r\n", type, name, f[2], f[1], spd, dir, dist);
    else            /* 2 - оба направления, 0 - все: ставим два встречных */
        *outlen = afmt(out, max, "%d|%s|%s|%s|1709|%d|1713|0|1705|%d|1706|%d|1707|%d|1708|%d|\r\n", type, name, f[2], f[1], spd, dir, dist, (dir + 180) % 360, dist);
    return 1;
}

int cams_is_navitel(const unsigned char *d, int n)
{
    /* заголовок IDX,X,Y,... или сразу строки «число,число.число,...» */
    int i = 0, commas = 0;
    if (n >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) i = 3;
    if (n - i >= 6 && !memcmp(d + i, "IDX,X,", 6)) return 1;
    for (; i < n && d[i] != '\n'; i++) {
        if (d[i] == ',') commas++;
        else if (d[i] == '/' && commas >= 6) break;          /* строка без заголовка, но с комментарием */
        else if (!((d[i] >= '0' && d[i] <= '9') || d[i] == '.' || d[i] == '-' || d[i] == ' ' || d[i] == '\r')) return 0;
    }
    return commas >= 6;
}

/* строка готового bkm «тип|имя|широта|долгота|...»: 1 - оставить (копия в out) */
static int bkm_line(char *l, char *out, int max, int *outlen)
{
    char *f[4], *p = l; int n = 0, len = (int)strlen(l), keep;
    if (len + 3 > max) return 0;
    memcpy(out, l, (size_t)len); out[len] = '\r'; out[len + 1] = '\n'; *outlen = len + 2;
    if (!g_cs.lines || (g_cs.lines == 1 && strstr(l, "Radars"))) return 1;   /* заголовок 2|Radars|1251 */
    while (n < 4) { f[n++] = p; while (*p && *p != '|') p++; if (!*p) break; *p++ = 0; }
    if (n < 4) return 0;
    keep = in_area(f[2], f[3]);
    if (keep) g_cs.n++; else g_cs.outside++;
    return keep;
}

/* поток строк src -> dst через conv (bkm: 1 - строка заголовка уже в файле) */
static int stream(const WCHAR *src, const WCHAR *dst, int bkm, WCHAR *err, int errmax)
{
    static unsigned char in[32768]; static char out[32768], line[512];
    HANDLE fi, fo; DWORD rd, wr; int ln = 0, on = 0, i, over = 0, ok = 1;
    memset(&g_cs, 0, sizeof g_cs);
    fi = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (fi == INVALID_HANDLE_VALUE) { wfmt(err, errmax, T(L"не открыть скачанный файл", L"cannot open the downloaded file", L"geladene Datei lässt sich nicht öffnen")); return -1; }
    fo = CreateFileW(dst, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (fo == INVALID_HANDLE_VALUE) { CloseHandle(fi); wfmt(err, errmax, T(L"не создать файл камер", L"cannot create the camera file", L"Blitzerdatei lässt sich nicht anlegen")); return -1; }
    on = bkm ? 0 : afmt(out, sizeof out, "2|Radars|1251\r\n");
    for (;;) {
        int last;
        if (!ReadFile(fi, in, sizeof in, &rd, 0)) { ok = 0; break; }
        last = rd == 0;
        for (i = 0; i <= (int)rd; i++) {
            int c = i < (int)rd ? in[i] : (last ? '\n' : -1);
            if (c < 0) break;
            if (c == '\n') {
                line[ln] = 0;
                if (!over && ln) {
                    int k = 0;
                    g_cs.lines++;
                    if (bkm ? bkm_line(line, out + on, (int)sizeof out - on, &k) : conv_line(line, out + on, (int)sizeof out - on, &k)) on += k;
                }
                ln = 0; over = 0;
                if (on > (int)sizeof out - 600) {
                    if (!WriteFile(fo, out, (DWORD)on, &wr, 0) || wr != (DWORD)on) { ok = 0; break; }
                    on = 0;
                }
            } else if (c != '\r') {
                if (ln < (int)sizeof line - 1) line[ln++] = (char)c; else over = 1;
            }
            if (last) break;
        }
        if (!ok || last) break;
    }
    if (ok && on && (!WriteFile(fo, out, (DWORD)on, &wr, 0) || wr != (DWORD)on)) ok = 0;
    CloseHandle(fi); CloseHandle(fo);
    if (!ok) { DeleteFileW(dst); wfmt(err, errmax, T(L"ошибка записи файла камер (мало места?)", L"cannot write the camera file (disk full?)", L"Schreibfehler bei der Blitzerdatei (Speicher voll?)")); return -1; }
    if (g_cs.n == 0) { DeleteFileW(dst); wfmt(err, errmax, g_cs.outside ? T(L"в области отмеченных карт нет камер", L"no cameras within the selected maps", L"keine Blitzer im Gebiet der markierten Karten") : T(L"в скачанном файле нет камер", L"no cameras in the downloaded file", L"keine Blitzer in der geladenen Datei")); return -1; }
    return (int)g_cs.n;
}
int cams_convert(const WCHAR *src, const WCHAR *dst, WCHAR *err, int errmax) { return stream(src, dst, 0, err, errmax); }
int cams_filter_bkm(const WCHAR *src, const WCHAR *dst, WCHAR *err, int errmax) { return stream(src, dst, 1, err, errmax); }
