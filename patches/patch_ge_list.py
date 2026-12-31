#!/usr/bin/env python3
"""patch_ge_list.py: run in the runtime copy after patch_opt.py. Makes the GE list interpreter and the
per-draw overhead cheap: no debug switches, no widescreen, no interpolation data, no CPU-clock calls.
Leaves draw_prim from the ys7_ge_skip line on, and the transform-mode part, as they are."""
def rep(s, a, b, n=1):
    assert s.count(a) == n, (s.count(a), a[:90]); return s.replace(a, b)
def cut(s, a, b, new=''):          # replace from a up to (not including) b
    assert s.count(a) == 1, (s.count(a), a[:90]); i = s.index(a); j = s.index(b, i); return s[:i] + new + s[j:]

s = open('ge.c').read(); tail = s[s.index('/* ---- TRANSFORM-MODE'):s.index('/* Unconditional framebuffer snapshot')]
# debug switches: compile-time off
s = rep(s, 'static int s_stat_on = -1;\n', 'enum { s_stat_on = 0 };\n')
s = rep(s, '    if (s_stat_on < 0) s_stat_on = getenv("SR_GESTAT") ? 1 : 0;\n', '')
s = rep(s, 'static int s_gelog = -1;\nstatic int s_gewatch = -1, s_gewatch_after = -1, s_gewatch_limit = -1;\n',
        'enum { s_gelog = 0, s_gewatch = 0, s_gewatch_after = 0, s_gewatch_limit = 0 };\n')
s = cut(s, '    if (s_gelog < 0) s_gelog = getenv("SR_GEDUMP")', '    int watch_now =')
s = cut(s, '    int watch_now =', '    int idxfmt =', '    const int watch_now = 0;\n')
s = cut(s, '    /* SR_DRAWLOG=<frame>', '    const int watch_now = 0;')
s = rep(s, 'static void texdump_maybe(void) {\n', 'static void texdump_maybe(void) {\n    return;\n')
s = rep(s, '''                             int type, int count) {
    static int on = -1, n = 0;
''', '''                             int type, int count) {
    return;
    static int on = -1, n = 0;
''')
s = rep(s, 'static void trace_mtx_write(const char *name, int cursor, uint32_t data) {\n', 'static void trace_mtx_write(const char *name, int cursor, uint32_t data) {\n    return;\n')
# widescreen dropped: s_draw_ws stays 1, s_draw_ws_skip and ge.ws_clip stay 0
s = cut(s, '    ws_decide(&vf, ge.vaddr', '    draw_info_emit(op, &vf);')
# vertex format: decoded once per format
s = rep(s, '    VFmt vf; decode_vtype(ge.vtype, &vf);\n', '''    static struct { uint32_t vt; int set; VFmt f; } vc[32];
    const unsigned vk = (ge.vtype ^ ge.vtype >> 5 ^ ge.vtype >> 14) & 31;
    if (vc[vk].vt != ge.vtype || !vc[vk].set) { decode_vtype(ge.vtype, &vc[vk].f); vc[vk].vt = ge.vtype; vc[vk].set = 1; }
    const VFmt vf = vc[vk].f;
''')
# draw notice: count only, no matrices (they served frame interpolation)
s = cut(s, '    if (!s_gpu || !s_gpu->draw_begin) return;\n', '/* Transformed vertices of the current triangle draw', '''    if (!s_gpu || !s_gpu->draw_begin) return;
    static GeDrawInfo d;
    d.through = vf->through;
    d.key[0] = ge.vtype; d.key[1] = (op >> 16) & 7; d.key[2] = op & 0xFFFF;
    d.key[3] = ge.tex_enable ? ge.tex_addr : 0; d.key[4] = ge.fbfmt | (ge.fbw << 8);
    s_gpu->draw_begin(&d);
}

''')
# wall_ms() is clock(): a system call per call, for a statistic only
s = rep(s, '''    unsigned long t0 = wall_ms();
    int done = ge_run_list_inner(c);
    s_ge_ms_acc += wall_ms() - t0;
    return done;
''', '    return ge_run_list_inner(c);\n')
# list interpreter
s = rep(s, 'static int ge_run_list_inner(GeListCtx *c) {\n', '''/* The rest of a matrix upload: consecutive words with the same command. Words past the end are dropped,
 * as in the single-word cases. */
static inline uint32_t mtx_run(uint32_t addr, uint32_t stall, uint32_t cmd, float *m, int *num, int lim) {
    int n = *num; uint32_t op;
    while ((addr & 0x0FFFFFFFu) != stall && ((op = MEM_R32(addr)) >> 24) == cmd) {
        if (n < lim) { const uint32_t f = op << 8; memcpy(&m[n], &f, 4); }
        n++; addr += 4;
    }
    *num = n; return addr;
}
static int ge_run_list_inner(GeListCtx *c) {
''')
s = rep(s, 'unsigned long sig=c->sig; unsigned long prims=c->prims;', 'unsigned long prims=c->prims;')
s = rep(s, 'c->pc=addr; c->sig=sig; c->prims=prims;', 'c->pc=addr; c->prims=prims;')
s = rep(s, 'g_ge_list_sig=sig; g_ge_prim_count=prims;', 'g_ge_prim_count=prims;')
s = rep(s, '''    for (int guard=0; guard<(1<<20); guard++) {
        if (c->stall && (addr & 0x0FFFFFFFu) == (c->stall & 0x0FFFFFFFu)) {
''', '''    /* the signal hook runs game code that may move the stall address: reloaded there */
#define GE_STALL() (c->stall ? c->stall & 0x0FFFFFFFu : 0xFFFFFFFFu)
    uint32_t stall = GE_STALL();
    for (int guard=0; guard<(1<<20); guard++) {
        if ((addr & 0x0FFFFFFFu) == stall) {
''')
s = cut(s, '        { extern uint32_t g_ge_ring_op[96], g_ge_ring_pc[96]; extern unsigned g_ge_ring_n;\n          g_ge_ring_op[g_ge_ring_n', '        uint32_t cmd=op>>24', '''        if (!(addr & 31)) __builtin_prefetch(SR_HOST(addr + 96));
''')
s = rep(s, '        sig=sig*1000003ul+op;\n', '')
for a, m, num, lim, cmd in (('ge.bone_num++;', 'ge.bone', 'ge.bone_num', 96, '0x2B'), ('ge.world_num++;', 'ge.world', 'ge.world_num', 12, 'GE_WORLDMATRIXDATA'),
                  ('ge.view_num++;', 'ge.view', 'ge.view_num', 12, 'GE_VIEWMATRIXDATA'), ('ge.proj_num++;', 'ge.proj', 'ge.proj_num', 16, 'GE_PROJMATRIXDATA'),
                  ('ge.tgen_num++;', 'ge.tgen', 'ge.tgen_num', 12, 'GE_TGENMATRIXDATA')):
    s = rep(s, '                ' + a + '\n', '                ' + a + '\n                addr = mtx_run(addr, stall, %s, %s, &%s, %d);\n' % (cmd, m, num, lim))
