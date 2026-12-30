/* SPDX-License-Identifier: MIT */
/* Runs a Warp3D.library in Musashi, for compare.c.
 *
 * The original: Warp3D.library 4.2 and its driver W3D_Permedia2.library.
 * What they import (exec, utility, the driver's Picasso96 part) are A-line
 * opcodes handled here, and the card is a window of addresses whose writes
 * are remembered: "seen" is read out of the Permedia2's registers. The two
 * files are not part of this tree and nothing of them is in it; the
 * addresses poked below are where that build of the front library keeps
 * its library bases and its list of drivers.
 *
 * Ours: the 68k Warp3D.library as built for Amithlon. What it calls in
 * warp3d.elf is warp3d_native.c, built for the host (W3D_HOST); its ring
 * is read here instead of by the renderer, and "seen" comes from the
 * commands in it.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../amiga/warp3d/warp3d_native.h"
#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_warp3d.h"
#include "machine.h"
#include "m68k.h"

#define RAM 0x04000000u
#define LIBRARIES 0x00100000u   /* the front library or ours; the driver after it */
#define DRIVER 0x00200000u
#define HEAP 0x01000000u
#define VIDEO 0x03000000u       /* video memory */
#define BITMAP_BYTES 0x00200000u
#define TEXTURES (VIDEO + 4 * BITMAP_BYTES)
#define REGISTERS 0x05000000u   /* the Permedia2, outside of RAM */
#define REGISTER_BYTES 0x00100000u

#define STACK 0x00080000u
#define RETURN 0x00000100u      /* where a called function returns to */
#define DRIVER_BASE 0x00030000u
#define OUR_BASE 0x00031000u

uint8_t *host_amiga;            /* warp3d_native.c's name for it */
struct seen seen;

static uint32_t function_table[128];
static uint32_t library_base;
static int functions, returned;

static void fail(const char *format, ...)
{
    va_list list;

    va_start(list, format);
    fprintf(stderr, "w3d_compare: ");
    vfprintf(stderr, format, list);
    fprintf(stderr, "\n");
    va_end(list);
    exit(2);
}

/* ---- memory ------------------------------------------------------------------- */

static uint8_t *ram(uint32_t at, uint32_t bytes)
{
    if (at > RAM - bytes)
        fail("access to 0x%08x (pc 0x%08x)", at, m68k_get_reg(0, M68K_REG_PC));
    return host_amiga + at;
}

