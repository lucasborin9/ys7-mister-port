/* input.c - the player's side: controller and keyboard to the PSP's buttons, the save list, messages and the end of the
 * program. All of it on the game's thread. Without a controller every function answers as the stand-ins
 * in stubs.c did, so runs with a scripted pad (YS7_PAD) or none do not change.
 *   YS7_SETTINGS=<file>  the settings (options.txt; the defaults without it)
 *   YS7_PADLIVE=1        the controller as well as a script;  =0 never
 *   YS7_PADSIM=<file>    tests: a made-up core block filled from lines "<read> <type> <payload hex>"; every read is a
 *                        vblank, or a turn of the save list */
#include "recomp.h"
#include "ge_shared.h"
#include "pnd_pad.h"
#include "pgf.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define V_LU 0x10000u                            /* beyond the PSP's 16 bits: the left stick from buttons or keys */
#define V_LD 0x20000u
#define V_LL 0x40000u
#define V_LR 0x80000u
#define V_QUIT 0x200000u
static const struct { const char *n; uint32_t b; } s_act[] = { { "none", 0 }, { "select", 1 }, { "start", 8 }, { "up", 0x10 }, { "right", 0x20 }, { "down", 0x40 }, { "left", 0x80 }, { "l", 0x100 }, { "r", 0x200 },
    { "triangle", 0x1000 }, { "circle", 0x2000 }, { "cross", 0x4000 }, { "square", 0x8000 }, { "move_up", V_LU }, { "move_down", V_LD }, { "move_left", V_LL }, { "move_right", V_LR }, { "quit", V_QUIT } };
static const char *const s_btn[PB_N] = { "right", "left", "down", "up", "a", "b", "x", "y", "l", "r", "select", "start", "l2", "r2", "l3", "r3" };
static uint32_t s_map[PB_N] = { 0x20, 0x80, 0x40, 0x10, 0x2000, 0x4000, 0x1000, 0x8000, 0x100, 0x200, 1, 8, 0x100, 0x200, 0, 0 };   /* A right, B below, X above, Y left */
/* keys: set 2 codes, + 0x100 after E0 */
static const struct { const char *n; uint16_t c; uint32_t b; } s_key[] = {
    { "w", 0x1D, V_LU }, { "s", 0x1B, V_LD }, { "a", 0x1C, V_LL }, { "d", 0x23, V_LR }, { "up", 0x175, 0x10 }, { "down", 0x172, 0x40 }, { "left", 0x16B, 0x80 }, { "right", 0x174, 0x20 },
    { "enter", 0x5A, 8 }, { "backspace", 0x66, 1 }, { "k", 0x42, 0x4000 }, { "l", 0x4B, 0x2000 }, { "i", 0x43, 0x1000 }, { "j", 0x3B, 0x8000 }, { "q", 0x15, 0x100 }, { "e", 0x24, 0x200 }, { "f10", 0x09, V_QUIT },
    { "space", 0x29, 0x4000 }, { "tab", 0x0D, 0 }, { "escape", 0x76, 0 }, { "lshift", 0x12, 0 }, { "rshift", 0x59, 0 }, { "lctrl", 0x14, 0 }, { "rctrl", 0x114, 0 }, { "lalt", 0x11, 0 }, { "ralt", 0x111, 0 },
    { "b", 0x32, 0 }, { "c", 0x21, 0 }, { "f", 0x2B, 0 }, { "g", 0x34, 0 }, { "h", 0x33, 0 }, { "m", 0x3A, 0 }, { "n", 0x31, 0 }, { "o", 0x44, 0 }, { "p", 0x4D, 0 }, { "r", 0x2D, 0 }, { "t", 0x2C, 0 }, { "u", 0x3C, 0 }, { "v", 0x2A, 0 }, { "x", 0x22, 0 }, { "y", 0x35, 0 }, { "z", 0x1A, 0 },
    { "0", 0x45, 0 }, { "1", 0x16, 0 }, { "2", 0x1E, 0 }, { "3", 0x26, 0 }, { "4", 0x25, 0 }, { "5", 0x2E, 0 }, { "6", 0x36, 0 }, { "7", 0x3D, 0 }, { "8", 0x3E, 0 }, { "9", 0x46, 0 } };
