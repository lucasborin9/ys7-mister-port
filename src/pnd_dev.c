/* pnd_dev.c - see pnd_dev.h. Never sets PND_WAKE_KB. Every wait here ends: a fence that does not move for 2 s ends the
 * program with status 76 (75: dev.c found another core or program there); the start script then loads MiSTer's menu. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "recomp.h"
#include "pnd_dev.h"
#include "dev.h"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>

int  pndtex_bind(const GeState *g, uint32_t *addr, uint32_t *w1) __attribute__((weak));
void pndtex_frame(void) __attribute__((weak));
void pndtex_init(uint32_t core_base, uint32_t bytes, void *(*map)(uint32_t)) __attribute__((weak));
void ys7_exit(int code) __attribute__((weak));
uint64_t pnd_dev_vb;                             /* the vblank of the picture being finished (ys7_present_now's) */

struct PndDevStat pnd_dev_stat;
static pnd_dev *D; static int s_on = -1, s_emu, s_open; static uint32_t s_seq, s_fb; static uint8_t *s_ram; static uint32_t s_vtx, s_own;
#define VTX_BYTES (8u << 20)
#define OWN_BYTES (16u << 20)                    /* own_tex's room at the heap's end when pnd_tex.c has the rest */
/* capture for the reference model (emulated only): YS7_PNDCAP=<vblank>[,<vblank>...], the first frame from each on, to
 * pndcap/ (a list: pndcap/<vblank>/, folders that exist) */
static uint64_t s_cap; static const char *s_caps; static char s_cdir[40] = "pndcap"; static uint32_t *s_cw; static size_t s_cn, s_cm;
/* one thread draws, but the end of the program may come from the other while it does: it takes the lock between two
 * submissions and keeps it, and the mappings stay until the process is gone */
static pthread_mutex_t s_mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static void lock(void) { pthread_mutex_lock(&s_mu); }
static void unlock(void) { pthread_mutex_unlock(&s_mu); }

static void die(const char *what) { fprintf(stderr, "YS7_PND: %s\n", what); s_on = 0; fflush(NULL); if (ys7_exit) ys7_exit(76); _exit(76); }
static void *map_tex(uint32_t a) { return pnd_dev_map(a); }

/* the core counts finished segments and keeps the last one's cycles: two register reads */
static void sample(void) {
    static uint32_t was; static int have; uint32_t f, c; if (s_emu || !s_open) return;
    dev_status(D, &f, &c);
    if (have && f != was) { pnd_dev_stat.segs += f - was; pnd_dev_stat.segs_timed++; pnd_dev_stat.core_cycles += c; }
    was = f; have = 1;
}
void pnd_dev_frame_stats(unsigned *segments, unsigned *core_us, unsigned *fill_kpix) {
    static unsigned long s; static uint64_t c, p; const int on = D && s_open; if (on) sample();
    const unsigned mhz = on ? dev_core_mhz(D) : 0;
    *segments = (unsigned)(pnd_dev_stat.segs - s); *core_us = mhz ? (unsigned)((pnd_dev_stat.core_cycles - c) / mhz) : 0; *fill_kpix = (unsigned)((pnd_dev_stat.fill_px - p) / 1000);
    s = pnd_dev_stat.segs; c = pnd_dev_stat.core_cycles; p = pnd_dev_stat.fill_px;
}

/* the fence has reached v; 0 when it stood still for `us` */
static int fence_to(uint32_t v, double us) {
    if ((int32_t)(dev_fence_read(D) - v) >= 0) return 1;
    const double t0 = dev_now_us(); double moved = t0, now = t0; uint32_t last = dev_fence_read(D); int ok = 1; pnd_dev_stat.waits++;
    for (;;) { sample(); const uint32_t f = dev_fence_read(D); now = dev_now_us();
        if ((int32_t)(f - v) >= 0) break;
        if (f != last) last = f, moved = now; else if (now - moved > us) { ok = 0; pnd_dev_stat.timeouts++; break; }
        usleep(now - t0 < 2000 ? 50 : 200); }
    pnd_dev_stat.fence_us += now - t0; return ok;
}

