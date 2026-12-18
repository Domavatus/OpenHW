// POSIX implementation of the small Win32 subset declared in include/windows.h.
#include <windows.h>
#include <psapi.h>
#include <shlobj.h>
#include <SDL2/SDL_messagebox.h>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <unordered_map>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {
struct Handle { int file = -1; size_t size = 0; };
std::mutex viewMutex;
std::unordered_map<const void *, size_t> views;

Handle *object(HANDLE handle)
{
    const auto value = reinterpret_cast<intptr_t>(handle);
    return value == 0 || value == -1 || value == -2 ? nullptr : static_cast<Handle *>(handle);
}
FILETIME fileTime(uint64_t value) { return {DWORD(value), DWORD(value >> 32)}; }
uint64_t fileTicks(const timespec &time)
{
    return (uint64_t(time.tv_sec) + 11644473600ull) * 10000000ull + uint64_t(time.tv_nsec) / 100;
}
std::string narrow(const wchar_t *text)
{
    std::string result;
    for (; text && *text; ++text) {
        const uint32_t c = uint32_t(*text);
        if (c < 0x80) result += char(c);
        else if (c < 0x800) { result += char(0xc0 | c >> 6); result += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { result += char(0xe0 | c >> 12); result += char(0x80 | (c >> 6 & 63)); result += char(0x80 | (c & 63)); }
        else { result += char(0xf0 | c >> 18); result += char(0x80 | (c >> 12 & 63)); result += char(0x80 | (c >> 6 & 63)); result += char(0x80 | (c & 63)); }
    }
    return result;
}
DWORD copyWide(const std::wstring &text, wchar_t *output, DWORD capacity)
{
    // Windows reports the required size, terminator included, when it does not fit.
    if (!output || text.size() >= capacity) return DWORD(text.size() + 1);
    wmemcpy(output, text.c_str(), text.size() + 1);
    return DWORD(text.size());
}
BOOL transfer(HANDLE handle, void *data, DWORD bytes, DWORD *completed, OVERLAPPED *position, bool write)
{
    auto *file = object(handle);
    if (completed) *completed = 0;
    if (!file) return FALSE;
    off_t offset = position ? off_t(uint64_t(position->OffsetHigh) << 32 | position->Offset) : 0;
    DWORD done = 0;
    while (done < bytes) {
        auto *cursor = static_cast<char *>(data) + done;
        const ssize_t count = position
            ? (write ? pwrite(file->file, cursor, bytes - done, offset + done) : pread(file->file, cursor, bytes - done, offset + done))
            : (write ? ::write(file->file, cursor, bytes - done) : ::read(file->file, cursor, bytes - done));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return FALSE;
        if (count == 0) break;
        done += DWORD(count);
    }
    if (completed) *completed = done;
    return TRUE;
}
}

