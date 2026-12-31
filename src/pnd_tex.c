/* pnd_tex.c - see pnd_tex.h */
#include "recomp.h"
#include "pnd_tex.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define TX_NEON 1
#endif
#define TX_FLIGHT 4u            /* frames after its last use before memory is written again */
#define TX_ENT 4096u
#define TX_BKT 4096u
#define TX_SEG 16u
#define TX_MINB 12u             /* smallest block 4 KB */
#define TX_MAXB 22u             /* largest 4 MB: 1024 x 1024 x 4 */
#define TX_LVLS (TX_MAXB - TX_MINB + 1)

const uint8_t *ge_thread_texture(uint32_t addr, uint32_t n);      /* gethread.c: there, or the copy made for this picture */
void ge_thread_film(void), ge_thread_live(uint32_t addr);      /* gethread.c: the game writes to this texture while it runs */
int pndtex_sum_on; uint64_t pndtex_sum;        /* YS7_TEXSUM=1: a checksum a picture of all texture memory as the drawing finds it; =<vblank>: and 600 single ones from there on */
int pndtex_opaque;      /* the image bound last has no hole */
PndTexStats pndtex_now, pndtex_last; PndTexOpt pndtex_opt; uint32_t pndtex_live_bytes, pndtex_live_images;

typedef struct { uint32_t addr, form, stride, ph0, ph1; } TxKey;         /* form: fmt, swizzle, log2 sizes, palette format */
typedef struct {
    TxKey k; uint32_t next;                     /* chain; entries are 1..TX_ENT-1, 0 is none */
    uint32_t core, last, seen, src, w1;         /* core address, frame of last use, frame of last check, source bytes, size and format */
    uint8_t cls, low, dirty, turn, used, opq; uint32_t film;     /* film: the number of the picture in it, 0 for other textures */
    uint32_t seg[TX_SEG], smp[TX_SEG];          /* a hash of each part, and a word from inside it */
} TxEnt;
static TxEnt s_e[TX_ENT]; static uint32_t s_b[TX_BKT], s_free_e, s_hi = 1;
static uint32_t s_base, s_units, s_fr = TX_FLIGHT, s_white; static void *(*s_map)(uint32_t);
static struct { uint32_t fbp, stride, end, last; } s_tg[16];
static uint32_t s_lut[256]; static const uint32_t *s_pal; static uint32_t s_pgen, s_pform = ~0u, s_ph0, s_ph1;

static uint32_t tx_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)t.tv_sec * 1000000u + (uint32_t)(t.tv_nsec / 1000); }

/* ---- the core's memory: buddy blocks of 4 KB to 4 MB ---- */
static int32_t *s_nx, *s_pv; static uint8_t *s_st; static int32_t s_fl[TX_LVLS];      /* s_st: 1 + class where a free block starts */
static void bd_put(uint32_t u, uint32_t c) { s_st[u] = (uint8_t)(1 + c); s_pv[u] = -1; s_nx[u] = s_fl[c]; if (s_fl[c] >= 0) s_pv[s_fl[c]] = (int32_t)u; s_fl[c] = (int32_t)u; }
static void bd_out(uint32_t u, uint32_t c) { if (s_pv[u] >= 0) s_nx[s_pv[u]] = s_nx[u]; else s_fl[c] = s_nx[u]; if (s_nx[u] >= 0) s_pv[s_nx[u]] = s_pv[u]; s_st[u] = 0; }
static int32_t bd_get(uint32_t c) { uint32_t k = c; while (k < TX_LVLS && s_fl[k] < 0) k++; if (k >= TX_LVLS) return -1;
    const uint32_t u = (uint32_t)s_fl[k]; bd_out(u, k); while (k > c) { k--; bd_put(u + (1u << k), k); } return (int32_t)u; }
static void bd_free(uint32_t u, uint32_t c) { while (c + 1 < TX_LVLS) { const uint32_t b = u ^ 1u << c; if (b + (1u << c) > s_units || s_st[b] != 1 + c) break; bd_out(b, c); u &= ~(1u << c); c++; } bd_put(u, c); }

/* blocks given up while frames that use them may still be on their way */
static struct { uint32_t u, last; uint8_t c; } s_rt[TX_ENT * 2]; static uint32_t s_rn;
static void tx_drop(uint32_t core, uint32_t c, uint32_t last) { const uint32_t u = (core - s_base) >> TX_MINB; pndtex_live_bytes -= 1u << (c + TX_MINB); pndtex_live_images--;
    if (s_fr - last >= TX_FLIGHT) { bd_free(u, c); return; }
    if (s_rn < TX_ENT * 2) { s_rt[s_rn].u = u; s_rt[s_rn].last = last; s_rt[s_rn++].c = (uint8_t)c; } }     /* full: the block is lost, never reused early */
static void tx_reap(void) { for (uint32_t i = 0; i < s_rn;) if (s_fr - s_rt[i].last >= TX_FLIGHT) { bd_free(s_rt[i].u, s_rt[i].c); s_rt[i] = s_rt[--s_rn]; } else i++; }

