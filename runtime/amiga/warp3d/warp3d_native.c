/* SPDX-License-Identifier: MIT */
/* warp3d.elf: the native half of our Warp3D.library, run by the emulator
 * (i386, no C library). It turns what the 68k program passed into the
 * commands of include/amithlon_3d_ring.h, writes them into the ring and
 * rings the doorbell, /dev/amithlon_3d.
 *
 * Amiga memory is this process's memory at the same addresses; the data in
 * it is big-endian. The library serialises the calls (one task at a time),
 * so there is no locking here.
 *
 * Built a second time for the host test (W3D_HOST): there Amiga addresses
 * are offsets into a buffer, and the doorbell is a call into the renderer.
 */
#include <stddef.h>
#include <stdint.h>

#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "warp3d_native.h"

#ifdef W3D_HOST
extern uint8_t *host_amiga;
#define AMIGA(a) ((void *)(host_amiga + (uint32_t)(a)))
#define ELFFUN
int host_set_ring(uint32_t address, uint32_t size);
int host_submit(uint32_t position);
int host_wait(uint32_t position);
void host_log(const char *format, ...);
#define write_log host_log
#else
#define AMIGA(a) ((void *)(uintptr_t)(a))
#define ELFFUN __attribute__((regparm(3)))
extern void write_log(const char *format, ...);
#endif

#ifndef W3D_HOST
/* gcc may call these for structure copies even here, and the GL client copies
 * arrays and images of up to 16 KiB with memcpy. By longwords: byte by byte gcc
 * makes of it a loop of movsb, several cycles each. */
void *memcpy(void *to, const void *from, size_t n)
{
    void *t = to;
    size_t longs = n >> 2;

    __asm__ volatile("rep movsl" : "+D"(t), "+S"(from), "+c"(longs) : : "memory");
    for (n &= 3; n; --n)
        __asm__ volatile("movsb" : "+D"(t), "+S"(from) : : "memory");
    return to;
}

void *memset(void *to, int value, size_t n)
{
    void *t = to;
    size_t longs = n >> 2;

    __asm__ volatile("rep stosl" : "+D"(t), "+c"(longs) : "a"((uint32_t)(uint8_t)value * 0x01010101u) : "memory");
    for (n &= 3; n; --n)
        __asm__ volatile("stosb" : "+D"(t) : "a"(value) : "memory");
    return to;
}
#else
#include <string.h>
#endif

/* ---- big-endian Amiga data ------------------------------------------------------- */

