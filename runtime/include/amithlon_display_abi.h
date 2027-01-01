/* SPDX-License-Identifier: GPL-2.0-only */
/* The page the supervisor shares with its presenter: the CPU presenter in
 * the supervisor itself, or /gl/amithlon-gl, a separate program that draws
 * with the GPU through Mesa and gets the page as a memfd.
 *
 * The program is started with
 *   fd 3: this page (a memfd of 4096 bytes), to be mapped shared
 *   fd 4: /dev/amithlon_fb (the control device), for the video memory,
 *         AMITHLON_FB_GET_CHANGES, the pointer
 *   argv[1]: the KMS device to use
 * and it sets "ready" to 1 after its first frame, or 2 if it cannot show
 * anything; then the supervisor uses its own presenter instead. Beside that
 * one it starts the program once more, as "amithlon-gl --3d-only" with fd 3
 * alone, for the 3D renderer; the two then take a flock() of the page, each
 * through an open file of its own, around what they do to video memory.
 */
#ifndef AMITHLON_DISPLAY_ABI_H
#define AMITHLON_DISPLAY_ABI_H

#include <linux/types.h>

struct palette {
    __u16 rgb[256][3];
};

/* The screen mode the emulator has set. A row of video memory is
 * xres_virtual pixels long, and the visible picture starts xoffset pixels
 * plus yoffset rows into video memory. bpp is 8 (palette), 16 (RGB565) or
 * 32 (XRGB8888), little-endian. format is AMITHLON_FORMAT_*.
 */
struct screen_mode {
    __u32 xres, yres, xres_virtual, bpp, xoffset, yoffset, format;
};

/* One page shared between the supervisor, which writes the palette and the
 * mode as the emulator sets them, and the presenter, which reads them. */
struct display_shared {
    struct palette palette;
    struct screen_mode mode;
    __u32 lock;                 /* 1 while one side reads or writes the two above */
    __u32 ready;                /* presenter: 1 after the first frame, 2 if it gave up */
    __u32 stop;                 /* supervisor: asks the presenter to finish */
    /* presenter, before "ready": the largest Amiga screen the device can
     * show, or 0 if it takes any size */
    __u32 limit_width, limit_height;
    __u32 replaceable;          /* presenter: if it dies, the supervisor shows the screen itself */
};
_Static_assert(sizeof(struct display_shared) <= 4096, "the shared state must fit one page");

#define AMITHLON_DISPLAY_FD 3
#define AMITHLON_CONTROL_FD 4

#endif