static uint32_t tx_bucket(const TxKey *k) { uint32_t h = (k->addr >> 4) * 0x9E3779B1u ^ k->form * 0x85EBCA6Bu ^ k->ph0; return (h ^ h >> 15) & (TX_BKT - 1); }
static void tx_forget(uint32_t i) { TxEnt *e = &s_e[i]; uint32_t *p = &s_b[tx_bucket(&e->k)]; while (*p != i) p = &s_e[*p].next; *p = e->next;
    if (e->core) tx_drop(e->core, e->cls, e->last); e->used = 0; e->core = 0; e->next = s_free_e; s_free_e = i; }
/* drop the texture unused for longest; 0: all are in flight */
static int tx_evict(void) { uint32_t b = 0, age = TX_FLIGHT - 1; for (uint32_t i = 1; i < s_hi; i++) if (s_e[i].used && s_fr - s_e[i].last > age) age = s_fr - s_e[i].last, b = i;
    if (!b) return 0; tx_forget(b); pndtex_now.evicted++; return 1; }
static uint32_t tx_alloc(uint32_t bytes, uint8_t *cls) { uint32_t c = 0; while ((1u << (c + TX_MINB)) < bytes) c++; int32_t u; if (c >= TX_LVLS) return 0;
    while ((u = bd_get(c)) < 0) if (!tx_evict()) return 0;
    *cls = (uint8_t)c; pndtex_live_bytes += 1u << (c + TX_MINB); pndtex_live_images++; return s_base + ((uint32_t)u << TX_MINB); }

/* ---- content hashes: 8 lanes of 32 bits ---- */
static uint32_t tx_hash(const uint8_t *p, uint32_t n) {
    uint32_t h[8] = { 0x9E3779B1u, 0x85EBCA77u, 0xC2B2AE3Du, 0x27D4EB2Fu, 0x165667B1u, 0x2545F491u, 0x5851F42Du, 0x14057B7Eu }, i = 0;
#ifdef TX_NEON
    uint32x4_t a = vld1q_u32(h), b = vld1q_u32(h + 4); const uint32x4_t k = vdupq_n_u32(0x9E3779B1u);
    for (; i + 32 <= n; i += 32) { __builtin_prefetch(p + i + 192);
        a = vmulq_u32(veorq_u32(a, vreinterpretq_u32_u8(vld1q_u8(p + i))), k); b = vmulq_u32(veorq_u32(b, vreinterpretq_u32_u8(vld1q_u8(p + i + 16))), k);
        a = veorq_u32(a, vshrq_n_u32(a, 15)); b = veorq_u32(b, vshrq_n_u32(b, 15)); }
    vst1q_u32(h, a); vst1q_u32(h + 4, b);
#else
    for (; i + 32 <= n; i += 32) { uint32_t w[8]; memcpy(w, p + i, 32); for (int j = 0; j < 8; j++) { h[j] = (h[j] ^ w[j]) * 0x9E3779B1u; h[j] ^= h[j] >> 15; } }
#endif
    for (; i < n; i++) { uint32_t *q = &h[i >> 2 & 7]; *q = (*q ^ p[i]) * 0x9E3779B1u; *q ^= *q >> 15; }
    uint32_t r = n; for (int j = 0; j < 8; j++) { r = (r ^ h[j]) * 0xC2B2AE35u; r = r << 13 | r >> 19; } return r ^ r >> 16; }
/* a texture's bytes in TX_SEG parts, so that one part a frame goes through all of them */
static uint32_t tx_part(const TxEnt *e, uint32_t i, uint32_t *off) { const uint32_t s = ((e->src + TX_SEG - 1) / TX_SEG + 31) & ~31u; *off = i * s; return *off >= e->src ? 0 : e->src - *off < s ? e->src - *off : s; }
static int tx_seg_ok(const TxEnt *e, const uint8_t *p, uint32_t i) { uint32_t o; const uint32_t n = tx_part(e, i, &o); return !n || tx_hash(p + o, n) == e->seg[i]; }
static inline uint32_t tx_word(const TxEnt *e, const uint8_t *p, uint32_t i) { uint32_t w; memcpy(&w, p + ((e->src >> 4) * i + (e->src >> 9) * i & ~3u) % (e->src - 3), 4); return w; }
static void tx_seg_all(TxEnt *e, const uint8_t *p) { uint32_t o; for (uint32_t i = 0; i < TX_SEG; i++) { const uint32_t n = tx_part(e, i, &o); e->seg[i] = n ? tx_hash(p + o, n) : 0; e->smp[i] = e->src > 1024 ? tx_word(e, p, i) : 0; } }
static int tx_all_ok(const TxEnt *e, const uint8_t *p) { for (uint32_t i = 0; i < TX_SEG; i++) if (!tx_seg_ok(e, p, i)) return 0; return 1; }

/* ---- formats ---- */
static const uint8_t s_bits[8] = { 16, 16, 16, 32, 4, 8, 16, 32 };
/* PSP 16-bit words have red lowest, the core's red highest */
static inline uint16_t c565(uint32_t v) { return (uint16_t)(v << 11 | (v & 0x7E0) | v >> 11); }
static inline uint16_t c5551(uint32_t v) { return (uint16_t)((v & 31) << 11 | (v & 0x3E0) << 1 | (v >> 9 & 0x3E) | v >> 15); }
static inline uint16_t c4444(uint32_t v) { return (uint16_t)((v & 15) << 12 | (v & 0xF0) << 4 | (v >> 4 & 0xF0) | v >> 12); }
static inline uint32_t c16(uint32_t v, unsigned psm) { v &= 0xFFFF; return psm == 0 ? c565(v) : psm == 1 ? c5551(v) : c4444(v); }

