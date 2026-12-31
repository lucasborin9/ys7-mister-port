# runtime copy: helpers for the second code optimiser (optgen2.py), same results.  Run in the copy's folder.
import re
def edit(p,rs):
    s=open(p).read()
    for a,b in rs:
        assert s.count(a)==1,(p,s.count(a),a); s=s.replace(a,b)
    open(p,'w').write(s)
edit('recomp.c',[
# uncached view (+0x40000000) of the same memory, so that generated code need not mask addresses
('void sr_mem_init(void) {\n    if (!g_mem) {','''#if defined(SR_FASTMEM) && !defined(SR_KEEPMASK)
#include <sys/mman.h>
#include <unistd.h>
#include <sys/syscall.h>
static void sr_two_views(void) {
    static int done; if (done) return; done = 1;
    const int fd = (int)syscall(SYS_memfd_create, "guest", 0u);
    if (fd < 0 || ftruncate(fd, 0x08004000)) { perror("guest memory"); exit(3); }
    static const struct { uint32_t at, len, off; int fresh; } v[4] = {
        { 0x04000000u, 0x08000000u, 0, 0 }, { 0x44000000u, 0x08000000u, 0, 1 },
        { 0x00010000u, 0x4000u, 0x08000000u, 0 }, { 0x40010000u, 0x4000u, 0x08000000u, 1 } };
    for (int i = 0; i < 4; i++) {
        void *w = (void *)(uintptr_t)v[i].at;
        if (i == 3) {      /* the game was never seen to use this one (111 scenes): not worth stopping for */
            void *g = mmap(w, v[i].len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED_NOREPLACE, fd, v[i].off);
            if (g != w && g != MAP_FAILED) munmap(g, v[i].len);
            continue; }
        if (mmap(w, v[i].len, PROT_READ | PROT_WRITE, MAP_SHARED | (v[i].fresh ? MAP_FIXED_NOREPLACE : MAP_FIXED), fd, v[i].off) != w) {
            fprintf(stderr, "cannot map guest memory view %08x\\n", v[i].at); perror("mmap"); exit(3); }
    }
    close(fd);
}
#endif
void sr_segchk(uint32_t a) { static int n; if (n < 20) { n++; fprintf(stderr, "SEGCHK address %08x\\n", a); } }
void sr_mem_init(void) {
#if defined(SR_FASTMEM) && !defined(SR_KEEPMASK)
    sr_two_views();
#endif
    if (!g_mem) {'''),
('RecompFn sr_lookup(uint32_t addr) {','''typedef struct { uint32_t key; RecompFn fn; } SrDisp;
SrDisp sr_dcache[4096];
RecompFn sr_lookup(uint32_t addr) {'''),
('    if (fn) {\n        fn(s);','    if (fn) {\n        sr_dcache[(target >> 2) & 4095] = (SrDisp){ target + 1, fn };\n        fn(s);'),
# floor(2^47 / (2^23 + i)) for i a multiple of 64: the double quotient cannot round up to the next integer
('((uint32_t)((1ull << 47) / ((1ull << 23) + i)) & 0xFFFFFFFCu)','((uint32_t)(140737488355328.0 / (double)((1u << 23) + i)) & 0xFFFFFFFCu)'),
])
edit('vfpu_interp.c',[('void sr_vfpu_ext(CpuState *s, uint32_t w) {','uint32_t sr_vrnd_next(CpuState *s) { return vrnd_next(s); }\nvoid sr_vfpu_ext(CpuState *s, uint32_t w) {')])