#define COUNT(a) (sizeof(a) / sizeof *(a))
enum { RS_OFF, RS_DPAD };
static int s_dead = 16, s_rs = RS_OFF, s_dpad_moves, s_keys = 1, s_skip = -1; static uint32_t s_quit; static double s_quit_s = 1.5;

static int action(const char *v, uint32_t *b) {   /* names with + between them */
    char t[128]; snprintf(t, sizeof t, "%s", v); uint32_t r = 0;
    for (char *q, *p = strtok_r(t, "+", &q); p; p = strtok_r(NULL, "+", &q)) { size_t i = 0; while (i < COUNT(s_act) && strcasecmp(p, s_act[i].n)) i++; if (i == COUNT(s_act)) return 0; r |= s_act[i].b; }
    *b = r; return 1; }
static void settings(const char *path) {
    for (size_t i = 0; i < COUNT(s_key); i++) pnd_pad_keymap[s_key[i].c] = s_key[i].b;
    FILE *f = path && *path ? fopen(path, "r") : NULL; char l[256]; int n = 0;
    while (f && fgets(l, sizeof l, f)) {
        n++; l[strcspn(l, "#\r\n")] = 0; char k[64], v[128]; if (sscanf(l, " %63[^= \t] = %127[^ \t]", k, v) != 2) { if (l[strspn(l, " \t")]) fprintf(stderr, "settings line %d: not understood\n", n); continue; }
        int ok = 1; const int on = atoi(v) != 0;
        if (!strncasecmp(k, "key_", 4)) { size_t i = 0; while (i < COUNT(s_key) && strcasecmp(k + 4, s_key[i].n)) i++; ok = i < COUNT(s_key) && action(v, &pnd_pad_keymap[s_key[i].c]); }
        else if (!strcasecmp(k, "deadzone")) { s_dead = atoi(v); if (s_dead < 0) s_dead = 0; if (s_dead > 100) s_dead = 100; }
        else if (!strcasecmp(k, "right_stick")) { if (!strcasecmp(v, "dpad")) s_rs = RS_DPAD; else if (!strcasecmp(v, "off")) s_rs = RS_OFF; else ok = 0; }
        else if (!strcasecmp(k, "dpad_moves")) s_dpad_moves = on;
        else if (!strcasecmp(k, "keyboard")) s_keys = on;
        else if (!strcasecmp(k, "skip_intro")) s_skip = on;
        else if (!strcasecmp(k, "picture")) { ok = !strcasecmp(v, "original") || !strcasecmp(v, "full"); if (ok) setenv("YS7_PICTURE", !strcasecmp(v, "full") ? "full" : "original", 0); }
        else if (!strcasecmp(k, "quit_seconds")) { s_quit_s = atof(v); if (!(s_quit_s >= 0.1)) s_quit_s = 0.1; }
        else if (!strcasecmp(k, "quit")) ok = action(v, &s_quit);
        else { int i = 0; while (i < PB_N && strcasecmp(k, s_btn[i])) i++; ok = i < PB_N && action(v, &s_map[i]); }
        if (!ok) fprintf(stderr, "settings line %d: %s=%s not understood\n", n, k, v);
    }
    if (f) fclose(f);
    if (!s_keys) memset(pnd_pad_keymap, 0, sizeof pnd_pad_keymap);
}

/* ---- the made-up core (tests) ---- */
static uint32_t *s_sim; static FILE *s_simf; static unsigned long s_reads, s_at; static uint32_t s_simt, s_simp; static int s_simhave;
static void sim_feed(void) {
    for (;;) {
        if (!s_simhave) { char l[128]; do { if (!s_simf || !fgets(l, sizeof l, s_simf)) return; } while (sscanf(l, "%lu %u %x", &s_at, &s_simt, &s_simp) != 3); s_simhave = 1; }
        if (s_at > s_reads) return;
        uint32_t *c = s_sim, i = c[0x2000 / 4], *e = c + 0x2800 / 4 + 2 * (i & 255); e[0] = s_simp; e[1] = i << 16 | s_simt << 12; c[0x2000 / 4] = i + 1; s_simhave = 0; } }

