/* Оптимизация карты СитиГид (.cgnet, PMGC 6.x) прямо на устройстве, без потерь: перенос variants.py (вариант 1).
   Одинаковые записи атрибутов (названия, цвета, виды объектов) хранятся в секции один раз - и в фоне, и в дорогах;
   здание, у которого совпали вид, форма и атрибуты с уже встреченным в той же секции, второй раз не пишется.
   Линии, полигоны, дороги, пределы показа, адреса и POI не меняются. Навигатору нужно меньше памяти.
   Секция, которую не удалось разобрать или пересобрать, копируется без изменений.
   До 2.8 включительно здесь было облегчение с упрощением фона и зданиями только с 1:25000 - убрано. */
#include "plat.h"
#include "zl.h"
#include "lite.h"

typedef unsigned char u8;
typedef unsigned int u32;

static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static void wr32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }

/* ---------------------------------------------------------------- растущие буферы */
LiteStats g_ls;
typedef struct { u8 *p; int n, cap; } Buf;
static int buf_need(Buf *b, int add)
{
    if (b->n + add <= b->cap) return 0;
    {
        int c = b->cap ? b->cap : 4096; u8 *q;
        while (c < b->n + add) c *= 2;
        q = (u8 *)realloc(b->p, (size_t)c);
        if (!q) return -1;
        b->p = q; b->cap = c;
    }
    return 0;
}
static int buf_put(Buf *b, const void *d, int n) { if (buf_need(b, n)) return -1; memcpy(b->p + b->n, d, (size_t)n); b->n += n; return 0; }
static void buf_free(Buf *b) { free(b->p); b->p = 0; b->n = b->cap = 0; }
static void *grow(void *p, int *cap, int need, int elsize)
{
    if (need <= *cap) return p;
    {
        int c = *cap ? *cap : 256; void *q;
        while (c < need) c *= 2;
        q = realloc(p, (size_t)c * (size_t)elsize);
        if (!q) return 0;
        *cap = c; return q;
    }
}

/* ---------------------------------------------------------------- секция SMCB */
static int *aoff; static int aoff_cap;        /* новое смещение атрибутов каждого объекта */
static int *gidx; static int gidx_cap;        /* смещения форм живых объектов: по возрастанию, без повторов */
static int *kept_; static int kept_cap;       /* номера оставленных объектов (здания) */
static int *htab; static int htab_cap;
static Buf pool, nsm;

static void isort(int *a, int n)   /* сортировка Шелла */
{
    int g, i, j;
    for (g = 1; g < n / 3; g = g * 3 + 1) ;
    for (; g > 0; g /= 3) for (i = g; i < n; i++) { int t = a[i]; for (j = i; j >= g && a[j - g] > t; j -= g) a[j] = a[j - g]; a[j] = t; }
}
static int next_after(const int *a, int n, int v, int end)   /* следующее значение после v в отсортированном уникальном массиве */
{
    int lo = 0, hi = n;
    while (lo < hi) { int m = (lo + hi) / 2; if (a[m] <= v) lo = m + 1; else hi = m; }
    return lo < n ? a[lo] : end;
}
static u32 hash_bytes(const u8 *p, int n) { u32 h = 2166136261u; while (n--) h = (h ^ *p++) * 16777619u; return h; }
static u32 mix(u32 h) { h ^= h >> 15; h *= 0x85ebca6bu; return h ^ h >> 13; }
static int *hash_new(int n, int *mask)     /* пустая таблица хотя бы на 2n мест */
{
    int k = 256, i; int *q;
    while (k < 2 * n) k *= 2;
    q = (int *)grow(htab, &htab_cap, k, (int)sizeof(int)); if (!q) return 0;
    htab = q; for (i = 0; i < k; i++) htab[i] = -1;
    *mask = k - 1; return htab;
}

/* Точная длина записи атрибутов, как её читает навигатор (0x3020f4): код 2 байта, число полей, поля (код 2, вид 1,
   данные). -1 - неизвестный вид или запись не помещается в n байт. */
