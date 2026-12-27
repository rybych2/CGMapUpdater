/* Сжатие deflate/zlib (своя реализация, без внешних библиотек).
   zl_inflate - распаковка zlib-потока или «сырого» deflate (zip);
   zl_deflate - сжатие в zlib-поток: LZ77 с цепочками хешей и ленивым поиском, динамический Хаффман.
   Поток может делиться на куски (как GCPZ-блоки СитиГида): после каждого куска - SYNC_FLUSH. */
#include "plat.h"
#include "zl.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

unsigned zl_adler32(unsigned a, const unsigned char *p, int n)
{
    unsigned s1 = a & 0xffff, s2 = a >> 16;
    while (n > 0) {
        int k = n < 5552 ? n : 5552;
        n -= k;
        while (k--) { s1 += *p++; s2 += s1; }
        s1 %= 65521; s2 %= 65521;
    }
    return (s2 << 16) | s1;
}

/* ================================================================ распаковка */
#define FB 9
typedef struct { u16 fast[1 << FB]; u16 cnt[16]; u16 sym[288]; } Huff;
typedef struct { const u8 *p, *e; u32 bb; int bn; int err; } InS;

static void fill(InS *s) { while (s->bn <= 24 && s->p < s->e) { s->bb |= (u32)*s->p++ << s->bn; s->bn += 8; } }
static u32 bits(InS *s, int n)
{
    u32 v;
    if (!n) return 0;
    if (s->bn < n) { fill(s); if (s->bn < n) { s->err = 1; return 0; } }
    v = s->bb & ((1u << n) - 1); s->bb >>= n; s->bn -= n;
    return v;
}
static unsigned rev(unsigned c, int n) { unsigned r = 0; while (n--) { r = (r << 1) | (c & 1); c >>= 1; } return r; }

