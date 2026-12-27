/* Минимальная среда выполнения для WinCE ARM (armv4t, без CRT):
   функции памяти/строк и деление (__aeabi_*), которое ARMv4 не умеет аппаратно. */
#include <stddef.h>
#include <stdint.h>

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if (n >= 8 && (((uintptr_t)a | (uintptr_t)b) & 3) == 0) {
        uint32_t *wa = (uint32_t *)a; const uint32_t *wb = (const uint32_t *)b;
        while (n >= 4) { *wa++ = *wb++; n -= 4; }
        a = (unsigned char *)wa; b = (const unsigned char *)wb;
    }
    while (n--) *a++ = *b++;
    return d;
}
void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if (a == b || n == 0) return d;
    if (a < b || a >= b + n) return memcpy(d, s, n);
    a += n; b += n;
    while (n--) *--a = *--b;
    return d;
}
void *memset(void *d, int c, size_t n)
{
    unsigned char *a = d;
    while (n && ((uintptr_t)a & 3)) { *a++ = (unsigned char)c; n--; }
    if (n >= 4) {
        uint32_t v = (unsigned char)c; v |= v << 8; v |= v << 16;
        uint32_t *w = (uint32_t *)a;
        while (n >= 4) { *w++ = v; n -= 4; }
        a = (unsigned char *)w;
    }
    while (n--) *a++ = (unsigned char)c;
    return d;
}
int memcmp(const void *x, const void *y, size_t n)
{
    const unsigned char *a = x, *b = y;
    for (; n; n--, a++, b++) if (*a != *b) return *a < *b ? -1 : 1;
    return 0;
}
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) return 0; }
    return 0;
}
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++) != 0) continue; return r; }
char *strstr(const char *h, const char *n)
{
    size_t k = strlen(n);
    if (!k) return (char *)h;
    for (; *h; h++) if (*h == *n && strncmp(h, n, k) == 0) return (char *)h;
    return 0;
}
void *memchr(const void *s, int c, size_t n) { const unsigned char *p = (const unsigned char *)s; for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p; return 0; }
void abort(void) { for (;;) ; }

/* ---- aeabi: память ---- */
void __aeabi_memcpy(void *d, const void *s, size_t n) { memcpy(d, s, n); }
void __aeabi_memcpy4(void *d, const void *s, size_t n) { memcpy(d, s, n); }
void __aeabi_memcpy8(void *d, const void *s, size_t n) { memcpy(d, s, n); }
void __aeabi_memmove(void *d, const void *s, size_t n) { memmove(d, s, n); }
void __aeabi_memmove4(void *d, const void *s, size_t n) { memmove(d, s, n); }
void __aeabi_memmove8(void *d, const void *s, size_t n) { memmove(d, s, n); }
void __aeabi_memset(void *d, size_t n, int c) { memset(d, c, n); }
void __aeabi_memset4(void *d, size_t n, int c) { memset(d, c, n); }
void __aeabi_memset8(void *d, size_t n, int c) { memset(d, c, n); }
void __aeabi_memclr(void *d, size_t n) { memset(d, 0, n); }
void __aeabi_memclr4(void *d, size_t n) { memset(d, 0, n); }
void __aeabi_memclr8(void *d, size_t n) { memset(d, 0, n); }

/* ---- aeabi: деление (сдвиг-вычитание, без операторов / и %) ---- */
static uint32_t udiv32(uint32_t n, uint32_t d, uint32_t *rem)
{
    uint32_t q = 0, r = 0;
    int i;
    if (d == 0) { if (rem) *rem = n; return 0xFFFFFFFFu; }
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1);
        if (r >= d) { r -= d; q |= 1u << i; }
    }
    if (rem) *rem = r;
    return q;
}
uint64_t cg_udivmoddi4(uint64_t n, uint64_t d, uint64_t *rem)
{
    uint64_t q = 0, r = 0;
    int i;
    if (d == 0) { if (rem) *rem = n; return ~(uint64_t)0; }
    if ((n >> 32) == 0 && (d >> 32) == 0) {
        uint32_t r32, q32 = udiv32((uint32_t)n, (uint32_t)d, &r32);
        if (rem) *rem = r32;
        return q32;
    }
    for (i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1);
        if (r >= d) { r -= d; q |= (uint64_t)1 << i; }
    }
    if (rem) *rem = r;
    return q;
}
int64_t cg_divmoddi4(int64_t n, int64_t d, int64_t *rem)
{
    int neg = 0, nneg = n < 0;
    uint64_t un = nneg ? (uint64_t)0 - (uint64_t)n : (uint64_t)n;
    uint64_t ud = d < 0 ? (uint64_t)0 - (uint64_t)d : (uint64_t)d;
    uint64_t r, q;
    if (n < 0) neg ^= 1;
    if (d < 0) neg ^= 1;
    q = cg_udivmoddi4(un, ud, &r);
    if (rem) *rem = nneg ? -(int64_t)r : (int64_t)r;
    return neg ? -(int64_t)q : (int64_t)q;
}
uint32_t __aeabi_uidiv(uint32_t n, uint32_t d) { return udiv32(n, d, 0); }
int32_t __aeabi_idiv(int32_t n, int32_t d)
{
    int neg = (n < 0) ^ (d < 0);
    uint32_t q = udiv32(n < 0 ? 0u - (uint32_t)n : (uint32_t)n, d < 0 ? 0u - (uint32_t)d : (uint32_t)d, 0);
    return neg ? -(int32_t)q : (int32_t)q;
}
/* возвращают частное в r0 и остаток в r1: упаковано в 64 бита */
uint64_t __aeabi_uidivmod(uint32_t n, uint32_t d)
{
    uint32_t r, q = udiv32(n, d, &r);
    return (uint64_t)q | ((uint64_t)r << 32);
}
uint64_t __aeabi_idivmod(int32_t n, int32_t d)
{
    int32_t q = __aeabi_idiv(n, d);
    int32_t r = n - q * d;
    return (uint64_t)(uint32_t)q | ((uint64_t)(uint32_t)r << 32);
}
