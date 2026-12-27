/* Сведения об устройстве: процессор, память, экран, накопители, драйверы (окно «i»). */
#ifndef CG_DEVINFO_H
#define CG_DEVINFO_H
#include "plat.h"

#define DI_MAXL 160
typedef struct { int head; WCHAR k[40]; WCHAR v[160]; } DiLine;   /* head=1 - заголовок раздела (текст в k) */

typedef struct {
    int cpu;                        /* загрузка процессора за последний интервал, %; -1 - нет данных */
    DWORD ram_total_kb, ram_free_kb, ram_load;
    DWORD store_total_kb, store_free_kb;   /* хранилище объектов WinCE (0 - нет) */
    DWORD uptime_s;
} DiLive;

int devinfo_collect(DiLine *out, int max, HDC dc);   /* постоянные сведения, возвращает число строк */
void devinfo_live(DiLive *l);                        /* текущие значения; загрузка CPU - с прошлого вызова */
void devinfo_live_text(const DiLive *l, WCHAR k[4][40], WCHAR v[4][160]);
int devinfo_save(const DiLine *l, int n, const DiLive *live, const WCHAR *path);
#endif