static int reclen(const u8 *a, int n)
{
    static const u8 SZ[16] = { 0, 4, 4, 8, 3, 0, 0, 0, 0, 0, 4, 2, 2, 1, 1, 0 };
    int c, q = 3;
    if (n < 3) return -1;
    for (c = a[2]; c > 0; c--) {
        int t;
        if (q + 3 > n) return -1;
        t = a[q + 2]; q += 3;
        if (t < 16 && SZ[t]) q += SZ[t];
        else if (t == 6) { if (q + 2 > n) return -1; q += 2 + 2 * (a[q] | a[q + 1] << 8); }
        else if (t == 15) { while (q < n && a[q]) q++; q++; }
        else return -1;
        if (q > n) return -1;
    }
    return q;
}

static const int PAIRS[17] = { 0x90,0x98,0xa0,0xa8,0xb0,0xb8,0xc0,0xc8,0xd0,0xd8,0xe0,0xe8,0x138,0x178,0x180,0x188,0x190 };
static int al4(int x) { return (x + 3) & ~3; }
#define PL(k, i) u[0x198 + (k) * n + (i)]
#define GEO_AT(i) (PL(3, i) | PL(4, i) << 8 | PL(5, i) << 16)
#define ATT_AT(i) (PL(6, i) | PL(7, i) << 8 | PL(8, i) << 16)

/* Обработка распакованной секции u[0..ulen); builds - здания, искать полные копии. Результат - в nsm.
   0 - стала меньше, 1 - менять нечего, -1 - не разобрана: оставить как есть. */
