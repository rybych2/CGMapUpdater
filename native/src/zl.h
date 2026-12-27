#ifndef CG_ZL_H
#define CG_ZL_H
unsigned zl_adler32(unsigned a, const unsigned char *p, int n);
/* raw=1: «сырой» deflate (zip), иначе zlib-поток с проверкой adler32. Возвращает длину или -1. */
int zl_inflate(const unsigned char *src, int n, unsigned char *dst, int max, int raw);
int zl_deflate(const unsigned char *src, int n, unsigned char *dst, int max, int chunk, int *ends, int maxends);
#endif
