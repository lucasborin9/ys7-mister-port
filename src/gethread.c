/* Graphics on the second core. The game's core walks every new piece of the display list itself. It delivers the list's
 * callbacks at once, exactly as the one-core version does, and writes a flat private copy of the commands (no jumps or
 * calls: the game rewrites bones, fog and matrices in called lists within a frame), with copies of the small vertex
 * buffers, which the game also reuses. The second core executes only that copy; what it still reads from the game's
 * memory are large or cached meshes and textures. It may lag until the game queues its next list.
 * YS7_GETHREAD: 0 off, 1 on, 2 = as late as allowed (test: the worst lag, deterministic). */
#define _GNU_SOURCE
#include "recomp.h"
#include "ge_shared.h"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <sys/resource.h>
#include <errno.h>
int g_gechk, g_gethread;                       /* the game's core reads this once running */
enum { I_RUN, I_PRESENT };
typedef struct { uint32_t op, a, b, c; uint64_t vb; } Item;
#define NI 4096u
static Item s_it[NI]; static uint32_t s_put, s_vis, s_done;    /* put: game only; vis: published; done: finished by the worker */
static int s_newpic = 1;            /* a picture has been shown since the last list */
static int s_sleep, s_gwait, s_release;                       /* s_release: lazy mode, run up to here */
/* YS7_GECHK=1: does the second core still find what was there when the game handed it over? */
typedef struct { uint32_t a, v, n, k; } Ck; static Ck *s_ckw; static uint32_t s_cwp, s_cwg; static unsigned long s_ckn[4], s_ckbad[4]; enum { NW = 1 << 18 };
static uint32_t ck_mem(uint32_t a, uint32_t n) { const uint8_t *q = (const uint8_t *)SR_HOST(a); uint32_t h = 2166136261u; for (uint32_t i = 0; i < n; i++) h = (h ^ q[i]) * 16777619u; return h; }
static void ck_put(int kind, uint32_t a, uint32_t n) { if (!s_ckw) s_ckw = malloc(sizeof(Ck) * NW); s_ckw[s_cwp++ % NW] = (Ck){ a, ck_mem(a, n), n, (uint32_t)kind }; }
static void ck_run(uint32_t to) { static const char *kn[4] = { "vertices", "indices", "palette", "texture" }; for (; s_cwg != to; s_cwg++) { const Ck *k = &s_ckw[s_cwg % NW]; s_ckn[k->k]++;
    if (ck_mem(k->a, k->n) != k->v && s_ckbad[k->k]++ < 60) fprintf(stderr, "GECHK %s changed %08x, %u bytes\n", kn[k->k], k->a, k->n); } }
/* s_arena, s_cmd: the buffers of the picture being recorded. There are two of each, so that the game can be one picture ahead of the drawing
 * (YS7_AHEAD=0: not): s_mark says up to where a bank's last picture goes, and the bank is free once that is drawn */
static uint32_t s_arena, s_aput, s_cmd, s_cput, s_cfrom, s_amax, s_cmax, s_arena0, s_cmd0, s_bank, s_mark[2]; static int s_ahead; enum { ARENA = 0xB0000, CMDS = 0x60000 };
/* copies of small textures, one set for each of the two pictures (see shadow) */
typedef struct { uint32_t a, n, at; } Shadow; enum { NSH = 64, SHROOM = 0x40000, SHMAX = 0x10000 };
static Shadow s_sh[2][NSH]; static uint32_t s_shn[2], s_shput[2]; static uint8_t *s_shm[2]; static unsigned long s_shc; static uint64_t s_shb; static __thread int s_wbank = -1;
uint64_t ys7_wait_us, ys7_scan_us, ys7_snap_bytes; static unsigned long s_full;   /* s_full: buffers that filled up within a frame (the game's core then waits) */
static uint64_t us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000; }
static void fx_wait_ns(void *p, int v, long ns) { struct timespec t = { 0, ns }; syscall(SYS_futex, p, FUTEX_WAIT_PRIVATE, v, &t, NULL, 0); }
static void fx_wait(void *p, int v) { fx_wait_ns(p, v, 20000000); }
static void fx_wake(void *p) { syscall(SYS_futex, p, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0); }
/* YS7_OVLOG=<vblank>: 200 events of the game's core from there on: what it hands over and where it waits, in microseconds */
static int s_ovl = -1, s_ovn; static uint64_t s_ovt;
static void ov(const char *what, uint32_t a, uint64_t d) { extern uint64_t sched_vblank_count(void); if (s_ovl < 0) { const char *e = getenv("YS7_OVLOG"); s_ovl = e ? atoi(e) : 0; } if (!s_ovl || s_ovn >= 200 || sched_vblank_count() < (uint64_t)s_ovl) return;
    const uint64_t t = us(); s_ovn++; fprintf(stderr, "OV vb %llu +%6llu %-8s %08x %llu | put %u done %u\n", (unsigned long long)sched_vblank_count(), (unsigned long long)(t - s_ovt), what, a, (unsigned long long)d, s_put, __atomic_load_n(&s_done, __ATOMIC_ACQUIRE)); s_ovt = us(); }
