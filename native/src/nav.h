/* Стыковка с навигатором СитиГид и оболочкой магнитолы (G3NavHMI.exe). См. nav.c. */
#ifndef NAV_H
#define NAV_H
#define UPD_CLASS L"UPDATER"            /* класс и заголовок, по которым СитиГид ищет загрузчик */
#define UPD_TITLE L"Updater"
#define NAV_TITLE T(L"Загрузчик карт", L"Map downloader", L"Karten-Downloader")     /* обычный заголовок - он виден в списке задач */
void app_lang(void);                    /* app.c: СитиГид закрылся - перечитать язык из его настроек */
int  nav_begin(int autorun, int back);   /* back - после обновления: вызвал нас СитиГид, он уже закрыт */
                                                   /* 1 - загрузчик уже работает, управление передано ему: выходим */
int  nav_was(void);                     /* запущены из навигатора */
int  nav_hold(void);                    /* окно пока не показывать: ждём, когда закроется СитиГид */
void nav_attach(HWND w);                /* окно создано */
int  nav_msg(HWND w, UINT m, WPARAM wp, LPARAM lp, LRESULT *res);   /* 1 - сообщение обработано */
void nav_minimize(HWND w);              /* свернуть: на экране останется оболочка или Windows */
void nav_end(const WCHAR *navpath, const WCHAR *mapsdir, int restart);   /* окно закрыто: вернуть навигатор */
#endif
