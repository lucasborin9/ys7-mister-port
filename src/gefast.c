/* Fast transform-mode triangles for the PSP GE (32-bit ARM with NEON; the same code runs on the PC to be checked).
 * The game's meshes are unindexed triangle lists at fixed addresses, so each one is kept with its duplicate vertices
 * removed, an index list and a bounding box. Per draw: box against the screen, transform the unique vertices four at a
 * time, then cull and emit. Ys Seven: positions are floats (level: no normals, colours lit by a constant a draw; characters: 8-bit
 * weights, vertex colours, mostly unlit), highlights are added after the texture (pnd.hl). Anything unusual returns 0 (or goes one triangle at a time) to the original code in ge.c. */
#include "recomp.h"
#include "ge_shared.h"
#include "fvtx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
typedef float v4 __attribute__((vector_size(16))); typedef int32_t i4 __attribute__((vector_size(16)));
typedef float v4u __attribute__((vector_size(16), aligned(4)));
typedef int16_t s4 __attribute__((vector_size(8), aligned(2)));
typedef uint8_t b16 __attribute__((vector_size(16), aligned(4))); typedef uint16_t h16 __attribute__((vector_size(32)));
typedef uint8_t b4 __attribute__((vector_size(4), aligned(1)));
#define AI static inline __attribute__((always_inline))
#define S1(f) ((v4){ (f), (f), (f), (f) })
AI v4 rcp4(v4 w) {
#ifdef __ARM_NEON
    float32x4_t x = (float32x4_t)w, e = vrecpeq_f32(x); e = vmulq_f32(e, vrecpsq_f32(x, e)); e = vmulq_f32(e, vrecpsq_f32(x, e)); return (v4)e;
#else
    return 1.0f / w;
#endif
}
AI v4 sel(i4 m, v4 a, v4 b) { return (v4)(((i4)a & m) | ((i4)b & ~m)); }
AI v4 min4(v4 a, v4 b) {
#ifdef __ARM_NEON
    return (v4)vminq_f32((float32x4_t)a, (float32x4_t)b);
#else
    return sel(a < b, a, b);
#endif
}
AI v4 max4(v4 a, v4 b) {
#ifdef __ARM_NEON
    return (v4)vmaxq_f32((float32x4_t)a, (float32x4_t)b);
#else
    return sel(a > b, a, b);
#endif
}
enum { F_NEAR = 1, F_OOR = 2, F_ZP = 4, F_ZN = 8, F_L = 16, F_R = 32, F_T = 64, F_B = 128, F_OUT = 0xF0 };
#define NEAR_W 1e-3f
#define MAXV 65536
typedef struct { int16_t x[4], y[4], z[4]; } PosB;             /* four positions */
typedef struct { float x[4], y[4], z[4]; } PosF;             /* the same as floats */
typedef struct { float u[4], v[4]; uint32_t c[4]; } AttB;       /* four sets of attributes */
typedef struct { v4 p, n, w; float u, v; uint32_t c, pad; } SkV;           /* position, normal, weights as floats */
typedef struct Mesh { uint32_t va, vt; int count, nu; uint32_t sum, s[4], uses; float lo[3], hi[3];
    PosB *pos; PosF *fp; AttB *att; SkV *sk; uint16_t *idx; uint8_t *flag0; int nw; } Mesh;
typedef struct { int stride, tc, tco, col, colo, nrm, nrmo, pos, poso, w, wo, nw; } Fmt;
typedef struct { v4 m[4]; float fr[4]; float xs, ys, zs, xc, yc, zc, ox, oy, sx1, sx2, sy1, sy2, su, sv, ou, ov;
    int dc, fog, cull, flip, colmode; uint8_t ca[4], ce[4]; uint32_t cc; v4 ka, ea; } Draw;

extern unsigned long ys7_tris; extern GeState *ge_state_ptr(void);
extern void ge_slow_tri(const uint32_t a[3], int flip) __attribute__((weak));
extern void ge_soft_tri(const FVtx *a, const FVtx *b, const FVtx *c) __attribute__((weak));
int g_gefast = -1; static int s_soft, s_stat, s_cmp;
static struct { unsigned long draws, legacy, cdraws, boxout, vin, vuniq, acc, emit, slow, built, bad, stale; } S;
static void why_report(void);
void gefast_report(void) { why_report(); if (S.draws) fprintf(stderr, "GEFAST draws %lu (to the old code %lu, cached %lu, off screen %lu) vertices %lu, transformed %lu, triangles accepted %lu, emitted %lu, one by one %lu, meshes built %lu, changed %lu, STALE %lu\n",
    S.draws, S.legacy, S.cdraws, S.boxout, S.vin, S.vuniq, S.acc, S.emit, S.slow, S.built, S.bad, S.stale); }

/* ---- output ---- */
#include "pnd_out.h"
uint32_t gefast_hl(void) { return pnd.hl; }       /* the constant highlight that is in this draw's vertex colours (ge.c, software checks) */
static int s_newdraw = 1;
void gefast_new_draw(void) { s_newdraw = 1; pnd.hl = 0; }
static int s_begun;
/* a block copy: 1 when it is out of a target, whose picture is in the core's memory (then the copy is drawn from there) */
int gefast_xfer(void) { const GeState *g = ge_state_ptr(); const uint32_t s = (g->xf_src & 0xFFFFF0u) | (g->xf_srcw & 0xFF0000u) << 8, d = (g->xf_dst & 0xFFFFF0u) | (g->xf_dstw & 0xFF0000u) << 8;
    return s >> 24 == 4 && !g->xf_spos && !g->xf_dpos && (((d >> 24 & 0xF) >= 8 && s_begun && pnd_screen_moved(s, d & 0x0FFFFFFF, g->xf_size)) || pnd_moved(s, d & 0x0FFFFFFF)); }
/* the game's core, everything handed over being drawn: a DMA copy with video memory in it */
void ys7_dma(uint32_t dst, uint32_t src, uint32_t n) {
    const uint32_t s = src & 0x1FFFFFFF, d = dst & 0x1FFFFFFF; if (s >> 24 != 4 || !pnd.hw) return;
    const uint32_t o = s & 0x1FFFFF; static int told; const int scr = o < 0x110000u;
    if (scr && (!o || o == 0x44000u) && n >= 0x43C00u && n <= 0x44000u) { pnd_snap_stamp(o, d, n); if (told < 8) told++, fprintf(stderr, "picture kept: %08x from %08x\n", d, s); return; }
    if (scr && told < 40) told++, fprintf(stderr, "picture copy not handled: %08x from %08x, %x bytes\n", d, s, n); }
void gefast_begin(void) { s_begun = 1; pnd_begin_frame(ge_state_ptr()); s_newdraw = 1; }
unsigned long gefast_end(unsigned long *kept) { *kept = 0; if (!s_begun) return 0; const unsigned long k0 = (unsigned long)pnd.kept; static unsigned long last; *kept = k0 >= last ? k0 - last : k0; last = k0; return (unsigned long)pnd_end_frame(); }
#define CMPN 200000
static FVtx (*s_cap)[3]; static int s_ncap;                      /* comparison mode: the triangles of this draw */
AI void emit(const FVtx *a, const FVtx *b, const FVtx *c) {
    if (__builtin_expect(!(s_soft | s_cmp), 1)) { if (s_newdraw) { s_newdraw = 0; if (!s_begun) { gefast_begin(); s_newdraw = 0; } pnd_state(ge_state_ptr()); } pnd_tri(a, b, c); return; }
    if (s_cmp) { if (s_ncap < CMPN) { s_cap[s_ncap][0] = *a; s_cap[s_ncap][1] = *b; s_cap[s_ncap][2] = *c; s_ncap++; } }
    else ge_soft_tri(a, b, c);
}
static FVtx s_o[]; static PndV s_p[]; static uint32_t s_pg[], s_pc;
AI PndV *pvx(uint32_t i) { PndV *q = &s_p[i]; if (s_pg[i] != s_pc) { s_pg[i] = s_pc; pnd_conv(q, &s_o[i]); } return q; }
AI void emit_i(uint32_t a, uint32_t b, uint32_t c) {             /* vertices of the current draw: converted once however many triangles share them */
    if (__builtin_expect(!(s_soft | s_cmp), 1)) { if (s_newdraw) { s_newdraw = 0; if (!s_begun) { gefast_begin(); s_newdraw = 0; } pnd_state(ge_state_ptr()); } pnd_tri_v(pvx(a), pvx(b), pvx(c)); return; }
    emit(&s_o[a], &s_o[b], &s_o[c]);
}
extern void ge_soft_sprite(const FVtx *a, const FVtx *b) __attribute__((weak));
static void emit_sprite(const FVtx *a, const FVtx *b) {
    if (s_cmp) { FVtx c = *b; c.x = a->x; emit(a, b, &c); return; }
    if (s_soft) { ge_soft_sprite(a, b); return; }
    if (s_newdraw) { s_newdraw = 0; if (!s_begun) { gefast_begin(); s_newdraw = 0; } pnd_state(ge_state_ptr()); } pnd_sprite(a, b);
}
/* a triangle of the old path (2D, clipped ones): same output */
void gefast_legacy_out(const GeVtx *g, const GeVtx *h, const GeVtx *i, int persp) {
    const GeVtx *q[3] = { g, h, i }; FVtx o[3]; const int hl = persp && ge_state_ptr()->lighting_enable && ge_state_ptr()->light_mode;      /* ge.c sets sr, sg, sb only for transformed vertices */
    for (int k = 0; k < 3; k++) { const float w = persp && q[k]->rw != 0 ? 1.0f / q[k]->rw : 1.0f;
        o[k].x = q[k]->x; o[k].y = q[k]->y; o[k].z = q[k]->z; o[k].rw = q[k]->rw; o[k].u = q[k]->u * w; o[k].v = q[k]->v * w; o[k].fog = q[k]->fog;
#define P8(x) (uint32_t)((x) > 255 ? 255 : (x) < 0 ? 0 : (x))
        o[k].rgba = P8(q[k]->r + (hl ? q[k]->sr : 0)) | P8(q[k]->g + (hl ? q[k]->sg : 0)) << 8 | P8(q[k]->b + (hl ? q[k]->sb : 0)) << 16 | (uint32_t)(q[k]->a & 255) << 24; }
    if (persp) { const GeState *ge = ge_state_ptr(); const float ar = (o[1].x - o[0].x) * (o[2].y - o[0].y) - (o[2].x - o[0].x) * (o[1].y - o[0].y);
        if (ar == 0 || (ge->cull_enable && !ge->clear && ar < 0)) return;
#define ALL(f, op, v) (o[0].f op (v) && o[1].f op (v) && o[2].f op (v))
        if (ALL(x, <, (float)ge->scis_x1) || ALL(x, >, (float)ge->scis_x2 + 1) || ALL(y, <, (float)ge->scis_y1) || ALL(y, >, (float)ge->scis_y2 + 1)) return; }
    emit(&o[0], &o[1], &o[2]);
}

