/* SPDX-License-Identifier: MIT */
/* Warp3DPPC.library's PPC side: each of its functions is a native call
 * 0x2000 + i at a stub in the library (amiga/ppc/warp3dppc_library.c),
 * and runs as Warp3D.library's 68k function i, in the 68k task of the PPC
 * task (as powerpc.library's Run68K would). The arguments come in r3
 * onwards; include/amithlon_w3dppc.h says which 68k register each one
 * goes into. Warp3D's structures are in Amiga memory and big-endian on
 * both CPUs, so nothing is converted.
 *
 * The stubs are an array of (native call, blr) pairs; the two longs
 * before the array are AMITHLON_W3DPPC_MAGIC and Warp3D.library's base. */
#include <stdio.h>
#include <string.h>
#include "ppc_kernel.h"
#include "../../include/amithlon_w3dppc.h"

/* With amithlon.ppc_trace and amithlon.ppc_nojit: the first vertices given
 * to W3D_DrawTriFan are watched, and each piece of code that stores into
 * them later is told once, with the code around it, for finding what
 * computes a program's vertices (a W3D_Vertex is 72 bytes on the PPC). A
 * program that builds its vertices in place each frame shows its code at
 * the second frame. */
#define WATCHED_PCS 48
static uint32_t watched_pcs[WATCHED_PCS];
static unsigned int watched_count;

static void vertex_store(struct ppc_cpu *cpu, uint32_t address, unsigned int bytes, uint64_t value)
{
    struct task *t = cpu->user;
    uint32_t pc = cpu->pc;

    for (unsigned int i = 0; i < watched_count; ++i)
        if (watched_pcs[i] == pc)
            return;
    if (watched_count == WATCHED_PCS)
        return;
    watched_pcs[watched_count++] = pc;
    say("task %u: watch: pc %08x stores %u bytes at +%u (in a vertex of 72: +%u) = %llx\n",
        t->id, pc, bytes, address - ppc_watch_start, (address - ppc_watch_start) % 72,
        (unsigned long long)value);
    for (uint32_t line = pc - 4 * 96; line <= pc + 4 * 16; line += 32)
        say("watch %08x: %08x %08x %08x %08x %08x %08x %08x %08x\n", line, rd32(line),
            rd32(line + 4), rd32(line + 8), rd32(line + 12), rd32(line + 16), rd32(line + 20),
            rd32(line + 24), rd32(line + 28));
}

static void watch_vertices(struct task *t, uint32_t triangles)
{
    uint32_t count = rd32(triangles), vertices = rd32(triangles + 4);

    if (ppc_watch_hook || !vertices || count > 4096)
        return;
    say("task %u: watching %u vertices at 0x%08x\n", t->id, count, vertices);
    ppc_watch_start = vertices;
    ppc_watch_size = count * 72;
    ppc_watch_hook = vertex_store;
}

int w3dppc_call(struct ppc_cpu *cpu, uint32_t index)
{
    struct task *t = cpu->user;
    uint32_t stubs, base, regs[15] = {0};

    if (index >= AMITHLON_W3DPPC_COUNT) {
        say("task %u: Warp3DPPC function %u does not exist\n", t->id, index);
        cpu->gpr[3] = 0;
        return 0;
    }
    stubs = cpu->pc - 4 - 8 * index;
    if (rd32(stubs - 8) != AMITHLON_W3DPPC_MAGIC || !(base = rd32(stubs - 4))) {
        say("task %u: %s from 0x%08x, not from Warp3DPPC.library's stubs\n", t->id,
            amithlon_w3dppc_names[index], cpu->pc - 4);
        cpu->gpr[3] = 0;
        return 0;
    }
    for (int i = 0; i < 8 && amithlon_w3dppc_regs[index][i] != 0xff; ++i)
        regs[amithlon_w3dppc_regs[index][i]] = cpu->gpr[3 + i];
    regs[14] = base;
    {
        uint32_t r3 = cpu->gpr[3];

        cpu->gpr[3] = function_68k(t, base, -(int32_t)(30 + 6 * index), 0, regs);
        if (tracing)
            say("task %u: %s(%08x, %08x, %08x) = %08x\n", t->id, amithlon_w3dppc_names[index], r3,
                cpu->gpr[4], cpu->gpr[5], cpu->gpr[3]);
        {
            const char *name = amithlon_w3dppc_names[index];

            if (!strcmp(name, "W3D_CreateContext"))
                w3d_context_fix(t, cpu->gpr[3]);
            else if (!strcmp(name, "W3D_SetDrawRegion") || !strcmp(name, "W3D_SetDrawRegionWBM") ||
                     !strcmp(name, "W3D_LockHardware"))
                w3d_context_fix(t, r3);
        }
        if (tracing && !strcmp(amithlon_w3dppc_names[index], "W3D_DrawTriFan"))
            watch_vertices(t, regs[9]);
    }
    return 0;
}