namespace hwlinux {
std::string path(const char *windowsPath)
{
    std::string result = windowsPath ? windowsPath : "";
    for (char &c : result) if (c == '\\') c = '/';
    if (result.empty() || access(result.c_str(), F_OK) == 0) return result;
    // Resolve the remaining components without regard to case.
    std::string resolved = result[0] == '/' ? "/" : "";
    size_t at = 0;
    while (at < result.size()) {
        size_t end = result.find('/', at);
        if (end == std::string::npos) end = result.size();
        const std::string part = result.substr(at, end - at);
        at = end + 1;
        if (part.empty()) continue;
        std::string candidate = resolved + part;
        if (access(candidate.c_str(), F_OK) != 0) {
            std::error_code error;
            for (const auto &entry : fs::directory_iterator(resolved.empty() ? "." : resolved, error))
                if (!strcasecmp(entry.path().filename().c_str(), part.c_str())) {
                    candidate = resolved + entry.path().filename().string();
                    break;
                }
        }
        resolved = candidate;
        if (end < result.size()) resolved += '/';
    }
    return resolved;
}
std::string path(const wchar_t *windowsPath) { return path(narrow(windowsPath).c_str()); }
std::wstring wide(const char *utf8)
{
    std::wstring result;
    const auto *p = reinterpret_cast<const unsigned char *>(utf8 ? utf8 : "");
    while (*p) {
        uint32_t c = *p++;
        const int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        if (extra) c &= 0x3f >> extra;
        for (int i = 0; i < extra && (*p & 0xc0) == 0x80; ++i) c = c << 6 | (*p++ & 63);
        result += wchar_t(c);
    }
    return result;
}
std::string executablePath()
{
    std::error_code error;
    const auto result = fs::read_symlink("/proc/self/exe", error);
    return error ? std::string() : result.string();
}
int formatWide(wchar_t *output, size_t capacity, const wchar_t *format, ...)
{
    std::wstring translated;
    for (const wchar_t *p = format; *p; ++p) {
        translated += *p;
        if (*p != L'%') continue;
        ++p;
        while (*p && wcschr(L"-+ #0123456789.*", *p)) translated += *p++;
        if (!*p) break;
        if (*p == L's') translated += L"ls";
        else if (*p == L'S') translated += L's';
        else if (*p == L'l' && p[1] == L'l') { translated += L"ll"; translated += p[2]; p += 2; }
        else if (*p == L'l' && p[1] != L's') translated += *++p; // Windows long is 32 bits wide.
        else translated += *p;
    }
    va_list arguments;
    va_start(arguments, format);
    const int count = vswprintf(output, capacity, translated.c_str(), arguments);
    va_end(arguments);
    if (count < 0 && capacity) output[0] = 0;
    return count;
}
DWORD attributes(const std::string &path)
{
    struct stat info;
    if (lstat(path.c_str(), &info) != 0) return INVALID_FILE_ATTRIBUTES;
    DWORD result = 0;
    if (S_ISLNK(info.st_mode)) {
        result |= FILE_ATTRIBUTE_REPARSE_POINT;
        if (stat(path.c_str(), &info) != 0) return result;
    }
    if (S_ISDIR(info.st_mode)) result |= FILE_ATTRIBUTE_DIRECTORY;
    return result ? result : DWORD(FILE_ATTRIBUTE_NORMAL);
}
BOOL remove(const std::string &path) { return unlink(path.c_str()) == 0; }
BOOL rename(const std::string &from, const std::string &to) { return ::rename(from.c_str(), to.c_str()) == 0; }
BOOL makeDirectory(const std::string &path) { return mkdir(path.c_str(), 0755) == 0; }
HANDLE open(const std::string &path, DWORD access, DWORD disposition, DWORD flags)
{
    int mode = (access & GENERIC_WRITE) ? (access & GENERIC_READ) ? O_RDWR : O_WRONLY : O_RDONLY;
    if (disposition == CREATE_ALWAYS) mode |= O_CREAT | O_TRUNC;
    else if (disposition == CREATE_NEW) mode |= O_CREAT | O_EXCL;
    const int file = ::open(path.c_str(), mode | O_CLOEXEC, 0644);
    if (file < 0) return INVALID_HANDLE_VALUE;
    if (flags & FILE_FLAG_DELETE_ON_CLOSE) unlink(path.c_str());
    auto *handle = new Handle;
    handle->file = file;
    return handle;
}
}

