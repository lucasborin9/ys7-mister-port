/* pnd_pad.h - MiSTer's first controller and the keyboard as the Pinedra core passes them on (its input ring, Pinedra's
 * doc/CORE.md section 6 and rtl/core/input_bridge.sv). Only the game's thread calls this. It shares nothing with dev.c: a
 * mapping of its own, for reading only. The core alone writes the ring, and a reader keeps its own place in it, so the
 * thread that draws may use the device at the same time without a lock. */
#ifndef PND_PAD_H
#define PND_PAD_H
#include <stdint.h>
#define PAD_CTRL 0x31000000u
#define PAD_CTRL_SIZE 0x3000u
/* MiSTer's order of the buttons (the core's J line): a pad's bit */
enum { PB_RIGHT, PB_LEFT, PB_DOWN, PB_UP, PB_A, PB_B, PB_X, PB_Y, PB_L, PB_R, PB_SELECT, PB_START, PB_L2, PB_R2, PB_L3, PB_R3, PB_N };
typedef struct {
    uint32_t held, hit;          /* PB_ bits: down now; went down since the last pnd_pad_take, even if up again */
    int lx, ly, rx, ry;          /* -127 to 127, right and down positive */
    uint32_t kheld, khit;        /* the same for keys, as the bits pnd_pad_keymap gives them */
} PndPad;
extern uint32_t pnd_pad_keymap[512];                       /* set 2 code, + 256 after E0: what the key stands for */
int  pnd_pad_open(void);                                   /* 1: the core's ring; 0: none */
void pnd_pad_attach(const volatile uint32_t *ctl);         /* another block of the same layout (tests); NULL: none */
void pnd_pad_take(PndPad *p);                              /* reads what is new */
int  pnd_pad_core_gone(uint64_t now_us);                   /* the core's refresh count stood still for a second of regular calls */
#endif
