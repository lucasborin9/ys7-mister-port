/* tall.h - flat draws in the expanded picture (tall.c), asked by ge.c for each draw (patches/patch_ge_flat.py) */
#ifndef YS7_TALL_H
#define YS7_TALL_H
#include <stdint.h>
/* screen: to a display buffer. persp: a camera's, with its height over width (ratio), vertical scale (p5) and middle row (yc), no box; else the box on
 * the PSP's screen. tw, th, ta: the texture's size and address, 0 without one. kept: the texture is a picture the game kept (pnd_out.h stamps them) */
typedef struct { int type, count, screen, clear, through, persp, ztest, tw, th, kept; uint32_t ta; float ratio, p5, yc, x0, x1, y0, y1; } FlatDraw;
typedef struct { float k, b, sk, sb; } FlatPlace;          /* y * k + b; the scissor's rows: sk, sb */
int ys7_flat_on(void);
int ys7_flat(const FlatDraw *f, FlatPlace *o);             /* 1: draw it there */
void ys7_flat_frame(void);                                 /* a picture is finished */
#endif