/* ---- reading ---- */
int s_live = -1; static PndPad s_p; static uint32_t s_now, s_block; static int s_lx, s_ly;
uint32_t in_fb, in_stride; int in_fmt;            /* the picture shown last (stubs.c, gui_present) */
void ys7_exit(int code); int ys7_stopping(void);
static uint64_t us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000; }
static int turbo(void) { static int t = -1; if (t < 0) t = getenv("SR_NOVBPACE") != NULL; return t; }
__attribute__((constructor)) static void early(void) { const char *e = getenv("YS7_SETTINGS"); if (e) settings(e); }     /* before anything looks at YS7_PICTURE */
static int live(void) {
    if (s_live >= 0) return s_live;
    const char *l = getenv("YS7_PADLIVE"), *sim = getenv("YS7_PADSIM"), *e = getenv("YS7_PND"); s_live = 0; if (l ? !atoi(l) : getenv("YS7_PAD") != NULL) return 0;
    if (!getenv("YS7_SETTINGS")) settings(NULL);
    if (sim) { s_simf = fopen(sim, "r"); s_sim = calloc(1, PAD_CTRL_SIZE); if (s_simf && s_sim) { s_sim[0x10 / 4] = 0x52444E50; s_sim[0x14 / 4] = 3; pnd_pad_attach(s_sim); s_live = 2; } }
    else if (e && atoi(e) == 1) s_live = pnd_pad_open();
    fprintf(stderr, "input: %s, right stick %s, dead zone %d\n", s_live == 2 ? "made-up controller" : s_live ? "MiSTer's controller and keyboard" : "none", s_rs == RS_DPAD ? "as d-pad" : "off", s_dead);
    return s_live;
}
static int psp(double v) { const int x = 128 + (int)lrint(v * 128); return x < 0 ? 0 : x > 255 ? 255 : x; }
static void rescale(int x, int y, double *ox, double *oy) {      /* round dead zone, the rest stretched to the whole way */
    const double m = sqrt((double)(x * x + y * y)); if (m <= s_dead) { *ox = *oy = 0; return; }
    const double k = (m - s_dead) / (127.0 - s_dead) / m; *ox = x * k; *oy = y * k; }
static void leave(const char *why, int code) { fprintf(stderr, "input: %s\n", why); sync(); ys7_exit(code); }
static void read_pad(void) {
    if (!live()) return;
    if (s_live == 2) sim_feed();
    s_reads++; pnd_pad_take(&s_p); const uint64_t t = us(); if (s_live == 1 && pnd_pad_core_gone(t)) leave("the core is gone (another one was loaded)", 75);
    uint32_t b = s_p.kheld | s_p.khit; const uint32_t pb = s_p.held | s_p.hit; double x, y; rescale(s_p.lx, s_p.ly, &x, &y);
    for (int i = 0; i < PB_N; i++) if (pb >> i & 1) b |= i < 4 && s_dpad_moves ? (uint32_t[4]){ V_LR, V_LL, V_LD, V_LU }[i] : s_map[i];
    if (s_rs == RS_DPAD) { if (s_p.rx > 56) b |= 0x20; if (s_p.rx < -56) b |= 0x80; if (s_p.ry > 56) b |= 0x40; if (s_p.ry < -56) b |= 0x10; }
    const int dx = !!(b & V_LR) - !!(b & V_LL), dy = !!(b & V_LD) - !!(b & V_LU);
    if (dx || dy) { const double d = dx && dy ? 0.7072 : 1; x = dx * d; y = dy * d; }
    s_lx = psp(x); s_ly = psp(y); if ((b & 0x50) == 0x50) b &= ~0x50u; if ((b & 0xA0) == 0xA0) b &= ~0xA0u;
    s_block &= b; s_now = b;                                     /* pressed in a menu of ours: not the game's until let go */
    static uint64_t q0; static unsigned long r0; const int q = (s_quit && (b & s_quit) == s_quit) || (b & V_QUIT);
    if (!q) q0 = 0; else if (!q0) q0 = t, r0 = s_reads; else if (turbo() ? s_reads - r0 > s_quit_s * 60 : t - q0 > s_quit_s * 1e6) leave("the player ends the game", 0);
}

uint32_t gui_buttons(void) { return s_now & ~s_block & 0xFFFF; }
void gui_analog(uint8_t *x, uint8_t *y) { const int on = s_live > 0; if (x) *x = on ? (uint8_t)s_lx : 128; if (y) *y = on ? (uint8_t)s_ly : 128; }
int gui_cfg_get(const char *k, int d) { return !strcmp(k, "skip_intro") && s_skip >= 0 ? s_skip : d; }