static int do_sec(const u8 *u, int ulen, int builds)
{
    int n, o1, l1, o2, l2, tail, m0, i, k, mask, live = 0, nk = 0, n1, n2, nt, d, pg = 0, ng = 0; const u8 *s1, *s2; u8 *w; int *H;
    if (ulen < 0x198 || memcmp(u, "SMCB", 4) || rd32(u + 0x90) != 0x198) return -1;
    n = (int)rd32(u + 0x94); o1 = (int)rd32(u + 0xb8); l1 = (int)rd32(u + 0xbc); o2 = (int)rd32(u + 0xc0); l2 = (int)rd32(u + 0xc4);
    if (n <= 0 || n > (ulen - 0x198) / 9 || o1 < 0x198 + 9 * n || l1 < 0 || o1 > ulen || l1 > ulen - o1 || l2 <= 0 || o2 < 0x198 + 9 * n || o2 > ulen || l2 > ulen - o2) return -1;
    tail = al4(o2 + l2); if (tail > ulen) return -1;
    s1 = u + o1; s2 = u + o2;
    for (m0 = l2, i = 0; i < n; i++) if (PL(0, i)) { k = ATT_AT(i); if (k >= l2) return -1; if (k < m0) m0 = k; live++; }
    if (!live) return 1;
    g_ls.obj0 += (unsigned)live;
    if (!(aoff = (int *)grow(aoff, &aoff_cap, n, (int)sizeof(int)))) return -1;
    /* ---- одинаковые записи - один раз */
    pool.n = 0;
    if (buf_need(&pool, l2) || buf_put(&pool, s2, m0) || !(H = hash_new(n, &mask))) return -1;
    for (i = 0; i < n; i++) {
        int at = ATT_AT(i), len, j;
        if (!PL(0, i) && at <= m0) { aoff[i] = at; continue; }
        if (at >= l2 || (len = reclen(s2 + at, l2 - at)) < 0) return -1;     /* пустые объекты бывают и в середине */
        for (j = (int)(mix(hash_bytes(s2 + at, len)) & (u32)mask); H[j] >= 0; j = (j + 1) & mask)
            if (len <= pool.n - H[j] && !memcmp(pool.p + H[j], s2 + at, (size_t)len)) break;      /* начало совпало - значит, и длина та же */
        if (H[j] < 0) { H[j] = pool.n; if (buf_put(&pool, s2 + at, len)) return -1; }
        aoff[i] = H[j];
    }
    /* ---- полные копии зданий */
    if (builds) {
        if (!(gidx = (int *)grow(gidx, &gidx_cap, live, (int)sizeof(int))) || !(kept_ = (int *)grow(kept_, &kept_cap, live, (int)sizeof(int)))) return -1;
        for (i = 0; i < n; i++) if (PL(0, i)) { gidx[ng++] = GEO_AT(i); if (gidx[ng - 1] > l1) return -1; }
        isort(gidx, ng);
        for (i = k = 0; i < ng; i++) if (!k || gidx[k - 1] != gidx[i]) gidx[k++] = gidx[i];
        ng = k;
        if (!(H = hash_new(live, &mask))) return -1;
        for (i = 0; i < n; i++) {
            int ga, gl, j; u32 h;
            if (!PL(0, i)) continue;
            ga = GEO_AT(i); gl = next_after(gidx, ng, ga, l1) - ga;
            h = hash_bytes(s1 + ga, gl) ^ (u32)aoff[i] * 0x9e3779b1u ^ (u32)PL(0, i) << 16 ^ (u32)(PL(1, i) | PL(2, i) << 8);
            for (j = (int)(mix(h) & (u32)mask); H[j] >= 0; j = (j + 1) & mask) {
                int q = kept_[H[j]], qa = GEO_AT(q);
                if (PL(0, q) == PL(0, i) && PL(1, q) == PL(1, i) && PL(2, q) == PL(2, i) && aoff[q] == aoff[i] &&
                    next_after(gidx, ng, qa, l1) - qa == gl && !memcmp(s1 + qa, s1 + ga, (size_t)gl)) break;
            }
            if (H[j] >= 0) { g_ls.dup++; continue; }
            H[j] = nk; kept_[nk++] = i; pg += gl;
        }
        if (nk == live) nk = 0;                      /* копий нет - формы остаются на месте */
    }
    g_ls.obj1 += (unsigned)(nk ? nk : live);
    nsm.n = 0;
    if (!nk) {      /* меняются только смещения атрибутов и сами атрибуты */
        nt = al4(o2 + pool.n); d = nt - tail;
        if (nt > ulen || buf_need(&nsm, ulen)) return -1;
        w = nsm.p; memcpy(w, u, (size_t)o2); memset(w + o2, 0, (size_t)(nt - o2)); memcpy(w + o2, pool.p, (size_t)pool.n);
        for (i = 0; i < n; i++) { u8 *q = w + 0x198 + 6 * n + i; q[0] = (u8)aoff[i]; q[n] = (u8)(aoff[i] >> 8); q[2 * n] = (u8)(aoff[i] >> 16); }
        for (k = 0; k < 17; k++) {
            int p = PAIRS[k], v = (int)rd32(u + p);
            if (p == 0xc0) wr32(w + 0xc4, (u32)pool.n);
            else if (v >= tail) wr32(w + p, (u32)(v + d));
            else if (v < 0 || v > o2) return -1;
        }
    } else {        /* объектов стало меньше: 0-й - пустой, дальше оставленные */
        int m = nk + 1, g = 0; u8 *P;
        n1 = al4(0x198 + 9 * m); n2 = al4(n1 + pg); nt = al4(n2 + pool.n); d = nt - tail;
        if (nt > ulen || buf_need(&nsm, ulen)) return -1;
        w = nsm.p; memset(w, 0, (size_t)nt); memcpy(w, u, 0x198); P = w + 0x198;
        for (i = 1; i < m; i++) {
            int q = kept_[i - 1], ga = GEO_AT(q), gl = next_after(gidx, ng, ga, l1) - ga, a = aoff[q];
            P[i] = PL(0, q); P[m + i] = PL(1, q); P[2 * m + i] = PL(2, q);
            P[3 * m + i] = (u8)g; P[4 * m + i] = (u8)(g >> 8); P[5 * m + i] = (u8)(g >> 16);
            P[6 * m + i] = (u8)a; P[7 * m + i] = (u8)(a >> 8); P[8 * m + i] = (u8)(a >> 16);
            memcpy(w + n1 + g, s1 + ga, (size_t)gl); g += gl;
        }
        memcpy(w + n2, pool.p, (size_t)pool.n);
        for (k = 0; k < 17; k++) {
            int p = PAIRS[k], v = (int)rd32(u + p);
            if (p == 0x90) wr32(w + 0x94, (u32)m);
            else if (v == 0) continue;
            else if (p == 0xc0) { wr32(w + p, (u32)n2); wr32(w + p + 4, (u32)pool.n); }
            else if (v == o1) { wr32(w + p, (u32)n1); if (p == 0xb8) wr32(w + p + 4, (u32)pg); }
            else if (v >= tail) wr32(w + p, (u32)(v + d));
            else return -1;
        }
    }
    memcpy(w + nt, u + tail, (size_t)(ulen - tail)); nsm.n = nt + ulen - tail;
    return nsm.n < ulen ? 0 : 1;
}

