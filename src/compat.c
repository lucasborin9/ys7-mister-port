
#include <windows.h>
#undef fopen
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <fnmatch.h>
#include <ucontext.h>
#include <sys/stat.h>
#include <sys/mman.h>
static void fix(char *o, const char *p, size_t n) { size_t i = 0; for (; p[i] && i + 1 < n; i++) o[i] = p[i] == '\\' ? '/' : p[i]; o[i] = 0; }
#define FIX(p) char b_##p[2048]; fix(b_##p, p, sizeof b_##p)
FILE *t3b_fopen(const char *p, const char *m) { FIX(p); return fopen(b_p, m); }
static uint64_t ns(clockid_t c) { struct timespec t; clock_gettime(c, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 1000000000; return 1; }
BOOL QueryPerformanceCounter(LARGE_INTEGER *c) { c->QuadPart = (LONGLONG)ns(CLOCK_MONOTONIC); return 1; }
ULONGLONG GetTickCount64(void) { return ns(CLOCK_MONOTONIC) / 1000000; }
DWORD GetTickCount(void) { return (DWORD)GetTickCount64(); }
void Sleep(DWORD ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 }; nanosleep(&t, NULL); }
/* fibers */
typedef struct Fiber { ucontext_t u; void *stk; size_t n; void (*fn)(void *); void *arg; } Fiber;
static Fiber *s_curf, *s_newf;
static void tramp(void) { Fiber *f = s_newf; f->fn(f->arg); abort(); }
void *ConvertThreadToFiber(void *p) { (void)p; return s_curf = calloc(1, sizeof(Fiber)); }
void *CreateFiberEx(SIZE_T c, SIZE_T r, DWORD fl, void (*fn)(void *), void *arg) {
    (void)c; (void)r; (void)fl; Fiber *f = calloc(1, sizeof *f); f->n = 8u << 20; f->fn = fn; f->arg = arg;
    f->stk = mmap(NULL, f->n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (f->stk == MAP_FAILED) { perror("fiber stack"); abort(); }
    getcontext(&f->u); f->u.uc_stack.ss_sp = f->stk; f->u.uc_stack.ss_size = f->n; f->u.uc_link = NULL;
    makecontext(&f->u, tramp, 0); return f;
}
void SwitchToFiber(void *p) { Fiber *o = s_curf; s_curf = s_newf = p; if (o != p) swapcontext(&o->u, &s_curf->u); }
void DeleteFiber(void *p) { Fiber *f = p; if (f == s_curf) return; munmap(f->stk, f->n); free(f); }
/* files */
BOOL CreateDirectoryA(const char *p, void *sa) { (void)sa; FIX(p); return mkdir(b_p, 0777) == 0; }
BOOL RemoveDirectoryA(const char *p) { FIX(p); return rmdir(b_p) == 0; }
BOOL DeleteFileA(const char *p) { FIX(p); return unlink(b_p) == 0; }
BOOL MoveFileExA(const char *a, const char *b, DWORD f) { (void)f; FIX(a); FIX(b); return rename(b_a, b_b) == 0; }
BOOL CopyFileA(const char *a, const char *b, BOOL fe) { (void)fe; FILE *i = t3b_fopen(a, "rb"), *o = i ? t3b_fopen(b, "wb") : NULL;
    if (!o) { if (i) fclose(i); return 0; } char t[65536]; size_t n; while ((n = fread(t, 1, sizeof t, i)) > 0) fwrite(t, 1, n, o); fclose(i); return fclose(o) == 0; }
static void to_ft(time_t t, FILETIME *f) { uint64_t v = ((uint64_t)t + 11644473600ull) * 10000000ull; f->dwLowDateTime = (DWORD)v; f->dwHighDateTime = (DWORD)(v >> 32); }
static int st_attr(const char *p, WIN32_FILE_ATTRIBUTE_DATA *d) { struct stat s; if (stat(p, &s)) return 0;
    d->dwFileAttributes = S_ISDIR(s.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
    to_ft(s.st_mtime, &d->ftLastWriteTime); d->ftCreationTime = d->ftLastAccessTime = d->ftLastWriteTime;
    d->nFileSizeLow = (DWORD)s.st_size; d->nFileSizeHigh = (DWORD)((uint64_t)s.st_size >> 32); return 1; }
BOOL GetFileAttributesExA(const char *p, int l, void *out) { (void)l; FIX(p); return st_attr(b_p, out); }
DWORD GetFileAttributesA(const char *p) { WIN32_FILE_ATTRIBUTE_DATA d; FIX(p); return st_attr(b_p, &d) ? d.dwFileAttributes : INVALID_FILE_ATTRIBUTES; }
typedef struct { DIR *d; char dir[2048], pat[256]; } Find;
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd) { Find *f = h; struct dirent *e;
    while ((e = readdir(f->d))) { if (fnmatch(f->pat, e->d_name, FNM_CASEFOLD)) continue; char p[2400]; snprintf(p, sizeof p, "%s/%s", f->dir, e->d_name);
        WIN32_FILE_ATTRIBUTE_DATA a; if (!st_attr(p, &a)) continue; memcpy(fd, &a, sizeof a); snprintf(fd->cFileName, sizeof fd->cFileName, "%s", e->d_name); return 1; }
    return 0; }
HANDLE FindFirstFileA(const char *pat, WIN32_FIND_DATAA *fd) { FIX(pat); Find *f = calloc(1, sizeof *f); char *s = strrchr(b_pat, '/');
    if (s) { *s = 0; snprintf(f->dir, sizeof f->dir, "%s", b_pat); snprintf(f->pat, sizeof f->pat, "%s", s + 1); } else { strcpy(f->dir, "."); snprintf(f->pat, sizeof f->pat, "%s", b_pat); }
    if (!strcmp(f->pat, "*.*")) strcpy(f->pat, "*");
    f->d = opendir(f->dir); if (f->d && FindNextFileA(f, fd)) return f; if (f->d) closedir(f->d); free(f); return INVALID_HANDLE_VALUE; }
BOOL FindClose(HANDLE h) { Find *f = h; closedir(f->d); free(f); return 1; }
/* time: fixed when T3B_TIME is set, so runs are identical */
static time_t now(void) { static long fx = -1; if (fx < 0) { const char *e = getenv("T3B_TIME"); fx = e ? atol(e) : 0; } return fx ? (time_t)fx : time(NULL); }
void GetSystemTimeAsFileTime(FILETIME *f) { to_ft(now(), f); }
BOOL FileTimeToLocalFileTime(const FILETIME *a, FILETIME *b) { *b = *a; return 1; }
BOOL FileTimeToSystemTime(const FILETIME *f, SYSTEMTIME *s) { uint64_t v = ((uint64_t)f->dwHighDateTime << 32) | f->dwLowDateTime;
    time_t t = (time_t)((int64_t)(v / 10000000ull) - 11644473600ll); struct tm m; gmtime_r(&t, &m);
    s->wYear = m.tm_year + 1900; s->wMonth = m.tm_mon + 1; s->wDayOfWeek = m.tm_wday; s->wDay = m.tm_mday; s->wHour = m.tm_hour; s->wMinute = m.tm_min; s->wSecond = m.tm_sec; s->wMilliseconds = 0; return 1; }
void GetLocalTime(SYSTEMTIME *s) { FILETIME f; GetSystemTimeAsFileTime(&f); FileTimeToSystemTime(&f, s); }
DWORD GetLastError(void) { return (DWORD)errno; }
int CompareFileTime(const FILETIME *a, const FILETIME *b) { uint64_t x = ((uint64_t)a->dwHighDateTime << 32) | a->dwLowDateTime, y = ((uint64_t)b->dwHighDateTime << 32) | b->dwLowDateTime; return x < y ? -1 : x > y; }
