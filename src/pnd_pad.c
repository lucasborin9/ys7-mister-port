/* pnd_pad.c - see pnd_pad.h. A call costs one load of the strongly ordered mapping, and two more per event. */
#include "pnd_pad.h"
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define TAG 0x52444E50u                          /* "PNDR", at 0x10; the level at 0x14 */
#define STICK_DPAD 32                            /* as Pinedra's SDL: below MiSTer's own threshold (dpad_threshold, 50%) */
uint32_t pnd_pad_keymap[512];
static const volatile uint32_t *s_c; static uint32_t s_next; static PndPad s_p; static uint32_t s_aim, s_raw;
static struct { uint16_t code; } s_k[16]; static int s_nk; static int s_stuck;

void pnd_pad_attach(const volatile uint32_t *c) { s_c = c; memset(&s_p, 0, sizeof s_p); s_aim = s_raw = 0; s_nk = s_stuck = 0; if (c) s_next = c[0x2000 / 4]; }
int pnd_pad_open(void) {
    const int fd = open("/dev/mem", O_RDONLY | O_SYNC | O_CLOEXEC); if (fd < 0) return 0;
    void *m = mmap(NULL, PAD_CTRL_SIZE, PROT_READ, MAP_SHARED, fd, PAD_CTRL); close(fd); if (m == MAP_FAILED) return 0;
    const volatile uint32_t *c = m; if (c[0x10 / 4] != TAG || c[0x14 / 4] < 3) { munmap(m, PAD_CTRL_SIZE); return 0; }
    pnd_pad_attach(c); return 1;
}
/* the directions the left stick points to. MiSTer presses the d-pad's button for them too, for cores that know no stick:
 * those presses are not the player's */
static uint32_t aim(void) { return (uint32_t)(s_p.lx > STICK_DPAD) << PB_RIGHT | (uint32_t)(s_p.lx < -STICK_DPAD) << PB_LEFT | (uint32_t)(s_p.ly > STICK_DPAD) << PB_DOWN | (uint32_t)(s_p.ly < -STICK_DPAD) << PB_UP; }
static int s8(uint32_t v) { const int x = (int8_t)v; return x < -127 ? -127 : x; }

static void key(uint32_t p) {
    const uint16_t c = p & 0x1FF; int i = 0; while (i < s_nk && s_k[i].code != c) i++;
    if (p & 0x200) { s_p.khit |= pnd_pad_keymap[c]; if (i == s_nk && c != 0x177 && s_nk < 16) s_k[s_nk++].code = c; }      /* Pause comes only pressed */
    else if (i < s_nk) s_k[i] = s_k[--s_nk];
}
void pnd_pad_take(PndPad *o) {
    if (!s_c) { memset(o, 0, sizeof *o); return; }
    uint32_t raw = s_raw; s_p.hit = 0; s_p.khit = 0; s_aim = aim(); uint32_t hit = 0; const uint32_t n = s_c[0x2000 / 4];
    if (n < s_next) { s_next = 0; raw = 0; s_nk = 0; s_p.lx = s_p.ly = s_p.rx = s_p.ry = 0; }     /* the core was loaded since: its count starts over */
    if (n - s_next > 256) { s_next = n - 256; s_nk = 0; }                                         /* lost some: releases of keys may be among them */
    while (s_next != n) {
        const volatile uint32_t *e = s_c + 0x2800 / 4 + 2 * (s_next & 255); const uint32_t p = e[0], h = e[1];
        if (h >> 16 != (s_next & 0xFFFF)) { if (++s_stuck < 60) break; s_stuck = 0; s_next = n; break; }      /* not in memory yet */
        s_stuck = 0; s_next++;
        switch (h >> 12 & 15) {
        case 1: key(p); break;
        case 3: hit |= p & ~raw; raw = p; break;
        case 4: s_p.lx = s8(p); s_p.ly = s8(p >> 8); s_p.rx = s8(p >> 16); s_p.ry = s8(p >> 24); s_aim |= aim(); break;
        }
    }
    s_raw = raw; s_p.held = raw & ~aim(); s_p.hit = hit & ~s_aim; s_p.kheld = 0; for (int i = 0; i < s_nk; i++) s_p.kheld |= pnd_pad_keymap[s_k[i].code];
    *o = s_p;
}
int pnd_pad_core_gone(uint64_t now) {            /* CTRL + 0x2008 [15:0]: refreshes; memory that no other core writes */
    static uint32_t was; static uint64_t moved, last; static int have; if (!s_c || s_c[0x14 / 4] < 4) return 0;
    const uint32_t v = s_c[0x2008 / 4] & 0x1FFFF; if (!have || v != was || now - last > 200000) { have = 1; was = v; moved = now; }
    last = now; return now - moved > 1000000;
}