/* ---- vertex formats ---- */
void gefast_legacy_sprite(const GeVtx *g, const GeVtx *h, int persp) {
    const GeVtx *q[2] = { g, h }; FVtx o[2]; if (s_soft) return;
    for (int k = 0; k < 2; k++) { const float w = persp && q[k]->rw != 0 ? 1.0f / q[k]->rw : 1.0f;
        o[k] = (FVtx){ q[k]->x, q[k]->y, q[k]->z, q[k]->rw, q[k]->u * w, q[k]->v * w, (uint32_t)(q[k]->r & 255) | (uint32_t)(q[k]->g & 255) << 8 | (uint32_t)(q[k]->b & 255) << 16 | (uint32_t)(q[k]->a & 255) << 24, q[k]->fog }; }
    emit_sprite(&o[0], &o[1]);
}
static void fmt_of(uint32_t vt, Fmt *f) {
    static const int sz[4] = { 0, 1, 2, 4 }, csz[8] = { 0, 0, 0, 0, 2, 2, 2, 4 }; int o = 0, m = 1, a;
#define AL(n) do { a = (n); o = (o + a - 1) & ~(a - 1); if (a > m) m = a; } while (0)
    f->tc = vt & 3; f->col = vt >> 2 & 7; f->nrm = vt >> 5 & 3; f->pos = vt >> 7 & 3; f->w = vt >> 9 & 3; f->nw = f->w ? (int)(vt >> 14 & 7) + 1 : 0;
    if (f->w) { AL(sz[f->w]); f->wo = o; o += a * f->nw; }
    if (f->tc) { AL(sz[f->tc]); f->tco = o; o += a * 2; }
    if (f->col) { AL(csz[f->col]); f->colo = o; o += a; }
    if (f->nrm) { AL(sz[f->nrm]); f->nrmo = o; o += a * 3; }
    AL(sz[f->pos ? f->pos : 3]); f->poso = o; o += a * 3; f->stride = (o + m - 1) & ~(m - 1);
}
AI void rd_uv(const uint8_t *p, const Fmt *f, float *u, float *v) {
    if (f->tc == 3) { memcpy(u, p + f->tco, 4); memcpy(v, p + f->tco + 4, 4); }
    else if (f->tc == 2) { uint16_t t[2]; memcpy(t, p + f->tco, 4); *u = t[0] * (1.0f / 32768.0f); *v = t[1] * (1.0f / 32768.0f); }
    else if (f->tc == 1) { *u = p[f->tco] * (1.0f / 128.0f); *v = p[f->tco + 1] * (1.0f / 128.0f); } else *u = *v = 0;
}
AI uint32_t rd_col(const uint8_t *p, const Fmt *f) {
    uint32_t c; if (f->col == 7) { memcpy(&c, p + f->colo, 4); return c; }
    uint16_t h; memcpy(&h, p + f->colo, 2); c = h;
    switch (f->col) {
        case 4: return (c & 31) * 255 / 31 | ((c >> 5 & 63) * 255 / 63) << 8 | ((c >> 11 & 31) * 255 / 31) << 16 | 0xff000000u;
        case 5: return (c & 31) * 255 / 31 | ((c >> 5 & 31) * 255 / 31) << 8 | ((c >> 10 & 31) * 255 / 31) << 16 | (c & 0x8000 ? 0xff000000u : 0);
        default: return (c & 15) * 17 | ((c >> 4 & 15) * 17) << 8 | ((c >> 8 & 15) * 17) << 16 | (c >> 12 & 15) * 17u << 24; }
}

/* ---- mesh store ---- */
#define ARENA (24u << 20)
#define HN 8192
static uint8_t *s_ar; static uint32_t s_au; static Mesh *s_h[HN]; static int s_hn; static unsigned s_frame, s_bframe, s_bleft;
static void *aalloc(uint32_t n) { n = (n + 63) & ~63u; if (s_au + n > ARENA) return NULL; void *p = s_ar + s_au; s_au += n; return p; }
static uint32_t sum_of(const uint8_t *p, uint32_t n) { uint32_t a = 1, b = 0; const uint32_t *q = (const uint32_t *)(uintptr_t)p; for (uint32_t i = 0; i < n / 4; i++) { if (!(i & 15)) __builtin_prefetch(q + i + 48); a += q[i]; b += a; } return a ^ (b << 7 | b >> 25); }
AI uint32_t w32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int mesh_ok(Mesh *m, const uint8_t *p, uint32_t bytes) {
    const uint32_t q = (bytes / 4) & ~3u; if (w32(p) != m->s[0] || w32(p + q) != m->s[1] || w32(p + 2 * q) != m->s[2] || w32(p + ((bytes - 4) & ~3u)) != m->s[3]) return 0;
    if (s_cmp && sum_of(p, bytes) != m->sum) { S.stale++; return 0; }      /* checking runs read it all every time */
    return (++m->uses & 31) || sum_of(p, bytes) == m->sum;          /* everything is read again every 32nd use */
}
static uint16_t s_tab[1 << 17]; static uint32_t s_first[MAXV];
static Mesh *mesh_build(uint32_t va, uint32_t vt, int count, const Fmt *f, const uint8_t *p) {
    const int st = f->stride; int bits = 4; while ((1 << bits) < count * 2) bits++; if (bits > 17) return NULL;
    const uint32_t mask = (1u << bits) - 1; const uint32_t mark = s_au; memset(s_tab, 0, sizeof(uint16_t) << bits);
    Mesh *m = aalloc(sizeof *m); uint16_t *ix = aalloc((uint32_t)count * 2 + 16); if (!m || !ix) { s_au = mark; return NULL; }
    memset(m, 0, sizeof *m); int nu = 0;
    for (int i = 0; i < count; i++) { const uint8_t *q = p + i * st; uint32_t h = 0; for (int k = 0; k + 4 <= st; k += 4) { h = (h ^ w32(q + k)) * 0x9E3779B1u; h ^= h >> 15; }
        if (st & 3) { uint32_t t = 0; memcpy(&t, q + (st & ~3), (size_t)(st & 3)); h = (h ^ t) * 0x9E3779B1u; h ^= h >> 15; }
        for (h &= mask; ; h = (h + 1) & mask) { const uint16_t e = s_tab[h]; if (!e) { if (nu >= 65534) { s_au = mark; return NULL; } s_first[nu] = (uint32_t)i; s_tab[h] = (uint16_t)++nu; ix[i] = (uint16_t)(nu - 1); break; }
            if (!memcmp(p + s_first[e - 1] * (uint32_t)st, q, (size_t)st)) { ix[i] = (uint16_t)(e - 1); break; } } }
    const int nb = (nu + 3) >> 2; m->nw = f->nw;
    if (f->nw) { m->sk = aalloc((uint32_t)nu * sizeof(SkV)); if (!m->sk) { s_au = mark; return NULL; } }
    else { if (f->pos == 3) m->fp = aalloc((uint32_t)nb * sizeof(PosF)); else m->pos = aalloc((uint32_t)nb * sizeof(PosB)); m->att = aalloc((uint32_t)nb * sizeof(AttB)); if ((!m->pos && !m->fp) || !m->att) { s_au = mark; return NULL; } }
    for (int k = 0; k < 3; k++) { m->lo[k] = 1e30f; m->hi[k] = -1e30f; }
    for (int i = 0; i < (f->nw ? nu : nb * 4); i++) { const uint8_t *q = p + s_first[i < nu ? i : nu - 1] * (uint32_t)st; float c[3]; if (f->pos == 3) memcpy(c, q + f->poso, 12); else { int16_t h[3]; memcpy(h, q + f->poso, 6); for (int k = 0; k < 3; k++) c[k] = h[k]; }
        for (int k = 0; k < 3; k++) { if (c[k] < m->lo[k]) m->lo[k] = c[k]; if (c[k] > m->hi[k]) m->hi[k] = c[k]; }
        if (f->nw) { SkV *s = &m->sk[i]; memset(s, 0, sizeof *s); if (f->w == 1) { for (int k = 0; k < f->nw; k++) s->w[k] = q[f->wo + k] * (1.0f / 128.0f); } else { uint16_t wt[4] = { 0, 0, 0, 0 }; memcpy(wt, q + f->wo, (size_t)f->nw * 2); for (int k = 0; k < 4; k++) s->w[k] = wt[k] * (1.0f / 32768.0f); } s->c = f->col ? rd_col(q, f) : 0; for (int k = 0; k < 3; k++) { s->p[k] = c[k]; s->n[k] = (int8_t)q[f->nrmo + k]; } rd_uv(q, f, &s->u, &s->v); }
        else { AttB *a = &m->att[i >> 2]; const int l = i & 3; if (m->fp) { PosF *b = &m->fp[i >> 2]; b->x[l] = c[0]; b->y[l] = c[1]; b->z[l] = c[2]; } else { PosB *b = &m->pos[i >> 2]; b->x[l] = (int16_t)c[0]; b->y[l] = (int16_t)c[1]; b->z[l] = (int16_t)c[2]; } rd_uv(q, f, &a->u[l], &a->v[l]); a->c[l] = f->col ? rd_col(q, f) : 0; } }
    const uint32_t bytes = (uint32_t)(count * st), qn = (bytes / 4) & ~3u; m->va = va; m->vt = vt; m->count = count; m->nu = nu; m->idx = ix; m->sum = sum_of(p, bytes);
    m->s[0] = w32(p); m->s[1] = w32(p + qn); m->s[2] = w32(p + 2 * qn); m->s[3] = w32(p + ((bytes - 4) & ~3u)); m->uses = va >> 6; S.built++; return m;
}
static Mesh *mesh_get(uint32_t va, uint32_t vt, int count, const Fmt *f, const uint8_t *p) {
    if (!s_ar) { if (posix_memalign((void **)&s_ar, 64, ARENA)) { s_ar = NULL; return NULL; } }
    uint32_t h = ((va >> 2) * 0x9E3779B1u ^ (uint32_t)count * 0x85EBCA6Bu ^ vt) >> 19;
    for (int n = 0; n < 32; n++, h = (h + 1) & (HN - 1)) { Mesh *m = s_h[h];
        if (m && (m->va != va || m->count != count || m->vt != vt)) continue;
        if (m && mesh_ok(m, p, (uint32_t)(count * f->stride))) return m;
        if (m) S.bad++;
        if (s_bframe != s_frame) { s_bframe = s_frame; s_bleft = 12000; }       /* at most this many vertices sorted per frame */
        if (s_bleft < (unsigned)count && s_bleft != 12000) return NULL;
        s_bleft = s_bleft > (unsigned)count ? s_bleft - (unsigned)count : 0;
        if (s_hn > HN * 3 / 4 || s_au > ARENA - (2u << 20)) { memset(s_h, 0, sizeof s_h); s_hn = 0; s_au = 0; m = NULL; }
        Mesh *b = mesh_build(va, vt, count, f, p); if (b && !m) s_hn++;
        s_h[h] = b ? b : NULL; return b; }
    memset(s_h, 0, sizeof s_h); s_hn = 0; s_au = 0; return NULL;
}
void gefast_frame(void) { s_frame++; }

