/* A safety net on the ARM: vldr, vstr, ldrd, strd, ldm, stm, vldm and vstm raise a bus error on an address that is no multiple
 * of four, where the PSP code or the PC build gets away with it. The access is done here byte-wise and the program goes on; each
 * place is logged once. Thumb code only (all of the port). */
#ifdef __arm__
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <ucontext.h>
unsigned long ys7_misaligned_n;
static uint32_t rd(uint32_t a) { const volatile uint8_t *p = (void *)(uintptr_t)a; return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr(uint32_t a, uint32_t v) { volatile uint8_t *p = (void *)(uintptr_t)a; p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
/* 1: done, the context stands behind the instruction */
int ys7_misaligned(void *uc) {
    ucontext_t *u = uc; mcontext_t *m = &u->uc_mcontext; if (!(m->arm_cpsr & 0x20)) return 0;
    unsigned long *r = &m->arm_r0; const uint32_t pc = (uint32_t)m->arm_pc & ~1u; const uint16_t h = *(uint16_t *)(uintptr_t)pc, k = *(uint16_t *)(uintptr_t)(pc + 2); uint32_t len = 4, a; const unsigned n = h & 15, L = h >> 4 & 1, W = h >> 5 & 1, U = h >> 7 & 1, PP = h >> 8 & 1;
    uint32_t *f = NULL; { uint32_t *q = (uint32_t *)u->uc_regspace; if (q[0] == 0x56465001) f = q + 2; }
    if ((h & 0xF000) == 0xC000) {                                                     /* ldm/stm, 16 bits */
        const unsigned b = h >> 8 & 7, l = h >> 11 & 1, list = h & 255; a = r[b]; for (int i = 0; i < 8; i++) if (list >> i & 1) { if (l) { const uint32_t v = rd(a); if (i != (int)b) r[i] = v; else r[b] = v; } else wr(a, r[i]); a += 4; }
        if (!(l && list >> b & 1)) r[b] = a; len = 2; }
    else if (n == 15 && (h & 0xEC00) == 0xEC00) return 0;                            /* beside the code: always aligned */
    else if ((h & 0xFF20) == 0xED00 && (k & 0x0E00) == 0x0A00 || (h & 0xFF20) == 0xED80 && (k & 0x0E00) == 0x0A00) {   /* vldr, vstr */
        if (!f) return 0; const int dbl = k >> 8 & 1; const unsigned D = h >> 6 & 1, vd = k >> 12; const unsigned s = dbl ? (D << 4 | vd) * 2 : vd << 1 | D; a = r[n] + (U ? 1 : -1) * (int)((k & 255) * 4);
        for (int i = 0; i <= dbl; i++) if (L) f[s + (unsigned)i] = rd(a + 4 * (unsigned)i); else wr(a + 4 * (unsigned)i, f[s + (unsigned)i]); }
    else if ((h & 0xFE00) == 0xEC00 && (k & 0x0E00) == 0x0A00 && (PP != U)) {        /* vldm/vstm: up, or down with the base written back */
        if (!f || (!U && !W)) return 0; const int dbl = k >> 8 & 1; const unsigned D = h >> 6 & 1, vd = k >> 12, c = k & (dbl ? 254 : 255); const unsigned s = dbl ? (D << 4 | vd) * 2 : vd << 1 | D; a = U ? r[n] : r[n] - 4 * (k & 255); if (s + c > 64) return 0;
        for (unsigned i = 0; i < c; i++) if (L) f[s + i] = rd(a + 4 * i); else wr(a + 4 * i, f[s + i]);
        if (W) r[n] = U ? r[n] + 4 * (k & 255) : a; }
    else if ((h & 0xFE40) == 0xE840 && (PP || W)) {                                  /* ldrd, strd */
        const uint32_t o = r[n] + (U ? 1 : -1) * (int)((k & 255) * 4); a = PP ? o : r[n]; const unsigned t = k >> 12, t2 = k >> 8 & 15; if (n == 15) return 0;
        if (L) { const uint32_t x = rd(a), y = rd(a + 4); if (W) r[n] = o; r[t] = x; r[t2] = y; } else { wr(a, r[t]); wr(a + 4, r[t2]); if (W) r[n] = o; } }
    else if ((h & 0xFFC0) == 0xE880 || (h & 0xFFC0) == 0xE900) {                     /* ldm/stm, 32 bits */
        int c = __builtin_popcount(k); if (k & 0x8000) return 0; const uint32_t base = r[n], end = PP ? base - 4u * (unsigned)c : base + 4u * (unsigned)c; a = PP ? end : base;
        for (int i = 0; i < 15; i++) if (k >> i & 1) { if (L) { const uint32_t v = rd(a); if (i == (int)n) { r[i] = v; } else r[i] = v; } else wr(a, i == (int)n ? base : r[i]); a += 4; }
        if (W) r[n] = end; }
    else return 0;
    m->arm_pc = pc + len;
    { uint32_t c = m->arm_cpsr, it = (c >> 25 & 3) | (c >> 8 & 0xFC); if (it) { it = (it & 7) ? (it & 0xE0) | (it << 1 & 0x1F) : 0; c = (c & ~0x0600FC00u) | (it & 3) << 25 | (it & 0xFC) << 8; m->arm_cpsr = c; } }
    { extern char __executable_start; static uint32_t seen[32]; static unsigned ns; unsigned i = 0; ys7_misaligned_n++; while (i < ns && seen[i] != pc) i++; if (i == ns && ns < 32) { seen[ns++] = pc; fprintf(stderr, "misaligned access at pc +0x%lx, done by hand (%04x %04x)\n", (unsigned long)(pc - (uintptr_t)&__executable_start), h, k); } }
    return 1; }
#else
int ys7_misaligned(void *uc) { (void)uc; return 0; }
#endif
