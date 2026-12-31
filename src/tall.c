/* The expanded picture for 4:3 screens (YS7_PICTURE=full): the picture is stretched to 4:3 on output (pnd_out.h), so every 480:272
 * camera sees that much more above and below, and the 3D keeps its shape. The hooks are put in by patches/patch_tall.py.
 *   ys7_tall_y   the game builds all its perspective matrices in f_08928210 and asks here for the vertical scale. Left alone: cameras
 *                of another shape (square textures) and the nearly flat one (0.1 degrees: the title screen, a 2D picture made of 3D)
 *   ys7_tall_w2s the game's one world-to-screen function (f_08927184, f_08927384) has its result. Health bars, damage numbers and
 *                effects need it as it is. The game's logic gets the PSP's own coordinates back: the camera, which keeps the hero in a
 *                band of the screen, and the lock-on, which drops what leaves the screen. So the game plays exactly as in "original".
 * YS7_TALL=<factor>: for tests, this vertical scale whatever the picture mode; 1 = off */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static float s_k;
static float tall_k(void) {
    if (s_k == 0.0f) { const char *e = getenv("YS7_TALL"), *p = getenv("YS7_PICTURE");
        s_k = e ? (float)atof(e) : p && !strcmp(p, "full") ? (4.0f / 3.0f) / (480.0f / 272.0f) : 1.0f; if (!(s_k > 0.1f && s_k <= 1.0f)) s_k = 1.0f; }
    return s_k; }
float ys7_tall_y(float y, float x) {
    const float k = tall_k(); if (k == 1.0f) return y;
    const float r = y / x; return r > 1.74f && r < 1.79f && y < 100.0f ? y * k : y; }
/* ra: the caller; out: x, y in pixels; rect: left, top, right, bottom of the screen */
void ys7_tall_w2s(uint32_t ra, uint32_t out, uint32_t rect) {
    const float k = tall_k(); if (k == 1.0f) return;
    if (!((ra >= 0x08820a00u && ra < 0x08823000u) || (ra >= 0x08839000u && ra < 0x0883a000u) || (ra >= 0x08855000u && ra < 0x08856000u))) return;
    float *o = (float *)(uintptr_t)out; const float *r = (const float *)(uintptr_t)rect, m = (r[1] + r[3]) * 0.5f; o[1] = m + (o[1] - m) / k; }

#include <stdio.h>
#include "tall.h"
/* The flat draws keep their shape as well. Asked by ge.c for every draw, in order, with its box in the PSP's pixels.
 * A picture is flat (title, menus, films, logos) when its first draw is not the scene's 480:272 camera. Films are shown 16:9, in the middle,
 * with bars; title and menus fill the screen, stretched (the user's choice). Else it is the 3D scene with things on top, which the game always draws in this order:
 *   marks at places in the scene (health bars, numbers, names)   each about its own middle, so it stays where it is
 *   the status, lower right                                      stands on the bottom edge
 *   the small map, upper right                                   hangs from the top edge
 *   dialogue, captions, item list, big map                       a dialogue with its portraits on the lower film bar, the rest about the middle
 * Without the status, a framed window comes first: a shop's page, all of it about the middle.
 * What spans the whole width (glow, tints, the film bars) and kept pictures (crossfades) stay as they are.
 * YS7_FLATLOG=<vblank>: every draw of the pictures in the YS7_FLATLEN (4) vblanks from there on, and in all pictures what does not move with its window (SPLIT). YS7_FLAT=0: flat draws stretched, as before */
extern uint64_t sched_vblank_count(void); static int s_log = -1, s_on;
static struct { int kind, phase, low, map, page, marks, mini; } F;      /* kind 0: nothing drawn yet, 1 scene, 2 flat; phase 0 marks, 1 status, 2 on top; low: a dialogue is open; map: the big map is; page: a shop's */
static int s_nw;
void ys7_flat_frame(void) {
    static int n; if (s_log && F.kind == 1 && !F.phase && F.marks > 24 && ++n < 200) fprintf(stderr, "FLAT vb %llu: %d marks and nothing else\n", (unsigned long long)sched_vblank_count(), F.marks);      /* another page like the shop's? */
    memset(&F, 0, sizeof F); s_nw = 0; }