/* ---- transform ---- */
static FVtx s_o[MAXV + 8] __attribute__((aligned(64))); static uint8_t s_f[MAXV + 8];
static PndV s_p[MAXV + 8]; static uint32_t s_pg[MAXV + 8], s_pc;
static v4 s_c[MAXV / 4 + 2][4];                                  /* clip coordinates, only of groups with a vertex behind the near plane; of all with s_keepc */
static int s_keepc; static struct { const struct Mesh *m; const void *k; int n; } s_cs;     /* the draw's positions, for all_clip */
static void all_clip(const Draw *d);
AI void project4(const Draw *d, v4 cx, v4 cy, v4 cz, v4 cw, v4 fog, v4 u, v4 v, i4 col, FVtx *o, uint8_t *fl) {
    const v4 rw = rcp4(cw), gx = cx * rw * S1(d->xs) + S1(d->xc), gy = cy * rw * S1(d->ys) + S1(d->yc); v4 gz = cz * rw * S1(d->zs) + S1(d->zc);
    const v4 z0 = S1(0), SB = S1(4095.0f + 15.5f / 16.0f), zo = cw * S1(1.000030517578125f), x = gx - S1(d->ox), y = gy - S1(d->oy);
    i4 f = ((cz + cw < z0) | (cw <= S1(NEAR_W))) & F_NEAR, oor = (gx >= SB) | (gy >= SB) | (gx < z0) | (gy < z0);
    if (!d->dc) oor |= (gz < z0) | (gz >= S1(65536.0f));
    f |= (oor & F_OOR) | ((cz >= zo) & F_ZP) | ((-cz >= zo) & F_ZN) | ((x < S1(d->sx1)) & F_L) | ((x > S1(d->sx2)) & F_R) | ((y < S1(d->sy1)) & F_T) | ((y > S1(d->sy2)) & F_B);
    b4 fb = __builtin_convertvector(f, b4); memcpy(fl, &fb, 4); uint32_t fw; memcpy(&fw, &fb, 4);
    if (__builtin_expect(fw & 0x01010101u, 0)) { v4 *c = s_c[(fl - s_f) >> 2]; c[0] = cx; c[1] = cy; c[2] = cz; c[3] = cw; }
    gz = min4(max4(gz, z0), S1(65535.0f));
#define T4(a, b, c, e, D) do { v4 p = __builtin_shufflevector(a, b, 0, 4, 2, 6), q = __builtin_shufflevector(a, b, 1, 5, 3, 7), r = __builtin_shufflevector(c, e, 0, 4, 2, 6), s = __builtin_shufflevector(c, e, 1, 5, 3, 7); \
        *(v4 *)((char *)&o[0] + D) = __builtin_shufflevector(p, r, 0, 1, 4, 5); *(v4 *)((char *)&o[1] + D) = __builtin_shufflevector(q, s, 0, 1, 4, 5); \
        *(v4 *)((char *)&o[2] + D) = __builtin_shufflevector(p, r, 2, 3, 6, 7); *(v4 *)((char *)&o[3] + D) = __builtin_shufflevector(q, s, 2, 3, 6, 7); } while (0)
    T4(x, y, gz, rw, 0); T4(u, v, (v4)col, fog, 16);
}
AI i4 colour4(const Draw *d, const uint32_t *c) {
    if (d->colmode == 0) { i4 r; memcpy(&r, c, 16); return r; }
    if (d->colmode == 1) { const int k = (int)d->cc; return (i4){ k, k, k, k }; }
    if (d->colmode == 4) { i4 r; for (int i = 0; i < 4; i++) { const v4 x = min4(max4((v4){ (float)(c[i] & 255), (float)(c[i] >> 8 & 255), (float)(c[i] >> 16 & 255), (float)(c[i] >> 24) } * d->ka + d->ea, S1(0)), S1(255));
            r[i] = (int)((uint32_t)x[0] | (uint32_t)x[1] << 8 | (uint32_t)x[2] << 16 | (uint32_t)x[3] << 24); } return r; }
    b16 s; memcpy(&s, c, 16); h16 t = __builtin_convertvector(s, h16);
#define R4(a) a[0], a[1], a[2], a[3], a[0], a[1], a[2], a[3], a[0], a[1], a[2], a[3], a[0], a[1], a[2], a[3]
    t = t * (h16){ R4(d->ca) } + 128; t = (t + (t >> 8)) >> 8;
    if (d->colmode == 3) { t += (h16){ R4(d->ce) }; const h16 k = (h16)(t > 255); t = (t & ~k) | (k & 255); }
    b16 r = __builtin_convertvector(t, b16); return (i4)r;
}
AI void xf4(const Draw *d, v4 X, v4 Y, v4 Z, const float *u, const float *v, const uint32_t *c, FVtx *o, uint8_t *fl) {
#define ROW(r) (X * S1(d->m[0][r]) + Y * S1(d->m[1][r]) + Z * S1(d->m[2][r]) + S1(d->m[3][r]))
    v4 fog = S1(1); if (d->fog) fog = min4(max4(X * S1(d->fr[0]) + Y * S1(d->fr[1]) + Z * S1(d->fr[2]) + S1(d->fr[3]), S1(0)), S1(1));
    project4(d, ROW(0), ROW(1), ROW(2), ROW(3), fog, *(const v4u *)u * S1(d->su) + S1(d->ou), *(const v4u *)v * S1(d->sv) + S1(d->ov), colour4(d, c), o, fl);
}
/* ---- skinned, lit ---- */
typedef struct { v4 b[8][4], n[8][3], w[8][4], t, tw; int nw, nl, point; struct { int comp, type; v4 pos, amb, dif, spec; float att[3]; int hs; } l[4]; v4 emi, amb, ma, md; float coef; int ipow, lit, vcol, mu; uint32_t alpha; int tg; v4 tm[4]; } Skin;     /* tg: 1 texture matrix, 2 environment map; tm: columns giving s, t, q */
AI float dot3(v4 a, v4 b) { const v4 c = a * b; return c[0] + c[1] + c[2]; }
AI v4 rsq4(v4 x) {
#ifdef __ARM_NEON
    float32x4_t v = (float32x4_t)x, e = vrsqrteq_f32(v); e = vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(v, e), e)); e = vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(v, e), e)); return (v4)e;
#else
    return (v4){ 1.0f / sqrtf(x[0]), 1.0f / sqrtf(x[1]), 1.0f / sqrtf(x[2]), 1.0f / sqrtf(x[3]) };
#endif
}
AI v4 spow4(const Skin *k, v4 x) { if (!(k->coef > 0)) return x; if (!k->ipow) { for (int i = 0; i < 4; i++) x[i] = powf(x[i], k->coef); return x; }
    v4 r = S1(1); for (int n = k->ipow; ; ) { if (n & 1) r *= x; n >>= 1; if (!n) return r; x *= x; } }
#define LN(a, i) __builtin_shufflevector(a, a, i, i, i, i)
AI void tr4(const v4 *a, v4 *o) { const v4 p = __builtin_shufflevector(a[0], a[1], 0, 4, 2, 6), q = __builtin_shufflevector(a[0], a[1], 1, 5, 3, 7), r = __builtin_shufflevector(a[2], a[3], 0, 4, 2, 6), t = __builtin_shufflevector(a[2], a[3], 1, 5, 3, 7);
    o[0] = __builtin_shufflevector(p, r, 0, 1, 4, 5); o[1] = __builtin_shufflevector(q, t, 0, 1, 4, 5); o[2] = __builtin_shufflevector(p, r, 2, 3, 6, 7); o[3] = __builtin_shufflevector(q, t, 2, 3, 6, 7); }
AI v4 mask4(i4 m, v4 a) { return (v4)((i4)a & m); }
/* normal, lights, colour (col) and generated texture coordinates of four vertices */
#define TO8(x) __builtin_convertvector(min4(max4((x) * S1(255.0f) + S1(0.5f), Z), S1(255.0f)), i4)
#define TG(r) (N[0] * LN(k->tm[0], r) + N[1] * LN(k->tm[1], r) + N[2] * LN(k->tm[2], r) + LN(k->tm[3], r))
#define CH(s) (__builtin_convertvector(vc >> (s) & SI(255), v4) * S1(1.0f / 255.0f))
typedef uint32_t u4 __attribute__((vector_size(16)));
#define LIGHT4 \
        { const v4 d2 = N[0] * N[0] + N[1] * N[1] + N[2] * N[2], q = mask4(d2 > Z, rsq4(d2)); N[0] *= q; N[1] *= q; N[2] *= q; } \
        v4 AR = LN(k->amb, 0), AG = LN(k->amb, 1), AB = LN(k->amb, 2), DR = Z, DG = Z, DB = Z, PR = Z, PG = Z, PB = Z; \
        for (int l = 0; l < k->nl; l++) { v4 dx = LN(k->l[l].pos, 0), dy = LN(k->l[l].pos, 1), dz = LN(k->l[l].pos, 2), att = O; \
            if (k->l[l].type) { dx -= W[0]; dy -= W[1]; dz -= W[2]; const v4 d2 = dx * dx + dy * dy + dz * dz, q = mask4(d2 > Z, rsq4(d2)), den = S1(k->l[l].att[0]) + S1(k->l[l].att[1]) * (d2 * q) + S1(k->l[l].att[2]) * d2; \
                att = sel(den > O, rcp4(den), O); dx *= q; dy *= q; dz *= q; } \
            const v4 n0 = N[0] * dx + N[1] * dy + N[2] * dz; v4 nd = max4(n0, Z); if (k->l[l].comp == 2) nd = mask4(nd > Z, spow4(k, nd)); \
            const v4 na = nd * att; AR += LN(k->l[l].amb, 0) * att; AG += LN(k->l[l].amb, 1) * att; AB += LN(k->l[l].amb, 2) * att; DR += LN(k->l[l].dif, 0) * na; DG += LN(k->l[l].dif, 1) * na; DB += LN(k->l[l].dif, 2) * na; \
            if ((k->l[l].comp & 1) && k->l[l].hs) { v4 sp = O; if (k->coef > 0) { const v4 hz = dz + O, h2 = dx * dx + dy * dy + hz * hz, nh = mask4(h2 > Z, max4((N[0] * dx + N[1] * dy + N[2] * hz) * rsq4(h2), Z)); sp = mask4(nh > Z, spow4(k, nh)); } \
                sp = mask4(n0 >= Z, sp) * att; PR += LN(k->l[l].spec, 0) * sp; PG += LN(k->l[l].spec, 1) * sp; PB += LN(k->l[l].spec, 2) * sp; } } \
        v4 R = LN(k->emi, 0), G = LN(k->emi, 1), B = LN(k->emi, 2); \
        if (k->mu) { const v4 VR = CH(0), VG = CH(8), VB = CH(16); if (k->mu & 1) { AR *= VR; AG *= VG; AB *= VB; } if (k->mu & 2) { DR *= VR; DG *= VG; DB *= VB; } if (k->mu & 4) { PR *= VR; PG *= VG; PB *= VB; } } \
        R += AR * LN(k->ma, 0) + DR * LN(k->md, 0) + PR; G += AG * LN(k->ma, 1) + DG * LN(k->md, 1) + PG; B += AB * LN(k->ma, 2) + DB * LN(k->md, 2) + PB; \
        col = TO8(R) | TO8(G) << 8 | TO8(B) << 16 | (k->mu & 1 ? __builtin_convertvector((__builtin_convertvector((i4)((u4)vc >> 24), v4) * S1((float)k->alpha * (1.0f / 255.0f)) + S1(0.5f)), i4) << 24 : al); \
        if (k->tg) { \
            u = TG(0); v = TG(1); if (k->tg == 1) { v4 q = TG(2); q = rcp4(sel(q == Z, O, q)); u *= q; v *= q; } }
