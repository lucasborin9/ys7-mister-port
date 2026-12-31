/* pnd_out.h - PSP triangles to the Pinedra GL core's own vertex, index and command words (doc/SPEC.md 6, 7 of
 * pinedra-gpu), into plain memory: the ARM's cost of a submission without the hardware. See PINEDRA_OUT.md.
 *
 * Without YS7_PND the bytes go to plain memory; with it pnd_dev.c hands them to the core.
 *
 *   pnd_begin_frame(ge);
 *   per draw:  pnd_state(ge);  then any of
 *              pnd_strip(v, n, flip)               strip, each vertex converted once
 *              pnd_conv(&p, &v) ... pnd_tri_v(&a, &b, &c)   shared vertices: lists, fans, indexed draws
 *              pnd_tri(&a, &b, &c)                 three loose vertices (clipped fans)
 *              pnd_sprite(&p0, &p1)                PSP sprite: a screen rectangle
 *   bytes = pnd_end_frame();
 *
 * Triangles come in the order raster_tri gets them: with culling on, those with (b-a)x(c-a) > 0 (y down) stay.
 * Dropped here, because the core needs about 100 clocks for each: culled, empty, and outside the scissor.
 * A vertex is written when the first triangle that stays uses it. One user, one thread: state is static. */
#ifndef PND_OUT_H
#define PND_OUT_H
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "fvtx.h"
#include "ge_shared.h"
#include "pnd_dev.h"
extern int pndtex_opaque;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define PND_NEON 1
#endif

enum { PND_OP_NOP, PND_OP_SET_REG, PND_OP_DRAW, PND_OP_CLEAR, PND_OP_FRAME_END, PND_OP_FENCE, PND_OP_BIND_TEXTURE, PND_OP_SET_FB };
enum { PND_R_SCISSOR_MIN = 0, PND_R_SCISSOR_MAX, PND_R_CULL, PND_R_DEPTH, PND_R_STENCIL_FUNC = 6, PND_R_STENCIL_OP, PND_R_ALPHA_TEST,
       PND_R_BLEND, PND_R_BLEND_COLOR, PND_R_COLOR_MASK = 12, PND_R_FOG, PND_R_FOG_COLOR, PND_R_TEXENV0 = 16, PND_R_COMB_RGB,
       PND_R_COMB_A, PND_R_TEXENV_COLOR, PND_R_CLEAR_COLOR = 24, PND_R_CLEAR_DEPTH, PND_R_CLEAR_STENCIL, PND_R_FB_CONFIG };
#define PND_FB_ADDR(n) ((n) == 0 ? 0x30000000u : (n) == 1 ? 0x30800000u : 0x33800000u)   /* the driver's framebuffers */
/* Depth is stored turned round (0 is the PSP's 65535): the PSP draws with GEQUAL, but the core drops hidden pixels before
 * they are textured only with LESS and LEQUAL. Off with -DPND_NO_EARLYZ. */
#ifdef PND_NO_EARLYZ
#define PND_ZREV 0
#else
#define PND_ZREV 1
#endif
#define PND_GLOW_BIAS  20.0f                /* see PINEDRA_OUT.md, "The glow" */
#define PND_NSURF      8                    /* 0 the screen, 1 and 2 up to 512 x 512, 3 to 7 up to 128 x 256 */
#define PND_VTX_ADDR   0x32000000u          /* addresses in the packets only; nothing here touches them */
#define PND_TEX_ADDR   0x35000000u
#define PND_VTX_BYTES  (8u << 20)           /* the driver's vertex buffer of one frame */
#define PND_IDX_BYTES  (2u << 20)           /* its end: the indices */
#define PND_VTX_ROOM   (PND_VTX_BYTES - PND_IDX_BYTES)
#define PND_RING_N     (1u << 18)           /* words */
#define PND_CW_N       8192u
#define PND_IDX_N      16380u               /* indices of a batch at most (staged in cached memory) */

typedef struct { uint32_t w[8]; } __attribute__((aligned(16))) PndV;   /* a packed vertex; w[7]: where it is (batch << 16 | index), 0 nowhere */

struct PndSurf { uint32_t fbp, fbw, w, h, lw, lh, base, copy; int fresh, drawn, mixed, copied, view; unsigned used; };      /* view: laid out like the screen, so that the screen's depth fits */
#define PND_ZL_N 2048
#define PND_CH 192u                  /* indices of a piece of a draw with a box of its own (a multiple of 12) */
static struct PndOut {
    int ready, hw; uint32_t vaddr;          /* hw: pnd_dev.c is on; the core's address of mem */
    struct PndSurf s[PND_NSURF]; int cur, want, last, discard; unsigned clock; uint32_t scr[2];
    float vsx, vsy; int vox, voy;           /* the screen's place in the framebuffer */
    int fx, fx_ch, skip, zonly, zpend, sten; float fx_gain, fx_add, glow_bias; uint32_t zval;
    int fill, fillz, un; FVtx u0, u1;                /* a fill being collected: see pnd_fill_end */
    uint8_t *mem; uint32_t *ring; uint32_t ring_at;
    uint32_t vat, iat, vbase;               /* next vertex byte, next index byte, the batch's first vertex byte */
    uint32_t vn, in, batch, flags;          /* vertices and indices of the batch, its number (1..65535), DRAW flags */
    uint32_t cwn, bytes, max_bytes;
    int cull; int32_t x0, y0, x1, y1;       /* scissor, 1/256 pixel */
    uint32_t lod;                           /* bias of the level choice, S8.8 (textures with smaller levels) */
    float sx, sy; int ox, oy;               /* PSP pixels to the target's: x * sx + ox */
    float su, sv, ou, ov; uint32_t known;
    uint32_t hl;                            /* gefast.c: a highlight to add after the texture; the vertex colours contain it already */
    uint32_t reg[32]; uint32_t bound[9]; uint32_t tex_next;
    struct { uint32_t k0, k1, base; } tex[512];
    unsigned long tris, kept, verts, draws, states, targets, approx, full, copies, zclears, fills, segs, px;   /* px: pixels of targets and 2D rectangles; */ /* approx: PSP state the core has no equal for */
    float k0[4], k1[4];
    /* draws that wrote depth since its last clear: the core keeps no depth from one target to the next, so they are drawn again, depth alone */
    struct { uint32_t w[4], depth, atest, s0, s1, env[4], b1, b2, b4; int32_t bx[4]; uint32_t at; } zl[PND_ZL_N]; int32_t cb[4], ch[PND_IDX_N / PND_CH + 2][4];     /* cb: the box of the piece being collected, x0 y0 x1 y1 */ unsigned zn; int zlost, glowz, opaque, wasclear; int rep; unsigned repn; uint32_t rep0, rep1; int32_t bx0, by0, bx1, by1;     /* rep: such a run waits for the box of what is drawn after it, 1/256 pixel */ unsigned long zdraws, zruns;
    uint32_t cw[PND_CW_N]; uint16_t idx[PND_IDX_N + 4];
} pnd;

/* the words so far into the ring (the driver's dev_submit); packets do not cross its end */
static void pnd_submit(void) {
    uint32_t n = pnd.cwn; if (!n) return;
    if (pnd.hw) { pnd.rep = 0; pnd_dev_submit(pnd.cw, n); pnd.bytes += n * 4; pnd.cwn = 0; return; }
    if (pnd.ring_at + n > PND_RING_N) { memset(pnd.ring + pnd.ring_at, 0, (PND_RING_N - pnd.ring_at) * 4); pnd.ring_at = 0; }
    pnd.rep = 0; memcpy(pnd.ring + pnd.ring_at, pnd.cw, n * 4); pnd.ring_at += n; pnd.bytes += n * 4; pnd.cwn = 0;
}
static inline uint32_t *pnd_words(unsigned n) { if (pnd.cwn + n > PND_CW_N) pnd_submit(); uint32_t *w = pnd.cw + pnd.cwn; pnd.cwn += n; return w; }