/* ---- a page of text, drawn as the game draws: a display list, so that it takes the way of every other picture ---- */
extern uint32_t sr_kernel_alloc(uint32_t); extern int __real_ge_run_ctx(GeListCtx *); extern void ge_thread_drain(void); void gui_present(uint32_t, int, uint32_t);
#define TW 512
#define TH 128
#define CW 24
#define CH 24
#define MAXV 6000u
static uint32_t s_tex, s_pal, s_vtx, s_lst; static uint8_t s_adv[128], s_gw[128]; static int8_t s_gl[128]; static uint32_t s_nv, s_lp;
static void op(uint32_t c, uint32_t d) { MEM_W32(s_lst + s_lp * 4, c << 24 | (d & 0xFFFFFF)); s_lp++; }
static int font(void) {
    if (s_tex) return 1;
    const char *d = getenv("SR_FONTDIR"); char p[600]; snprintf(p, sizeof p, "%s/ltn0.pgf", d ? d : "font"); PGF *f = pgf_open(p); if (!f) { fprintf(stderr, "input: no %s\n", p); return 0; }
    const uint32_t a = sr_kernel_alloc(TW * TH + 1024 + MAXV * 24 + 1024); if (!a) return 0; memset(SR_HOST(a), 0, TW * TH + 1024 + MAXV * 24 + 1024);
    s_pal = a + TW * TH; s_vtx = s_pal + 1024; s_lst = s_vtx + MAXV * 24; for (uint32_t i = 0; i < 256; i++) MEM_W32(s_pal + i * 4, i << 24 | 0xFFFFFF);
    for (int c = 33; c < 127; c++) { const int k = c - 32, x = k % 21 * CW, y = k / 21 * CH; const uint32_t ci = s_lst, gi = s_lst + 64;
        if (!pgf_get_char_info(f, c, 0, ci)) continue;
        s_adv[c] = (uint8_t)((MEM_R32(ci + 48) + 32) >> 6); s_gw[c] = (uint8_t)MEM_R32(ci); s_gl[c] = (int8_t)MEM_R32(ci + 8); const int top = 17 - (int)MEM_R32(ci + 12);
        MEM_W32(gi, 2); MEM_W32(gi + 4, (uint32_t)(x + 1) << 6); MEM_W32(gi + 8, (uint32_t)(y + (top < 0 ? 0 : top)) << 6); MEM_W16(gi + 12, TW); MEM_W16(gi + 14, TH); MEM_W16(gi + 16, TW); MEM_W32(gi + 20, a); pgf_draw_glyph(f, c, 0, gi); }
    s_adv[32] = 5; s_tex = a; return 1; }
static void vert(float u, float v, uint32_t col, float x, float y) { const uint32_t a = s_vtx + s_nv++ * 24; const float f[2] = { u, v }, g[3] = { x, y, 0 }; memcpy(SR_HOST(a), f, 8); MEM_W32(a + 8, col); memcpy(SR_HOST(a + 12), g, 12); }
static float text(float x, float y, float k, uint32_t col, const char *s, float end) {
    for (; *s && s_nv + 2 <= MAXV; s++) { if ((unsigned char)*s >= 127) continue;      /* the save texts have symbols this font lacks */
        const int c = (unsigned char)*s >= 32 && (unsigned char)*s < 127 ? *s : '?'; if (x + s_adv[c] * k > end) break;
        if (s_gw[c]) { const float tx = (float)((c - 32) % 21 * CW), ty = (float)((c - 32) / 21 * CH), w = (float)(s_gw[c] + 2); const float gx = x + (float)(s_gl[c] - 1) * k; vert(tx, ty, col, gx, y); vert(tx + w, ty + CH, col, gx + w * k, y + CH * k); }
        x += s_adv[c] * k; }
    return x; }
