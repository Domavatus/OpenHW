#pragma once
// XPRESS payloads (Windows importer cache) are not decoded on Linux. Callers
// treat this as a cache miss and generate the same data themselves.
#include <windows.h>
typedef void *DECOMPRESSOR_HANDLE;
#define COMPRESS_ALGORITHM_XPRESS 3
inline BOOL CreateDecompressor(DWORD, void *, DECOMPRESSOR_HANDLE *) { return FALSE; }
inline BOOL Decompress(DECOMPRESSOR_HANDLE, const void *, SIZE_T, void *, SIZE_T, SIZE_T *) { return FALSE; }
inline BOOL CloseDecompressor(DECOMPRESSOR_HANDLE) { return TRUE; }