/* the palette of this draw as the core's words: s_pal[index], index = the 4- or 8-bit texel, or for T16, T32 (texel >> shift) & mask */
static void tx_palette(const GeState *g, uint32_t fmt) {
    const uint32_t form = fmt << 28 ^ g->clut_fmt; if (s_pgen == g->clut_gen && s_pform == form) return;
    s_pgen = g->clut_gen; s_pform = form;
    const uint32_t cf = g->clut_fmt, sh = fmt < 6 ? cf >> 2 & 31 : 0, mask = cf >> 8 & 255, psm = cf & 3, start = (cf >> 16 & 31) << 4 & (psm == 3 ? 0xFF : 0x1FF), n = fmt == 4 ? 16 : 256;
    if (psm == 3 && !sh && !start && (mask & (n - 1)) == n - 1) s_pal = (const uint32_t *)(const void *)g->clutram;
    else { for (uint32_t i = 0; i < n; i++) { const uint32_t x = (i >> sh & mask) | start;
            if (psm == 3) memcpy(&s_lut[i], g->clutram + (x * 4 & 2047), 4); else { uint16_t r; memcpy(&r, g->clutram + (x * 2 & 2047), 2); s_lut[i] = c16(r, psm); } }
        s_pal = s_lut; }
    s_ph0 = tx_hash((const uint8_t *)s_pal, n * 4); s_ph1 = 0; for (uint32_t i = 0; i < n; i++) s_ph1 = (s_ph1 + s_pal[i]) * 0x01000193u ^ s_ph1 >> 17; }

