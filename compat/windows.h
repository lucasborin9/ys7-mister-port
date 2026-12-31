/* The few Win32 calls the recomp's runtime uses, over POSIX (compat.c). */
#ifndef T3B_WINDOWS_H
#define T3B_WINDOWS_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
typedef uint32_t DWORD; typedef uint16_t WORD; typedef uint8_t BYTE; typedef int BOOL; typedef int32_t LONG;
typedef int64_t LONGLONG; typedef uint64_t ULONGLONG; typedef void *HANDLE; typedef void *LPVOID; typedef void *HMODULE;
typedef size_t SIZE_T; typedef const char *LPCSTR; typedef wchar_t WCHAR; typedef unsigned int UINT;
typedef union { struct { uint32_t LowPart; int32_t HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
#define MAX_PATH 1024
#define CALLBACK
#define WINAPI
#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define FILE_ATTRIBUTE_READONLY 1u
#define FILE_ATTRIBUTE_HIDDEN 2u
#define FILE_ATTRIBUTE_SYSTEM 4u
#define FILE_ATTRIBUTE_DIRECTORY 0x10u
#define FILE_ATTRIBUTE_ARCHIVE 0x20u
#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_WRITE_THROUGH 8
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
                 DWORD nFileSizeHigh, nFileSizeLow; } WIN32_FILE_ATTRIBUTE_DATA;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
                 DWORD nFileSizeHigh, nFileSizeLow; char cFileName[260]; } WIN32_FIND_DATAA;
enum { GetFileExInfoStandard };
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f); BOOL QueryPerformanceCounter(LARGE_INTEGER *c);
DWORD GetTickCount(void); ULONGLONG GetTickCount64(void); void Sleep(DWORD ms);
#define timeBeginPeriod(x) ((void)0)
void *ConvertThreadToFiber(void *p); void *CreateFiberEx(SIZE_T c, SIZE_T r, DWORD f, void (*fn)(void *), void *arg);
void SwitchToFiber(void *f); void DeleteFiber(void *f);
BOOL CreateDirectoryA(const char *p, void *sa); BOOL RemoveDirectoryA(const char *p); BOOL DeleteFileA(const char *p);
BOOL MoveFileExA(const char *a, const char *b, DWORD f); DWORD GetFileAttributesA(const char *p);
BOOL GetFileAttributesExA(const char *p, int lvl, void *out); BOOL CopyFileA(const char *a, const char *b, BOOL failex);
HANDLE FindFirstFileA(const char *pat, WIN32_FIND_DATAA *fd); BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd); BOOL FindClose(HANDLE h);
void GetSystemTimeAsFileTime(FILETIME *ft); void GetLocalTime(SYSTEMTIME *st);
BOOL FileTimeToLocalFileTime(const FILETIME *a, FILETIME *b); BOOL FileTimeToSystemTime(const FILETIME *a, SYSTEMTIME *st);
DWORD GetLastError(void); int CompareFileTime(const FILETIME *a, const FILETIME *b);
#define ERROR_ALREADY_EXISTS 17
#define ERROR_DIR_NOT_EMPTY 39
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define _fseeki64 fseeko
#define _ftelli64 ftello
FILE *t3b_fopen(const char *p, const char *m);
#ifndef T3B_COMPAT_C
#define fopen t3b_fopen
#endif
#endif
