/* pnd_tex.h - PSP textures as the Pinedra core samples them (SPEC 8 of pinedra-gpu), converted once and kept.
 *
 *   pndtex_init(0x35000000, bytes, map);        core_base 64-aligned; map: core address -> where to write it (write-combined
 *                                               is fine: written front to back, never read)
 *   per textured draw:  if (pndtex_bind(ge, &addr, &w1)) BIND_TEXTURE { addr, w1, 0, 0, ... }
 *                       else the texture is a render target in PSP video memory: the caller's business
 *   after each frame's last draw:  pndtex_frame();
 *
 * Use addr and w1 together: w1 may name a smaller size than the PSP texture's (a stand-in while the budget is spent), so
 * texture coordinates have to be normalised by the GeState's tex_w and tex_h, as pnd_state does.
 * An image's memory is not written again before the 4th frame after its last use. One thread. */
#ifndef PND_TEX_H
#define PND_TEX_H
#include <stdint.h>
#include "ge_shared.h"

typedef struct {                /* of one frame; pndtex_last is the last finished one */
    uint32_t binds, targets;    /* calls; those answered 0 */
    uint32_t converts, bytes;   /* images written, and their bytes in the core's memory */
    uint32_t changed;           /* of the converts: the texels at a known texture had changed */
    uint32_t standins;          /* binds answered with a small stand-in (budget) */
    uint32_t checks, check_bytes;   /* textures looked at for changes, and source bytes read for it */
    uint32_t evicted, nomem;    /* images dropped for room; binds without room (answered with white) */
    uint32_t unsupported;       /* DXT and unknown formats: white, as ge.c has them */
    uint32_t stale;             /* strict only: binds of an image that no longer matches the texels */
    uint32_t us_convert;        /* microseconds converting */
    uint32_t us;                /* microseconds in all binds; only with pndtex_opt.timing */
} PndTexStats;
extern PndTexStats pndtex_now, pndtex_last;
extern uint32_t pndtex_live_bytes, pndtex_live_images;      /* in use in the core's memory now */

typedef struct {
    uint32_t budget;            /* converted bytes a frame before stand-ins are used; 0: no limit */
    int strict;                 /* check every texel at every bind and count what the normal checks missed (slow) */
    int timing;                 /* fill us: two clock reads a bind */
} PndTexOpt;
extern PndTexOpt pndtex_opt;

void pndtex_init(uint32_t core_base, uint32_t bytes, void *(*map)(uint32_t core_addr));
int  pndtex_bind(const GeState *g, uint32_t *addr, uint32_t *w1);
void pndtex_frame(void);
/* optional: these PSP bytes were written (DMA, file read): textures there are checked in full at their next use */
/* a film: each new picture is announced (by the game's thread) and converted once, first 276 rows only, without checks or levels */
void pndtex_film(const void *host, int live);
void pndtex_dirty(uint32_t psp_addr, uint32_t bytes);
/* optional: a render target the caller knows of; pndtex_bind itself notes the one each textured draw goes to */
void pndtex_target(uint32_t fbp, uint32_t stride_bytes, uint32_t rows);
#endif
