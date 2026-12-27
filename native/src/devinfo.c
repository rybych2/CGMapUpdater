/* Сведения об устройстве для окна «i»: что известно системе о железе, без сторонних программ.
   Источники: GetSystemInfo, KernelIoControl(IOCTL_PROCESSOR_INFORMATION), GlobalMemoryStatus,
   GetStoreInformation, SystemParametersInfo (OEM/платформа), GetSystemPowerStatusEx2,
   реестр (HKLM\Ident, HKLM\Drivers\Active, GPS Intermediate Driver), корневые папки накопителей.
   Функции, которых может не быть в конкретной сборке CE, берутся через GetProcAddressW. */
#include "devinfo.h"

#ifdef CGCE
#define DI_KEYREAD 0
typedef DWORD (*PFN_IDLE)(void);
typedef BOOL (*PFN_KIOCTL)(DWORD, void *, DWORD, void *, DWORD, DWORD *);
typedef BOOL (*PFN_STORE)(STORE_INFORMATION *);
typedef DWORD (*PFN_POWER)(SYSTEM_POWER_STATUS_EX2 *, DWORD, BOOL);
static void *ce_fn(const WCHAR *name)
{
    HINSTANCE m = GetModuleHandleW(L"coredll.dll");
    return m ? GetProcAddressW(m, name) : 0;
}
#else
#define DI_KEYREAD KEY_READ
#endif

static void put(DiLine *o, int *n, int max, int head, const WCHAR *k, const WCHAR *fmt, ...)
{
    va_list ap; DiLine *l;
    if (*n >= max) return;
    l = &o[(*n)++]; l->head = head;
    wfmt(l->k, 40, L"%s", k);
    l->v[0] = 0;
    if (fmt) { va_start(ap, fmt); wvfmt(l->v, 160, fmt, ap); va_end(ap); }
}
#define HEAD(t) put(o, &n, max, 1, t, 0)
#define LINE(k, ...) put(o, &n, max, 0, k, __VA_ARGS__)

/* размер: «123 МБ» или «7,4 ГБ» */
static void sz_str(WCHAR *d, int max, unsigned long long b)
{
    unsigned mb = (unsigned)(b >> 20);
    if (mb >= 1024) { unsigned t = (unsigned)((b * 10 + (1ull << 29)) >> 30); wfmt(d, max, T(L"%u,%u ГБ", L"%u.%u GB", L"%u,%u GB"), t / 10, t % 10); }
    else if (b >= 1048576) wfmt(d, max, T(L"%u МБ", L"%u MB", L"%u MB"), mb);
    else wfmt(d, max, T(L"%u КБ", L"%u KB", L"%u KB"), (unsigned)((b + 1023) >> 10));
}

/* значение реестра строкой: REG_SZ, первая строка REG_MULTI_SZ, REG_DWORD числом */
static int reg_str(HKEY root, const WCHAR *path, const WCHAR *name, WCHAR *out, int max)
{
    HKEY k; DWORD type = 0, sz; BYTE buf[520]; int ok = 0;
    out[0] = 0;
    if (RegOpenKeyExW(root, path, 0, DI_KEYREAD, &k) != 0) return 0;
    sz = sizeof buf - 4;
    if (RegQueryValueExW(k, name, 0, &type, buf, &sz) == 0) {
        buf[sz] = 0; buf[sz + 1] = 0;
        if (type == REG_SZ || type == REG_MULTI_SZ || type == 2 /*REG_EXPAND_SZ*/) { wfmt(out, max, L"%s", (WCHAR *)buf); ok = out[0] != 0; }
        else if (type == REG_DWORD && sz >= 4) { DWORD v; memcpy(&v, buf, 4); wfmt(out, max, L"%u", (unsigned)v); ok = 1; }
    }
    RegCloseKey(k);
    return ok;
}

static void trim(WCHAR *s)
{
    int n = wlen(s), i = 0;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    while (s[i] == ' ' || s[i] == '\t') i++;
    if (i) wcpy(s, s + i);
}