static void publish(void) {
    if (s_vis == s_put) return;
    __atomic_store_n(&s_vis, s_put, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&s_sleep, __ATOMIC_SEQ_CST)) { __atomic_store_n(&s_sleep, 0, __ATOMIC_SEQ_CST); fx_wake(&s_sleep); }
}
void ge_thread_drain(void) {          /* the game's core: wait until everything handed over is drawn */
    if (!g_gethread) return;
    publish(); if (g_gethread == 2) { __atomic_store_n(&s_release, (int)s_put, __ATOMIC_SEQ_CST); }
    if (__atomic_load_n(&s_done, __ATOMIC_ACQUIRE) == s_put) return;
    const uint64_t t = us();
    for (int i = 0; i < 2000; i++) if (__atomic_load_n(&s_done, __ATOMIC_ACQUIRE) == s_put) goto out;
    for (;;) { __atomic_store_n(&s_gwait, 1, __ATOMIC_SEQ_CST); if (__atomic_load_n(&s_done, __ATOMIC_SEQ_CST) == s_put) break; fx_wait(&s_gwait, 1); }
    __atomic_store_n(&s_gwait, 0, __ATOMIC_SEQ_CST);
out: ys7_wait_us += us() - t; ov("waited", (uint32_t)(uintptr_t)__builtin_return_address(0), us() - t);
}
/* the same up to a mark only */
static void wait_mark(uint32_t m) {
    if (m == s_put) { ge_thread_drain(); return; }
    publish(); if (g_gethread == 2 && (int32_t)(m - (uint32_t)s_release) > 0) __atomic_store_n(&s_release, (int)m, __ATOMIC_SEQ_CST);
    const uint64_t t = us();
    while ((int32_t)(__atomic_load_n(&s_done, __ATOMIC_SEQ_CST) - m) < 0) { __atomic_store_n(&s_gwait, 1, __ATOMIC_SEQ_CST); if ((int32_t)(__atomic_load_n(&s_done, __ATOMIC_SEQ_CST) - m) < 0) fx_wait_ns(&s_gwait, 1, 200000); __atomic_store_n(&s_gwait, 0, __ATOMIC_SEQ_CST); }
    ys7_wait_us += us() - t; ov("mark", m, us() - t); }
/* The same at normal speed, where the game itself asked to wait: its other threads (sound) and the vblanks go on meanwhile, as on the PSP.
 * Not from inside a list. YS7_SYNCYIELD=0: off */
static void drain_yielding(uint32_t m) {
    extern int sched_vbl_paced(void); extern void sched_poll(void); static int on = -1; if (on < 0) { const char *e = getenv("YS7_SYNCYIELD"); on = e ? atoi(e) : 1; }
    if (!on || !sched_vbl_paced()) { wait_mark(m); return; }
    publish(); if (g_gethread == 2) __atomic_store_n(&s_release, (int)m, __ATOMIC_SEQ_CST);
    const uint64_t t = us();
    while ((int32_t)(__atomic_load_n(&s_done, __ATOMIC_ACQUIRE) - m) < 0) {
        sched_poll();
        __atomic_store_n(&s_gwait, 1, __ATOMIC_SEQ_CST); if ((int32_t)(__atomic_load_n(&s_done, __ATOMIC_SEQ_CST) - m) < 0) fx_wait_ns(&s_gwait, 1, 500000); __atomic_store_n(&s_gwait, 0, __ATOMIC_SEQ_CST); }
    ys7_wait_us += us() - t; ov("yielded", m, us() - t); }
