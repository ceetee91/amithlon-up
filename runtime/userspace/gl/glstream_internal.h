/* SPDX-License-Identifier: GPL-2.0-only */
/* Between glstream.c and the generated gl_decode.auto.c. */
#ifndef GLSTREAM_INTERNAL_H
#define GLSTREAM_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <GL/gl.h>
#include <GL/glext.h>

#include "../../amiga/gl/gl_ids.auto.h"
#include "gl_functions.auto.h"
#include "render3d.h"

#define GLSTREAM_OUTS 8

/* an output array of the call being done */
struct glstream_out {
    uint8_t *data;
    uint32_t bytes, unit, address;
    int by_address;
};

/* the call being done */
struct glstream_call {
    struct glstream *gs;
    const struct r3d_memory *memory;
    uint32_t reply;
    const uint8_t *end;         /* of the arguments */
    struct glstream_out outs[GLSTREAM_OUTS];
    int n_outs;
    int bad;                    /* an argument ran past the end or could not be read */
};

static inline uint32_t take_u32(const uint8_t **p)
{
    uint32_t v;

    memcpy(&v, *p, 4);
    *p += 4;
    return v;
}

static inline uint64_t take_u64(const uint8_t **p)
{
    uint64_t v;

    memcpy(&v, *p, 8);
    *p += 8;
    return v;
}

static inline float take_f32(const uint8_t **p)
{
    float v;

    memcpy(&v, *p, 4);
    *p += 4;
    return v;
}

static inline double take_f64(const uint8_t **p)
{
    double v;

    memcpy(&v, *p, 8);
    *p += 8;
    return v;
}

const void *in_array(struct glstream_call *s, const uint8_t **p);
void *out_array(struct glstream_call *s, const uint8_t **p);
void result(struct glstream_call *s, uint64_t value);

/* sync objects by the numbers the Amiga knows them by */
#define GLSTREAM_SYNCS 256
GLsync sync_of(struct glstream_call *s, uint32_t id);
uint64_t sync_id(struct glstream_call *s, GLsync sync);

void gl_load(void *(*get)(const char *));
extern const char *const gl_function_names[];
int gl_decode(struct glstream_call *s, uint32_t function, const uint8_t *p);

#endif