HANDLE CreateFileMappingW(HANDLE handle, void *, DWORD, DWORD, DWORD, const wchar_t *)
{
    LARGE_INTEGER size;
    auto *file = object(handle);
    if (!file || !GetFileSizeEx(handle, &size) || size.QuadPart <= 0) return nullptr;
    auto *mapping = new Handle;
    mapping->file = fcntl(file->file, F_DUPFD_CLOEXEC, 0);
    mapping->size = size_t(size.QuadPart);
    if (mapping->file >= 0) return mapping;
    delete mapping;
    return nullptr;
}
void *MapViewOfFile(HANDLE handle, DWORD, DWORD, DWORD, SIZE_T)
{
    auto *mapping = object(handle);
    if (!mapping) return nullptr;
    void *view = mmap(nullptr, mapping->size, PROT_READ, MAP_PRIVATE, mapping->file, 0);
    if (view == MAP_FAILED) return nullptr;
    std::lock_guard<std::mutex> lock(viewMutex);
    views[view] = mapping->size;
    return view;
}
BOOL UnmapViewOfFile(const void *view)
{
    std::lock_guard<std::mutex> lock(viewMutex);
    const auto found = views.find(view);
    if (found == views.end()) return FALSE;
    munmap(const_cast<void *>(view), found->second);
    views.erase(found);
    return TRUE;
}
BOOL GetFileSizeEx(HANDLE handle, LARGE_INTEGER *size)
{
    struct stat info;
    auto *file = object(handle);
    if (!file || fstat(file->file, &info) != 0) return FALSE;
    size->QuadPart = info.st_size;
    return TRUE;
}
BOOL ReadFile(HANDLE file, void *data, DWORD bytes, DWORD *completed, OVERLAPPED *position)
{ return transfer(file, data, bytes, completed, position, false); }
BOOL WriteFile(HANDLE file, const void *data, DWORD bytes, DWORD *completed, OVERLAPPED *position)
{ return transfer(file, const_cast<void *>(data), bytes, completed, position, true); }
BOOL FlushFileBuffers(HANDLE handle) { auto *file = object(handle); return file && fsync(file->file) == 0; }
BOOL CloseHandle(HANDLE handle)
{
    auto *file = object(handle);
    if (!file) return handle != nullptr;
    close(file->file);
    delete file;
    return TRUE;
}
DWORD GetLastError() { return DWORD(errno); }

DWORD GetEnvironmentVariableA(const char *name, char *value, DWORD capacity)
{
    const char *text = getenv(name);
    if (!text) return 0;
    const size_t length = strlen(text);
    if (!value || length >= capacity) return DWORD(length + 1);
    memcpy(value, text, length + 1);
    return DWORD(length);
}
DWORD GetEnvironmentVariableW(const wchar_t *name, wchar_t *value, DWORD capacity)
{
    const char *text = getenv(narrow(name).c_str());
    return text ? copyWide(hwlinux::wide(text), value, capacity) : 0;
}
DWORD GetModuleFileNameW(HMODULE, wchar_t *path, DWORD capacity)
{ return copyWide(hwlinux::wide(hwlinux::executablePath().c_str()), path, capacity); }
DWORD GetTempPathW(DWORD capacity, wchar_t *path)
{
    std::error_code error;
    const auto directory = fs::temp_directory_path(error);
    return error ? 0 : copyWide(hwlinux::wide(directory.c_str()) + L"/", path, capacity);
}
UINT GetTempFileNameW(const wchar_t *directory, const wchar_t *prefix, UINT, wchar_t *path)
{
    std::string name = narrow(directory) + narrow(prefix) + "XXXXXX";
    const int file = mkstemp(name.data());
    if (file < 0) return 0;
    close(file);
    const auto result = hwlinux::wide(name.c_str());
    if (result.size() >= MAX_PATH) { unlink(name.c_str()); return 0; }
    wmemcpy(path, result.c_str(), result.size() + 1);
    return 1;
}
BOOL GetFileAttributesExA(const char *name, GET_FILEEX_INFO_LEVELS, WIN32_FILE_ATTRIBUTE_DATA *data)
{
    const auto resolved = hwlinux::path(name);
    struct stat info;
    if (stat(resolved.c_str(), &info) != 0) return FALSE;
    *data = {};
    data->dwFileAttributes = hwlinux::attributes(resolved);
    data->ftLastWriteTime = fileTime(fileTicks(info.st_mtim));
    data->nFileSizeHigh = DWORD(uint64_t(info.st_size) >> 32);
    data->nFileSizeLow = DWORD(info.st_size);
    return TRUE;
}

