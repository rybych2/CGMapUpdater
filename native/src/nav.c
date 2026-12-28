/* Стыковка с навигатором СитиГид и оболочкой магнитолы.

   Что выяснено разбором CityGuideCE.exe 7.9.7 и G3NavHMI.exe:

   СитиГид («Обновить карты»): CreateProcess(UpdaterPath), пауза 2 с, FindWindow("UPDATER", "Updater");
   если окно есть - закрывается сам и при выходе шлёт оболочке "$PNF" (навигатор закрыт), а следом
   "$PNH,<номер этого окна>" - то есть передаёт загрузчику роль навигатора. Поэтому искать он должен
   настоящее окно программы, а не невидимую метку: иначе по кнопке навигации оболочка покажет пустоту
   (чёрный экран) и новый навигатор не запустит.

   Связь - UDP 127.0.0.1: навигатор 7779 -> оболочка 7780 (порт отправителя проверяется).
   Строка "$ИМЯ,данные*XX\r\n", XX - xor всего между $ и *, ровно две цифры.
     $PNH,<hwnd>  навигатор работает, вот его окно      $PNF,  навигатор закрыт
     $PNB,        навигатор свёрнут (оболочка сама выходит вперёд)

   Окно оболочки всегда «поверх всех». Показывая навигатор, она шлёт ему WM_ACTIVATE(1), и тот сам
   ставит себя выше (HWND_TOPMOST); пряча - снимает с него этот признак. Мы делаем так же.
   Если наше окно станет активным, пока СитиГид ещё жив, он «свернётся» ($PNB), и оболочка вылезет
   вперёд. Поэтому до его закрытия окно не показываем.
   Но "$PNB" он шлёт и закрываясь (окно теряет активность): оболочка выходит вперёд, открывает своё
   меню и через миг ещё раз прячет «навигатор» - уже наше окно. Поэтому первые секунды после закрытия
   СитиГида и после возврата следим, не перекрыто ли окно, и поднимаем его снова (nav_guard).

   VestaHome (github.com/TpuPyku/VestaHome) ставится вместо G3NavHMI.exe: мьютекса и UDP нет, окно
   VestaHome_Wnd тоже «поверх всех». Приподнимает она только то, что запустила сама: СитиГид завершился -
   выходит вперёд, а про загрузчик не знает. Поэтому держимся наверху сами, а после себя поднимаем и СитиГид. */
#include "plat.h"
#include "nav.h"

#define NAV_CLASS L"CITYGUIDE_CLASS_WND"
#define NAV_TIMER 7
#define WM_NAVAGAIN (WM_APP + 9)        /* второй экземпляр просит принять навигатор */
#define NAV_MAGIC 0x43474D55
#define VH_CLASS L"VestaHome_Wnd"
#define VH_CAMERA L"VestaHome_Rvc"      /* камера заднего хода: её не перекрывать */
#define PORT_NAV 7779
#define PORT_HMI 7780

static HWND nwnd;
static int was, waiting, ticks, regs, tries, topmost, nlog;
static int mini, pnb;                   /* свёрнуто; надо ещё сообщить оболочке "$PNB" */
static DWORD pnb_at;
static DWORD guard_till; static int guard_on, nraise;

static DWORD born; static int autom;     /* когда запущены; запуск с /auto */

static int nav_alive(void) { return FindWindowW(NAV_CLASS, 0) != 0; }

/* работает ли оболочка: она держит мьютекс G3NavHMI */
static int hmi_alive(void)
{
    HANDLE h = CreateMutexW(0, FALSE, L"G3NavHMI"); DWORD e = GetLastError();
    if (h) CloseHandle(h);
    return h && e == ERROR_ALREADY_EXISTS;
}
static HWND vh_wnd(void) { return FindWindowW(VH_CLASS, 0); }
static int shell_alive(void) { return hmi_alive() || vh_wnd() != 0; }
static int cam_on(void) { HWND h = FindWindowW(VH_CAMERA, 0); return h && IsWindowVisible(h); }
static DWORD pid_of(HWND h) { DWORD p = 0; if (h) GetWindowThreadProcessId(h, &p); return p; }
static HWND z_top(void)
{
    HWND h = GetWindow(GetDesktopWindow(), GW_CHILD);
    if (!h && (h = GetForegroundWindow()) != 0) h = GetWindow(h, GW_HWNDFIRST);
    return h;
}
/* Что на экране: оболочка (1) или Windows (0).
   Выходя в Windows (инженерное меню), оболочка снимает со своего окна «поверх всех» и запускает
   Explorer.exe (G3NavHMI 0x65cf80); мьютекс и само окно остаются. А панель задач числится видимой и
   занимает 454..480 даже под оболочкой (журнал 2.6.2) - по ней судить нельзя.
   Ищем сверху вниз первое чужое окно, накрывающее место панели задач: если оно ниже панели и без
   признака «поверх всех» - открыта Windows. Не разобрались - считаем, что оболочка. */