/* for hle.c during films: what is handed over now, and whether it is done, so that the game's other threads can run meanwhile */
uint32_t ge_thread_mark(void) { if (!g_gethread) return s_done; publish(); if (g_gethread == 2) __atomic_store_n(&s_release, (int)s_put, __ATOMIC_SEQ_CST); return s_put; }
int ge_thread_past(uint32_t m) { return (int32_t)(__atomic_load_n(&s_done, __ATOMIC_ACQUIRE) - m) >= 0; }
static void put(uint32_t op, uint32_t a, uint32_t b, uint32_t c, uint64_t vb) {
    while (s_put - __atomic_load_n(&s_done, __ATOMIC_ACQUIRE) >= NI) ge_thread_drain();
    if (g_gechk && op == I_RUN) c = s_cwp;
    s_it[s_put % NI] = (Item){ op, a, b, c, vb }; s_put++;
}
static int s_copy;     /* YS7_COPY=0: vertices are not copied. Tried: in Altago Plains a few change before they are drawn (YS7_GECHK) */
void ys7_present_now(uint32_t fb, int fmt, uint32_t stride, uint64_t vb);
int ge_thread_present(uint32_t fb, int fmt, uint32_t stride, uint64_t vb) { if (!g_gethread) return 0; ov("present", fb, 0); put(I_PRESENT, fb, (uint32_t)fmt, stride, vb); publish(); s_newpic = 1; return 1; }
extern __thread int ys7_is_ge;
static void *worker(void *arg) {
    ys7_is_ge = 1;
    (void)arg; { const char *e = getenv("YS7_GECPU"); if (e) { cpu_set_t m; CPU_ZERO(&m); CPU_SET(atoi(e), &m); sched_setaffinity(0, sizeof m, &m); } }
    /* MiSTer's main program polls on the second core all the time: without a higher priority it takes a large share */
    { const char *e = getenv("YS7_GENICE"); const int v = e ? atoi(e) : -10; errno = 0;
      if (v && setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), v)) fprintf(stderr, "GETHREAD: priority %d refused (%s)\n", v, strerror(errno)); else fprintf(stderr, "GETHREAD priority %d\n", v); }
    uint32_t n = 0;
    for (;;) {
        for (int spin = 0; __atomic_load_n(&s_vis, __ATOMIC_ACQUIRE) == n || (g_gethread == 2 && (int32_t)((uint32_t)__atomic_load_n(&s_release, __ATOMIC_ACQUIRE) - n) <= 0); ) {
            if (__atomic_load_n(&s_gwait, __ATOMIC_SEQ_CST)) { __atomic_store_n(&s_gwait, 0, __ATOMIC_SEQ_CST); fx_wake(&s_gwait); }
            if (g_gethread == 2) { usleep(50); continue; }
            if (++spin < 3000) continue;
            __atomic_store_n(&s_sleep, 1, __ATOMIC_SEQ_CST); if (__atomic_load_n(&s_vis, __ATOMIC_SEQ_CST) == n) fx_wait(&s_sleep, 1); __atomic_store_n(&s_sleep, 0, __ATOMIC_SEQ_CST); spin = 0;
        }
        const Item it = s_it[n % NI];
        if (it.op == I_RUN) { s_wbank = s_ahead ? it.a >= s_cmd0 + CMDS : -1; if (g_gechk) ck_run(it.c); GeListCtx c; c.pc = c.list_addr = it.a; c.stall = it.b; c.sp = c.pending_signal = 0; c.started = 1; c.sig = c.prims = 0; ge_run_ctx(&c); }
        else ys7_present_now(it.a, (int)it.b, it.c, it.vb);
        if (it.op == I_PRESENT) { static int burn = -1; if (burn < 0) { const char *e = getenv("YS7_GEBURN"); burn = e ? atoi(e) : 0; } if (burn) { const uint64_t t = us(); while (us() - t < (uint64_t)burn * 1000) {} } }     /* a slower graphics core (test) */
        __atomic_store_n(&s_done, ++n, __ATOMIC_SEQ_CST);
    }
    return NULL;
}
void ge_thread_init(void) {
    extern uint32_t sr_kernel_alloc(uint32_t); const char *e = getenv("YS7_GETHREAD"); int on = e ? atoi(e) : 0; if (!on) return;
    { const char *a = getenv("YS7_AHEAD"); s_ahead = a ? atoi(a) : 1; }
    s_arena = s_arena0 = sr_kernel_alloc(ARENA * (s_ahead ? 2 : 1)); s_cmd = s_cmd0 = s_cfrom = s_cput = sr_kernel_alloc(CMDS * (s_ahead ? 2 : 1)); if (!s_arena || !s_cmd) { fprintf(stderr, "GETHREAD: no memory for the copies\n"); return; }
    if (s_ahead && !(getenv("YS7_SHADOW") && !atoi(getenv("YS7_SHADOW")))) { s_shm[0] = malloc(SHROOM); s_shm[1] = malloc(SHROOM); if (!s_shm[0]) s_shm[1] = NULL; }
    g_gechk = getenv("YS7_GECHK") != NULL; { const char *y = getenv("YS7_COPY"); s_copy = !y || atoi(y); } g_gethread = on; pthread_t t; if (pthread_create(&t, NULL, worker, NULL)) { g_gethread = 0; perror("GETHREAD"); return; }
    pthread_detach(t); fprintf(stderr, "GETHREAD %d, copies at %08x\n", on, s_arena);
}
/* When the game may not be a picture ahead, because it writes to memory that a waiting picture still reads (found with YS7_TEXSUM=1):
 * - films, for 30 pictures after the last film picture;
 * - a texture that is new (the first pictures of a scene), for its first 8 pictures;
 * - a texture that the drawing's core found changed, for 300 pictures. Read and written without a lock: a miss costs one picture.
 * Such a picture is drawn before sceGeDrawSync returns, as on the PSP. Except when the texture is small: then the drawing gets a copy of it (s_sh), and
 * nobody waits; small ones the game paints itself always get one. A portrait that fades in during a conversation is new for just the 8 pictures of its fade */
