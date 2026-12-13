#pragma once
// Linux: the Win32 names the shared runtime and game sources spell. Not Windows: just enough of its types, message
// and key numbers, and a handful of calls, so the files that are otherwise portable build unchanged. The calls that
// need the window (keys, the pointer, messages) are answered by runtime/linux/host.cpp through SDL.
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cwchar>
#include <string>
#include <strings.h>
#include <thread>
#include <unistd.h>

typedef int32_t HRESULT;
typedef void* HANDLE;
typedef void* HMODULE;
typedef void* HINSTANCE;
typedef void* HWND;
typedef void* HCURSOR;
typedef void* HMONITOR;
typedef const wchar_t* PCWSTR;
typedef unsigned int UINT;
typedef int BOOL;
typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef int32_t LONG;
typedef uint64_t ULONGLONG;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
struct RECT {
    LONG left, top, right, bottom;
};
struct POINT {
    LONG x, y;
};
#define WINAPI
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#ifndef MAX_PATH
#define MAX_PATH 4096
#endif

// window messages and keys, with Windows' numbers: runtime/linux/host.cpp turns SDL's events into them for the
// in-game menu (app/overlay.cpp), the keyboard player (app/keyboard.cpp) and a game's GameInfo::message
enum : uint32_t {
    WM_CREATE = 0x0001, WM_ACTIVATE = 0x0006, WM_CLOSE = 0x0010, WM_SETCURSOR = 0x0020, WM_INPUT = 0x00FF,
    WM_KEYDOWN = 0x0100, WM_KEYUP = 0x0101, WM_SYSKEYDOWN = 0x0104, WM_SYSKEYUP = 0x0105, WM_SYSCOMMAND = 0x0112,
    WM_LBUTTONDOWN = 0x0201, WM_LBUTTONUP = 0x0202, WM_RBUTTONDOWN = 0x0204, WM_MBUTTONDOWN = 0x0207,
    WM_MOUSEWHEEL = 0x020A, WM_XBUTTONDOWN = 0x020B,
};
enum { WA_INACTIVE = 0, WA_ACTIVE = 1, HTCLIENT = 1, SC_KEYMENU = 0xF100, XBUTTON1 = 1, XBUTTON2 = 2, WHEEL_DELTA = 120 };
enum {
    VK_LBUTTON = 0x01, VK_RBUTTON = 0x02, VK_MBUTTON = 0x04, VK_XBUTTON1 = 0x05, VK_XBUTTON2 = 0x06,
    VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12,
    VK_ESCAPE = 0x1B, VK_SPACE = 0x20, VK_F3 = 0x72, VK_F7 = 0x76, VK_F8 = 0x77, VK_F9 = 0x78, VK_F10 = 0x79,
    VK_LSHIFT = 0xA0, VK_RSHIFT = 0xA1, VK_LCONTROL = 0xA2, VK_RCONTROL = 0xA3, VK_LMENU = 0xA4, VK_RMENU = 0xA5,
    VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB, VK_OEM_5 = 0xDC, VK_OEM_6 = 0xDD,
};
#define LOWORD(v) ((uint16_t)((uintptr_t)(v) & 0xFFFF))
#define HIWORD(v) ((uint16_t)(((uintptr_t)(v) >> 16) & 0xFFFF))
#define GET_WHEEL_DELTA_WPARAM(wp) ((int16_t)HIWORD(wp))
#define MAKEINTRESOURCEW(i) ((const wchar_t*)(uintptr_t)(uint16_t)(i))
enum { MB_OK = 0, MB_YESNO = 4, MB_ICONERROR = 0x10, MB_ICONWARNING = 0x30, MB_DEFBUTTON2 = 0x100, MB_SETFOREGROUND = 0x10000,
       MB_TOPMOST = 0x40000, IDOK = 1, IDYES = 6, IDNO = 7 };
enum { MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_COPY_ALLOWED = 2 };