static const WCHAR *arch_name(unsigned a)
{
    switch (a) { case 0: return L"x86"; case 1: return L"MIPS"; case 4: return L"SuperH"; case 5: return L"ARM"; case 9: return L"x64"; case 12: return L"ARM64"; }
    return L"?";
}
static const WCHAR *ptype_name(unsigned t)
{
    switch (t) {
    case 1824: return L"ARM720"; case 2080: return L"ARM820"; case 2336: return L"ARM920";
    case 2577: return L"StrongARM/ARM"; case 70001: return L"ARM7TDMI";
    case 4000: return L"MIPS R4000"; case 10003: return L"SH3"; case 10004: return L"SH4";
    case 386: return L"i386"; case 486: return L"i486"; case 586: return L"Pentium"; case 8664: return L"x64";
    }
    return L"";
}

static void cpu_section(DiLine *o, int *pn, int max)
{
    int n = *pn; SYSTEM_INFO si; WCHAR t[160];
#ifdef CGCE
    PFN_KIOCTL kio = (PFN_KIOCTL)ce_fn(L"KernelIoControl");
    PROCESSOR_INFO pi; DWORD ret = 0;
#endif
    HEAD(T(L"Процессор", L"Processor", L"Prozessor"));
#ifdef CGCE
    memset(&pi, 0, sizeof pi);
    if (kio && kio(IOCTL_PROCESSOR_INFORMATION, 0, 0, &pi, sizeof pi, &ret)) {
        pi.szProcessorName[39] = pi.szProcessCore[39] = pi.szVendor[99] = pi.szCatalogNumber[99] = 0;
        trim(pi.szProcessorName); trim(pi.szProcessCore); trim(pi.szVendor); trim(pi.szCatalogNumber);
        if (pi.szProcessorName[0]) LINE(T(L"Модель", L"Model", L"Modell"), T(L"%s, ревизия %u", L"%s, revision %u", L"%s, Revision %u"), pi.szProcessorName, (unsigned)pi.wProcessorRevision);
        if (pi.szVendor[0]) LINE(T(L"Производитель", L"Manufacturer", L"Hersteller"), L"%s", pi.szVendor);
        if (pi.szProcessCore[0]) LINE(T(L"Ядро", L"Core", L"Kern"), T(L"%s, ревизия %u", L"%s, revision %u", L"%s, Revision %u"), pi.szProcessCore, (unsigned)pi.wCoreRevision);
        if (pi.szCatalogNumber[0]) LINE(T(L"Каталожный №", L"Catalogue no.", L"Katalognummer"), L"%s", pi.szCatalogNumber);
        if (pi.dwClockSpeed) {
            unsigned mhz = pi.dwClockSpeed > 100000 ? (unsigned)((pi.dwClockSpeed + 500000) / 1000000) : (unsigned)pi.dwClockSpeed;   /* бывает в Гц, бывает в МГц */
            LINE(T(L"Частота", L"Clock", L"Takt"), T(L"%u МГц (по данным прошивки)", L"%u MHz (reported by firmware)", L"%u MHz (laut Firmware)"), mhz);
        }
        t[0] = 0;
        if (pi.dwInstructionSet & 4) wcat(t, L"Thumb  ");
        if (pi.dwInstructionSet & 2) wcat(t, L"DSP  ");
        if (pi.dwInstructionSet & 1) wcat(t, L"FPU  ");
        if (t[0]) LINE(T(L"Расширения", L"Extensions", L"Erweiterungen"), L"%s", t);
    } else LINE(T(L"Модель", L"Model", L"Modell"), kio ? T(L"прошивка не сообщает (IOCTL_PROCESSOR_INFORMATION)", L"not reported by firmware (IOCTL_PROCESSOR_INFORMATION)", L"von der Firmware nicht gemeldet (IOCTL_PROCESSOR_INFORMATION)") : T(L"нет KernelIoControl", L"no KernelIoControl", L"kein KernelIoControl"));
#else
    if (reg_str(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", t, 160)) { trim(t); LINE(T(L"Модель", L"Model", L"Modell"), L"%s", t); }
    if (reg_str(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", t, 160)) LINE(T(L"Частота", L"Clock", L"Takt"), T(L"%s МГц", L"%s MHz", L"%s MHz"), t);
#endif
    memset(&si, 0, sizeof si);
    GetSystemInfo(&si);
    {
        const WCHAR *pn2 = ptype_name((unsigned)si.dwProcessorType);
        LINE(T(L"Архитектура", L"Architecture", L"Architektur"), T(L"%s, тип %u%s%s%s, уровень %u, ревизия %u", L"%s, type %u%s%s%s, level %u, revision %u", L"%s, Typ %u%s%s%s, Stufe %u, Revision %u"), arch_name(si.wProcessorArchitecture), (unsigned)si.dwProcessorType,
             pn2[0] ? L" (" : L"", pn2, pn2[0] ? L")" : L"", (unsigned)si.wProcessorLevel, (unsigned)si.wProcessorRevision);
    }
    LINE(T(L"Ядер", L"Cores", L"Kerne"), T(L"%u, страница памяти %u КБ", L"%u, memory page %u KB", L"%u, Speicherseite %u KB"), (unsigned)si.dwNumberOfProcessors, (unsigned)(si.dwPageSize / 1024));
    *pn = n;
}

static void disk_line(DiLine *o, int *pn, int max, const WCHAR *name, const WCHAR *path)
{
    int n = *pn; ULARGE_INTEGER a, t, f; WCHAR s1[24], s2[24];
    if (GetDiskFreeSpaceExW(path, &a, &t, &f) && t.QuadPart) {
        sz_str(s1, 24, t.QuadPart); sz_str(s2, 24, a.QuadPart);
        LINE(name, T(L"всего %s, свободно %s", L"total %s, free %s", L"gesamt %s, frei %s"), s1, s2);
    }
    *pn = n;
}

static void storage_section(DiLine *o, int *pn, int max)
{
    int n = *pn;
    HEAD(T(L"Накопители", L"Storage", L"Laufwerke"));
#ifdef CGCE
    {
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(L"\\*", &fd); WCHAR p[MAX_PATH];
        disk_line(o, &n, max, T(L"\\ (системный)", L"\\ (system)", L"\\ (System)"), L"\\");
        if (h != INVALID_HANDLE_VALUE) {
            do {
                /* в WinCE подключённые тома (SD, флеш, USB) - корневые папки с атрибутом TEMPORARY */
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY)) {
                    wfmt(p, MAX_PATH, L"\\%s", fd.cFileName);
                    disk_line(o, &n, max, p, p);
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
#else
    {
        DWORD m = GetLogicalDrives(); int i; WCHAR p[4] = L"C:\\";
        for (i = 2; i < 26; i++) if (m & (1u << i)) { p[0] = (WCHAR)('A' + i); if (GetDriveTypeW(p) == DRIVE_FIXED) disk_line(o, &n, max, p, p); }
    }
#endif
    *pn = n;
}

/* загруженные драйверы: HKLM\Drivers\Active\NN -> Name (COM1:, DSK1: ...) и Key (ветка драйвера с Dll) */
static void drivers_section(DiLine *o, int *pn, int max)
{
    int n = *pn, i, cnt = 0; HKEY k; WCHAR sub[64], path[200], name[40], key[160], dll[80], pfx[40]; DWORD sl;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Drivers\\Active", 0, DI_KEYREAD, &k) != 0) { *pn = n; return; }
    HEAD(T(L"Драйверы (HKLM\\Drivers\\Active)", L"Drivers (HKLM\\Drivers\\Active)", L"Treiber (HKLM\\Drivers\\Active)"));
    for (i = 0; i < 200 && n < max - 2; i++) {
        sl = 64;
        if (RegEnumKeyExW(k, (DWORD)i, sub, &sl, 0, 0, 0, 0) != 0) break;
        wfmt(path, 200, L"Drivers\\Active\\%s", sub);
        if (!reg_str(HKEY_LOCAL_MACHINE, path, L"Name", name, 40)) wcpy(name, L"—");
        if (!reg_str(HKEY_LOCAL_MACHINE, path, L"Key", key, 160)) key[0] = 0;
        dll[0] = 0;
        if (key[0]) reg_str(HKEY_LOCAL_MACHINE, key, L"Dll", dll, 80);
        if (!dll[0]) reg_str(HKEY_LOCAL_MACHINE, path, L"Dll", dll, 80);
        pfx[0] = 0;
        if (key[0]) reg_str(HKEY_LOCAL_MACHINE, key, L"FriendlyName", pfx, 40);
        if (pfx[0]) LINE(name, L"%s   %s   (%s)", dll[0] ? dll : L"?", pfx, key[0] ? path_name(key) : L"");
        else LINE(name, L"%s   (%s)", dll[0] ? dll : L"?", key[0] ? path_name(key) : L"");
        cnt++;
    }
    RegCloseKey(k);
    if (!cnt) LINE(L"", T(L"нет сведений", L"no information", L"keine Angaben"));
    *pn = n;
}

static void gps_section(DiLine *o, int *pn, int max)
{
    int n = *pn, any = 0; WCHAR cur[64], p[200], t[80];
    const WCHAR *base = L"System\\CurrentControlSet\\GPS Intermediate Driver";
    wfmt(p, 200, L"%s\\Drivers", base);
    if (reg_str(HKEY_LOCAL_MACHINE, p, L"CurrentDriver", cur, 64)) {
        HEAD(L"GPS (GPS Intermediate Driver)"); any = 1;
        LINE(T(L"Драйвер", L"Driver", L"Treiber"), L"%s", cur);
        wfmt(p, 200, L"%s\\Drivers\\%s", base, cur);
        if (reg_str(HKEY_LOCAL_MACHINE, p, L"CommPort", t, 80)) LINE(T(L"Порт приёмника", L"Receiver port", L"Empfänger-Port"), L"%s", t);
        if (reg_str(HKEY_LOCAL_MACHINE, p, L"BaudRate", t, 80)) LINE(T(L"Скорость", L"Baud rate", L"Baudrate"), L"%s", t);
    }
    wfmt(p, 200, L"%s\\Multiplexer", base);
    if (reg_str(HKEY_LOCAL_MACHINE, p, L"DriverInterface", t, 80)) {
        if (!any) { HEAD(L"GPS (GPS Intermediate Driver)"); any = 1; }
        LINE(T(L"Порт для программ", L"Port for programs", L"Port für Programme"), L"%s", t);
    }
    *pn = n;
}

int devinfo_collect(DiLine *o, int max, HDC dc)
{
    int n = 0; WCHAR t[160], t2[160];
    MEMORYSTATUS ms; OSVERSIONINFOW ov;

    HEAD(T(L"Устройство", L"Device", L"Gerät"));
#ifdef CGCE
    memset(t, 0, sizeof t);
    if (SystemParametersInfoW(258 /*SPI_GETOEMINFO*/, 128, t, 0) && t[0]) { trim(t); LINE(T(L"Изготовитель (OEM)", L"Manufacturer (OEM)", L"Hersteller (OEM)"), L"%s", t); }
    memset(t, 0, sizeof t);
    if (SystemParametersInfoW(257 /*SPI_GETPLATFORMTYPE*/, 128, t, 0) && t[0]) { trim(t); LINE(T(L"Платформа", L"Platform", L"Plattform"), L"%s", t); }
#endif
    if (reg_str(HKEY_LOCAL_MACHINE, L"Ident", L"Name", t, 160)) {
        if (reg_str(HKEY_LOCAL_MACHINE, L"Ident", L"Desc", t2, 160) && wcmp(t, t2)) LINE(T(L"Имя устройства", L"Device name", L"Gerätename"), L"%s  (%s)", t, t2);
        else LINE(T(L"Имя устройства", L"Device name", L"Gerätename"), L"%s", t);
    }
    if (reg_str(HKEY_LOCAL_MACHINE, L"Platform", L"Name", t, 160)) LINE(T(L"Ветка Platform", L"Platform key", L"Zweig Platform"), L"%s", t);
    memset(&ov, 0, sizeof ov); ov.dwOSVersionInfoSize = sizeof ov;
#ifndef CGCE
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    if (GetVersionExW(&ov)) {
        ov.szCSDVersion[127] = 0;
        LINE(T(L"Система", L"System", L"System"), T(L"%s %u.%u, сборка %u%s%s", L"%s %u.%u, build %u%s%s", L"%s %u.%u, Build %u%s%s"),
#ifdef CGCE
             L"Windows CE",
#else
             T(L"Windows (ПК, проверка)", L"Windows (PC, test)", L"Windows (PC, Test)"),
#endif
             (unsigned)ov.dwMajorVersion, (unsigned)ov.dwMinorVersion, (unsigned)ov.dwBuildNumber, ov.szCSDVersion[0] ? L", " : L"", ov.szCSDVersion);
    }
#ifndef CGCE
#pragma GCC diagnostic pop
#endif
    {
        int W = GetSystemMetrics(SM_CXSCREEN), H = GetSystemMetrics(SM_CYSCREEN), bpp = dc ? GetDeviceCaps(dc, BITSPIXEL) : 0;
        if (bpp) LINE(T(L"Экран", L"Screen", L"Bildschirm"), T(L"%d × %d, %d бит на точку", L"%d × %d, %d bits per pixel", L"%d × %d, %d Bit pro Pixel"), W, H, bpp);
        else LINE(T(L"Экран", L"Screen", L"Bildschirm"), L"%d × %d", W, H);
    }

    cpu_section(o, &n, max);

    HEAD(T(L"Память", L"Memory", L"Speicher"));
    memset(&ms, 0, sizeof ms); ms.dwLength = sizeof ms;
    GlobalMemoryStatus(&ms);
    sz_str(t, 40, ms.dwTotalPhys);
    LINE(T(L"ОЗУ для программ", L"RAM for programs", L"RAM für Programme"), L"%s", t);
#ifdef CGCE
    {
        PFN_STORE gs = (PFN_STORE)ce_fn(L"GetStoreInformation"); STORE_INFORMATION st;
        if (gs && gs(&st) && st.dwStoreSize) { sz_str(t, 40, st.dwStoreSize); sz_str(t2, 40, st.dwFreeSize); LINE(T(L"Хранилище объектов", L"Object store", L"Objektspeicher"), T(L"%s (RAM-диск и реестр), свободно %s", L"%s (RAM disk and registry), free %s", L"%s (RAM-Disk und Registry), frei %s"), t, t2); }
    }
#endif
    sz_str(t, 40, ms.dwTotalVirtual);
    LINE(T(L"Вирт. память", L"Virtual memory", L"Virt. Speicher"), T(L"%s на процесс", L"%s per process", L"%s pro Prozess"), t);

    HEAD(T(L"Питание", L"Power", L"Stromversorgung"));
#ifdef CGCE
    {
        PFN_POWER gp = (PFN_POWER)ce_fn(L"GetSystemPowerStatusEx2"); SYSTEM_POWER_STATUS_EX2 ps;
        memset(&ps, 0, sizeof ps);
        if (gp && gp(&ps, sizeof ps, TRUE)) {
            LINE(T(L"Источник", L"Source", L"Quelle"), L"%s", ps.ACLineStatus == 1 ? T(L"внешнее питание", L"external power", L"externe Versorgung") : ps.ACLineStatus == 0 ? T(L"батарея", L"battery", L"Batterie") : T(L"не сообщается", L"not reported", L"nicht gemeldet"));
            if (ps.BatteryFlag == 128) LINE(T(L"Батарея", L"Battery", L"Batterie"), T(L"нет", L"none", L"keine"));
            else if (ps.BatteryLifePercent <= 100) LINE(T(L"Батарея", L"Battery", L"Batterie"), L"%u %%", (unsigned)ps.BatteryLifePercent);
            if (ps.BatteryVoltage && ps.BatteryVoltage < 100000) LINE(T(L"Напряжение", L"Voltage", L"Spannung"), T(L"%u,%u%u В", L"%u.%u%u V", L"%u,%u%u V"), (unsigned)(ps.BatteryVoltage / 1000), (unsigned)(ps.BatteryVoltage / 100 % 10), (unsigned)(ps.BatteryVoltage / 10 % 10));
            if (ps.BatteryTemperature && ps.BatteryTemperature < 2000) LINE(T(L"Температура батареи", L"Battery temperature", L"Batterietemperatur"), T(L"%u,%u °C", L"%u.%u °C", L"%u,%u °C"), (unsigned)(ps.BatteryTemperature / 10), (unsigned)(ps.BatteryTemperature % 10));
        } else LINE(T(L"Источник", L"Source", L"Quelle"), T(L"не сообщается", L"not reported", L"nicht gemeldet"));
    }
#else
    {
        SYSTEM_POWER_STATUS ps;
        if (GetSystemPowerStatus(&ps)) {
            LINE(T(L"Источник", L"Source", L"Quelle"), L"%s", ps.ACLineStatus == 1 ? T(L"внешнее питание", L"external power", L"externe Versorgung") : ps.ACLineStatus == 0 ? T(L"батарея", L"battery", L"Batterie") : T(L"не сообщается", L"not reported", L"nicht gemeldet"));
            if (ps.BatteryFlag == 128) LINE(T(L"Батарея", L"Battery", L"Batterie"), T(L"нет", L"none", L"keine")); else if (ps.BatteryLifePercent <= 100) LINE(T(L"Батарея", L"Battery", L"Batterie"), L"%u %%", (unsigned)ps.BatteryLifePercent);
        }
    }
#endif

    storage_section(o, &n, max);
    gps_section(o, &n, max);
    drivers_section(o, &n, max);
    return n;
}

/* ---------------------------------------------------------------- текущие значения */
static DWORD prev_tick, prev_idle; static int prev_ok;
#ifndef CGCE
static unsigned long long prev_busy, prev_all;
static unsigned long long ft64(FILETIME f) { return ((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime; }
#endif

void devinfo_live(DiLive *l)
{
    MEMORYSTATUS ms; DWORD now = GetTickCount();
    memset(l, 0, sizeof *l); l->cpu = -1;
    memset(&ms, 0, sizeof ms); ms.dwLength = sizeof ms;
    GlobalMemoryStatus(&ms);
    l->ram_total_kb = (DWORD)(ms.dwTotalPhys >> 10); l->ram_free_kb = (DWORD)(ms.dwAvailPhys >> 10); l->ram_load = ms.dwMemoryLoad;
    l->uptime_s = now / 1000;
#ifdef CGCE
    {
        PFN_IDLE gi = (PFN_IDLE)ce_fn(L"GetIdleTime"); PFN_STORE gs = (PFN_STORE)ce_fn(L"GetStoreInformation"); STORE_INFORMATION st;
        DWORD idle = gi ? gi() : 0xFFFFFFFFu;
        if (idle != 0xFFFFFFFFu) {
            /* GetIdleTime - сколько мс процессор простаивал с запуска; загрузка = 1 - простой/прошедшее время */
            if (prev_ok && now - prev_tick >= 200) {
                DWORD dt = now - prev_tick, di = idle - prev_idle;
                if (di > dt) di = dt;
                l->cpu = (int)(100 - di * 100 / dt);
            }
            prev_tick = now; prev_idle = idle; prev_ok = 1;
        }
        if (gs && gs(&st)) { l->store_total_kb = st.dwStoreSize >> 10; l->store_free_kb = st.dwFreeSize >> 10; }
    }
#else
    {
        FILETIME fi, fk, fu;
        if (GetSystemTimes(&fi, &fk, &fu)) {
            unsigned long long all = ft64(fk) + ft64(fu), busy = all - ft64(fi);   /* время ядра включает простой */
            if (prev_ok && all > prev_all) l->cpu = (int)((busy - prev_busy) * 100 / (all - prev_all));
            prev_all = all; prev_busy = busy; prev_ok = 1;
        }
        (void)prev_tick; (void)prev_idle;
    }
#endif
}

void devinfo_live_text(const DiLive *l, WCHAR k[4][40], WCHAR v[4][160])
{
    DWORD used = l->ram_total_kb - l->ram_free_kb, s = l->uptime_s;
    wcpy(k[0], T(L"Загрузка CPU", L"CPU load", L"CPU-Last"));
    if (l->cpu >= 0) wfmt(v[0], 160, L"%d %%", l->cpu); else wcpy(v[0], L"…");
    wcpy(k[1], T(L"ОЗУ", L"RAM", L"RAM"));
    wfmt(v[1], 160, T(L"занято %u из %u МБ (%u %%)", L"%u of %u MB used (%u %%)", L"%u von %u MB belegt (%u %%)"), (unsigned)(used >> 10), (unsigned)(l->ram_total_kb >> 10),
         (unsigned)(l->ram_total_kb >= 1024 ? (used >> 10) * 100 / (l->ram_total_kb >> 10) : 0));
    wcpy(k[2], T(L"Хранилище", L"Object store", L"Objektspeicher"));
    if (l->store_total_kb) wfmt(v[2], 160, T(L"свободно %u из %u МБ", L"%u of %u MB free", L"%u von %u MB frei"), (unsigned)(l->store_free_kb >> 10), (unsigned)(l->store_total_kb >> 10));
    else wcpy(v[2], L"—");
    wcpy(k[3], T(L"Время работы", L"Uptime", L"Laufzeit"));
    if (s >= 86400) wfmt(v[3], 160, T(L"%u д %u ч %u мин", L"%u d %u h %u min", L"%u T %u Std %u Min"), (unsigned)(s / 86400), (unsigned)(s / 3600 % 24), (unsigned)(s / 60 % 60));
    else wfmt(v[3], 160, T(L"%u ч %u%u мин", L"%u h %u%u min", L"%u Std %u%u Min"), (unsigned)(s / 3600), (unsigned)(s / 600 % 6), (unsigned)(s / 60 % 10));
}

/* в файл (UTF-16 с BOM: UTF-8 на магнитоле не читается) */
int devinfo_save(const DiLine *l, int n, const DiLive *live, const WCHAR *path)
{
    HANDLE h; DWORD wr; int i; WCHAR w[420], lk[4][40], lv[4][160]; SYSTEMTIME t;
    h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return -1;
    WriteFile(h, "\xFF\xFE", 2, &wr, 0);
    GetLocalTime(&t);
    wfmt(w, 420, T(L"Сведения об устройстве (CGMapUpdater), %u.%u%u.%u %u:%u%u\r\n", L"Device information (CGMapUpdater), %u.%u%u.%u %u:%u%u\r\n", L"Geräteinformationen (CGMapUpdater), %u.%u%u.%u %u:%u%u\r\n"), t.wDay, t.wMonth / 10, t.wMonth % 10, t.wYear, t.wHour, t.wMinute / 10, t.wMinute % 10);
    WriteFile(h, w, (DWORD)wlen(w) * 2, &wr, 0);
    if (live) {
        devinfo_live_text(live, lk, lv);
        wcpy(w, T(L"\r\n== Сейчас ==\r\n", L"\r\n== Now ==\r\n", L"\r\n== Aktuell ==\r\n")); WriteFile(h, w, (DWORD)wlen(w) * 2, &wr, 0);
        for (i = 0; i < 4; i++) { wfmt(w, 420, L"%s: %s\r\n", lk[i], lv[i]); WriteFile(h, w, (DWORD)wlen(w) * 2, &wr, 0); }
    }
    for (i = 0; i < n; i++) {
        if (l[i].head) wfmt(w, 420, L"\r\n== %s ==\r\n", l[i].k);
        else if (l[i].k[0]) wfmt(w, 420, L"%s: %s\r\n", l[i].k, l[i].v);
        else wfmt(w, 420, L"%s\r\n", l[i].v);
        WriteFile(h, w, (DWORD)wlen(w) * 2, &wr, 0);
    }
    CloseHandle(h);
    return 0;
}
