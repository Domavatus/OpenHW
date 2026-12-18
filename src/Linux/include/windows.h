#pragma once
// Minimal Win32 vocabulary for the shared C++ sources on Linux. Types come
// from Microsoft's DirectX-Headers; the few system calls OpenHW makes are
// implemented over POSIX in src/Linux/Win32.cpp. Direct3D itself is never
// created: rendering is native Vulkan.
#ifndef __cplusplus
#error "src/Linux/include/windows.h is for C++ sources only"
#endif
#include <basetsd.h>
#include <unknwn.h>
#include <wsl/winadapter.h>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <strings.h>

#ifndef _countof
#define _countof(array) (sizeof(array) / sizeof((array)[0]))
#endif
#ifndef WINAPI
#define WINAPI
#endif
#ifndef CALLBACK
#define CALLBACK
#endif
#ifndef MAX_PATH
#define MAX_PATH 260
#endif
typedef void *HMODULE;
typedef void *HINSTANCE;
typedef void *HMONITOR;
typedef void *HKEY;
typedef void (*FARPROC)();
typedef DWORD *LPDWORD;
typedef int errno_t;
#define __MSABI_LONG(value) value

struct FILETIME { DWORD dwLowDateTime, dwHighDateTime; };
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
struct OVERLAPPED { ULONG_PTR Internal, InternalHigh; DWORD Offset, OffsetHigh; HANDLE hEvent; };
struct WIN32_FILE_ATTRIBUTE_DATA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
};
enum GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard };

#undef INVALID_HANDLE_VALUE
#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(static_cast<intptr_t>(-1)))
#undef GENERIC_READ
#undef GENERIC_WRITE
enum : DWORD {
    GENERIC_READ = 0x80000000u, GENERIC_WRITE = 0x40000000u,
    FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2, FILE_SHARE_DELETE = 4,
    CREATE_NEW = 1, CREATE_ALWAYS = 2, OPEN_EXISTING = 3,
    FILE_ATTRIBUTE_DIRECTORY = 0x10, FILE_ATTRIBUTE_NORMAL = 0x80, FILE_ATTRIBUTE_TEMPORARY = 0x100,
    FILE_ATTRIBUTE_REPARSE_POINT = 0x400, INVALID_FILE_ATTRIBUTES = 0xffffffffu,
    FILE_FLAG_WRITE_THROUGH = 0x80000000u, FILE_FLAG_OVERLAPPED = 0x40000000u,
    FILE_FLAG_RANDOM_ACCESS = 0x10000000u, FILE_FLAG_SEQUENTIAL_SCAN = 0x08000000u,
    FILE_FLAG_DELETE_ON_CLOSE = 0x04000000u,
    PAGE_READONLY = 2, FILE_MAP_READ = 4,
    MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_WRITE_THROUGH = 8,
    WAIT_FAILED = 0xffffffffu, CP_UTF8 = 65001,
    MB_OK = 0, MB_ICONERROR = 0x10
};
#ifndef INFINITE
#define INFINITE 0xffffffffu
#endif
#ifndef WAIT_OBJECT_0
#define WAIT_OBJECT_0 0u
#endif
#ifndef ERROR_SUCCESS
#define ERROR_SUCCESS 0
#endif
#define ERROR_IO_PENDING 997

namespace hwlinux {
// Windows separators become '/'; an existing entry is found regardless of case.
std::string path(const char *windowsPath);
std::string path(const wchar_t *windowsPath);
std::string executablePath();
std::wstring wide(const char *utf8);
int formatWide(wchar_t *output, size_t capacity, const wchar_t *format, ...);
DWORD attributes(const std::string &path);
BOOL remove(const std::string &path);
BOOL rename(const std::string &from, const std::string &to);
BOOL makeDirectory(const std::string &path);
HANDLE open(const std::string &path, DWORD access, DWORD disposition, DWORD flags);
}

