/* after sr_to_w_ref: float to integer.  Truncation, the common one, is a single instruction on ARM */
#ifdef __arm__
static inline __attribute__((always_inline)) uint32_t sr_to_w(float x, uint32_t fn) {
    if (fn != 0x0D) return sr_to_w_ref(x, fn);
    if (__builtin_expect(x != x, 0)) return 0x7FFFFFFFu;
    float r; __asm__("vcvt.s32.f32 %0, %1" : "=t"(r) : "t"(x)); return sr_f2i(r);   /* saturates like the PSP */
}
#else
#define sr_to_w sr_to_w_ref
#endif