static int hmi_screen(void)
{
    HWND tb, h; RECT t, r; DWORD own, pt, pc, p; int n, below = 0;
    if (!shell_alive()) return 0;
    tb = FindWindowW(L"HHTaskBar", 0);
    if (!tb || !IsWindowVisible(tb) || !GetWindowRect(tb, &t)) return 1;
    own = pid_of(FindWindowW(UPD_CLASS, 0)); pc = pid_of(FindWindowW(NAV_CLASS, 0)); pt = pid_of(tb);
    for (h = z_top(), n = 0; h && n < 400; h = GetWindow(h, GW_HWNDNEXT), n++) {
        if (h == tb) { below = 1; continue; }
        if (!IsWindowVisible(h) || !GetWindowRect(h, &r)) continue;
        if (r.left > t.left || r.top > t.top || r.right < t.right || r.bottom < t.bottom) continue;
        p = pid_of(h);
        if (p == pt || (own && p == own) || (pc && p == pc)) continue;
        return !below || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    }
    return 1;
}
/* В журнал: видимые окна сверху вниз («*» - поверх всех). Заголовки чужих окон НЕ спрашивать: в WinCE это
   сообщение их программе, а СитиГид после запуска загрузчика 2 с спит. В 2.6.3 мы на этом застревали до
   создания своего окна, и он, проснувшись, его не находил и не закрывался. */
static void log_windows(const WCHAR *when)
{
    HWND h; RECT r; WCHAR c[40]; int n, k = 0;
    logw(L"окна (%s), оболочка%s %s:", when, vh_wnd() ? L" VestaHome" : L"", !shell_alive() ? L"не запущена" : hmi_screen() ? L"на экране" : L"в фоне, открыта Windows");
    for (h = z_top(), n = 0; h && n < 400 && k < 8; h = GetWindow(h, GW_HWNDNEXT), n++) {
        if (!IsWindowVisible(h) || !GetWindowRect(h, &r) || r.right <= r.left || r.bottom <= r.top) continue;
        c[0] = 0; GetClassNameW(h, c, 40); k++;
        logw(L"  %s%s %d,%d-%d,%d процесс %x", (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) ? L"*" : L"", c,
             (int)r.left, (int)r.top, (int)r.right, (int)r.bottom, (unsigned)pid_of(h));
    }
}

static int hmi_send(const char *name, const char *arg)
{
    char s[64]; WSADATA wd; SOCKET u; struct sockaddr_in a; int i, n, r; unsigned x = 0;
    static int up;
    static const char hex[] = "0123456789ABCDEF";
    n = afmt(s, sizeof s - 6, "$%s,%s", name, arg);
    for (i = 1; i < n; i++) x ^= (unsigned char)s[i];
    s[n++] = '*'; s[n++] = hex[(x >> 4) & 15]; s[n++] = hex[x & 15]; s[n++] = '\r'; s[n++] = '\n';
    if (!up) { WSAStartup(0x0202, &wd); up = 1; }
    u = socket(AF_INET, SOCK_DGRAM, 0);
    if (u == INVALID_SOCKET) return -1;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(PORT_NAV);
    ((unsigned char *)&a.sin_addr)[0] = 127; ((unsigned char *)&a.sin_addr)[3] = 1;
    r = bind(u, (struct sockaddr *)&a, sizeof a);      /* занят, пока процесс СитиГида не завершился */
    if (r == 0) { a.sin_port = htons(PORT_HMI); r = sendto(u, s, n, 0, (struct sockaddr *)&a, sizeof a) == n ? 0 : -1; }
    closesocket(u);
    return r ? -1 : 0;
}