static uint32_t be32(uint32_t address)
{
    const uint8_t *p = AMIGA(address);

    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static float bef(uint32_t address)
{
    uint32_t v = be32(address);
    float f;

    /* gcc copies these as integers. A signalling NaN becomes a quiet one all the
     * same, as when they went through the FPU. */
    if (v << 1 > 0xff000000u)
        v |= 0x00400000;
    __builtin_memcpy(&f, &v, 4);
    return f;
}

static double bed(uint32_t address)
{
    uint64_t v = (uint64_t)be32(address) << 32 | be32(address + 4);
    double d;

    __builtin_memcpy(&d, &v, 8);
    return d;
}

static void put_be32(uint32_t address, uint32_t v)
{
    uint8_t *p = AMIGA(address);

    p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
}

static void put_bed(uint32_t address, double d)
{
    uint64_t v;

    __builtin_memcpy(&v, &d, 8);
    put_be32(address, (uint32_t)(v >> 32));
    put_be32(address + 4, (uint32_t)v);
}

/* ---- the doorbell -------------------------------------------------------------------- */

#ifndef W3D_HOST
/* i386 system calls through int 0x80, as the emulator makes them */
static long sys3(long number, long a, long b, long c)
{
    long result;

    __asm__ volatile("int $0x80" : "=a"(result) : "a"(number), "b"(a), "c"(b), "d"(c) : "memory");
    return result;
}
#define SYS_OPEN 5
#define SYS_IOCTL 54
#define O_RDWR 2
#define O_CLOEXEC 02000000
/* _IOW('W', n, size) */
#define IOW(n, size) ((1u << 30) | ((uint32_t)(size) << 16) | ('W' << 8) | (n))
static int doorbell = -1;

static int host_set_ring(uint32_t address, uint32_t size)
{
    uint32_t ring[2] = {address, size};

    return (int)sys3(SYS_IOCTL, doorbell, IOW(1, 8), (long)ring);
}

static int host_submit(uint32_t position)
{
    return (int)sys3(SYS_IOCTL, doorbell, IOW(2, 4), (long)&position);
}

static int host_wait(uint32_t position)
{
    return (int)sys3(SYS_IOCTL, doorbell, IOW(3, 4), (long)&position);
}
#endif
#define ENOTCONN 107
#define EAGAIN 11
#define EINTR 4

static struct {
    uint32_t ring, size, reply;
    uint32_t position, done, submitted;
    int ok;                     /* the ring is set; cleared for good when the renderer is lost */
    uint32_t current;           /* the context the ring's commands are for now */
    uint32_t stated;            /* the context whose "sent" is the state the renderer has; 0: none */
    uint32_t flushed;           /* the context whose R3D_FLUSH is the last command in the ring; 0: another command is */
    uint32_t next_context, next_texture;
    int said_lost;
} client;

static void lost(const char *why)
{
    if (!client.said_lost)
        write_log("warp3d: %s; no more 3D drawing\n", why);
    client.said_lost = 1;
    client.ok = 0;
}

static void submit(void)
{
    int result;

    if (!client.ok || client.submitted == client.position)
        return;
    result = host_submit(client.position);
    if (result == -ENOTCONN) {
        lost("the renderer is gone");
        return;
    }
    client.submitted = client.position;
}

/* Until the renderer has done everything up to "position"; 0 then. */
static int wait_for(uint32_t position)
{
    for (int tries = 0; tries < 8; ++tries) {
        int result;

        if ((int32_t)(client.done - position) >= 0)
            return 0;
        submit();
        if (!client.ok)
            return -1;
        result = host_wait(position);
        if (!result) {
            client.done = position;
            return 0;
        }
        if (result == -ENOTCONN) {
            lost("the renderer is gone");
            return -1;
        }
        if (result != -EAGAIN && result != -EINTR) {
            lost("waiting for the renderer failed");
            return -1;
        }
    }
    lost("the renderer does not answer");
    return -1;
}

static int room(uint32_t bytes)
{
    while (client.position + bytes - client.done > client.size)
        if (wait_for(client.position + bytes - client.size))
            return -1;
    return 0;
}

/* A command of "bytes" (header included) in the ring, its header filled in;
 * 0 if there is no ring. commit() makes it part of the ring. */
static struct r3d_header *reserve(uint16_t op, uint32_t bytes)
{
    uint32_t offset;
    struct r3d_header *header;

    bytes = R3D_ALIGN(bytes);
    if (!client.ok || bytes > client.size / 2)
        return 0;
    offset = client.position & (client.size - 1);
    if (offset + bytes > client.size) {
        uint32_t rest = client.size - offset;

        if (room(rest))
            return 0;
        header = AMIGA(client.ring + offset);
        header->op = R3D_WRAP;
        header->flags = 0;
        header->bytes = rest;
        client.position += rest;
        offset = 0;
    }
    if (room(bytes))
        return 0;
    header = AMIGA(client.ring + offset);
    header->op = op;
    header->flags = 0;
    header->bytes = bytes;
    return header;
}

static void commit(struct r3d_header *header)
{
    client.position += header->bytes;
    client.flushed = 0;
    if (client.position - client.submitted >= 32768)
        submit();
}

static int send(uint16_t op, const void *body, uint32_t bytes)
{
    struct r3d_header *h = reserve(op, sizeof(*h) + bytes);

    if (!h)
        return -1;
    memcpy(h + 1, body, bytes);
    commit(h);
    return 0;
}

/* The ring for the GL client (amiga/gl/gl_client.c), which shares it. */
void *w3dn_ring_reserve(uint16_t op, uint32_t bytes)
{
    return reserve(op, bytes);
}

void w3dn_ring_commit(void *header)
{
    commit(header);
    client.stated = 0;
}

/* Until the renderer has done everything sent so far; 0 then. */
int w3dn_ring_finish(void)
{
    if (!client.ok)
        return -1;
    submit();
    return wait_for(client.position);
}

uint32_t w3dn_ring_reply(void)
{
    return client.reply;
}

int w3dn_ring_ok(void)
{
    return client.ok;
}

ELFFUN uint32_t w3dn_version(void)
{
    return W3DN_VERSION;
}

ELFFUN uint32_t w3dn_init(uint32_t block, uint32_t size)
{
    int result;

#ifndef W3D_HOST
    if (doorbell < 0) {
        doorbell = (int)sys3(SYS_OPEN, (long)"/dev/amithlon_3d", O_RDWR | O_CLOEXEC, 0);
        if (doorbell < 0) {
            write_log("warp3d: /dev/amithlon_3d cannot be opened (%d): no 3D\n", doorbell);
            return (uint32_t)doorbell;
        }
    }
#endif
    if (size & (size - 1) || size < 65536)
        return (uint32_t)-22;
    memset(&client, 0, sizeof(client));
    client.ring = block;
    client.size = size;
    client.reply = block + size;
    client.next_context = client.next_texture = 1;
    result = host_set_ring(block, size);
    if (result) {
        write_log("warp3d: the doorbell refuses the ring (%d)\n", result);
        return (uint32_t)result;
    }
    client.ok = 1;
    write_log("warp3d: ring of %u KiB at 0x%08x\n", size >> 10, block);
    return 0;
}

ELFFUN uint32_t w3dn_available(void)
{
    if (!client.ok)
        return 0;
    /* a SUBMIT of what is already submitted: refused without a renderer */
    if (host_submit(client.position) == -ENOTCONN)
        return 0;
    client.submitted = client.position;
    client.said_lost = 0;
    return 1;
}

ELFFUN uint32_t w3dn_idle(void)
{
    submit();
    if (!client.ok)
        return 1;
    return host_wait(client.position) == 0;
}

/* ---- contexts ---------------------------------------------------------------------------- */

/* The native part of a context, in the memory the library allocated. */
struct native_context {
    uint32_t magic;
    uint32_t id;
    uint32_t enable;            /* every W3D state bit, also those of the library */
    struct r3d_state state;     /* what the program set; enable and the texture's part are in "sent" only */
    struct r3d_state sent;      /* the last R3D_STATE, good while client.stated is this context */
    struct r3d_target target;
    int state_dirty, target_dirty, buffers_dirty;
    int unflushed;              /* commands since its last R3D_FLUSH */
    int depth, stencil;
    uint32_t env;               /* the global texture environment */
    float env_color[4];
    uint32_t sent_enable, sent_env, sent_chroma_mode, sent_chroma_low, sent_chroma_high;
    float sent_env_color[4];
    uint32_t front_face;        /* W3D_CW, W3D_CCW (W3D_SetFrontFace) */
    int chroma_disabled;        /* W3D_CHROMATEST was disabled by the program */
    int have_current;           /* W3D_SetCurrentColor was called: */
    float current[4];
};
_Static_assert(sizeof(struct native_context) <= W3DN_CONTEXT_BYTES, "W3DN_CONTEXT_BYTES is too small");

#define TEXTURE_LEVELS 12   /* 2048 texels down to 1 */

struct native_texture {
    uint32_t magic;
    uint32_t id;
    uint32_t format, width, height, image, palette;
    uint32_t env;
    float env_color[4];
    uint32_t chroma_mode, chroma_low, chroma_high;
    struct r3d_texture_params params;
    int params_dirty, mipmaps;
    /* The program's images, level 0 first, and the levels not sent since
     * they were given (a bit each): as Warp3D's drivers do, an image goes to
     * the renderer when a drawing next uses the texture, and until then the
     * program may still fill it. The list of W3D_AllocTexObj is read then too. */
    uint32_t images[TEXTURE_LEVELS];
    uint32_t pending;
    uint32_t mipmap_list, mipmap_mask;
};
_Static_assert(sizeof(struct native_texture) <= W3DN_TEXTURE_BYTES, "W3DN_TEXTURE_BYTES is too small");

#define CONTEXT_MAGIC 0x57334443u   /* W3DC */
#define TEXTURE_MAGIC 0x57334454u   /* W3DT */

static struct native_context *context_of(uint32_t native)
{
    struct native_context *c = native ? AMIGA(native) : 0;

    return c && c->magic == CONTEXT_MAGIC ? c : 0;
}

static struct native_texture *texture_of(uint32_t native)
{
    struct native_texture *t = native ? AMIGA(native) : 0;

    return t && t->magic == TEXTURE_MAGIC ? t : 0;
}

/* The native part of the W3D_Texture at this address. */
static struct native_texture *texture_at(uint32_t texture)
{
    return texture ? texture_of(be32(texture + W3D_TEXTURE_DRIVER)) : 0;
}

ELFFUN uint32_t w3dn_context_new(uint32_t native, uint32_t flags)
{
    struct native_context *c = AMIGA(native);

    (void)flags;
    memset(c, 0, sizeof(*c));
    c->magic = CONTEXT_MAGIC;
    c->id = client.next_context++;
    /* Z writes are on from the start, as in 4.2a: programs that enable
     * only W3D_ZBUFFER rely on it. Gouraud shading and perspective are off
     * there until enabled; here they are on, for what was made with this
     * library. */
    c->enable = W3D_AUTOTEXMANAGEMENT | W3D_GOURAUD | W3D_PERSPECTIVE | W3D_ZBUFFERUPDATE;
    c->front_face = W3D_CW;     /* Warp3D's default (library.c) */
    c->state.blend_source = W3D_SRC_ALPHA;
    c->state.blend_destination = W3D_ONE_MINUS_SRC_ALPHA;
    c->state.alpha_function = W3D_A_ALWAYS;
    c->state.depth_function = W3D_Z_LESS;
    c->state.stencil_function = W3D_ST_ALWAYS;
    c->state.stencil_mask = 0xff;
    c->state.stencil_fail = c->state.stencil_depth_fail = c->state.stencil_pass = W3D_ST_KEEP;
    c->state.stencil_write_mask = 0xff;
    c->state.color_mask = 15;
    c->state.fog_mode = W3D_FOG_LINEAR;
    c->state.fog_end = 1.0f;
    c->state.scissor_width = c->state.scissor_height = 0x7fff;
    c->state.chroma_mode = W3D_CHROMATEST_NONE;
    c->state.logic_op = W3D_LO_COPY;
    /* W3D_MODULATE until W3D_SetTexEnv says otherwise: Warp3D 4.2a's
     * W3D_CreateContext sets it, and W3D_Permedia2 clears its texture data
     * (Permedia2 mode 0, modulate) */
    c->env = W3D_MODULATE;
    c->state_dirty = c->target_dirty = c->buffers_dirty = 1;
    return 0;
}

/* The ring's commands from here on are for this context. */
static int make_current(struct native_context *c)
{
    if (client.current != c->id) {
        struct r3d_context k = {c->id, 0};

        if (send(R3D_CONTEXT, &k, sizeof(k)))
            return -1;
        client.current = c->id;
        client.stated = 0;
        c->state_dirty = c->target_dirty = c->buffers_dirty = 1;
    }
    return 0;
}

/* And they draw into, or read, its target and buffers. */
static int select_context(struct native_context *c)
{
    if (make_current(c))
        return -1;
    c->unflushed = 1;
    if (c->target_dirty) {
        if (!c->target.address || send(R3D_TARGET, &c->target, sizeof(c->target)))
            return -1;
        c->target_dirty = 0;
        client.stated = 0;
    }
    if (c->buffers_dirty) {
        struct r3d_buffers b = {(uint32_t)c->depth, (uint32_t)c->stencil};

        if (send(R3D_BUFFERS, &b, sizeof(b)))
            return -1;
        c->buffers_dirty = 0;
    }
    return 0;
}

ELFFUN uint32_t w3dn_context_free(uint32_t native)
{
    struct native_context *c = context_of(native);
    struct r3d_context k;

    if (!c)
        return 0;
    k.id = c->id;
    k.destroy = 1;
    send(R3D_CONTEXT, &k, sizeof(k));
    client.stated = 0;
    if (client.current == c->id)
        client.current = 0;
    submit();
    c->magic = 0;
    return 0;
}

ELFFUN uint32_t w3dn_set_target(uint32_t native, uint32_t args)
{
    struct native_context *c = context_of(native);
    /* args: address, bytes per row, width, height, format, and for
     * W3D_FMT_CLUT the 256 colours of the screen (0x00RRGGBB) */
    struct r3d_target t = {be32(args), be32(args + 4), be32(args + 8), be32(args + 12), be32(args + 16), 0};

    if (!c)
        return (uint32_t)W3D_ILLEGALINPUT;
    if (t.format == W3D_FMT_CLUT)
        t.palette = be32(args + 20);
    if (!(t.format & (W3D_FMT_DRAWABLE | W3D_FMT_CLUT)) || (t.format & (t.format - 1)) || !t.width || !t.height ||
        (t.format == W3D_FMT_CLUT && !t.palette))
        return (uint32_t)W3D_UNSUPPORTEDFMT;
    if (t.address != c->target.address || t.bytes_per_row != c->target.bytes_per_row ||
        t.width != c->target.width || t.height != c->target.height || t.format != c->target.format ||
        t.palette != c->target.palette) {
        c->target = t;
        c->target_dirty = 1;
        if (c->state.scissor_width == 0x7fff) {
            c->state.scissor_width = (int32_t)t.width;
            c->state.scissor_height = (int32_t)t.height;
        }
    }
    return W3D_SUCCESS;
}

/* states the library keeps, the renderer does not need, or both */
#define LIBRARY_STATES (W3D_AUTOTEXMANAGEMENT | W3D_SYNCHRON | W3D_INDIRECT | W3D_GLOBALTEXENV | \
                        W3D_DOUBLEHEIGHT | W3D_FAST | W3D_AUTOCLIP | W3D_DITHERING)
