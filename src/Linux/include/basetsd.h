#pragma once
// DirectX-Headers declares HWND as int; the shared sources treat it as a pointer.
#define HWND hw_wsl_HWND
#include_next <basetsd.h>
#undef HWND
typedef void *HWND;
