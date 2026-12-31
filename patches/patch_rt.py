"""patch_rt.py <copy of the recomp's runtime/src/rt> <this repo's src>: what Ys Seven changes in the runtime (PC bring-up build)."""
import re, shutil, sys
D, SRC = sys.argv[1:3]
def edit(p, rs):
    s = open(f'{D}/{p}', encoding='utf-8').read()
    for a, b in rs:
        assert s.count(a) == 1, (p, s.count(a), a); s = s.replace(a, b)
    open(f'{D}/{p}', 'w', encoding='utf-8').write(s)
shutil.copy(f'{SRC}/hle_ys7.inc', D)
edit('recomp.h', [('extern int g_sr_dbg;\n', 'extern int g_sr_dbg;\n#ifdef SR_NOTRACE\n#define g_sr_dbg 0\n#endif\n')])
edit('hle.c', [('void sr_hle_init(void) {\n    if (s_hle_n) return;\n', '#include "hle_ys7.inc"\nvoid sr_hle_init(void) {\n    if (s_hle_n) return;\n    ys7_register();\n')])
edit('hle.c', [('    extern void sr_hle_init_ext(void);\n', '    ys7_register_late();\n    extern void sr_hle_init_ext(void);\n')])
s = open(f'{D}/hle.c', encoding='utf-8').read()
s, n = re.subn(r'(\nvoid sr_syscall\(CpuState \*s, uint32_t nid\) \{\n)', r'\1    { extern void ys7_syscall(CpuState *, uint32_t); ys7_syscall(s, nid); }\n', s); assert n == 1, n
open(f'{D}/hle.c', 'w', encoding='utf-8').write(s)
s = open(f'{D}/hle.c', encoding='utf-8').read()      # SR_IOLOG: say who opens
s, n = re.subn(r'"Open\(%s\) flags=0x%x\\n", ', r'"Open(%s) flags=0x%x thr %x ra %08x\\n", ', s); assert n == 1, n
i = s.index('"Open(%s) flags=0x%x thr'); j = s.index(');', i); s = s[:j] + ', sched_current_uid(), s->r[31]' + s[j:]
open(f'{D}/hle.c', 'w', encoding='utf-8').write(s)
edit('sched.c', [
('    s_cpu->r[4] = a0;\n    s_cpu->r[31] = 0;\n', '    s_cpu->r[4] = a0; s_cpu->r[5] = s_intr_a1; s_intr_a1 = 0;\n    s_cpu->r[31] = 0;\n'),
('static uint32_t run_interrupt_handler(uint32_t h, uint32_t a0) {\n', 'static uint32_t s_intr_a1;\nstatic uint32_t run_interrupt_handler(uint32_t h, uint32_t a0) {\n'),
('    if (!h) return;\n    if (getenv("SR_PCSAMPLE")) {', '    if (getenv("SR_PCSAMPLE")) {'),
('    run_interrupt_handler(h, sr_vblank_arg());\n', """    (void)h; { extern uint32_t ys7_vbl_handler(int, uint32_t *); for (int i = 0; i < 32; i++) { uint32_t a, f = ys7_vbl_handler(i, &a); if (f) { s_intr_a1 = a; run_interrupt_handler(f, (uint32_t)i); } } }\n""")])
# a refused music track is worth a line in the log: the game only tries again, for ever
edit('atrac_hle.c', [('    if (codec < 0) return (uint32_t)codec;\n    int id = alloc_atrac(codec);', r"""    if (codec < 0) {
        static int n; const uint8_t *b = (const uint8_t *)SR_HOST(buffer);
        if (n++ < 8) {
            fprintf(stderr, "ATRAC refused: buf %08x read %u size %u error %08x, starts", buffer, readSize, bufferSize, (unsigned)codec);
            for (int i = 0; i < 48; i++) fprintf(stderr, " %02x", b[i]);
            fputc('\n', stderr);
        }
        return (uint32_t)codec;
    }
    int id = alloc_atrac(codec);""")])
