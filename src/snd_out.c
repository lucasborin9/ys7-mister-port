/* Sound output on the MiSTer: the game's 44.1 kHz channels mixed in a ring (as the recomp's audio.c does), brought to
 * 48 kHz and written to /dev/MrAudio, which the core plays. Pacing after SDL's "mraudio" driver in Pinedra's runtime.
 *   YS7_SND=1      the device;  =2 a stand-in that plays at the right speed, for the PC;  unset or 0: no sound, open-loop
 *                  pacing in hle.c (the timing runs: they must not depend on real time)
 *   YS7_SNDFILE=f  what the device gets, 48 kHz s16 stereo
 *   YS7_SNDMS=n    sound kept queued in the device (default 43);  YS7_SNDLEAD=n  frames kept ahead in the ring (1024) */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <math.h>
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

#define RING 65536u
#define PERIOD 512              /* frames of 48 kHz a write: 10.7 ms */
#define FADE 128
#define TAPS 16
#define PH 160                  /* 44100 : 48000 = 147 : 160 */
#define STEP 147
#define DEVRING (512 * 1024)

static int32_t s_l[RING], s_r[RING];
static uint64_t s_play, s_chw[8], s_calm[8];
static int s_extra[8], s_block = 1024, s_ok = -1, s_fd = -1, s_target; static FILE *s_file;
static unsigned s_gaps, s_dry, s_low = 1u << 30; static unsigned long s_periods; static uint64_t s_cpu_ns;
static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_t s_th; static volatile int s_run;
unsigned long g_audio_frames[8];