/* in vectors all the way: no value goes from the vector to the scalar unit (that stalls a Cortex-A9) */
/* ---- triangles ---- */
typedef struct { float x, y, z, w, u, v, fog; int col[4]; } CV;
/* a triangle with some, not all, vertices behind the near plane: ge.c's rules (ProcessTriangle, clip_poly_near) on the values already computed */
static __attribute__((noinline)) int clip_tri(const Draw *d, uint32_t i0, uint32_t i1, uint32_t i2, int flip) {
    const uint32_t id[3] = { flip ? i1 : i0, flip ? i0 : i1, i2 }; CV c[3], o[4]; int zp = 0, zn = 0, in = 0, low = 0, neg = 0; unsigned out = 15; float nd[3];
    const float L = d->xc - d->ox - d->sx1, R = d->xc - d->ox - d->sx2, T = d->yc - d->oy - d->sy1, B = d->yc - d->oy - d->sy2;
    /* a corner whose group is all in front has none yet: then all of the draw's. (Not the old code for this triangle: which corners share a group differs between layers) */
    if (!s_keepc) for (int k = 0; k < 3; k++) { uint32_t w; memcpy(&w, s_f + (id[k] & ~3u), 4); if (!(w & 0x01010101u)) { all_clip(d); break; } }
    for (int k = 0; k < 3; k++) {
        const v4 *g = s_c[id[k] >> 2]; const int l = id[k] & 3; const FVtx *q = &s_o[id[k]];
        c[k] = (CV){ g[0][l], g[1][l], g[2][l], g[3][l], q->u, q->v, q->fog, { (int)(q->rgba & 255), (int)(q->rgba >> 8 & 255), (int)(q->rgba >> 16 & 255), (int)(q->rgba >> 24) } };
        const float x = c[k].x * d->xs, y = c[k].y * d->ys, w = c[k].w; out &= (unsigned)(x + L * w < 0) | (unsigned)(x + R * w > 0) << 1 | (unsigned)(y + T * w < 0) << 2 | (unsigned)(y + B * w > 0) << 3;
        nd[k] = c[k].z + w; in += nd[k] >= 0; low += !(w > NEAR_W); neg += w < 0;
        const float zw = c[k].z / w; zp += zw >= 1.000030517578125f; zn += -zw >= 1.000030517578125f;
        if ((s_f[id[k]] & F_OOR) && (!d->dc || c[k].z > -w)) return 0; }
    if (neg == 3 || (!d->dc && zp + zn) || zp >= 3 || zn >= 3 || !in || (in == 3 && low)) return 0;
    if (out) return 1;
    int m = 0, made[4] = { 0, 0, 0, 0 };
    /* the same result whichever corner comes first, as layers on each other need it: start at the first corner in front, cut from the front to the back */
    int k0 = 0; if (!s_cmp) for (int k = 0; k < 3; k++) if (nd[k] >= 0 && nd[k ? k - 1 : 2] < 0) k0 = k;
    for (int kk = 0; kk < 3; kk++) { const int k = (k0 + kk) % 3, n = k == 2 ? 0 : k + 1; const CV *a = &c[k], *b = &c[n]; if (nd[k] >= 0) o[m++] = *a;
        if ((nd[k] >= 0) != (nd[n] >= 0)) { const int back = nd[k] < 0; const float ia = nd[back ? n : k], ib = nd[back ? k : n], t = ia / (ia - ib); if (back) { const CV *z = a; a = b; b = z; } CV *q = &o[m]; made[m++] = 1;
            q->x = a->x + (b->x - a->x) * t; q->y = a->y + (b->y - a->y) * t; q->z = a->z + (b->z - a->z) * t; q->w = a->w + (b->w - a->w) * t; q->u = a->u + (b->u - a->u) * t; q->v = a->v + (b->v - a->v) * t; q->fog = a->fog + (b->fog - a->fog) * t;
            for (int j = 0; j < 4; j++) q->col[j] = a->col[j] + (int)((float)(b->col[j] - a->col[j]) * t); } }
    FVtx p[4]; int bad[4]; const float SB = 4095.0f + 15.5f / 16.0f;
    for (int k = 0; k < m; k++) { bad[k] = o[k].w <= NEAR_W; if (bad[k]) continue; const float r = 1.0f / o[k].w, x = o[k].x * r * d->xs + d->xc, y = o[k].y * r * d->ys + d->yc, z = o[k].z * r * d->zs + d->zc;
        if (made[k]) bad[k] = x >= SB || y >= SB || x < 0 || y < 0 || (!d->dc && (z < 0 || z >= 65536.0f));
        p[k] = (FVtx){ x - d->ox, y - d->oy, z < 0 ? 0 : z > 65535.0f ? 65535.0f : z, r, o[k].u, o[k].v, (uint32_t)o[k].col[0] | (uint32_t)o[k].col[1] << 8 | (uint32_t)o[k].col[2] << 16 | (uint32_t)o[k].col[3] << 24, o[k].fog }; }
    for (int k = 2; k < m; k++) if (!bad[0] && !bad[k - 1] && !bad[k]) { const FVtx *a = &p[0], *b = &p[k - 1], *e = &p[k]; S.acc++;
        const float ar = (b->x - a->x) * (e->y - a->y) - (e->x - a->x) * (b->y - a->y); if (d->cull ? !(ar > 0) : ar == 0) continue;
#define A3(f, op, v) (a->f op (v) && b->f op (v) && e->f op (v))
        if (A3(x, <, d->sx1) || A3(x, >, d->sx2) || A3(y, <, d->sy1) || A3(y, >, d->sy2)) continue;
        S.emit++; emit(a, b, e); }
    return 1;
}
AI void tri(const Draw *d, uint32_t i0, uint32_t i1, uint32_t i2, int flip, uint32_t vb, int st, int o0, int o1, int o2) {
    const uint32_t f0 = s_f[i0], f1 = s_f[i1], f2 = s_f[i2], any = f0 | f1 | f2, all = f0 & f1 & f2;
    if (__builtin_expect(any & (F_NEAR | F_OOR), 0)) {
        if (!(any & F_NEAR) || (all & F_NEAR)) return;
        if (clip_tri(d, i0, i1, i2, flip) >= 0) return;
        S.slow++; const uint32_t a[3] = { vb + (uint32_t)(o0 * st), vb + (uint32_t)(o1 * st), vb + (uint32_t)(o2 * st) }; ge_slow_tri(a, flip); return; }
    if ((all & (F_ZP | F_ZN)) || (!d->dc && (any & (F_ZP | F_ZN)))) return;
    S.acc++; if (all & F_OUT) return;
    const FVtx *a = &s_o[i0], *b = &s_o[i1], *c = &s_o[i2];
    float ar = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y); if (flip) ar = -ar;
    if (d->cull ? !(ar > 0) : ar == 0) return;
    S.emit++; if (flip) emit_i(i1, i0, i2); else emit_i(i0, i1, i2);
}

/* ---- meshes from the store: positions first, then the triangles, then colour, light and texture of the groups of four
 * vertices that a triangle on the screen uses. 17 bytes a vertex until then (a mesh stays in the first-level cache). ---- */
static int32_t s_xy[2 * MAXV + 16] __attribute__((aligned(64))); static float s_zw[2 * MAXV + 16] __attribute__((aligned(64)));      /* x, y in 1/4096 PSP pixel; z, 1/w */
static PosF s_pf[MAXV / 4 + 2];                                  /* positions of a draw that is not in the store */
static uint32_t s_gp[MAXV / 4 + 2], s_go[MAXV / 4 + 2];          /* the draw a group was finished for: Pinedra's vertices (s_p), plain ones (s_o) */
typedef struct { const Draw *d; const Mesh *m; const Skin *k; } Fin;
AI void pos4(const Draw *d, v4 cx, v4 cy, v4 cz, v4 cw, int i) {
    const v4 rw = rcp4(cw), gx = cx * rw * S1(d->xs) + S1(d->xc), gy = cy * rw * S1(d->ys) + S1(d->yc); v4 gz = cz * rw * S1(d->zs) + S1(d->zc);
    const v4 z0 = S1(0), SB = S1(4095.0f + 15.5f / 16.0f), zo = cw * S1(1.000030517578125f), x = gx - S1(d->ox), y = gy - S1(d->oy);
    i4 f = ((cz + cw < z0) | (cw <= S1(NEAR_W))) & F_NEAR, oor = (gx >= SB) | (gy >= SB) | (gx < z0) | (gy < z0);
    if (!d->dc) oor |= (gz < z0) | (gz >= S1(65536.0f));
    f |= (oor & F_OOR) | ((cz >= zo) & F_ZP) | ((-cz >= zo) & F_ZN) | ((x < S1(d->sx1)) & F_L) | ((x > S1(d->sx2)) & F_R) | ((y < S1(d->sy1)) & F_T) | ((y > S1(d->sy2)) & F_B);
    b4 fb = __builtin_convertvector(f, b4); memcpy(s_f + i, &fb, 4); uint32_t fw; memcpy(&fw, &fb, 4);
    if (__builtin_expect(fw & 0x01010101u || s_keepc, 0)) { v4 *c = s_c[i >> 2]; c[0] = cx; c[1] = cy; c[2] = cz; c[3] = cw; }
    gz = min4(max4(gz, z0), S1(65535.0f)); const v4 LM = S1(16384.0f), LN_ = S1(-16384.0f);
    const i4 ix = __builtin_convertvector(min4(max4(x, LN_), LM) * S1(4096.0f), i4), iy = __builtin_convertvector(min4(max4(y, LN_), LM) * S1(4096.0f), i4);
    *(i4 *)&s_xy[2 * i] = __builtin_shufflevector(ix, iy, 0, 4, 1, 5); *(i4 *)&s_xy[2 * i + 4] = __builtin_shufflevector(ix, iy, 2, 6, 3, 7);
    *(v4 *)&s_zw[2 * i] = __builtin_shufflevector(gz, rw, 0, 4, 1, 5); *(v4 *)&s_zw[2 * i + 4] = __builtin_shufflevector(gz, rw, 2, 6, 3, 7);
}
#ifdef __ARM_NEON
static void neon_pos_mesh(const Draw *d, const Mesh *M, int n); static void neon_pos_skin(const Draw *d, const Skin *k, const SkV *s, int n);
#endif
static __attribute__((noinline)) void pos_mesh(const Draw *d, const Mesh *M, int n) {
#ifdef __ARM_NEON
    if (d->dc) { neon_pos_mesh(d, M, n); return; }
#endif
    if (M->fp) { const PosF *p = M->fp; for (int i = 0; i < n; i += 4, p++) { const v4 X = *(const v4u *)p->x, Y = *(const v4u *)p->y, Z = *(const v4u *)p->z; pos4(d, ROW(0), ROW(1), ROW(2), ROW(3), i); } return; }
    const PosB *p = M->pos;
    for (int i = 0; i < n; i += 4, p++) { __builtin_prefetch(p + 5);
        const v4 X = __builtin_convertvector(*(const s4 *)p->x, v4), Y = __builtin_convertvector(*(const s4 *)p->y, v4), Z = __builtin_convertvector(*(const s4 *)p->z, v4);
        pos4(d, ROW(0), ROW(1), ROW(2), ROW(3), i); }
}
AI void pos_skin_n(const Draw *d, const Skin *k, const SkV *s, int n, const int nw) {
    for (int i = 0; i < n; i += 4) { v4 ac[4], c[4]; __builtin_prefetch(s + i + 6); __builtin_prefetch((const char *)(s + i + 6) + 64); __builtin_prefetch((const char *)(s + i + 6) + 128); __builtin_prefetch((const char *)(s + i + 6) + 192);
        for (int j = 0; j < 4; j++) { const SkV *q = &s[i + j < n ? i + j : n - 1]; const v4 P = q->p, w = q->w; v4 a = k->t;
#define PBONE(x) if (nw > x) a += (k->b[x][0] * LN(P, 0) + k->b[x][1] * LN(P, 1) + k->b[x][2] * LN(P, 2) + k->b[x][3]) * LN(w, x);
            PBONE(0) PBONE(1) PBONE(2) PBONE(3) ac[j] = a; }
        tr4(ac, c); pos4(d, c[0], c[1], c[2], c[3], i); }
}
static __attribute__((noinline)) void pos_skin(const Draw *d, const Skin *k, const SkV *s, int n) {
#ifdef __ARM_NEON
    if (d->dc) { neon_pos_skin(d, k, s, n); return; }
#endif
    if (k->nw == 1) pos_skin_n(d, k, s, n, 1); else if (k->nw == 2) pos_skin_n(d, k, s, n, 2); else pos_skin_n(d, k, s, n, k->nw); }
#ifdef __ARM_NEON
/* The Cortex-A9's version of pos4 (with depth clamping, the usual case): the screen's scale and offset are in the matrix
 * (a: x and y rows times 1/w give PSP pixels), constants are used by lane or from memory, flags by shift-and-insert, and
 * nothing goes to the core's registers. Groups behind the near plane or far outside are looked at again afterwards. */