static struct { uint32_t a, at; } s_live[256]; static uint32_t s_pics, s_filmpic = (uint32_t)-1000; static int s_sync; static unsigned long s_syncs;
static struct { uint32_t a, first, last; } s_new[4096];
static inline int filming(void) { return s_pics - s_filmpic < 30; }
void ge_thread_film(void) { s_filmpic = s_pics; }
static int is_new(uint32_t a) { const uint32_t h = (a >> 4) * 2654435761u >> 21; for (int k = 0; k < 2; k++) { const uint32_t i = h * 2 + (uint32_t)k; if (s_new[i].a == a) { if (s_pics - s_new[i].last > 300) s_new[i].first = s_pics; s_new[i].last = s_pics; return s_pics - s_new[i].first < 8; } }
    const uint32_t i = h * 2 + (s_new[h * 2].last > s_new[h * 2 + 1].last); s_new[i].a = a; s_new[i].first = s_new[i].last = s_pics; return 1; }
static inline uint32_t live_ix(uint32_t a) { return (a >> 4 ^ a >> 12 ^ a >> 20) & 255; }
void ge_thread_live(uint32_t a) { a &= 0x0FFFFFFFu; const uint32_t i = live_ix(a); __atomic_store_n(&s_live[i].at, __atomic_load_n(&s_pics, __ATOMIC_RELAXED), __ATOMIC_RELAXED); __atomic_store_n(&s_live[i].a, a, __ATOMIC_RELEASE); }
/* the game's core */
static struct { uint32_t base, off, va, ia, vt, clut; uint32_t wva, wia, wbase; } S = { .wva = ~0u, .wia = ~0u, .wbase = ~0u }; static unsigned s_batch;   /* w*: what the second core has */
static inline uint32_t rel(uint32_t d) { return (S.off + (((S.base & 0x000F0000u) << 8) | (d & 0x00FFFFFFu))) & 0x0FFFFFFFu; }
static void hand_over(void) { s_batch = 0; if (s_cput == s_cfrom) return; put(I_RUN, s_cfrom, s_cput, 0, 0); s_cfrom = s_cput; publish(); }
static void stats(void) { if (s_cput - s_cmd > s_cmax) s_cmax = s_cput - s_cmd; if (s_aput > s_amax) s_amax = s_aput; }
static void restart(void) { hand_over(); ge_thread_drain(); stats(); s_aput = 0; s_cput = s_cfrom = s_cmd; }
static void next_picture(void) {
    __atomic_store_n(&s_pics, s_pics + 1, __ATOMIC_RELAXED);
    if (!s_ahead || filming()) { restart(); s_shn[s_bank] = s_shput[s_bank] = 0; return; }
    hand_over(); stats(); s_mark[s_bank] = s_put; s_bank ^= 1; s_arena = s_arena0 + s_bank * ARENA; s_cmd = s_cmd0 + s_bank * CMDS; s_aput = 0; s_cput = s_cfrom = s_cmd; wait_mark(s_mark[s_bank]); s_shn[s_bank] = s_shput[s_bank] = 0; }