static int16_t clamp16(int32_t v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : (int16_t)v; }
static uint64_t ns(clockid_t c) { struct timespec t; clock_gettime(c, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static void nap(unsigned ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 }; nanosleep(&t, NULL); }

/* the next n frames of the ring; where a channel ran out, the last sample dies away */
static void take(float *o, int n) {
    static int hole = FADE; static int32_t ll, lr; int64_t ahead = 0; pthread_mutex_lock(&s_mu);
    for (int c = 0; c < 8; c++) if (s_chw[c] > s_play + (uint64_t)ahead) ahead = (int64_t)(s_chw[c] - s_play);
    for (int i = 0; i < n; i++) { const uint32_t x = (uint32_t)(s_play + (unsigned)i) & (RING - 1); int32_t a, b;
        if (i < ahead) { a = ll = clamp16(s_l[x]); b = lr = clamp16(s_r[x]); hole = 0; }
        else { const int k = hole < FADE ? FADE - ++hole : 0; a = ll * k / FADE; b = lr * k / FADE; }
        s_l[x] = s_r[x] = 0; o[2 * i] = (float)a; o[2 * i + 1] = (float)b; }
    s_play += (unsigned)n; pthread_mutex_unlock(&s_mu); }

static float s_fir[PH][TAPS];
static void fir_init(void) {   /* low-pass at 20.5 kHz, Blackman window; every phase sums to 1 */
    for (int p = 0; p < PH; p++) { double sum = 0, h[TAPS];
        for (int k = 0; k < TAPS; k++) { const double t = k - (TAPS / 2 - 1) - (double)p / PH, w = (t + TAPS / 2) / TAPS, c = 2 * 20500.0 / 44100;
            h[k] = (fabs(t) < 1e-9 ? c : sin(M_PI * c * t) / (M_PI * t)) * (0.42 - 0.5 * cos(2 * M_PI * w) + 0.08 * cos(4 * M_PI * w)); sum += h[k]; }
        for (int k = 0; k < TAPS; k++) s_fir[p][k] = (float)(h[k] / sum); } }
static void resample(int16_t *o) {   /* PERIOD frames */
    static float b[(TAPS + PERIOD) * 2]; static int ph; const int in = (ph + PERIOD * STEP) / PH; take(b + (TAPS - 1) * 2, in);
    for (int i = 0; i < PERIOD; i++) { const int at = ph + i * STEP; const float *x = b + at / PH * 2, *h = s_fir[at % PH]; float l = 0, r = 0;
        for (int k = 0; k < TAPS; k++) { l += h[k] * x[2 * k]; r += h[k] * x[2 * k + 1]; }
        o[2 * i] = clamp16((int32_t)lrintf(l)); o[2 * i + 1] = clamp16((int32_t)lrintf(r)); }
    ph = (ph + PERIOD * STEP) % PH; memmove(b, b + in * 2, (TAPS - 1) * 2 * sizeof *b); }

/* bytes the core has still to play, -1 unknown */
static int queued(void) {
    if (s_ok == 2) { static uint64_t t0; const uint64_t t = ns(CLOCK_MONOTONIC); if (!t0) t0 = t;
        const int64_t q = (int64_t)(s_periods * PERIOD * 4) - (int64_t)((t - t0) * 24 / 125000); if (q < 0) { t0 += (uint64_t)-q * 125000 / 24; return 0; } return (int)q; }
    char m[96]; const int fd = open("/dev/MrAudio", O_RDONLY | O_CLOEXEC); if (fd < 0) return -1; const ssize_t n = read(fd, m, sizeof m - 1); close(fd);
    if (n <= 0) return -1; m[n] = 0; const char *p = strstr(m, "len:"); return p ? atoi(p + 4) : -1; }

static void put(const int16_t *o) {
    if (s_file) fwrite(o, 4, PERIOD, s_file); s_periods++; if (s_ok == 2) return;
    const char *p = (const char *)o; size_t left = PERIOD * 4;
    while (left) { const ssize_t n = write(s_fd, p, left); if (n < 0 && errno == EINTR) continue; if (n <= 0) { fprintf(stderr, "YS7_SND: the sound device failed: %s\n", strerror(errno)); s_run = 0; return; } p += n; left -= (size_t)n; } }

static void *feeder(void *a) {
    (void)a; const char *e = getenv("YS7_SNDCPU"); const int cpu = e ? atoi(e) : 1; int rt = 0;
    if (s_ok == 1 && cpu >= 0) { cpu_set_t c; CPU_ZERO(&c); CPU_SET(cpu, &c); sched_setaffinity(0, sizeof c, &c); }
    /* a few tens of microseconds a period, but neither the drawing nor MiSTer's program may make it late */
    { struct sched_param p = { .sched_priority = 5 }; rt = !pthread_setschedparam(pthread_self(), SCHED_FIFO, &p); if (!rt) setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -15); }
    fprintf(stderr, "YS7_SND: %s, %d ms queued, %d frames ahead, core %d%s\n", s_ok == 2 ? "stand-in" : "/dev/MrAudio", s_target / 192, s_block, cpu, rt ? ", real-time priority" : "");
    int16_t o[PERIOD * 2]; memset(o, 0, sizeof o); put(o); int last = -1;   /* the core skips to the first write it sees */
    while (s_run) { const int q = queued();
        if (q > DEVRING) { nap(11); last = -1; continue; }           /* another core is loaded: its sound is not ours to write */
        if (q > s_target && !(last >= 0 && q >= last && s_ok == 1)) { last = q; nap((unsigned)(q - s_target) / 192 + 1); continue; }
        last = -1; if (s_periods > 8) { if (q >= 0 && (unsigned)q < s_low) s_low = (unsigned)q; if (q == 0) s_dry++; }
        resample(o); put(o); s_cpu_ns = ns(CLOCK_THREAD_CPUTIME_ID);
        if (last < 0 && q < 0) nap(10); }                             /* no reading: by the clock */
    return NULL; }