for n in ('world', 'view', 'proj'): s = rep(s, '                s_stat.mw_%s++;\n' % n, '')
s = rep(s, '                      g_ge_signal_hook(data & 0xFFFF, beh, addr);\n', '                      g_ge_signal_hook(data & 0xFFFF, beh, addr);\n                      stall = GE_STALL();\n')
assert s[s.index('/* ---- TRANSFORM-MODE'):s.index('/* Unconditional framebuffer snapshot')] == tail
assert s.count('    if (s_draw_ws_skip) return;\n    { extern int ys7_ge_skip;') == 1
open('ge.c', 'w').write(s)

s = open('hle.c').read()
s = rep(s, '    if (getenv("SR_GELOG")) fprintf(stderr, "sceGe finish', '    if (0) fprintf(stderr, "sceGe finish')
s = rep(s, '    if (getenv("SR_GEDUMP2")) {', '    if (0) {')
s = rep(s, '    if (!dumped && getenv("SR_GEDUMP")) {', '    if (0) {')
s = rep(s, '    if (getenv("SR_GESIG")) {', '    if (0) {')
# list queue: a bit mask of used slots, so looking up a list does not touch all 32 records
s = cut(s, 'static GeQList *geq_find(uint32_t id) {', '/* GE SIGNAL with a handler', '''static uint32_t s_geq_mask;   /* bit i: s_geq[i].used */
static GeQList *geq_find(uint32_t id) {
    for (uint32_t m = s_geq_mask; m; m &= m - 1) { GeQList *q = &s_geq[__builtin_ctz(m)]; if (q->id == id) return q; }
    return NULL;
}
static GeQList *geq_head(void) {
    GeQList *h = NULL;
    for (uint32_t m = s_geq_mask; m; m &= m - 1) { GeQList *q = &s_geq[__builtin_ctz(m)]; if (!h || q->seq < h->seq) h = q; }
    return h;
}
''')
s = rep(s, '        h->used = 0;\n        ge_finish_callback', '        h->used = 0; s_geq_mask &= ~(1u << (h - s_geq));\n        ge_finish_callback')
s = rep(s, '        q->used = 1;\n        q->seq = at_head', '        q->used = 1; s_geq_mask |= 1u << i;\n        q->seq = at_head')
# already waiting at the stall address: nothing to run
s = rep(s, '        s_ge_sig_cpu = s; s_ge_sig_cbid = h->cbid;\n', '''        if (h->ctx.started && h->ctx.stall && ((h->ctx.pc ^ h->ctx.stall) & 0x0FFFFFFFu) == 0) return;
        s_ge_sig_cpu = s; s_ge_sig_cbid = h->cbid;
''')
open('hle.c', 'w').write(s)