static float s_lim[24] __attribute__((aligned(16)));
AI void neon_tail(const float32x4_t c[4], const float *lim, int i) {
    float32x4_t w = vrecpeq_f32(c[3]); w = vmulq_f32(w, vrecpsq_f32(c[3], w)); w = vmulq_f32(w, vrecpsq_f32(c[3], w));
    const float32x4_t x = vmulq_f32(c[0], w), y = vmulq_f32(c[1], w), zo = vmulq_f32(c[3], vld1q_f32(lim + 20));
    { uint32x4_t f = vorrq_u32(vcltq_f32(vaddq_f32(c[2], c[3]), vdupq_n_f32(0)), vcleq_f32(c[3], vdupq_n_f32(NEAR_W)));
            f = vsliq_n_u32(f, vdupq_n_u32(0), 1);
            f = vsliq_n_u32(f, vcgeq_f32(c[2], zo), 2);
            f = vsliq_n_u32(f, vcleq_f32(c[2], vnegq_f32(zo)), 3);
            f = vsliq_n_u32(f, vcltq_f32(x, vld1q_f32(lim)), 4);
            f = vsliq_n_u32(f, vcgtq_f32(x, vld1q_f32(lim + 4)), 5);
            f = vsliq_n_u32(f, vcltq_f32(y, vld1q_f32(lim + 8)), 6);
            f = vsliq_n_u32(f, vcgtq_f32(y, vld1q_f32(lim + 12)), 7);
      vst1_lane_u32((uint32_t *)(void *)(s_f + i), vreinterpret_u32_u8(vmovn_u16(vcombine_u16(vmovn_u32(f), vmovn_u32(f)))), 0); }
    const float32x2_t zv = vld1_f32(lim + 16); float32x4_t z = vaddq_f32(vmulq_lane_f32(vmulq_f32(c[2], w), zv, 0), vdupq_lane_f32(zv, 1));
    z = vminq_f32(vmaxq_f32(z, vdupq_n_f32(0)), vdupq_n_f32(65535.0f));
    const int32x4x2_t xy = { { vcvtq_n_s32_f32(x, 12), vcvtq_n_s32_f32(y, 12) } }; vst2q_s32(&s_xy[2 * i], xy); const float32x4x2_t zw = { { z, w } }; vst2q_f32(&s_zw[2 * i], zw);
}
AI void neon_mesh_c(const float32x4_t m[4], const PosB *p, float32x4_t c[4]) {
    int16x4_t x_, y_, z_; __asm__("vld1.16 {%P0}, [%3]!\n vld1.16 {%P1}, [%3]!\n vld1.16 {%P2}, [%3]" : "=w"(x_), "=w"(y_), "=w"(z_), "+r"(p) : : "memory");     /* the compiler took z through the stack */
    const float32x4_t X = vcvtq_f32_s32(vmovl_s16(x_)), Y = vcvtq_f32_s32(vmovl_s16(y_)), Z = vcvtq_f32_s32(vmovl_s16(z_));
#define NR(l, h, n) vaddq_f32(vaddq_f32(vmulq_lane_f32(X, vget_##h##_f32(m[0]), n), vmulq_lane_f32(Y, vget_##h##_f32(m[1]), n)), vaddq_f32(vmulq_lane_f32(Z, vget_##h##_f32(m[2]), n), vdupq_lane_f32(vget_##h##_f32(m[3]), n)))
    c[0] = NR(0, low, 0); c[1] = NR(1, low, 1); c[2] = NR(2, high, 0); c[3] = NR(3, high, 1);
}
AI void neon_skin_c(const Skin *k, const v4 b[][4], v4 t, const SkV *s, int i, int n, const int nw, float32x4_t c[4]) {
    v4 ac[4], o[4]; (void)k;
    for (int j = 0; j < 4; j++) { const SkV *q = &s[i + j < n ? i + j : n - 1]; const v4 P = q->p, w = q->w; v4 a = t;
#define QBONE(x) if (nw > x) a += (b[x][0] * LN(P, 0) + b[x][1] * LN(P, 1) + b[x][2] * LN(P, 2) + b[x][3]) * LN(w, x);
        QBONE(0) QBONE(1) QBONE(2) QBONE(3) ac[j] = a; }
    tr4(ac, o); for (int j = 0; j < 4; j++) c[j] = (float32x4_t)o[j];
}
AI v4 to_px(const Draw *d, v4 c) { return (v4){ c[0] * d->xs + c[3] * (d->xc - d->ox), c[1] * d->ys + c[3] * (d->yc - d->oy), c[2], c[3] }; }
static void neon_lim(const Draw *d) { for (int l = 0; l < 4; l++) { s_lim[l] = d->sx1; s_lim[4 + l] = d->sx2; s_lim[8 + l] = d->sy1; s_lim[12 + l] = d->sy2; s_lim[20 + l] = 1.000030517578125f; } s_lim[16] = d->zs; s_lim[17] = d->zc; }
/* what the loop left out: far outside the PSP's drawing range, and the clip coordinates of groups at the near plane */
AI void neon_rare(const Draw *d, int i, const float32x4_t c[4]) {
    const int32_t x0 = (int32_t)(-d->ox * 4096.0f), y0 = (int32_t)(-d->oy * 4096.0f), SBI = (int32_t)((4095.0f + 15.5f / 16.0f) * 4096.0f);
    for (int j = i; j < i + 4; j++) { const int32_t x = s_xy[2 * j], y = s_xy[2 * j + 1]; if (x < x0 || y < y0 || x >= x0 + SBI || y >= y0 + SBI) s_f[j] |= F_OOR; }
    uint32_t w; memcpy(&w, s_f + i, 4); if (!(w & 0x01010101u) && !s_keepc) return;
    v4 *o = s_c[i >> 2]; o[2] = (v4)c[2]; o[3] = (v4)c[3]; o[0] = ((v4)c[0] - o[3] * S1(d->xc - d->ox)) * S1(1.0f / d->xs); o[1] = ((v4)c[1] - o[3] * S1(d->yc - d->oy)) * S1(1.0f / d->ys);
}
#define RARE(i) ({ uint32_t w_; memcpy(&w_, s_f + (i), 4); w_ & (0x01010101u * (F_NEAR | F_L | F_R | F_T | F_B)); })
AI void neon_mesh_f(const float32x4_t m[4], const PosF *p, float32x4_t c[4]) {
    const float32x4_t X = vld1q_f32(p->x), Y = vld1q_f32(p->y), Z = vld1q_f32(p->z);
    c[0] = NR(0, low, 0); c[1] = NR(1, low, 1); c[2] = NR(2, high, 0); c[3] = NR(3, high, 1);
}
static __attribute__((noinline)) void neon_pos_mesh(const Draw *d, const Mesh *M, int n) {
    if (M->fp) { const PosF *p = M->fp; float32x4_t m[4], c[4]; for (int k = 0; k < 4; k++) m[k] = (float32x4_t)to_px(d, d->m[k]);
        neon_lim(d); const float *lim = s_lim;
        for (int i = 0; i < n; i += 4) { __builtin_prefetch(p + (i >> 2) + 4); __builtin_prefetch((const char *)(p + (i >> 2) + 4) + 32); neon_mesh_f(m, p + (i >> 2), c); neon_tail(c, lim, i); }
        for (int i = 0; i < n; i += 4) if (__builtin_expect(RARE(i) || s_keepc, 0)) { neon_mesh_f(m, p + (i >> 2), c); neon_rare(d, i, c); }
        return; }
    const PosB *p = M->pos;
    float32x4_t m[4], c[4]; for (int k = 0; k < 4; k++) m[k] = (float32x4_t)to_px(d, d->m[k]);
    neon_lim(d); const float *lim = s_lim;
    for (int i = 0; i < n; i += 4) { __builtin_prefetch(p + (i >> 2) + 5); neon_mesh_c(m, p + (i >> 2), c); neon_tail(c, lim, i); }
    for (int i = 0; i < n; i += 4) if (__builtin_expect(RARE(i) || s_keepc, 0)) { neon_mesh_c(m, p + (i >> 2), c); neon_rare(d, i, c); }
}
AI void neon_pos_skin_n(const Draw *d, const Skin *k, const SkV *s, int n, const int nw) {
    v4 b[4][4]; float32x4_t c[4]; for (int x = 0; x < nw; x++) for (int j = 0; j < 4; j++) b[x][j] = to_px(d, k->b[x][j]); const v4 t = to_px(d, k->t);
    neon_lim(d); const float *lim = s_lim;
    for (int i = 0; i < n; i += 4) { const char *f = (const char *)(s + i + 6); __builtin_prefetch(f); __builtin_prefetch(f + 64); __builtin_prefetch(f + 128); __builtin_prefetch(f + 192);
        neon_skin_c(k, (const v4 (*)[4])b, t, s, i, n, nw, c); neon_tail(c, lim, i); }
    for (int i = 0; i < n; i += 4) if (__builtin_expect(RARE(i) || s_keepc, 0)) { neon_skin_c(k, (const v4 (*)[4])b, t, s, i, n, nw, c); neon_rare(d, i, c); }
}
static __attribute__((noinline)) void neon_pos_skin(const Draw *d, const Skin *k, const SkV *s, int n) { if (k->nw == 1) neon_pos_skin_n(d, k, s, n, 1); else if (k->nw == 2) neon_pos_skin_n(d, k, s, n, 2); else neon_pos_skin_n(d, k, s, n, k->nw); }
#endif
static __attribute__((noinline)) void all_clip(const Draw *d) { s_keepc = 1; if (s_cs.k) pos_skin(d, s_cs.k, s_cs.m->sk, s_cs.n); else pos_mesh(d, s_cs.m, s_cs.n); }        /* the same values again, and the clip coordinates of all; until the next draw */
/* a finished group: as Pinedra's vertices (pnd_conv's arithmetic, four at a time) or as plain ones */
AI void out4(int i, int plain, v4 u, v4 v, v4 fog, i4 col) {
    const i4 a = *(const i4 *)&s_xy[2 * i], b = *(const i4 *)&s_xy[2 * i + 4]; const v4 p0 = *(const v4 *)&s_zw[2 * i], q0 = *(const v4 *)&s_zw[2 * i + 4];
    const v4 x = __builtin_convertvector(__builtin_shufflevector(a, b, 0, 2, 4, 6), v4) * S1(1.0f / 4096.0f), y = __builtin_convertvector(__builtin_shufflevector(a, b, 1, 3, 5, 7), v4) * S1(1.0f / 4096.0f);
    const v4 z = __builtin_shufflevector(p0, q0, 0, 2, 4, 6), rw = __builtin_shufflevector(p0, q0, 1, 3, 5, 7);
    if (plain) { FVtx *o = s_o + i; T4(x, y, z, rw, 0); T4(u, v, (v4)col, fog, 16); return; }
#define SI(k) ((i4){ (int)(k), (int)(k), (int)(k), (int)(k) })
    const i4 X = (i4)(x * S1(pnd.k0[0]) + S1(pnd.k1[0])) - SI(0x4B400000), Y = (i4)(y * S1(pnd.k0[1]) + S1(pnd.k1[1])) - SI(0x4B400000);
    i4 zi = __builtin_convertvector(z * S1(pnd.k0[2]) + S1(pnd.k1[2]), i4); const i4 zm = zi > SI(0xFFFFFF); zi = (zi & ~zm) | (SI(0xFFFFFF) & zm);
    zi |= (i4)(fog * S1(255.0f) + S1(12582912.0f)) << 24;
    const v4 S_ = u * S1(pnd.su) + S1(pnd.ou), T_ = v * S1(pnd.sv) + S1(pnd.ov), n0 = S1(0); struct { FVtx v[4]; } *op = (void *)&s_p[i]; FVtx *o = op->v;
    T4((v4)X, (v4)Y, (v4)zi, rw, 0); T4((v4)col, S_, T_, n0, 16);
}
static __attribute__((noinline)) void fin_mesh(const Fin *F, int i, int plain) {
    const Draw *d = F->d; const AttB *a = &F->m->att[i >> 2]; v4 fog = S1(1);
    if (d->fog) { v4 X, Y, Z; if (F->m->fp) { const PosF *p = &F->m->fp[i >> 2]; X = *(const v4u *)p->x; Y = *(const v4u *)p->y; Z = *(const v4u *)p->z; }
        else { const PosB *p = &F->m->pos[i >> 2]; X = __builtin_convertvector(*(const s4 *)p->x, v4); Y = __builtin_convertvector(*(const s4 *)p->y, v4); Z = __builtin_convertvector(*(const s4 *)p->z, v4); }
        fog = min4(max4(X * S1(d->fr[0]) + Y * S1(d->fr[1]) + Z * S1(d->fr[2]) + S1(d->fr[3]), S1(0)), S1(1)); }
    out4(i, plain, *(const v4u *)a->u * S1(d->su) + S1(d->ou), *(const v4u *)a->v * S1(d->sv) + S1(d->ov), fog, colour4(d, a->c));
}
AI void fin_skin_n(const Fin *F, int i, int plain, const int nw) {
    const Draw *d = F->d; const Skin *k = F->k; const SkV *s = F->m->sk; const int n = F->m->nu; const v4 Z = S1(0), O = S1(1); const i4 al = SI(k->alpha << 24); v4 an[4], aw[4], N[4], W[4], u, v; i4 vc, col;
    if (!k->lit && !k->tg) {        /* no normals needed */
        for (int j = 0; j < 4; j++) { const SkV *q = &s[i + j < n ? i + j : n - 1]; ((float *)&u)[j] = q->u; ((float *)&v)[j] = q->v; ((uint32_t *)&vc)[j] = q->c; }
        col = k->vcol ? vc : SI(k->alpha); goto lit; }
    for (int j = 0; j < 4; j++) { const SkV *q = &s[i + j < n ? i + j : n - 1]; const v4 P = q->p, M = q->n, w = q->w; v4 b = Z, e = k->tw;
#define NBONE(x) if (nw > x) { const v4 t = LN(w, x); b += (k->n[x][0] * LN(M, 0) + k->n[x][1] * LN(M, 1) + k->n[x][2] * LN(M, 2)) * t; if (k->point) e += (k->w[x][0] * LN(P, 0) + k->w[x][1] * LN(P, 1) + k->w[x][2] * LN(P, 2) + k->w[x][3]) * t; }
        NBONE(0) NBONE(1) NBONE(2) NBONE(3)
        an[j] = b; aw[j] = e; ((float *)&u)[j] = q->u; ((float *)&v)[j] = q->v; ((uint32_t *)&vc)[j] = q->c; }
    tr4(an, N); if (k->point) tr4(aw, W);
    LIGHT4
    if (!k->lit) col = k->vcol ? vc : SI(k->alpha);
lit:;
    v4 fog = O; if (d->fog) { const v4 p0 = *(const v4 *)&s_zw[2 * i], q0 = *(const v4 *)&s_zw[2 * i + 4]; fog = min4(max4(rcp4(__builtin_shufflevector(p0, q0, 1, 3, 5, 7)) * S1(d->fr[2]) + S1(d->fr[3]), Z), O); }
    out4(i, plain, u * S1(d->su) + S1(d->ou), v * S1(d->sv) + S1(d->ov), fog, col);
}
static __attribute__((noinline)) void fin_skin(const Fin *F, int i, int plain) { if (F->k->nw == 1) fin_skin_n(F, i, plain, 1); else if (F->k->nw == 2) fin_skin_n(F, i, plain, 2); else fin_skin_n(F, i, plain, F->k->nw); }
AI void need(const Fin *F, uint32_t i, int plain) { const uint32_t g = i >> 2; uint32_t *t = plain ? s_go : s_gp; if (t[g] == s_pc) return; t[g] = s_pc; if (F->k) fin_skin(F, (int)(g << 2), plain); else fin_mesh(F, (int)(g << 2), plain); }
static __attribute__((noinline)) void mesh_tris(const Fin *F, int flip, uint32_t vb, int st) {
    const Draw *d = F->d; const uint16_t *x = F->m->idx; const int count = F->m->count, plain = s_soft | s_cmp, cull = d->cull; unsigned long acc = 0, em = 0;
    for (int i = 0; i + 2 < count; i += 3) { if (!(i & 15)) __builtin_prefetch(x + i + 64);
        const uint32_t i0 = x[i], i1 = x[i + 1], i2 = x[i + 2], f0 = s_f[i0], f1 = s_f[i1], f2 = s_f[i2], any = f0 | f1 | f2, all = f0 & f1 & f2;
        if (__builtin_expect(any & (F_NEAR | F_OOR | F_ZP | F_ZN), 0)) {
            if (any & (F_NEAR | F_OOR)) { if (!(any & F_NEAR) || (all & F_NEAR)) continue;
                need(F, i0, 1); need(F, i1, 1); need(F, i2, 1);
                if (clip_tri(d, i0, i1, i2, flip) >= 0) continue;
                S.slow++; const uint32_t a[3] = { vb + (uint32_t)(i * st), vb + (uint32_t)((i + 1) * st), vb + (uint32_t)((i + 2) * st) }; ge_slow_tri(a, flip); continue; }
            if ((all & (F_ZP | F_ZN)) || !d->dc) continue; }
        acc++; if (all & F_OUT) continue;
        const int32_t *a = &s_xy[2 * i0], *b = &s_xy[2 * i1], *c = &s_xy[2 * i2]; const int32_t ax = a[0], ay = a[1];
        int64_t ar = (int64_t)(b[0] - ax) * (c[1] - ay) - (int64_t)(c[0] - ax) * (b[1] - ay); if (flip) ar = -ar;
        if (cull ? ar <= 0 : ar == 0) continue;
        em++; const uint32_t j0 = flip ? i1 : i0, j1 = flip ? i0 : i1;
        if (__builtin_expect(plain, 0)) { need(F, j0, 1); need(F, j1, 1); need(F, i2, 1); emit(&s_o[j0], &s_o[j1], &s_o[i2]); continue; }
        if (s_newdraw) { s_newdraw = 0; if (!s_begun) { gefast_begin(); s_newdraw = 0; } pnd_state(ge_state_ptr()); }
        need(F, j0, 0); need(F, j1, 0); need(F, i2, 0); pnd_tri_v(&s_p[j0], &s_p[j1], &s_p[i2]); }
    S.acc += acc; S.emit += em;
}
static void mul44(const v4 a[4], const v4 b[4], v4 o[4]) { for (int c = 0; c < 4; c++) o[c] = a[0] * S1(b[c][0]) + a[1] * S1(b[c][1]) + a[2] * S1(b[c][2]) + a[3] * S1(b[c][3]); }
static void m43(const float *m, v4 o[4]) { for (int c = 0; c < 4; c++) o[c] = (v4){ m[c * 3], m[c * 3 + 1], m[c * 3 + 2], c == 3 ? 1.0f : 0.0f }; }
AI float f24(uint32_t d) { const uint32_t u = d << 8; float f; memcpy(&f, &u, 4); return f; }
AI float cf(uint32_t c, int k) { return (float)(c >> (8 * k) & 255) * (1.0f / 255.0f); }
AI uint32_t div255(uint32_t t) { t += 128; return (t + (t >> 8)) >> 8; }

