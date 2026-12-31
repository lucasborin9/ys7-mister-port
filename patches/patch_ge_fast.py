p='ge.c'; s=open(p).read()
a="    dump_xform_debug(vbase, ibase, idxfmt, &vf, type, count);\n"; assert s.count(a)==1
s=s.replace(a,'''    { extern int ge_fast_draw(int, int, uint32_t, uint32_t, int); extern int gefast_cmp_on(void); extern void gefast_cmp_begin(void), gefast_cmp_mid(void);
      if (gefast_cmp_on()) gefast_cmp_begin();
      if (ge_fast_draw(type, count, vbase, ibase, idxfmt)) { if (!gefast_cmp_on()) return; gefast_cmp_mid(); s_fast_cmp = 1; } }
'''+a)
# comparison end: wrap draw_prim
a="static void draw_prim(uint32_t op) {\n"; assert s.count(a)==1
s=s.replace(a,"static int s_fast_cmp;\nstatic void draw_prim_in(uint32_t op);\nstatic void draw_prim(uint32_t op) { s_fast_cmp = 0; draw_prim_in(op); if (s_fast_cmp) { extern void gefast_cmp_end(uint32_t); gefast_cmp_end(ge.vtype); } }\nstatic void draw_prim_in(uint32_t op) {\n")
a="/* Unconditional framebuffer snapshot (no \"best frame\" gating) for SR_FBSNAP. */\n"; assert s.count(a)==1
s=s.replace(a,'''/* gefast.c: one triangle that crosses the near plane, through the exact path; and its output into the software rasteriser */
#include "../../port/src/fvtx.h"
void ge_slow_tri(const uint32_t ad[3], int flip) {
    VFmt vf; decode_vtype(ge.vtype, &vf); CVtx cv[3], cl[4];
    for (int k = 0; k < 3; k++) transform_vtx_clip(ad[k], &vf, &cv[k]);
    if (flip) { CVtx t = cv[0]; cv[0] = cv[1]; cv[1] = t; }
    if (cv[0].oor || cv[1].oor || cv[2].oor || (cv[0].cw < 0.0f && cv[1].cw < 0.0f && cv[2].cw < 0.0f)) return;
    const int zp = cv[0].ozp + cv[1].ozp + cv[2].ozp, zn = cv[0].ozn + cv[1].ozn + cv[2].ozn;
    if ((!ge.depth_clip && zp + zn > 0) || zp >= 3 || zn >= 3) return;
    const int in = (clip_d_nearz(&cv[0]) >= 0.0f) + (clip_d_nearz(&cv[1]) >= 0.0f) + (clip_d_nearz(&cv[2]) >= 0.0f);
    Vtx p[4]; int bad[4];
    if (in == 3) { if (!(cv[0].cw > NEAR_W && cv[1].cw > NEAR_W && cv[2].cw > NEAR_W)) return;
        for (int k = 0; k < 3; k++) project_cvtx(&cv[k], &p[k]);
        raster_tri(&p[0], &p[1], &p[2], 1); return; }
    if (!in) return;
    const int m = clip_poly_near(cv, 3, cl);
    for (int k = 0; k < m && k < 4; k++) { bad[k] = (cl[k].cw <= NEAR_W) || clip_vtx_out_of_range(&cl[k]); if (!bad[k]) project_cvtx(&cl[k], &p[k]); }
    for (int k = 2; k < m && k < 4; k++) if (!bad[0] && !bad[k-1] && !bad[k]) raster_tri(&p[0], &p[k-1], &p[k], 1);
}
void ge_soft_tri(const FVtx *a, const FVtx *b, const FVtx *c) { const FVtx *q[3] = { a, b, c }; Vtx o[3]; memset(o, 0, sizeof o);
    for (int k = 0; k < 3; k++) { o[k].x = q[k]->x; o[k].y = q[k]->y; o[k].z = q[k]->z; o[k].rw = q[k]->rw; o[k].u = q[k]->u * q[k]->rw; o[k].v = q[k]->v * q[k]->rw; o[k].fog = q[k]->fog;
        o[k].r = q[k]->rgba & 255; o[k].g = q[k]->rgba >> 8 & 255; o[k].b = q[k]->rgba >> 16 & 255; o[k].a = q[k]->rgba >> 24; }
    raster_tri(&o[0], &o[1], &o[2], 1); }
void ge_soft_sprite(const FVtx *a, const FVtx *b) { const FVtx *q[2] = { a, b }; Vtx o[2]; memset(o, 0, sizeof o);
    for (int k = 0; k < 2; k++) { o[k].x = q[k]->x; o[k].y = q[k]->y; o[k].z = q[k]->z; o[k].rw = q[k]->rw; o[k].u = q[k]->u * q[k]->rw; o[k].v = q[k]->v * q[k]->rw; o[k].fog = q[k]->fog;
        o[k].r = q[k]->rgba & 255; o[k].g = q[k]->rgba >> 8 & 255; o[k].b = q[k]->rgba >> 16 & 255; o[k].a = q[k]->rgba >> 24; }
    fill_sprite(&o[0], &o[1], 1); }
'''.replace('../../port/src/fvtx.h','fvtx.h')+a)
open(p,'w').write(s)