/* A new list. Ys Seven queues all lists of a picture at once, then computes the next picture while the PSP draws, and asks for the drawing's end
 * (sceGeDrawSync, sceGeListSync) or shows the picture. Commands and vertices are copied, so the answer is "done" at once (YS7_AHEAD=0: the truth), and only
 * a picture's first list waits, for the picture before the last one (but see s_live). YS7_OVERLAP=0: every list does */
void ge_thread_list(uint32_t addr) { static int on = -1; if (on < 0) { const char *e = getenv("YS7_OVERLAP"); on = e ? atoi(e) : 1; } ov("list", addr, 0);
    if (on && s_newpic) { next_picture(); s_newpic = 0; } else if (!on || (!s_ahead && (s_cput - s_cmd > CMDS / 2 || s_aput > ARENA / 2))) { restart(); s_newpic = 0; } else hand_over(); }
void ge_thread_sync(int what, uint32_t a) { if (!g_gethread) return; ov(what ? "ListSync" : "DrawSync", a, 0); static int on = -1; if (on < 0) { const char *e = getenv("YS7_OVERLAP"); on = e ? atoi(e) : 1; } if (!on) return;
    if (s_ahead && !filming()) { if (what == 2) { if (s_newpic) drain_yielding(s_mark[s_bank ^ 1]); } else if (s_sync) { s_sync = 0; s_syncs++; drain_yielding(s_put); } } else if (what < 2 || s_newpic) drain_yielding(s_put); }     /* the game waits for the drawing, as on the PSP */
static inline void w(uint32_t op) { MEM_W32(s_cput, op); s_cput += 4; }
static inline void w_addr(uint32_t cmd, uint32_t a) { const uint32_t bs = a >> 8 & 0xF0000; if (bs != S.wbase) { S.wbase = bs; w(0x10000000u | bs); } w(cmd << 24 | (a & 0xFFFFFF)); }
static int stride_of(uint32_t vt) {
    static struct { uint32_t vt; int st; } k[32]; const unsigned h = (vt ^ vt >> 5 ^ vt >> 14) & 31; if (k[h].vt == vt && k[h].st) return k[h].st;
    static const int sz[4] = { 0, 1, 2, 4 }, cz[8] = { 0, 0, 0, 0, 2, 2, 2, 4 }; int o = 0, m = 1;
#define AD(a, n) do { const int a_ = (a); if (a_) { o = (o + a_ - 1) & ~(a_ - 1); if (a_ > m) m = a_; o += a_ * (n); } } while (0)
    AD(sz[vt >> 9 & 3], (int)(vt >> 14 & 7) + 1); AD(sz[vt & 3], 2); AD(cz[vt >> 2 & 7], 1); AD(sz[vt >> 5 & 3], 3); AD(sz[vt >> 7 & 3], 3);
    k[h].vt = vt; return k[h].st = (o + m - 1) & ~(m - 1);
}
/* The game keeps the picture for a crossfade in a buffer it uses again at once: when a list draws from one (pnd_out.h stamps them),
 * the game waits at the list's end until it is drawn. */
