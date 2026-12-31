/* included by the generated prelude (optgen2.py) before sr_to_w: guest memory and float helpers for registers in locals */
#include <stdint.h>
typedef float sr_fa __attribute__((may_alias));
static inline __attribute__((always_inline)) float sr_i2f(uint32_t i) { float f; memcpy(&f, &i, 4); return f; }
static inline __attribute__((always_inline)) uint32_t sr_f2i(float f) { uint32_t i; memcpy(&i, &f, 4); return i; }
#ifdef __arm__
#define sr_fabs(x) __builtin_fabsf(x)
#define sr_fneg(x) (-(x))
#define sr_fmul(a,b) ((a)*(b))      /* VFP returns the default NaN 0x7fc00000 for inf*0, as the PSP does */
#else
#define sr_fabs(x) sr_i2f(sr_f2i(x) & 0x7FFFFFFFu)
#define sr_fneg(x) sr_i2f(sr_f2i(x) ^ 0x80000000u)
static inline float sr_fmul(float a, float b) { if ((isinf(a) && b == 0.0f) || (isinf(b) && a == 0.0f)) return sr_i2f(0x7fc00000u); return a * b; }
#endif
void sr_poison(CpuState *s, uint64_t lo, uint64_t hi, uint64_t top, uint64_t end);   /* checking build */
static inline float sr_clampi(float x, float lo) { return x < lo ? lo : (x > 1.0f ? 1.0f : x); }
#ifdef SR_FASTMEM
/* guest memory is at its own address, and again at +0x40000000 (patch_game.py), so no masking is needed */
#ifdef SR_KEEPMASK                   /* build switch: mask every address, one memory view, as before */
#define G_P(t,b,o) ((t *)(uintptr_t)(((uint32_t)(b) + (uint32_t)(o)) & 0x1FFFFFFFu))
#else
#define G_P(t,b,o) ((t *)((uint8_t *)(uintptr_t)(uint32_t)(b) + (int32_t)(o)))
#endif
#define G_R8(b,o)  ((uint32_t)*G_P(sr_u8a,b,o))
#define G_R16(b,o) ((uint32_t)*G_P(sr_u16a,b,o))
#define G_R32(b,o) (*G_P(sr_u32a,b,o))
#define G_RF(b,o)  (*G_P(sr_fa,b,o))
#define G_W8(b,o,v)  (*G_P(sr_u8a,b,o) = (uint8_t)(v))
#define G_W16(b,o,v) (*G_P(sr_u16a,b,o) = (uint16_t)(v))
#define G_W32(b,o,v) (*G_P(sr_u32a,b,o) = (v))
#define G_WF(b,o,v)  (*G_P(sr_fa,b,o) = (v))
#else
/* checking build: report addresses other than VRAM/RAM in either view and the cached scratchpad */
void sr_segchk(uint32_t a);
static inline uint32_t G_A(uint32_t a) { if (__builtin_expect((a & ~0x40000000u) - 0x04000000u >= 0x08000000u && a - 0x00010000u >= 0x4000u, 0)) sr_segchk(a); return a; }
#define G_R8(b,o)  ((uint32_t)sr_r8(G_A((b) + (uint32_t)(o))))
#define G_R16(b,o) ((uint32_t)sr_r16(G_A((b) + (uint32_t)(o))))
#define G_R32(b,o) sr_r32(G_A((b) + (uint32_t)(o)))
#define G_RF(b,o)  sr_i2f(sr_r32(G_A((b) + (uint32_t)(o))))
#define G_W8(b,o,v)  sr_w8(G_A((b) + (uint32_t)(o)), (uint8_t)(v))
#define G_W16(b,o,v) sr_w16(G_A((b) + (uint32_t)(o)), (uint16_t)(v))
#define G_W32(b,o,v) sr_w32(G_A((b) + (uint32_t)(o)), (v))
#define G_WF(b,o,v)  sr_w32(G_A((b) + (uint32_t)(o)), sr_f2i(v))
#endif
#undef MEM_R8
#undef MEM_R16
#undef MEM_R32
#undef MEM_W8
#undef MEM_W16
#undef MEM_W32
#define MEM_R8(a)  G_R8(a,0)
#define MEM_R16(a) G_R16(a,0)
#define MEM_R32(a) G_R32(a,0)
#define MEM_RF(a)  G_RF(a,0)
#define MEM_W8(a,v)  G_W8(a,0,v)
#define MEM_W16(a,v) G_W16(a,0,v)
#define MEM_W32(a,v) G_W32(a,0,v)
#define MEM_WF(a,v)  G_WF(a,0,v)
#define SR_YIELD_(s, ...) do { if (__builtin_expect(--sr_timeslice <= 0, 0)) { __VA_ARGS__ sr_yield(s); } } while (0)
/* dispatch as an inline table lookup; anything unusual goes the normal way */
typedef struct { uint32_t key; RecompFn fn; } SrDisp;   /* key = address + 1 */
extern SrDisp sr_dcache[4096];   /* filled by dispatch() */
static inline __attribute__((always_inline)) void SR_DISPATCH(CpuState *s, uint32_t t) {
    const SrDisp *d = &sr_dcache[(t >> 2) & 4095];
    if (__builtin_expect(d->key == t + 1, 1)) d->fn(s); else dispatch(s, t);
}