/* the batch ends: its indices behind the others, and the DRAW packet */
static uint32_t s_scrram, s_scrid;        /* pnd_screen_moved */
static void pnd_flush(void) {
    if (pnd.in) {
        const uint32_t cnt = pnd.in, ib = (cnt * 2 + 7) & ~7u;
        if (pnd.iat + ib <= PND_VTX_BYTES) {
            while (pnd.in & 3) pnd.idx[pnd.in++] = 0;      /* padding, not in the count */
            memcpy(pnd.mem + pnd.iat, pnd.idx, ib);
            uint32_t *w = pnd_words(4);
            w[0] = (uint32_t)PND_OP_DRAW << 24 | pnd.flags; w[1] = pnd.vaddr + pnd.vbase; w[2] = cnt; w[3] = pnd.vaddr + pnd.iat;
            if (pnd.glowz && pnd.cur >= 0 && (!pnd.cur || pnd.s[pnd.cur].view) && (pnd.reg[PND_R_DEPTH] & 0x11) == 0x11) {
                const int hole = (pnd.reg[PND_R_ALPHA_TEST] & 1) && (pnd.flags & 1) && !pnd.opaque; if (cnt % PND_CH) memcpy(pnd.ch[cnt / PND_CH], pnd.cb, 16);
                for (uint32_t o = 0; o < cnt; o += PND_CH) { if (pnd.zn >= PND_ZL_N) { pnd.full++; break; } const unsigned k = pnd.zn++;
                    pnd.zl[k].w[0] = hole ? w[0] : w[0] & ~3u; pnd.zl[k].w[1] = w[1]; pnd.zl[k].w[2] = cnt - o < PND_CH ? cnt - o : PND_CH; pnd.zl[k].w[3] = w[3] + o * 2; memcpy(pnd.zl[k].bx, pnd.ch[o / PND_CH], 16);
                    pnd.zl[k].depth = pnd.reg[PND_R_DEPTH]; pnd.zl[k].atest = hole ? pnd.reg[PND_R_ALPHA_TEST] : 0;
                    pnd.zl[k].s0 = pnd.reg[PND_R_SCISSOR_MIN]; pnd.zl[k].s1 = pnd.reg[PND_R_SCISSOR_MAX]; for (int e = 0; e < 4; e++) pnd.zl[k].env[e] = pnd.reg[PND_R_TEXENV0 + e];
                    pnd.zl[k].b1 = pnd.bound[1]; pnd.zl[k].b2 = pnd.bound[2]; pnd.zl[k].b4 = pnd.bound[4]; } }
            pnd.iat += ib; pnd.bytes += ib; pnd.draws++;
        } else pnd.full++;
    }
    pnd.cb[0] = pnd.cb[1] = INT32_MAX; pnd.cb[2] = pnd.cb[3] = INT32_MIN; pnd.vbase = pnd.vat; pnd.vn = pnd.in = 0; pnd.batch = pnd.batch >= 65535 ? 1 : pnd.batch + 1;
}

static inline void pnd_scale_update(void) {
    const float a[4] = { 256.0f * pnd.sx, 256.0f * pnd.sy, (PND_ZREV ? -1.0f : 1.0f) * (16777215.0f / 65535.0f), 1.0f };
    const float b[4] = { 12582912.0f + 256.0f * (float)pnd.ox, 12582912.0f + 256.0f * (float)pnd.oy, PND_ZREV ? 16777215.0f : 0.5f, 0.0f };
    memcpy(pnd.k0, a, 16); memcpy(pnd.k1, b, 16);
}
/* the target's size in the core's pixels: the PSP picture times sx, sy at (ox, oy) */
static inline void pnd_view(float sx, float sy, int ox, int oy) { pnd.vsx = sx; pnd.vsy = sy; pnd.vox = ox; pnd.voy = oy; }
static inline uint32_t pnd_z24(float z) { z = PND_ZREV ? 16777215.0f - z * (16777215.0f / 65535.0f) : z * (16777215.0f / 65535.0f) + 0.5f; return z <= 0.0f ? 0 : z >= 16777215.0f ? 0xFFFFFFu : (uint32_t)z; }

/* SPEC 6.1, format 0: x, y in 1/256 pixel, z 24 bits with the fog above, 1/w, color, s, t. Rounds to nearest */
static inline __attribute__((always_inline)) void pnd_conv(PndV *o, const FVtx *v) {
#ifdef PND_NEON
    const float32x4_t p = vld1q_f32(&v->x), q = vld1q_f32(&v->u);
    const float32x4_t a = vmlaq_f32(vld1q_f32(pnd.k1), p, vld1q_f32(pnd.k0));
    const uint32x2_t xy = vsub_u32(vreinterpret_u32_f32(vget_low_f32(a)), vdup_n_u32(0x4B400000u));
    const uint32x2_t z = vmin_u32(vcvt_u32_f32(vget_high_f32(a)), vdup_n_u32(0xFFFFFFu));
    const float32x2_t f = vmla_n_f32(vdup_n_f32(12582912.0f), vget_high_f32(q), 255.0f);        /* lane 1: the fog */
    const uint32x2_t fz = vsli_n_u32(z, vdup_lane_u32(vreinterpret_u32_f32(f), 1), 24);
    const uint32x2_t zw = vset_lane_u32(vgetq_lane_u32(vreinterpretq_u32_f32(p), 3), fz, 1);
    const float32x4_t so = vld1q_f32(&pnd.su); const float32x2_t st = vmla_f32(vget_high_f32(so), vget_low_f32(q), vget_low_f32(so));
    const uint32x2_t cs = vext_u32(vdup_lane_u32(vreinterpret_u32_f32(vget_high_f32(q)), 0), vreinterpret_u32_f32(st), 1);
    const uint32x2_t t0 = vext_u32(vreinterpret_u32_f32(st), vdup_n_u32(0), 1);
    vst1q_u32(o->w, vcombine_u32(xy, zw)); vst1q_u32(o->w + 4, vcombine_u32(cs, t0));
#else
    union { float f; uint32_t u; } x, y, g, c;
    x.f = v->x * pnd.k0[0] + pnd.k1[0]; y.f = v->y * pnd.k0[1] + pnd.k1[1]; g.f = v->fog * 255.0f + 12582912.0f;
    const float zf = v->z * pnd.k0[2] + pnd.k1[2]; uint32_t z = zf > 0.0f ? (uint32_t)zf : 0; if (z > 0xFFFFFFu) z = 0xFFFFFFu;
    o->w[0] = x.u - 0x4B400000u; o->w[1] = y.u - 0x4B400000u; o->w[2] = z | g.u << 24; c.f = v->rw; o->w[3] = c.u;
    o->w[4] = v->rgba; c.f = v->u * pnd.su + pnd.ou; o->w[5] = c.u; c.f = v->v * pnd.sv + pnd.ov; o->w[6] = c.u; o->w[7] = 0;
#endif
}

static inline __attribute__((always_inline)) uint16_t pnd_put(PndV *p) {
    if (p->w[7] >> 16 == pnd.batch) return (uint16_t)p->w[7];
    uint32_t *d = (uint32_t *)(void *)(pnd.mem + pnd.vat);
#ifdef PND_NEON
    vst1q_u32(d, vld1q_u32(p->w)); vst1q_u32(d + 4, vsetq_lane_u32(0, vld1q_u32(p->w + 4), 3));
#else
    memcpy(d, p->w, 28); d[7] = 0;
#endif
    const uint32_t i = pnd.vn++; pnd.vat += 32; pnd.verts++; p->w[7] = pnd.batch << 16 | i; return (uint16_t)i;
}
static inline int32_t pnd_min3(int32_t a, int32_t b, int32_t c) { a = a < b ? a : b; return a < c ? a : c; }
static inline int32_t pnd_max3(int32_t a, int32_t b, int32_t c) { a = a > b ? a : b; return a > c ? a : c; }

/* a triangle of packed vertices. It always goes out from its highest (then leftmost) corner: the core works out depth, color and texture from
 * the first corner in rounded steps, so a ground layer whose corners are listed in another order than those of the layer below it fell behind
 * it in some pictures (dark pieces of ground flashing). Not with flat shading (flag 4): there the last corner gives the color */
static inline __attribute__((always_inline)) void pnd_tri_v(PndV *a, PndV *b, PndV *c) {
    const int32_t ax = (int32_t)a->w[0], ay = (int32_t)a->w[1], bx = (int32_t)b->w[0], by = (int32_t)b->w[1], cx = (int32_t)c->w[0], cy = (int32_t)c->w[1];
    const int64_t ar = (int64_t)(bx - ax) * (cy - ay) - (int64_t)(cx - ax) * (by - ay);
    pnd.tris++; if (__builtin_expect(pnd.skip | pnd.zonly | pnd.fx, 0)) return;
    if (ar <= 0 && (pnd.cull || ar == 0)) return;
    const int32_t hx = pnd_max3(ax, bx, cx), lx = pnd_min3(ax, bx, cx), hy = pnd_max3(ay, by, cy), ly = pnd_min3(ay, by, cy);
    if (hx < pnd.x0 || lx >= pnd.x1 || hy < pnd.y0 || ly >= pnd.y1) return;
    if (__builtin_expect(hx >= 1 << 21 || lx <= -(1 << 21) || hy >= 1 << 21 || ly <= -(1 << 21), 0)) { pnd.full++; return; }      /* outside the core's 8192 pixels */
    if (__builtin_expect(pnd.in + 3 > PND_IDX_N || pnd.vn + 3 > 65536, 0)) pnd_flush();
    if (__builtin_expect(pnd.vat + 96 > PND_VTX_ROOM, 0)) { pnd.full++; return; }
    if (__builtin_expect(pnd.rep, 0)) { if (lx < pnd.bx0) pnd.bx0 = lx; if (hx > pnd.bx1) pnd.bx1 = hx; if (ly < pnd.by0) pnd.by0 = ly; if (hy > pnd.by1) pnd.by1 = hy; }
    if (__builtin_expect(pnd.flags & 4, 0)) ;
    else if (by < ay || (by == ay && bx < ax)) { if (cy < by || (cy == by && cx < bx)) { PndV *t = c; c = b; b = a; a = t; } else { PndV *t = a; a = b; b = c; c = t; } }
    else if (cy < ay || (cy == ay && cx < ax)) { PndV *t = c; c = b; b = a; a = t; }
    uint16_t *i = pnd.idx + pnd.in; i[0] = pnd_put(a); i[1] = pnd_put(b); i[2] = pnd_put(c); pnd.in += 3; pnd.kept++;
    if (lx < pnd.cb[0]) pnd.cb[0] = lx; if (ly < pnd.cb[1]) pnd.cb[1] = ly; if (hx > pnd.cb[2]) pnd.cb[2] = hx; if (hy > pnd.cb[3]) pnd.cb[3] = hy;
    if (__builtin_expect(pnd.in % PND_CH == 0, 0)) { memcpy(pnd.ch[pnd.in / PND_CH - 1], pnd.cb, 16); pnd.cb[0] = pnd.cb[1] = INT32_MAX; pnd.cb[2] = pnd.cb[3] = INT32_MIN; }
}
/* a strip; flip: the first triangle's first two vertices are swapped (then every other one's), as draw_prim has it for
 * cull mode 0. With culling off pass 0. */