/* вывести окно вперёд; над оболочкой - только «поверх всех». Делаем так всегда, пока она запущена, не
   гадая, что на экране: ошибка тут - чёрный экран по кнопке навигации. Под Windows это не мешает -
   потеряв активность, окно признак снимает (WM_ACTIVATE). */
static void nav_front(HWND w)
{
    static int inside;
    int over;
    if (inside) return;
    inside = 1; mini = pnb = 0;
    over = shell_alive();
    if (over) {
        /* сначала снять признак: у окна, которое уже «поверх всех», повторная установка может ничего не изменить */
        SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        if (GetForegroundWindow() != w) SetForegroundWindow(w);     /* оболочка проверяет, активно ли окно навигатора */
    }
    else if (topmost) SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    topmost = over;
    inside = 0;
}

static void nav_guard(int ms)
{
    DWORD t = GetTickCount() + ms;
    if (!shell_alive()) return;
    if (!guard_on || (int)(t - guard_till) > 0) guard_till = t;
    guard_on = 1; SetTimer(nwnd, NAV_TIMER, 200, 0);
}
static void nav_guard_tick(void)
{
    RECT r; POINT p; HWND o; WCHAR c[64];
    if (!guard_on) return;
    if (mini || nav_alive() || (int)(GetTickCount() - guard_till) >= 0) { guard_on = 0; return; }
    if (vh_wnd() && !IsWindowVisible(nwnd)) { mini = 1; guard_on = 0; return; }     /* MUTE дважды: VestaHome убрала все окна */
    GetWindowRect(nwnd, &r); p.x = r.left + (r.right - r.left) / 3; p.y = (r.top + r.bottom) / 2;   /* середина списка */
    o = WindowFromPoint(p);
    if (o == nwnd) return;
    if (o && pid_of(o) == pid_of(FindWindowW(L"HHTaskBar", 0))) return;     /* пользователь открыл что-то в Windows */
    c[0] = 0;
    if (o) GetClassNameW(o, c, 64);
    if (!wcmp(c, L"SipWndClass")) return;       /* системная клавиатура - так и надо */
    if (nraise++ < 25) logw(L"окно перекрыто (%s) - поднимаю, раз %d", c, nraise);
    nav_front(nwnd);
}

int nav_begin(int autorun, int back)
{
    HWND o;
    /* до создания окна - ничего долгого: СитиГид ищет его один раз, через 2 с после запуска */
    born = GetTickCount(); autom = autorun;
    was = nav_alive();
    if (back && was) { logw(L"пока обновлялись, открыли навигатор - не мешаю"); return 1; }
    if (back) was = 1;
    logw(L"навигатор: %s", back ? L"закрыт до обновления" : was ? L"работает (запуск из его меню)" : L"не запущен");
    o = autorun ? 0 : FindWindowW(UPD_CLASS, 0);
    if (o && SendMessageW(o, WM_NAVAGAIN, was, 0) == NAV_MAGIC) { logw(L"загрузчик уже работает - передано ему"); return 1; }
    return 0;
}
int nav_was(void) { return was; }
int nav_hold(void) { return was && shell_alive(); }

static void nav_wait(void) { waiting = 1; ticks = regs = tries = 0; SetTimer(nwnd, NAV_TIMER, 200, 0); }

/* Как сворачивается сам СитиГид: "$PNB" - и оболочка выходит вперёд, показывая своё меню.
   Вернуться можно её кнопкой навигации (она пришлёт WM_ACTIVATE) - для этого оболочка должна
   уже знать наше окно; если ещё не знает, сначала представимся (nav_tick). */
static void nav_pnb(void)
{
    if (hmi_send("PNB", "")) return;
    pnb = 0; pnb_at = GetTickCount();
    logw(L"свёрнуто: управление у оболочки");
}
void nav_minimize(HWND w)
{
    mini = 1; log_windows(L"перед сворачиванием");
    if (!hmi_screen()) { logw(L"свёрнуто"); ShowWindow(w, SW_MINIMIZE); return; }
    if (!hmi_alive()) {                     /* VestaHome: прячемся, вернёт повторный запуск */
        HWND v = vh_wnd();
        topmost = 0; ShowWindow(w, SW_HIDE);
        if (v) SetForegroundWindow(v);
        logw(L"свёрнуто: на экране VestaHome"); return;
    }
    pnb = 1; pnb_at = GetTickCount();
    SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); topmost = 0;
    if (regs) nav_pnb();
    if (pnb) { if (tries >= 40) tries = 0; SetTimer(nwnd, NAV_TIMER, 200, 0); }
}

