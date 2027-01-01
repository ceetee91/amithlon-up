/* SPDX-License-Identifier: GPL-2.0-only */
/* The 3D renderer: executes the commands of include/amithlon_3d_ring.h with
 * OpenGL ES 3 (Mesa), on a context of its own.
 *
 * render3d.c knows nothing of where the commands and the Amiga's memory
 * come from: render3d_serve.c gives it the ring of the doorbell and the
 * emulator's memory, the host test (tests/w3d_host) a ring and memory of
 * its own. */
#ifndef RENDER3D_H
#define RENDER3D_H

#include <stddef.h>
#include <stdint.h>
#include <EGL/egl.h>

/* Amiga memory: 0 on success. A write into video memory must reach it in a
 * way that the module sees (so that it is shown). */
struct r3d_memory {
    int (*read)(void *self, uint32_t address, void *to, size_t bytes);
    int (*write)(void *self, uint32_t address, const void *from, size_t bytes);
    void *self;
};

struct render3d;

/* Set by the program before render3d_new: draw with desktop OpenGL 2.1
 * instead, for a graphics chip without OpenGL ES 3. */
extern int render3d_gl21;

/* Makes a context on this display and makes it current in the calling
 * thread, which is the one that executes commands from then on. NULL, with
 * the reason in "why", if that cannot be done. */
struct render3d *render3d_new(EGLDisplay display, char *why, size_t why_size);

/* Makes a renderer, has it draw a small picture and compares that, and ends
 * it: 0, or -1 with the reason in "why". For graphics drivers that nobody
 * has tried. No context is current afterwards. */
int render3d_check(EGLDisplay display, char *why, size_t why_size);

/* A new ring: every context and texture goes away. */
void render3d_reset(struct render3d *renderer);

/* Executes the commands in [commands, commands + bytes), which are whole
 * commands. Returns 0, or -1 if they are malformed (the rest is skipped;
 * the reason is logged). */
int render3d_execute(struct render3d *renderer, const struct r3d_memory *memory, const void *commands,
                     size_t bytes);

/* What it did, for the log once a minute; the counters restart. */
struct render3d_stats {
    uint64_t commands, draws, vertices, flushes, loads, textures;
    uint64_t gl_failed;
};
void render3d_take_stats(struct render3d *renderer, struct render3d_stats *stats);

/* What it did since the last line in the log, Warp3D and the GL libraries
 * together: always counted, logged only when render3d_count_frames says so
 * (tests/w3d_host/pictures.c reads them itself). */
struct render3d_counts {
    unsigned long frames;           /* pictures written into a bitmap: flushes with drawing, GL swaps */
    unsigned long served, finishes; /* batches of the doorbell; glFinish after them (GL libraries only) */
    unsigned long draws, batches, triangles;    /* R3D_DRAWs, what became of them in GL */
    unsigned long states;           /* the whole state set in GL */
    unsigned long framebuffers;     /* attached and checked */
    unsigned long depth_clears;
    unsigned long textures, texture_bytes;      /* images from Amiga memory, bytes there */
    unsigned long loads, load_bytes;            /* the bitmap into the framebuffer, RGBA bytes */
    unsigned long readbacks, readback_bytes;    /* the framebuffer for the bitmap, RGBA bytes */
    unsigned long reads, writes;    /* of Amiga memory for these three: calls */
    unsigned long gl_calls;
};
extern struct render3d_counts render3d_counts;

/* Set by the program: a line with the counts of every so many frames, 0
 * for none (boot option amithlon.count3d=N). */
extern unsigned int render3d_count_frames;

/* The end of a batch of the doorbell, before its client is told: the
 * commands' effects on Amiga memory are there already. */
void render3d_batch_done(struct render3d *renderer);

/* A row of RGBA bytes in a W3D_FMT_* pixel format: the bytes per pixel, 0
 * if the format is not known. With rgba 0 only the bytes per pixel. */
unsigned int render3d_pack_rgba(uint32_t format, const uint8_t *rgba, uint8_t *to, unsigned int width);

/* Set by the program: log each new combination of drawing states once
 * (boot option amithlon.trace3d). */
extern int render3d_trace_states;

/* Given by the program: one line for its log. */
void render3d_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* Serving the doorbell (render3d_serve.c): starts a thread that serves
 * /dev/amithlon_3d with a renderer on this display. 0 if it started. */
int render3d_serve_start(EGLDisplay display);

/* The same in the calling thread, for a program that only does this
 * (amithlon-gl --3d-only): returns when the serving is over. lock_file: the
 * page shared with the supervisor; its presenter, another process then,
 * takes a flock() of it where a presenter in this one takes the lock below. */
int render3d_serve_alone(EGLDisplay display, const char *lock_file);

/* Held by the serving thread while it writes into the emulator's memory,
 * and by the presenter while it collects the written pages. Such a write
 * (through /proc/<pid>/mem) pins the page, faulting it writable once, and
 * then copies through the kernel's own mapping of it: had the presenter
 * collected the page and made it read-only in between, the rest of the
 * copy would never fault again and never be shown. */
void render3d_memory_lock(void);
void render3d_memory_unlock(void);

#endif
