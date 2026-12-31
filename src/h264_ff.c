/* The game's films: H.264 through FFmpeg's decoder, in the place of the recomp's h264_mf.c (Windows). The program-stream parser
 * and the split into pictures at access-unit delimiters follow that file. A thread on the graphics core decodes up to NQ pictures
 * ahead; what the game sees (bytes pending, which picture comes when) does not depend on the thread. Nothing is left out here: the
 * game's own player keeps pictures and sound together, and counts its pictures for the subtitles (FILMS.md).
 *   SR_NOH264=1  no films;  T3B_FILMBURN=ms  a slower game core (test);  T3B_FILMFAST=1  without the deblocking filter (faster, blockier);  T3B_FILMCPU=n  the thread's core (default 1; -1 free) */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <libavcodec/avcodec.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "recomp.h"
#if defined(__ARM_NEON) && !defined(FILM_SCALAR)
#include <arm_neon.h>
#endif

typedef struct { uint8_t *p; uint32_t len, cap, at; } Buf;
enum { IDLE, WORK, DONE, NQ = 4 };
typedef struct { Buf au; uint32_t end; int flush, got, state, fw, pm; uint8_t *out; AVFrame *f; } Slot;     /* one unit given to the thread; end: its bytes */
typedef struct {
    int used, drained, flushed; Buf ps, es; AVCodecContext *c; AVPacket *k; Slot q[NQ]; unsigned rd, wr, run; uint32_t ahead; int fw, pm;   /* rd: the game's next; wr: the next to fill; run: the thread's next; ahead: bytes in the slots */
    unsigned long n, waits, late, snd0; uint64_t work_us, wait_us, worst_us, first, last; float sub0, sub;
} Dec;
__attribute__((weak)) void pndtex_film(const void *host, int live);   /* pnd_tex.c: a new picture is at host; NULL: the film is over */
unsigned long g_film_snd;            /* sound frames the films have decoded (mpeg.c) */
static Dec s_d[4]; static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t s_go = PTHREAD_COND_INITIALIZER, s_ok = PTHREAD_COND_INITIALIZER; static pthread_t s_th; static int s_up;
static uint64_t us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000; }

static int room(Buf *b, uint32_t need) { if (need <= b->cap) return 1; uint32_t n = b->cap ? b->cap : 65536; while (n < need) n *= 2; uint8_t *p = realloc(b->p, n); if (!p) return 0; b->p = p; b->cap = n; return 1; }
static void add(Buf *b, const uint8_t *p, uint32_t n) { if (b->at > 1u << 18) { memmove(b->p, b->p + b->at, b->len - b->at); b->len -= b->at; b->at = 0; } if (!room(b, b->len + n)) return; memcpy(b->p + b->len, p, n); b->len += n; }
static int parse(Dec *d) {   /* one element of the program stream; 0: more bytes needed */
    const uint8_t *p = d->ps.p + d->ps.at; const uint32_t n = d->ps.len - d->ps.at; if (n < 4) return 0;
    if (p[0] || p[1] || p[2] != 1) { uint32_t i = 1; while (i + 3 <= n && (p[i] || p[i + 1] || p[i + 2] != 1)) i++; d->ps.at += i; return d->ps.len - d->ps.at >= 4; }
    if (p[3] == 0xBA) { if (n < 14) return 0; const uint32_t k = 14 + (p[13] & 7); if (n < k) return 0; d->ps.at += k; return 1; }
    if (p[3] < 0xBB) { d->ps.at += 4; return 1; }
    if (n < 6) return 0; const uint32_t len = (uint32_t)p[4] << 8 | p[5], tot = 6 + len; if (n < tot) return 0;
    if (p[3] >= 0xE0 && p[3] <= 0xEF && len >= 3 && (p[6] & 0xC0) == 0x80) { const uint32_t h = 9u + p[8]; if (tot > h) add(&d->es, p + h, tot - h); }
    d->ps.at += tot; return 1; }
static uint32_t next_au(const Buf *b, uint32_t from) {
    const uint8_t *e = b->p; for (uint32_t i = from; i + 3 < b->len; i++) { if (e[i + 2] > 1) { i += 2; continue; } if (!e[i] && !e[i + 1] && e[i + 2] == 1 && (e[i + 3] & 0x1F) == 9) return i > from && !e[i - 1] ? i - 1 : i; }
    return b->len; }

