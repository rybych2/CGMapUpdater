#ifndef CG_LITE_H
#define CG_LITE_H
typedef struct {
    unsigned obj0, obj1, dup;          /* объектов до/после, из них убрано полных копий зданий */
    unsigned raw0, raw1, z0, z1;       /* размер секций в памяти и в файле до/после */
    unsigned size0, size1;             /* размер файла */
    unsigned done, same, kept;         /* секций сжато / нечего менять / не удалось разобрать, оставлены как есть */
} LiteStats;
extern LiteStats g_ls;
/* Оптимизировать карту src -> dst без потерь. 0 - успех, иначе текст ошибки в err (dst удаляется). */
int lite_convert(const WCHAR *src, const WCHAR *dst, volatile int *stop, void (*prog)(unsigned done, unsigned total), WCHAR *err, int errmax);
/* Привести заголовок карты hdr[0..len) (len = rd32(hdr+92), смещение данных) к виду, одинаковому у полной карты
   и её оптимизированной версии: обнулить то, что меняет lite_convert. old - ещё и предел показа зданий, который меняло
   прежнее облегчение (до 2.8). *end - где кончаются данные. 0 - успех. */
int lite_header_norm(unsigned char *hdr, unsigned len, unsigned *end, int old);
#endif