static inline void pnd_strip(const FVtx *v, int n, int flip) {
    PndV p[3]; if (n < 3) return;
    pnd_conv(p, v); pnd_conv(p + 1, v + 1);
    PndV *a = p, *b = p + 1, *c = p + 2; flip = !!flip;
    for (int i = 2; i < n; i++) {
        pnd_conv(c, v + i);
        if (pnd.cull && ((i & 1) ^ flip)) pnd_tri_v(b, a, c); else pnd_tri_v(a, b, c);
        PndV *t = a; a = b; b = c; c = t;
    }
}
/* a register the batch goes by: what is pending goes first */
static inline void pnd_reg(unsigned r, uint32_t v) {
    if (pnd.reg[r] == v && (pnd.known >> r & 1)) return;
    pnd_flush(); uint32_t *w = pnd_words(2); w[0] = (uint32_t)PND_OP_SET_REG << 24 | r; w[1] = v; pnd.reg[r] = v; pnd.known |= 1u << r; pnd.states++;
}
static inline unsigned pnd_log2(int n) { return n <= 1 ? 0 : 31u - (unsigned)__builtin_clz((unsigned)n); }
static inline uint32_t pnd_at(int v, float s, int o, int max) { const float f = (float)v * s + (float)o + 0.5f; return f <= 0.0f ? 0 : f >= (float)max ? (uint32_t)max : (uint32_t)f; }
static inline void pnd_flags(uint32_t f) { if (f != pnd.flags) { pnd_flush(); pnd.flags = f; } }
static inline void pnd_bind(uint32_t base, uint32_t w1) {
    if (pnd.bound[0] && pnd.bound[1] == base && pnd.bound[2] == w1) return;
    pnd_flush(); pnd.bound[0] = (uint32_t)PND_OP_BIND_TEXTURE << 24; pnd.bound[1] = base; pnd.bound[2] = w1; pnd.bound[4] = w1 >> 8 & 15 ? pnd.lod : 0; memcpy(pnd_words(9), pnd.bound, 36); pnd.states++;
}

/* RAM mode: where the texture's image would be: a table of 512; the image itself is not converted or copied */
static uint32_t pnd_tex_base(const GeState *g) {
    const uint32_t k0 = g->tex_addr, k1 = g->tex_fmt << 28 ^ (uint32_t)g->tex_w << 14 ^ (uint32_t)g->tex_h ^ (g->tex_fmt >= 4 && g->tex_fmt < 8 ? g->clut_addr ^ g->clut_fmt << 7 : 0);
    uint32_t h = (k0 ^ k1 * 31u) * 0x9E3779B1u >> 23;
    for (int i = 0; i < 4; i++, h = (h + 1) & 511) if (pnd.tex[h].base && pnd.tex[h].k0 == k0 && pnd.tex[h].k1 == k1) return pnd.tex[h].base;
    const uint32_t n = ((uint32_t)(g->tex_w * g->tex_h) * 4u + 63) & ~63u;
    if (pnd.tex_next + n > 0x0A000000u) pnd.tex_next = 0;
    pnd.tex[h].k0 = k0; pnd.tex[h].k1 = k1; pnd.tex[h].base = PND_TEX_ADDR + pnd.tex_next; pnd.tex_next += n; return pnd.tex[h].base;
}

/* ---- render targets ----
 * The core draws a target when its FRAME_END comes, keeps no depth past it, and a picture can only be sampled after it.
 * So a change of target ends a part of the frame. Surface 0 is the screen: both PSP display buffers are the one of the
 * three framebuffers this picture goes to, in rows of 4096 bytes so that it can be bound as a 1024 x 512 texture. The
 * others (the glow's buffers) have the PSP's own size and a second surface of the same size for a copy: a target that
 * is sampled while it is drawn is copied first, once per run of draws. */