static inline uint8_t c8(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v; }
/* one row, BT.601 limited range, with the recomp's arithmetic; o: R G B A bytes */
static void row(const uint8_t *y, const uint8_t *u, const uint8_t *v, uint8_t *o, int w) {
    int x = 0;
#if defined(__ARM_NEON) && !defined(FILM_SCALAR)
    const uint8x8_t k16 = vdup_n_u8(16), k128 = vdup_n_u8(128); const int32x4_t r5 = vdupq_n_s32(128);
    for (; x + 16 <= w; x += 16) {
        const int16x8_t d = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(u + x / 2), k128)), e = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(v + x / 2), k128)); const uint8x16_t Y = vld1q_u8(y + x);
        int32x4_t R[2], G[2], B[2]; for (int h = 0; h < 2; h++) { const int16x4_t D = h ? vget_high_s16(d) : vget_low_s16(d), E = h ? vget_high_s16(e) : vget_low_s16(e); R[h] = vaddq_s32(vmull_n_s16(E, 409), r5); G[h] = vaddq_s32(vmlal_n_s16(vmull_n_s16(D, -100), E, -208), r5); B[h] = vaddq_s32(vmull_n_s16(D, 516), r5); }
        for (int h = 0; h < 2; h++) { const int16x8_t c = vreinterpretq_s16_u16(vsubl_u8(h ? vget_high_u8(Y) : vget_low_u8(Y), k16)); const int32x4_t a = vmull_n_s16(vget_low_s16(c), 298), b = vmull_n_s16(vget_high_s16(c), 298);
            uint8x8x4_t q;
#define CH(T) vqmovun_s16(vcombine_s16(vqshrn_n_s32(vaddq_s32(a, vzipq_s32(T[h], T[h]).val[0]), 8), vqshrn_n_s32(vaddq_s32(b, vzipq_s32(T[h], T[h]).val[1]), 8)))
            q.val[0] = CH(R); q.val[1] = CH(G); q.val[2] = CH(B); q.val[3] = vdup_n_u8(255); vst4_u8(o + (x + h * 8) * 4, q); } }
#endif
    for (; x < w; x++) { const int c = 298 * (y[x] - 16), d = u[x >> 1] - 128, e = v[x >> 1] - 128; o[4 * x] = c8((c + 409 * e + 128) >> 8); o[4 * x + 1] = c8((c - 100 * d - 208 * e + 128) >> 8); o[4 * x + 2] = c8((c + 516 * d + 128) >> 8); o[4 * x + 3] = 255; } }
static void convert(const AVFrame *f, uint8_t *dst, int fw, int pm) {
    int w = f->width, h = f->height; if (w > fw) w = fw; if (h > 272) h = 272; uint8_t t[2048 * 4]; if (w > 2048) w = 2048;
    for (int y = 0; y < h; y++) { uint8_t *o = pm == 3 ? dst + (size_t)y * (unsigned)fw * 4 : t; row(f->data[0] + y * f->linesize[0], f->data[1] + y / 2 * f->linesize[1], f->data[2] + y / 2 * f->linesize[2], o, w); if (pm == 3) continue;
        uint16_t *q = (uint16_t *)(dst + (size_t)y * (unsigned)fw * 2); for (int x = 0; x < w; x++) { const int r = t[4 * x], g = t[4 * x + 1], b = t[4 * x + 2]; q[x] = (uint16_t)(pm == 0 ? r >> 3 | g >> 2 << 5 | b >> 3 << 11 : pm == 1 ? r >> 3 | g >> 3 << 5 | b >> 3 << 10 | 0x8000 : r >> 4 | g >> 4 << 4 | b >> 4 << 8 | 0xF000); } } }

static void make(Dec *d, Slot *q) {   /* on the thread: one unit in, perhaps a picture out */
    if (q->flush) avcodec_send_packet(d->c, NULL); else { d->k->data = q->au.p; d->k->size = (int)q->au.len; avcodec_send_packet(d->c, d->k); }
    q->got = avcodec_receive_frame(d->c, q->f) == 0; if (q->got) convert(q->f, q->out, q->fw, q->pm); }
