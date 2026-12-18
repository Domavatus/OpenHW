#pragma once
#include <windows.h>
#define CSIDL_PERSONAL 5
#define SHGFP_TYPE_CURRENT 0
// The user's OpenHW data root; callers append "My Games\Homeworld Modern".
HRESULT SHGetFolderPathW(HWND, int, HANDLE, DWORD, wchar_t *path);
int SHCreateDirectoryExW(HWND, const wchar_t *path, const void *);