static uint32_t s_ta, s_tw, s_tseen, s_tfmt, s_tmode, s_tdim; static int s_keep;
/* a copy of the texture at a, as it is now, for the picture being recorded; 0: too large or no room */
static int shadow(uint32_t a) {
    static const uint8_t bits[8] = { 16, 16, 16, 32, 4, 8, 16, 32 }; const uint32_t f = s_tfmt & 15, st = s_tw & 0x7FF, w = 1u << (s_tdim & 15), h = 1u << (s_tdim >> 8 & 15); if (f > 7 || w > 1024 || h > 1024 || !s_shm[1]) return 0;
    const int sw = s_tmode & 1; const uint32_t pitch = (st ? st : w) * bits[f] >> 3, row = (w * bits[f] + 7) >> 3, wide = sw && pitch < 16 ? 16 : pitch, n = (wide > row ? wide : row) * (sw ? (h + 7) & ~7u : h);      /* pnd_tex.c, src */
    const uint32_t b = s_bank, k = s_shn[b]; if (n > SHMAX || a + n > 0x0C000000u) return 0;
    for (uint32_t i = 0; i < k; i++) if (s_sh[b][i].a == a && s_sh[b][i].n >= n) return 1;
    if (k == NSH || s_shput[b] + n + 32 > SHROOM) return 0;
    memcpy(s_shm[b] + s_shput[b], SR_HOST(a), n); s_sh[b][k] = (Shadow){ a, n, s_shput[b] }; s_shput[b] += (n + 31) & ~31u; s_shc++; s_shb += n; __atomic_store_n(&s_shn[b], k + 1, __ATOMIC_RELEASE); return 1; }
/* the drawing's core: where to read the texture at a */
const uint8_t *ge_thread_texture(uint32_t a, uint32_t n) {
    if (s_wbank >= 0) for (uint32_t i = __atomic_load_n(&s_shn[s_wbank], __ATOMIC_ACQUIRE); i-- > 0;) if (s_sh[s_wbank][i].a == a && s_sh[s_wbank][i].n >= n) return s_shm[s_wbank] + s_sh[s_wbank][i].at;
    return (const uint8_t *)SR_HOST(a); }
static void tex_seen(void) {
    const uint32_t a = (s_ta & 0xFFFFFFu) | (s_tw & 0x0F0000u) << 8; if (a == s_tseen) return; s_tseen = a; if (a < 0x08800000u || a >= 0x0BFF0000u) return;
    int own = s_ahead && is_new(a & 0x0FFFFFFFu);
    { const uint32_t i = live_ix(a & 0x0FFFFFFFu); if (__atomic_load_n(&s_live[i].a, __ATOMIC_ACQUIRE) == (a & 0x0FFFFFFFu) && s_pics - __atomic_load_n(&s_live[i].at, __ATOMIC_RELAXED) < 300) own = 1; }
    if (own || !(s_tmode & 1)) {      /* not swizzled: the game paints these itself (portraits, letters, names), at any time */
        const int c = s_ahead && !filming() && shadow(a & 0x0FFFFFFFu); if (own && !c) s_sync = 1; own = c; }
    if (g_gechk && !own) ck_put(3, a, 4096);
    const uint32_t v = MEM_R32(a & ~3u); if ((v & 0x78000000u) == 0x28000000u && ((MEM_R32((a & ~3u) + 4) ^ v) & 0x7FFF7FFFu) == 1) s_keep = 1; }
