"""patch_fastmem.py (in the runtime copy): guest memory at its own address (-DSR_FASTMEM) and no trace switches. From T3B's patch_rt.sh."""
s = open('recomp.h').read()
a = s.index('static inline uint8_t  sr_r8 (uint32_t a)'); b = s.index('#define MEM_R8(a)')
s = s[:a] + '''#ifdef SR_FASTMEM
#define SR_FH(a) ((uintptr_t)((a) & 0x1FFFFFFFu))
typedef uint8_t sr_u8a __attribute__((may_alias)); typedef uint16_t sr_u16a __attribute__((may_alias));
typedef uint32_t sr_u32a __attribute__((may_alias));
static inline uint8_t  sr_r8 (uint32_t a) { return *(sr_u8a  *)SR_FH(a); }
static inline uint16_t sr_r16(uint32_t a) { return *(sr_u16a *)SR_FH(a); }
static inline uint32_t sr_r32(uint32_t a) { return *(sr_u32a *)SR_FH(a); }
static inline void sr_w8 (uint32_t a, uint8_t  v) { *(sr_u8a  *)SR_FH(a) = v; }
static inline void sr_w16(uint32_t a, uint16_t v) { *(sr_u16a *)SR_FH(a) = v; }
static inline void sr_w32(uint32_t a, uint32_t v) { *(sr_u32a *)SR_FH(a) = v; }
#else
''' + s[a:b] + '#endif\n' + s[b:]
open('recomp.h', 'w').write(s)