/* The highlight that is the same for every vertex of this draw (separate specular, exponent 0, a light without direction): the core adds
 * it after the texture (pnd_state). A second light's part depends on the normal; it goes into the vertex colour, so the texture darkens it. */
static unsigned s_hlb;
static void highlight(const GeState *g) {
    pnd.hl = 0; s_hlb = 0; if (!g->lighting_enable || !g->light_mode || g->clear || (g->vtype & 0x800000) || g->spec_coef > 0 || ((g->mat_update & 4) && (g->vtype >> 2 & 7))) return;
    const uint32_t ms = g->mat_update & 4 ? (g->material_set ? g->material : 0xffffff) : g->mat_specular; uint32_t s[3] = { 0, 0, 0 };
    for (int i = 0; i < 4; i++) if (g->light_on[i] && (g->light_type[i] & 1) && !(g->light_type[i] >> 8 & 3) && g->light_pos[i][0] == 0 && g->light_pos[i][1] == 0 && g->light_pos[i][2] == 0) {
        s_hlb |= 1u << i; for (int k = 0; k < 3; k++) s[k] += div255((g->light_scol[i] >> 8 * k & 255) * (ms >> 8 * k & 255)); }
    for (int k = 0; k < 3; k++) pnd.hl |= (s[k] > 255 ? 255 : s[k]) << 8 * k;
}
static int draw(int type, int count, uint32_t va, int idxfmt) {
    const GeState *ge = ge_state_ptr(); const uint32_t vt = ge->vtype; static uint32_t lvt = 0xffffffffu; static Fmt f;
    if (vt != lvt) { fmt_of(vt, &f); lvt = vt; }
    s_keepc = 0;
    if (type == 6 && (ge->depth_clip || ge->lighting_enable || (vt >> 9 & 3) || (count & 1))) return 0;
    if (idxfmt || (vt >> 18 & 7) || ge->clear || !ge->shade_gouraud || ge->ws_clip || count < (type == 6 ? 2 : 3) || count > 65535 || (va & 3 & (uint32_t)f.stride) || !sr_inrange(va) || !sr_inrange(va + (uint32_t)(count * f.stride) - 1)) return 0;
    int nl = 0; if (ge->lighting_enable) for (int i = 0; i < 4; i++) nl += ge->light_on[i] != 0;
    const int tmm = (int)(ge->tex_map_mode & 3), tsrc = (int)(ge->tex_map_mode >> 8 & 3); if (tmm && (!f.nw || tmm == 3 || (tmm == 1 && (tsrc != 2 || ge->lighting_enable)))) return 0;
    if (f.nw) { if (f.w == 3 || f.pos < 2 || f.nrm != 1 || f.nw > 4 || type != 3 || (f.col && f.col != 7) || ge->proj[3] != 0 || ge->proj[7] != 0 || ge->proj[15] != 0 || fabsf(ge->proj[11]) != 1.0f) return 0; }
    else if (nl) { if (f.nrm) return 0; for (int i = 0; i < 4; i++) if (ge->light_on[i] && ge->light_type[i] >> 8 & 3) return 0; }
    if (ge->fog_enable && (!isfinite(ge->fog_end) || !isfinite(ge->fog_slope))) return 0;
    const uint8_t *p = SR_HOST(va); const int st = f.stride;
    Draw d; v4 P[4], V[4], W[4], VW[4], M[4]; memcpy(P, ge->proj, 64); m43(ge->view, V); m43(ge->world, W); mul44(V, W, VW); mul44(P, VW, M);
    d.xs = f24(ge->viewport_raw[0]); d.ys = f24(ge->viewport_raw[1]); d.zs = f24(ge->viewport_raw[2]); d.xc = f24(ge->viewport_raw[3]); d.yc = f24(ge->viewport_raw[4]); d.zc = f24(ge->viewport_raw[5]);
    d.ox = (float)(ge->offsetx & 0xFFFF) / 16.0f; d.oy = (float)(ge->offsety & 0xFFFF) / 16.0f; d.dc = ge->depth_clip != 0; d.cull = ge->cull_enable != 0; const int fl0 = d.cull && (ge->cull & 1) == 0;
    d.sx1 = (float)ge->scis_x1; d.sx2 = (float)ge->scis_x2 + 1; d.sy1 = (float)ge->scis_y1; d.sy2 = (float)ge->scis_y2 + 1;
    d.su = ge->tex_scale_u * (float)ge->tex_w; d.ou = ge->tex_off_u * (float)ge->tex_w; d.sv = ge->tex_scale_v * (float)ge->tex_h; d.ov = ge->tex_off_v * (float)ge->tex_h;
    d.fog = ge->fog_enable != 0; float q = 1.0f / 32768.0f; Mesh *m = NULL;
    if ((type == 3 && count > 24 && f.pos >= 2 && ge->lighting_enable && f.col == 7) || f.nw) m = mesh_get(va, vt, count, &f, p);
    if (f.nw && !m) return 0;
    if (!m || f.pos == 3) q = 1.0f;
    for (int c = 0; c < 3; c++) d.m[c] = M[c] * S1(q);
    d.m[3] = M[3];
    if (f.nw) { d.fr[2] = ge->proj[11] * ge->fog_slope; d.fr[3] = ge->fog_end * ge->fog_slope; }
    else { for (int c = 0; c < 3; c++) d.fr[c] = VW[c][2] * q * ge->fog_slope; d.fr[3] = (VW[3][2] + ge->fog_end) * ge->fog_slope; }
    const uint32_t mat = (ge->material_set ? ge->material & 0xffffff : 0xffffff) | (uint32_t)(ge->material_alpha_set ? ge->material_alpha & 255 : 255) << 24;
    S.vin += (unsigned long)count;
    if (m) { S.cdraws++;
        if (!f.nw) {   /* the whole box on one side of the screen, or behind the near plane? */
            const float L = d.xc - d.ox - d.sx1, R = d.xc - d.ox - d.sx2, T = d.yc - d.oy - d.sy1, B = d.yc - d.oy - d.sy2; i4 al = { -1, -1, -1, -1 }, ar = al, at = al, ab = al, an = al;
            const v4 X = { m->lo[0], m->hi[0], m->lo[0], m->hi[0] }, Y = { m->lo[1], m->lo[1], m->hi[1], m->hi[1] }, Z0 = S1(0);
            for (int i = 0; i < 2; i++) { const v4 Z = S1((float)(i ? m->hi[2] : m->lo[2]));
#define BR(r) (X * LN(d.m[0], r) + Y * LN(d.m[1], r) + Z * LN(d.m[2], r) + LN(d.m[3], r))
                const v4 w = BR(3), x = BR(0) * S1(d.xs), y = BR(1) * S1(d.ys); al &= x + S1(L) * w < Z0; ar &= x + S1(R) * w > Z0; at &= y + S1(T) * w < Z0; ab &= y + S1(B) * w > Z0; an &= BR(2) + w < Z0; }
            int32_t q[4][4]; memcpy(q[0], &al, 16); memcpy(q[1], &ar, 16); memcpy(q[2], &at, 16); memcpy(q[3], &ab, 16); int32_t nq[4]; memcpy(nq, &an, 16); int out = nq[0] & nq[1] & nq[2] & nq[3];
            for (int i = 0; i < 4; i++) out |= q[i][0] & q[i][1] & q[i][2] & q[i][3];
            if (out) { S.boxout++; return 1; } }
        S.vuniq += (unsigned long)m->nu; }
    if (f.nw) { Skin k; v4 B[4], WB[4], MB[4]; v4 M0[4] = { M[0], M[1], M[2], S1(0) }, W0[4] = { W[0], W[1], W[2], S1(0) }; k.nw = f.nw; k.t = M[3]; k.tw = W[3]; const float rn = ge->reverse_normal ? -1.0f : 1.0f;
        for (int b = 0; b < f.nw; b++) { m43(ge->bone + 12 * b, B); mul44(M0, B, MB); mul44(W0, B, WB); for (int c = 0; c < 3; c++) { k.b[b][c] = MB[c] * S1(q); k.w[b][c] = WB[c] * S1(q); k.n[b][c] = (tmm == 1 ? B[c] : WB[c]) * S1(rn / 128.0f); } k.b[b][3] = MB[3]; k.w[b][3] = WB[3]; }
        const uint32_t mu = ge->mat_update, ma = mu & 1 ? f.col ? 0xffffff : mat : ge->material, md = mu & 2 ? f.col ? 0xffffff : mat : ge->mat_diffuse, ms = mu & 4 ? f.col ? 0xffffff : mat : ge->mat_specular; k.mu = f.col ? (int)(mu & 7) : 0; k.vcol = f.col != 0; k.lit = ge->lighting_enable != 0; k.nl = 0; k.point = 0; k.coef = ge->spec_coef; k.ipow = k.coef > 0 && k.coef <= 128 && k.coef == (float)(int)k.coef ? (int)k.coef : 0;
        k.alpha = k.mu & 1 ? (uint32_t)ge->amb_alpha & 255 : div255((mu & 1 ? mat >> 24 : (uint32_t)(ge->material_alpha_set ? ge->material_alpha : 255)) * (uint32_t)ge->amb_alpha);
#define C1(a) ((v4){ cf(a, 0), cf(a, 1), cf(a, 2), 0 })
#define C3(a, b) ((v4){ cf(a, 0) * cf(b, 0), cf(a, 1) * cf(b, 1), cf(a, 2) * cf(b, 2), 0 })
        k.emi = C1(ge->mat_emissive) + C1(pnd.hl); k.amb = C1(ge->amb_color); k.ma = C1(ma); k.md = C1(md);
        for (int i = 0; i < 4; i++) if (ge->light_on[i]) { const int n = k.nl++; k.l[n].comp = (int)(ge->light_type[i] & 3); k.l[n].type = (int)(ge->light_type[i] >> 8 & 3); v4 D = { ge->light_pos[i][0], ge->light_pos[i][1], ge->light_pos[i][2], 0 };
            if (k.l[n].type) k.point = 1; else { const float dd = dot3(D, D); if (dd > 0) D = D * S1(1.0f / sqrtf(dd)); }
            k.l[n].pos = D; k.l[n].amb = C1(ge->light_acol[i]); k.l[n].dif = C1(ge->light_dcol[i]); k.l[n].spec = C3(ge->light_scol[i], ms); k.l[n].hs = dot3(k.l[n].spec, k.l[n].spec) > 0 && !(s_hlb >> i & 1);
            for (int j = 0; j < 3; j++) k.l[n].att[j] = ge->light_att[i][j]; }
        k.tg = tmm; if (tmm == 1) for (int c = 0; c < 4; c++) k.tm[c] = (v4){ ge->tgen[c * 3], ge->tgen[c * 3 + 1], ge->tgen[c * 3 + 2], 0 };
        else if (tmm == 2) { v4 l[2]; for (int i = 0; i < 2; i++) { const int n = (int)(ge->tex_shade_ls >> (i * 8) & 3); l[i] = (v4){ ge->light_pos[n][0], ge->light_pos[n][1], ge->light_pos[n][2], 0 }; const float q2 = dot3(l[i], l[i]); if (q2 > 0) l[i] = l[i] * S1(0.5f / sqrtf(q2)); }
            for (int c = 0; c < 3; c++) k.tm[c] = (v4){ l[0][c], l[1][c], 0, 0 }; k.tm[3] = (v4){ 0.5f, 0.5f, 1, 0 }; }
        if (tmm) { d.su = (float)ge->tex_w; d.sv = (float)ge->tex_h; d.ou = d.ov = 0; }
        if (!k.lit) { k.nl = 0; k.point = 0; k.mu = 0; k.alpha = mat; }
        { const Fin F = { &d, m, &k }; s_cs.m = m; s_cs.k = &k; s_cs.n = m->nu; pos_skin(&d, &k, m->sk, m->nu); mesh_tris(&F, fl0, va, st); return 1; }
    } else {
        d.colmode = f.col ? 0 : 1; d.cc = mat;
        if (nl) {     /* one normal for all of it, (0,0,1) turned by the world matrix: the light is a factor and a sum */
            const float rn = ge->reverse_normal ? -1.0f : 1.0f; v4 N = W[2] * S1(rn); N[3] = 0; { const float n2 = dot3(N, N); if (n2 > 0) N = N * S1(1.0f / sqrtf(n2)); }
            v4 A = C1(ge->amb_color), D = S1(0), H = S1(0); const uint32_t mu = ge->mat_update;
            for (int i = 0; i < 4; i++) if (ge->light_on[i]) { v4 L = { ge->light_pos[i][0], ge->light_pos[i][1], ge->light_pos[i][2], 0 }; const float l2 = dot3(L, L); if (l2 > 0) L = L * S1(1.0f / sqrtf(l2));
                const int comp = (int)(ge->light_type[i] & 3); const float n0 = dot3(N, L); float nd = n0 > 0 ? n0 : 0; if (comp == 2 && ge->spec_coef > 0) nd = powf(nd, ge->spec_coef);
                A += C1(ge->light_acol[i]); D += C1(ge->light_dcol[i]) * S1(nd);
                if ((comp & 1) && n0 >= 0 && !(s_hlb >> i & 1)) { float sp = 1; if (ge->spec_coef > 0) { v4 Hv = L; Hv[2] += 1; const float h2 = dot3(Hv, Hv); const float nh = h2 > 0 ? dot3(N, Hv) / sqrtf(h2) : N[2]; sp = nh > 0 ? powf(nh, ge->spec_coef) : 0; } H += C1(ge->light_scol[i]) * S1(sp); } }
            const uint32_t vm = f.col ? mu & 7 : 0, ma = mu & 1 ? mat : ge->material, md = mu & 2 ? mat : ge->mat_diffuse, ms = mu & 4 ? mat : ge->mat_specular;
            v4 ka = S1(0), ea = C1(ge->mat_emissive);
            if (ge->light_mode && !(vm & 4)) { const v4 h = C1(pnd.hl) + H * C1(ms); pnd.hl = 0; for (int k = 0; k < 3; k++) { const float x = h[k] * 255.0f + 0.5f; pnd.hl |= (uint32_t)(x > 255 ? 255 : x) << 8 * k; } H = S1(0); }     /* all of the highlight is constant here */
            ea += C1(pnd.hl); if (vm & 1) ka += A; else ea += A * C1(ma); if (vm & 2) ka += D; else ea += D * C1(md); if (vm & 4) ka += H; else ea += H * C1(ms);
            const uint32_t al = (uint32_t)ge->amb_alpha & 255; if (vm & 1) ka[3] = (float)al / 255.0f; else { ka[3] = 0; ea[3] = (float)div255((mu & 1 ? mat >> 24 : (uint32_t)(ge->material_alpha_set ? ge->material_alpha : 255)) * al) / 255.0f; }
            if (!vm) { uint32_t r = 0; for (int k = 0; k < 4; k++) { const float x = ea[k] * 255.0f + 0.5f; r |= (uint32_t)(x > 255 ? 255 : x) << 8 * k; } d.colmode = 1; d.cc = r; }
            else if (ka[0] <= 1.0f && ka[1] <= 1.0f && ka[2] <= 1.0f) { int one = 1, zero = 1; for (int k = 0; k < 4; k++) { const float x = ea[k] * 255.0f + 0.5f; d.ca[k] = (uint8_t)(ka[k] * 255.0f + 0.5f); d.ce[k] = (uint8_t)(x > 255 ? 255 : x); one &= d.ca[k] == 255; zero &= d.ce[k] == 0; } d.colmode = zero ? one ? 0 : 2 : 3; }
            else { d.colmode = 4; d.ka = ka; d.ea = ea * S1(255.0f) + S1(0.5f); } }
        else if (ge->lighting_enable) { const uint32_t e = ge->mat_emissive, am = (ge->amb_color & 0xffffff) | (uint32_t)ge->amb_alpha << 24;
            if (f.col && (ge->mat_update & 1)) { memcpy(d.ca, &am, 4); const uint32_t e3 = e & 0xffffff; memcpy(d.ce, &e3, 4); d.colmode = am == 0xffffffffu && !e3 ? 0 : e3 ? 3 : 2; }
            else { const uint32_t ma = ge->mat_update & 1 ? mat : (ge->material & 0xffffff) | (mat & 0xff000000u); uint32_t r = 0; for (int k = 0; k < 4; k++) { uint32_t t = div255((ma >> 8 * k & 255) * (am >> 8 * k & 255)) + (k < 3 ? e >> 8 * k & 255 : 0); r |= (t > 255 ? 255 : t) << 8 * k; } d.colmode = 1; d.cc = r; } }
        if (m) { const Fin F = { &d, m, NULL }; s_cs.m = m; s_cs.k = NULL; s_cs.n = m->nu; pos_mesh(&d, m, m->nu); mesh_tris(&F, fl0, va, st); return 1; }
        else { S.vuniq += (unsigned long)count;
            /* the positions by the same code as the stored meshes': the game lays layers (glowing runes, their mask) exactly on each other and
             * tests depth for equal, so a corner has to come out the same to the last bit whichever way its draw takes */
            const int same_pos = type != 6; if (same_pos) { static Mesh t; t.fp = s_pf; s_cs.m = &t; s_cs.k = NULL; s_cs.n = count; for (int i = 0; i < count; i += 4) for (int l = 0; l < 4; l++) { const uint8_t *r = p + (i + l < count ? i + l : count - 1) * st + f.poso; PosF *o = &s_pf[i >> 2];
                    if (f.pos == 2) { int16_t c[3]; memcpy(c, r, 6); o->x[l] = c[0] * (1.0f / 32768.0f); o->y[l] = c[1] * (1.0f / 32768.0f); o->z[l] = c[2] * (1.0f / 32768.0f); }
                    else if (f.pos == 1) { o->x[l] = (int8_t)r[0] * (1.0f / 128.0f); o->y[l] = (int8_t)r[1] * (1.0f / 128.0f); o->z[l] = (int8_t)r[2] * (1.0f / 128.0f); }
                    else { memcpy(&o->x[l], r, 4); memcpy(&o->y[l], r + 4, 4); memcpy(&o->z[l], r + 8, 4); } }
                pos_mesh(&d, &t, count);
                for (int i = 0; i < count; i += 4) { AttB a; const PosF *o = &s_pf[i >> 2]; for (int l = 0; l < 4; l++) { const uint8_t *r = p + (i + l < count ? i + l : count - 1) * st; rd_uv(r, &f, &a.u[l], &a.v[l]); a.c[l] = f.col ? rd_col(r, &f) : 0; }
                    v4 fog = S1(1); if (d.fog) fog = min4(max4(*(const v4u *)o->x * S1(d.fr[0]) + *(const v4u *)o->y * S1(d.fr[1]) + *(const v4u *)o->z * S1(d.fr[2]) + S1(d.fr[3]), S1(0)), S1(1));
                    out4(i, 1, *(v4u *)a.u * S1(d.su) + S1(d.ou), *(v4u *)a.v * S1(d.sv) + S1(d.ov), fog, colour4(&d, a.c)); } }
            else for (int i = 0; i < count; i += 4) { float X[4], Y[4], Z[4]; AttB a;
                for (int l = 0; l < 4; l++) { const uint8_t *r = p + (i + l < count ? i + l : count - 1) * st; rd_uv(r, &f, &a.u[l], &a.v[l]); a.c[l] = f.col ? rd_col(r, &f) : 0; r += f.poso;
                    if (f.pos == 2) { int16_t c[3]; memcpy(c, r, 6); X[l] = c[0] * (1.0f / 32768.0f); Y[l] = c[1] * (1.0f / 32768.0f); Z[l] = c[2] * (1.0f / 32768.0f); }
                    else if (f.pos == 1) { X[l] = (int8_t)r[0] * (1.0f / 128.0f); Y[l] = (int8_t)r[1] * (1.0f / 128.0f); Z[l] = (int8_t)r[2] * (1.0f / 128.0f); }
                    else { memcpy(&X[l], r, 4); memcpy(&Y[l], r + 4, 4); memcpy(&Z[l], r + 8, 4); } }
                xf4(&d, *(v4u *)X, *(v4u *)Y, *(v4u *)Z, a.u, a.v, a.c, s_o + i, s_f + i); } }
    }
    if (type == 6) { for (int i = 0; i < count; i += 2) { if ((s_f[i] | s_f[i + 1]) & (F_NEAR | F_OOR | F_ZP | F_ZN)) continue; S.acc += 2; if (s_f[i] & s_f[i + 1] & F_OUT) { if (!s_cmp && !s_soft) continue; } emit_sprite(&s_o[i], &s_o[i + 1]); } }
    else if (type == 3) for (int i = 0; i + 2 < count; i += 3) tri(&d, (uint32_t)i, (uint32_t)i + 1, (uint32_t)i + 2, fl0, va, st, i, i + 1, i + 2);
    else if (type == 4) for (int i = 2; i < count; i++) tri(&d, (uint32_t)i - 2, (uint32_t)i - 1, (uint32_t)i, d.cull ? fl0 ^ (i & 1) : 0, va, st, i - 2, i - 1, i);
    else for (int i = 2; i < count; i++) tri(&d, 0, (uint32_t)i - 1, (uint32_t)i, fl0, va, st, 0, i - 1, i);
    return 1;
}
static struct { unsigned long draws, tris, miss, extra; float xy, z, uv, fog; int col; unsigned long bx, buv, bcol, bz; } K;
void gefast_cmp_begin(void) { s_ncap = 0; }
int gefast_cmp_on(void) { return s_cmp; }
/* comparison (YS7_GECMP=1): fast triangles are captured first, then ge.c runs the old path through gefast_legacy_out and calls this */
static FVtx (*s_fastc)[3]; static int s_nf;
void gefast_cmp_mid(void) { memcpy(s_fastc, s_cap, sizeof(FVtx) * 3 * (size_t)s_ncap); s_nf = s_ncap; s_ncap = 0; }
static float area(const FVtx *t) { return fabsf((t[1].x - t[0].x) * (t[2].y - t[0].y) - (t[2].x - t[0].x) * (t[1].y - t[0].y)); }
static int same(const FVtx *a, const FVtx *b) { for (int k = 0; k < 3; k++) if (fabsf(a[k].x - b[k].x) > 0.25f + fabsf(b[k].x) * 1e-3f || fabsf(a[k].y - b[k].y) > 0.25f + fabsf(b[k].y) * 1e-3f) return 0; return 1; }
void gefast_cmp_end(uint32_t vt) { int i = 0, j = 0; K.draws++;
    while (i < s_nf || j < s_ncap) { if (i < s_nf && j < s_ncap && same(s_fastc[i], s_cap[j])) { K.tris++;
            for (int k = 0; k < 3; k++) { const FVtx *a = &s_fastc[i][k], *b = &s_cap[j][k]; const float dx = fmaxf(fabsf(a->x - b->x), fabsf(a->y - b->y)); if (dx > K.xy) K.xy = dx; if (dx > 1.0f / 16) K.bx++;
                const float dz = fabsf(a->z - b->z); if (dz > K.z) K.z = dz; if (dz > 1) K.bz++; const float du = fmaxf(fabsf(a->u - b->u), fabsf(a->v - b->v)); if (du > K.uv) K.uv = du; if (du > 1.0f / 16) K.buv++;
                const float df = fabsf(a->fog - b->fog); if (df > K.fog) K.fog = df;
                for (int c = 0; c < 32; c += 8) { const int dc = abs((int)(a->rgba >> c & 255) - (int)(b->rgba >> c & 255)); if (dc > K.col) K.col = dc; if (dc > 1 && K.bcol++ < 6) fprintf(stderr, "GECMP colour vt %06x new %08x old %08x\n", vt, a->rgba, b->rgba); } }
            i++; j++; continue; }
        const int fa = i < s_nf ? (j + 1 < s_ncap && same(s_fastc[i], s_cap[j + 1])) : 1, af = j < s_ncap ? (i + 1 < s_nf && same(s_fastc[i + 1], s_cap[j])) : 1;   /* one side dropped it */
        if (fa || !af) { if (j < s_ncap) { if (area(s_cap[j]) > 0.05f) { K.miss++; if (K.miss < 12) fprintf(stderr, "GECMP old only: vt %06x (%.2f,%.2f)(%.2f,%.2f)(%.2f,%.2f) area %.3f\n", vt, s_cap[j][0].x, s_cap[j][0].y, s_cap[j][1].x, s_cap[j][1].y, s_cap[j][2].x, s_cap[j][2].y, area(s_cap[j])); } j++; } if (fa && af) continue; }
        if (af && !(fa && j < s_ncap)) { if (i < s_nf) { if (area(s_fastc[i]) > 0.05f) { K.extra++; if (K.extra < 12) fprintf(stderr, "GECMP new only: vt %06x (%.2f,%.2f)(%.2f,%.2f)(%.2f,%.2f) area %.3f\n", vt, s_fastc[i][0].x, s_fastc[i][0].y, s_fastc[i][1].x, s_fastc[i][1].y, s_fastc[i][2].x, s_fastc[i][2].y, area(s_fastc[i])); } i++; } } }
}
void gefast_cmp_report(void) { if (K.draws) fprintf(stderr, "GECMP draws %lu, triangles matched %lu, only old %lu, only new %lu | worst: xy %.4f px, z %.2f, uv %.4f texel, fog %.5f, colour %d | corners off by more than 1/16 px %lu, z>1 %lu, uv>1/16 %lu, colour>1 %lu\n",
    K.draws, K.tris, K.miss, K.extra, K.xy, K.z, K.uv, K.fog, K.col, K.bx, K.bz, K.buv, K.bcol); }