int sr_audio_init(void) {
    if (s_ok >= 0) return s_ok > 0;
    const char *e = getenv("YS7_SND"); const int m = e ? atoi(e) : 0; if (m <= 0) return s_ok = 0;
    if (m == 1 && (s_fd = open("/dev/MrAudio", O_WRONLY | O_CLOEXEC)) < 0) { fprintf(stderr, "YS7_SND: /dev/MrAudio: %s; no sound\n", strerror(errno)); return s_ok = 0; }
    s_ok = m == 2 ? 2 : 1; e = getenv("YS7_SNDFILE"); if (e) s_file = fopen(e, "wb"); e = getenv("YS7_SNDLEAD"); if (e && atoi(e) >= 256) s_block = atoi(e);
    e = getenv("YS7_SNDMS"); { const int ms = e ? atoi(e) : 43; s_target = (ms < 11 ? 11 : ms > 256 ? 256 : ms) * 192; }
    fir_init(); s_run = 1; if (pthread_create(&s_th, NULL, feeder, NULL)) { s_run = 0; return s_ok = 0; } return 1; }

void sr_audio_push(int ch, const int16_t *lr, int n, int vl, int vr) {
    ch &= 7; if (n <= 0) return; g_audio_frames[ch] += (unsigned)n; if (!sr_audio_init()) return;
    pthread_mutex_lock(&s_mu); uint64_t w = s_chw[ch]; int fade = 0;
    if (w < s_play) { if (w && s_play - w < 44100 / 4) { s_gaps++; if (s_extra[ch] < s_block * 3) s_extra[ch] += s_block / 4; s_calm[ch] = s_play; } fade = w != 0; w = s_play; }
    else if (s_extra[ch] && s_play - s_calm[ch] > 44100u * 30) { s_extra[ch] -= s_block / 4; s_calm[ch] = s_play; }
    if (w + (unsigned)n > s_play + RING) n = (int)(s_play + RING - w);
    for (int i = 0; i < n; i++) { const uint32_t x = (uint32_t)(w + (unsigned)i) & (RING - 1); int32_t l = (lr[2 * i] * vl) >> 15, r = (lr[2 * i + 1] * vr) >> 15;
        if (fade && i < FADE) { l = l * i / FADE; r = r * i / FADE; } s_l[x] += l; s_r[x] += r; }
    s_chw[ch] = w + (unsigned)n; pthread_mutex_unlock(&s_mu); }

int sr_audio_block_frames(void) { return s_block; }
int sr_audio_extra_lead(int ch) { return s_extra[ch & 7]; }
int sr_audio_queued(int ch) { if (s_ok <= 0) return -1; pthread_mutex_lock(&s_mu); const uint64_t w = s_chw[ch & 7], p = s_play; pthread_mutex_unlock(&s_mu); return w > p ? (int)(w - p) : 0; }
int sr_audio_low(void) { int low = 0; if (s_ok <= 0) return 0; pthread_mutex_lock(&s_mu);
    for (int c = 0; c < 8; c++) if (s_chw[c] && s_chw[c] + 44100 / 4 > s_play && s_chw[c] < s_play + (unsigned)s_block / 2) low = 1; pthread_mutex_unlock(&s_mu); return low; }
void sr_audio_totals(unsigned *g, unsigned *d, int *l) { int x = 0; for (int c = 0; c < 8; c++) if (s_extra[c] > x) x = s_extra[c]; *g = s_gaps; *d = s_dry; *l = x * 1000 / 44100; }
/* at the end: stops the sound and says how it went */
void sr_audio_report(void) {
    if (s_ok <= 0) return; if (s_run) { s_run = 0; pthread_join(s_th, NULL); } if (s_file) { fclose(s_file); s_file = NULL; }
    unsigned g, d; int l; sr_audio_totals(&g, &d, &l); const double s = s_periods * PERIOD / 48000.0;
    fprintf(stderr, "YS7_SND: %.0f s | late buffers %u, device empty %u times, least queued %.0f ms, extra lead %d ms | own thread %.2f%% of a core\n", s, g, d, s_low == 1u << 30 ? 0.0 : s_low / 192.0, l, s > 0 ? s_cpu_ns / 1e7 / s : 0); }