/* ---------------------------------------------------------------- файл */
static int rd_at(HANDLE f, u32 off, void *p, u32 n)
{
    DWORD r;
    if (SetFilePointer(f, (LONG)off, 0, FILE_BEGIN) == 0xFFFFFFFFu && GetLastError()) return -1;
    return ReadFile(f, p, n, &r, 0) && r == n ? 0 : -1;
}
static int wr_all(HANDLE f, const void *p, u32 n) { DWORD w; return WriteFile(f, p, n, &w, 0) && w == n ? 0 : -1; }

static Buf zin, raw, zout, chk;

/* Распаковать GCPZ-секцию d[0..n) в raw. Возвращает флаги заголовка или -1. */
static int gcpz_unpack(const u8 *d, int n)
{
    int p = 12, tot; u32 fl;
    if (n < 12 || memcmp(d, "GCPZ", 4)) return -1;
    tot = (int)rd32(d + 4); fl = rd32(d + 8);
    if (tot <= 0 || tot > 64 * 1024 * 1024) return -1;
    zin.n = 0;
    while (p < n) {
        int c;
        if (p + 12 > n || memcmp(d + p, "GCPZ", 4)) return -1;
        c = (int)rd32(d + p + 8);
        if (c < 0 || p + 12 + c > n) return -1;
        if (buf_put(&zin, d + p + 12, c)) return -1;
        p += 12 + c;
    }
    raw.n = 0;
    if (buf_need(&raw, tot + 1)) return -1;
    if (zl_inflate(zin.p, zin.n, raw.p, tot + 1, 0) != tot) return -1;
    raw.n = tot;
    return (int)(fl & 0x7fffffff);
}
/* Упаковать r в GCPZ (куски по 500000 байт) -> zout; oldz - прежний сжатый размер (больше него не бывает). */
static int gcpz_pack(const u8 *r, int n, u32 fl, int oldz)
{
    enum { BS = 500000, MAXCH = 128 }; int ends[MAXCH], nch = (n + BS - 1) / BS, i, cl, prev = 0, max = oldz + oldz / 4 + 65536;
    if (nch < 1) nch = 1;
    if (nch > MAXCH) return -1;
    zin.n = 0;
    if (buf_need(&zin, max)) return -1;
    cl = zl_deflate(r, n, zin.p, max, BS, ends, MAXCH);
    if (cl < 0) return -1;
    /* проверка: распаковать обратно и сравнить */
    chk.n = 0;
    if (buf_need(&chk, n + 1)) return -1;
    if (zl_inflate(zin.p, cl, chk.p, n + 1, 0) != n || memcmp(chk.p, r, (size_t)n)) return -1;
    zout.n = 0;
    if (buf_need(&zout, cl + 12 * (nch + 1))) return -1;
    memcpy(zout.p, "GCPZ", 4); wr32(zout.p + 4, (u32)n); wr32(zout.p + 8, fl); zout.n = 12;
    for (i = 0; i < nch; i++) {
        int rawlen = (i == nch - 1) ? n - i * BS : BS, clen = ends[i] - prev;
        u8 *q = zout.p + zout.n;
        memcpy(q, "GCPZ", 4); wr32(q + 4, (u32)rawlen); wr32(q + 8, (u32)clen);
        memcpy(q + 12, zin.p + prev, (size_t)clen);
        zout.n += 12 + clen; prev = ends[i];
    }
    return 0;
}

