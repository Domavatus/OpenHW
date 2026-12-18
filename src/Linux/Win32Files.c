#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "Win32Files.h"

int hwLinuxOpenRead(const char *path) { return open(path, O_RDONLY | O_CLOEXEC); }
int hwLinuxClose(int file) { return close(file) == 0; }
int hwLinuxMakeDirectory(const char *path) { return mkdir(path, 0755) == 0; }
int hwLinuxFileSize(int file, long long *size)
{
    struct stat info;
    if (fstat(file, &info) != 0) return 0;
    *size = info.st_size;
    return 1;
}
unsigned hwLinuxAttributes(const char *path)
{
    struct stat info;
    if (stat(path, &info) != 0) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(info.st_mode) ? 0x10u : FILE_ATTRIBUTE_NORMAL;
}
int hwLinuxCopyFile(const char *from, const char *to, int failIfExists)
{
    char buffer[65536];
    ssize_t count;
    int ok = 1, output, input = open(from, O_RDONLY | O_CLOEXEC);
    if (input < 0) return 0;
    output = open(to, O_WRONLY | O_CREAT | O_CLOEXEC | (failIfExists ? O_EXCL : O_TRUNC), 0644);
    if (output < 0) { close(input); return 0; }
    while (ok && (count = read(input, buffer, sizeof(buffer))) != 0)
    {
        ssize_t done = 0;
        if (count < 0) { ok = errno == EINTR; continue; }
        while (ok && done < count)
        {
            ssize_t written = write(output, buffer + done, (size_t)(count - done));
            if (written > 0) done += written;
            else if (written == 0 || errno != EINTR) ok = 0;
        }
    }
    close(input);
    if (close(output) != 0) ok = 0;
    if (!ok) unlink(to);
    return ok;
}