uint32_t get32(uint32_t at)
{
    const uint8_t *p = ram(at, 4);

    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

uint32_t get16(uint32_t at)
{
    const uint8_t *p = ram(at, 2);

    return (uint32_t)p[0] << 8 | p[1];
}

void put32(uint32_t at, uint32_t v)
{
    uint8_t *p = ram(at, 4);

    p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
}

void put16(uint32_t at, uint32_t v)
{
    uint8_t *p = ram(at, 2);

    p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v;
}

void putf(uint32_t at, float f)
{
    uint32_t v;

    memcpy(&v, &f, 4);
    put32(at, v);
}

void putd(uint32_t at, double d)
{
    uint64_t v;

    memcpy(&v, &d, 8);
    put32(at, (uint32_t)(v >> 32));
    put32(at + 4, (uint32_t)v);
}

uint32_t amiga_alloc(uint32_t bytes)
{
    static uint32_t heap = HEAP;
    uint32_t at = heap;

    heap += (bytes + 31) & ~15u;
    if (heap > VIDEO)
        fail("out of memory");
    memset(host_amiga + at, 0, bytes);
    return at;
}

/* ---- the Permedia2 ---------------------------------------------------------------- */

/* the registers "seen" is made of, by offset (3Dlabs' Permedia2 manual) */
#define GL_BITBLT_RENDER 0x8038     /* Render, as the clears use it */
#define GL_RECTANGLE_ORIGIN 0x80d0
#define GL_RECTANGLE_SIZE 0x80d8
#define GL_SCISSOR_MODE 0x8180
#define GL_SCISSOR_MIN 0x8188
#define GL_SCISSOR_MAX 0x8190
#define GL_COLOR_DDA_MODE 0x87e0
#define GL_FOG_MODE 0x8690
#define GL_ALPHA_BLEND_MODE 0x8810
#define GL_WINDOW_BASE 0x8ab0
#define GL_FILL 0x8ac8              /* FBBlockColor */
#define GL_YUV_MODE 0x8f00          /* the chroma and alpha tests */
#define GL_DEPTH_MODE 0x89a0
#define GL_DRAW_TRIANGLE 0x9308
#define GL_DRAW_LINE 0x9318         /* and points */
#define GL_TEXTURE_ENABLE 0x2000    /* in the two above */

static uint32_t card[0x4000];
#define CARD(r) card[(r) / 4]

static int depth_fill;      /* the clear going on is W3D_ClearZBuffer's */

static void card_write(uint32_t offset, uint32_t v)
{
    if (offset / 4 >= sizeof(card) / sizeof(card[0]))
        return;
    CARD(offset) = v;
    if (offset == GL_DRAW_TRIANGLE || offset == GL_DRAW_LINE) {
        seen.draws++;
        seen.textured = (v & GL_TEXTURE_ENABLE) != 0;
        seen.gouraud = (CARD(GL_COLOR_DDA_MODE) & 2) != 0;
        seen.blending = CARD(GL_ALPHA_BLEND_MODE) & 1;
        seen.fogging = CARD(GL_FOG_MODE) & 1;
        seen.keyed = CARD(GL_YUV_MODE) != 0;
        seen.depth_test = CARD(GL_DEPTH_MODE) & 1;
        seen.depth_write = CARD(GL_DEPTH_MODE) >> 1 & 1;
        /* in pixels of 16 bits from the start of video memory */
        seen.row = (int)(CARD(GL_WINDOW_BASE) * 2 % BITMAP_BYTES / 1280);
        seen.x = seen.y = 0, seen.width = 640, seen.height = 480;
        if (CARD(GL_SCISSOR_MODE) & 1) {
            seen.x = (int)(CARD(GL_SCISSOR_MIN) & 0xffff);
            seen.y = (int)(CARD(GL_SCISSOR_MIN) >> 16);
            seen.width = (int)(CARD(GL_SCISSOR_MAX) & 0xffff) - seen.x;
            seen.height = (int)(CARD(GL_SCISSOR_MAX) >> 16) - seen.y;
        }
    } else if (offset == GL_BITBLT_RENDER) {
        uint32_t fill = CARD(GL_FILL) & 0xffff;
        int wide = depth_fill ? 2 : 1;      /* the Z buffer is filled two values at a time */

        seen.clears++;
        seen.clear_x = (int)(CARD(GL_RECTANGLE_ORIGIN) & 0xffff) * wide;
        seen.clear_y = (int)(CARD(GL_RECTANGLE_ORIGIN) >> 16);
        seen.clear_width = (int)(CARD(GL_RECTANGLE_SIZE) & 0xffff) * wide;
        seen.clear_height = (int)(CARD(GL_RECTANGLE_SIZE) >> 16);
        if (depth_fill)
            seen.clear_depth = fill / 32767.0;
        else
            seen.clear_red = (int)(fill >> 11), seen.clear_green = (int)(fill >> 5 & 63),
            seen.clear_blue = (int)(fill & 31);
    }
}

static int on_card(uint32_t at)
{
    return at >= REGISTERS && at < REGISTERS + REGISTER_BYTES;
}

/* InFIFOSpace: always room; everything else: 0, which is also "idle" */
unsigned int m68k_read_memory_32(unsigned int at)
{
    return on_card(at) ? ((at & 0xff) == 0x18 ? 0x00ffff00 : 0) : get32(at);
}
unsigned int m68k_read_memory_16(unsigned int at) { return on_card(at) ? 0 : get16(at); }
unsigned int m68k_read_memory_8(unsigned int at) { return on_card(at) ? 0 : *ram(at, 1); }
void m68k_write_memory_32(unsigned int at, unsigned int v)
{
    if (on_card(at))
        card_write(at - REGISTERS, v);
    else
        put32(at, v);
}
void m68k_write_memory_16(unsigned int at, unsigned int v)
{
    if (!on_card(at))
        put16(at, v);
}
void m68k_write_memory_8(unsigned int at, unsigned int v)
{
    if (!on_card(at))
        *ram(at, 1) = (uint8_t)v;
}
unsigned int m68k_read_disassembler_8(unsigned int at) { return m68k_read_memory_8(at); }
unsigned int m68k_read_disassembler_16(unsigned int at) { return m68k_read_memory_16(at); }
unsigned int m68k_read_disassembler_32(unsigned int at) { return m68k_read_memory_32(at); }

/* ---- our ring ------------------------------------------------------------------------ */

void host_log(const char *format, ...)
{
    (void)format;
}

static struct {
    uint32_t address, size, position;
    struct r3d_target target;
    struct r3d_state state;
    struct r3d_buffers buffers;
} ring;

static void ring_clip(int *x, int *y, int *width, int *height)
{
    *x = *y = 0, *width = (int)ring.target.width, *height = (int)ring.target.height;
    if (ring.state.enable & W3D_SCISSOR)
        *x = ring.state.scissor_x, *y = ring.state.scissor_y, *width = ring.state.scissor_width,
        *height = ring.state.scissor_height;
}

static void ring_command(const struct r3d_header *h)
{
    const void *body = h + 1;

    if (h->op == R3D_TARGET) {
        memcpy(&ring.target, body, sizeof(ring.target));
    } else if (h->op == R3D_STATE) {
        memcpy(&ring.state, body, sizeof(ring.state));
    } else if (h->op == R3D_BUFFERS) {
        memcpy(&ring.buffers, body, sizeof(ring.buffers));
    } else if (h->op == R3D_DRAW) {
        const struct r3d_draw *d = body;
        const struct r3d_state *s = &ring.state;

        seen.draws++;
        seen.textured = (s->enable & W3D_TEXMAPPING) && d->texture;
        seen.gouraud = (s->enable & W3D_GOURAUD) != 0;
        seen.blending = (s->enable & W3D_BLENDING) != 0;
        seen.fogging = (s->enable & W3D_FOGGING) != 0;
        seen.keyed = ((s->enable & W3D_CHROMATEST) && s->chroma_mode > W3D_CHROMATEST_NONE) ||
                     (s->enable & W3D_ALPHATEST);
        /* as render3d.c has it: Z writes only with the test on */
        seen.depth_test = (s->enable & W3D_ZBUFFER) && ring.buffers.depth;
        seen.depth_write = seen.depth_test && (s->enable & W3D_ZBUFFERUPDATE);
        seen.row = (int)(ring.target.address % BITMAP_BYTES / ring.target.bytes_per_row);
        ring_clip(&seen.x, &seen.y, &seen.width, &seen.height);
    } else if (h->op == R3D_CLEAR) {
        const struct r3d_clear *k = body;

        seen.clears++;
        ring_clip(&seen.clear_x, &seen.clear_y, &seen.clear_width, &seen.clear_height);
        if (k->buffers & R3D_CLEAR_DEPTH)
            seen.clear_depth = k->depth;
        if (k->buffers & R3D_CLEAR_COLOR)
            seen.clear_red = (int)(k->color >> 19 & 31), seen.clear_green = (int)(k->color >> 10 & 63),
            seen.clear_blue = (int)(k->color >> 3 & 31);
    }
}

int host_set_ring(uint32_t address, uint32_t size)
{
    ring.address = address, ring.size = size, ring.position = 0;
    return 0;
}

int host_submit(uint32_t position)
{
    while (ring.position != position) {
        const struct r3d_header *h = (void *)(host_amiga + ring.address + (ring.position & (ring.size - 1)));

        if (h->op >= R3D_OPS || h->bytes < sizeof(*h) || h->bytes > position - ring.position)
            fail("a bad command in the ring: op %u, %u bytes", h->op, h->bytes);
        ring_command(h);
        ring.position += h->bytes;
    }
    return 0;
}

int host_wait(uint32_t position)
{
    return (int32_t)(position - ring.position) > 0 ? host_submit(position) : 0;
}

/* the GL client's part of warp3d.elf: not tested here */
uint32_t gln_control(void) { return 0; }
uint32_t gln_agl(void) { return 0; }
uint32_t gln_es(void) { return 0; }

#define DECLARE(name) uint32_t name();
W3DN_FUNCTIONS(DECLARE)
#undef DECLARE

static uint32_t (*const natives[])() = {
#define POINTER(name) name,
    W3DN_FUNCTIONS(POINTER)
#undef POINTER
};
static const char *const native_names[] = {
#define NAME(name) #name,
    W3DN_FUNCTIONS(NAME)
#undef NAME
};
#define NATIVES (sizeof(natives) / sizeof(natives[0]))

/* ---- what the libraries call ------------------------------------------------------------ */

/* An A-line opcode for each function: the library's number * 160 + LVO / 6.
 * A library's base is LIBRARY(n). */
enum { EXEC, UTILITY, GFX_DRIVER, PICASSO96, OTHER, LIBRARY_COUNT };
#define LIBRARY(n) (0x00020000u + 0x1000u * (n))
/* native code: called at odd addresses (amiga/include/amithlon_elf.h) */
#define NATIVE_IDS 0xa00u
#define NATIVE_RESOLVER (NATIVE_IDS + NATIVES)
#define NATIVE_OPEN_ELF (NATIVE_IDS + NATIVES + 1)
#define NATIVE_ADDRESS(id) (0x00e10000u + 16u * ((id) - NATIVE_IDS))
#define RETURNED 0xfffu

/* the fake struct BitMap */
enum { BM_FORMAT = 0, BM_BYTES_PER_ROW = 4, BM_WIDTH = 8, BM_HEIGHT = 12, BM_DEPTH = 16, BM_MEMORY = 20 };

/* W3D_Context's fields that the graphics driver fills in */
enum { C_REGBASE = 0x0c, C_VMEMBASE = 0x10, C_BITMAP = 0x20, C_FORMAT = 0x28, C_BPROW = 0x30, C_WIDTH = 0x34,
       C_HEIGHT = 0x38, C_DEPTH = 0x3c, C_LOCKED = 0x48, C_DRAWMEM = 0xa8 };

static const struct { int bytes; uint32_t p96; } pixel_formats[15] = {   /* by W3D_FMT_* bit; RGBFB_* */
    {1, 1}, {2, 11}, {2, 0}, {2, 5}, {2, 13}, {2, 10}, {2, 0}, {2, 4}, {2, 12}, {3, 2}, {3, 3}, {4, 6}, {4, 7},
    {4, 8}, {4, 9},
};

static int format_bit(uint32_t format)
{
    int bit = 0;

    while (bit < 14 && !(format >> bit & 1))
        ++bit;
    return bit;
}

uint32_t bitmap(uint32_t format, int width, int height, int number)
{
    uint32_t b = amiga_alloc(64);
    int bytes = pixel_formats[format_bit(format)].bytes;

    put32(b + BM_FORMAT, format);
    put32(b + BM_BYTES_PER_ROW, (uint32_t)(width * bytes));
    put32(b + BM_WIDTH, (uint32_t)width);
    put32(b + BM_HEIGHT, (uint32_t)height);
    put32(b + BM_DEPTH, (uint32_t)bytes * 8);
    put32(b + BM_MEMORY, VIDEO + BITMAP_BYTES * (uint32_t)number);
    return b;
}

static uint32_t exec_call(int lvo, uint32_t d0, uint32_t a0, uint32_t a1)
{
    uint32_t next, previous;

    switch (lvo) {
    case 684: case 198:         /* AllocVec, AllocMem */
        return amiga_alloc(d0);
    case 690: case 210:         /* FreeVec, FreeMem */
    case 558: case 564: case 570:   /* InitSemaphore, ObtainSemaphore, ReleaseSemaphore */
    case 414:                   /* CloseLibrary */
        return d0;
    case 624:                   /* CopyMem */
        memmove(ram(a1, d0), ram(a0, d0), d0);
        return d0;
    case 240:                   /* AddHead */
        next = get32(a0);
        put32(a1, next), put32(a1 + 4, a0), put32(a0, a1), put32(next + 4, a1);
        return d0;
    case 246:                   /* AddTail */
        previous = get32(a0 + 8);
        put32(a1, a0 + 4), put32(a1 + 4, previous), put32(a0 + 8, a1), put32(previous, a1);
        return d0;
    case 252:                   /* Remove */
        next = get32(a1), previous = get32(a1 + 4);
        put32(previous, next), put32(next + 4, previous);
        return d0;
    case 552: {                 /* OpenLibrary; no screens without intuition.library */
        const char *name = (const char *)ram(a1, 32);

        return !strcmp(name, "utility.library") ? LIBRARY(UTILITY)
               : !strcmp(name, "Picasso96API.library") ? LIBRARY(PICASSO96)
               : !strcmp(name, "graphics.library") ? LIBRARY(OTHER) : 0;
    }
    }
    fail("exec.library -%d is not here", lvo);
    return 0;
}

static uint32_t find_tag(uint32_t tag, uint32_t list)
{
    while (list && get32(list)) {
        if (get32(list) == 2) {     /* TAG_MORE */
            list = get32(list + 4);
            continue;
        }
        if (get32(list) == tag)
            return list;
        list += 8;
    }
    return 0;
}

/* The original's own layer over Picasso96, which its driver calls too. */
static uint32_t gfx_driver_call(int lvo, uint32_t d0, uint32_t a0)
{
    static uint32_t next = TEXTURES;
    uint32_t at, b;

    switch (lvo) {
    case 30:                    /* video memory */
        at = next;
        next = (next + d0 + 63) & ~63u;
        if (next > RAM)
            fail("out of video memory");
        return at;
    case 42:
        return 0;
    case 36:                    /* the context's bitmap into the context */
        b = get32(a0 + C_BITMAP);
        put32(a0 + C_FORMAT, get32(b + BM_FORMAT));
        put32(a0 + C_BPROW, get32(b + BM_BYTES_PER_ROW));
        put32(a0 + C_WIDTH, get32(b + BM_WIDTH));
        put32(a0 + C_HEIGHT, get32(b + BM_HEIGHT));
        put32(a0 + C_DEPTH, get32(b + BM_DEPTH));
        put32(a0 + C_DRAWMEM, get32(b + BM_MEMORY));
        put32(a0 + C_VMEMBASE, VIDEO);
        return 0;
    case 48:                    /* which chip shows a mode */
        return 2;
    case 54:
        put32(a0 + C_REGBASE, REGISTERS);
        put32(a0 + C_VMEMBASE, VIDEO);
        put16(a0 + C_LOCKED, 1);
        return 0;
    case 60:
        put32(a0 + C_REGBASE, 0);
        put16(a0 + C_LOCKED, 0);
        return 0;
    case 78:
        put32(a0 + C_VMEMBASE, VIDEO);
        return 0;
    case 66: case 72: case 84: case 90:
        return 0;
    }
    fail("the graphics driver's -%d is not here", lvo);
    return 0;
}

static uint32_t picasso96_call(int lvo, uint32_t d0, uint32_t a0, uint32_t a1)
{
    switch (lvo) {
    case 42:                    /* p96GetBitMapAttr */
        if (!a0)
            return 0;
        switch (d0) {
        case 0: return get32(a0 + BM_WIDTH);
        case 1: return get32(a0 + BM_HEIGHT);
        case 3: return get32(a0 + BM_MEMORY);
        case 4: return get32(a0 + BM_BYTES_PER_ROW);
        case 6: return get32(a0 + BM_DEPTH);
        case 7: return pixel_formats[format_bit(get32(a0 + BM_FORMAT))].p96;
        case 8: return 1;
        }
        break;
    case 48:                    /* p96LockBitMap */
        put32(a1, get32(a0 + BM_MEMORY));
        put16(a1 + 4, get32(a0 + BM_BYTES_PER_ROW));
        put32(a1 + 8, pixel_formats[format_bit(get32(a0 + BM_FORMAT))].p96);
        return 1;
    case 54:
        return 0;
    }
    fail("Picasso96API.library -%d (%u) is not here", lvo, d0);
    return 0;
}

static uint32_t native_call(unsigned int id, uint32_t d0, uint32_t d1, uint32_t d2)
{
    if (id == NATIVE_OPEN_ELF)
        return 1;
    if (id == NATIVE_RESOLVER) {
        const char *name = (const char *)ram(d0, 32);

        if (!strcmp(name, "open_elf"))
            return NATIVE_ADDRESS(NATIVE_OPEN_ELF);
        for (unsigned int i = 0; i < NATIVES; ++i)
            if (!strcmp(name, native_names[i]))
                return NATIVE_ADDRESS(NATIVE_IDS + i);
        return 0;
    }
    return natives[id - NATIVE_IDS](d0, d1, d2);
}

static int aline(unsigned int opcode, unsigned int pc)
{
    unsigned int id = opcode & 0xfff;
    uint32_t d0 = m68k_get_reg(0, M68K_REG_D0), d1 = m68k_get_reg(0, M68K_REG_D1);
    uint32_t d2 = m68k_get_reg(0, M68K_REG_D2), a0 = m68k_get_reg(0, M68K_REG_A0);
    uint32_t a1 = m68k_get_reg(0, M68K_REG_A1), result = 0, tag;
    int lvo = (int)(id % 160) * 6;

    if (id == RETURNED) {
        returned = 1;
        m68k_end_timeslice();
        return M68K_ALINE_NONE;
    }
    if (id >= NATIVE_IDS && id <= NATIVE_OPEN_ELF) {
        result = native_call(id, d0, d1, d2);
    } else {
        switch (id / 160) {
        case EXEC: result = exec_call(lvo, d0, a0, a1); break;
        case UTILITY:
            tag = find_tag(d0, a0);
            result = lvo == 30 ? tag : lvo == 36 ? (tag ? get32(tag + 4) : d1) : 0;
            break;
        case GFX_DRIVER: result = gfx_driver_call(lvo, d0, a0); break;
        case PICASSO96: result = picasso96_call(lvo, d0, a0, a1); break;
        case OTHER: result = 0; break;      /* intuition, graphics: only to answer "no" */
        default: fail("A-line opcode 0x%04x at 0x%08x", opcode, pc);
        }
    }
    m68k_set_reg(M68K_REG_D0, result);
    return M68K_ALINE_RTS;
}

/* ---- running a function ------------------------------------------------------------------ */

static uint32_t run(uint32_t pc, uint32_t base, const struct registers *r)
{
    static const m68k_register_t address[] = {M68K_REG_A0, M68K_REG_A1, M68K_REG_A2, M68K_REG_A3, M68K_REG_A4};

    for (int i = 0; i < 5; ++i) {
        m68k_set_reg(M68K_REG_D0 + i, r->d[i]);
        m68k_set_reg(address[i], r->a[i]);
    }
    m68k_set_reg(M68K_REG_A6, base);
    put32(STACK - 4, RETURN);
    m68k_set_reg(M68K_REG_A7, STACK - 4);
    m68k_set_reg(M68K_REG_PC, pc);
    returned = 0;
    for (int slices = 0; !returned; ++slices) {
        if (slices == 300)
            fail("does not return: pc 0x%08x", m68k_get_reg(0, M68K_REG_PC));
        m68k_execute(100000);
    }
    return m68k_get_reg(0, M68K_REG_D0);
}

/* Our library's commands wait in the ring until there are enough of them. */
void machine_finish(uint32_t context)
{
    if (library_base == OUR_BASE)
        w3d(432, (struct registers){{0}, {context}});   /* W3D_FlushFrame */
}

uint32_t w3d(int lvo, struct registers r)
{
    int i = lvo / 6 - 5;        /* -30 is the first */

    if (i < 0 || i >= functions)
        fail("no function at -%d", lvo);
    depth_fill = lvo == 228;    /* W3D_ClearZBuffer */
    return run(function_table[i], library_base, &r);
}

/* ---- loading ------------------------------------------------------------------------------- */

static uint32_t file_long(FILE *f, const char *path)
{
    uint8_t b[4];

    if (fread(b, 1, 4, f) != 4)
        fail("%s ends too early", path);
    return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}

/* A hunk file, its hunks one after the other from "at" on; its end. */
static uint32_t load(const char *path, uint32_t at)
{
    FILE *f = fopen(path, "rb");
    uint32_t segments[32], sizes[32], count, first, n, end = at;
    unsigned int hunk = 0;

    if (!f)
        fail("cannot open %s", path);
    if (file_long(f, path) != 0x3f3 || file_long(f, path) != 0)
        fail("%s is no Amiga program", path);
    count = file_long(f, path);
    first = file_long(f, path);
    if (first || file_long(f, path) != count - 1 || count > 32)
        fail("%s: hunks", path);
    for (unsigned int i = 0; i < count; ++i) {
        sizes[i] = (file_long(f, path) & 0x3fffffff) * 4;
        segments[i] = end;
        end = (end + sizes[i] + 31) & ~15u;
    }
    while (hunk < count) {
        uint32_t type = file_long(f, path) & 0x3fffffff;

        switch (type) {
        case 0x3e9: case 0x3ea:     /* code, data */
            n = (file_long(f, path) & 0x3fffffff) * 4;
            if (n > sizes[hunk] || fread(ram(segments[hunk], n), 1, n, f) != n)
                fail("%s: a hunk", path);
            break;
        case 0x3eb:                 /* bss */
            file_long(f, path);
            break;
        case 0x3ec:                 /* relocations */
            while ((n = file_long(f, path))) {
                uint32_t to = file_long(f, path);

                if (to >= count)
                    fail("%s: a relocation", path);
                while (n--) {
                    uint32_t where = segments[hunk] + file_long(f, path);

                    put32(where, get32(where) + segments[to]);
                }
            }
            break;
        case 0x3f0:                 /* symbols */
            while ((n = file_long(f, path)))
                fseek(f, (long)n * 4 + 4, SEEK_CUR);
            break;
        case 0x3f2:
            ++hunk;
            break;
        default:
            fail("%s: hunk type 0x%x", path, type);
        }
    }
    fclose(f);
    return end;
}

/* The library's romtag (RTF_AUTOINIT): the function table and the init. */
static void autoinit(uint32_t from, uint32_t to, uint32_t *table, uint32_t *init)
{
    for (uint32_t at = from; at < to; at += 2)
        if (get16(at) == 0x4afc && get32(at + 2) == at) {
            uint32_t automatic = get32(at + 22);

            *table = get32(automatic + 4), *init = get32(automatic + 12);
            return;
        }
    fail("no romtag");
}

static void machine_new(void)
{
    host_amiga = calloc(1, RAM);
    if (!host_amiga)
        fail("no memory");
    for (unsigned int n = 0; n < LIBRARY_COUNT; ++n)
        for (unsigned int i = 1; i < 160; ++i)
            put16(LIBRARY(n) - 6 * i, 0xa000 | (n * 160 + i));
    put16(RETURN, 0xa000 | RETURNED);
    put32(4, LIBRARY(EXEC));
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68040);
    m68k_pulse_reset();
    m68k_set_aline_hook_callback(aline);
    m68k_set_reg(M68K_REG_SR, 0x2700);
}