/* YS7_GEWHY=<vblank>: from there on, which kinds of draws go to the old code */
static unsigned s_why; static struct { uint32_t vt; int ty, lit, spec, n, bright, tmm, cl, sh; unsigned long d, v; } s_w[128]; static int s_wn;
static void why(int type, int count, int idxfmt) { extern uint64_t sched_vblank_count(void); if (sched_vblank_count() < s_why) return; const GeState *g = ge_state_ptr(); (void)idxfmt;
    int br = 0, nl = 0; if (g->lighting_enable) for (int i = 0; i < 4; i++) if (g->light_on[i]) { nl++; const uint32_t ms = g->mat_update & 4 ? g->material : g->mat_specular; const float *q = g->light_pos[i];
        if ((g->light_type[i] & 1) && (g->light_scol[i] & 0xffffff) && (ms & 0xffffff)) br |= (q[0] == 0 && q[1] == 0 && q[2] == 0 ? 1 : 2) << 2 * i; }
    const int tm = (int)(g->tex_map_mode & 3) | (g->tex_enable ? 0 : 8), cl = g->clear, sh = g->shade_gouraud;
    int i = 0; while (i < s_wn && !(s_w[i].vt == g->vtype && s_w[i].ty == type && s_w[i].lit == g->lighting_enable && s_w[i].spec == g->light_mode && s_w[i].n == nl && s_w[i].bright == br && s_w[i].tmm == tm && s_w[i].cl == cl && s_w[i].sh == sh)) i++;
    if (i == 128) return; if (i == s_wn) { s_wn++; s_w[i].vt = g->vtype; s_w[i].ty = type; s_w[i].lit = g->lighting_enable; s_w[i].spec = g->light_mode; s_w[i].n = nl; s_w[i].bright = br; s_w[i].tmm = tm; s_w[i].cl = cl; s_w[i].sh = sh; }
    s_w[i].d++; s_w[i].v += (unsigned)count; }