static void free_all(void)
{
    buf_free(&zin); buf_free(&raw); buf_free(&zout); buf_free(&chk); buf_free(&pool); buf_free(&nsm);
    free(aoff); aoff = 0; aoff_cap = 0; free(gidx); gidx = 0; gidx_cap = 0; free(kept_); kept_ = 0; kept_cap = 0; free(htab); htab = 0; htab_cap = 0;
}

/* вид секции: 0 - не наша, 1 - фон, 2 - здания, 3 - дороги InfRouter.dcm, 4 - дороги SubRouter.dcm */
static int kinds(const u8 *hdr, u32 len, u8 *kind)
{
    u32 lo = rd32(hdr + 32), nl = rd32(hdr + 36), ro = rd32(hdr + 40), rcnt = rd32(hdr + 44), so = rd32(hdr + 56), i;
    if (nl > 10000 || rcnt > 200000 || lo > len || 36 * nl > len - lo || ro > len || 60 * rcnt > len - ro || so > len) return -1;
    memset(kind, 0, rcnt);
    for (i = 0; i < nl; i++) {
        const u8 *L = hdr + lo + 36 * i; u32 t = rd32(L + 8), k = (u32)(L[32] | L[33] << 8), e = k + (u32)(L[34] | L[35] << 8);
        if (t == 1 || t == 2 || t == 8000 || t == 24000) for (; k < e && k < rcnt; k++) kind[k] = t == 2 ? 2 : 1;
    }
    for (i = 0; i < rcnt; i++) {
        u32 nm = rd32(hdr + ro + 60 * i);
        if (nm >= len - so || len - so - nm < 14) continue;
        if (!memcmp(hdr + so + nm, "InfRouter.dcm", 14)) kind[i] = 3; else if (!memcmp(hdr + so + nm, "SubRouter.dcm", 14)) kind[i] = 4;
    }
    return 0;
}

int lite_header_norm(unsigned char *hdr, unsigned len, unsigned *end, int old)
{
    u32 lo, nl, ro, rcnt, i; u8 *kind;
    if (len < 136 || memcmp(hdr, "PMGC", 4) || rd32(hdr + 92) != len) return -1;
    lo = rd32(hdr + 32); nl = rd32(hdr + 36); ro = rd32(hdr + 40); rcnt = rd32(hdr + 44);
    if (rcnt > 200000 || !(kind = (u8 *)malloc(rcnt + 1))) return -1;
    if (kinds(hdr, len, kind)) { free(kind); return -1; }
    if (old) for (i = 0; i < nl; i++) { u8 *L = hdr + lo + 36 * i; if (rd32(L + 8) == 2) wr32(L + 4, 0); }
    *end = len;
    for (i = 0; i < rcnt; i++) {
        u8 *q = hdr + ro + 60 * i + 44; u32 off = rd32(q), sz = rd32(q + 4);
        if (sz && off + sz > *end) *end = off + sz;
        wr32(q, 0); if (kind[i]) wr32(q + 4, 0);       /* у нетронутых секций размер сохраняется */
        if (kind[i] == 4) wr32(q + 8, 0);              /* предел показа мелких дорог: мог быть изменён на ПК (вариант 3) */
    }
    free(kind);
    return 0;
}

