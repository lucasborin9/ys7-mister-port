/* Ys Seven, headless start: load image.bin at the PSP address and run the translated game on the scheduler. After T3B's main.c. */
#define _GNU_SOURCE
#include "recomp.h"
#include <sched.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <ucontext.h>
void sr_register_all(void);
extern char __executable_start;
/* SR_PROF=<file>: host code addresses sampled every ms (program-relative; bit 0: the graphics thread) */
#define NS (1u << 20)
static uint32_t *s_smp; static volatile unsigned s_ns; static const char *s_prof;
__thread int ys7_is_ge;
static uintptr_t pc_of(void *uc) { ucontext_t *u = uc;
#ifdef __arm__
    return u->uc_mcontext.arm_pc;
#else
    return (uintptr_t)u->uc_mcontext.gregs[REG_RIP];
#endif
}
static void on_prof(int sig, siginfo_t *si, void *uc) { (void)sig; (void)si; const unsigned i = __atomic_fetch_add(&s_ns, 1, __ATOMIC_RELAXED); if (i < NS) s_smp[i] = ((uint32_t)(pc_of(uc) - (uintptr_t)&__executable_start) & ~1u) | (ys7_is_ge != 0); }
static void prof_timer(long us) { struct itimerval it = { { 0, us }, { 0, us } }; setitimer(ITIMER_PROF, &it, NULL); }
void ys7_prof_from(void) { if (s_prof) s_ns = 0; }      /* the measured part starts here */
static void prof_start(void) { s_prof = getenv("SR_PROF"); if (!s_prof) return; s_smp = calloc(NS, 4);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_prof; sa.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGPROF, &sa, NULL); prof_timer(1000); }
void sr_audio_report(void); void pnd_dev_report(void) __attribute__((weak)); void pnd_dev_close(void) __attribute__((weak));
void ys7_exit(int code) {
    sr_audio_report();
    if (s_prof) { prof_timer(0); FILE *f = fopen(s_prof, "wb"); if (f) { fwrite(s_smp, 4, s_ns < NS ? s_ns : NS, f); fclose(f); } }
    if (pnd_dev_report) pnd_dev_report(); if (pnd_dev_close) pnd_dev_close();
    fflush(NULL); _exit(code); }
void ys7_trap(uint32_t a) { fprintf(stderr, "STOP: untranslated function %08x was called\n", a); ys7_exit(8); }
int ys7_misaligned(void *uc) __attribute__((weak));
void ys7_fast_init(void) __attribute__((weak));       /* perf.c: the fast graphics path, when it is built in */
static void on_crash(int sig, siginfo_t *si, void *uc) {
    if (sig == SIGBUS && si->si_code == BUS_ADRALN && ys7_misaligned && ys7_misaligned(uc)) return;
    const uintptr_t pc = pc_of(uc);
    fprintf(stderr, "CRASH signal %d at %p, pc +0x%lx, thread 0x%x, last nid 0x%08x\n", sig, si->si_addr,
            (unsigned long)(pc - (uintptr_t)&__executable_start), sched_current_uid(), sr_last_nid);
    ys7_exit(9); }
static void map_guest(void) {
#ifdef SR_FASTMEM     /* video memory, RAM and the scratchpad at the PSP's own addresses */
    void *a = mmap((void *)0x04000000, 0x08000000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    void *b = mmap((void *)0x00010000, 0x4000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (a != (void *)0x04000000 || b != (void *)0x00010000) { fprintf(stderr, "cannot map guest memory: %p %p\n", a, b); exit(3); }
    g_mem = (uint8_t *)0x08000000;
#endif
}
int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s image.bin base entry   (PSP_ISO=<iso>)\n", argv[0]); return 2; }
    setvbuf(stderr, NULL, _IOLBF, 0);
    static char alt[65536]; stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt }; sigaltstack(&ss, NULL);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_crash; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL);
    { const char *c = getenv("YS7_CPU"); if (c) { cpu_set_t m; CPU_ZERO(&m); CPU_SET(atoi(c), &m); if (sched_setaffinity(0, sizeof m, &m)) perror("affinity"); } }
    map_guest(); sr_mem_init();
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 2; }
    fseek(f, 0, SEEK_END); const long n = ftell(f); rewind(f); uint8_t *img = malloc((size_t)n);
    if (fread(img, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f); sr_load_segment((uint32_t)strtoul(argv[2], NULL, 16), img, (uint32_t)n); free(img);
    static CpuState s; s.vfpuCtrl[0] = s.vfpuCtrl[1] = 0xe4; const uint32_t entry = (uint32_t)strtoul(argv[3], NULL, 16); s.pc = entry;
    sr_register_all(); if (ys7_fast_init) ys7_fast_init(); prof_start(); sched_init(&s); sched_run(entry, 0, 0);
    fprintf(stderr, "game ended\n"); ys7_exit(0); return 0; }