void machine_ours(const char *library)
{
    uint32_t table, init, end;

    machine_new();
    end = load(library, LIBRARIES);
    autoinit(LIBRARIES, end, &table, &init);
    for (uint32_t id = NATIVE_IDS; id <= NATIVE_OPEN_ELF; ++id) {
        put16(NATIVE_ADDRESS(id) + 1, 0xa000 | id);
        put16(NATIVE_ADDRESS(id) + 3, 0xa000 | id);
    }
    put32(0xdff1fc, NATIVE_ADDRESS(NATIVE_RESOLVER));
    library_base = OUR_BASE;
    if (run(init, LIBRARY(EXEC), &(struct registers){{library_base}, {0}}) != library_base)
        fail("%s does not initialise", library);
    for (table += 4 * 4; get32(table) != 0xffffffffu; table += 4)     /* after Open, Close, Expunge, Null */
        function_table[functions++] = get32(table);
}

/* Warp3D.library 4.2 (13.7.2001), 4.2a's: where it keeps things, loaded at LIBRARIES */
#define FRONT_FUNCTIONS 0x10f690u
#define FRONT_EXEC 0x10f500u
#define FRONT_EXEC_2 0x10f854u
#define FRONT_GFX_DRIVER 0x10f590u
#define FRONT_DRIVER_COUNT 0x10f59cu
#define FRONT_INTUITION 0x10f668u
#define FRONT_DRIVER 0x10f840u
#define FRONT_UTILITY 0x10f84cu
#define FRONT_DOS 0x10f850u
#define FRONT_GRAPHICS 0x10f858u
#define FRONT_ASL 0x10f85cu
#define FRONT_MEMORY 0x10f870u
#define FRONT_DRIVERS 0x10f874u

