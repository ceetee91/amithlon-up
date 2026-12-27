/* SPDX-License-Identifier: MIT */
/* Warp3DPPC.library for Amithlon: Warp3D for PowerPC (WarpOS) programs.
 * A new implementation, not derived from the original library.
 *
 * WarpOS programs call it from PPC code: they read the address at
 * LVO + 2 of the base (a 68k JMP's target), call it with the arguments in
 * r3 onwards, and do not pass the base. Here that address is PPC code of
 * two instructions, a native call 0x2000 + i and blr, which amithlon-ppc
 * carries out (userspace/ppc/ppc_w3dppc.c) by calling Warp3D.library's
 * function i on the 68k, in the PPC task's 68k task. The Warp3D
 * structures are the same on both sides, so this library has nothing else
 * to do than to keep Warp3D.library open.
 *
 * Built with bebbo's m68k-amigaos-gcc, without startup code.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <proto/exec.h>

#include "../../include/amithlon_w3dppc.h"

#define VERSION 4
#define REVISION 2      /* 4.2: programs of 2001 on (MadWizards, Encore) ask for it */
#define R(reg) __asm(#reg)

int start(void)
{
    return -1;
}

static const char name[] = "Warp3DPPC.library";
static const char id[] = "Warp3DPPC.library 4.2 (27.12.2026) Amithlon, Warp3D for amithlon-ppc\r\n";

struct ExecBase *SysBase;

struct W3DPPCBase {
    struct Library library;
    UWORD pad;
    BPTR segments;
};

/* The PPC code: the magic and Warp3D.library's base, then one (native
 * call, blr) pair for every function. amithlon-ppc finds the two longs
 * before the pairs from the address of the call. */
#define STUB(n) 0x04000000ul | (AMITHLON_W3DPPC_NATIVE + (n)), 0x4e800020ul
#define STUBS7(n) STUB(n), STUB(n + 1), STUB(n + 2), STUB(n + 3), STUB(n + 4), STUB(n + 5), STUB(n + 6)
static ULONG ppc_code[2 + 2 * AMITHLON_W3DPPC_COUNT] __attribute__((aligned(4))) = {
    AMITHLON_W3DPPC_MAGIC, 0,
    STUBS7(0), STUBS7(7), STUBS7(14), STUBS7(21), STUBS7(28), STUBS7(35), STUBS7(42), STUBS7(49),
    STUBS7(56), STUBS7(63), STUBS7(70), STUBS7(77),
};
_Static_assert(AMITHLON_W3DPPC_COUNT == 84, "12 times 7 stubs");
#define warp3d_base ppc_code[1]

static struct Library *LibOpen(struct W3DPPCBase *b R(a6))
{
    if (!warp3d_base) {
        struct Library *w = OpenLibrary("Warp3D.library", 4);

        if (!w)
            return 0;
        warp3d_base = (ULONG)w;
    }
    b->library.lib_OpenCnt++;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return &b->library;
}

static BPTR expunge(struct W3DPPCBase *b)
{
    BPTR segments = b->segments;

    if (b->library.lib_OpenCnt) {
        b->library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    Remove(&b->library.lib_Node);
    if (warp3d_base)
        CloseLibrary((struct Library *)warp3d_base);
    warp3d_base = 0;
    FreeMem((UBYTE *)b - b->library.lib_NegSize, b->library.lib_NegSize + b->library.lib_PosSize);
    return segments;
}

static BPTR LibClose(struct W3DPPCBase *b R(a6))
{
    if (--b->library.lib_OpenCnt == 0 && (b->library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static BPTR LibExpunge(struct W3DPPCBase *b R(a6))
{
    return expunge(b);
}

static ULONG LibNull(void)
{
    return 0;
}

#define P(n) (APTR)&ppc_code[2 + 2 * (n)]
#define P7(n) P(n), P(n + 1), P(n + 2), P(n + 3), P(n + 4), P(n + 5), P(n + 6)
static const APTR functions[] = {
    LibOpen, LibClose, LibExpunge, LibNull,
    P7(0), P7(7), P7(14), P7(21), P7(28), P7(35), P7(42), P7(49), P7(56), P7(63), P7(70), P7(77),
    (APTR)-1,
};
_Static_assert(sizeof(functions) / sizeof(functions[0]) == 4 + AMITHLON_W3DPPC_COUNT + 1, "the jump table");

static struct Library *LibInit(struct W3DPPCBase *b R(d0), BPTR segments R(a0), struct ExecBase *exec R(a6))
{
    SysBase = exec;
    b->segments = segments;
    b->library.lib_Node.ln_Type = NT_LIBRARY;
    b->library.lib_Node.ln_Name = (char *)name;
    b->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->library.lib_Version = VERSION;
    b->library.lib_Revision = REVISION;
    b->library.lib_IdString = (APTR)id;
    return &b->library;
}

static const ULONG init_table[4] = {sizeof(struct W3DPPCBase), (ULONG)functions, 0, (ULONG)LibInit};

/* Longword-aligned, and not at the very end of the code hunk: ramlib did
 * not find it there (at 0x31a of 0x334 bytes), so the library never opened. */
const struct Resident romtag __attribute__((aligned(4))) = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, VERSION, NT_LIBRARY, 0,
    (char *)name, (char *)id, (APTR)init_table,
};
const ULONG romtag_padding[4] __attribute__((used)) = {0, 0, 0, 0};