# "sce_lbn024180_size0x20e6b4": both numbers are hex, with or without 0x (base 0 took the leading zero for octal and read other sectors)
edit('iso.c', [('strtoul(lbn, &e, 0)', 'strtoul(lbn, &e, 16)'), ('strtoul(sz + 5, NULL, 0)', 'strtoul(sz + 5, NULL, 16)')])
# sceMpegAvcDecodeMode {mode, pixel format}: was ignored, pictures always came as 32 bit and ran over this game's 16-bit buffer
edit('mpeg.c', [('uint32_t mpeg_avc_decode(uint32_t mpegAddr,', """uint32_t ys7_AvcDecodeMode(CpuState *s) {
    Mpeg *ctx = mpeg_find(s->r[4]);
    if (!ctx || !sr_inrange(s->r[5])) return (uint32_t)-1;
    const uint32_t f = MEM_R32(s->r[5] + 4);
    if (f <= 3) ctx->pixelMode = (int)f;
    return 0;
}
uint32_t mpeg_avc_decode(uint32_t mpegAddr,""")])
edit('hle.c', [('sr_hle_register(0xa11c7026, "sceMpegAvcDecodeMode", h_ok);', '{ extern uint32_t ys7_AvcDecodeMode(CpuState *); sr_hle_register(0xa11c7026, "sceMpegAvcDecodeMode", ys7_AvcDecodeMode); }')])
# sceKernelStartThread: the kernel copies the argument block onto the new thread's stack; the caller may reuse its own copy at once
edit('sched.c', [('    t->arglen = arglen; t->argp = argp;\n    t->state = TH_READY;\n', """    if (arglen && argp && sr_inrange(argp)) {
        const uint32_t sp = t->sp_init - ((arglen + 15u) & ~15u);
        memmove(SR_HOST(sp), SR_HOST(argp), arglen);
        argp = sp; t->saved.r[29] = sp - 64;
    }
    t->arglen = arglen; t->argp = argp;
    t->state = TH_READY;
""")])
# saves made on a PSP (or by PPSSPP) are encrypted: src/savecrypt.c, with the key from the request
edit('savedata.c', [
("static uint32_t do_load(uint32_t param,", "long save_decrypt(const char *sfo, const char *name, uint8_t *d, long n, const uint8_t *key);\nstatic uint32_t do_load(uint32_t param,"),
("        if (cap && (uint32_t)n > cap) n = (long)cap;\n        size_t rd = dataBuf ? fread(SR_HOST(dataBuf), 1, (size_t)n, f) : 0;\n        fclose(f);\n", """        uint8_t *whole = malloc((size_t)n + 1);
        n = whole ? (long)fread(whole, 1, (size_t)n, f) : 0;
        fclose(f);
        { char sfo[MAX_PATH + 16]; snprintf(sfo, sizeof(sfo), "%s/PARAM.SFO", dir);
          const long p = save_decrypt(sfo, fileName, whole, n, (const uint8_t *)SR_HOST(param + 0x5dc));
          if (p > 0) n = p;
          else if (p < 0) { fprintf(stderr, "savedata: %s is encrypted and could not be read\\n", path); free(whole); return 0x80110306u; } }   /* data broken */
        if (cap && (uint32_t)n > cap) n = (long)cap;
        size_t rd = dataBuf ? (size_t)n : 0;
        if (rd) memcpy(SR_HOST(dataBuf), whole, rd);
        free(whole);
""")])
# YS7_GELOG=<frame>: what each draw of that frame left in its target (use with SR_DRAWLOG=<frame>)
edit('ge.c', [("            case GE_PRIM: prims++; draw_prim(op); break;\n", """            case GE_PRIM: prims++; draw_prim(op); {
                static long lf = -1; if (lf < 0) lf = getenv("YS7_GELOG") ? atol(getenv("YS7_GELOG")) : 0;
                if (lf && s_ge_frame == (uint32_t)lf) {
                    int mr = 0, mg = 0, mb = 0, ma = 0, n = 0, w = ge.fbw < 480 ? (int)ge.fbw : 480, h = ge.fbw < 480 ? 72 : 272;
                    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int r, g, b, a; read_fb_px(x, y, &r, &g, &b, &a);
                        if (r > mr) mr = r; if (g > mg) mg = g; if (b > mb) mb = b; if (a > ma) ma = a; n += (r | g | b) != 0; }
                    fprintf(stderr, "  -> %08x max %d,%d,%d,%d lit %d | scis %d,%d-%d,%d atest %d %06x fix %06x/%06x mask %06x/%02x filter %x wrap %x dither %d | lit %d sep %d upd %d emi %06x amb %06x dif %06x spec %06x/%g scene %06x L0 %d %03x a%06x d%06x s%06x fog %d %06x\\n", ge.fbp, mr, mg, mb, ma, n,
                        ge.scis_x1, ge.scis_y1, ge.scis_x2, ge.scis_y2, ge.atest_enable, ge.atest, ge.blend_fixa, ge.blend_fixb, ge.mask_rgb, ge.mask_alpha, ge.tex_filter, ge.tex_wrap, ge.dither_enable, ge.lighting_enable, ge.light_mode, ge.mat_update, ge.mat_emissive, ge.material, ge.mat_diffuse, ge.mat_specular, ge.spec_coef, ge.amb_color, ge.light_on[0], ge.light_type[0], ge.light_acol[0], ge.light_dcol[0], ge.light_scol[0], ge.fog_enable, ge.fog_color);
                } } break;
""")])
# YS7_FAST=<n>: test runs draw only during the last n vblanks before each YS7_SHOT picture (the game itself runs unchanged)
edit('ge.c', [("static void raster_tri(const Vtx *A, const Vtx *B, const Vtx *C, int persp) {\n", """static int ys7_skip(void) {
    static int n = -1, every; if (n < 0) { const char *a = getenv("YS7_FAST"), *b = getenv("YS7_SHOT"); n = a ? atoi(a) : 0; every = b ? atoi(b) : 0; }
    static long from = -1; if (from < 0) from = getenv("YS7_SHOTFROM") ? atol(getenv("YS7_SHOTFROM")) : 0;
    extern uint64_t sched_vblank_count(void); if ((long)sched_vblank_count() + 40 < from) return 1; if (!n || !every) return 0;
    return (int)(sched_vblank_count() % (unsigned)every) < every - n;
}
static void raster_tri(const Vtx *A, const Vtx *B, const Vtx *C, int persp) {
    if (ys7_skip()) return;
"""), ("static void fill_sprite(const Vtx *p0, const Vtx *p1, int persp) {\n", "static void fill_sprite(const Vtx *p0, const Vtx *p1, int persp) {\n    if (ys7_skip()) return;\n")])
# Separate specular (GE_LIGHTMODE 1): the highlight is added after the texture, not multiplied by it; exponent 0 means factor 1 (PPSSPP
# Software/Lighting.cpp). Ys Seven draws everything this way: without it a cursed character is nearly black instead of green.
edit('ge_shared.h', [("float pcx, pcy, pcz, pcw; } GeVtx;", "float pcx, pcy, pcz, pcw; int sr, sg, sb; /* separate specular */ } GeVtx;")])
edit('ge.c', [
("static void light_vertex(float wx,", "static int s_spec[3];      /* the highlight of the vertex just lit */\nstatic int s_addspec[3];   /* the highlight of the pixel being shaded */\nstatic void light_vertex(float wx,"),
("    for (int i = 0; i < 4; i++) {\n        if (!ge.light_on[i]) continue;\n        int comp =", "    float pr = 0, pg = 0, pb = 0;\n    for (int i = 0; i < 4; i++) {\n        if (!ge.light_on[i]) continue;\n        int comp ="),
("if ((comp & 1) && ndl > 0.0f) {", "if ((comp & 1) && ndl >= 0.0f && nx*lx + ny*ly + nz*lz >= 0.0f) {"),
("if (ndh > 0.0f) {\n                    float s = ge.spec_coef > 0.0f ? powf(ndh, ge.spec_coef) : ndh;", "if (ndh > 0.0f || ge.spec_coef <= 0.0f) {\n                    float s = ge.spec_coef > 0.0f ? powf(ndh, ge.spec_coef) : 1.0f;"),
("r += att*c8f(ge.light_scol[i],0)*msr*s;", "pr += att*c8f(ge.light_scol[i],0)*msr*s;"),
("g += att*c8f(ge.light_scol[i],1)*msg*s;", "pg += att*c8f(ge.light_scol[i],1)*msg*s;"),
("b += att*c8f(ge.light_scol[i],2)*msb*s;", "pb += att*c8f(ge.light_scol[i],2)*msb*s;"),
("    *lr = clamp8((int)(r*255.0f + 0.5f));", "    s_spec[0] = s_spec[1] = s_spec[2] = 0;\n    if (ge.light_mode) { s_spec[0] = clamp8((int)(pr*255.0f + 0.5f)); s_spec[1] = clamp8((int)(pg*255.0f + 0.5f)); s_spec[2] = clamp8((int)(pb*255.0f + 0.5f)); }\n    else { r += pr; g += pg; b += pb; }\n    *lr = clamp8((int)(r*255.0f + 0.5f));"),
("    float cx, cy, cz, cw; float u, v; float fog; int r, g, b, a;\n", "    float cx, cy, cz, cw; float u, v; float fog; int r, g, b, a;\n    int sr, sg, sb;\n"),
("        light_vertex(wx, wy, wz, wnx, wny, wnz, o->r, o->g, o->b, o->a, &o->r, &o->g, &o->b, &o->a);\n    }\n", "        light_vertex(wx, wy, wz, wnx, wny, wnz, o->r, o->g, o->b, o->a, &o->r, &o->g, &o->b, &o->a);\n        o->sr = s_spec[0]; o->sg = s_spec[1]; o->sb = s_spec[2];\n    } else o->sr = o->sg = o->sb = 0;\n"),
("    o->r = c->r; o->g = c->g; o->b = c->b; o->a = c->a;\n    o->pcx = c->pcx;", "    o->r = c->r; o->g = c->g; o->b = c->b; o->a = c->a;\n    o->sr = c->sr; o->sg = c->sg; o->sb = c->sb;\n    o->pcx = c->pcx;"),
("    o->pcx = a->pcx + (b->pcx - a->pcx) * t;\n", "    o->sr = a->sr + (int)((float)(b->sr - a->sr) * t); o->sg = a->sg + (int)((float)(b->sg - a->sg) * t); o->sb = a->sb + (int)((float)(b->sb - a->sb) * t);\n    o->pcx = a->pcx + (b->pcx - a->pcx) * t;\n"),
("    int use_fog  = persp && ge.fog_enable && !ge.clear;\n    s_in3d = persp;\n\n    /* Attribute deltas", "    int use_fog  = persp && ge.fog_enable && !ge.clear;\n    const int spec = persp && ge.lighting_enable && ge.light_mode && !ge.clear;\n    s_in3d = persp;\n\n    /* Attribute deltas"),
("            int sr,sg,sb,sa;\n            if (!shade(u,fv,fog,r,g,b,a,&sr,&sg,&sb,&sa)) continue;\n\n            /* SR_PIXWHO", """            int sr,sg,sb,sa;
            if (spec) { const float w2f = 1.0f - w0f - w1f;
                s_addspec[0] = gouraud ? (int)(VA->sr*w0f + VB->sr*w1f + VC->sr*w2f) : C->sr;
                s_addspec[1] = gouraud ? (int)(VA->sg*w0f + VB->sg*w1f + VC->sg*w2f) : C->sg;
                s_addspec[2] = gouraud ? (int)(VA->sb*w0f + VB->sb*w1f + VC->sb*w2f) : C->sb; }
            const int seen = shade(u,fv,fog,r,g,b,a,&sr,&sg,&sb,&sa);
            s_addspec[0] = s_addspec[1] = s_addspec[2] = 0;
            if (!seen) continue;

            /* SR_PIXWHO"""),
("        r=clamp8(r); g=clamp8(g); b=clamp8(b); a=clamp8(a);\n    } else { r=vr; g=vg; b=vb; a=va; }\n", "        r=clamp8(r); g=clamp8(g); b=clamp8(b); a=clamp8(a);\n    } else { r=vr; g=vg; b=vb; a=va; }\n    r=clamp8(r+s_addspec[0]); g=clamp8(g+s_addspec[1]); b=clamp8(b+s_addspec[2]);\n"),
("static int shade(float u, float fv, int fog,", "static int s_addspec[3];\nstatic int shade(float u, float fv, int fog,"),
])
edit('ge.c', [("                } } break;\n", """                    for (int i = 0; i < 4 && ge.lighting_enable; i++) if (ge.light_on[i]) fprintf(stderr, "  L%d type %03x pos %g,%g,%g amb %06x dif %06x spec %06x att %g,%g,%g\\n", i, ge.light_type[i],
                        ge.light_pos[i][0], ge.light_pos[i][1], ge.light_pos[i][2], ge.light_acol[i], ge.light_dcol[i], ge.light_scol[i], ge.light_att[i][0], ge.light_att[i][1], ge.light_att[i][2]);
                } } break;
""")])
# a light pointing straight away from the viewer: the half vector is zero and becomes (0,0,1), the light still counts (PPSSPP, same file)
edit('ge.c', [("            float hd = sqrtf(hx*hx + hy*hy + hz*hz);\n", "            float hd = sqrtf(hx*hx + hy*hy + hz*hz);\n            if (hd == 0.0f) { hz = 1.0f; hd = 1.0f; }\n")])
# gefast.c's software check: the constant highlight is in its vertex colours, the rasteriser wants it apart
s = open(f'{D}/ge.c', encoding='utf-8').read(); a = 'o[k].a = q[k]->rgba >> 24; }'
if a in s:
    assert s.count(a) == 2; s = s.replace(a, a[:-1] + """ if (ge.lighting_enable && ge.light_mode) { extern uint32_t gefast_hl(void); const uint32_t h = gefast_hl(); o[k].sr = h & 255; o[k].sg = h >> 8 & 255; o[k].sb = h >> 16 & 255;
            o[k].r = o[k].r > o[k].sr ? o[k].r - o[k].sr : 0; o[k].g = o[k].g > o[k].sg ? o[k].g - o[k].sg : 0; o[k].b = o[k].b > o[k].sb ? o[k].b - o[k].sb : 0; } }""")
    open(f'{D}/ge.c', 'w', encoding='utf-8').write(s)