BOOL QueryPerformanceCounter(LARGE_INTEGER *value)
{
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    value->QuadPart = int64_t(now.tv_sec) * 1000000000 + now.tv_nsec;
    return TRUE;
}
BOOL QueryPerformanceFrequency(LARGE_INTEGER *value) { value->QuadPart = 1000000000; return TRUE; }
void GetSystemTimePreciseAsFileTime(FILETIME *value)
{
    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    *value = fileTime(fileTicks(now));
}
void GetLocalTime(SYSTEMTIME *value)
{
    timespec now;
    tm local;
    clock_gettime(CLOCK_REALTIME, &now);
    localtime_r(&now.tv_sec, &local);
    *value = {WORD(local.tm_year + 1900), WORD(local.tm_mon + 1), WORD(local.tm_wday), WORD(local.tm_mday),
        WORD(local.tm_hour), WORD(local.tm_min), WORD(local.tm_sec), WORD(now.tv_nsec / 1000000)};
}
ULONGLONG GetTickCount64() { LARGE_INTEGER now; QueryPerformanceCounter(&now); return ULONGLONG(now.QuadPart / 1000000); }
DWORD GetCurrentProcessId() { return DWORD(getpid()); }
DWORD GetCurrentThreadId() { return DWORD(syscall(SYS_gettid)); }
BOOL GetProcessTimes(HANDLE, FILETIME *created, FILETIME *exited, FILETIME *kernel, FILETIME *user)
{
    rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) != 0) return FALSE;
    auto ticks = [](const timeval &time) { return uint64_t(time.tv_sec) * 10000000 + uint64_t(time.tv_usec) * 10; };
    *created = *exited = {};
    *kernel = fileTime(ticks(usage.ru_stime));
    *user = fileTime(ticks(usage.ru_utime));
    return TRUE;
}
BOOL K32GetProcessMemoryInfo(HANDLE, PROCESS_MEMORY_COUNTERS *counters, DWORD)
{
    FILE *file = fopen("/proc/self/statm", "r");
    unsigned long total = 0, resident = 0, shared = 0;
    const bool ok = file && fscanf(file, "%lu %lu %lu", &total, &resident, &shared) == 3;
    if (file) fclose(file);
    if (!ok) return FALSE;
    const SIZE_T page = SIZE_T(sysconf(_SC_PAGESIZE));
    counters->WorkingSetSize = resident * page;
    counters->PrivateUsage = (resident - shared) * page;
    return TRUE;
}
int WideCharToMultiByte(UINT, DWORD, const wchar_t *source, int length, char *output, int capacity, const char *, BOOL *)
{
    const std::string text = length < 0 ? narrow(source) : narrow(std::wstring(source, size_t(length)).c_str());
    const int needed = int(text.size()) + (length < 0 ? 1 : 0);
    if (!output || !capacity) return needed;
    if (needed > capacity) return 0;
    memcpy(output, text.c_str(), size_t(needed));
    return needed;
}
int MessageBoxA(HWND, const char *text, const char *title, UINT)
{
    fprintf(stderr, "%s: %s\n", title, text);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, nullptr);
    return 1;
}
HRESULT SHGetFolderPathW(HWND, int, HANDLE, DWORD, wchar_t *path)
{
    const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    const std::string root = data && *data ? data : home && *home ? std::string(home) + "/.local/share" : "";
    return !root.empty() && copyWide(hwlinux::wide(root.c_str()), path, MAX_PATH) < MAX_PATH ? S_OK : E_FAIL;
}
int SHCreateDirectoryExW(HWND, const wchar_t *path, const void *)
{
    std::error_code error;
    fs::create_directories(hwlinux::path(path), error);
    return error ? error.value() : 0;
}
