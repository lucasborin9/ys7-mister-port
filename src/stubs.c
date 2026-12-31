/* Ys Seven, headless: stand-ins for the PC port's window, sound device, film decoder and T3B-only parts. After T3B's stubs.c.
 *   YS7_END=<n>    stop at vblank n          YS7_SHOT=<n>   the shown picture as shot_<vblank>.ppm every n vblanks (from YS7_SHOTFROM on)
 *   YS7_POKE=<vblank>,<old>,<new>  test aid: every 32-bit <old> in memory becomes <new> (e.g. a boss's HP)
 *   YS7_PADLOAD=1  first taps cross until a save is loaded; the script, YS7_FROM and YS7_END then count as if that had been vblank 420
 *   YS7_PAD=<file> lines "from to period width hexmask lx ly": from..to vblanks, mask held for the first width of each period */
#define _GNU_SOURCE
#include <signal.h>
#include "recomp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
void ys7_exit(int code); uint64_t sched_vblank_count(void); void sched_dump_threads(void);
void gui_init(const char *t) { (void)t; }
int gui_on(void) { return 1; }
/* input.c has the real ones; the slow bring-up build has no controller */
__attribute__((weak)) uint32_t gui_buttons(void) { return 0; }
__attribute__((weak)) void gui_analog(uint8_t *x, uint8_t *y) { if (x) *x = 128; if (y) *y = 128; }
__attribute__((weak)) void gui_toast(const char *m) { fprintf(stderr, "toast: %s\n", m); }
__attribute__((weak)) int gui_cfg_get(const char *k, int d) { (void)k; return d; }
void input_vblank(void) __attribute__((weak)); extern uint32_t in_fb __attribute__((weak)), in_stride __attribute__((weak)); extern int in_fmt __attribute__((weak));
int sdl3vk_cfg_get(const char *k, int d) { (void)k; return d; }
__attribute__((weak)) int gui_dialog(const char *title, const char *const *it, int n, const char *const *det, int *sel, const char *help) {
    (void)det; (void)sel; (void)help; fprintf(stderr, "dialog: %s (%d) -> %s\n", title ? title : "", n, n > 0 && it ? it[0] : "-"); return 1; }
static void shot(uint32_t fb, int fmt, uint32_t stride, uint64_t vb) {
    char n[64]; snprintf(n, sizeof n, "shot_%06llu.ppm", (unsigned long long)vb); FILE *f = fopen(n, "wb"); if (!f) return;
    fprintf(f, "P6\n480 272\n255\n"); if (!(fb & 0x0F000000u)) fb |= 0x04000000u;
    for (int y = 0; y < 272; y++) for (int x = 0; x < 480; x++) { uint8_t c[3]; const uint32_t i = (uint32_t)y * stride + (uint32_t)x;
        if (fmt == 3) { const uint32_t p = MEM_R32(fb + i * 4); c[0] = p; c[1] = p >> 8; c[2] = p >> 16; }
        else { const uint32_t p = MEM_R16(fb + i * 2);
            if (fmt == 0) { c[0] = (p & 31) << 3; c[1] = ((p >> 5) & 63) << 2; c[2] = (p >> 11) << 3; }
            else if (fmt == 1) { c[0] = (p & 31) << 3; c[1] = ((p >> 5) & 31) << 3; c[2] = ((p >> 10) & 31) << 3; }
            else { c[0] = (p & 15) << 4; c[1] = p & 0xF0; c[2] = (p >> 4) & 0xF0; } }
        fwrite(c, 1, 3, f); }
    fclose(f); }