// nothing of Windows' own to look up here
inline HMODULE GetModuleHandleW(const wchar_t*) { return nullptr; }
inline HMODULE GetModuleHandleA(const char*) { return nullptr; }
inline void* GetProcAddress(HMODULE, const char*) { return nullptr; }
inline HANDLE GetCurrentThread() { return nullptr; }
inline HANDLE GetCurrentProcess() { return nullptr; }
inline BOOL TerminateProcess(HANDLE, UINT code) { std::_Exit(int(code)); }
[[noreturn]] inline void ExitProcess(UINT code) { std::_Exit(int(code)); }
inline HCURSOR LoadCursorW(void*, const wchar_t*) { return nullptr; }
inline HCURSOR SetCursor(HCURSOR) { return nullptr; }
inline DWORD GetLastError() { return DWORD(errno); }
enum { THREAD_PRIORITY_BELOW_NORMAL = -1, CP_UTF8 = 65001 };
inline BOOL SetThreadPriority(HANDLE, int) { return TRUE; }   // (left to the system's scheduler)

// the clock's date and time, as GetLocalTime fills it
struct SYSTEMTIME {
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};
inline void GetLocalTime(SYSTEMTIME* st) {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&t, &tm);
    *st = SYSTEMTIME{WORD(tm.tm_year + 1900), WORD(tm.tm_mon + 1), WORD(tm.tm_wday), WORD(tm.tm_mday), WORD(tm.tm_hour), WORD(tm.tm_min),
                     WORD(tm.tm_sec),
                     WORD(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000)};
}

// wide text (UTF-32 here) to UTF-8, with a count of -1 for text that ends in a zero, which is then written too
inline int WideCharToMultiByte(UINT, DWORD, const wchar_t* w, int count, char* out, int size, const char*, BOOL*) {
    std::string s;
    for (int i = 0; count < 0 ? w[i] != 0 : i < count; i++) {
        uint32_t c = uint32_t(w[i]);
        if (c < 0x80) s += char(c);
        else if (c < 0x800) s += char(0xC0 | (c >> 6)), s += char(0x80 | (c & 0x3F));
        else if (c < 0x10000) s += char(0xE0 | (c >> 12)), s += char(0x80 | ((c >> 6) & 0x3F)), s += char(0x80 | (c & 0x3F));
        else s += char(0xF0 | (c >> 18)), s += char(0x80 | ((c >> 12) & 0x3F)), s += char(0x80 | ((c >> 6) & 0x3F)), s += char(0x80 | (c & 0x3F));
    }
    if (count < 0) s += '\0';
    if (!out || size <= 0) return int(s.size());
    if (int(s.size()) > size) return 0;
    for (size_t i = 0; i < s.size(); i++) out[i] = s[i];
    return int(s.size());
}
inline DWORD GetCurrentThreadId() { return DWORD(::gettid()); }

inline ULONGLONG GetTickCount64() {
    static const auto t0 = std::chrono::steady_clock::now();
    return ULONGLONG(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()) + 1000;
}
inline void Sleep(DWORD ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }

// a file opened by a path as std::filesystem gives it here (UTF-8), the mode still spelled wide
inline FILE* _wfopen(const char* path, const wchar_t* mode) {
    char m[8] = {};
    for (int i = 0; i < 7 && mode[i]; i++) m[i] = char(mode[i]);
    return std::fopen(path, m);
}
inline BOOL MoveFileExW(const char* from, const char* to, DWORD) { return std::rename(from, to) == 0; }

// answered by the SDL host (runtime/linux/host.cpp)
short GetAsyncKeyState(int vk);                  // 0x8000 while the key or mouse button is down in the game window
HWND GetForegroundWindow();                      // the game window while it has the focus, else null
BOOL IsWindow(HWND w);
BOOL GetCursorPos(POINT* p);                     // in the game window's own pixels already
BOOL ScreenToClient(HWND w, POINT* p);           // (so nothing to change)
BOOL GetClientRect(HWND w, RECT* r);
BOOL PostMessageW(HWND w, UINT msg, WPARAM wp, LPARAM lp);   // WM_CLOSE: the game closes
int MessageBoxW(HWND owner, const wchar_t* text, const wchar_t* title, UINT flags);