static void box(uint32_t col, float x0, float y0, float x1, float y1) { vert(0, 0, col, x0, y0); vert(0, 0, col, x1, y1); }
/* tests, YS7_DLGSHOT=1 with the software pictures: every page of ours as dlg_<n>.ppm */
static void page_shot(void) {
    static int n; char p[32]; snprintf(p, sizeof p, "dlg_%03d.ppm", n++); FILE *f = fopen(p, "wb"); if (!f) return; fprintf(f, "P6\n480 272\n255\n"); const uint32_t a = (in_fb & 0x1FFFFF) | 0x4000000;
    for (uint32_t i = 0; i < 480 * 272; i++) { const uint32_t o = i / 480 * in_stride + i % 480; uint8_t c[3]; if (in_fmt == 3) { const uint32_t v = MEM_R32(a + o * 4); c[0] = (uint8_t)v; c[1] = (uint8_t)(v >> 8); c[2] = (uint8_t)(v >> 16); } else if (in_fmt == 1) { const uint32_t v = MEM_R16(a + o * 2); c[0] = (uint8_t)(v << 3); c[1] = (uint8_t)((v >> 5 & 31) << 3); c[2] = (uint8_t)((v >> 10 & 31) << 3); } else { const uint32_t v = MEM_R16(a + o * 2); c[0] = (uint8_t)(v << 3); c[1] = (uint8_t)(v >> 5 << 2); c[2] = (uint8_t)(v >> 11 << 3); } fwrite(c, 1, 3, f); }
    fclose(f); }
static void page_begin(void) { ge_thread_drain(); s_nv = s_lp = 0; }
static void page_end(uint32_t boxes) {             /* the first vertices are plain boxes, the rest is text */
    static const uint8_t off[] = { 0x17, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0xD3, 0xE8, 0xE9 };
    for (size_t i = 0; i < sizeof off; i++) op(off[i], 0);
    op(0xE7, 1); op(0x50, 1); op(0x9C, in_fb); op(0x9D, in_stride | (in_fb >> 8 & 0xFF0000)); op(0xD2, (uint32_t)in_fmt); op(0xD4, 0); op(0xD5, 479 | 271 << 10); op(0x13, 0);
    const uint32_t vt = 3 | 7 << 2 | 3 << 7 | 1 << 23; op(0x12, vt); op(0x10, s_vtx >> 8 & 0xF0000); op(0x01, s_vtx); if (boxes) op(0x04, 6 << 16 | boxes);
    op(0x1E, 1); op(0x21, 1); op(0xDF, 2 | 3 << 4); op(0xC2, 0); op(0xC3, 5); op(0xB0, s_pal); op(0xB1, s_pal >> 8 & 0xF0000); op(0xC5, 3 | 0xFF << 8); op(0xC4, 32);
    op(0xA0, s_tex); op(0xA8, TW | (s_tex >> 8 & 0xFF0000)); op(0xB8, 9 | 7 << 8); op(0xC6, 1 | 1 << 8); op(0xC7, 1 | 1 << 8); op(0xC9, 1 << 8); op(0xCB, 0);
    if (s_nv > boxes) op(0x04, 6 << 16 | (s_nv - boxes)); op(0x0F, 0); op(0x0C, 0);
    static GeState keep; GeState *g = ge_state_ptr(); keep = *g; GeListCtx c; memset(&c, 0, sizeof c); c.pc = c.list_addr = s_lst; __real_ge_run_ctx(&c);
    const uint32_t gen = g->clut_gen; *g = keep; g->clut_gen = gen + 1;      /* the game goes on where it was */
    if (getenv("YS7_DLGSHOT")) page_shot();
    gui_present(in_fb, in_fmt, in_stride); }

#define C_BACK 0xFF201814u
#define C_BAR  0xFF9C5A28u
#define C_TEXT 0xFFF0F0F0u
#define C_DIM  0xFFB0A8A0u
static int s_menu;                                 /* a page of ours was shown since the last vblank */
static void draw_list(const char *title, const char *const *it, int n, const char *const *det, int cur, int top, const char *help) {
    enum { VIS = 7 }; page_begin(); box(C_BACK, 0, 0, 480, 272); box(C_BAR, 24, (float)(44 + (cur - top) * 20), 456, (float)(63 + (cur - top) * 20)); box(C_DIM, 24, 37, 456, 38); const uint32_t b = s_nv;
    text(28, 14, 1.0f, C_TEXT, title, 456);
    for (int i = top; i < n && i < top + VIS; i++) text(32, (float)(44 + (i - top) * 20), 0.7f, C_TEXT, it[i], 452);
    if (top > 0) text(458, 44, 0.8f, C_DIM, "^", 480);
    if (top + VIS < n) text(458, 166, 0.8f, C_DIM, "v", 480);
    float y = 192; for (const char *d = det ? det[cur] : NULL; d && *d && y < 240; y += 16) { char l[128]; const size_t k = strcspn(d, "\n"); snprintf(l, sizeof l, "%.*s", (int)k, d); text(32, y, 0.7f, C_DIM, l, 456); d += k; if (*d) d++; }
    text(28, 248, 0.75f, C_DIM, help, 456); page_end(b); s_menu = 1; }
