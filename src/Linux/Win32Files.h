#ifndef HW_LINUX_WIN32_FILES_H
#define HW_LINUX_WIN32_FILES_H
/* The few Win32 file calls made by shared C sources, over POSIX. */
#include <errno.h>
#include <stdbool.h>
#include <strings.h>

typedef int HANDLE;
typedef struct { long long QuadPart; } LARGE_INTEGER;
#define INVALID_HANDLE_VALUE (-1)
#define GENERIC_READ 0
#define FILE_SHARE_READ 0
#define OPEN_EXISTING 0
#define FILE_ATTRIBUTE_NORMAL 0x80u
#define INVALID_FILE_ATTRIBUTES 0xffffffffu
#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_WRITE_THROUGH 8
#define ERROR_ALREADY_EXISTS EEXIST

#define GetLastError() errno
#define CreateFileA(path, access, share, security, disposition, flags, model) hwLinuxOpenRead(path)
#define GetFileSizeEx(file, size) hwLinuxFileSize(file, &(size)->QuadPart)
#define CloseHandle(file) hwLinuxClose(file)
#define CreateDirectoryA(path, security) hwLinuxMakeDirectory(path)
#define CopyFileA(from, to, failIfExists) hwLinuxCopyFile(from, to, failIfExists)
#define MoveFileExA(from, to, flags) (rename(from, to) == 0)
#define GetFileAttributesA(path) hwLinuxAttributes(path)

int hwLinuxOpenRead(const char *path);
int hwLinuxFileSize(int file, long long *size);
int hwLinuxClose(int file);
int hwLinuxMakeDirectory(const char *path);
int hwLinuxCopyFile(const char *from, const char *to, int failIfExists);
unsigned hwLinuxAttributes(const char *path);
#endif