static inline int pnd_is_screen(uint32_t a, uint32_t bw) { a &= 0x1FFFFFu; return bw >= 480 && (a == 0 || a == 0x44000u || a == 0x88000u); }     /* Ys Seven: 0 and 44000; cc000 is the glow's buffer */
static int pnd_surf(uint32_t a, uint32_t bw, int make) {       /* make: the rows it needs at least; 0 only looks */
    a &= 0x1FFFFFu; if (pnd_is_screen(a, bw)) return 0;
    const int big = make && (uint32_t)make * bw * 4 > 0x20000u, v0 = big ? 1 : 3, v1 = big ? 3 : PND_NSURF;
    int v = v0; for (int i = make ? v0 : 1; i < (make ? v1 : PND_NSURF); i++) { if (pnd.s[i].w && pnd.s[i].fbp == a) { if (!make || (pnd.s[i].fbw == bw && (int)pnd.s[i].h >= make)) return i; v = i; break; } if (pnd.s[i].used < pnd.s[v].used) v = i; }
    if (!make) return -1;
    if (pnd.glowz && bw == 512 && make > 256 && make <= 272) {
        struct PndSurf *g = &pnd.s[1]; if (pnd.s[2].w) pnd.s[2] = (struct PndSurf){ 0 };
        *g = (struct PndSurf){ .fbp = a, .fbw = bw, .w = 640, .h = 480, .lw = 10, .lh = 9, .base = PND_SURF_BASE + 0x200000u, .copy = PND_SURF_BASE + 0x400000u, .fresh = 1, .view = 1 }; return 1; }
    struct PndSurf *s = &pnd.s[v]; uint32_t w = 16; while (w < bw && w < 512) w <<= 1;
    *s = (struct PndSurf){ .fbp = a, .fbw = bw, .w = w, .lw = pnd_log2((int)w), .lh = make > 256 && w >= 512 ? 9 : make > 128 ? 8 : make > 64 ? 7 : make > 32 ? 6 : 5, .base = big ? PND_SURF_BASE + (uint32_t)v * 0x200000u : PND_SURF_BASE + 0x600000u + (uint32_t)(v - 3) * 0x40000u };
    s->h = ((uint32_t)make + 15) & ~15u; s->copy = s->base + (big ? 0x100000u : 0x20000u); s->fresh = 1; return v;
}
/* the depth drawn again (pnd_zreplay) is only needed where something was drawn after it: its scissors, still in pnd.cw, are cut to that box */
static void pnd_rep_end(void) {
    if (!pnd.rep) return; pnd.rep = 0; int32_t x0 = (pnd.bx0 >> 8) - 1, y0 = (pnd.by0 >> 8) - 1, x1 = (pnd.bx1 >> 8) + 2, y1 = (pnd.by1 >> 8) + 2; if (pnd.bx0 > pnd.bx1) x0 = y0 = 0, x1 = y1 = 1;
    for (uint32_t i = pnd.rep0; i < pnd.rep1;) { uint32_t *w = pnd.cw + i; const uint32_t op = w[0] >> 24, k = w[0] & 0xFF;
        if (op == PND_OP_SET_REG && k <= PND_R_SCISSOR_MAX) { int32_t x = (int32_t)(w[1] & 0xFFFF), y = (int32_t)(w[1] >> 16);
            if (k == PND_R_SCISSOR_MIN) { if (x < x0) x = x0; if (y < y0) y = y0; } else { if (x > x1) x = x1; if (y > y1) y = y1; } if (x < 0) x = 0; if (y < 0) y = 0; w[1] = (uint32_t)x | (uint32_t)y << 16; }
        i += op == PND_OP_SET_REG ? 2 : op == PND_OP_DRAW ? 4 : op == PND_OP_BIND_TEXTURE ? 9 : 1; }
    for (unsigned k = 0; k < pnd.repn; k++) { const int32_t *b = pnd.zl[k].bx; if (b[2] < x0 * 256 || b[0] >= x1 * 256 || b[3] < y0 * 256 || b[1] >= y1 * 256) memset(pnd.cw + pnd.zl[k].at, 0, 16); }        /* pieces outside the box: four NOPs */
}
static void pnd_seg_end(uint32_t shown) {       /* what has been drawn into the current target, so far or for good */
    pnd_flush(); pnd_rep_end(); if (pnd.cur < 0) return;
    pnd_words(1)[0] = (uint32_t)PND_OP_FRAME_END << 24 | ((shown ? 0u : 2u) | (pnd.discard ? 1u : 0u)) << 16; if (pnd.cur >= 0) pnd.px += pnd.cur ? pnd.s[pnd.cur].w * pnd.s[pnd.cur].h : 640u * 480u; pnd.cur = -1; pnd.discard = 0; pnd.segs++;
}
static void pnd_set_fb(uint32_t base, uint32_t w, uint32_t h, uint32_t stride) { uint32_t *p = pnd_words(4); p[0] = (uint32_t)PND_OP_SET_FB << 24; p[1] = base; p[2] = w | h << 16; p[3] = stride; }
static void pnd_seg_begin(int i) {
    struct PndSurf *s = &pnd.s[i]; pnd.cur = i; s->used = ++pnd.clock; const int own = i && !s->view; pnd_set_fb(s->base, own ? s->w : 640, own ? s->h : 480, own ? s->w * 4 : 4096);
    if (own) { pnd.sx = pnd.sy = 1.0f; pnd.ox = pnd.oy = 0; } else { pnd.sx = pnd.vsx; pnd.sy = pnd.vsy; pnd.ox = pnd.vox; pnd.oy = pnd.voy; }
    pnd.zlost = pnd.glowz && !own && pnd.zn; pnd_scale_update(); pnd.zpend = 1;           /* depth starts anew: the PSP's last clear, once a draw asks for it */
    if (s->fresh) { s->fresh = 0; pnd.discard = 1; pnd_reg(PND_R_SCISSOR_MIN, 0); pnd_reg(PND_R_SCISSOR_MAX, 2048u | 2048u << 16); pnd_reg(PND_R_COLOR_MASK, 15); pnd_words(1)[0] = (uint32_t)PND_OP_CLEAR << 24 | 1u << 16; }
}
/* a rectangle with texture coordinates in both stages, for what one stage cannot do */
static void pnd_quad(const float p[8], uint32_t flags) {        /* x0 y0 s0 t0  x1 y1 s1 t1, the target's pixels, texture 0..1 */
    pnd_flush(); if (pnd.vat + 160 > PND_VTX_ROOM || pnd.iat + 16 > PND_VTX_BYTES) { pnd.full++; return; }
    uint32_t v[40]; static const uint16_t ix[8] = { 0, 1, 2, 2, 1, 3, 0, 0 };
    for (int i = 0; i < 4; i++) { const float *a = p + (i & 1) * 4, *b = p + (i >> 1) * 4; union { float f; uint32_t u; } c; uint32_t *o = v + i * 10;
        o[0] = (uint32_t)(int32_t)(a[0] * 256.0f); o[1] = (uint32_t)(int32_t)(b[1] * 256.0f); o[2] = 0xFF000000u; o[3] = 0x3F800000u; o[4] = 0xFFFFFFFFu;
        c.f = a[2]; o[5] = o[7] = c.u; c.f = b[3]; o[6] = o[8] = c.u; o[9] = 0; }
    memcpy(pnd.mem + pnd.vat, v, 160); memcpy(pnd.mem + pnd.iat, ix, 16); uint32_t *w = pnd_words(4);
    w[0] = (uint32_t)PND_OP_DRAW << 24 | 1u << 16 | flags; w[1] = pnd.vaddr + pnd.vat; w[2] = 6; w[3] = pnd.vaddr + pnd.iat;
    pnd.vat += 160; pnd.iat += 16; pnd.bytes += 16; pnd.draws++; pnd.kept += 2; pnd.vbase = pnd.vat;
}
static void pnd_plain_state(void) { pnd_reg(PND_R_DEPTH, 0); pnd_reg(PND_R_COLOR_MASK, 15); pnd_reg(PND_R_BLEND, 0x22); pnd_reg(PND_R_ALPHA_TEST, 0); pnd_reg(PND_R_FOG, 0); pnd_reg(PND_R_STENCIL_FUNC, 0xFFFF0000u); }
/* grey = gain * channel + add into all four channels, clamped. Stage 0 keeps the channel, stage 1 is DOT3 with the two
 * others (now 0) as the sum's constant part: 4/255 * ((c - 128) * k - 128 * (m + n)) */
static void pnd_grey_state(int ch, float gain, float add) {
    int k = (int)(gain * 63.75f + 0.5f); k = k > 127 ? 127 : k < 0 ? 0 : k; const float o = -(add + 128.0f * gain) * 255.0f / 512.0f; int t = (int)(o < 0 ? o - 0.5f : o + 0.5f); t = t < -256 ? -256 : t > 254 ? 254 : t;
    const int m = t / 2, n = t - m; uint32_t c = 0; int two = 0; for (int i = 0; i < 3; i++) c |= (uint32_t)(128 + (i == ch ? k : two++ ? n : m)) << i * 8;
    pnd_reg(PND_R_TEXENV0, 5); pnd_reg(PND_R_TEXENV_COLOR, 0xFFu << ch * 8 | 0xFF000000u); pnd_reg(PND_R_COMB_RGB, 1u | 1u << 10); pnd_reg(PND_R_COMB_A, 0u | 2u << 16);
    pnd_reg(PND_R_TEXENV0 + 4, 5); pnd_reg(PND_R_COMB_RGB + 4, 7u | 3u << 8 | 1u << 10); pnd_reg(PND_R_COMB_A + 4, 0u | 3u << 8 | 2u << 16); pnd_reg(PND_R_TEXENV_COLOR + 4, c | 0xFF000000u);
    uint32_t *w = pnd_words(9); memset(w, 0, 36); w[0] = (uint32_t)PND_OP_BIND_TEXTURE << 24 | 1u << 16; w[1] = PND_WHITE; w[2] = 2u | 2u << 4;
}
/* surface i into its second surface; grey: its red channel into all four (the blended glow's alpha is not its grey) */
static void pnd_copy(int i, int grey) {
    struct PndSurf *s = &pnd.s[i]; const float w = i ? (float)s->w : 640.0f, h = i ? (float)s->h : 480.0f, tw = i && !s->view ? w : 1024.0f, th = i && !s->view ? (float)(1u << s->lh) : 512.0f;
    pnd_seg_end(0); pnd_set_fb(s->copy, (uint32_t)w, (uint32_t)h, (uint32_t)tw * 4); pnd.cur = i; pnd.discard = 1; pnd.copies++;
    pnd_reg(PND_R_SCISSOR_MIN, 0); pnd_reg(PND_R_SCISSOR_MAX, (uint32_t)w | (uint32_t)h << 16); pnd_plain_state();
    if (grey) pnd_grey_state(0, 1.0f, 0.0f); else pnd_reg(PND_R_TEXENV0, 0);
    pnd_bind(s->base, s->lw | s->lh << 4 | 8u << 12 | 1u << 16 | 1u << 18);
    const float p[8] = { 0, 0, 0, 0, w, h, w / tw, h / th }; pnd_quad(p, grey ? 3 : 1);
    pnd_seg_end(0); s->copied = grey ? 2 : 1;
}
/* The game keeps a finished picture (crossfades, scene changes): it copies the display buffer with the DMA, then moves the copy on in its own
 * memory and draws that as a texture. Its picture is in the core's memory, so the copy is made there: noted by the game's core while this one
 * stands still, made before the next draw or at the frame's end. What the game gets is a stamp (pnd_snap_stamp) that says which
 * picture it is and which row and column: so the texture is known wherever the game puts it. 512 x 272 x 2 bytes. */
#define PND_NSNAP 2
static struct { uint32_t id; unsigned used; } s_snap[PND_NSNAP]; static uint32_t s_snapid;
static struct { uint32_t src, id; } s_snq[4]; static unsigned s_snn;
#define PND_STM 0x7FFF7FFFu      /* the game sets the alpha bit of every pixel while it moves the copy: those bits say nothing */
static inline uint32_t pnd_stamp(uint32_t id, uint32_t i) { return (0x2800u | id << 2 | i >> 15) << 16 | (i & 0x7FFFu); }        /* id: 1 to 511; i: word of the picture, below 0x11000 */
static void pnd_snap_stamp(uint32_t src, uint32_t dst, uint32_t n) {      /* the copy has just been made */
    if (s_snn >= 4) return; const uint32_t id = s_snapid = s_snapid % 511 + 1; uint32_t *p = (uint32_t *)SR_HOST(dst); for (uint32_t i = 0; i < n / 4; i++) p[i] = pnd_stamp(id, i);
    s_snq[s_snn].src = src; s_snq[s_snn++].id = id; }