# how long the game's thread slept because it was early: the frame timer at normal speed (perf.c)
edit('sched.c', [('static uint64_t s_idle_us = 0;', 'static uint64_t s_idle_us; uint64_t sched_idle_us(void) { return s_idle_us; }')])
# Vblanks missed while the game was busy: the PSP's come by themselves, and the game takes longer steps then. The runtime dropped them,
# which made a slow scene slow motion. A small delay is carried over and made up by the next picture (a wait for two vblanks that comes
# late finds itself up to two behind, that is no loss yet); whole ones beyond that are delivered at once. More than 4: a load, dropped. YS7_SLOWMO=1: the runtime's way
edit('sched.c', [
('    s_vbl_next += period;\n', """    static int slowmo = -1; if (slowmo < 0) slowmo = getenv("YS7_SLOWMO") != NULL;
    s_vbl_missed = 0; { const double b = ((double)now.QuadPart - s_vbl_next) / period; if (!slowmo && b >= 2.0) { s_vbl_missed = b < 6.0 ? (int)b - 1 : 4; s_vbl_next += period * s_vbl_missed; } }
    s_vbl_next += period;
"""),
('    if ((double)now.QuadPart > s_vbl_next) s_vbl_next =', '    if ((double)now.QuadPart > s_vbl_next + (slowmo ? 0.0 : period)) s_vbl_next ='),
('static void vblank_pace(void) {\n', 'static int s_vbl_missed;\nstatic void vblank_pace(void) {\n'),
('static void deliver_vblank(void) {\n    vblank_pace();\n    s_vbl_count++;\n', 'static void deliver_one(void);\nstatic void deliver_vblank(void) {\n    vblank_pace(); const int n = s_vbl_missed; s_vbl_missed = 0;\n    for (int i = 0; i <= n; i++) deliver_one(); }\nstatic void deliver_one(void) {\n    s_vbl_count++;\n'),
])
# src/gethread.c: the running thread waits for the drawing; vblanks, alarms and threads that are due get their turn
edit('sched.c', [('void sched_preempt_due(void) {\n', 'void sched_poll(void) { if (s_cur >= 0) sr_yield(s_cpu); }\nvoid sched_preempt_due(void) {\n')])
# a thread whose function simply returns has ended too: wake who waits for its end (the game waits for its film reader when a film is skipped)
edit('sched.c', [('        t->state = TH_DORMANT;\n        SwitchToFiber(s_sched_fiber); /* back to scheduler;', '        t->state = TH_DORMANT; sched_wake(t->uid);\n        SwitchToFiber(s_sched_fiber); /* back to scheduler;')])