int pnd_dev_init(void) {
    if (s_on >= 0) return s_on;
    const char *e = getenv("YS7_PND"); const int m = e ? atoi(e) : 0; if (m <= 0) return s_on = 0;
    s_emu = m == 2; unsetenv("PND_WAKE_KB");
    cpu_set_t was; const int have = !sched_getaffinity(0, sizeof was, &was);
    D = dev_open(s_emu, 0);                      /* leaves the program itself when there is no Pinedra core */
    if (have) sched_setaffinity(0, sizeof was, &was);     /* dev_open ties its caller to core 0: the port's own choice stays */
    s_on = s_open = 1; e = getenv("YS7_PNDCAP"); if (e && s_emu) { char *q; s_cap = strtoull(e, &q, 0); if (*q == ',') s_caps = q + 1, snprintf(s_cdir, sizeof s_cdir, "pndcap/%llu", (unsigned long long)s_cap); }
    if (!s_emu && !dev_direct(D, PND_VTX)) { fprintf(stderr, "YS7_PND: no write-combined mapping: slow stores\n"); }
    uint8_t *p = malloc(1 << 20); if (!p) die("no memory");
    memset(p, 0, 1 << 20); if (!s_emu) for (int i = 0; i < 3; i++) for (uint32_t o = 0; o < 2; o++) dev_write(D, pnd_fb((unsigned)i) + (o << 20), p, 1 << 20);
    memset(p, 0xFF, 4096); dev_write(D, PND_WHITE, p, 4096); free(p); dev_drain(D);
    if (pndtex_init) { s_own = PND_SNAP_BASE - OWN_BYTES; pndtex_init(pnd_tex_start(), s_own - pnd_tex_start(), map_tex); } else s_own = pnd_tex_start();
    e = getenv("YS7_PNDINORDER"); dev_in_order(D, e ? atoi(e) : 0);
    unsigned v[3] = { 0, 0, 0 }; const int rel = dev_core_release(D, v);
    fprintf(stderr, "YS7_PND: %s, level %u, core %u.%u.%u%s, %u MHz, bin heap %u MB\n", s_emu ? "emulated" : "Pinedra core", dev_core_version(D), v[0], v[1], v[2], rel ? "" : " (unknown)", dev_core_mhz(D), pnd_bin_size() >> 20);
    atexit(pnd_dev_close); return 1;
}
uint8_t *pnd_dev_map(uint32_t a) { uint8_t *p = dev_direct(D, a); return p ? p : (uint8_t *)(uintptr_t)dev_ptr(D, a); }
unsigned pnd_dev_fb(void) { return s_fb; }
void pnd_dev_flip(void) { s_fb = (s_fb + 1) % 3; }