static void pnd_snap_run(void) {
    for (unsigned q = 0; q < s_snn; q++) {
        const uint32_t b = pnd.scr[s_snq[q].src != 0]; int k = 0; for (int i = 1; i < PND_NSNAP; i++) if (s_snap[i].used < s_snap[k].used) k = i;
        if (!b) continue;
        pnd_seg_end(0); s_snap[k].id = s_snq[q].id; s_snap[k].used = ++pnd.clock;
        pnd_set_fb(PND_SNAP_BASE + (uint32_t)k * 0x200000u, 640, 480, 4096); pnd.cur = 0; pnd.discard = 1; pnd.copies++;
        pnd_reg(PND_R_SCISSOR_MIN, 0); pnd_reg(PND_R_SCISSOR_MAX, 640u | 480u << 16); pnd_plain_state(); pnd_reg(PND_R_TEXENV0, 0); pnd_bind(b, 10u | 9u << 4 | 8u << 12 | 1u << 16 | 1u << 18);
        const float p[8] = { 0, 0, 0, 0, 640, 480, 640.0f / 1024.0f, 480.0f / 512.0f }; pnd_quad(p, 1); pnd_seg_end(0); }
    s_snn = 0;
}
static int pnd_snap_tex(const GeState *g, uint32_t *base, uint32_t *w1) {
    if (!s_snapid || g->tex_fmt > 2 || g->tex_swizzle || g->tex_bufw != 512 || (g->tex_addr & 3)) return 0;
    const uint32_t *p = (const uint32_t *)SR_HOST(g->tex_addr); const uint32_t v = p[0];
    for (int k = 0; k < PND_NSNAP; k++) { if (!s_snap[k].id) continue; if (((v ^ pnd_stamp(s_snap[k].id, 0)) & 0x7FFC0000u)) continue; const uint32_t o = (v >> 16 & 3) << 15 | (v & 0x7FFFu); if (o >= 0x11000u) continue;
        const uint32_t r = (uint32_t)(g->tex_h < 272 ? g->tex_h : 272) - 1, e = r * 256 + 255; if (o + 255 < 0x11000u && ((p[255] ^ pnd_stamp(s_snap[k].id, o + 255)) & PND_STM)) continue;
        if (o + e < 0x11000u && ((p[e] ^ pnd_stamp(s_snap[k].id, o + e)) & PND_STM)) continue;      /* not all of it yet, or partly something else */
        s_snap[k].used = ++pnd.clock; *base = PND_SNAP_BASE + (uint32_t)k * 0x200000u; *w1 = 10u | 9u << 4 | 8u << 12;
        pnd.su = pnd.vsx / 1024.0f; pnd.sv = pnd.vsy / 512.0f; pnd.ou = ((float)pnd.vox + (float)((o & 255) * 2) * pnd.vsx) / 1024.0f; pnd.ov = ((float)pnd.voy + (float)(o >> 8) * pnd.vsy) / 512.0f; return 1; }
    if ((v & 0x78008000u) == 0x28000000u || (v & 0x78008000u) == 0x28008000u) { static int told;      /* a stamp, but not a picture that is still there: rather nothing than the stamp */
        if (told < 20) told++, fprintf(stderr, "kept picture lost: %08x says %08x, size %d x %d, kept %u %u\n", g->tex_addr, v, g->tex_w, g->tex_h, s_snap[0].id, s_snap[1].id); }
    return 0;
}
/* the texture is what the game drew. 1: bound (w1 without wrap and filter in *w1), 0: not a surface. May set pnd.fx */
static struct { uint32_t dst, src; } s_moved[4]; static unsigned s_movedn;      /* block copies out of a target into RAM: only noted (the map) */
/* The big map copies the unfinished screen into RAM in every picture, clears the screen and draws the copy back, tinted: the copy is made in the
 * core's memory at once. The first boss's introduction draws the copy over the NEXT picture (motion blur), so it stays good until the next one.
 * Four words of the copy in RAM get a stamp: once the game has put something else there, it is an ordinary texture again */
static void pnd_fill_end(void);
static const uint32_t s_scrat[4] = { 0, 239, 135 * 256 + 120, 269 * 256 + 239 };
static int pnd_scr_is(uint32_t a) { if (!s_scrram || s_scrram != (a & 0x0FFFFFFF)) return 0;
    const uint32_t *p = (const uint32_t *)SR_HOST(s_scrram); for (int i = 0; i < 4; i++) if ((p[s_scrat[i]] ^ (0x51A70000u + s_scrid * 4 + (uint32_t)i)) & PND_STM) { s_scrram = 0; return 0; } return 1; }
static int pnd_screen_moved(uint32_t src, uint32_t dst, uint32_t size) {
    if (!pnd.hw || ((src & 0x1FFFFF) && (src & 0x1FFFFF) != 0x44000u) || !pnd.s[0].drawn || pnd.scr[(src & 0x1FFFFF) != 0] != pnd.s[0].base || (size & 0x3FF) != 511 || (size >> 10 & 0x3FF) < 270) return 0;
    if (pnd.un) pnd_fill_end(); pnd_flush(); pnd_copy(0, 0); pnd.last = -1; s_scrram = dst; s_scrid = (s_scrid + 1) & 0xFFF;
    uint32_t *p = (uint32_t *)SR_HOST(dst); for (int i = 0; i < 4; i++) p[s_scrat[i]] = 0x51A70000u + s_scrid * 4 + (uint32_t)i;
    return 1; }
static int pnd_moved(uint32_t src, uint32_t dst) {
    const int i = pnd_surf(src, 0, 0); if (!pnd.hw || i < 1 || !pnd.s[i].drawn) return 0;
    unsigned k = 0; while (k < 4 && s_moved[k].dst != dst) k++; if (k == 4) k = s_movedn++ & 3;
    s_moved[k].dst = dst; s_moved[k].src = src; return 1; }
static int pnd_surf_tex(const GeState *g, uint32_t *base, uint32_t *w1) {
    if (pnd_snap_tex(g, base, w1)) return 1;
    if (pnd_scr_is(g->tex_addr)) { *base = pnd.s[0].copy; *w1 = 10u | 9u << 4 | 8u << 12; pnd.su = pnd.vsx / 1024.0f; pnd.sv = pnd.vsy / 512.0f; pnd.ou = (float)pnd.vox / 1024.0f; pnd.ov = (float)pnd.voy / 512.0f; return 1; }
    if (s_scrid && g->tex_bufw == 512 && g->tex_fmt < 4 && (g->tex_addr >> 24 & 15) >= 8 && !(g->tex_addr & 3)) {       /* the stamp, but not the copy that is there: its picture is lost */
        const uint32_t v = *(const uint32_t *)SR_HOST(g->tex_addr); static int told; if ((v & 0x7FFF0000u) == 0x51A70000u && told < 20) told++, fprintf(stderr, "screen copy lost: %08x says %08x, now %u at %08x\n", g->tex_addr, v, s_scrid, s_scrram); }
    uint32_t ta = g->tex_addr; for (int k = 0; k < 4; k++) if (s_moved[k].dst && s_moved[k].dst == (ta & 0x0FFFFFFF)) ta = s_moved[k].src;
    if (ta >> 24 != 4) return 0;
    const int i = pnd_surf(ta, g->tex_bufw, 0); if (i < 0 || !(pnd.s[i].drawn || (!i && pnd.scr[(ta & 0x1FFFFF) != 0]))) return 0;
    struct PndSurf *s = &pnd.s[i]; const int self = i == pnd.want; const unsigned f = g->tex_fmt;
    uint32_t b = s->base; if (!i && !self) { const uint32_t f0 = pnd.scr[(ta & 0x1FFFFF) != 0]; if (f0) b = f0; }
    const int mode = f == 6 && s->mixed ? 1 : 0;
    if (self) { if (!s->copied) { pnd_copy(i, mode); if (!i) s_scrram = 0; } b = s->copy; }          /* a run of draws (the blur) reads what was there at its start */
    else if (mode) { if (s->copied != 2) pnd_copy(i, 1); b = s->copy; }
    else if (pnd.cur == i) pnd_seg_end(0);
    *base = b; *w1 = s->lw | s->lh << 4 | 8u << 12;
    if (i && !s->view) { pnd.su = 1.0f / (float)s->w; pnd.sv = 1.0f / (float)(1u << s->lh); pnd.ou = pnd.ov = 0; }
    else { pnd.su = pnd.vsx / 1024.0f; pnd.sv = pnd.vsy / 512.0f; pnd.ou = (float)pnd.vox / 1024.0f; pnd.ov = (float)pnd.voy / 512.0f; }
    if (f == 7) {       /* the 8888 picture read as palette indices: four bits of one channel through a grey ramp in the red nibble */
        const unsigned sh = g->clut_fmt >> 2 & 31, mask = g->clut_fmt >> 8 & 255; const uint16_t *c = (const uint16_t *)(const void *)g->clutram; int lo = 0, hi = 15;
        for (int k = 1; k < 16 && (c[k] & 15) == (c[0] & 15); k++) lo = k;
        for (int k = 14; k > lo && (c[k] & 15) == (c[15] & 15); k--) hi = k;
        if (mask != 15 || (g->clut_fmt & 3) != 2 || sh > 20 || hi <= lo) pnd.approx++;
        const float a = (float)(c[lo] & 15) * 17.0f, z = (float)(c[hi] & 15) * 17.0f, k = hi > lo ? (z - a) / ((float)(hi - lo) * 16.0f) : 1.0f;
        pnd.fx = 1; pnd.fx_ch = sh >= 20 ? 2 : sh >= 12 ? 1 : 0; pnd.fx_gain = k; pnd.fx_add = a - k * ((float)lo * 16.0f + 7.5f) - pnd.glow_bias;
    } else if (f > 3 && f != 6) pnd.approx++;
    return 1;
}