void machine_original(const char *front, const char *driver)
{
    uint32_t table, init, end;

    machine_new();
    load(front, LIBRARIES);
    end = load(driver, DRIVER);
    autoinit(DRIVER, end, &table, &init);
    for (unsigned int i = 0; i < 84 && get32(table + 4 * i) != 0xffffffffu; ++i) {
        put16(DRIVER_BASE - 6 * (i + 1), 0x4ef9);       /* jmp */
        put32(DRIVER_BASE - 6 * (i + 1) + 2, get32(table + 4 * i));
    }
    run(init, LIBRARY(EXEC), &(struct registers){{DRIVER_BASE}, {0}});
    /* the front library's own start looks for drivers on disk; instead: */
    put32(FRONT_EXEC, LIBRARY(EXEC));
    put32(FRONT_EXEC_2, LIBRARY(EXEC));
    put32(FRONT_UTILITY, LIBRARY(UTILITY));
    put32(FRONT_GFX_DRIVER, LIBRARY(GFX_DRIVER));
    put32(FRONT_INTUITION, LIBRARY(OTHER));
    put32(FRONT_GRAPHICS, LIBRARY(OTHER));
    put32(FRONT_DOS, LIBRARY(OTHER));
    put32(FRONT_ASL, LIBRARY(OTHER));
    run(DRIVER_BASE - 138, DRIVER_BASE, &(struct registers){{0}, {LIBRARY(GFX_DRIVER)}});
    put32(FRONT_DRIVERS, 2);                    /* the chip */
    put32(FRONT_DRIVERS + 4, 0xffff);           /* its formats */
    put32(FRONT_DRIVERS + 14, DRIVER_BASE);
    put32(FRONT_DRIVERS + 18, 4);               /* the driver's version */
    put32(FRONT_DRIVER_COUNT, 1);
    put32(FRONT_DRIVER, DRIVER_BASE);
    put32(FRONT_MEMORY, 1000);
    library_base = LIBRARY(OTHER);
    for (functions = 0; functions < 84; ++functions)
        function_table[functions] = get32(FRONT_FUNCTIONS + 4 * (4 + (uint32_t)functions));
}
