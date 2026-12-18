#pragma once
#include <windows.h>
struct PROCESS_MEMORY_COUNTERS { DWORD cb; SIZE_T WorkingSetSize, PrivateUsage; };
typedef PROCESS_MEMORY_COUNTERS PROCESS_MEMORY_COUNTERS_EX;
BOOL K32GetProcessMemoryInfo(HANDLE, PROCESS_MEMORY_COUNTERS *counters, DWORD size);
