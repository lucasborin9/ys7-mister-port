# ge.c: with the expanded picture flat draws go elsewhere on the screen (src/tall.c, ys7_flat). Run in the runtime copy's folder, after patch_ge_fast.py.
p='ge.c'; s=open(p).read()
def r(a,b):
    global s
    assert s.count(a)==1,(s.count(a),a); s=s.replace(a,b)
r("static void load_vtx(uint32_t addr, const VFmt *vf, Vtx *o) {\n    float pz; read_pos(addr, vf, &o->x, &o->y, &pz);\n",
  "float g_flat_k = 1.0f, g_flat_b;\nstatic void load_vtx(uint32_t addr, const VFmt *vf, Vtx *o) {\n    float pz; read_pos(addr, vf, &o->x, &o->y, &pz); o->y = o->y * g_flat_k + g_flat_b;\n")
r("static void draw_prim(uint32_t op) { s_fast_cmp = 0; draw_prim_in(op);", '''#include "tall.h"
/* 1: the draw is flat and ys7_flat wants it elsewhere: y * g_flat_k + g_flat_b, by the vertices or by the viewport */
static int flat_place(uint32_t op) {
    const int type = op >> 16 & 7, count = op & 0xFFFF, idx = ge.vtype >> 11 & 3; if (!count || type > 6) return 0;
    FlatDraw f; f.type = type; f.count = count; f.screen = ge.fbw == 512 && (ge.fbp & 0xFFFFFF) < 0x110000; f.clear = ge.clear != 0; f.tw = ge.tex_enable ? ge.tex_w : 0; f.th = ge.tex_enable ? ge.tex_h : 0; f.ta = ge.tex_enable ? ge.tex_addr : 0;
    f.kept = 0; if (f.tw && !ge.tex_swizzle && ge.tex_bufw == 512 && ge.tex_fmt <= 2 && !(ge.tex_addr & 3) && sr_inrange(ge.tex_addr)) { const uint32_t v = MEM_R32(ge.tex_addr); f.kept = (v & 0x78000000u) == 0x28000000u && ((MEM_R32(ge.tex_addr + 4) ^ v) & 0x7FFF7FFFu) == 1; }
    f.ztest = ge.ztest_enable != 0; f.persp = 0; f.ratio = f.p5 = 0;
    VFmt vf; decode_vtype(ge.vtype, &vf); f.through = vf.through; f.x0 = f.y0 = 1e9f; f.x1 = f.y1 = -1e9f;
    if (!vf.through && fabsf(ge.proj[15]) < 1e-6f) { f.persp = 1; f.ratio = ge.proj[0] != 0.0f ? fabsf(ge.proj[5] / ge.proj[0]) : 0.0f; f.p5 = fabsf(ge.proj[5]); }
    const float xs = decode_float24(ge.viewport_raw[0]), ys = decode_float24(ge.viewport_raw[1]), oy = (float)(ge.offsety & 0xFFFF) / 16.0f, xc = decode_float24(ge.viewport_raw[3]) - (float)(ge.offsetx & 0xFFFF) / 16.0f, yc = decode_float24(ge.viewport_raw[4]); f.yc = yc - oy;
    if (!f.persp) for (int i = 0; i < count; i++) { const uint32_t a = prim_vtx_addr(ge.vaddr, ge.iaddr, idx, i, vf.stride); float x, y, z;
        if (vf.through) read_pos(a, &vf, &x, &y, &z); else { ws_clip_x(a, &vf, &x, &y); x = x * xs + xc; y = y * ys + yc - oy; }
        f.x0 = fminf(f.x0, x); f.x1 = fmaxf(f.x1, x); f.y0 = fminf(f.y0, y); f.y1 = fmaxf(f.y1, y); }
    FlatPlace o; if (!ys7_flat(&f, &o)) return 0; const float k = o.k, b = o.b;
    { const float t = (float)ge.scis_y1 * o.sk + o.sb, u = (float)(ge.scis_y2 + 1) * o.sk + o.sb; ge.scis_y1 = (int)floorf(t + 0.5f); ge.scis_y2 = (int)floorf(u + 0.5f) - 1; }
    if (vf.through) { g_flat_k = k; g_flat_b = b; return 1; }
    const float v[2] = { ys * k, (yc - oy) * k + b + oy }; uint32_t u[2]; memcpy(u, v, 8);
    ge.viewport_raw[1] = (u[0] + 128) >> 8; ge.viewport_raw[4] = (u[1] + 128) >> 8; return 1;
}
static void draw_prim(uint32_t op) {
    const uint32_t v1 = ge.viewport_raw[1], v4 = ge.viewport_raw[4]; const int s1 = ge.scis_y1, s2 = ge.scis_y2, flat = ys7_flat_on() && flat_place(op);
    s_fast_cmp = 0; draw_prim_in(op);
    if (flat) { ge.viewport_raw[1] = v1; ge.viewport_raw[4] = v4; ge.scis_y1 = s1; ge.scis_y2 = s2; g_flat_k = 1.0f; g_flat_b = 0.0f; }
   ''')
open(p,'w').write(s)
