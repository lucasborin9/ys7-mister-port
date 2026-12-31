p='recomp.h'; s=open(p).read()
s=s.replace('''#define SR_YIELD(s) do { if (sr_sched_on && --sr_timeslice <= 0) sr_yield(s); } while (0)''','''#ifdef SR_NOTRACE
#define SR_YIELD(s) do { if (__builtin_expect(--sr_timeslice <= 0, 0)) sr_yield(s); } while (0)
#else
#define SR_YIELD(s) do { if (sr_sched_on && --sr_timeslice <= 0) sr_yield(s); } while (0)
#endif
/* identity prefix (generator/optgen_lm.py) */
static inline __attribute__((always_inline)) void sr_vread_i(float *r, const CpuState *s, const uint8_t *idx, int n) { for (int i = 0; i < n; i++) r[i] = s->v[idx[i]]; }
static inline __attribute__((always_inline)) void sr_vwrite_i(CpuState *s, const uint8_t *idx, const float *d, int n) { for (int i = 0; i < n; i++) s->v[idx[i]] = d[i]; }''')
assert 'sr_vread_i' in s
open(p,'w').write(s)
p='hle.c'; s=open(p).read()
o='''static HleEntry *hle_find(uint32_t nid) {
'''
assert o in s
s=s.replace(o,'''static HleEntry *hle_find_slow(uint32_t nid);
static HleEntry *hle_find(uint32_t nid) {
    static struct { uint32_t nid; HleEntry *e; } c[1024]; const unsigned k = (nid ^ nid >> 13) & 1023;
    if (c[k].e && c[k].nid == nid) return c[k].e;
    HleEntry *e = hle_find_slow(nid); if (e) { c[k].nid = nid; c[k].e = e; } return e;
}
static HleEntry *hle_find_slow(uint32_t nid) {
''')
open(p,'w').write(s)
p='ge.c'; s=open(p).read()
o="    if (s_draw_ws_skip) return;\n"; assert s.count(o)==1
s=s.replace(o,o+"    { extern int ys7_ge_skip; if (ys7_ge_skip) return; }   /* YS7_GEEVERY: timing runs, vertex work on some frames only */\n")
open(p,'w').write(s)