int ys7_flat_on(void) { if (s_log < 0) { const char *e = getenv("YS7_FLATLOG"), *o = getenv("YS7_FLAT"); s_on = tall_k() != 1.0f && !(o && !atoi(o)); s_log = e ? atoi(e) : 0; } return s_on || s_log; }
#define NEAR(v, n, d) ((v) > (n) - (d) && (v) < (n) + (d))
extern int g_mpeg_live __attribute__((weak));
static const char *place(const FlatDraw *f, FlatPlace *o) {
    const float k = tall_k(), mid = 136.0f * (1 - k), low = 272.0f * (1 - k), bar = 256.0f * (1 - k); const int tall3d = f->persp && NEAR(f->ratio, 240.0f / 136.0f * k, 0.03f), flat3d = f->persp && NEAR(f->ratio, 240.0f / 136.0f, 0.03f) && f->p5 >= 100.0f;
    if (f->screen && f->clear && F.kind == 1 && F.phase) ys7_flat_frame();       /* the scene once more in the same picture (a menu opens) */
    if (!f->screen || f->clear || f->type == 0) return NULL;
    if (!F.kind) F.kind = f->persp ? flat3d ? 2 : 1 : f->kept ? 1 : 2;
    if (f->kept) return NULL;
    o->k = o->sk = k; o->b = o->sb = mid;
    if (F.kind == 2) { if (!&g_mpeg_live || !g_mpeg_live) return NULL; if (tall3d) { o->k = 1; o->b = (f->yc - 136.0f) * (k - 1); } return "film"; }
    if (f->persp) { if (!flat3d) return NULL; F.phase = 2; F.map = 1; return "big map"; }
    const float w = f->x1 - f->x0, h = f->y1 - f->y0, own = (f->y0 + f->y1) * 0.5f * (1 - k);
    if (f->x0 <= 0 && f->x1 >= 480) { if (F.phase < 2 && f->tw == 0) F.phase = 2; return NULL; }
    if (f->through && NEAR(f->x0, 406, 1) && NEAR(f->x1, 478, 1) && NEAR(f->y0, 2, 1) && h > 60) F.mini = 1;     /* the small map, its first piece */
    if ((F.phase < 2 || F.mini) && f->x0 >= 400 && f->y1 <= 80 && f->y0 >= 0 && !(f->tw == 0 && f->count == 4)) { if (NEAR(f->x0, 406, 1) && NEAR(f->y1, 18, 1)) F.phase = 2, F.mini = 0; o->b = o->sb = 0; return "map"; }
    const int window = f->through && f->count == 18 && h >= 24;                                                /* a frame of nine pieces; text is 14 high */
    if (window && w >= 400 && h >= 60 && f->y1 >= 240 && !F.page) { F.phase = 2; F.low = 1; }                  /* a dialogue's: to 268 in a town, to 256 above a film bar */
    if (!F.phase && window) F.phase = 2, F.page = 1;                                                           /* before any status */
    if ((F.phase < 1 || F.page) && f->tw == 64 && f->th == 64 && f->through && NEAR(f->y1, 262, 1)) F.phase = 1, F.page = 0;          /* the status starts with the portraits */
    if (F.phase == 1) { if (f->y0 >= 190) { o->b = o->sb = low; return "status"; } F.phase = 2; }              /* indoors: without a small map */
    if (F.phase == 2 && !F.low && !F.page && !F.map && f->x0 >= 420 && f->x1 <= 464 && f->y0 >= 231 && w <= 16 && h <= 16) { o->b = o->sb = low; return "status"; }      /* sparks on the dial, drawn last */
    if (F.page) return "page";
    if (F.phase < 2) { F.marks++; if (h > 40) return "mark, large"; o->b = o->sb = own; return "mark"; }
    if (F.low || (h >= 90 && f->y1 >= 240)) { o->b = o->sb = bar; return "dialogue"; }
    if (F.map && f->y1 <= 24) { o->b = o->sb = 0; return "map name"; }
    return "middle"; }
/* tests: what lies inside a window has to move with it */
static struct { float x0, y0, x1, y1, b; } W[16]; static int s_nw;
static void inside(const FlatDraw *f, const FlatPlace *o, const char *n) {
    static int bad; extern uint64_t sched_vblank_count(void); if (!f->screen || f->clear || f->persp || !f->type || F.kind != 1) return;
    const float b = n ? o->b : 0; if (f->x0 <= 0 && f->x1 >= 480) return;
    for (int i = s_nw - 1; i >= 0; i--) if (f->x0 >= W[i].x0 && f->x1 <= W[i].x1 && f->y0 >= W[i].y0 && f->y1 <= W[i].y1) { if (!NEAR(b, W[i].b, 0.5f) && bad++ < 40)
        fprintf(stderr, "FLAT vb %llu: SPLIT x %.0f..%.0f y %.0f..%.0f (%s, %.1f) in a window %.0f..%.0f y %.0f..%.0f (%.1f)\n", (unsigned long long)sched_vblank_count(), f->x0, f->x1, f->y0, f->y1, n ? n : "as it is", b, W[i].x0, W[i].x1, W[i].y0, W[i].y1, W[i].b); return; }
    if (f->through && f->count == 18 && f->y1 - f->y0 >= 24 && s_nw < 16) { W[s_nw].x0 = f->x0; W[s_nw].y0 = f->y0; W[s_nw].x1 = f->x1; W[s_nw].y1 = f->y1; W[s_nw++].b = b; } }
int ys7_flat(const FlatDraw *f, FlatPlace *o) {
    const char *n = place(f, o);
    if (s_log) { inside(f, o, n); static int len; if (!len) { const char *e = getenv("YS7_FLATLEN"); len = e ? atoi(e) : 4; } const int64_t v = (int64_t)sched_vblank_count(); if (v >= s_log && v < s_log + len)
        fprintf(stderr, "FLAT %lld %s %s%s type %d n %d x %.1f..%.1f y %.1f..%.1f tex %dx%d %08x z%d r %.3f p5 %.2f -> %s\n", (long long)v, f->screen ? "scr" : "off", f->persp ? "3d" : f->through ? "2d" : "ortho", f->clear ? " clear" : "", f->type, f->count, f->x0, f->x1, f->y0, f->y1, f->tw, f->th, f->ta, f->ztest, f->ratio, f->p5, n ? n : "as it is"); }
    return n && s_on; }