/* хватит ли памяти на секцию: на пике нужно до трёх с половиной её распакованных размеров (секции дорог - до 40 МБ) */
static int room(const u8 *d, u32 n)
{
    MEMORYSTATUS m; u32 tot = n >= 12 ? rd32(d + 4) : 0;
    if (tot < 4u * 1024 * 1024) return 1;
    m.dwLength = sizeof m; GlobalMemoryStatus(&m);
    if (m.dwAvailPhys / 7 * 2 >= tot) return 1;
    logw(L"оптимизация: секция %M пропущена, свободной памяти только %M", (unsigned)tot, (unsigned)m.dwAvailPhys);
    return 0;
}

int lite_convert(const WCHAR *src, const WCHAR *dst, volatile int *stop, void (*prog)(unsigned done, unsigned total), WCHAR *err, int errmax)
{
    HANDLE f = INVALID_HANDLE_VALUE, o = INVALID_HANDLE_VALUE;
    u8 *hdr = 0, *sec = 0; int sec_cap = 0, rc_ = -1;
    u32 fsize, h[34], nl, lo_, ro, rcnt, do_, pos, done = 0, tick = 0;
    u8 *kind = 0; int *order = 0; int nord = 0, i;
    memset(&g_ls, 0, sizeof g_ls);
    f = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) { wfmt(err, errmax, T(L"не открыть карту (ошибка %u)", L"cannot open the map (error %u)", L"Karte lässt sich nicht öffnen (Fehler %u)"), (unsigned)GetLastError()); goto out; }
    fsize = GetFileSize(f, 0);
    { u8 t[136]; if (fsize < 4096 || rd_at(f, 0, t, 136) || memcmp(t, "PMGC", 4)) { wfmt(err, errmax, T(L"это не карта СитиГид (PMGC)", L"not a CityGuide map (PMGC)", L"keine CityGuide-Karte (PMGC)")); goto out; }
      for (i = 0; i < 34; i++) h[i] = rd32(t + 4 * i); }
    lo_ = h[8]; nl = h[9]; ro = h[10]; rcnt = h[11]; do_ = h[23];
    if (do_ < 136 || do_ > fsize || do_ > 32 * 1024 * 1024 || nl > 10000 || rcnt > 200000 || lo_ + 36 * nl > do_ || ro + 60 * rcnt > do_) { wfmt(err, errmax, T(L"неизвестный формат заголовка карты", L"unknown map header format", L"unbekanntes Format des Kartenkopfs")); goto out; }
    hdr = (u8 *)malloc(do_);
    kind = (u8 *)malloc(rcnt + 1); order = (int *)malloc((rcnt + 1) * sizeof(int));
    if (!hdr || !kind || !order) { wfmt(err, errmax, T(L"нет памяти", L"out of memory", L"zu wenig Speicher")); goto out; }
    if (rd_at(f, 0, hdr, do_)) { wfmt(err, errmax, T(L"ошибка чтения", L"read error", L"Lesefehler")); goto out; }
    if (kinds(hdr, do_, kind)) { wfmt(err, errmax, T(L"неизвестный формат заголовка карты", L"unknown map header format", L"unbekanntes Format des Kartenkopfs")); goto out; }
    for (i = 0; i < (int)rcnt; i++) {
        u32 off = rd32(hdr + ro + 60 * i + 44), sz = rd32(hdr + ro + 60 * i + 48);
        if (!sz) continue;
        if (off < do_ || off > fsize || sz > fsize - off) { wfmt(err, errmax, T(L"секция %d за пределами файла", L"section %d is outside the file", L"Abschnitt %d liegt außerhalb der Datei"), i); goto out; }
        order[nord++] = i;
    }
    {   /* по возрастанию смещения (вставками с шагом - секций около 2000) */
        int g, j;
        for (g = nord / 2; g > 0; g /= 2)
            for (i = g; i < nord; i++) {
                int t = order[i]; u32 to = rd32(hdr + ro + 60 * t + 44);
                for (j = i; j >= g && rd32(hdr + ro + 60 * order[j - g] + 44) > to; j -= g) order[j] = order[j - g];
                order[j] = t;
            }
    }
    o = CreateFileW(dst, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (o == INVALID_HANDLE_VALUE) { wfmt(err, errmax, T(L"не создать файл (ошибка %u)", L"cannot create the file (error %u)", L"Datei lässt sich nicht anlegen (Fehler %u)"), (unsigned)GetLastError()); goto out; }
    if (wr_all(o, hdr, do_)) { wfmt(err, errmax, T(L"ошибка записи (мало места?)", L"write error (disk full?)", L"Schreibfehler (Speicher voll?)")); goto out; }
    pos = do_;
    for (i = 0; i < nord; i++) {
        int s = order[i]; u32 off = rd32(hdr + ro + 60 * s + 44), sz = rd32(hdr + ro + 60 * s + 48);
        const u8 *outd; u32 outn;
        if (stop && *stop) { wfmt(err, errmax, T(L"остановлено", L"stopped", L"gestoppt")); goto out; }
        if ((int)sz > sec_cap) { free(sec); sec_cap = (int)sz; sec = (u8 *)malloc(sz); if (!sec) { wfmt(err, errmax, T(L"нет памяти", L"out of memory", L"zu wenig Speicher")); goto out; } }
        if (rd_at(f, off, sec, sz)) { wfmt(err, errmax, T(L"ошибка чтения карты", L"map read error", L"Lesefehler in der Karte")); goto out; }
        outd = sec; outn = sz;
        g_ls.z0 += sz;
        if (kind[s]) {
            int fl = room(sec, sz) ? gcpz_unpack(sec, (int)sz) : -1, k = -1; unsigned r0 = fl >= 0 ? (unsigned)raw.n : 0, r1 = r0;
            if (fl >= 0) k = do_sec(raw.p, raw.n, kind[s] == 2);
            if (k == 0) {
                if (raw.n > 4 * 1024 * 1024) { buf_free(&raw); buf_free(&pool); }          /* большая секция дорог: дальше нужна память под сжатие */
                if (gcpz_pack(nsm.p, nsm.n, (u32)fl, (int)sz) == 0) { outd = zout.p; outn = (u32)zout.n; r1 = (unsigned)nsm.n; g_ls.done++; } else k = -1;
            }
            if (k > 0) g_ls.same++; else if (k < 0) g_ls.kept++;
            if (r0 > 4u * 1024 * 1024) { buf_free(&nsm); buf_free(&chk); buf_free(&zin); }
            g_ls.raw0 += r0; g_ls.raw1 += r1;
        }
        g_ls.z1 += outn;
        if (wr_all(o, outd, outn)) { wfmt(err, errmax, T(L"ошибка записи (мало места?)", L"write error (disk full?)", L"Schreibfehler (Speicher voll?)")); goto out; }
        wr32(hdr + ro + 60 * s + 44, pos); wr32(hdr + ro + 60 * s + 48, outn);
        pos += outn; done += sz;
        if (prog && GetTickCount() - tick > 400) { tick = GetTickCount(); prog(done, fsize - do_); }
        if ((i & 63) == 0) SystemIdleTimerReset();
    }
    if (SetFilePointer(o, 0, 0, FILE_BEGIN) != 0 || wr_all(o, hdr, do_)) { wfmt(err, errmax, T(L"ошибка записи заголовка", L"header write error", L"Schreibfehler im Kartenkopf")); goto out; }
    g_ls.size0 = fsize; g_ls.size1 = pos;
    rc_ = 0;
out:
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (o != INVALID_HANDLE_VALUE) { CloseHandle(o); if (rc_) DeleteFileW(dst); }
    free(hdr); free(sec); free(kind); free(order);
    free_all();
    return rc_;
}