void nav_attach(HWND w)
{
    nwnd = w;
    if (was) logw(L"окно создано через %d мс после запуска", (int)(GetTickCount() - born));
    if (was) nav_wait();
    else nav_front(w);
}

static void nav_tick(void)
{
    if (cam_on()) return;
    ticks++;
    if (!waiting) nav_guard_tick();
    if (waiting) {
        int gone = !nav_alive();
        if (!gone && ticks == 15) log_windows(L"СитиГид ещё не закрылся");
        if (!gone && ticks == 20 && !autom && shell_alive()) {
            /* не заметил нас - просим сами тем же сообщением, которым он закрывает себя */
            logw(L"навигатор не закрылся сам - прошу его закрыться");
            PostMessageW(FindWindowW(NAV_CLASS, 0), WM_CLOSE, 0, 0);
        }
        if (!gone && ticks != 75) return;               /* 15 с не закрывается - показываемся как есть */
        ShowWindow(nwnd, mini ? SW_SHOWNORMAL : SW_SHOW); nav_front(nwnd); SetForegroundWindow(nwnd); UpdateWindow(nwnd);
        if (!gone) { logw(L"навигатор не закрылся за 15 с"); return; }
        logw(L"навигатор закрылся через %d мс, окно показано%s", ticks * 200, topmost ? L" поверх оболочки" : L"");
        waiting = 0; ticks = 0;
        app_lang();
        SetWindowTextW(nwnd, NAV_TITLE);
        log_windows(L"после показа");
        if (!shell_alive()) KillTimer(nwnd, NAV_TIMER);
        else nav_guard(hmi_alive() ? 9000 : 20000);     /* VestaHome выходит вперёд, когда завершится процесс СитиГида, а не окно */
        return;
    }
    if (!regs && !hmi_alive()) { if (!guard_on) KillTimer(nwnd, NAV_TIMER); return; }      /* VestaHome: представляться некому */
    /* СитиГид уже передал оболочке наше окно, но "$PNF" и "$PNH" идут подряд и могут быть разобраны
       в обратном порядке - повторяем "$PNH" сами, когда он освободит порт (через ~2-3 с) */
    if ((regs >= 2 && !pnb) || tries >= 40 || nav_alive()) { if (!guard_on) KillTimer(nwnd, NAV_TIMER); return; }
    if (ticks % 3) return;
    {
        char num[16];
        afmt(num, sizeof num, "%d", (int)(intptr_t)nwnd);
        if (hmi_send("PNH", num) == 0) {
            if (!regs++) { logw(L"оболочке передано окно загрузчика %d (попытка %d)", (int)(intptr_t)nwnd, tries + 1); if (!mini) { nav_front(nwnd); nav_guard(4000); } }
            else if (pnb) nav_pnb();
        } else if (++tries == 40) logw(L"не удалось связаться с оболочкой (ошибка %d)", WSAGetLastError());
    }
}