static int hbuild(Huff *h, const u8 *len, int n)
{
    int i, left = 1, offs[16]; unsigned next[16], code = 0;
    memset(h, 0, sizeof *h);
    for (i = 0; i < n; i++) h->cnt[len[i]]++;
    h->cnt[0] = 0;
    for (i = 1; i < 16; i++) { left <<= 1; left -= h->cnt[i]; if (left < 0) return -1; }
    offs[1] = 0; for (i = 1; i < 15; i++) offs[i + 1] = offs[i] + h->cnt[i];
    for (i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (u16)i;
    for (i = 1; i < 16; i++) { next[i] = code; code = (code + h->cnt[i]) << 1; }
    for (i = 0; i < n; i++) {
        int l = len[i]; unsigned r, k;
        if (!l) continue;
        r = rev(next[l]++, l);
        if (l <= FB) for (k = r; k < (1u << FB); k += 1u << l) h->fast[k] = (u16)((l << 9) | i);
    }
    return 0;
}
static int hdecode(InS *s, const Huff *h)
{
    int code = 0, first = 0, index = 0, len; unsigned e;
    fill(s);
    e = h->fast[s->bb & ((1 << FB) - 1)];
    if (e && (int)(e >> 9) <= s->bn) { s->bb >>= e >> 9; s->bn -= (int)(e >> 9); return (int)(e & 511); }
    for (len = 1; len < 16; len++) {
        int count;
        if (s->bn == 0) { s->err = 1; return -1; }
        code |= (int)(s->bb & 1); s->bb >>= 1; s->bn--;
        count = h->cnt[len];
        if (code - count < first) return h->sym[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
    }
    s->err = 1; return -1;
}

static const u16 LBASE[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const u8 LEXT[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const u16 DBASE[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const u8 DEXT[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
static const u8 CLORD[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };

static Huff hl, hd;    /* не реентерабельно: распаковка идёт в одном рабочем потоке */

int zl_inflate(const unsigned char *src, int n, unsigned char *dst, int max, int raw)
{
    InS s; int out = 0, final;
    if (!raw) {
        if (n < 6 || (src[0] & 15) != 8 || ((src[0] << 8) | src[1]) % 31 || (src[1] & 32)) return -1;
        src += 2; n -= 2;
    }
    s.p = src; s.e = src + n; s.bb = 0; s.bn = 0; s.err = 0;
    do {
        int type;
        final = (int)bits(&s, 1); type = (int)bits(&s, 2);
        if (s.err) return -1;
        if (type == 0) {
            unsigned len, nlen;
            bits(&s, s.bn & 7);
            len = bits(&s, 16); nlen = bits(&s, 16);
            if (s.err || (len ^ 0xffff) != nlen) return -1;
            while (len && s.bn >= 8) { if (out >= max) return -1; dst[out++] = (u8)s.bb; s.bb >>= 8; s.bn -= 8; len--; }
            if ((unsigned)(s.e - s.p) < len || (unsigned)(max - out) < len) return -1;
            memcpy(dst + out, s.p, len); out += (int)len; s.p += len;
            continue;
        }
        if (type == 1) {
            u8 l[320]; int i;
            for (i = 0; i < 144; i++) l[i] = 8;
            for (; i < 256; i++) l[i] = 9;
            for (; i < 280; i++) l[i] = 7;
            for (; i < 288; i++) l[i] = 8;
            hbuild(&hl, l, 288);
            for (i = 0; i < 30; i++) l[i] = 5;
            hbuild(&hd, l, 30);
        } else if (type == 2) {
            u8 l[320], cl[19]; Huff hc; int nlen, ndist, ncode, i;
            nlen = (int)bits(&s, 5) + 257; ndist = (int)bits(&s, 5) + 1; ncode = (int)bits(&s, 4) + 4;
            if (nlen > 286 || ndist > 30) return -1;
            memset(cl, 0, sizeof cl);
            for (i = 0; i < ncode; i++) cl[CLORD[i]] = (u8)bits(&s, 3);
            if (s.err || hbuild(&hc, cl, 19)) return -1;
            for (i = 0; i < nlen + ndist;) {
                int sym = hdecode(&s, &hc), rep, v;
                if (sym < 0) return -1;
                if (sym < 16) { l[i++] = (u8)sym; continue; }
                if (sym == 16) { if (!i) return -1; v = l[i - 1]; rep = 3 + (int)bits(&s, 2); }
                else if (sym == 17) { v = 0; rep = 3 + (int)bits(&s, 3); }
                else { v = 0; rep = 11 + (int)bits(&s, 7); }
                if (i + rep > nlen + ndist || s.err) return -1;
                while (rep--) l[i++] = (u8)v;
            }
            if (!l[256]) return -1;
            if (hbuild(&hl, l, nlen) || hbuild(&hd, l + nlen, ndist)) return -1;
        } else return -1;
        for (;;) {
            int sym = hdecode(&s, &hl), len, dist;
            if (sym < 0) return -1;
            if (sym < 256) { if (out >= max) return -1; dst[out++] = (u8)sym; continue; }
            if (sym == 256) break;
            sym -= 257; if (sym >= 29) return -1;
            len = LBASE[sym] + (int)bits(&s, LEXT[sym]);
            sym = hdecode(&s, &hd); if (sym < 0 || sym >= 30) return -1;
            dist = DBASE[sym] + (int)bits(&s, DEXT[sym]);
            if (s.err || dist > out || len > max - out) return -1;
            { u8 *d = dst + out, *f = d - dist; out += len; while (len--) *d++ = *f++; }
        }
    } while (!final);
    if (!raw) {
        unsigned a;
        bits(&s, s.bn & 7);
        a = bits(&s, 8) << 24; a |= bits(&s, 8) << 16; a |= bits(&s, 8) << 8; a |= bits(&s, 8);
        if (s.err || a != zl_adler32(1, dst, out)) return -1;
    }
    return out;
}

/* ================================================================ сжатие */
typedef struct { u8 *o; int n, max, ovf; u32 bb; int bn; } OutS;
static void put(OutS *s, u32 v, int n)
{
    s->bb |= v << s->bn; s->bn += n;
    while (s->bn >= 8) { if (s->n < s->max) s->o[s->n++] = (u8)s->bb; else s->ovf = 1; s->bb >>= 8; s->bn -= 8; }
}
static void put_align(OutS *s) { if (s->bn) put(s, 0, 8 - s->bn); }

/* длины кодов Хаффмана с ограничением (метод Моффата + выравнивание по неравенству Крафта) */
static void huff_len(const u32 *freq, int n, u8 *len, int limit)
{
    static int A[320], S[320]; int m = 0, i, j, cnt[33], total = 0;
    memset(len, 0, (size_t)n);
    for (i = 0; i < n; i++) if (freq[i]) S[m++] = i;
    for (i = 1; i < m; i++) {          /* сортировка вставками по частоте (символов не больше 288) */
        int t = S[i]; j = i;
        while (j > 0 && freq[S[j - 1]] > freq[t]) { S[j] = S[j - 1]; j--; }
        S[j] = t;
    }
    if (m == 0) return;
    if (m == 1) { len[S[0]] = 1; return; }
    for (i = 0; i < m; i++) A[i] = (int)freq[S[i]];
    {   /* calculate_minimum_redundancy (Moffat, Katajainen) */
        int root, leaf, next, avbl, used, dpth;
        A[0] += A[1]; root = 0; leaf = 2;
        for (next = 1; next < m - 1; next++) {
            if (leaf >= m || A[root] < A[leaf]) { A[next] = A[root]; A[root++] = next; } else A[next] = A[leaf++];
            if (leaf >= m || (root < next && A[root] < A[leaf])) { A[next] = A[next] + A[root]; A[root++] = next; } else A[next] = A[next] + A[leaf++];
        }
        A[m - 2] = 0;
        for (next = m - 3; next >= 0; next--) A[next] = A[A[next]] + 1;
        avbl = 1; used = dpth = 0; root = m - 2; next = m - 1;
        while (avbl > 0) {
            while (root >= 0 && A[root] == dpth) { used++; root--; }
            while (avbl > used) { A[next--] = dpth; avbl--; }
            avbl = 2 * used; dpth++; used = 0;
        }
    }
    memset(cnt, 0, sizeof cnt);
    for (i = 0; i < m; i++) cnt[A[i] > 32 ? 32 : A[i]]++;
    for (i = limit + 1; i <= 32; i++) { cnt[limit] += cnt[i]; cnt[i] = 0; }
    for (i = limit; i > 0; i--) total += cnt[i] << (limit - i);
    while (total != (1 << limit)) {
        cnt[limit]--;
        for (i = limit - 1; i > 0; i--) if (cnt[i]) { cnt[i]--; cnt[i + 1] += 2; break; }
        total--;
    }
    for (i = 1, j = m; i <= limit; i++) { int k; for (k = cnt[i]; k > 0; k--) len[S[--j]] = (u8)i; }
}
static void huff_codes(const u8 *len, int n, u16 *code)
{
    int i, cnt[16]; unsigned next[16], c = 0;
    memset(cnt, 0, sizeof cnt);
    for (i = 0; i < n; i++) cnt[len[i]]++;
    cnt[0] = 0;
    for (i = 1; i < 16; i++) { next[i] = c; c = (c + (unsigned)cnt[i]) << 1; }
    for (i = 0; i < n; i++) code[i] = len[i] ? (u16)rev(next[len[i]]++, len[i]) : 0;
}
static void ensure2(u32 *f, int n) { int i, k = 0; for (i = 0; i < n; i++) if (f[i]) k++; for (i = 0; k < 2 && i < n; i++) if (!f[i]) { f[i] = 1; k++; } }

#define BLK 16384
static u16 tk_lit[BLK], tk_dist[BLK];    /* dist == 0 - литерал, иначе tk_lit = длина */
static int ntk;

static int lcode(int len) { int i = 0; while (i < 28 && LBASE[i + 1] <= len) i++; return i; }
static int dcode(int d) { int i = 0; while (i < 29 && DBASE[i + 1] <= d) i++; return i; }

static void flush_block(OutS *s, int final)
{
    static u32 fl[286], fd[30], fc[19]; static u8 ll[320], lc[19], rl[320]; static u16 cl[286], cd[30], cc[19];
    static u8 rsym[320], rext[320];
    int i, nl, nd, nc, nall, nr = 0;
    memset(fl, 0, sizeof fl); memset(fd, 0, sizeof fd); memset(fc, 0, sizeof fc);
    for (i = 0; i < ntk; i++) {
        if (!tk_dist[i]) fl[tk_lit[i]]++;
        else { fl[257 + lcode(tk_lit[i])]++; fd[dcode(tk_dist[i])]++; }
    }
    fl[256] = 1;
    ensure2(fl, 286); ensure2(fd, 30);
    huff_len(fl, 286, ll, 15); huff_len(fd, 30, ll + 286, 15);
    for (nl = 286; nl > 257 && !ll[nl - 1]; nl--) ;
    for (nd = 30; nd > 1 && !ll[286 + nd - 1]; nd--) ;
    memmove(ll + nl, ll + 286, (size_t)nd);         /* длины литералов и расстояний подряд */
    nall = nl + nd;
    for (i = 0; i < nall;) {                         /* RLE длин кодов */
        int v = ll[i], r = 1;
        while (i + r < nall && ll[i + r] == v) r++;
        i += r;
        if (!v) {
            while (r >= 11) { int k = r > 138 ? 138 : r; rsym[nr] = 18; rext[nr++] = (u8)(k - 11); r -= k; }
            if (r >= 3) { rsym[nr] = 17; rext[nr++] = (u8)(r - 3); r = 0; }
            while (r--) { rsym[nr] = 0; rext[nr++] = 0; }
        } else {
            rsym[nr] = (u8)v; rext[nr++] = 0; r--;
            while (r >= 3) { int k = r > 6 ? 6 : r; rsym[nr] = 16; rext[nr++] = (u8)(k - 3); r -= k; }
            while (r--) { rsym[nr] = (u8)v; rext[nr++] = 0; }
        }
    }
    for (i = 0; i < nr; i++) fc[rsym[i]]++;
    ensure2(fc, 19);
    huff_len(fc, 19, lc, 7);
    huff_codes(lc, 19, cc);
    for (nc = 19; nc > 4 && !lc[CLORD[nc - 1]]; nc--) ;
    /* коды литералов/расстояний: длины берём из ll (уже сдвинутые) */
    memcpy(rl, ll, (size_t)nall);
    huff_codes(rl, nl, cl); huff_codes(rl + nl, nd, cd);
    put(s, (u32)final, 1); put(s, 2, 2);
    put(s, (u32)(nl - 257), 5); put(s, (u32)(nd - 1), 5); put(s, (u32)(nc - 4), 4);
    for (i = 0; i < nc; i++) put(s, lc[CLORD[i]], 3);
    for (i = 0; i < nr; i++) {
        put(s, cc[rsym[i]], lc[rsym[i]]);
        if (rsym[i] == 16) put(s, rext[i], 2); else if (rsym[i] == 17) put(s, rext[i], 3); else if (rsym[i] == 18) put(s, rext[i], 7);
    }
    for (i = 0; i < ntk; i++) {
        if (!tk_dist[i]) { put(s, cl[tk_lit[i]], rl[tk_lit[i]]); continue; }
        {
            int len = tk_lit[i], d = tk_dist[i], lc_ = lcode(len), dc = dcode(d);
            put(s, cl[257 + lc_], rl[257 + lc_]); if (LEXT[lc_]) put(s, (u32)(len - LBASE[lc_]), LEXT[lc_]);
            put(s, cd[dc], rl[nl + dc]); if (DEXT[dc]) put(s, (u32)(d - DBASE[dc]), DEXT[dc]);
        }
    }
    put(s, cl[256], rl[256]);
    ntk = 0;
}

#define WBITS 15
#define WSIZE (1 << WBITS)
#define WMASK (WSIZE - 1)
#define HBITS 15
#define MAXDIST (WSIZE - 1)
static int *head, *prv;

static int hash3(const u8 *p) { return (int)(((u32)p[0] << 10 ^ (u32)p[1] << 5 ^ p[2]) & ((1 << HBITS) - 1)); }
static void ins(const u8 *src, int i) { int h = hash3(src + i); prv[i & WMASK] = head[h]; head[h] = i; }
static int longest(const u8 *src, int i, int lim, int *dist, int chain)
{
    int best = 2, cand = head[hash3(src + i)], maxl = lim - i;
    if (maxl > 258) maxl = 258;
    if (maxl < 3) return 0;
    while (cand >= 0 && i - cand <= MAXDIST && chain-- > 0) {
        const u8 *a = src + cand, *b = src + i;
        if (a[best] == b[best] && a[0] == b[0] && a[1] == b[1]) {
            int l = 2;
            while (l < maxl && a[l] == b[l]) l++;
            if (l > best) { best = l; *dist = i - cand; if (l >= maxl) break; }
        }
        { int nx = prv[cand & WMASK]; if (nx >= cand) break; cand = nx; }
    }
    return best >= 3 ? best : 0;
}
static void emit(OutS *s, int lit, int dist, int final)
{
    tk_lit[ntk] = (u16)lit; tk_dist[ntk] = (u16)dist; ntk++;
    if (ntk == BLK) flush_block(s, final);
}

/* Сжатие src[0..n) в zlib-поток. chunk>0: после каждых chunk байт исходных данных - SYNC_FLUSH,
   смещения концов кусков в выходе пишутся в ends[] (не больше maxends). Возвращает длину или -1. */
int zl_deflate(const unsigned char *src, int n, unsigned char *dst, int max, int chunk, int *ends, int maxends)
{
    OutS s; int c0, nch = 0, i;
    if (!head) { head = (int *)malloc(sizeof(int) << HBITS); prv = (int *)malloc(sizeof(int) * WSIZE); }
    if (!head || !prv) return -1;
    for (i = 0; i < (1 << HBITS); i++) head[i] = -1;
    s.o = dst; s.n = 0; s.max = max; s.ovf = 0; s.bb = 0; s.bn = 0; ntk = 0;
    put(&s, 0x78, 8); put(&s, 0xDA, 8);
    if (chunk <= 0) chunk = n ? n : 1;
    for (c0 = 0; c0 < n || (n == 0 && nch == 0); c0 += chunk) {
        int lim = c0 + chunk > n ? n : c0 + chunk, last = lim >= n;
        int mav = 0, plen = 0, pdist = 0;
        i = c0;
        while (i < lim) {
            int clen = 0, cdist = 0;
            if (i + 2 < lim) {
                if (!(mav && plen >= 128)) clen = longest(src, i, lim, &cdist, mav && plen >= 8 ? 32 : 128);
                if (clen == 3 && cdist > 4096) clen = 0;
                ins(src, i);
            }
            if (mav && plen >= 3 && clen <= plen) {
                int end = i - 1 + plen, k;
                emit(&s, plen, pdist, 0);
                for (k = i + 1; k < end; k++) if (k + 2 < lim) ins(src, k);
                i = end; mav = 0; plen = 0;
            } else {
                if (mav) emit(&s, src[i - 1], 0, 0);
                mav = 1; plen = clen; pdist = cdist; i++;
            }
        }
        if (mav) emit(&s, src[lim - 1], 0, 0);
        flush_block(&s, last);
        if (!last) { put(&s, 0, 1); put(&s, 0, 2); put_align(&s); put(&s, 0, 16); put(&s, 0xFFFF, 16); }
        else {
            unsigned a = zl_adler32(1, src, n);
            put_align(&s); put(&s, a >> 24, 8); put(&s, (a >> 16) & 255, 8); put(&s, (a >> 8) & 255, 8); put(&s, a & 255, 8);
        }
        if (ends && nch < maxends) ends[nch] = s.n;
        nch++;
        if (n == 0) break;
    }
    return s.ovf ? -1 : s.n;
}
