/* The vertex path's output: one finished screen vertex, 32 bytes. Shared by gefast.c (producer) and pnd_out.h (consumer). */
#ifndef FVTX_H
#define FVTX_H
#include <stdint.h>
typedef struct { float x, y;      /* PSP screen pixels, offset already removed (0..480, 0..272 on screen) */
                 float z;         /* 0..65535 */
                 float rw;        /* 1/clip w */
                 float u, v;      /* texels, NOT multiplied by rw */
                 uint32_t rgba;   /* r | g<<8 | b<<16 | a<<24, already lit */
                 float fog;       /* 1 = no fog, 0 = full fog */
} FVtx;
#endif
