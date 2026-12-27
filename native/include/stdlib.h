/* Заглушка: BearSSL в этой конфигурации stdlib не использует */
#ifndef CG_STDLIB_H
#define CG_STDLIB_H
#include <stddef.h>
void *malloc(size_t n);
void free(void *p);
void *realloc(void *p, size_t n);
void abort(void);
#endif
