/* The fast graphics path's glue and the frame timer (after T3B's stubs.c). Built into the fast programs only.
 *   YS7_CSV=<file>    every picture, a line each            YS7_FROM=<vblank>  the measured part starts there (profile, averages)
 *   YS7_SOFT=1        gefast.c's triangles go to ge.c's software drawing (checks on the PC)
 * Run with SR_NOVBPACE=1 the program does not wait for the clock: "us" is then the whole cost of a picture. */
#define _GNU_SOURCE
#include "recomp.h"
#include "ge_shared.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
uint64_t sched_vblank_count(void), sched_idle_us(void); int sched_vbl_paced(void); int64_t ys7_test_vb(uint64_t);
void ge_thread_init(void), ge_thread_report(void), ge_thread_drain(void); int ge_thread_present(uint32_t, int, uint32_t, uint64_t);
void gefast_init(void), gefast_frame(void), gefast_begin(void), gefast_report(void), gefast_cmp_report(void), gefast_new_draw(void); unsigned long gefast_end(unsigned long *kept);
void gefast_legacy_out(const GeVtx *, const GeVtx *, const GeVtx *, int); void gefast_legacy_sprite(const GeVtx *, const GeVtx *, int);
double pnd_dev_wait_ms(void); void pnd_dev_frame_stats(unsigned *, unsigned *, unsigned *); void ys7_prof_from(void);
extern uint64_t pnd_dev_vb, ys7_wait_us, ys7_scan_us; extern int g_gefast, g_gethread;
uint64_t ys7_ge_us; unsigned long ys7_tris, ys7_draws; static unsigned long s_lines, s_points, s_xfers;
int ys7_ge_skip; static FILE *s_csv; static unsigned s_from; static int s_soft;
static uint64_t us(clockid_t c) { struct timespec t; clock_gettime(c, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000; }
static struct { uint64_t n, us, ge, wait, fence, core, max, vb0, vb1, work, wmax, need; unsigned over, late, stall; } A;
static int n_tri(const GeVtx *a, const GeVtx *b, const GeVtx *c, int p) { ys7_tris++; if (g_gefast > 0) gefast_legacy_out(a, b, c, p); return 1; }
static int n_two(const GeVtx *a, const GeVtx *b, int p) { ys7_tris += 2; if (g_gefast > 0) gefast_legacy_sprite(a, b, p); return 1; }
static int n_line(const GeVtx *a, const GeVtx *b, int p) { (void)a; (void)b; (void)p; s_lines++; return 1; }
static int n_pt(const GeVtx *a, int p) { (void)a; (void)p; s_points++; return 1; }
/* block copies; YS7_XFLOG=<n>: the first n in the log */
static void xf_log(uint32_t s) { static int n = -1; if (n < 0) { const char *e = getenv("YS7_XFLOG"); n = e ? atoi(e) : 0; } if (n <= 0) return; n--; const GeState *g = ge_state_ptr();
    fprintf(stderr, "XFER vb %llu cmd %06x src %06x w %06x dst %06x w %06x size %06x from %06x to %06x\n", (unsigned long long)sched_vblank_count(), s, g->xf_src, g->xf_srcw, g->xf_dst, g->xf_dstw, g->xf_size, g->xf_spos, g->xf_dpos); }
static int n_xfer(uint32_t s) { extern int gefast_xfer(void); s_xfers++; xf_log(s); return gefast_xfer(); }
static void n_draw(const GeDrawInfo *d) { (void)d; ys7_draws++; gefast_new_draw(); }
static int n_soft(uint32_t s) { s_xfers++; xf_log(s); return 0; }
static void n_count(const GeDrawInfo *d) { (void)d; ys7_draws++; }
extern int pndtex_sum_on; extern uint64_t pndtex_sum;
void ys7_fast_init(void) {
    gefast_init();
    { const char *e = getenv("YS7_TEXSUM"); pndtex_sum_on = e ? atoi(e) : 0; }
    static GeGpuHooks h; s_soft = getenv("YS7_SOFT") || getenv("YS7_GECMP");
    if (!getenv("YS7_SOFT")) { h.tri = n_tri; h.sprite = n_two; h.line = n_line; h.point = n_pt; h.xfer = n_xfer; h.draw_begin = n_draw; } else { h.xfer = n_soft; h.draw_begin = n_count; }
    ge_set_gpu_hooks(&h); ge_thread_init(); const char *e = getenv("YS7_FROM"); s_from = e ? (unsigned)atoi(e) : 0;
    if ((e = getenv("YS7_CSV")) && (s_csv = fopen(e, "w"))) fprintf(s_csv, "vblank,us,ge_us,ge_cpu_us,draws,tris,kept,bytes,game_wait_us,scan_us,fence_us,segments,core_us,fill_kpix,work_us\n"); }
/* YS7_PICHASH=1 with YS7_SOFT=1: a checksum of every picture in the log, to compare whole runs */
static void pic_hash(uint32_t fb, int fmt, uint32_t stride, uint64_t vb) { static int on = -1; if (on < 0) on = getenv("YS7_PICHASH") != NULL; if (!on) return;
    static unsigned n; const uint32_t bpp = fmt == 3 ? 4 : 2; const uint8_t *p = (const uint8_t *)SR_HOST(0x04000000u | (fb & 0x1FFFFFu)); uint64_t h = 1469598103934665603ull;
    for (int y = 0; y < 272; y++) for (uint32_t x = 0; x < 480 * bpp; x += 4) { uint32_t w; memcpy(&w, p + (uint32_t)y * stride * bpp + x, 4); if (bpp == 4) w &= 0xFFFFFF; h = (h ^ w) * 1099511628211ull; }
    fprintf(stderr, "PIC %u vb %llu %016llx\n", n++, (unsigned long long)vb, (unsigned long long)h); }
/* on the graphics thread when there is one, else on the game's */
void ys7_present_now(uint32_t fb, int fmt, uint32_t stride, uint64_t vb) {
    { extern void ys7_flat_frame(void); ys7_flat_frame(); } pic_hash(fb, fmt, stride, vb); if (pndtex_sum_on) { static unsigned n; fprintf(stderr, "PIC %u vb %llu %016llx\n", n++, (unsigned long long)vb, (unsigned long long)pndtex_sum); pndtex_sum = 0; }
    pnd_dev_vb = vb; static uint64_t t0, g0, w0, c0, u0, i0; const uint64_t idle = sched_idle_us(); static unsigned long d0, r0; static int on;
    unsigned long kept = 0, bytes = 0; if (!s_soft) { const uint64_t e = us(CLOCK_MONOTONIC); bytes = gefast_end(&kept); gefast_begin(); ys7_ge_us += us(CLOCK_MONOTONIC) - e; }
    const uint64_t t = us(CLOCK_MONOTONIC), c = us(CLOCK_THREAD_CPUTIME_ID), f = s_soft ? 0 : (uint64_t)(pnd_dev_wait_ms() * 1000.0); unsigned sg = 0, cu = 0, fk = 0; if (!s_soft) pnd_dev_frame_stats(&sg, &cu, &fk);
    const uint64_t d = t - t0, work = d > idle - i0 ? d - (idle - i0) : 0; const int in = on; if (!on && ys7_test_vb(vb) >= (int64_t)s_from) { on = 1; ys7_prof_from(); A.vb0 = vb; }
    if (in) { A.n++; A.us += d; A.ge += c - u0; A.wait += ys7_wait_us - w0; A.fence += f; A.core += cu; if (d > A.max) A.max = d; A.over += d > 33367; { const uint64_t gw = c - u0 + f, need = g_gethread && gw > work ? gw : work; A.work += work; A.need += need; if (need > A.wmax) A.wmax = need; A.late += need > 33367; } A.stall += d > 50050; A.vb1 = vb; }
    if (s_csv && t0) fprintf(s_csv, "%llu,%llu,%llu,%llu,%lu,%lu,%lu,%lu,%llu,%llu,%llu,%u,%u,%u,%llu\n", (unsigned long long)vb, (unsigned long long)d, (unsigned long long)(ys7_ge_us - g0), (unsigned long long)(c - u0), ys7_draws - d0, ys7_tris - r0, kept, bytes,
            (unsigned long long)(ys7_wait_us - w0), (unsigned long long)(ys7_scan_us - c0), (unsigned long long)f, sg, cu, fk, (unsigned long long)work);
    i0 = idle; t0 = t; g0 = ys7_ge_us; w0 = ys7_wait_us; c0 = ys7_scan_us; u0 = c; d0 = ys7_draws; r0 = ys7_tris; gefast_frame(); }
void ys7_present(uint32_t fb, int fmt, uint32_t stride) { const uint64_t vb = sched_vblank_count(); if (!ge_thread_present(fb, fmt, stride, vb)) ys7_present_now(fb, fmt, stride, vb); }
void ys7_report(void) { ge_thread_drain(); gefast_report(); gefast_cmp_report(); ge_thread_report(); if (s_csv) fclose(s_csv);
    fprintf(stderr, "YS7 lines %lu, points %lu, block copies %lu\n", s_lines, s_points, s_xfers);
    if (A.n && sched_vbl_paced()) fprintf(stderr, "SPEED at normal game speed: %.1f ms of work a picture on average (the busier core; the game %.1f, the graphics %.1f), most %.1f ms, %.0f%% over 33.4 ms | %.1f pictures a second (30 is full speed), %u of %llu took longer than 50 ms\n", A.need / 1e3 / A.n, A.work / 1e3 / A.n, (A.ge + A.fence) / 1e3 / A.n, A.wmax / 1e3, 100.0 * A.late / A.n, 1e6 * A.n / A.us, A.stall, (unsigned long long)A.n);
    if (A.n) fprintf(stderr, "RESULT vblanks %llu to %llu, %llu pictures: %.1f ms a picture on average, slowest %.1f ms, %.0f%% over 33.4 ms, %.2f vblanks a picture | graphics thread %.1f ms, game waited for it %.1f ms, it waited for the core %.1f ms, core at least %.1f ms\n",
        (unsigned long long)A.vb0, (unsigned long long)A.vb1, (unsigned long long)A.n, A.us / 1e3 / A.n, A.max / 1e3, 100.0 * A.over / A.n, (double)(A.vb1 - A.vb0) / A.n, A.ge / 1e3 / A.n, A.wait / 1e3 / A.n, A.fence / 1e3 / A.n, A.core / 1e3 / A.n); }
int __real_ge_run_ctx(GeListCtx *c); int __wrap_ge_run_ctx(GeListCtx *c) { const uint64_t t = us(CLOCK_MONOTONIC); const int r = __real_ge_run_ctx(c); ys7_ge_us += us(CLOCK_MONOTONIC) - t; return r; }