static void why_report(void) { for (int i = 0; i < s_wn; i++) fprintf(stderr, "GEWHY %8lu draws %9lu vertices: vt %06x type %d clear %d gouraud %d | lit %d separate %d lights %d highlights %x texture %x\n", s_w[i].d, s_w[i].v, s_w[i].vt, s_w[i].ty, s_w[i].cl, s_w[i].sh, s_w[i].lit, s_w[i].spec, s_w[i].n, s_w[i].bright, s_w[i].tmm); }
/* at the program's start (ys7_fast_init), not at the first draw that comes here: until then ge.c's own rectangles would be dropped, and the logo film is made of those */
void gefast_init(void) { { const char *w = getenv("YS7_GEWHY"); s_why = w ? (unsigned)atoi(w) : 0; } const char *e = getenv("YS7_FASTGE"); g_gefast = e ? atoi(e) : 1; s_soft = getenv("YS7_SOFT") != NULL; s_cmp = getenv("YS7_GECMP") != NULL; s_stat = 1;
        if (s_cmp) { s_cap = malloc(sizeof(FVtx) * 3 * CMPN); s_fastc = malloc(sizeof(FVtx) * 3 * CMPN); } }
int ge_fast_draw(int type, int count, uint32_t va, uint32_t ia, int idxfmt) { (void)ia;
    if (g_gefast && !type && count == 1) return 1;       /* Ys Seven sends a single point before each character part: nothing to see */
    if (!g_gefast || type < 3 || type > 6) { if (g_gefast) highlight(ge_state_ptr()); if (s_why) why(type, count, idxfmt); return 0; }
    s_pc++; highlight(ge_state_ptr());
    S.draws++; const unsigned long a0 = S.acc; if (draw(type, count, va, idxfmt)) { ys7_tris += S.acc - a0; return 1; }
    S.legacy++; if (s_why) why(type, count, idxfmt); return 0;
}
