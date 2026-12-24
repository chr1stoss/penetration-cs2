#pragma once
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <cstdio>
#include <cstdarg>
using BYTE = std::uint8_t;
using WORD = std::uint16_t;
using DWORD = std::uint32_t;
using LONG = std::int32_t;
using LONG64 = long long;
using BOOL = int;
using HANDLE = void*;
using HMODULE = void*;
using LPCWSTR = const wchar_t*;
using LPWSTR = wchar_t*;
using LPVOID = void*;
using LPCVOID = const void*;
using SIZE_T = std::size_t;
using ULONG_PTR = std::uintptr_t;
struct SRWLOCK { void* Ptr; };
#define SRWLOCK_INIT { nullptr }
struct SYSTEMTIME { WORD wYear,wMonth,wDayOfWeek,wDay,wHour,wMinute,wSecond,wMilliseconds; };
struct LARGE_INTEGER { long long QuadPart; };
struct MEMORY_BASIC_INFORMATION { void* BaseAddress; void* AllocationBase; DWORD AllocationProtect; SIZE_T RegionSize; DWORD State; DWORD Protect; DWORD Type; };
#define MEM_COMMIT 0x1000
#define PAGE_NOACCESS 0x01
#define PAGE_GUARD 0x100
#define FILE_APPEND_DATA 0x00000004
#define FILE_SHARE_READ 0x00000001
#define FILE_SHARE_WRITE 0x00000002
#define OPEN_ALWAYS 4
#define FILE_ATTRIBUTE_NORMAL 0x80
#define INVALID_HANDLE_VALUE ((HANDLE)(std::intptr_t)-1)
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 0x00000004
#define INFINITE 0xFFFFFFFFUL
#define WAIT_OBJECT_0 0
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define EXCEPTION_EXECUTE_HANDLER 1
#define _countof(x) (sizeof(x)/sizeof((x)[0]))
#define sprintf_s snprintf
#define vsprintf_s vsnprintf
#define swprintf_s swprintf
extern "C" {
SIZE_T VirtualQuery(LPCVOID, MEMORY_BASIC_INFORMATION*, SIZE_T);
DWORD GetEnvironmentVariableW(LPCWSTR, LPWSTR, DWORD);
BOOL CreateDirectoryW(LPCWSTR, void*);
HANDLE CreateFileW(LPCWSTR, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
BOOL GetLocalTime(SYSTEMTIME*);
BOOL WriteFile(HANDLE, LPCVOID, DWORD, DWORD*, void*);
BOOL CloseHandle(HANDLE);
HMODULE GetModuleHandleW(LPCWSTR);
std::uint64_t GetTickCount64(void);
BOOL QueryPerformanceCounter(LARGE_INTEGER*);
BOOL QueryPerformanceFrequency(LARGE_INTEGER*);
DWORD GetCurrentProcessId(void);
DWORD GetCurrentThreadId(void);
DWORD GetLastError(void);
BOOL GetModuleHandleExW(DWORD, LPCWSTR, HMODULE*);
BOOL FreeLibrary(HMODULE);
DWORD WaitForSingleObject(HANDLE, DWORD);
BOOL CloseHandle(HANDLE);
void Sleep(DWORD);
HANDLE GetCurrentThread(void);
BOOL SetThreadPriority(HANDLE, int);
void AcquireSRWLockExclusive(SRWLOCK*);
void ReleaseSRWLockExclusive(SRWLOCK*);
void AcquireSRWLockShared(SRWLOCK*);
void ReleaseSRWLockShared(SRWLOCK*);
LONG InterlockedCompareExchange(volatile LONG*, LONG, LONG);
LONG InterlockedExchange(volatile LONG*, LONG);
LONG InterlockedIncrement(volatile LONG*);
LONG InterlockedDecrement(volatile LONG*);
LONG64 InterlockedCompareExchange64(volatile LONG64*, LONG64, LONG64);
LONG64 InterlockedExchangeAdd64(volatile LONG64*, LONG64);
LONG64 InterlockedIncrement64(volatile LONG64*);
LONG64 InterlockedExchange64(volatile LONG64*, LONG64);
}