static void nap(void) { if (!turbo()) usleep(15000); }

/* savedata.c's menus: 1 chosen, 0 back. A scripted run takes the first entry, and yes when asked */
int gui_dialog(const char *title, const char *const *it, int n, const char *const *det, int *sel, const char *help) {
    extern int g_savedata_loads; int cur = sel && *sel >= 0 && *sel < n ? *sel : 0, top = 0, r = -1; const int yn = n == 2 && !strcmp(it[0], "No");
    if (n <= 0) return -1;
    if (live() <= 0 || (getenv("YS7_PAD") && !g_savedata_loads) || !in_fb || !font()) { if (yn && sel) *sel = cur = 1; fprintf(stderr, "dialog: %s (%d) -> %s\n", title ? title : "", n, it[cur]); return 1; }
    char h[96]; { const char *ok = "B", *no = "A"; for (int i = PB_START; i >= PB_A; i--) { static const char *const nm[] = { "A", "B", "X", "Y", "L", "R", "Select", "Start" }; if (s_map[i] == 0x4000) ok = nm[i - PB_A]; if (s_map[i] == 0x2000) no = nm[i - PB_A]; }
        if (help && !strncmp(help, "Any", 3)) snprintf(h, sizeof h, "%s: back", ok); else snprintf(h, sizeof h, "%s: select     %s: back", ok, no); }
    read_pad(); uint32_t was = ~0u; int dirty = 1, rep = 0;
    while (r < 0) {
        if (cur < top) top = cur; if (cur >= top + 7) top = cur - 6;
        if (dirty) { draw_list(title ? title : "", it, n, det, cur, top, h); dirty = 0; }
        nap(); read_pad(); if (ys7_stopping()) leave("stopped while a list was open", 5);
        uint32_t b = s_now & 0xFFFF; if (s_ly < 64) b |= 0x10; if (s_ly > 192) b |= 0x40;
        uint32_t e = b & ~was; was = b; if (b & 0x50) { if (++rep > 26 && rep % 7 == 0) e |= b & 0x50; } else rep = 0;
        if (e & 0x10) { cur = cur > 0 ? cur - 1 : n - 1; dirty = 1; } if (e & 0x40) { cur = cur < n - 1 ? cur + 1 : 0; dirty = 1; }
        if (e & 0x4008) r = 1; else if (e & 0x2000) r = 0; }
    s_block = s_now; if (sel) *sel = cur; fprintf(stderr, "dialog: %s (%d) -> %s\n", title ? title : "", n, r ? it[cur] : "back"); return r; }

static void *flush(void *a) { (void)a; sync(); return NULL; }
void gui_toast(const char *m) {
    fprintf(stderr, "toast: %s\n", m); if (live() <= 0) return;
    pthread_t t; if (!pthread_create(&t, NULL, flush, NULL)) pthread_detach(t);          /* a saved game goes to the card now: the power switch comes any time */
    if (!s_menu || !font()) return;                                                     /* only after our list: a save the game makes by itself does not stop it */
    page_begin(); box(C_BACK, 0, 0, 480, 272); text(160, 124, 1.0f, C_TEXT, m, 460); page_end(2); for (int i = 0; i < 50; i++) { nap(); read_pad(); } s_block = s_now; }
void input_vblank(void) { s_menu = 0; read_pad();
    if (s_live > 0) { extern int g_mpeg_live; extern uint64_t sched_vblank_count(void); static int was; if (g_mpeg_live != was) { was = g_mpeg_live; fprintf(stderr, "input: movies open %d at vb %llu\n", was, (unsigned long long)sched_vblank_count()); } }
    extern int g_sd_encrypted_notice; extern void sr_savedata_encrypted_notice(void); if (s_live > 0 && g_sd_encrypted_notice == 1 && in_fb) { g_sd_encrypted_notice = 2; sr_savedata_encrypted_notice(); } }
