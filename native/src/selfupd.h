/* Обновление самого загрузчика с GitHub. См. selfupd.c. */
#ifndef SELFUPD_H
#define SELFUPD_H
typedef struct { unsigned build, size; char ver[16], sha[65]; char notes[4096]; } UpdInfo;      /* notes - подписанный текст целиком, см. upd_note */
int  upd_check(UpdInfo *u, WCHAR *err, int max);     /* 1 - есть версия новее (u заполнен), 0 - нет, -1 - не узнали */
int  upd_fetch(const UpdInfo *u, volatile int *stop, void (*prog)(unsigned done, unsigned total), WCHAR *err, int max);   /* 1 - скачана и проверена, 0 - остановлено, -1 - ошибка */
const char *upd_note(const char *p, unsigned *build, WCHAR *out, int max);   /* следующее изменение (на языке надписей) из версий новее нашей; 0 - больше нет */
int  upd_launch(int nav);                            /* запустить помощника; сами после этого сразу выходим */
int  upd_arg(const WCHAR *cmd, const WCHAR *a);      /* есть ли ключ в командной строке */
int  upd_swap(int nav);                              /* мы - помощник: подменить программу и запустить её */
void upd_clean(void);                                /* убрать за собой */
#endif