#define DRAWN_STATES (W3D_TEXMAPPING | W3D_PERSPECTIVE | W3D_GOURAUD | W3D_ZBUFFER | W3D_ZBUFFERUPDATE | \
                      W3D_BLENDING | W3D_FOGGING | W3D_LOGICOP | W3D_STENCILBUFFER | W3D_ALPHATEST | \
                      W3D_SPECULAR | W3D_SCISSOR | W3D_CHROMATEST | W3D_CULLFACE)
/* can be enabled but are not drawn: antialiasing (ignored, as a hint) */
#define IGNORED_STATES (W3D_ANTI_POINT | W3D_ANTI_LINE | W3D_ANTI_POLYGON | W3D_ANTI_FULLSCREEN)

ELFFUN uint32_t w3dn_set_state(uint32_t native, uint32_t bit, uint32_t action)
{
    struct native_context *c = context_of(native);

    if (!c || (action != W3D_ENABLE && action != W3D_DISABLE))
        return (uint32_t)W3D_ILLEGALINPUT;
    if (bit & ~(LIBRARY_STATES | DRAWN_STATES | IGNORED_STATES))
        return (uint32_t)W3D_UNSUPPORTEDSTATE;
    if (action == W3D_ENABLE)
        c->enable |= bit;
    else
        c->enable &= ~bit;
    if (bit & W3D_CHROMATEST)
        c->chroma_disabled = action == W3D_DISABLE;
    if (bit & DRAWN_STATES)
        c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_get_state(uint32_t native, uint32_t bit)
{
    struct native_context *c = context_of(native);

    return c && (c->enable & bit) == bit ? W3D_ENABLED : W3D_DISABLED;
}

ELFFUN uint32_t w3dn_alpha_mode(uint32_t native, uint32_t mode, uint32_t reference)
{
    struct native_context *c = context_of(native);

    if (!c || mode < W3D_A_NEVER || mode > W3D_A_ALWAYS)
        return (uint32_t)W3D_UNSUPPORTEDATEST;
    c->state.alpha_function = mode;
    if (reference)
        c->state.alpha_reference = bef(reference);
    c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_blend_mode(uint32_t native, uint32_t source, uint32_t destination)
{
    struct native_context *c = context_of(native);

    if (!c || source < W3D_ZERO || source > W3D_ONE_MINUS_CONSTANT_ALPHA || destination < W3D_ZERO ||
        destination > W3D_ONE_MINUS_CONSTANT_ALPHA || destination == W3D_SRC_ALPHA_SATURATE)
        return (uint32_t)W3D_UNSUPPORTEDBLEND;
    c->state.blend_source = source;
    c->state.blend_destination = destination;
    c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_zcompare(uint32_t native, uint32_t mode)
{
    struct native_context *c = context_of(native);

    if (!c || mode < W3D_Z_NEVER || mode > W3D_Z_ALWAYS)
        return (uint32_t)W3D_UNSUPPORTEDZCMP;
    c->state.depth_function = mode;
    c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_fog(uint32_t native, uint32_t fog, uint32_t mode)
{
    struct native_context *c = context_of(native);

    if (!c || mode < W3D_FOG_LINEAR || mode > W3D_FOG_INTERPOLATED)
        return (uint32_t)W3D_UNSUPPORTEDFOG;
    c->state.fog_mode = mode;
    if (fog) {
        c->state.fog_start = bef(fog);
        c->state.fog_end = bef(fog + 4);
        c->state.fog_density = bef(fog + 8);
        c->state.fog_color[0] = bef(fog + 12);
        c->state.fog_color[1] = bef(fog + 16);
        c->state.fog_color[2] = bef(fog + 20);
    }
    c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_current_color(uint32_t native, uint32_t color)
{
    struct native_context *c = context_of(native);

    if (c && color) {
        for (uint32_t i = 0; i < 4; ++i)
            c->current[i] = bef(color + 4 * i);
        c->have_current = 1;
    }
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_color_mask(uint32_t native, uint32_t mask)
{
    struct native_context *c = context_of(native);

    if (c) {
        c->state.color_mask = mask & 15;
        c->state_dirty = 1;
    }
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_stencil_func(uint32_t native, uint32_t args)
{
    struct native_context *c = context_of(native);
    uint32_t function = be32(args);

    if (!c || function < W3D_ST_NEVER || function > W3D_ST_NOTEQUAL)
        return (uint32_t)W3D_UNSUPPORTEDSTTEST;
    c->state.stencil_function = function;
    c->state.stencil_reference = be32(args + 4) & 0xff;
    c->state.stencil_mask = be32(args + 8) & 0xff;
    c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_stencil_op(uint32_t native, uint32_t args)
{
    struct native_context *c = context_of(native);
    uint32_t ops[3] = {be32(args), be32(args + 4), be32(args + 8)};

    if (!c)
        return (uint32_t)W3D_ILLEGALINPUT;
    for (int i = 0; i < 3; ++i)
        if (ops[i] < W3D_ST_KEEP || ops[i] > W3D_ST_INVERT)
            return (uint32_t)W3D_UNSUPPORTEDSTTEST;
    c->state.stencil_fail = ops[0];
    c->state.stencil_depth_fail = ops[1];
    c->state.stencil_pass = ops[2];
    c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_write_mask(uint32_t native, uint32_t mask)
{
    struct native_context *c = context_of(native);

    if (c) {
        c->state.stencil_write_mask = mask & 0xff;
        c->state_dirty = 1;
    }
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_scissor(uint32_t native, uint32_t scissor)
{
    struct native_context *c = context_of(native);

    if (!c)
        return (uint32_t)W3D_ILLEGALINPUT;
    if (scissor) {
        c->state.scissor_x = (int32_t)be32(scissor);
        c->state.scissor_y = (int32_t)be32(scissor + 4);
        c->state.scissor_width = (int32_t)be32(scissor + 8);
        c->state.scissor_height = (int32_t)be32(scissor + 12);
    } else {
        c->state.scissor_x = c->state.scissor_y = 0;
        c->state.scissor_width = (int32_t)c->target.width;
        c->state.scissor_height = (int32_t)c->target.height;
    }
    c->state_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_logic_op(uint32_t native, uint32_t operation)
{
    struct native_context *c = context_of(native);

    if (!c || operation < W3D_LO_CLEAR || operation > W3D_LO_SET)
        return (uint32_t)W3D_UNSUPPORTEDLOGICOP;
    /* OpenGL ES draws no logic operations: only COPY, the normal case */
    if (operation != W3D_LO_COPY)
        return (uint32_t)W3D_UNSUPPORTEDLOGICOP;
    c->state.logic_op = operation;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_tex_env(uint32_t native, uint32_t texture_native, uint32_t args)
{
    struct native_context *c = context_of(native);
    struct native_texture *t = texture_of(texture_native);
    uint32_t mode = be32(args), color = be32(args + 4);
    float *rgba;

    if (!c || mode < W3D_REPLACE || mode > W3D_BLEND)
        return (uint32_t)W3D_UNSUPPORTEDTEXENV;
    /* with W3D_GLOBALTEXENV (or without a texture) the context's */
    if ((c->enable & W3D_GLOBALTEXENV) || !t) {
        c->env = mode;
        rgba = c->env_color;
    } else {
        t->env = mode;
        rgba = t->env_color;
    }
    if (color)
        for (int i = 0; i < 4; ++i)
            rgba[i] = bef(color + 4 * (uint32_t)i);
    return W3D_SUCCESS;
}

/* ---- textures ---------------------------------------------------------------------------- */

static const unsigned int texel_bytes[W3D_TEXFORMATS] = {0, 1, 2, 2, 3, 2, 4, 1, 1, 2, 1, 4};

/* An image, or the part of "width" by "height" texels at (x, y) of one (width
 * 0: all of it), from "data" in rows of "row" bytes. The texels go into the
 * ring with the command, so the program's memory is read here and now: its
 * pointer to a part "is only temporary, it may be reused immediatly"
 * (W3D_UpdateTexSubImage), and a whole image may be changed or freed after
 * the drawing that used it. The renderer used to read the address when it
 * came to the command, some time after the call had returned. What does not
 * fit a command is left to the renderer to read, and waited for. */
static int send_image(struct native_texture *t, uint32_t data, uint32_t level, uint32_t x, uint32_t y,
                      uint32_t width, uint32_t height, uint32_t row)
{
    struct r3d_texture k = {0};
    uint32_t w = t->width >> level, h = t->height >> level, bytes = texel_bytes[t->format];
    uint32_t part_width, part_height, palette = t->format == W3D_CHUNKY ? 1024 : 0;
    struct r3d_header *header;

    k.id = t->id;
    k.format = t->format;
    k.width = w ? w : 1;
    k.height = h ? h : 1;
    k.level = level;
    k.x = x, k.y = y, k.part_width = width, k.part_height = height;
    k.mipmaps = !level && t->mipmaps;
    part_width = width ? width : k.width;
    part_height = width ? height : k.height;
    if (!row)
        row = part_width * bytes;
    header = reserve(R3D_TEXTURE, (uint32_t)(sizeof(*header) + sizeof(k)) + palette + part_width * part_height * bytes);
    if (header) {
        uint8_t *to = (uint8_t *)(header + 1) + sizeof(k);

        k.inline_data = 1;
        memcpy(header + 1, &k, sizeof(k));
        if (palette) {
            memcpy(to, AMIGA(t->palette), 1024);
            to += 1024;
        }
        for (uint32_t i = 0; i < part_height; ++i)
            memcpy(to + i * part_width * bytes, AMIGA(data + i * row), part_width * bytes);
        commit(header);
        return 0;
    }
    if (!client.ok)
        return -1;
    /* the renderer reads the part at (x, y) of an image: its start is put
     * back by (x, y) so that the rectangle lands on the data */
    k.address = data - y * row - x * bytes;
    k.bytes_per_row = row;
    k.palette = t->palette;
    if (send(R3D_TEXTURE, &k, sizeof(k)))
        return -1;
    return wait_for(client.position);
}

ELFFUN uint32_t w3dn_texture_new(uint32_t texture_native, uint32_t args)
{
    struct native_texture *t = AMIGA(texture_native);
    uint32_t format = be32(args), width = be32(args + 4), height = be32(args + 8), image = be32(args + 12),
             palette = be32(args + 16), mipmap_mask = be32(args + 20), mipmaps = be32(args + 24);

    if (format < W3D_CHUNKY || format >= W3D_TEXFORMATS)
        return (uint32_t)W3D_UNSUPPORTEDTEXFMT;
    if (!width || !height || width > 2048 || height > 2048)
        return (uint32_t)W3D_UNSUPPORTEDTEXSIZE;
    if (!image)
        return (uint32_t)W3D_ILLEGALINPUT;
    if (format == W3D_CHUNKY && !palette)
        return (uint32_t)W3D_NOPALETTE;
    memset(t, 0, sizeof(*t));
    t->magic = TEXTURE_MAGIC;
    t->id = client.next_texture++;
    t->format = format;
    t->width = width;
    t->height = height;
    t->image = image;
    t->palette = palette;
    t->env = W3D_MODULATE;
    t->chroma_mode = W3D_CHROMATEST_NONE;
    t->params.id = t->id;
    t->params.min_filter = t->params.mag_filter = W3D_NEAREST;
    t->params.wrap_s = t->params.wrap_t = W3D_REPEAT;
    t->params_dirty = 1;
    /* Warp3D's drivers take the image into video memory when a drawing
     * first needs the texture, and the image must stay valid until then:
     * programs may fill it after W3D_AllocTexObj. ReBirth makes its
     * textures that way; taken at once they were single colours. */
    t->images[0] = image;
    t->pending = 1;
    t->mipmap_list = mipmaps;
    t->mipmap_mask = mipmap_mask;
    t->mipmaps = 1;
    return W3D_SUCCESS;
}

static uint32_t texture_levels(const struct native_texture *t)
{
    uint32_t n = 1;

    while (n < TEXTURE_LEVELS && ((t->width >> n) || (t->height >> n)))
        ++n;
    return n;
}

/* The list of W3D_ATO_MIPMAPPTRS: it has the levels that W3D_ATO_MIPMAP's
 * mask does not name (bit 0: level 1), in their order, and ends with 0; the
 * levels the mask names, and any the list does not reach, are made from the
 * first image. (Entry n used to be taken for level n + 1 whatever the mask
 * said, and with a list no level was made.) */
static void take_mipmap_list(struct native_texture *t)
{
    uint32_t levels = texture_levels(t), list = t->mipmap_list, made = 0;

    t->mipmap_list = 0;
    for (uint32_t level = 1; level < levels; ++level) {
        uint32_t image = 0;

        if (list && !(t->mipmap_mask >> (level - 1) & 1)) {
            image = be32(list);
            if (image)
                list += 4;
            else
                list = 0;
        }
        if (image)
            t->images[level] = image, t->pending |= 1u << level;
        else
            made = 1;
    }
    t->mipmaps = made;
}

/* The images not sent yet, for a drawing with the texture. After the first
 * image the renderer makes the smaller levels again, if any are made or a
 * filter needs them: the program's own levels then go on top once more. */
static int send_pending_image(struct native_texture *t)
{
    uint32_t levels;

    if (!t || !t->pending)
        return 0;
    if (t->mipmap_list)
        take_mipmap_list(t);
    levels = texture_levels(t);
    if (t->pending & 1)
        for (uint32_t level = 1; level < levels; ++level)
            if (t->images[level])
                t->pending |= 1u << level;
    for (uint32_t level = 0; level < levels; ++level)
        if (t->pending >> level & 1) {
            t->pending &= ~(1u << level);
            if (send_image(t, t->images[level], level, 0, 0, 0, 0, 0))
                return -1;
        }
    t->pending = 0;
    return 0;
}

ELFFUN uint32_t w3dn_texture_free(uint32_t texture_native)
{
    struct native_texture *t = texture_of(texture_native);
    struct r3d_id k;

    if (!t)
        return 0;
    k.id = t->id;
    k.reserved = 0;
    send(R3D_TEXTURE_FREE, &k, sizeof(k));
    t->magic = 0;
    return 0;
}

ELFFUN uint32_t w3dn_texture_image(uint32_t texture_native, uint32_t args)
{
    struct native_texture *t = texture_of(texture_native);
    uint32_t image = be32(args), level = be32(args + 4), palette = be32(args + 8), scissor = be32(args + 12),
             source_bpr = be32(args + 16);
    uint32_t x, y, w, h, level_width, level_height;

    if (!t || level >= TEXTURE_LEVELS || (!image && !scissor))
        return (uint32_t)W3D_ILLEGALINPUT;
    if (palette)
        t->palette = palette;
    if (t->format == W3D_CHUNKY && !t->palette)
        return (uint32_t)W3D_NOPALETTE;
    if (!scissor) {
        /* W3D_UpdateTexImage: "the copy there will be replaced by the new
         * image as soon as the texture is used again for rendering" */
        if (t->mipmap_list)
            take_mipmap_list(t);
        t->images[level] = image;
        t->pending |= 1u << level;
        return W3D_SUCCESS;
    }
    /* W3D_UpdateTexSubImage: a part, on top of the images given so far. The
     * image holds the rectangle only, rows of source_bpr bytes (0: the
     * rectangle's width), and is the program's again when this returns.
     * Without an image the rectangle is what the program changed in the
     * level's own image. */
    if (send_pending_image(t))
        return (uint32_t)W3D_QUEUEFAILED;
    x = be32(scissor), y = be32(scissor + 4), w = be32(scissor + 8), h = be32(scissor + 12);
    level_width = t->width >> level ? t->width >> level : 1;
    level_height = t->height >> level ? t->height >> level : 1;
    if (!w || !h || x + w > level_width || y + h > level_height)
        return (uint32_t)W3D_ILLEGALINPUT;
    if (!image) {
        if (!t->images[level])
            return (uint32_t)W3D_ILLEGALINPUT;
        source_bpr = level_width * texel_bytes[t->format];
        image = t->images[level] + y * source_bpr + x * texel_bytes[t->format];
    }
    return send_image(t, image, level, x, y, w, h, source_bpr) ? (uint32_t)W3D_QUEUEFAILED : W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_texture_filter(uint32_t texture_native, uint32_t min, uint32_t mag)
{
    struct native_texture *t = texture_of(texture_native);

    if (!t || min < W3D_NEAREST || min > W3D_LINEAR_MIP_LINEAR || mag < W3D_NEAREST || mag > W3D_LINEAR)
        return (uint32_t)W3D_UNSUPPORTEDFILTER;
    t->params.min_filter = min;
    t->params.mag_filter = mag;
    t->params_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_texture_wrap(uint32_t texture_native, uint32_t s, uint32_t t_mode)
{
    struct native_texture *t = texture_of(texture_native);

    if (!t || s < W3D_REPEAT || s > W3D_CLAMP || t_mode < W3D_REPEAT || t_mode > W3D_CLAMP)
        return (uint32_t)W3D_UNSUPPORTEDWRAPMODE;
    t->params.wrap_s = s;
    t->params.wrap_t = t_mode;
    t->params_dirty = 1;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_chroma(uint32_t texture_native, uint32_t args)
{
    struct native_texture *t = texture_of(texture_native);
    uint32_t mode = be32(args + 8);

    if (!t || mode < W3D_CHROMATEST_NONE || mode > W3D_CHROMATEST_EXCLUSIVE)
        return (uint32_t)W3D_ILLEGALINPUT;
    t->chroma_low = be32(args);
    t->chroma_high = be32(args + 4);
    t->chroma_mode = mode;
    return W3D_SUCCESS;
}

/* ---- drawing ----------------------------------------------------------------------------- */

/* Every byte the same (all members are longwords, floats among them). */
static int same_state(const struct r3d_state *a, const struct r3d_state *b)
{
    typedef uint32_t __attribute__((may_alias)) any32;
    const any32 *p = (const any32 *)(const void *)a, *q = (const any32 *)(const void *)b;

    for (uint32_t i = 0; i < sizeof(*a) / 4; ++i)
        if (p[i] != q[i])
            return 0;
    return 1;
}

/* The state for drawing with this texture, sent if it changed. Programs set
 * the same modes again before every polygon: what is then the same as the last
 * R3D_STATE, every byte of it, is not sent. The renderer keeps a context's
 * state until the next one; but it skips commands after one that fails (a
 * bitmap it cannot read), so after a change of context or target, a flush and
 * the GL client's commands the next one goes in any case (client.stated). */
static int send_state(struct native_context *c, struct native_texture *t)
{
    uint32_t enable = c->enable & DRAWN_STATES, env = c->env, chroma_mode = W3D_CHROMATEST_NONE;
    uint32_t chroma_low = 0, chroma_high = 0;
    const float *env_color = c->env_color;

    /* 4.2a's drivers clip drawing and clears to the scissor rectangle
     * whether W3D_SCISSOR is enabled or not (W3D_Permedia2 and
     * W3D_AvengerBE, also after W3D_DISABLE); only W3D_SetScissor and
     * W3D_SetDrawRegion without one take it away. */
    if (c->state.scissor_x > 0 || c->state.scissor_y > 0 ||
        (int64_t)c->state.scissor_x + c->state.scissor_width < (int64_t)c->target.width ||
        (int64_t)c->state.scissor_y + c->state.scissor_height < (int64_t)c->target.height)
        enable |= W3D_SCISSOR;
    else
        enable &= ~W3D_SCISSOR;
    if (!t)
        enable &= ~W3D_TEXMAPPING;
    if (t && !(c->enable & W3D_GLOBALTEXENV)) {
        env = t->env;
        env_color = t->env_color;
    }
    if (t) {
        chroma_mode = t->chroma_mode;
        chroma_low = t->chroma_low;
        chroma_high = t->chroma_high;
        /* The autodoc of W3D_SetChromaTestBounds has its mode switch the
         * test on and off (W3D_CHROMATEST_NONE "disable chroma testing"),
         * and programs rely on that: Wipeout 2097 sets black as the key of
         * its textures and never enables W3D_CHROMATEST, and its HUD and
         * the ships' shadows came out as black boxes. A texture's key is
         * therefore used unless the program disabled W3D_CHROMATEST. */
        if (chroma_mode != W3D_CHROMATEST_NONE && !c->chroma_disabled)
            enable |= W3D_CHROMATEST;
    }
    if (enable != c->sent_enable || env != c->sent_env || chroma_mode != c->sent_chroma_mode ||
        chroma_low != c->sent_chroma_low || chroma_high != c->sent_chroma_high ||
        env_color[0] != c->sent_env_color[0] || env_color[1] != c->sent_env_color[1] ||
        env_color[2] != c->sent_env_color[2] || env_color[3] != c->sent_env_color[3])
        c->state_dirty = 1;
    if (c->state_dirty) {
        struct r3d_state s = c->state;

        s.enable = enable;
        s.texture_env = env;
        for (int i = 0; i < 4; ++i)
            s.env_color[i] = c->sent_env_color[i] = env_color[i];
        s.chroma_mode = chroma_mode;
        s.chroma_low = chroma_low;
        s.chroma_high = chroma_high;
        s.cull = !(enable & W3D_CULLFACE) ? R3D_CULL_NONE
                 : c->front_face == W3D_CW ? R3D_CULL_FRONT_CW : R3D_CULL_FRONT_CCW;
        if (client.stated != c->id || !same_state(&s, &c->sent)) {
            if (send(R3D_STATE, &s, sizeof(s)))
                return -1;
            c->sent = s;
            client.stated = c->id;
        }
        c->sent_enable = enable;
        c->sent_env = env;
        c->sent_chroma_mode = chroma_mode;
        c->sent_chroma_low = chroma_low;
        c->sent_chroma_high = chroma_high;
        c->state_dirty = 0;
    }
    if (send_pending_image(t))
        return -1;
    if (t && t->params_dirty) {
        if (send(R3D_TEXTURE_PARAMS, &t->params, sizeof(t->params)))
            return -1;
        t->params_dirty = 0;
    }
    return 0;
}

static void vertex(struct r3d_vertex *v, uint32_t at)
{
    v->x = bef(at + W3D_VERTEX_X);
    v->y = bef(at + W3D_VERTEX_Y);
    v->z = (float)bed(at + W3D_VERTEX_Z);
    v->w = bef(at + W3D_VERTEX_W);
    v->u = bef(at + W3D_VERTEX_U);
    v->v = bef(at + W3D_VERTEX_V);
    v->r = bef(at + W3D_VERTEX_COLOR);
    v->g = bef(at + W3D_VERTEX_COLOR + 4);
    v->b = bef(at + W3D_VERTEX_COLOR + 8);
    v->a = bef(at + W3D_VERTEX_COLOR + 12);
    v->specular[0] = bef(at + W3D_VERTEX_SPEC);
    v->specular[1] = bef(at + W3D_VERTEX_SPEC + 4);
    v->specular[2] = bef(at + W3D_VERTEX_SPEC + 8);
    v->reserved = 0;
}

/* V4: vertices out of the program's arrays (w3dn_draw_array) */
struct arrays {
    uint32_t base, index_type, indices;
    uint32_t vertices, vstride, vmode;
    uint32_t texcoords, tstride, toff_v, toff_w, tflags;
    float tscale_u, tscale_v;   /* normalized coordinates into texels */
    uint32_t colors, cstride, cformat, cmode;
    float color[4];
};

/* Vertex i of what is being drawn: the vertex itself, or its pointer; or
 * out of the arrays. */
struct source {
    uint32_t array;
    int pointers;
    const struct arrays *arrays;
    const float *flat;          /* the colour of every vertex, or 0 */
};

static uint32_t array_index(const struct arrays *a, uint32_t i)
{
    switch (a->index_type) {
    case W3D_INDEX_UBYTE: return *(const uint8_t *)AMIGA(a->indices + i);
    case W3D_INDEX_UWORD: {
        const uint8_t *p = AMIGA(a->indices + 2 * i);

        return (uint32_t)p[0] << 8 | p[1];
    }
    case W3D_INDEX_ULONG: return be32(a->indices + 4 * i);
    default: return a->base + i;
    }
}

static float color_part(const struct arrays *a, uint32_t at, uint32_t k)
{
    if (a->cformat == W3D_COLOR_UBYTE)
        return (float)*(const uint8_t *)AMIGA(at + k) / 255.0f;
    return bef(at + 4 * k);
}

static void array_vertex(struct r3d_vertex *v, const struct arrays *a, uint32_t i)
{
    uint32_t n = array_index(a, i), at = a->vertices + n * a->vstride;

    v->x = a->vmode == W3D_VERTEX_D_D_D ? (float)bed(at) : bef(at);
    v->y = a->vmode == W3D_VERTEX_D_D_D ? (float)bed(at + 8) : bef(at + 4);
    v->z = a->vmode == W3D_VERTEX_F_F_F ? bef(at + 8) : a->vmode == W3D_VERTEX_F_F_D ? (float)bed(at + 8)
                                                                                     : (float)bed(at + 16);
    if (a->texcoords) {
        uint32_t t = a->texcoords + n * a->tstride;

        v->u = bef(t) * a->tscale_u;
        v->v = bef(t + a->toff_v) * a->tscale_v;
        v->w = bef(t + a->toff_w);
    } else {
        v->u = v->v = 0.0f;
        v->w = 1.0f;
    }
    if (a->colors) {
        uint32_t c = a->colors + n * a->cstride;

        switch (a->cmode) {
        case W3D_CMODE_RGB:
            v->r = color_part(a, c, 0), v->g = color_part(a, c, 1), v->b = color_part(a, c, 2), v->a = 1.0f;
            break;
        case W3D_CMODE_BGR:
            v->b = color_part(a, c, 0), v->g = color_part(a, c, 1), v->r = color_part(a, c, 2), v->a = 1.0f;
            break;
        case W3D_CMODE_ARGB:
            v->a = color_part(a, c, 0), v->r = color_part(a, c, 1), v->g = color_part(a, c, 2);
            v->b = color_part(a, c, 3);
            break;
        case W3D_CMODE_BGRA:
            v->b = color_part(a, c, 0), v->g = color_part(a, c, 1), v->r = color_part(a, c, 2);
            v->a = color_part(a, c, 3);
            break;
        default:    /* W3D_CMODE_RGBA */
            v->r = color_part(a, c, 0), v->g = color_part(a, c, 1), v->b = color_part(a, c, 2);
            v->a = color_part(a, c, 3);
            break;
        }
    } else {
        v->r = a->color[0], v->g = a->color[1], v->b = a->color[2], v->a = a->color[3];
    }
    v->specular[0] = v->specular[1] = v->specular[2] = 0.0f;
    v->reserved = 0;
}

static uint32_t vertex_address(const struct source *s, uint32_t i)
{
    return s->pointers ? be32(s->array + 4 * i) : s->array + W3D_VERTEX_SIZE * i;
}

#define CHUNK 1024              /* vertices per command */

static int draw_command(uint32_t primitive, uint32_t texture, float size, const struct source *s,
                        const uint32_t *indices, uint32_t count)
{
    struct r3d_header *h = reserve(R3D_DRAW, sizeof(*h) + sizeof(struct r3d_draw) + count * sizeof(struct r3d_vertex));
    struct r3d_draw *d;
    struct r3d_vertex *v;

    if (!h)
        return -1;
    d = (struct r3d_draw *)(h + 1);
    d->primitive = primitive;
    d->texture = texture;
    d->size = size;
    d->count = count;
    v = (struct r3d_vertex *)(d + 1);
    for (uint32_t i = 0; i < count; ++i) {
        if (s->arrays)
            array_vertex(&v[i], s->arrays, indices[i]);
        else
            vertex(&v[i], vertex_address(s, indices[i]));
        if (s->flat)
            v[i].r = s->flat[0], v[i].g = s->flat[1], v[i].b = s->flat[2], v[i].a = s->flat[3];
    }
    commit(h);
    return 0;
}

/* Draws vertices 0 .. count-1 of the source as the primitive, in commands
 * of CHUNK vertices at most. */
static int draw_vertices(uint32_t primitive, uint32_t texture, float size, const struct source *s, uint32_t count)
{
    uint32_t indices[CHUNK + 1];
    uint32_t first = 0;

    if (count > 0x100000)
        return -1;
    while (first < count) {
        uint32_t n = 0, step;

        switch (primitive) {
        case R3D_TRIANGLE_FAN:
            /* every command starts with the fan's centre */
            if (first == 0)
                first = 1;
            if (count - first < 2)
                return 0;
            indices[n++] = 0;
            for (uint32_t i = first; i < count && n < CHUNK; ++i)
                indices[n++] = i;
            /* the next command goes on from the last vertex of this one */
            step = first + n - 1 >= count ? n : n - 2;
            break;
        case R3D_TRIANGLE_STRIP:
        case R3D_LINE_STRIP:
            for (uint32_t i = first; i < count && n < CHUNK; ++i)
                indices[n++] = i;
            /* the next command repeats the last two (one) vertices; an even
             * step keeps the strip's triangles in turn */
            step = primitive == R3D_LINE_STRIP ? n - 1 : (n - 2) & ~1u;
            if (n + first >= count)
                step = n;
            break;
        case R3D_LINE_LOOP:
            if (count <= CHUNK) {
                for (uint32_t i = 0; i < count; ++i)
                    indices[n++] = i;
                step = n;
                break;
            }
            /* too long for one: a strip, closed at the end */
            for (uint32_t i = first; i < count && n < CHUNK; ++i)
                indices[n++] = i;
            if (n + first >= count) {
                indices[n++] = 0;
                step = n;
            } else {
                step = n - 1;
            }
            if (draw_command(R3D_LINE_STRIP, texture, size, s, indices, n))
                return -1;
            first += step;
            continue;
        default:
            /* lists: whole primitives per command */
            for (uint32_t i = first; i < count && n < CHUNK - 2; ++i)
                indices[n++] = i;
            if (primitive == R3D_TRIANGLES)
                n -= n % 3;
            else if (primitive == R3D_LINES)
                n &= ~1u;
            if (!n)
                return 0;
            step = n;
        }
        if (!step)
            return 0;
        if (draw_command(primitive, texture, size, s, indices, n))
            return -1;
        first += step;
    }
    return 0;
}

ELFFUN uint32_t w3dn_draw(uint32_t native, uint32_t kind, uint32_t p)
{
    struct native_context *c = context_of(native);
    struct native_texture *t = 0;
    struct source s = {p, 0, 0, 0};
    uint32_t primitive, count, texture_field;
    float size = 1.0f;

    if (!c || !p)
        return (uint32_t)W3D_ILLEGALINPUT;
    /* Flat shading takes W3D_SetCurrentColor's colour; the vertices' own
     * are not read (W3D_Permedia2.library: the constant colour register).
     * StormMesa leaves pointers in them: New Age's tunnel had white lines
     * where black ones belong. Without a current colour the vertices'
     * colours stay, which our MiniGL's GL_FLAT uses. */
    if (!(c->enable & W3D_GOURAUD) && c->have_current)
        s.flat = c->current;
    switch (kind) {
    case W3DN_TRIANGLE:
        primitive = R3D_TRIANGLES, count = 3, texture_field = W3D_TRIANGLE_TEX;
        break;
    case W3DN_TRIANGLEV:
        primitive = R3D_TRIANGLES, count = 3, texture_field = W3D_TRIANGLEV_TEX, s.pointers = 1;
        break;
    case W3DN_TRIFAN: case W3DN_TRIFANV: case W3DN_TRISTRIP: case W3DN_TRISTRIPV:
        primitive = kind <= W3DN_TRIFANV ? R3D_TRIANGLE_FAN : R3D_TRIANGLE_STRIP;
        count = be32(p + W3D_TRIANGLES_COUNT);
        s.array = be32(p + W3D_TRIANGLES_V);
        s.pointers = kind == W3DN_TRIFANV || kind == W3DN_TRISTRIPV;
        texture_field = W3D_TRIANGLES_TEX;
        if (count < 3 || !s.array)
            return (uint32_t)W3D_ILLEGALINPUT;
        break;
    case W3DN_LINE:
        primitive = R3D_LINES, count = 2, texture_field = W3D_LINE_TEX;
        size = bef(p + W3D_LINE_WIDTH);
        break;
    case W3DN_LINESTRIP: case W3DN_LINELOOP:
        primitive = kind == W3DN_LINESTRIP ? R3D_LINE_STRIP : R3D_LINE_LOOP;
        count = be32(p + W3D_LINES_COUNT);
        s.array = be32(p + W3D_LINES_V);
        texture_field = W3D_LINES_TEX;
        size = bef(p + W3D_LINES_WIDTH);
        if (count < 2 || !s.array)
            return (uint32_t)W3D_ILLEGALINPUT;
        break;
    case W3DN_POINT:
        primitive = R3D_POINTS, count = 1, texture_field = W3D_POINT_TEX;
        size = bef(p + W3D_POINT_SIZE);
        break;
    default:
        return (uint32_t)W3D_ILLEGALINPUT;
    }
    if ((c->enable & W3D_TEXMAPPING)) {
        uint32_t texture = be32(p + texture_field);

        t = texture_at(texture);
        if (!t)
            return (uint32_t)W3D_NOTEXTURE;
    }
    if (!(size > 0.0f && size < 1024.0f))
        size = 1.0f;
    if (!client.ok)
        return (uint32_t)W3D_NOTVISIBLE;
    if (select_context(c) || send_state(c, t) || draw_vertices(primitive, t ? t->id : 0, size, &s, count))
        return (uint32_t)W3D_QUEUEFAILED;
    if (c->enable & W3D_SYNCHRON)
        wait_for(client.position);
    return W3D_SUCCESS;
}

/* V4's W3D_DrawArray and W3D_DrawElements */
ELFFUN uint32_t w3dn_draw_array(uint32_t native, uint32_t p)
{
    static const uint32_t primitives[7] = {R3D_TRIANGLES, R3D_TRIANGLE_FAN, R3D_TRIANGLE_STRIP, R3D_POINTS,
                                           R3D_LINES, R3D_LINE_LOOP, R3D_LINE_STRIP};
    struct native_context *c = context_of(native);
    struct native_texture *t = 0;
    struct arrays a;
    struct source s = {0, 0, &a, 0};
    uint32_t primitive, count;

    if (!c || !p)
        return (uint32_t)W3D_ILLEGALINPUT;
    primitive = be32(p + W3DN_ARRAY_PRIMITIVE);
    count = be32(p + W3DN_ARRAY_COUNT);
    a.base = be32(p + W3DN_ARRAY_BASE);
    a.index_type = be32(p + W3DN_ARRAY_INDEX_TYPE);
    a.indices = be32(p + W3DN_ARRAY_INDICES);
    a.vertices = be32(p + W3DN_ARRAY_VERTICES);
    a.vstride = be32(p + W3DN_ARRAY_VSTRIDE);
    a.vmode = be32(p + W3DN_ARRAY_VMODE);
    a.texcoords = be32(p + W3DN_ARRAY_TEXCOORDS);
    a.tstride = be32(p + W3DN_ARRAY_TSTRIDE);
    a.toff_v = be32(p + W3DN_ARRAY_TOFF_V);
    a.toff_w = be32(p + W3DN_ARRAY_TOFF_W);
    a.tflags = be32(p + W3DN_ARRAY_TFLAGS);
    a.colors = be32(p + W3DN_ARRAY_COLORS);
    a.cstride = be32(p + W3DN_ARRAY_CSTRIDE);
    a.cformat = be32(p + W3DN_ARRAY_CFORMAT);
    a.cmode = be32(p + W3DN_ARRAY_CMODE);
    for (int i = 0; i < 4; ++i)
        a.color[i] = bef(p + W3DN_ARRAY_COLOR + 4 * (uint32_t)i);
    /* Flat shading takes W3D_SetCurrentColor's colour, not the colour
     * array: Heavy Traffic turns W3D_GOURAUD off and draws with the
     * current colour while an old colour pointer still points at numbers
     * such as (127, 0, 50), which came out as solid magenta. */
    if (!(c->enable & W3D_GOURAUD))
        a.colors = 0;
    if (primitive > W3D_PRIMITIVE_LINESTRIP || !a.vertices || a.vmode > W3D_VERTEX_D_D_D ||
        (a.index_type != 0xffffffffu && (a.index_type > W3D_INDEX_ULONG || !a.indices)))
        return (uint32_t)W3D_ILLEGALINPUT;
    if (!count)
        return W3D_SUCCESS;
    if ((c->enable & W3D_TEXMAPPING)) {
        uint32_t texture = be32(p + W3DN_ARRAY_TEXTURE);

        t = texture_at(texture);
        if (texture && !t)
            return (uint32_t)W3D_NOTEXTURE;
        if (!t)
            return W3D_SUCCESS;     /* nothing drawn and no error, as 4.2a */
    }
    a.tscale_u = a.tscale_v = 1.0f;
    if (t && (a.tflags & W3D_TEXCOORD_NORMALIZED)) {
        a.tscale_u = (float)t->width;
        a.tscale_v = (float)t->height;
    }
    if (!client.ok)
        return (uint32_t)W3D_NOTVISIBLE;
    if (select_context(c) || send_state(c, t) || draw_vertices(primitives[primitive], t ? t->id : 0, 1.0f, &s, count))
        return (uint32_t)W3D_QUEUEFAILED;
    if (c->enable & W3D_SYNCHRON)
        wait_for(client.position);
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_front_face(uint32_t native, uint32_t direction)
{
    struct native_context *c = context_of(native);

    if (!c || (direction != W3D_CW && direction != W3D_CCW))
        return (uint32_t)W3D_ILLEGALINPUT;
    if (c->front_face != direction) {
        c->front_face = direction;
        c->state_dirty = 1;
    }
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_clear(uint32_t native, uint32_t buffers, uint32_t args)
{
    struct native_context *c = context_of(native);
    struct r3d_clear k;
    uint32_t depth = be32(args + 4);

    if (!c)
        return (uint32_t)W3D_ILLEGALINPUT;
    k.buffers = buffers;
    k.color = be32(args);
    k.depth = depth ? (float)bed(depth) : 0.0f;     /* W3D_ClearZBuffer(context, NULL): 0 */
    k.stencil = be32(args + 8);
    /* a scissored clear needs the state that has the scissor */
    if (select_context(c) || send_state(c, 0) || send(R3D_CLEAR, &k, sizeof(k)))
        return (uint32_t)W3D_QUEUEFAILED;
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_buffers(uint32_t native, uint32_t depth, uint32_t stencil)
{
    struct native_context *c = context_of(native);

    if (c) {
        c->depth = depth != 0;
        c->stencil = stencil != 0;
        c->buffers_dirty = 1;
        c->state_dirty = 1;
    }
    return 0;
}

ELFFUN uint32_t w3dn_span_read(uint32_t native, uint32_t args)
{
    struct native_context *c = context_of(native);
    struct r3d_span s = {0};
    uint32_t destination = be32(args + 16);
    uint32_t done;

    if (!c)
        return (uint32_t)W3D_ILLEGALINPUT;
    s.buffer = be32(args);
    s.x = (int32_t)be32(args + 4);
    s.y = (int32_t)be32(args + 8);
    s.count = be32(args + 12);
    s.reply = client.reply;
    if (!s.count || s.count * 4 > W3DN_REPLY_BYTES || !destination)
        return (uint32_t)W3D_ILLEGALINPUT;
    if (s.buffer == R3D_SPAN_DEPTH ? !c->depth : !c->stencil)
        return (uint32_t)(s.buffer == R3D_SPAN_DEPTH ? W3D_NOZBUFFER : W3D_NOSTENCILBUFFER);
    if (select_context(c) || send(R3D_READ, &s, sizeof(s)))
        return (uint32_t)W3D_QUEUEFAILED;
    done = client.position;
    if (wait_for(done))
        return (uint32_t)W3D_NOTVISIBLE;
    for (uint32_t i = 0; i < s.count; ++i) {
        if (s.buffer == R3D_SPAN_DEPTH) {
            float d;

            __builtin_memcpy(&d, (uint8_t *)AMIGA(client.reply) + 4 * i, 4);
            put_bed(destination + 8 * i, (double)d);
        } else {
            put_be32(destination + 4 * i, ((uint8_t *)AMIGA(client.reply))[i]);
        }
    }
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_span_write(uint32_t native, uint32_t args)
{
    struct native_context *c = context_of(native);
    uint32_t buffer = be32(args), count = be32(args + 12), values = be32(args + 16), mask = be32(args + 20);
    uint32_t value_bytes, bytes;
    struct r3d_header *h;
    struct r3d_span *s;
    uint8_t *data;

    if (!c || !count || count > 4096)
        return (uint32_t)W3D_ILLEGALINPUT;
    if (buffer == R3D_SPAN_DEPTH ? !c->depth : !c->stencil)
        return (uint32_t)(buffer == R3D_SPAN_DEPTH ? W3D_NOZBUFFER : W3D_NOSTENCILBUFFER);
    value_bytes = buffer == R3D_SPAN_DEPTH ? count * 4 : (count + 3) & ~3u;
    bytes = sizeof(*h) + sizeof(*s) + value_bytes + (mask ? count : 0);
    if (select_context(c))
        return (uint32_t)W3D_QUEUEFAILED;
    h = reserve(R3D_WRITE, bytes);
    if (!h)
        return (uint32_t)W3D_QUEUEFAILED;
    s = (struct r3d_span *)(h + 1);
    memset(s, 0, sizeof(*s));
    s->buffer = buffer;
    s->x = (int32_t)be32(args + 4);
    s->y = (int32_t)be32(args + 8);
    s->count = count;
    s->has_mask = mask != 0;
    s->stencil_write_mask = c->state.stencil_write_mask;
    data = (uint8_t *)(s + 1);
    for (uint32_t i = 0; i < count; ++i) {
        if (buffer == R3D_SPAN_DEPTH) {
            /* values 0: one value, the double that "single" points at */
            float d = (float)bed(values ? values + 8 * i : be32(args + 24));

            __builtin_memcpy(data + 4 * i, &d, 4);
        } else {
            data[i] = (uint8_t)(values ? be32(values + 4 * i) : be32(args + 24));
        }
    }
    if (mask)
        for (uint32_t i = 0; i < count; ++i)
            data[value_bytes + i] = ((uint8_t *)AMIGA(mask))[i];
    commit(h);
    return W3D_SUCCESS;
}

ELFFUN uint32_t w3dn_flush(uint32_t native, uint32_t wait)
{
    struct native_context *c = context_of(native);

    /* A flush right after a flush, with no command of anyone between, does
     * nothing in the renderer: nothing is drawn that is not written yet, and
     * the bitmap will be loaded again anyway. W3D_UnLockHardware followed by
     * W3D_WaitIdle is that. It is not sent, and with it goes the wait, if the
     * first one was waited for. */
    /* Another context may have drawn since this one did: its flush is for
     * its own drawing all the same, which the renderer keeps for each context.
     * (It used to be sent only if the last command was this context's: A
     * draws, B draws, A unlocks, and A's picture was not written.) */
    if (c && client.ok && (client.current == c->id ? client.flushed != c->id : c->unflushed) && !make_current(c)) {
        struct r3d_header *h = reserve(R3D_FLUSH, sizeof(*h));

        if (h) {
            commit(h);
            client.flushed = c->id;
            c->unflushed = 0;
        }
        client.stated = 0;
    }
    submit();
    if (wait && client.ok && wait_for(client.position))
        return (uint32_t)W3D_NOTVISIBLE;
    return W3D_SUCCESS;
}