static void pnd_zclear(void) {                  /* a clear of depth alone waits for the first draw that uses depth */
    pnd.zpend = 0; pnd_reg(PND_R_SCISSOR_MIN, 0); pnd_reg(PND_R_SCISSOR_MAX, 2048u | 2048u << 16); pnd_reg(PND_R_DEPTH, 1u << 4); pnd_reg(PND_R_CLEAR_DEPTH, pnd.zval); pnd_reg(PND_R_CLEAR_STENCIL, 0);
    pnd_reg(PND_R_STENCIL_FUNC, 0xFFFF0000u); pnd_words(1)[0] = (uint32_t)PND_OP_CLEAR << 24 | 6u << 16; pnd.zclears++;
}

/* the depth of what has been drawn on the screen so far, again: this part of the frame started without it */
static void pnd_zreplay(void) {
    pnd.zlost = 0; pnd_flush(); if (pnd.cwn > PND_CW_N / 2) pnd_submit(); pnd.zruns++; const uint32_t at = pnd.cwn; pnd.rep = pnd.glowz != 2; pnd.known &= ~3u; pnd_reg(PND_R_COLOR_MASK, 0); pnd_reg(PND_R_BLEND, 0x22); pnd_reg(PND_R_FOG, 0); pnd_reg(PND_R_STENCIL_FUNC, 0xFFFF0000u);
    for (unsigned k = 0; k < pnd.zn; k++) {
        pnd_reg(PND_R_SCISSOR_MIN, pnd.zl[k].s0); pnd_reg(PND_R_SCISSOR_MAX, pnd.zl[k].s1); pnd_reg(PND_R_DEPTH, pnd.zl[k].depth); pnd_reg(PND_R_ALPHA_TEST, pnd.zl[k].atest);
        if (pnd.zl[k].w[0] & 1) { for (int e = 0; e < 4; e++) pnd_reg(PND_R_TEXENV0 + e, pnd.zl[k].env[e]);
            const uint32_t lod = pnd.lod; if (pnd.zl[k].b2 >> 8 & 15) pnd.lod = pnd.zl[k].b4; pnd_bind(pnd.zl[k].b1, pnd.zl[k].b2); pnd.lod = lod; }
        uint32_t *w = pnd_words(4); memcpy(w, pnd.zl[k].w, 16); pnd.zl[k].at = (uint32_t)(w - pnd.cw); pnd.zdraws++; }
    pnd.known &= ~3u; pnd.rep0 = at; pnd.rep1 = pnd.cwn; pnd.repn = pnd.zn; pnd.bx0 = pnd.by0 = INT32_MAX; pnd.bx1 = pnd.by1 = INT32_MIN;        /* (rep is 0 again if words had to go out in between: then all of it is drawn) */
}

/* The game's own clear of the picture is a row of flat sprites with depth test ALWAYS. Such a draw makes the core drop its
 * early depth test in every tile it touches, for the rest of the frame. So untextured, unblended sprites of one color and
 * depth that continue each other are collected, and go out as one CLEAR, which costs next to nothing. */
static void pnd_sprite_out(const FVtx *p0, const FVtx *p1);
static void pnd_fill_end(void) {
    const FVtx a = pnd.u0, b = pnd.u1; pnd.un = 0;
    const uint32_t x0 = pnd_at((int)a.x, pnd.sx, pnd.ox, 4096), y0 = pnd_at((int)a.y, pnd.sy, pnd.oy, 4096), x1 = pnd_at((int)b.x, pnd.sx, pnd.ox, 4096), y1 = pnd_at((int)b.y, pnd.sy, pnd.oy, 4096);
    const uint32_t cx0 = (uint32_t)(pnd.x0 >> 8), cy0 = (uint32_t)(pnd.y0 >> 8), cx1 = (uint32_t)(pnd.x1 >> 8), cy1 = (uint32_t)(pnd.y1 >> 8);
    if (x0 > cx0 || y0 > cy0 || x1 < cx1 || y1 < cy1) { pnd_sprite_out(&a, &b); return; }        /* not all of it: as it was */
    pnd_flush(); const uint32_t c = b.rgba, z = pnd_z24(b.z);
    pnd_reg(PND_R_CLEAR_COLOR, c); pnd_reg(PND_R_CLEAR_DEPTH, z);
    pnd_words(1)[0] = (uint32_t)PND_OP_CLEAR << 24 | (pnd.fillz ? 3u : 1u) << 16; pnd.fills++;
}
static int pnd_fill_add(const FVtx *p0, const FVtx *p1) {
    const int ok = p1->x > p0->x && p1->y > p0->y && p1->fog >= 1.0f && p0->x == (float)(int)p0->x && p0->y == (float)(int)p0->y && p1->x == (float)(int)p1->x && p1->y == (float)(int)p1->y && p0->x >= 0 && p0->y >= 0;
    if (ok && pnd.un && p1->rgba == pnd.u1.rgba && p1->z == pnd.u1.z && p0->y == pnd.u0.y && p1->y == pnd.u1.y && p0->x == pnd.u1.x) { pnd.u1 = *p1; return 1; }
    if (pnd.un) pnd_fill_end();
    if (!ok) return 0;
    pnd.u0 = *p0; pnd.u1 = *p1; pnd.un = 1; return 1;
}