static void *worker(void *a) {
    (void)a; const char *e = getenv("T3B_FILMCPU"); const int cpu = e ? atoi(e) :
#ifdef __arm__
        1;
#else
        -1;
#endif
    if (cpu >= 0) { cpu_set_t c; CPU_ZERO(&c); CPU_SET(cpu, &c); sched_setaffinity(0, sizeof c, &c); } setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -9);   /* above MiSTer's program, below the drawing */
    pthread_mutex_lock(&s_mu); for (;;) { Dec *d = NULL; for (int i = 0; i < 4; i++) if (s_d[i].used && s_d[i].q[s_d[i].run % NQ].state == WORK) d = &s_d[i]; if (!d) { pthread_cond_wait(&s_go, &s_mu); continue; }
        pthread_mutex_unlock(&s_mu); Slot *q = &d->q[d->run % NQ]; const uint64_t t = us(); make(d, q); const uint64_t n = us() - t; pthread_mutex_lock(&s_mu); d->work_us += n; if (n > d->worst_us) d->worst_us = n; q->state = DONE; d->run++; pthread_cond_broadcast(&s_ok); } return NULL; }
static void finish(Dec *d, Slot *q) { pthread_mutex_lock(&s_mu); if (q->state == WORK) { const uint64_t t = us(); d->waits++; while (q->state == WORK) pthread_cond_wait(&s_ok, &s_mu); d->wait_us += us() - t; } pthread_mutex_unlock(&s_mu); }
/* gives the thread as many units as there are complete ones and free slots */
static void fill(Dec *d, int eos) {
    while (d->fw && d->wr - d->rd < NQ && !d->flushed) { Slot *q = &d->q[d->wr % NQ]; const uint32_t at = d->es.at + d->ahead; uint32_t n = 0;
        if (at >= d->es.len) { if (!eos) return; q->flush = 1; d->flushed = 1; }
        else { const uint32_t end = next_au(&d->es, at + 4); if (end >= d->es.len && !eos) return; n = end - at; if (!room(&q->au, n + AV_INPUT_BUFFER_PADDING_SIZE)) return; memcpy(q->au.p, d->es.p + at, n); memset(q->au.p + n, 0, AV_INPUT_BUFFER_PADDING_SIZE); q->au.len = n; q->flush = 0; }
        q->end = n; d->ahead += n; q->fw = d->fw; q->pm = d->pm; pthread_mutex_lock(&s_mu); q->state = WORK; d->wr++; pthread_cond_signal(&s_go); pthread_mutex_unlock(&s_mu); } }

static void drop(Dec *d) { avcodec_free_context(&d->c); av_packet_free(&d->k); for (int j = 0; j < NQ; j++) { av_frame_free(&d->q[j].f); free(d->q[j].out); free(d->q[j].au.p); } free(d->ps.p); free(d->es.p); memset(d, 0, sizeof *d); }
int sr_h264_create(void) {
    if (getenv("SR_NOH264")) return -1; if (!s_up) { if (pthread_create(&s_th, NULL, worker, NULL)) return -1; s_up = 1; }
    for (int i = 0; i < 4; i++) if (!s_d[i].used) { Dec *d = &s_d[i]; memset(d, 0, sizeof *d); av_log_set_level(AV_LOG_ERROR); const AVCodec *c = avcodec_find_decoder(AV_CODEC_ID_H264); d->c = c ? avcodec_alloc_context3(c) : NULL; d->k = av_packet_alloc(); int ok = 1; for (int j = 0; j < NQ; j++) { d->q[j].f = av_frame_alloc(); d->q[j].out = malloc(2048 * 272 * 4); ok &= d->q[j].f && d->q[j].out; }
        if (d->c) { d->c->thread_count = 1; d->c->flags2 |= AV_CODEC_FLAG2_FAST; const char *q = getenv("T3B_FILMFAST"); if (q && atoi(q)) d->c->skip_loop_filter = AVDISCARD_ALL; } if (!d->c || !d->k || !ok || avcodec_open2(d->c, c, NULL) < 0) { drop(d); fprintf(stderr, "film: no decoder\n"); return -1; } d->used = 1; return i; }
    return -1; }
