/* pnd_dev.h - the Pinedra core for the port: session, frames in flight, present, waits, textures' memory. Everything
 * that touches the hardware goes through Pinedra's own driver/src/dev.c (LGPL 3, linked unchanged). YS7_PND=1: the
 * core; 2: dev.c's emulated window (checks on the PC); unset: plain memory, as the timing test had it. */
#ifndef YS7_PND_DEV_H       /* all calls from the thread that draws, whichever that is, but for pnd_dev_close and _report */
#define YS7_PND_DEV_H
#include <stdint.h>
#include "ge_shared.h"
int       pnd_dev_init(void);                    /* 1: YS7_PND is on and the core answers. Ends the program (76) when it is on and does not */
uint8_t  *pnd_dev_map(uint32_t addr);            /* where stores for a core address go */
uint8_t  *pnd_dev_frame(uint32_t *vtx_addr);     /* waits for a free vertex buffer; where this frame's vertices go */
void      pnd_dev_submit(const uint32_t *w, unsigned n);      /* whole packets */
void      pnd_dev_end(uint32_t vtx_used, uint32_t idx_from, uint32_t idx_to);   /* the frame's fence; the next buffer */
unsigned  pnd_dev_fb(void);                      /* the framebuffer of the picture being drawn: 0 to 2 */
void      pnd_dev_flip(void);                    /* that picture goes to the screen: the next one takes the next framebuffer */
int       pnd_dev_tex(const GeState *g, uint32_t *addr, uint32_t *w1);   /* the current texture in the core's memory */
void      pnd_dev_close(void);                   /* any thread: no more submissions, waits (at most 0.5 s) for the last frame */
double    pnd_dev_wait_ms(void);                 /* graphics thread: time waited for the core since the last call */
extern uint64_t pnd_dev_vb;                      /* set to the picture's vblank before gefast_end */
/* graphics thread, once a frame: since the last call, the segments the core finished; the time it drew, for those of them
 * whose cycle count was read before the next one ended (a floor: it is read at submissions and while waiting); and the
 * pixels of targets and 2D rectangles (a floor too: the core has no pixel counter, triangles are not counted) */
void      pnd_dev_frame_stats(unsigned *segments, unsigned *core_us, unsigned *fill_kpix);
void      pnd_dev_report(void);
extern struct PndDevStat { double fence_us, copy_us; unsigned long frames, waits, timeouts; uint64_t tex_bytes; unsigned long tex_new; uint64_t core_cycles, fill_px; unsigned long segs, segs_timed; } pnd_dev_stat;
#define PND_SNAP_BASE 0x3F400000u                /* two kept pictures, see pnd_out.h, below the next */
#define PND_SURF_BASE 0x3F800000u                /* the driver's fourth framebuffer: our off-screen buffers and their copies */
#define PND_WHITE     (PND_SURF_BASE + 0x1F0000u)
#endif