/* the GE's state for the draw that follows: only what changed is written */
static void pnd_state(const GeState *g) {
    static const uint8_t cmp[8] = { 0, 7, 2, 5, 1, 3, 4, 6 };       /* PSP: never always eq ne lt le gt ge */
    static const uint8_t cmz[8] = { 0, 7, 2, 5, PND_ZREV ? 4 : 1, PND_ZREV ? 6 : 3, PND_ZREV ? 1 : 4, PND_ZREV ? 3 : 6 };
    if (pnd.un) pnd_fill_end();
    if (s_snn) pnd_snap_run();
    pnd.fill = 0;
    pnd.fx = 0; pnd.skip = 0; pnd.zonly = g->clear && !(g->clear_mode & 0x300);
    const int zc = g->clear && (g->clear_mode & 0x400) && pnd_is_screen(g->fbp, g->fbw) && !g->scis_x1 && !g->scis_y1 && g->scis_x2 >= 479 && g->scis_y2 >= 271;
    if (zc && !pnd.wasclear) { pnd_flush(); pnd.zn = 0; pnd.zlost = 0; } pnd.wasclear = zc;       /* the game clears its depth */
    if (pnd.zonly) { if (!(g->clear_mode & 0x400)) pnd.skip = 1; pnd_flush(); return; }     /* pnd_sprite keeps the depth to clear to */
    const int t = pnd.want = pnd_surf(g->fbp, g->fbw ? g->fbw : 512, (g->fbw ? g->fbw : 512) < 512 && g->scis_y2 > 255 ? 256 : g->scis_y2 + 1 > 0 ? g->scis_y2 + 1 : 1); struct PndSurf *s = &pnd.s[t];
    const int tex = g->tex_enable && g->tex_addr && !g->clear; uint32_t base = 0, w1 = 0; int have = 0;
    if (t != pnd.last) { s->copied = 0; pnd.last = t; pnd.targets++; }
    if (tex && pnd.hw) have = pnd_surf_tex(g, &base, &w1);
    if (pnd.cur != t) { if (pnd.cur >= 0) pnd_seg_end(0); pnd_seg_begin(t); }
    if (!t) pnd.scr[(g->fbp & 0x1FFFFF) != 0] = s->base;
    s->drawn = 1; if (!pnd.fx) s->mixed = 1; else s->mixed = 0;
    if (pnd.zpend && (g->clear ? (g->clear_mode & 0x400) != 0 : g->ztest_enable)) { pnd_zclear(); if (pnd.zlost && !g->clear) pnd_zreplay(); }
    const int fw = (int)s->w, fh = (int)s->h;
    const uint32_t x0 = pnd_at(g->scis_x1, pnd.sx, pnd.ox, fw), y0 = pnd_at(g->scis_y1, pnd.sy, pnd.oy, fh), x1 = pnd_at(g->scis_x2 + 1, pnd.sx, pnd.ox, fw), y1 = pnd_at(g->scis_y2 + 1, pnd.sy, pnd.oy, fh);
    pnd_reg(PND_R_SCISSOR_MIN, x0 | y0 << 16); pnd_reg(PND_R_SCISSOR_MAX, x1 | y1 << 16);
    pnd.x0 = (int32_t)x0 * 256; pnd.y0 = (int32_t)y0 * 256; pnd.x1 = (int32_t)x1 * 256; pnd.y1 = (int32_t)y1 * 256;
    pnd.cull = g->cull_enable && !g->clear;
    pnd.fillz = g->clear ? (g->clear_mode & 0x400) != 0 : g->ztest_enable;
    pnd.fill = PND_ZREV && (g->clear ? (g->clear_mode & 0x300) == 0x300 && !pnd.sten : (!g->clear && !tex && !g->blend_enable && (!g->ztest_enable || ((g->ztest & 7) == 1 && !g->zwrite_disable)) && !(g->atest_enable && (g->atest & 7) != 1) && !(g->mask_rgb & 0xFFFFFF) && !(g->mask_alpha & 0xFF) && !pnd.sten && !(g->stencil_enable && (g->stencil_test & 7) != 1)));
    int dbl = 0;                                /* "2 x source alpha": the alpha is doubled before the blend */
    if (g->clear) {
        pnd.k1[2] = PND_ZREV ? 16777215.0f : 0.5f; pnd_reg(PND_R_DEPTH, g->clear_mode & 0x400 ? 1u | 7u << 1 | 1u << 4 : 0);
        pnd_reg(PND_R_COLOR_MASK, (g->clear_mode & 0x100 ? 7u : 0) | (g->clear_mode & 0x200 ? 8u : 0));
        pnd_reg(PND_R_BLEND, 0x22); pnd_reg(PND_R_ALPHA_TEST, 0); pnd_reg(PND_R_FOG, 0);
        pnd_reg(PND_R_STENCIL_FUNC, 0xFFFF0000u);
    } else {
        /* a layer that tests depth (GEQUAL) but does not write it lies on something drawn before: 32 of the core's depth steps nearer, 1/8 of the PSP's, whose
         * coarser depth hides that the corners of the two can come out a step or two, or 1/256 of a pixel, apart */
        pnd.k1[2] = (PND_ZREV ? 16777215.0f : 0.5f) + (g->ztest_enable && g->zwrite_disable && (g->ztest & 7) == 7 ? (PND_ZREV ? -32.0f : 32.0f) : 0.0f);
        pnd_reg(PND_R_DEPTH, g->ztest_enable ? 1u | (uint32_t)cmz[g->ztest & 7] << 1 | (g->zwrite_disable ? 0 : 1u << 4) : 0);
        pnd_reg(PND_R_COLOR_MASK, ((g->mask_rgb & 0xFF) != 0xFF) | ((g->mask_rgb >> 8 & 0xFF) != 0xFF) << 1 | ((g->mask_rgb >> 16 & 0xFF) != 0xFF) << 2 | ((g->mask_alpha & 0xFF) != 0xFF) << 3);
        pnd_reg(PND_R_FOG, !!g->fog_enable); if (g->fog_enable) pnd_reg(PND_R_FOG_COLOR, g->fog_color & 0xFFFFFF);
        uint32_t bl = 0x22;
        if (g->blend_enable) {
            static const uint8_t sf[16] = { 4, 5, 6, 7, 8, 9, 6, 7, 8, 9, 11, 11, 11, 11, 11, 11 }, df[16] = { 2, 3, 6, 7, 8, 9, 6, 7, 8, 9, 11, 11, 11, 11, 11, 11 };
            const unsigned sc = g->blend_mode & 15, d = g->blend_mode >> 4 & 15, e = g->blend_mode >> 8 & 7;
            const uint32_t fa = g->blend_fixa & 0xFFFFFF, fb = g->blend_fixb & 0xFFFFFF; uint32_t cs = sf[sc], cd = df[d], k = 0; int kset = 0;
            if (sc >= 10) { if (fa == 0xFFFFFF) cs = 1; else if (!fa) cs = 0; else k = fa, kset = 1; }
            if (d >= 10) { if (fb == 0xFFFFFF) cd = 1; else if (!fb) cd = 0; else if (!kset || k == fb) k = fb, kset = 1; else if (k == (fb ^ 0xFFFFFF)) cd = 12; else pnd.approx++; }
            const int two = (sc >> 1) == 3 || (d >> 1) == 3, one = (sc >> 1) == 1 || (d >> 1) == 1;
            if (two) dbl = 1; if ((two && one) || (sc >> 1) == 4 || (d >> 1) == 4 || e > 2) pnd.approx++;
            if (kset) pnd_reg(PND_R_BLEND_COLOR, k | 0xFF000000u);
            bl = 1u | cs << 1 | cd << 5 | (e > 2 ? 0 : e) << 9;
        }
        pnd_reg(PND_R_BLEND, bl);
        uint32_t ref = g->atest >> 8 & 0xFF; if (dbl && ref) ref = ref < 127 ? ref * 2 : 254;
        pnd_reg(PND_R_ALPHA_TEST, g->atest_enable && (g->atest & 7) != 1 ? 1u | (uint32_t)cmp[g->atest & 7] << 1 | ref << 8 : 0);
        /* the game writes stencil with nearly every draw but (in the scenes seen) never tests it; the writes would keep the
         * core from rejecting hidden pixels early, so stencil is only used once a draw has tested it */
        if (g->stencil_enable && (g->stencil_test & 7) != 1) pnd.sten = 1;
        if (g->stencil_enable && pnd.sten) {
            static const uint8_t op[8] = { 0, 1, 2, 5, 3, 4, 0, 0 };        /* PSP: keep zero replace invert incr decr */
            static const uint8_t swp[8] = { 0, 7, 2, 5, 4, 6, 1, 3 };       /* the core compares stored with reference: turned round */
            pnd_reg(PND_R_STENCIL_FUNC, 1u | (uint32_t)swp[g->stencil_test & 7] << 1 | (g->stencil_test & 0xFF00) | (g->stencil_test & 0xFF0000) | 0xFF000000u);
            pnd_reg(PND_R_STENCIL_OP, op[g->stencil_op & 7] | (uint32_t)op[g->stencil_op >> 8 & 7] << 3 | (uint32_t)op[g->stencil_op >> 16 & 7] << 6);
        } else pnd_reg(PND_R_STENCIL_FUNC, 0xFFFF0000u);
    }
    if (tex && pnd.fx) { pnd_flags(1); pnd_grey_state(pnd.fx_ch, pnd.fx_gain, pnd.fx_add); pnd_bind(base, w1 | 1u << 16 | 1u << 18 | 1u << 20 | 1u << 23); return; }
    if (tex) {
        static const uint8_t env[8] = { 1, 2, 3, 0, 4, 4, 4, 4 };           /* PSP: modulate decal blend replace add */
        const unsigned fn = g->tex_func & 7, rgba = g->tex_func >> 8 & 1, x2 = g->tex_func >> 16 & 1;
        if (x2 || dbl) {                                        /* COMBINE, with its scale of 2 on color, alpha or both */
            const uint32_t rgb = fn == 0 ? 1u | 2u << 10 : fn == 1 ? (rgba ? 4u | 2u << 10 | 2u << 20 : 0u) : fn == 2 ? 4u | 1u << 8 | 2u << 10 : fn == 3 ? 0u : 2u | 2u << 10;
            const uint32_t al = !rgba || fn == 1 ? 0u | 2u << 8 | 2u << 16 : fn == 3 ? 0u | 2u << 16 : 1u | 2u << 10 | 2u << 16 | 2u << 18;
            pnd_reg(PND_R_TEXENV0, 5); pnd_reg(PND_R_COMB_RGB, rgb | x2 << 4); pnd_reg(PND_R_COMB_A, al | (uint32_t)dbl << 4);
            if (pnd.hl) pnd.approx++;
        } else if (pnd.hl && fn == 0) {        /* (P + S) * T + S * (1 - T) = P * T + S: one stage is enough */
            pnd_reg(PND_R_TEXENV0, 5); pnd_reg(PND_R_COMB_RGB, 4u | 2u << 8 | 1u << 10); pnd_reg(PND_R_COMB_A, !rgba ? 0u | 2u << 8 | 2u << 16 : 1u | 2u << 10 | 2u << 16 | 2u << 18); pnd_reg(PND_R_TEXENV_COLOR, pnd.hl);
        } else pnd_reg(PND_R_TEXENV0, env[fn]);
        if (fn == 2) pnd_reg(PND_R_TEXENV_COLOR, g->tex_env & 0xFFFFFF);
        const uint32_t samp = (g->tex_wrap & 1) << 16 | (g->tex_wrap >> 8 & 1) << 18 | (g->tex_filter & 1) << 20 | (g->tex_filter >> 8 & 1) << 23;
        if (have) w1 |= samp;
        else {
            pnd.su = 1.0f / (float)(g->tex_w > 0 ? g->tex_w : 1); pnd.sv = 1.0f / (float)(g->tex_h > 0 ? g->tex_h : 1); pnd.ou = pnd.ov = 0;
            if (!pnd.hw) base = pnd_tex_base(g), w1 = pnd_log2(g->tex_w) | pnd_log2(g->tex_h) << 4 | samp;
            else if (!pnd_dev_tex(g, &base, &w1)) base = PND_WHITE, w1 = 2u | 2u << 4;
        }
        { const int op = !have && (pndtex_opaque || !rgba); if (op != pnd.opaque) { pnd_flush(); pnd.opaque = op; } }
        pnd_bind(base, (w1 & ~(7u << 24)) | (rgba ? 0 : 1u) << 24);
    } else if (dbl) {                                           /* no texture, but the stage is needed to double the alpha */
        pnd_reg(PND_R_TEXENV0, 5); pnd_reg(PND_R_COMB_RGB, 0u | 2u << 8); pnd_reg(PND_R_COMB_A, 0u | 1u << 4 | 2u << 8 | 2u << 16); pnd_bind(PND_WHITE, 2u | 2u << 4);
        pnd.su = pnd.sv = pnd.ou = pnd.ov = 0;
    }
    pnd_flags((tex || dbl ? 1u : 0u) | ((g->shade_gouraud && !g->clear) || g->fog_enable ? 0 : 4u));
}