HANDLE CreateFileMappingW(HANDLE file, void *, DWORD, DWORD, DWORD, const wchar_t *);
void *MapViewOfFile(HANDLE mapping, DWORD, DWORD, DWORD, SIZE_T);
BOOL UnmapViewOfFile(const void *view);
BOOL GetFileSizeEx(HANDLE file, LARGE_INTEGER *size);
BOOL ReadFile(HANDLE file, void *data, DWORD bytes, DWORD *completed, OVERLAPPED *position);
BOOL WriteFile(HANDLE file, const void *data, DWORD bytes, DWORD *completed, OVERLAPPED *position);
BOOL FlushFileBuffers(HANDLE file);
BOOL CloseHandle(HANDLE handle);
DWORD GetLastError();
DWORD GetEnvironmentVariableA(const char *name, char *value, DWORD capacity);
DWORD GetEnvironmentVariableW(const wchar_t *name, wchar_t *value, DWORD capacity);
DWORD GetModuleFileNameW(HMODULE, wchar_t *path, DWORD capacity);
DWORD GetTempPathW(DWORD capacity, wchar_t *path);
UINT GetTempFileNameW(const wchar_t *directory, const wchar_t *prefix, UINT, wchar_t *path);
BOOL GetFileAttributesExA(const char *path, GET_FILEEX_INFO_LEVELS, WIN32_FILE_ATTRIBUTE_DATA *data);
BOOL QueryPerformanceCounter(LARGE_INTEGER *value);
BOOL QueryPerformanceFrequency(LARGE_INTEGER *value);
void GetSystemTimePreciseAsFileTime(FILETIME *value);
void GetLocalTime(SYSTEMTIME *value);
ULONGLONG GetTickCount64();
DWORD GetCurrentProcessId();
DWORD GetCurrentThreadId();
BOOL GetProcessTimes(HANDLE, FILETIME *created, FILETIME *exited, FILETIME *kernel, FILETIME *user);
int WideCharToMultiByte(UINT, DWORD, const wchar_t *source, int length, char *output, int capacity, const char *, BOOL *);
int MessageBoxA(HWND, const char *text, const char *title, UINT);

inline DWORD GetFileAttributesA(const char *path) { return hwlinux::attributes(hwlinux::path(path)); }
inline DWORD GetFileAttributesW(const wchar_t *path) { return hwlinux::attributes(hwlinux::path(path)); }
inline DWORD GetFileAttributesW(const char *path) { return hwlinux::attributes(path); }
inline BOOL DeleteFileW(const wchar_t *path) { return hwlinux::remove(hwlinux::path(path)); }
inline BOOL DeleteFileW(const char *path) { return hwlinux::remove(path); }
inline BOOL MoveFileExW(const wchar_t *from, const wchar_t *to, DWORD) { return hwlinux::rename(hwlinux::path(from), hwlinux::path(to)); }
inline BOOL MoveFileExW(const char *from, const char *to, DWORD) { return hwlinux::rename(from, to); }
inline BOOL CreateDirectoryW(const wchar_t *path, void *) { return hwlinux::makeDirectory(hwlinux::path(path)); }
inline HANDLE CreateFileW(const wchar_t *path, DWORD access, DWORD, void *, DWORD disposition, DWORD flags, HANDLE)
{ return hwlinux::open(hwlinux::path(path), access, disposition, flags); }
inline HANDLE CreateFileW(const char *path, DWORD access, DWORD, void *, DWORD disposition, DWORD flags, HANDLE)
{ return hwlinux::open(path, access, disposition, flags); }
// File transfers above are synchronous, so their completion events are inert.
inline HANDLE CreateEventW(void *, BOOL, BOOL, const wchar_t *) { return reinterpret_cast<HANDLE>(static_cast<intptr_t>(-2)); }
inline BOOL ResetEvent(HANDLE) { return TRUE; }
inline BOOL SetEvent(HANDLE) { return TRUE; }
inline DWORD WaitForSingleObject(HANDLE, DWORD) { return WAIT_OBJECT_0; }
inline BOOL GetOverlappedResult(HANDLE, OVERLAPPED *, DWORD *, BOOL) { return FALSE; }
inline BOOL SetWindowTextW(HWND, const wchar_t *) { return FALSE; }
inline HWND GetForegroundWindow() { return nullptr; }
inline HANDLE GetCurrentProcess() { return INVALID_HANDLE_VALUE; }
inline HMODULE GetModuleHandleW(const wchar_t *) { return nullptr; }
inline FARPROC GetProcAddress(HMODULE, const char *) { return nullptr; }
inline int _putenv_s(const char *name, const char *value) { return setenv(name, value, 1); }
inline int _wcsicmp(const wchar_t *a, const wchar_t *b) { return wcscasecmp(a, b); }
inline int _stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
inline int _strnicmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }
// Microsoft wide formats (%s wide, %S narrow) are translated to the C standard.
template <size_t N, class... Args>
int swprintf_s(wchar_t (&output)[N], const wchar_t *format, Args... args)
{ return hwlinux::formatWide(output, N, format, args...); }
template <size_t N> errno_t wcscat_s(wchar_t (&output)[N], const wchar_t *text)
{
    const size_t used = wcslen(output), added = wcslen(text);
    if (used + added >= N) { output[0] = 0; return ERANGE; }
    wmemcpy(output + used, text, added + 1);
    return 0;
}
inline errno_t _wfopen_s(FILE **file, const wchar_t *path, const wchar_t *mode)
{
    std::string narrow;
    for (; *mode; ++mode) if (*mode != L't') narrow += static_cast<char>(*mode);
    *file = std::fopen(hwlinux::path(path).c_str(), narrow.c_str());
    return *file ? 0 : errno;
}
