/* Общий слой: WinCE (своя ce.h, сборка clang->PE) или Windows на ПК (для проверки). */
#ifndef CG_PLAT_H
#define CG_PLAT_H

#ifdef CGCE
#include "ce.h"
#include <string.h>
#define WSTR(s) L##s
#else
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#define SystemIdleTimerReset() ((void)0)
#endif
#include <stdarg.h>
#include <stdint.h>

#define APP_VER L"2.9.8"
#define APP_BUILD 20908          /* 2.9.8 -> 2*10000 + 9*100 + 8; менять вместе с APP_VER */
#define APP_COPY L"\x00A9 2026 Alexander Rybalkin"

/* Язык надписей: 0 - русский, 1 - английский, 2 - немецкий. Журнал всегда по-русски. */
extern int g_lang;
#define T(ru, en, de) (g_lang == 1 ? (en) : g_lang == 2 ? (de) : (ru))

/* ---- util.c ---- */
int wlen(const WCHAR *s);
void wcpy(WCHAR *d, const WCHAR *s);
void wcat(WCHAR *d, const WCHAR *s);
int wcmp(const WCHAR *a, const WCHAR *b);
int wicmp(const WCHAR *a, const WCHAR *b);
void a2w(WCHAR *d, const char *s, int max);      /* ASCII/Latin -> UTF-16 */
void w2a(char *d, const WCHAR *s, int max);      /* UTF-16 -> ASCII ('?' для прочего) */
int w2utf8(char *d, const WCHAR *s, int max);
int utf82w(WCHAR *d, const char *s, int max);
/* форматирование: %s WCHAR*, %a char* (ASCII/UTF-8), %d int, %u unsigned, %M размер в МБ (DWORD), %x hex */
int wfmt(WCHAR *out, int max, const WCHAR *fmt, ...);
int wvfmt(WCHAR *out, int max, const WCHAR *fmt, va_list ap);
char *u64_str(unsigned long long v, char out[24]);
int afmt(char *out, int max, const char *fmt, ...);   /* %s char*, %d, %u */
void path_join(WCHAR *d, const WCHAR *dir, const WCHAR *name);
void path_dir(WCHAR *p);                          /* отрезать последний компонент */
const WCHAR *path_name(const WCHAR *p);
int file_exists(const WCHAR *p);
int dir_exists(const WCHAR *p);
void log_init(const WCHAR *path);
void logw(const WCHAR *fmt, ...);
extern WCHAR g_exedir[MAX_PATH];

/* ---- net.c ---- */
typedef struct {
    int status;                 /* HTTP-код */
    long long length;           /* Content-Length или -1 */
    int chunked;
    long long chunk_left;
    int eof;
    unsigned long long range_total; /* из Content-Range, 0 если нет */
    long long range_from;       /* начало из Content-Range, -1 если нет */
    char ctype[64];             /* Content-Type */
} HttpResp;
void net_init(void);
int http_open(const char *url, unsigned long long range_from, HttpResp *r, WCHAR *err, int errmax);
/* body != 0 - POST с этим телом (ctype по умолчанию application/json); cookie хоста хранятся между запросами */
int http_request(const char *url, unsigned long long range_from, const char *body, const char *ctype, HttpResp *r, WCHAR *err, int errmax);
void net_cookies_clear(void);
int http_read(HttpResp *r, void *buf, int n);   /* >0 байт, 0 конец, -1 ошибка */
void http_close(void);
char *http_get_all(const char *url, int *len, WCHAR *err, int errmax);   /* malloc, 0-терминировано, до 8 МБ */
char *http_post_all(const char *url, const char *body, int *len, WCHAR *err, int errmax);   /* body=0 - GET */
void net_tls_info(WCHAR *out, int max);          /* версия TLS и шифр последнего соединения */
void net_abort(void);                            /* прервать (из другого потока) */
void url_escape(char *d, const char *s, int max);
extern int net_last_status;
extern int net_offline;                          /* 0 - сервер отвечал, 1 - сети нет, 2 - сеть есть, а сервер недоступен */
int net_route(void);                             /* подключена ли магнитола к сети: 1 - да, 0 - нет, -1 - узнать нельзя */
extern int net_wait_s;                           /* сколько ждать данных, с (обычно 30) */
extern int net_diag_on;                          /* через 3 с тишины записать в журнал состояние сети */
void net_diag(const WCHAR *when);
DWORD net_idle_ms(void);                         /* сколько мс нет данных при открытом соединении; 0 - соединения нет */
void net_kick(void);                             /* оборвать зависшее соединение (из другого потока), не останавливая работу */
const WCHAR *net_io_note(void);                  /* чем кончилось последнее чтение - для журнала */

/* ---- md5 (через BearSSL) ---- */
int md5_file(const WCHAR *path, char out[33], volatile int *stop);
void md5_hex(const unsigned char *h, char out[33]);
#endif