uint8_t *pnd_dev_frame(uint32_t *va) {
    lock(); if (dev_core_gone()) die("the core is gone");
    if (s_seq >= 2 && !fence_to(s_seq - 1, 2e6)) die("the core stopped: no fence for 2 s");       /* the frame before may still be drawn, the one before that not */
    if (pndtex_frame) pndtex_frame();
    s_vtx = PND_VTX + s_seq % PND_VTX_BUFS * PND_VTX_SIZE; *va = s_vtx; s_cn = 0; unlock();
    uint8_t *p = dev_direct(D, s_vtx); if (p) return p;
    if (!s_ram && posix_memalign((void **)&s_ram, 4096, VTX_BYTES)) die("no memory");
    return s_ram;
}
static void cap_words(const uint32_t *w, unsigned n) {
    if (s_cn + n > s_cm) { s_cm = (s_cn + n) * 2; s_cw = realloc(s_cw, s_cm * 4); if (!s_cw) die("no memory"); }
    memcpy(s_cw + s_cn, w, n * 4); s_cn += n;
}
void pnd_dev_submit(const uint32_t *w, unsigned n) {
    lock(); if (s_cap) cap_words(w, n);
    sample();
    const double t = dev_now_us(); if (!s_ram) dev_direct_done(D);
    if (!s_ram) dev_submit(D, w, n); else { cap_words(w, n); }        /* strongly ordered: all of it once the vertices are there */
    pnd_dev_stat.copy_us += dev_now_us() - t; unlock();
}
static void capture(uint32_t vused, uint32_t i0, uint32_t i1);
void pnd_dev_end(uint32_t vused, uint32_t i0, uint32_t i1) {
    lock();
    if (s_ram) { dev_write(D, s_vtx, s_ram, (vused + 7) & ~7u); if (i1 > i0) dev_write(D, s_vtx + i0, s_ram + i0, (i1 - i0 + 7) & ~7u); dev_submit(D, s_cw, (unsigned)s_cn); }
    const uint32_t f[3] = { (uint32_t)OP_FENCE << 24, PND_FENCE, ++s_seq }; dev_submit(D, f, 3); if (s_emu) dev_fence_emulate(D, s_seq);
    pnd_dev_stat.frames++;
    if (s_cap && pnd_dev_vb >= s_cap) { capture(vused, i0, i1); s_cap = 0; if (s_caps && *s_caps) { char *q; s_cap = strtoull(s_caps, &q, 0); s_caps = *q ? q + 1 : NULL; snprintf(s_cdir, sizeof s_cdir, "pndcap/%llu", (unsigned long long)s_cap); } }
    if (!s_emu && !(s_seq & 255) && dev_bin_overflow(D)) fprintf(stderr, "YS7_PND: the bin heap overflowed: triangles missing\n");
    unlock();
}
void pnd_dev_close(void) {
    if (!s_open) return;
    struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 1; const int got = !pthread_mutex_timedlock(&s_mu, &t);
    if (!s_open) { if (got) unlock(); return; }
    s_open = 0; if (got && !dev_core_gone()) { dev_drain(D); fence_to(s_seq, 5e5); }      /* the lock stays: nothing more is handed over */
}
double pnd_dev_wait_ms(void) { static double was; const double n = pnd_dev_stat.fence_us, d = n - was; was = n; return d / 1e3; }
void pnd_dev_report(void) { if (!pnd_dev_stat.frames) return; const double n = (double)pnd_dev_stat.frames;
    uint32_t fr = 0, cy = 0; if (s_open) dev_status(D, &fr, &cy);
    fprintf(stderr, "YS7_PND frames %lu | waiting for the core %.2f ms a frame (%lu waits, %lu timeouts) | submitting %.2f ms | textures new %lu, %.1f MB | core: %u frames, last %.2f ms\n",
        pnd_dev_stat.frames, pnd_dev_stat.fence_us / 1e3 / n, pnd_dev_stat.waits, pnd_dev_stat.timeouts, pnd_dev_stat.copy_us / 1e3 / n, pnd_dev_stat.tex_new, (double)pnd_dev_stat.tex_bytes / 1048576.0, fr, D && s_open ? cy / (dev_core_mhz(D) * 1e3) : 0.0); }

/* ---- textures pnd_tex.c does not take (images the CPU put into video memory), or all without it: decoded by ge.c,
 * slowly but right, RGBA8888 in 4 x 4 blocks ---- */
