/* Объявления Windows CE API для сборки clang (armv4t, ELF) -> PE.
   Только то, что использует программа. Раскладка структур - как в WinCE 6.
   Функции импортируются по имени из COREDLL.dll и WS2.dll (см. imports.txt). */
#ifndef CG_CE_H
#define CG_CE_H
#include <stddef.h>
#include <stdint.h>

#define WINAPI
#define CALLBACK
typedef unsigned short WCHAR;
typedef WCHAR *LPWSTR;
typedef const WCHAR *LPCWSTR;
typedef unsigned long DWORD;
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef int BOOL;
typedef unsigned int UINT;
typedef long LONG;
typedef void *HANDLE, *HWND, *HDC, *HFONT, *HBRUSH, *HPEN, *HBITMAP, *HGDIOBJ, *HINSTANCE, *HMENU, *HICON, *HCURSOR;
typedef unsigned int WPARAM;
typedef long LPARAM;
typedef long LRESULT;
typedef DWORD COLORREF;
typedef unsigned long long ULONGLONG;
typedef union { struct { DWORD LowPart, HighPart; } u; ULONGLONG QuadPart; } ULARGE_INTEGER;
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define RGB(r,g,b) ((COLORREF)(((BYTE)(r))|((WORD)((BYTE)(g))<<8)|(((DWORD)(BYTE)(b))<<16)))

typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { LONG x, y; } POINT;
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
typedef struct {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
    DWORD dwOID;                      /* только в WinCE */
    WCHAR cFileName[MAX_PATH];
} WIN32_FIND_DATAW;
typedef struct { DWORD d[8]; } CRITICAL_SECTION;   /* в WinCE 20 байт; запас не мешает */

typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef DWORD (*LPTHREAD_START_ROUTINE)(void *);
typedef struct { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG;
typedef struct {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance;
    HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPCWSTR lpszMenuName, lpszClassName;
} WNDCLASSW;
typedef struct { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore, fIncUpdate; BYTE rgbReserved[32]; } PAINTSTRUCT;
typedef struct {
    LONG lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
    BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
    WCHAR lfFaceName[32];
} LOGFONTW;

/* файлы */
#define GENERIC_READ 0x80000000UL
#define GENERIC_WRITE 0x40000000UL
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_BEGIN 0
#define FILE_END 2
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFUL
HANDLE CreateFileW(LPCWSTR, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
BOOL ReadFile(HANDLE, void *, DWORD, DWORD *, void *);
BOOL WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
DWORD SetFilePointer(HANDLE, LONG, LONG *, DWORD);
DWORD GetFileSize(HANDLE, DWORD *);
BOOL CloseHandle(HANDLE);
BOOL DeleteFileW(LPCWSTR);
BOOL MoveFileW(LPCWSTR, LPCWSTR);
BOOL CreateDirectoryW(LPCWSTR, void *);
DWORD GetFileAttributesW(LPCWSTR);
HANDLE FindFirstFileW(LPCWSTR, WIN32_FIND_DATAW *);
BOOL FindNextFileW(HANDLE, WIN32_FIND_DATAW *);
BOOL FindClose(HANDLE);
BOOL GetDiskFreeSpaceExW(LPCWSTR, ULARGE_INTEGER *, ULARGE_INTEGER *, ULARGE_INTEGER *);
DWORD GetModuleFileNameW(HINSTANCE, LPWSTR, DWORD);
HINSTANCE GetModuleHandleW(LPCWSTR);
DWORD GetLastError(void);

/* система */
DWORD GetTickCount(void);
void Sleep(DWORD);
void GetLocalTime(SYSTEMTIME *);
HANDLE CreateThread(void *, DWORD, LPTHREAD_START_ROUTINE, void *, DWORD, DWORD *);
void InitializeCriticalSection(CRITICAL_SECTION *);
void EnterCriticalSection(CRITICAL_SECTION *);
void LeaveCriticalSection(CRITICAL_SECTION *);
void SystemIdleTimerReset(void);
void *malloc(size_t);
void free(void *);
void *realloc(void *, size_t);
#define STACK_SIZE_PARAM_IS_A_RESERVATION 0x00010000

/* окна */
#define WS_POPUP 0x80000000UL
#define WS_VISIBLE 0x10000000UL
#define WS_CHILD 0x40000000UL
#define BS_PUSHBUTTON 0
#define WM_CREATE 0x0001
#define WM_DESTROY 0x0002
#define WM_SIZE 0x0005
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_ACTIVATE 0x0006
#define WM_ERASEBKGND 0x0014
#define WM_SETFONT 0x0030
#define WM_COMMAND 0x0111
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_APP 0x8000
#define SW_HIDE 0
#define SW_SHOW 5
#define SW_SHOWNORMAL 1
#define SW_MINIMIZE 6
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define MB_OK 0
#define MB_ICONERROR 0x10
#define MB_YESNO 4
#define IDYES 6
#define DT_LEFT 0
#define DT_RIGHT 2
#define DT_VCENTER 4
#define DT_WORDBREAK 0x10
#define DT_CALCRECT 0x400
#define DT_SINGLELINE 0x20
#define DT_NOPREFIX 0x800
#define DT_END_ELLIPSIS 0x8000
#define TRANSPARENT 1
#define SRCCOPY 0x00CC0020UL
#define PS_SOLID 0
#define FW_NORMAL 400
#define FW_BOLD 700
#define DEFAULT_CHARSET 1
#define ANTIALIASED_QUALITY 4
#define WHITE_BRUSH 0
#define NULL_BRUSH 5
#define BLACK_PEN 7
int MessageBoxW(HWND, LPCWSTR, LPCWSTR, UINT);
UINT RegisterClassW(const WNDCLASSW *);
HWND CreateWindowExW(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, void *);
LRESULT DefWindowProcW(HWND, UINT, WPARAM, LPARAM);
BOOL GetMessageW(MSG *, HWND, UINT, UINT);
BOOL TranslateMessage(const MSG *);
LRESULT DispatchMessageW(const MSG *);
void PostQuitMessage(int);
BOOL PostMessageW(HWND, UINT, WPARAM, LPARAM);
LRESULT SendMessageW(HWND, UINT, WPARAM, LPARAM);
BOOL ShowWindow(HWND, int);
#define HWND_TOPMOST ((HWND)(intptr_t)-1)
#define HWND_NOTOPMOST ((HWND)(intptr_t)-2)
#define SWP_NOSIZE 0x0001
#define SWP_NOMOVE 0x0002
#define SWP_NOACTIVATE 0x0010
#define SWP_SHOWWINDOW 0x0040
BOOL SetWindowPos(HWND, HWND, int, int, int, int, UINT);
BOOL SetForegroundWindow(HWND);
BOOL IsWindowVisible(HWND);
#define ERROR_ALREADY_EXISTS 183
HWND WindowFromPoint(POINT);
HWND GetForegroundWindow(void);
HWND GetDesktopWindow(void);
HWND GetWindow(HWND, UINT);
LONG GetWindowLongW(HWND, int);
DWORD GetWindowThreadProcessId(HWND, DWORD *);
#define GW_HWNDFIRST 0
#define GW_HWNDNEXT 2
#define GW_CHILD 5
#define GWL_EXSTYLE (-20)
#define WS_EX_TOPMOST 8
int GetClassNameW(HWND, LPWSTR, int);
HANDLE CreateMutexW(void *, BOOL, LPCWSTR);
BOOL UpdateWindow(HWND);
BOOL DestroyWindow(HWND);
BOOL InvalidateRect(HWND, const RECT *, BOOL);
HDC BeginPaint(HWND, PAINTSTRUCT *);
BOOL EndPaint(HWND, const PAINTSTRUCT *);
BOOL GetClientRect(HWND, RECT *);
int GetSystemMetrics(int);
BOOL MoveWindow(HWND, int, int, int, int, BOOL);
BOOL SystemParametersInfoW(UINT, UINT, void *, UINT);
HWND FindWindowW(const WCHAR *, const WCHAR *);
typedef struct { HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId; } PROCESS_INFORMATION;
BOOL CreateProcessW(LPCWSTR, LPWSTR, void *, void *, BOOL, DWORD, void *, LPCWSTR, void *, PROCESS_INFORMATION *);
BOOL GetWindowRect(HWND, RECT *);
BOOL FileTimeToSystemTime(const FILETIME *, SYSTEMTIME *);
#define SPI_GETWORKAREA 48
BOOL SetWindowTextW(HWND, LPCWSTR);
BOOL EnableWindow(HWND, BOOL);
HWND SetFocus(HWND);
int GetWindowTextW(HWND, LPWSTR, int);
#define WS_BORDER 0x00800000L
#define ES_AUTOHSCROLL 0x0080L
#define EM_LIMITTEXT 0x00C5
#define EN_SETFOCUS 0x0100
#define EN_KILLFOCUS 0x0200
#define WM_KEYDOWN 0x0100
#define WM_CHAR 0x0102
HWND SetCapture(HWND);
BOOL ReleaseCapture(void);
HFONT CreateFontIndirectW(const LOGFONTW *);
HGDIOBJ SelectObject(HDC, HGDIOBJ);
BOOL DeleteObject(HGDIOBJ);
HGDIOBJ GetStockObject(int);
HBRUSH CreateSolidBrush(COLORREF);
HPEN CreatePen(int, int, COLORREF);
int FillRect(HDC, const RECT *, HBRUSH);
BOOL Rectangle(HDC, int, int, int, int);
BOOL Polyline(HDC, const POINT *, int);
int DrawTextW(HDC, LPCWSTR, int, RECT *, UINT);
COLORREF SetTextColor(HDC, COLORREF);
int SetBkMode(HDC, int);
HDC CreateCompatibleDC(HDC);
HBITMAP CreateCompatibleBitmap(HDC, int, int);
BOOL BitBlt(HDC, int, int, int, int, HDC, int, int, DWORD);
BOOL DeleteDC(HDC);

/* сведения об устройстве (devinfo.c) */
#define WM_TIMER 0x0113
#define DT_CENTER 1
#define BITSPIXEL 12
#define FILE_ATTRIBUTE_TEMPORARY 0x100
UINT SetTimer(HWND, UINT, UINT, void *);
BOOL KillTimer(HWND, UINT);
HDC GetDC(HWND);
int ReleaseDC(HWND, HDC);
int GetDeviceCaps(HDC, int);
typedef struct {
    WORD wProcessorArchitecture, wReserved;
    DWORD dwPageSize; void *lpMinimumApplicationAddress, *lpMaximumApplicationAddress;
    DWORD dwActiveProcessorMask, dwNumberOfProcessors, dwProcessorType, dwAllocationGranularity;
    WORD wProcessorLevel, wProcessorRevision;
} SYSTEM_INFO;
void GetSystemInfo(SYSTEM_INFO *);
typedef struct { DWORD dwLength, dwMemoryLoad, dwTotalPhys, dwAvailPhys, dwTotalPageFile, dwAvailPageFile, dwTotalVirtual, dwAvailVirtual; } MEMORYSTATUS;
void GlobalMemoryStatus(MEMORYSTATUS *);
typedef struct { DWORD dwStoreSize, dwFreeSize; } STORE_INFORMATION;
typedef struct { DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; WCHAR szCSDVersion[128]; } OSVERSIONINFOW;
BOOL GetVersionExW(OSVERSIONINFOW *);
/* GetIdleTime, KernelIoControl, GetStoreInformation, GetSystemPowerStatusEx2 есть не в каждой сборке CE:
   devinfo.c берёт их через GetProcAddressW, чтобы их отсутствие не мешало загрузке программы */
void *GetProcAddressW(HINSTANCE, LPCWSTR);
typedef HINSTANCE HMODULE;
HINSTANCE LoadLibraryW(LPCWSTR);
typedef struct {
    WORD wVersion; WCHAR szProcessCore[40]; WORD wCoreRevision; WCHAR szProcessorName[40]; WORD wProcessorRevision;
    WCHAR szCatalogNumber[100]; WCHAR szVendor[100]; DWORD dwInstructionSet, dwClockSpeed;
} PROCESSOR_INFO;
#define IOCTL_PROCESSOR_INFORMATION 0x01010064UL   /* CTL_CODE(FILE_DEVICE_HAL, 25, METHOD_BUFFERED, FILE_ANY_ACCESS) */
typedef struct {
    BYTE ACLineStatus, BatteryFlag, BatteryLifePercent, Reserved1;
    DWORD BatteryLifeTime, BatteryFullLifeTime;
    BYTE Reserved2, BackupBatteryFlag, BackupBatteryLifePercent, Reserved3;
    DWORD BackupBatteryLifeTime, BackupBatteryFullLifeTime;
    DWORD BatteryVoltage, BatteryCurrent, BatteryAverageCurrent, BatteryAverageInterval, BatterymAHourConsumed, BatteryTemperature, BackupBatteryVoltage;
    BYTE BatteryChemistry;
} SYSTEM_POWER_STATUS_EX2;
typedef void *HKEY;
#define HKEY_LOCAL_MACHINE ((HKEY)(uintptr_t)0x80000002UL)
#define REG_SZ 1
#define REG_DWORD 4
#define REG_MULTI_SZ 7
LONG RegOpenKeyExW(HKEY, LPCWSTR, DWORD, DWORD, HKEY *);
LONG RegQueryValueExW(HKEY, LPCWSTR, DWORD *, DWORD *, BYTE *, DWORD *);
LONG RegEnumKeyExW(HKEY, DWORD, LPWSTR, DWORD *, DWORD *, LPWSTR, DWORD *, FILETIME *);
LONG RegCloseKey(HKEY);

/* сеть (WS2.dll) */
typedef unsigned int SOCKET;
#define INVALID_SOCKET ((SOCKET)~0u)
#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define IPPROTO_TCP 6
#define SOL_SOCKET 0xffff
#define SO_RCVTIMEO 0x1006
#define SO_SNDTIMEO 0x1005
struct in_addr { unsigned long s_addr; };
struct sockaddr { unsigned short sa_family; char sa_data[14]; };
struct sockaddr_in { short sin_family; unsigned short sin_port; struct in_addr sin_addr; char sin_zero[8]; };
struct hostent { char *h_name; char **h_aliases; short h_addrtype; short h_length; char **h_addr_list; };
typedef struct { unsigned int fd_count; SOCKET fd_array[64]; } fd_set;
struct timeval { long tv_sec, tv_usec; };
typedef struct { BYTE raw[512]; } WSADATA;
int WSAStartup(WORD, WSADATA *);
int WSAGetLastError(void);
SOCKET socket(int, int, int);
int connect(SOCKET, const struct sockaddr *, int);
int send(SOCKET, const char *, int, int);
int recv(SOCKET, char *, int, int);
int closesocket(SOCKET);
int bind(SOCKET, const struct sockaddr *, int);
int sendto(SOCKET, const char *, int, int, const struct sockaddr *, int);
int select(int, fd_set *, fd_set *, fd_set *, const struct timeval *);
int setsockopt(SOCKET, int, int, const char *, int);
struct hostent *gethostbyname(const char *);
unsigned short htons(unsigned short);
#endif