static void report(const Dec *d) { if (d->n > 1) fprintf(stderr, "film: %lu pictures of %dx%d in %.1f s, %.1f a second, %lu more than 50 ms after the last, sound decoded %.1f s, the game's picture clock %.1f s | decoding %.1f ms each (worst %.1f), the game waited %.1f ms each\n", d->n, d->c->width, d->c->height, (d->last - d->first) / 1e6, (d->n - 1) * 1e6 / (double)(d->last - d->first + 1), d->late, (g_film_snd - d->snd0) * 2048 / 44100.0, (d->sub - d->sub0) / 90000.0, d->work_us / 1e3 / d->n, d->worst_us / 1e3, d->wait_us / 1e3 / d->n); }
void sr_film_report(void) { for (int i = 0; i < 4; i++) if (s_d[i].used && s_d[i].c) report(&s_d[i]); }     /* the program ends inside a film */
void sr_h264_destroy(int i) {
    if (i < 0 || i >= 4 || !s_d[i].used) return; Dec *d = &s_d[i]; for (unsigned j = d->rd; j != d->wr; j++) finish(d, &d->q[j % NQ]); if (pndtex_film) pndtex_film(NULL, 0);
    report(d);
    pthread_mutex_lock(&s_mu); d->used = 0; pthread_mutex_unlock(&s_mu); drop(d); }
void sr_h264_feed(int i, const uint8_t *p, uint32_t n) { if (i < 0 || i >= 4 || !s_d[i].used || !p || !n) return; Dec *d = &s_d[i]; add(&d->ps, p, n); while (parse(d)) {} fill(d, 0); }
uint32_t sr_h264_pending_bytes(int i) { if (i < 0 || i >= 4 || !s_d[i].used) return 0; const Dec *d = &s_d[i]; const uint32_t ps = d->ps.len - d->ps.at; return (ps >= 2048 ? ps : 0) + d->es.len - d->es.at; }
int sr_h264_open(void) { for (int i = 0; i < 4; i++) if (s_d[i].used) return 1; return 0; }
int sr_h264_busy(void) { int r = 0; pthread_mutex_lock(&s_mu); for (int i = 0; i < 4; i++) if (s_d[i].used && s_d[i].rd != s_d[i].wr && s_d[i].q[s_d[i].rd % NQ].state == WORK) r = 1; pthread_mutex_unlock(&s_mu); return r; }     /* the next picture is not ready yet */
static float sub_clock(void) { return 0; }   /* the 3rd Birthday read its subtitle clock here */
int sr_h264_frame(int i, int eos, uint8_t *dst, int fw, int pm) {
    if (i < 0 || i >= 4 || !s_d[i].used) return -1; Dec *d = &s_d[i]; if (fw <= 0 || fw > 2048) return -1; d->fw = fw; d->pm = pm;
    { static int burn = -1; if (burn < 0) { const char *e = getenv("T3B_FILMBURN"); burn = e ? atoi(e) : 0; } if (burn) { const uint64_t t = us(); while (us() - t < (uint64_t)burn * 1000) {} } }
    for (;;) { fill(d, eos); if (d->drained || d->rd == d->wr) return 0;
        Slot *q = &d->q[d->rd % NQ]; finish(d, q); q->state = IDLE; d->es.at += q->end; d->ahead -= q->end; const int got = q->got;
        if (got) { const uint64_t t = us(); d->n++; if (!d->first) d->first = t, d->snd0 = g_film_snd, d->sub0 = sub_clock(); else if (t - d->last > 50000) d->late++; d->last = t; d->sub = sub_clock();
            if (dst) { if (q->fw == fw && q->pm == pm) memcpy(dst, q->out, (size_t)fw * (unsigned)(q->f->height > 272 ? 272 : q->f->height) * (pm == 3 ? 4 : 2)); else convert(q->f, dst, fw, pm); if (pndtex_film) pndtex_film(dst, 1); }
            if (getenv("T3B_FILMLOG") && d->n % 60 == 1) { extern uint64_t sched_vblank_count(void); fprintf(stderr, "film picture %lu at vb %llu, %.2f s | sound decoded %.2f s, pictures %.2f s, the game's picture clock %.2f s\n", d->n, (unsigned long long)sched_vblank_count(), (us() - d->first) / 1e6, (g_film_snd - d->snd0) * 2048 / 44100.0, d->n / 29.97, (d->sub - d->sub0) / 90000.0); } }
        else if (q->flush) d->drained = 1;
        d->rd++; if (got) { fill(d, eos); return 1; } } }
/* called by FFmpeg's H.264 code when a decoder closes, but only built with its AV1 parts: there is never such data here */
void ff_aom_uninit_film_grain_params(void *s) { (void)s; }
