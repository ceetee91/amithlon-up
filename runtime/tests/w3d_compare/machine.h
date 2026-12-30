/* SPDX-License-Identifier: MIT */
/* A 68k with just enough around it to run a Warp3D.library, the original
 * or ours, without AmigaOS and without a graphics card (machine.c). */
#ifndef MACHINE_H
#define MACHINE_H

#include <stdint.h>

/* what was drawn or cleared, in the same words for both libraries */
struct seen {
    int draws, clears;
    int textured, gouraud, blending, fogging;   /* of the last drawing */
    int keyed;                                  /* chroma or alpha test */
    int depth_test, depth_write;
    int row;                                    /* the bitmap's row that is y 0 */
    int x, y, width, height;                    /* the clip rectangle */
    int clear_x, clear_y, clear_width, clear_height;
    int clear_red, clear_green, clear_blue;     /* 0..31, 0..63, 0..31 */
    double clear_depth;
};
extern struct seen seen;

uint32_t get32(uint32_t at);
uint32_t get16(uint32_t at);
void put32(uint32_t at, uint32_t v);
void put16(uint32_t at, uint32_t v);
void putf(uint32_t at, float f);
void putd(uint32_t at, double d);
uint32_t amiga_alloc(uint32_t bytes);

/* A "struct BitMap" that only the stand-ins for Picasso96 understand:
 * a W3D_FMT_* bit and a size; its memory follows from "number" (0..3). */
uint32_t bitmap(uint32_t format, int width, int height, int number);

void machine_original(const char *front, const char *driver);
void machine_ours(const char *library);

/* the library function at this LVO (positive); order: d0-d4, a0-a4 */
struct registers {
    uint32_t d[5], a[5];
};
uint32_t w3d(int lvo, struct registers r);
/* until everything this context was told to draw is in "seen" */
void machine_finish(uint32_t context);

#endif