static void prim(uint32_t op) {
    tex_seen();
    const uint32_t n = op & 0xFFFF, ty = op >> 16 & 7, vt = S.vt, st = (uint32_t)stride_of(vt), ix = vt >> 11 & 3, b = n * st; uint32_t a = S.va;
    if (ix) { if (S.ia != S.wia) w_addr(2, S.ia); S.ia += n << (ix - 1); S.wia = S.ia; if (g_gechk) ck_put(1, S.ia - (n << (ix - 1)), n << (ix - 1)); }
    else { const int fixed = ty == 3 && ((vt >> 9 & 3) || (n > 24 && (vt >> 2 & 7) == 7));   /* what gefast.c keeps by address */
        if (s_copy && b && b <= 8192 && !fixed && a >= 0x08800000u && a + b <= 0x0C000000u) {
            if (s_aput + b + 32 > ARENA) { s_full++; restart(); }
            a = s_arena + s_aput; memcpy(SR_HOST(a), SR_HOST(S.va), b); s_aput += (b + 31) & ~31u; ys7_snap_bytes += b; }
        else if (g_gechk && b) ck_put(0, a, b);
        S.va += b; }
    if (a != S.wva) w_addr(1, a);
    S.wva = ix ? a : a + b; w(op);
}
extern void (*g_ge_signal_hook)(uint32_t value, uint32_t behavior, uint32_t pc);
int ge_thread_scan(GeListCtx *c, int slot) {    /* same contract as ge_run_ctx */
    (void)slot; const uint64_t t0 = us(); uint32_t a = c->pc, stall = c->stall ? c->stall & 0x0FFFFFFFu : ~0u; int sp = c->sp, ps = c->pending_signal, done = 0; c->started = 1;
    for (int g = 0; g < 1 << 20; g++) {
        if ((a & 0x0FFFFFFFu) == stall) break;
        const uint32_t op = MEM_R32(a), d = op & 0xFFFFFF; a += 4;
        if (__builtin_expect(s_cput - s_cmd > CMDS - 64, 0)) { s_full++; restart(); }
        switch (op >> 24) {
        case 0x00: case 0xFF: break;
        case 0x01: S.va = rel(d); break;
        case 0x02: S.ia = rel(d); break;
        case 0x10: S.base = d; break;
        case 0x12: S.vt = d; w(op); break;
        case 0x13: S.off = d << 8; break;
        case 0x14: S.off = a - 4; break;
        case 0x04: prim(op); s_batch++; break;
        case 0x08: a = rel(d & 0x00FFFFFCu); break;
        case 0x0A: if (sp < 32) { c->stack_pc[sp] = a; c->stack_off[sp] = S.off; sp++; a = rel(d & 0x00FFFFFCu); } break;
        case 0x0B: if (sp > 0) { sp--; a = c->stack_pc[sp] & 0x0FFFFFFFu; S.off = c->stack_off[sp]; } break;
        case 0x0E: { const unsigned beh = d >> 16 & 255; if (beh >= 1 && beh <= 3 && g_ge_signal_hook) { c->pc = a; c->sp = sp; c->pending_signal = ps; g_ge_signal_hook(d & 0xFFFF, beh, a); stall = c->stall ? c->stall & 0x0FFFFFFFu : ~0u; }
            ps = 1 | (int)(beh << 8); break; }
        case 0x0F: ps = (ps >> 8 & 255) == 8 ? 1 : 0; break;
        case 0x0C: if (ps & 1) { ps &= ~1; break; } done = 1; goto out;
        case 0xC4: if (g_gechk) ck_put(2, S.clut, (d & 0x3F) * 32); w(op); break;
        case 0xA0: s_ta = d; w(op); break;
        case 0xA8: s_tw = d; s_tseen = 0; w(op); break;
        case 0xB8: s_tdim = d; s_tseen = 0; w(op); break;
        case 0xC2: s_tmode = d; s_tseen = 0; w(op); break;
        case 0xC3: s_tfmt = d; s_tseen = 0; w(op); break;
        case 0xB0: S.clut = (S.clut & 0xFF000000u) | d; w(op); break;
        case 0xB1: S.clut = (S.clut & 0x00FFFFFFu) | (d & 0x0F0000u) << 8; w(op); break;
        default: w(op);
        }
    }
out:
    c->pc = a; c->sp = sp; c->pending_signal = ps;
    if (done) ov("end", s_cput - s_cmd, us() - t0);
    if (done || s_batch >= 12) hand_over();
    if (done) { s_tseen = 0; if (s_keep) { s_keep = 0; ge_thread_drain(); } }
    ys7_scan_us += us() - t0; return done;
}
void ge_thread_report(void) { if (g_gechk) fprintf(stderr, "GECHK changed after hand-over: vertices %lu of %lu, indices %lu of %lu, palettes %lu of %lu, textures %lu of %lu\n", s_ckbad[0], s_ckn[0], s_ckbad[1], s_ckn[1], s_ckbad[2], s_ckn[2], s_ckbad[3], s_ckn[3]);
    if (g_gethread) fprintf(stderr, "GETHREAD waited %.1f ms, walked the lists %.1f ms, copied %.1f MB of vertices, buffers full %lu, %lu of %u pictures waited for, %lu textures (%.1f MB) copied, most per frame: commands %u, vertices %u bytes\n", ys7_wait_us / 1e3, ys7_scan_us / 1e3, ys7_snap_bytes / 1e6, s_full, s_syncs, s_pics, s_shc, s_shb / 1e6, s_cmax, s_amax); }