#define TN 4096
static struct { uint64_t key; uint32_t base; } s_t[TN]; static uint32_t s_tnext, s_tn;
static struct { uint32_t a, k, gen; unsigned long fr; uint32_t base; } s_m[256];
static uint64_t mix(uint64_t h, uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; return h ^ h >> 29; }
static uint32_t lg(int n) { return n <= 1 ? 0 : 31u - (uint32_t)__builtin_clz((unsigned)n); }
static uint32_t own_tex(const GeState *g) {
    const uint32_t k = g->tex_fmt | (uint32_t)g->tex_w << 4 | (uint32_t)g->tex_h << 16 ^ g->tex_bufw << 9 ^ (uint32_t)g->tex_swizzle << 30 ^ (g->tex_fmt >= 4 ? g->clut_fmt * 0x9E3779B1u : 0);
    const uint32_t gen = g->tex_fmt >= 4 ? g->clut_gen : 0, mi = (g->tex_addr >> 4 ^ k * 0x9E3779B1u >> 24 ^ gen * 7) & 255;
    if (s_m[mi].a == g->tex_addr && s_m[mi].k == k && s_m[mi].gen == gen && s_m[mi].fr == pnd_dev_stat.frames + 1) return s_m[mi].base;
    static const uint8_t bpp[16] = { 16, 16, 16, 32, 4, 8, 16, 32, 4, 8, 8, 8, 8, 8, 8, 8 };
    const uint32_t bw = g->tex_bufw ? g->tex_bufw : (uint32_t)g->tex_w, n = bw * (uint32_t)g->tex_h * bpp[g->tex_fmt & 15] / 8; uint64_t h = mix(mix(7, k), n);
    const uint8_t *s = SR_HOST(g->tex_addr); for (uint32_t i = 0; i + 8 <= n; i += 8) { uint64_t v; memcpy(&v, s + i, 8); h = mix(h, v); }
    if (g->tex_fmt >= 4) for (int i = 0; i < 1024; i += 8) { uint64_t v; memcpy(&v, g->clutram + i, 8); h = mix(h, v); }
    if (!h) h = 1; uint32_t base = 0, x = (uint32_t)(h >> 20) & (TN - 1);
    for (; s_t[x].key; x = (x + 1) & (TN - 1)) if (s_t[x].key == h) { base = s_t[x].base; break; }
    if (!base) {
        const uint32_t w = (uint32_t)g->tex_w, hh = (uint32_t)g->tex_h, W = w < 4 ? 4 : w, H = hh < 4 ? 4 : hh, nb = W * H * 4, room = PND_SNAP_BASE - s_own;
        if (s_tnext + nb > room || s_tn > TN * 3 / 4) {       /* full: once nothing is being drawn, from the start (this frame's earlier textures may be lost) */
            if (s_seq) fence_to(s_seq, 2e6); memset(s_t, 0, sizeof s_t); memset(s_m, 0, sizeof s_m); s_tnext = s_tn = 0; x = (uint32_t)(h >> 20) & (TN - 1); }
        uint32_t *t = malloc(w * hh * 4 + 16), *o = malloc(nb); if (!t || !o) die("no memory");
        ge_decode_tex_rgba(t);
        for (uint32_t v = 0; v < H; v++) for (uint32_t u = 0; u < W; u++) o[(v >> 2) * (W >> 2) * 16 + (u >> 2) * 16 + (v & 3) * 4 + (u & 3)] = t[(v % hh) * w + u % w];
        base = s_own + s_tnext; s_tnext += (nb + 63) & ~63u; dev_write(D, base, o, nb); free(t); free(o);
        s_t[x].key = h; s_t[x].base = base; s_tn++; pnd_dev_stat.tex_new++; pnd_dev_stat.tex_bytes += nb; }
    s_m[mi].a = g->tex_addr; s_m[mi].k = k; s_m[mi].gen = gen; s_m[mi].fr = pnd_dev_stat.frames + 1; s_m[mi].base = base; return base;
}
int pnd_dev_tex(const GeState *g, uint32_t *addr, uint32_t *w1) {
    if (pndtex_bind && pndtex_bind(g, addr, w1)) return 1;
    if (g->tex_w <= 0 || g->tex_h <= 0) return 0;
    *addr = own_tex(g);
    *w1 = lg(g->tex_w) | lg(g->tex_h) << 4 | (g->tex_wrap & 1) << 16 | (g->tex_wrap >> 8 & 1) << 18 | (g->tex_filter & 1) << 20 | (g->tex_filter >> 8 & 1) << 23;
    return 1;
}
static void put(const char *n, uint32_t a, uint32_t bytes) {       /* empty blocks are left out (a hole reads as zeros) */
    static const uint8_t z[65536]; char p[96]; snprintf(p, sizeof p, "%s/%08x.%s", s_cdir, a, n); FILE *f = fopen(p, "wb"); if (!f) die("no pndcap folder"); const uint8_t *m = (const uint8_t *)(uintptr_t)dev_ptr(D, a);
    for (uint32_t o = 0; o < bytes; o += 65536) { const uint32_t k = bytes - o < 65536 ? bytes - o : 65536; if (memcmp(m + o, z, k)) { fseek(f, (long)o, SEEK_SET); fwrite(m + o, 1, k, f); } } fclose(f); }
static void capture(uint32_t vused, uint32_t i0, uint32_t i1) {
    put("mem", s_vtx, vused); if (i1 > i0) put("mem", s_vtx + i0, i1 - i0); put("mem", PND_WHITE, 4096); put("mem", pnd_tex_start(), pndtex_bind ? PND_SNAP_BASE - pnd_tex_start() : s_tnext);
    char p[96]; snprintf(p, sizeof p, "%s/ring.bin", s_cdir); FILE *f = fopen(p, "wb"); if (f) { fwrite(s_cw, 4, s_cn, f); fclose(f); }
    fprintf(stderr, "YS7_PND captured the frame at vblank %llu: %lu words, %u bytes of vertices\n", (unsigned long long)pnd_dev_vb, (unsigned long)s_cn, vused);
}