static unsigned env_u(const char *k) { const char *e = getenv(k); return e ? (unsigned)atoi(e) : 0; }
void ys7_present(uint32_t fb, int fmt, uint32_t stride) __attribute__((weak));   /* perf.c */
static unsigned s_frames; static uint32_t s_fb, s_stride; static int s_fmt;
/* YS7_BURN=<ms>: every picture costs the game's thread that much more (tests of slow scenes at normal speed) */
static void burn(void) { static int ms = -1; if (ms < 0) ms = (int)env_u("YS7_BURN"); if (!ms) return; struct timespec t, t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    do clock_gettime(CLOCK_MONOTONIC, &t); while ((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000 < ms); }
void gui_present(uint32_t fb, int fmt, uint32_t stride) { burn(); if (ys7_present) ys7_present(fb, fmt, stride); if (&in_fb) { in_fb = fb; in_fmt = fmt; in_stride = stride; } s_frames++; s_fb = fb; s_fmt = fmt; s_stride = stride; }
void ys7_peek(void); void ys7_report(void) __attribute__((weak));
/* the test's clock: the time to the title differs at normal speed, so it can start when the save is loaded. -1: not yet */
int64_t ys7_test_vb(uint64_t vb) {
    static int on = -1; static int64_t off = -1; extern int g_savedata_loads; if (on < 0) on = env_u("YS7_PADLOAD") != 0; if (!on) return (int64_t)vb;
    if (off < 0) { if (g_savedata_loads < 1) return -1; off = (int64_t)vb; fprintf(stderr, "YS7 test: the save was loaded at vb %llu\n", (unsigned long long)vb); }
    return (int64_t)vb - off + 420; }
static volatile sig_atomic_t s_stop; int ys7_stopping(void) { return s_stop; } static void on_term(int s) { (void)s; s_stop = 1; }      /* asked to stop: still report */
void gui_vblank(void) {
    ys7_peek(); if (input_vblank) input_vblank();
    static unsigned end, every, init; if (!init) { init = 1; signal(SIGTERM, on_term); end = env_u("YS7_END"); every = env_u("YS7_SHOT"); }
    const uint64_t vb = sched_vblank_count();
    static int64_t from = -1; if (from < 0) from = env_u("YS7_SHOTFROM");
    if (every && s_stride && vb % every == 0 && vb >= (uint64_t)from) shot(s_fb, s_fmt, s_stride, vb);
    if (vb % 300 == 0) fprintf(stderr, "YS7 vb %llu pictures %u fb %08x fmt %d\n", (unsigned long long)vb, s_frames, s_fb, s_fmt);
    { static unsigned last, dumped; static uint64_t since; if (s_frames != last) { last = s_frames; since = vb; dumped = 0; }   /* no new picture for 5 seconds: who waits for what */
      else if (!dumped && vb - since >= 300) { dumped = 1; fprintf(stderr, "YS7 no new picture since vb %llu\n", (unsigned long long)since); sched_dump_threads(); } }
    { static int st; static unsigned at, was, now; if (!st) { st = 1; const char *e = getenv("YS7_POKE"); if (!e || sscanf(e, "%u,%u,%u", &at, &was, &now) != 3) at = 0; }
      if (at && vb == at) for (uint32_t a = 0x08800000u; a < 0x0A000000u; a += 4) {
          const uint32_t v = MEM_R32(a); float f; memcpy(&f, &v, 4);
          if (v == was) { MEM_W32(a, now); fprintf(stderr, "YS7 poke %08x\n", a); }
          else if (f == (float)was) { f = (float)now; uint32_t w; memcpy(&w, &f, 4); MEM_W32(a, w); fprintf(stderr, "YS7 poke %08x (float)\n", a); } } }
    if (ys7_test_vb(vb) < 0 && vb > 6000) { fprintf(stderr, "YS7 test: the save was never loaded\n"); s_stop = 1; }
    if ((end && ys7_test_vb(vb) >= (int64_t)end) || s_stop) { if (ys7_report) ys7_report(); ys7_exit(s_stop ? 5 : 0); } }
void ctrlsrv_apply(uint32_t *b, uint8_t *x, uint8_t *y) {
    static struct { unsigned a, z, p, w, m, lx, ly; } r[4096]; static int n = -1;
    if (n < 0) { n = 0; const char *e = getenv("YS7_PAD"); FILE *f = e ? fopen(e, "r") : NULL; char l[200];
        while (f && n < 4096 && fgets(l, sizeof l, f)) if (sscanf(l, "%u %u %u %u %x %u %u", &r[n].a, &r[n].z, &r[n].p, &r[n].w, &r[n].m, &r[n].lx, &r[n].ly) == 7) n++;
        if (f) fclose(f); }
    const int64_t tv = ys7_test_vb(sched_vblank_count()); if (tv < 0) { if (sched_vblank_count() % 45 < 6) *b |= 0x4000; return; }
    const uint64_t vb = (uint64_t)tv;
    for (int i = 0; i < n; i++) if (vb >= r[i].a && vb < r[i].z && r[i].p) { if ((vb - r[i].a) % r[i].p < r[i].w) *b |= r[i].m;
        if (r[i].lx != 128 || r[i].ly != 128) { *x = (uint8_t)r[i].lx; *y = (uint8_t)r[i].ly; } } }
uint32_t ctrlsrv_take_presses(void) { return 0; }
/* sound device: none; the mixer still runs */
__attribute__((weak)) int sr_audio_init(void) { return 0; }
__attribute__((weak)) void sr_audio_push(int ch, const int16_t *lr, int n, int l, int r) { (void)ch; (void)lr; (void)n; (void)l; (void)r; }
__attribute__((weak)) int sr_audio_block_frames(void) { return 1024; }
__attribute__((weak)) int sr_audio_extra_lead(int ch) { (void)ch; return 0; }
__attribute__((weak)) void sr_audio_totals(unsigned *g, unsigned *d, int *l) { *g = *d = 0; *l = 0; }
__attribute__((weak)) int sr_audio_low(void) { return 0; }
__attribute__((weak)) void sr_audio_report(void) {}
__attribute__((weak)) int sr_audio_queued(int ch) { (void)ch; return -1; }
/* T3B's camera, cheats, mods and report tools: not for this game */
void sr_twinstick_tick(void) {}
void sr_twinstick_filter(uint32_t *b, uint8_t *x, uint8_t *y) { (void)b; (void)x; (void)y; }
int sr_func_hook(CpuState *s, uint32_t a) { (void)s; (void)a; return 0; }
void sr_report_view(uint32_t a, uint32_t b, int c, unsigned d) { (void)a; (void)b; (void)c; (void)d; }
void sr_report_pad(uint32_t a, uint8_t b, uint8_t c, uint32_t d, uint8_t e, uint8_t f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void sr_report_game_frame(void) {}
volatile int g_drawlog_on;
void sdl3vk_request_screenshot_named(const char *n) { (void)n; }
int sr_osk_input(const wchar_t *d, const wchar_t *i, wchar_t *o, int cap) { (void)d; (void)i; if (cap > 0) o[0] = 0; return 0; }
void gegpu_flush(const char *r) { (void)r; }
int gui_pad_present(void) { return 1; }
__attribute__((weak)) unsigned long g_audio_frames[8];
float g_script_rx, g_script_ry;
/* YS7_CALLS=from,to: between these vblanks, count every system call by thread and call chain (code addresses found on the stack);
 * the table is printed at "to" */
void ys7_syscall(CpuState *s, uint32_t nid) {
    static int on = -1; static unsigned from, to; static struct { uint32_t k[7]; unsigned n; } t[512]; static int nt;
    if (on < 0) { const char *e = getenv("YS7_CALLS"); on = e && sscanf(e, "%u,%u", &from, &to) == 2; }
    if (!on) return;
    const uint64_t vb = sched_vblank_count(); if (vb < from) return;
    if (vb >= to) { on = 0; const char *sr_nid_name_ext(uint32_t); fprintf(stderr, "YS7 calls %u..%u\n", from, to);
        for (int i = 0; i < nt; i++) { fprintf(stderr, "  %6u thr %x %s", t[i].n, t[i].k[0], sr_nid_name_ext(t[i].k[1])); for (int j = 2; j < 7; j++) fprintf(stderr, " %08x", t[i].k[j]); fputc('\n', stderr); } return; }
    uint32_t k[7] = { sched_current_uid(), nid, s->r[31] }; int n = 3;
    for (uint32_t a = s->r[29], i = 0; i < 400 && n < 7 && a + i * 4 < 0x0a000000u; i++) { const uint32_t v = MEM_R32(a + i * 4);
        if (v >= 0x08804000u && v < 0x08a396d8u && !(v & 3)) { const uint32_t w = MEM_R32(v - 8); if (w >> 26 == 3 || (w & 0xfc00003f) == 9) k[n++] = v; } }
    int i = 0; while (i < nt && memcmp(t[i].k, k, sizeof k)) i++;
    if (i == nt) { if (nt == 512) return; memcpy(t[nt++].k, k, sizeof k); }
    t[i].n++; }

/* YS7_PEEK=8a76f7c+6b9c8+1f0,8a8193c,...: prints these words whenever one changes; each + but the first number reads a pointer and adds the offset */
void ys7_peek(void) {
    static const char *e; static int on = -1; static uint32_t last[16]; static int first = 1; if (on < 0) { e = getenv("YS7_PEEK"); on = e != NULL; } if (!on) return;
    uint32_t v[16]; int n = 0, ch = first; for (const char *p = e; *p && n < 16;) { char *q; uint32_t a = (uint32_t)strtoul(p, &q, 16);
        while (*q == '+') { const uint32_t o = (uint32_t)strtoul(q + 1, &q, 16); a = a >= 0x08800000u && a < 0x0C000000u ? MEM_R32(a) + o : 0; }
        v[n] = a >= 0x04000000u && a < 0x0C000000u ? MEM_R32(a & ~3u) : 0xEEEEEEEEu; if (v[n] != last[n]) ch = 1; n++; p = *q == ',' ? q + 1 : q + strlen(q); }
    if (ch) { fprintf(stderr, "peek vb %llu:", (unsigned long long)sched_vblank_count()); for (int i = 0; i < n; i++) fprintf(stderr, " %08x", v[i]); fputc('\n', stderr); } memcpy(last, v, sizeof v); first = 0; }
/* patches/patch_null.py */
void ys7_noface(uint32_t leader) { const uint32_t t = MEM_R32(leader + 1120); fprintf(stderr, "YS7 vb %llu: an event without anybody to face (target %08x, flags %08x)\n", (unsigned long long)sched_vblank_count(), t, t ? MEM_R32(t + 84) : 0); }
