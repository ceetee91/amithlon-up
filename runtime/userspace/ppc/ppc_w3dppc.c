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
#include "ppc_kernel.h"
#include "../../include/amithlon_w3dppc.h"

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
    }
    return 0;
}