int nav_msg(HWND w, UINT m, WPARAM wp, LPARAM lp, LRESULT *res)
{
    (void)lp;
    *res = 0;
    if (m == WM_TIMER && wp == NAV_TIMER) { nav_tick(); return 1; }
    if (m == WM_NAVAGAIN) {
        if (wp) { was = 1; SetWindowTextW(w, UPD_TITLE); nav_wait(); logw(L"навигатор снова вызвал загрузчик"); }
        else { ShowWindow(w, mini ? SW_SHOWNORMAL : SW_SHOW); nav_front(w); SetForegroundWindow(w); }
        *res = NAV_MAGIC;
        return 1;
    }
    if (m == WM_ACTIVATE && w == nwnd && !waiting) {
        if (nlog < 60) { nlog++; logw(L"окно %s (%x)", (wp & 0xFFFF) ? L"активно" : L"неактивно", (unsigned)wp); }
        /* пряча окно, оболочка сама может его на миг активировать - это не просьба вернуться */
        if (mini && ((wp >> 16) & 0xFFFF || pnb || (topmost == 0 && hmi_screen() && GetTickCount() - pnb_at < 700))) return 0;
        if (wp & 0xFFFF) {
            int back = mini;
            if (back) ShowWindow(w, SW_SHOWNORMAL);
            nav_front(w);
            if (nlog < 12) log_windows(L"после возврата");
            if (back || !guard_on) nav_guard(2500);
        }
        else if (topmost && !hmi_screen()) { topmost = 0; SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
    }
    return 0;
}

/* VestaHome поднимает только то, что запустила сама. СитиГид запустили мы - нам его и выводить. */
static void nav_raise(DWORD pid)
{
    DWORD t0 = GetTickCount(), seen = 0; int k, n = 0; HWND h, a; POINT p; RECT r; WCHAR c[32];
    while (GetTickCount() - t0 < 30000 && (!seen || GetTickCount() - seen < 4000)) {
        Sleep(200);
        if (cam_on() || !(a = vh_wnd()) || !GetWindowRect(a, &r)) continue;
        h = FindWindowW(NAV_CLASS, 0);
        if (h && IsWindowVisible(h)) { if (!seen) seen = GetTickCount(); }
        else for (k = 0, h = z_top(); h && k < 400; h = GetWindow(h, GW_HWNDNEXT), k++) if (IsWindowVisible(h) && pid_of(h) == pid) break;     /* заставка */
        if (!h || !IsWindowVisible(h)) continue;
        p.x = (r.left + r.right) / 2; p.y = (r.top + r.bottom) / 2; a = WindowFromPoint(p); c[0] = 0;
        if (a) GetClassNameW(a, c, 32);
        if (wcmp(c, VH_CLASS)) continue;
        SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); SetForegroundWindow(h); n++;
    }
    logw(seen ? L"СитиГид выведен поверх VestaHome (поднимали %d)" : L"окно СитиГида не появилось (поднимали %d)", n);
}

void nav_end(const WCHAR *navpath, const WCHAR *mapsdir, int restart)
{
    WCHAR p[MAX_PATH]; PROCESS_INFORMATION pi; int i;
#ifdef CGCE
    void *si = 0;                                       /* WinCE допускает NULL, настольная Windows - нет */
#else
    STARTUPINFOW sb, *si = &sb; memset(&sb, 0, sizeof sb); sb.cb = sizeof sb;
#endif
    if (!was && !regs) return;
    if (nav_alive()) { logw(L"навигатор уже работает - не перезапускаю"); return; }   /* и роль навигатора теперь у него */
    if (hmi_alive()) {
        for (i = 0; i < 15 && hmi_send("PNF", ""); i++) Sleep(200);
        logw(i < 15 ? L"оболочке сообщено о закрытии" : L"оболочка не узнала о закрытии: порт занят");
        Sleep(300);                                     /* чтобы не смешалось с "$PNH" нового навигатора */
    }
    if (!restart || !was) return;
    p[0] = 0;
    if (navpath[0] && file_exists(navpath)) wcpy(p, navpath);
    if (!p[0] && mapsdir[0]) { wcpy(p, mapsdir); path_dir(p); wcat(p, L"\\CityGuideCE.exe"); if (!file_exists(p)) p[0] = 0; }
    if (!p[0]) { path_join(p, g_exedir, L"CityGuideCE.exe"); if (!file_exists(p)) p[0] = 0; }
    if (!p[0]) { wcpy(p, L"\\SDMMC\\CityGuide\\CityGuideCE.exe"); if (!file_exists(p)) p[0] = 0; }
    if (!p[0]) { logw(L"CityGuideCE.exe не найден - не перезапускаю (navigator= в ini)"); return; }
    memset(&pi, 0, sizeof pi);
    if (CreateProcessW(p, 0, 0, 0, FALSE, 0, 0, 0, si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); logw(L"запущен навигатор %s", p); if (vh_wnd() && !hmi_alive()) nav_raise(pi.dwProcessId); }
    else logw(L"не удалось запустить %s (ошибка %u)", p, (unsigned)GetLastError());
}
