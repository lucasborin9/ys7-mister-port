# graphics on the second core: hooks for src/gethread.c (after ge_list and ge_fast)
s=open('hle.c').read()
def r(a,b,n=1):
    global s
    assert s.count(a)==n,(a,s.count(a)); s=s.replace(a,b)
r("        int done = ge_run_ctx(&h->ctx);","        extern int g_gethread, ge_thread_scan(GeListCtx *, int); int done = g_gethread ? ge_thread_scan(&h->ctx, (int)(h - s_geq)) : ge_run_ctx(&h->ctx);")
r("        q->ctx.stall = stall;\n","        q->ctx.stall = stall; { extern int g_gethread; extern void ge_thread_list(uint32_t); if (g_gethread) ge_thread_list(list); }\n")
r("static uint32_t h_DmacMemcpy(CpuState *s) {\n","static uint32_t h_DmacMemcpy(CpuState *s) {\n    { extern void ge_thread_drain(void); if ((A0 & 0x0F000000u) == 0x04000000u || (A1 & 0x0F000000u) == 0x04000000u) ge_thread_drain(); }\n")
r("    sr_gpu_vram_dirty(dst, n);   /* DMA into","    { extern void ys7_dma(uint32_t, uint32_t, uint32_t) __attribute__((weak)); if (ys7_dma) ys7_dma(dst, src, n); }\n    sr_gpu_vram_dirty(dst, n);   /* DMA into")
r("static uint32_t h_IoRead(CpuState *s) {\n","static uint32_t h_IoRead(CpuState *s) {\n    { extern void ge_thread_drain(void); ge_thread_drain(); }\n")
r("static uint32_t h_GeDrawSync(CpuState *s) { (void)s; return 0; }","static uint32_t h_GeDrawSync(CpuState *s) { extern void ge_thread_sync(int, uint32_t); if (!A0) ge_thread_sync(0, s->r[31]); return 0; }")
r("static uint32_t h_GeListSync(CpuState *s) {\n","static uint32_t h_GeListSync(CpuState *s) {\n    { extern void ge_thread_sync(int, uint32_t); if (!A1) ge_thread_sync(1, A0); }\n")
a="static uint32_t h_GeListEnQueue(CpuState *s) {"
r(a,a+" { extern void ge_thread_sync(int, uint32_t); ge_thread_sync(2, 0); }")
open('hle.c','w').write(s)
s=open('ge.c').read()
r("if (beh >= 1 && beh <= 3 && g_ge_signal_hook) {","extern int g_gethread; if (beh >= 1 && beh <= 3 && g_ge_signal_hook && !g_gethread) {   /* with two cores the game's core already did */")
open('ge.c','w').write(s)