/* three loose vertices */
static inline void pnd_tri(const FVtx *a, const FVtx *b, const FVtx *c) {
    if (__builtin_expect(pnd.skip | pnd.zonly | pnd.fx, 0)) { if (pnd.fx) pnd.approx++; if (pnd.zonly && !pnd.skip) pnd.zval = pnd_z24(c->z), pnd.zpend = 1; return; }
    PndV p[3]; pnd_conv(p, a); pnd_conv(p + 1, b); pnd_conv(p + 2, c); pnd_tri_v(p, p + 1, p + 2);
}
/* a sprite: z, 1/w, color and fog of the second vertex; uv turned when the corners run against each other. Not culled */
static void pnd_sprite_out(const FVtx *p0, const FVtx *p1) {
    if (__builtin_expect(pnd.skip | pnd.zonly | pnd.fx, 0)) {
        if (pnd.fx) { const float p[8] = { p0->x * pnd.sx + (float)pnd.ox, p0->y * pnd.sy + (float)pnd.oy, p0->u * pnd.su + pnd.ou, p0->v * pnd.sv + pnd.ov,
                                           p1->x * pnd.sx + (float)pnd.ox, p1->y * pnd.sy + (float)pnd.oy, p1->u * pnd.su + pnd.ou, p1->v * pnd.sv + pnd.ov }; pnd_quad(p, 3); }
        else if (!pnd.skip) pnd.zval = pnd_z24(p1->z), pnd.zpend = 1;
        return; }
    pnd.px += (unsigned long)fabsf((p1->x - p0->x) * pnd.sx * (p1->y - p0->y) * pnd.sy);
    FVtx v[4]; for (int i = 0; i < 4; i++) { v[i] = *p1; if (!(i & 1)) v[i].x = p0->x, v[i].u = p0->u; if (i < 2) v[i].y = p0->y, v[i].v = p0->v; }
    if ((p0->x < p1->x) != (p0->y < p1->y)) { const FVtx t = v[1]; v[1].u = v[2].u, v[1].v = v[2].v; v[2].u = t.u, v[2].v = t.v; }
    PndV p[4]; for (int i = 0; i < 4; i++) pnd_conv(p + i, v + i);
    const int k = pnd.cull; pnd.cull = 0; pnd_tri_v(p, p + 1, p + 2); pnd_tri_v(p + 2, p + 1, p + 3); pnd.cull = k;
}
static inline void pnd_sprite(const FVtx *p0, const FVtx *p1) { if (!pnd.fill || !pnd_fill_add(p0, p1)) pnd_sprite_out(p0, p1); }

static void pnd_begin_frame(const GeState *g) {
    (void)g;
    if (!pnd.ready) {
        pnd.ready = 1; pnd.hw = pnd_dev_init(); pnd.batch = 1; pnd.su = pnd.sv = 1.0f; pnd.cur = -1;
        const char *e = getenv("YS7_GLOWBIAS"); pnd.glow_bias = e ? (float)atof(e) : PND_GLOW_BIAS;
        e = getenv("YS7_GLOWZ"); pnd.glowz = e ? atoi(e) : 1;       /* 0: glows without the scene's depth (they show through walls); 2: the depth of the whole screen, not of the glows' box */
        e = getenv("YS7_PNDLOD"); pnd.lod = (uint32_t)(int32_t)((e ? atof(e) : -0.5) * 256.0) & 0xFFFFu;
        if (!pnd.hw) { if (posix_memalign((void **)&pnd.mem, 4096, PND_VTX_BYTES) || posix_memalign((void **)&pnd.ring, 4096, PND_RING_N * 4)) abort();
            memset(pnd.mem, 0, PND_VTX_BYTES); memset(pnd.ring, 0, PND_RING_N * 4); pnd.vaddr = PND_VTX_ADDR; }
        e = getenv("YS7_PNDVIEW"); if (e && atoi(e) == 1) pnd_view(1.0f, 1.0f, 80, 104);       /* the PSP's own size, in the middle */
        e = getenv("YS7_PICTURE"); if (e && pnd.vsx == 0.0f && !strcmp(e, "full")) pnd_view(4.0f / 3.0f, 480.0f / 272.0f, 0, 0);     /* full: the whole 4:3 screen, a third too tall; else original: 16:9 with bars */
        if (pnd.vsx == 0.0f) pnd_view(4.0f / 3.0f, 4.0f / 3.0f, 0, 59);     /* 480 x 272 in 640 x 480, bars above and below */
        pnd.s[0] = (struct PndSurf){ .w = 640, .h = 480, .lw = 10, .lh = 9, .copy = PND_SURF_BASE };
    }
    if (pnd.hw) pnd.mem = pnd_dev_frame(&pnd.vaddr);
    pnd.s[0].base = PND_FB_ADDR(pnd.hw ? pnd_dev_fb() : 0); pnd.s[0].fresh = 1; pnd.s[0].drawn = 0;
    pnd.vat = pnd.vbase = 0; pnd.iat = PND_VTX_ROOM; pnd.vn = pnd.in = pnd.cwn = pnd.bytes = 0; pnd.known = 0; pnd.bound[0] = 0; pnd.last = -1; pnd.cur = -1; pnd.zn = 0; pnd.zlost = 0; pnd.wasclear = 0; pnd.batch = pnd.batch >= 65535 ? 1 : pnd.batch + 1;
    uint32_t *w = pnd_words(2); w[0] = (uint32_t)PND_OP_SET_REG << 24 | PND_R_FB_CONFIG; w[1] = 0;      /* no multisampling */
}
/* the frame's end and its fence; returns the bytes the core's memory got */
static uint32_t pnd_end_frame(void) {
    if (pnd.un) pnd_fill_end();
    if (s_snn) pnd_snap_run();
    const int seen = pnd.s[0].drawn;
    if (seen && pnd.cur != 0) { pnd_seg_end(0); pnd_set_fb(pnd.s[0].base, 640, 480, 4096); pnd.cur = 0; }   /* the last part was off screen: an empty one shows the picture */
    pnd_seg_end((uint32_t)seen);
    if (!pnd.hw) { static uint32_t seq; uint32_t *w = pnd_words(3); w[0] = (uint32_t)PND_OP_FENCE << 24; w[1] = 0x31001000u; w[2] = ++seq; }
    pnd_submit(); if (pnd.hw) { pnd_dev_stat.fill_px += pnd.px; pnd.px = 0; pnd_dev_end(pnd.vat, PND_VTX_ROOM, pnd.iat); if (seen) pnd_dev_flip(); }
    pnd.bytes += pnd.vat; if (pnd.bytes > pnd.max_bytes) pnd.max_bytes = pnd.bytes; return pnd.bytes;
}
#endif