static inline void st64(uint8_t *d, const void *s) {
#ifdef TX_NEON
    const uint8_t *q = s; const uint8x16_t a = vld1q_u8(q), b = vld1q_u8(q + 16), c = vld1q_u8(q + 32), e = vld1q_u8(q + 48); vst1q_u8(d, a); vst1q_u8(d + 16, b); vst1q_u8(d + 32, c); vst1q_u8(d + 48, e);
#else
    memcpy(d, s, 64);
#endif
}
/* Kernels: n bytes (up to 16) of each of 4 rows to whole core blocks, 4 x 4 of 32 bits or 8 x 4 of 16 */
typedef uint8_t *(*TxKern)(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm);
static uint8_t *k_t4_32(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { (void)psm; uint32_t o[16];
    for (uint32_t x = 0; x < n; x += 2, d += 64) { for (int y = 0; y < 4; y++) { const uint8_t a = r[y][x], b = r[y][x + 1]; o[y*4] = s_pal[a & 15]; o[y*4+1] = s_pal[a >> 4]; o[y*4+2] = s_pal[b & 15]; o[y*4+3] = s_pal[b >> 4]; } st64(d, o); } return d; }
static uint8_t *k_t4_16(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { (void)psm; uint16_t o[32];
    for (uint32_t x = 0; x < n; x += 4, d += 64) { for (int y = 0; y < 4; y++) for (int i = 0; i < 4; i++) { const uint8_t a = r[y][x + i]; o[y*8+i*2] = (uint16_t)s_pal[a & 15]; o[y*8+i*2+1] = (uint16_t)s_pal[a >> 4]; } st64(d, o); } return d; }
static uint8_t *k_t8_32(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { (void)psm; uint32_t o[16];
    for (uint32_t x = 0; x < n; x += 4, d += 64) { for (int y = 0; y < 4; y++) { const uint8_t *q = r[y] + x; o[y*4] = s_pal[q[0]]; o[y*4+1] = s_pal[q[1]]; o[y*4+2] = s_pal[q[2]]; o[y*4+3] = s_pal[q[3]]; } st64(d, o); } return d; }
static uint8_t *k_t8_16(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { (void)psm; uint16_t o[32];
    for (uint32_t x = 0; x < n; x += 8, d += 64) { for (int y = 0; y < 4; y++) for (int i = 0; i < 8; i++) o[y*8+i] = (uint16_t)s_pal[r[y][x + i]]; st64(d, o); } return d; }
static uint8_t *k_16(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { (void)n; uint16_t o[32];
    for (int y = 0; y < 4; y++) { uint16_t v[8]; memcpy(v, r[y], 16); for (int i = 0; i < 8; i++) o[y*8+i] = (uint16_t)c16(v[i], psm); } st64(d, o); return d + 64; }
static uint8_t *k_32(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { (void)n; (void)psm; uint8_t o[64]; for (int y = 0; y < 4; y++) memcpy(o + y * 16, r[y], 16); st64(d, o); return d + 64; }

#ifdef TX_NEON
static uint8x8x2_t s_pl[4];     /* the 16 colors, a table per byte */
static void tx_planes(void) { const uint8x16x4_t p = vld4q_u8((const uint8_t *)s_pal); for (int i = 0; i < 4; i++) { s_pl[i].val[0] = vget_low_u8(p.val[i]); s_pl[i].val[1] = vget_high_u8(p.val[i]); } }
static inline __attribute__((always_inline)) uint8x16_t tb(uint8x8x2_t t, uint8x16_t i) { return vcombine_u8(vtbl2_u8(t, vget_low_u8(i)), vtbl2_u8(t, vget_high_u8(i))); }
static uint8_t *k_t4_32n(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { if (n < 16) return k_t4_32(d, r, n, psm);
    uint16x8x4_t q; uint8_t t[64] __attribute__((aligned(16))); for (int y = 0; y < 4; y++) q.val[y] = vreinterpretq_u16_u8(vld1q_u8(r[y])); vst4q_u16((uint16_t *)(void *)t, q);
    const uint8x8x2_t a = s_pl[0], b = s_pl[1], c = s_pl[2], e = s_pl[3];
    for (int j = 0; j < 8; j++, d += 64) { const uint8x8_t v = vld1_u8(t + j * 8); const uint8x8x2_t z = vzip_u8(vand_u8(v, vdup_n_u8(15)), vshr_n_u8(v, 4)); const uint8x16_t i = vcombine_u8(z.val[0], z.val[1]);
        uint8x16x4_t o; o.val[0] = tb(a, i); o.val[1] = tb(b, i); o.val[2] = tb(c, i); o.val[3] = tb(e, i); vst4q_u8(d, o); } return d; }
static uint8_t *k_t4_16n(uint8_t *d, const uint8_t *const r[4], uint32_t n, unsigned psm) { if (n < 16) return k_t4_16(d, r, n, psm);
    uint32x4x4_t q; uint8_t t[64] __attribute__((aligned(16))); for (int y = 0; y < 4; y++) q.val[y] = vreinterpretq_u32_u8(vld1q_u8(r[y])); vst4q_u32((uint32_t *)(void *)t, q);
    const uint8x8x2_t a = s_pl[0], b = s_pl[1];
    for (int j = 0; j < 8; j++, d += 32) { const uint8x8_t v = vld1_u8(t + j * 8); const uint8x8x2_t z = vzip_u8(vand_u8(v, vdup_n_u8(15)), vshr_n_u8(v, 4)); const uint8x16_t i = vcombine_u8(z.val[0], z.val[1]);
        uint8x16x2_t o; o.val[0] = tb(a, i); o.val[1] = tb(b, i); vst2q_u8(d, o); } return d; }
#endif

/* one texel as a core word, by ge.c's own rule (texel_offset): any size, stride and format */
static uint32_t tx_texel(const uint8_t *p, const GeState *g, uint32_t st, uint32_t u, uint32_t v) {
    const uint32_t f = g->tex_fmt, bits = s_bits[f]; uint32_t o, raw = 0;
    if (!g->tex_swizzle) o = v * (st * bits >> 3) + (u * bits >> 3);
    else { const uint32_t pt = 32 / bits, tu = u / pt; o = ((v & 7) * 4 + (v >> 3) * (st * bits / 32 * 8) + (tu & 3) + (tu >> 2) * 32) * 4 + ((u % pt) * bits >> 3); }
    if (f == 4) return s_pal[u & 1 ? p[o] >> 4 : p[o] & 15];
    if (f == 5) return s_pal[p[o]];
    memcpy(&raw, p + o, bits >> 3); if (f == 3) return raw; if (f < 3) return c16(raw, f);
    return s_pal[raw >> (g->clut_fmt >> 2 & 31) & (g->clut_fmt >> 8 & 255)]; }

/* the image of size w >> k by h >> k into d; b16: 16 bits a texel */
static uint32_t tx_convert(uint8_t *d, const uint8_t *p, const GeState *g, uint32_t st, int b16, unsigned k) {
    const uint32_t w = (uint32_t)g->tex_w >> k, h = (uint32_t)g->tex_h >> k, f = g->tex_fmt, bw = b16 ? 8 : 4, W = w < bw ? bw : w, H = h < 4 ? 4 : h, pitch = st * s_bits[f] >> 3, row = w * s_bits[f] >> 3; uint8_t *const d0 = d;
    if (!k && w >= 8 && h >= 4 && f < 6 && !(pitch & 15) && (!g->tex_swizzle || pitch >= row)) {
        static const TxKern kn[6][2] = { { k_16, k_16 }, { k_16, k_16 }, { k_16, k_16 }, { k_32, k_32 },
#ifdef TX_NEON
            { k_t4_32n, k_t4_16n },
#else
            { k_t4_32, k_t4_16 },
#endif
            { k_t8_32, k_t8_16 } };
        const TxKern fn = kn[f][b16]; const uint32_t step = g->tex_swizzle ? 128 : 16;
#ifdef TX_NEON
        if (f == 4) tx_planes();
#endif
        for (uint32_t y = 0; y < h; y += 4) { const uint8_t *r[4];
            for (uint32_t j = 0; j < 4; j++) r[j] = p + (g->tex_swizzle ? (y >> 3) * pitch * 8 + (y + j & 7) * 16 : (y + j) * pitch);
            for (uint32_t x = 0; x < row; x += 16) { __builtin_prefetch(r[0] + step * 2); d = fn(d, r, row - x < 16 ? row - x : 16, f); for (int j = 0; j < 4; j++) r[j] += step; } }
        return (uint32_t)(d - d0); }
    for (uint32_t y = 0; y < H; y += 4) for (uint32_t x = 0; x < W; x += bw, d += 64) { uint32_t o[16]; uint16_t *const o2 = (uint16_t *)(void *)o;
        for (uint32_t j = 0; j < 4; j++) for (uint32_t i = 0; i < bw; i++) { const uint32_t t = tx_texel(p, g, st, (x + i & w - 1) << k, (y + j & h - 1) << k); if (b16) o2[j * 8 + i] = (uint16_t)t; else o[j * 4 + i] = t; }
        st64(d, o); }
    return (uint32_t)(d - d0); }

/* ---- smaller levels, each texel the mean of four, weighted by alpha. The game has none, and without them a surface far
 * away reads a new cache line for nearly every pixel (PINEDRA_OUT.md, "Core time"). Textures with holes that are drawn
 * unblended (fences, leaves) get none: a mean closes the holes. YS7_PNDMIP=<levels>, 0 for none. ---- */
#define TX_MIP 4
static int s_mip; static uint8_t *s_mbuf;
static uint32_t tx_lsize(uint32_t w, uint32_t h, int b16) { const uint32_t bw = b16 ? 8 : 4; return ((w + bw - 1) / bw) * ((h + 3) / 4) * 64; }
static inline uint32_t tx_un(const uint8_t *t, uint32_t bpr, uint32_t u, uint32_t v, int fm) {      /* fm: 0 8888, 1 565, 2 5551, 3 4444 */
    if (!fm) { uint32_t x; memcpy(&x, t + ((v >> 2) * bpr + (u >> 2)) * 64 + ((v & 3) * 4 + (u & 3)) * 4, 4); return x; }
    uint16_t x; memcpy(&x, t + ((v >> 2) * bpr + (u >> 3)) * 64 + ((v & 3) * 8 + (u & 7)) * 2, 2);
    if (fm == 3) return (x >> 12) * 17u | (x >> 8 & 15) * 17u << 8 | (x >> 4 & 15) * 17u << 16 | (x & 15) * 17u << 24;
    const uint32_t c = x >> 11, b = fm == 1 ? x & 31 : x >> 1 & 31, g = fm == 1 ? x >> 5 & 63 : x >> 6 & 31;
    return (c << 3 | c >> 2) | (fm == 1 ? g << 2 | g >> 4 : g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | (fm == 1 || (x & 1) ? 0xFF000000u : 0); }
static int tx_opaque(const uint8_t *t, uint32_t n, int fm) { if (fm == 1) return 1; const uint32_t *q = (const uint32_t *)(const void *)t; uint32_t a = ~0u; for (uint32_t i = 0; i < n / 4; i++) a &= q[i];
    return !fm ? a >> 24 == 255 : fm == 2 ? (a & 0x10001u) == 0x10001u : (a & 0xF000Fu) == 0xF000Fu; }
static void tx_mips(uint8_t *t, uint32_t w, uint32_t h, int fm, unsigned n, int opaque) {
    if (!fm && opaque) { for (unsigned l = 1; l <= n; l++) { const uint32_t bs = w >> 2, W = w >> 1, H = h >> 1; uint8_t *d = t + tx_lsize(w, h, 0), *o = d;
            if (W < 4 || H < 4 || ((W | H) & 3)) break;
            for (uint32_t y = 0; y < H; y += 4) for (uint32_t x = 0; x < W; x += 4, o += 64) for (int k = 0; k < 4; k++) {      /* a quarter of the block from one block */
                const uint8_t *q = t + (((y >> 1) + (uint32_t)(k >> 1)) * bs + (x >> 1) + (uint32_t)(k & 1)) * 64; uint8_t *z = o + (k >> 1) * 32 + (k & 1) * 8;
                for (int m = 0; m < 2; m++, q += 32, z += 16) {
#ifdef TX_NEON
                    const uint8x16_t a = vld1q_u8(q), b = vld1q_u8(q + 16); const uint16x8_t lo = vaddl_u8(vget_low_u8(a), vget_low_u8(b)), hi = vaddl_u8(vget_high_u8(a), vget_high_u8(b));
                    vst1_u8(z, vrshrn_n_u16(vcombine_u16(vadd_u16(vget_low_u16(lo), vget_high_u16(lo)), vadd_u16(vget_low_u16(hi), vget_high_u16(hi))), 2));
#else
                    for (int c = 0; c < 8; c++) { const int e = (c >> 2) * 8 + (c & 3); z[c] = (uint8_t)((q[e] + q[e + 4] + q[e + 16] + q[e + 20] + 2) >> 2); }
#endif
                } }
            t = d; w = W; h = H; } return; }
    for (unsigned l = 1; l <= n; l++) { const uint32_t bs = (w + (fm ? 7 : 3)) / (fm ? 8 : 4), W = w >> 1, H = h >> 1, bd = (W + (fm ? 7 : 3)) / (fm ? 8 : 4); uint8_t *d = t + tx_lsize(w, h, fm != 0);
        for (uint32_t v = 0; v < H; v++) for (uint32_t u = 0; u < W; u++) {
            const uint32_t q[4] = { tx_un(t, bs, u * 2, v * 2, fm), tx_un(t, bs, u * 2 + 1, v * 2, fm), tx_un(t, bs, u * 2, v * 2 + 1, fm), tx_un(t, bs, u * 2 + 1, v * 2 + 1, fm) }; uint32_t a[4], as = 0, o = 0;
            for (int i = 0; i < 4; i++) as += a[i] = q[i] >> 24;
            const int same = !as || (a[0] == a[1] && a[1] == a[2] && a[2] == a[3]);
            for (int c = 0; c < 24; c += 8) { uint32_t m = 0; for (int i = 0; i < 4; i++) m += (q[i] >> c & 255) * (same ? 1 : a[i]); o |= (same ? (m + 2) >> 2 : (m + as / 2) / as) << c; }
            const uint32_t am = (as + 2) >> 2; o |= am << 24;
            if (!fm) memcpy(d + ((v >> 2) * bd + (u >> 2)) * 64 + ((v & 3) * 4 + (u & 3)) * 4, &o, 4);
            else { const uint32_t R = o & 255, G = o >> 8 & 255, B = o >> 16 & 255; const uint16_t x = (uint16_t)(fm == 1 ? (R >> 3) << 11 | (G >> 2) << 5 | B >> 3 : fm == 2 ? (R >> 3) << 11 | (G >> 3) << 6 | (B >> 3) << 1 | am >> 7 : (R >> 4) << 12 | (G >> 4) << 8 | (B >> 4) << 4 | am >> 4);
                memcpy(d + ((v >> 2) * bd + (u >> 3)) * 64 + ((v & 3) * 8 + (u & 7)) * 2, &x, 2); } }
        t = d; w = W; h = H; } }

static inline uint32_t tx_log2(uint32_t n) { return n <= 1 ? 0 : 31u - (uint32_t)__builtin_clz(n); }

void pndtex_init(uint32_t core_base, uint32_t bytes, void *(*map)(uint32_t)) {
    { const char *q = getenv("YS7_PNDMIP"); s_mip = q ? atoi(q) : TX_MIP; if (s_mip < 0) s_mip = 0; if (s_mip > 6) s_mip = 6; if (s_mip && !s_mbuf && !(s_mbuf = malloc(2u << 20))) s_mip = 0; }
    { const char *q = getenv("YS7_TEXSTRICT"); pndtex_opt.strict = q ? atoi(q) : 0; }     /* check: report every image that is out of date when it is used */
    s_map = map; s_base = core_base; s_units = bytes >> TX_MINB; free(s_nx); free(s_pv); free(s_st);
    s_nx = malloc(s_units * 4); s_pv = malloc(s_units * 4); s_st = calloc(s_units, 1); if (!s_nx || !s_pv || !s_st) { fprintf(stderr, "pndtex: out of memory\n"); abort(); }
    memset(s_e, 0, sizeof s_e); memset(s_b, 0, sizeof s_b); memset(s_tg, 0, sizeof s_tg); s_free_e = 0; s_hi = 1; s_rn = 0; s_pform = ~0u; pndtex_live_bytes = pndtex_live_images = 0;
    for (uint32_t c = 0; c < TX_LVLS; c++) s_fl[c] = -1;
    for (uint32_t u = 0; u < s_units;) { uint32_t c = TX_LVLS - 1; while ((u & ((1u << c) - 1)) || u + (1u << c) > s_units) c--; bd_put(u, c); u += 1u << c; }
    uint8_t c; s_white = tx_alloc(64, &c); uint8_t o[64]; memset(o, 255, 64); if (s_white) st64(map(s_white), o); }

void pndtex_target(uint32_t fbp, uint32_t stride, uint32_t rows) {
    fbp &= 0x1FFFFF; int b = 0; for (int i = 0; i < 16; i++) { if (s_tg[i].stride == stride && s_tg[i].fbp == fbp) { b = i; if (fbp + stride * rows > s_tg[i].end) s_tg[i].end = fbp + stride * rows; s_tg[i].last = s_fr; return; } if (s_tg[i].last < s_tg[b].last) b = i; }
    s_tg[b].fbp = fbp; s_tg[b].stride = stride; s_tg[b].end = fbp + stride * rows; s_tg[b].last = s_fr; }

void pndtex_dirty(uint32_t a, uint32_t n) { a &= 0x1FFFFFFF; for (uint32_t i = 1; i < s_hi; i++) if (s_e[i].used && s_e[i].k.addr < a + n && a < s_e[i].k.addr + s_e[i].src) s_e[i].dirty = 1; }

#define TX_FILMROWS 276         /* the picture's 272 and what filtering reads below it */
static struct { const void *p; uint32_t n; } s_film[8]; static uint32_t s_filmn;
void pndtex_film(const void *h, int live) {
    ge_thread_film(); if (!live) { for (int i = 0; i < 8; i++) __atomic_store_n(&s_film[i].n, 0, __ATOMIC_RELEASE); return; }
    int k = -1; for (int i = 0; i < 8; i++) if (s_film[i].p == h) k = i; if (k < 0) for (int i = 0; i < 8 && k < 0; i++) if (!s_film[i].n) k = i; if (k < 0) k = (int)(s_filmn & 7);
    if (s_film[k].p != h) { __atomic_store_n(&s_film[k].n, 0, __ATOMIC_RELEASE); s_film[k].p = h; } if (!++s_filmn) s_filmn = 1; __atomic_store_n(&s_film[k].n, s_filmn, __ATOMIC_RELEASE); }
static uint32_t tx_film(const void *p) { for (int i = 0; i < 8; i++) { const uint32_t n = __atomic_load_n(&s_film[i].n, __ATOMIC_ACQUIRE); if (n && s_film[i].p == p) return n; } return 0; }

/* does the image still match? Once a frame: all of a small texture, one that was away, or one in video memory; else one part of 16 in
 * turn and 16 words from all over it. Images that are not swizzled are the ones the game's own code paints (dialogue text and portraits): all of it */
static int tx_check(TxEnt *e, const uint8_t *p) {
    const int full = e->dirty || e->src <= 1024 || !(e->k.form & 16) || s_fr - e->seen > 2 || (e->k.addr & 0x0F000000u) == 0x04000000u; int ok;
    pndtex_now.checks++; pndtex_now.check_bytes += full ? e->src : (e->src + TX_SEG - 1) / TX_SEG;
    if (full) ok = tx_all_ok(e, p); else { uint32_t x = 0; for (uint32_t i = 0; i < TX_SEG; i++) x |= tx_word(e, p, i) ^ e->smp[i]; ok = !x && tx_seg_ok(e, p, e->turn); } e->turn = (uint8_t)((e->turn + 1) % TX_SEG); e->seen = s_fr; e->dirty = 0; return ok; }

static int tx_bind(const GeState *g, uint32_t *addr, uint32_t *w1) {
    pndtex_opaque = 0; const uint32_t f = g->tex_fmt, a = g->tex_addr & 0x1FFFFFFF, st = g->tex_bufw ? g->tex_bufw : (uint32_t)g->tex_w;
    const uint32_t wrap = (g->tex_wrap & 1) << 16 | (g->tex_wrap >> 8 & 1) << 18 | (g->tex_filter & 1) << 20 | (g->tex_filter >> 8 & 1) << 23 | (g->tex_func >> 8 & 1 ? 0 : 1u) << 24;
    static const uint8_t fbb[4] = { 2, 2, 2, 4 }; pndtex_now.binds++;
    pndtex_target(g->fbp, g->fbw * fbb[g->fbfmt & 3], (uint32_t)(g->scis_y2 + 1));
    if (f > 7 || g->tex_w > 1024 || g->tex_h > 1024 || g->tex_w < 1 || g->tex_h < 1) { pndtex_now.unsupported++; *addr = s_white; *w1 = 2 | 2 << 4 | wrap; return 1; }
    const uint32_t pitch = st * s_bits[f] >> 3, rows = g->tex_swizzle ? (uint32_t)(g->tex_h + 7) & ~7u : (uint32_t)g->tex_h, row = (uint32_t)g->tex_w * s_bits[f] + 7 >> 3, wide = g->tex_swizzle && pitch < 16 ? 16 : pitch, src = (wide > row ? wide : row) * rows;
    const int vram = (a & 0x0F000000u) == 0x04000000u;
    if (vram) { const uint32_t v = a & 0x1FFFFF; for (int i = 0; i < 16; i++) if (s_tg[i].stride && s_tg[i].stride == pitch && v >= s_tg[i].fbp && v < s_tg[i].end) { pndtex_now.targets++; return 0; } }
    if (vram ? (a & 0xFFFFFF) + src > 0x800000 : a < 0x08000000u || a + src > 0x0C000000u) { pndtex_now.unsupported++; *addr = s_white; *w1 = 2 | 2 << 4 | wrap; return 1; }
    TxKey k = { a, f | (uint32_t)g->tex_swizzle << 4 | tx_log2((uint32_t)g->tex_w) << 5 | tx_log2((uint32_t)g->tex_h) << 9, st, 0, 0 };
    unsigned psm = f; if (f >= 4) { tx_palette(g, f); psm = g->clut_fmt & 3; k.form |= psm << 13; k.ph0 = s_ph0; k.ph1 = s_ph1; if (f > 5) k.form |= (g->clut_fmt >> 2 & 0x1FFF) << 15; }
    if (s_mip && !g->blend_enable) k.form |= 1u << 31;
    const uint8_t *p = vram ? (const uint8_t *)SR_HOST(g->tex_addr) : ge_thread_texture(a & 0x0FFFFFFF, src);
    if (pndtex_sum_on && !vram) { const uint32_t v = tx_hash(p, tx_film(p) && src > pitch * 272 ? pitch * 272 : src); pndtex_sum = (pndtex_sum ^ a ^ (uint64_t)v << 32 ^ k.ph0) * 1099511628211ull; extern uint64_t pnd_dev_vb; static int left = 600; if (pndtex_sum_on > 1 && pnd_dev_vb >= (uint64_t)pndtex_sum_on && left-- > 0) fprintf(stderr, "TEX after vb %llu %08x form %x %ux%u stride %u sum %08x palette %08x\n", (unsigned long long)pnd_dev_vb, a, k.form, (unsigned)g->tex_w, (unsigned)g->tex_h, st, v, k.ph0); }
    const uint32_t b = tx_bucket(&k); uint32_t i = s_b[b]; while (i && memcmp(&s_e[i].k, &k, sizeof k)) i = s_e[i].next;
    TxEnt *e = &s_e[i]; int need = 0; const uint32_t film = f == 3 && !g->tex_swizzle && g->tex_w >= 8 && !(st & 3) ? tx_film(p) : 0;
    if (!i) {
        if (!s_free_e && s_hi >= TX_ENT && !tx_evict()) { pndtex_now.nomem++; *addr = s_white; *w1 = 2 | 2 << 4 | wrap; return 1; }
        if (s_free_e) { i = s_free_e; s_free_e = s_e[i].next; } else i = s_hi++;
        e = &s_e[i]; memset(e, 0, sizeof *e); e->k = k; e->used = 1; e->src = src; e->next = s_b[b]; s_b[b] = i; e->last = e->seen = s_fr; need = 1;
    } else if (film || e->film) { if (film != e->film) { need = 2; pndtex_now.changed++; ge_thread_live(a); } e->seen = s_fr; e->dirty = 0;
    } else {
        if (e->seen != s_fr || e->dirty) { if (!tx_check(e, p)) { need = 2; pndtex_now.changed++; ge_thread_live(a); } }
        if (!need && e->low) need = 3;
        if (pndtex_opt.strict && need != 2 && !film && !tx_all_ok(e, p)) { if (pndtex_now.stale++ < 3) fprintf(stderr, "pndtex: stale frame %u addr %08x form %x stride %u\n", s_fr, a, k.form, st); }
    }
    if (need) {
        const int b16 = psm != 3; unsigned small = 0;
        if (pndtex_opt.budget && pndtex_now.bytes >= pndtex_opt.budget && (need != 3)) { while (small < 5 && (uint32_t)g->tex_w >> small > 16 && (uint32_t)g->tex_h >> small > 16) small++; }
        if (need != 3 || pndtex_now.bytes < pndtex_opt.budget || !pndtex_opt.budget) {
            const uint32_t t0 = tx_us(), w = (uint32_t)g->tex_w >> small, h = (uint32_t)g->tex_h >> small, sz = (w < (b16 ? 8u : 4u) ? (b16 ? 8u : 4u) : w) * (h < 4 ? 4 : h) * (b16 ? 2 : 4);
            const GeState *gc = g; static GeState gf; if (film && g->tex_h > TX_FILMROWS) { gf = *g; gf.tex_h = TX_FILMROWS; gc = &gf; } e->film = film;
            e->opq = 0; unsigned lv = 0; uint32_t msz = sz; const int fm = b16 ? psm == 0 ? 1 : psm == 1 ? 2 : 3 : 0; int buf = 0, opq = 0;
            if (s_mip && !small && !film && !(a >> 24 == 4) && w >= 8 && h >= 8 && w * h <= 512 * 512) { buf = 1; tx_convert(s_mbuf, p, g, st, b16, 0); e->opq = (uint8_t)(opq = tx_opaque(s_mbuf, sz, fm));
                if (opq || g->blend_enable) while ((int)lv < s_mip && w >> (lv + 1) >= 4 && h >> (lv + 1) >= 4) { lv++; msz += tx_lsize(w >> lv, h >> lv, b16); } }
            uint8_t cls = 0; e->last = s_fr - (e->core ? s_fr - e->last : 0); const uint32_t old = e->core, oc = e->cls, ol = e->last; e->last = s_fr;     /* not evicted by its own allocation */
            uint32_t c = tx_alloc(msz, &cls); if (!c && lv) lv = 0, msz = sz, c = tx_alloc(sz, &cls);
            if (!c) { pndtex_now.nomem++; e->last = ol; if (!old) { tx_forget(i); *addr = s_white; *w1 = 2 | 2 << 4 | wrap; return 1; } e->dirty = 1; }
            else { if (old) tx_drop(old, oc, ol);
                e->core = c; e->cls = cls; if (need != 3 && !film) tx_seg_all(e, p);
                if (buf) { if (lv) tx_mips(s_mbuf, w, h, fm, lv, opq); uint8_t *o = s_map(c); for (uint32_t x = 0; x < msz; x += 64) st64(o + x, s_mbuf + x); pndtex_now.bytes += msz; }
                else pndtex_now.bytes += tx_convert(s_map(c), p, gc, st, b16, small); pndtex_now.converts++; e->low = (uint8_t)small;
                e->w1 = tx_log2(w) | tx_log2(h) << 4 | (b16 ? psm == 0 ? 1u : psm == 1 ? 2u : 3u : 0) << 12 | lv << 8 | (lv ? 2u << 20 : 0); }
            pndtex_now.us_convert += tx_us() - t0; } }
    if (e->low) pndtex_now.standins++;
    e->last = s_fr; pndtex_opaque = e->opq; *addr = e->core; *w1 = e->w1 | wrap; return 1; }

int pndtex_bind(const GeState *g, uint32_t *addr, uint32_t *w1) {
    if (!pndtex_opt.timing) return tx_bind(g, addr, w1);
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); const int r = tx_bind(g, addr, w1); clock_gettime(CLOCK_MONOTONIC, &b);
    static uint32_t ns; ns += (uint32_t)((b.tv_sec - a.tv_sec) * 1000000000ll + b.tv_nsec - a.tv_nsec); pndtex_now.us += ns / 1000; ns %= 1000; return r; }

void pndtex_frame(void) { s_fr++; tx_reap(); pndtex_last = pndtex_now; memset(&pndtex_now, 0, sizeof pndtex_now); }
