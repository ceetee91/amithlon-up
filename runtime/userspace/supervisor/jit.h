/* SPDX-License-Identifier: GPL-2.0-only */
/* A mistake in the emulator's 68k compiler, mended in its memory.
 *
 * comp_fpp_opp (0xb811d070) compiles the FPU's instructions. What it cannot
 * compile it leaves to the interpreter, by setting "failure" (at
 * 0xb811d0d0). For an FMOVEM of FP registers whose address comp_fp_ad does
 * not know (an index, d8(An,Xn), or relative to the PC) it does something
 * else: it raises the 68k's illegal instruction exception, there and then,
 * while it compiles, with the PC at the start of the block. The instruction
 * is a good one, and GCC uses it to restore FP registers at the end of a
 * function: "fmovemx a1@(-24,a5),fp2/fp5". The program stops with error
 * 8000000B as soon as the function has run often enough to be compiled
 * (Quake 3 for minigl.library, loading its first map; 2026-12-30).
 *
 * Both directions of FMOVEM come to one place for that. A jump to the
 * failure path is put there; the interpreter knows these addresses. The
 * file /linuxrc is not touched, and nothing is done if the emulator does
 * not have there exactly what the known one has.
 */
#define JIT_FMOVEM_ILLEGAL 0xb811d34dU
static int jit_refused;

static void jit_apply(long pid)
{
    /* movl regs.pc_oldp,%edx; movl regs.pc_p,%eax; subl %edx,%eax */
    static const unsigned char original[13] = {0x8b, 0x15, 0xe0, 0x20, 0x24, 0xb8, 0xa1, 0xdc, 0x20, 0x24, 0xb8, 0x29, 0xd0};
    /* jmp 0xb811d0d0; the rest is not reached any more */
    static const unsigned char mended[13] = {0xe9, 0x7e, 0xfd, 0xff, 0xff, 0xb8, 0xa1, 0xdc, 0x20, 0x24, 0xb8, 0x29, 0xd0};
    unsigned char now[13];

    if (jit_refused)
        return;
    if (tracee_read(pid, JIT_FMOVEM_ILLEGAL, now, sizeof(now)))
        memset(now, 0, sizeof(now));
    if (same_bytes(now, mended, sizeof(now)))
        return;
    if (!same_bytes(now, original, sizeof(now)) ||
        tracee_write(pid, JIT_FMOVEM_ILLEGAL, mended, sizeof(mended))) {
        print("supervisor: this emulator's 68k compiler is not the known one; its FMOVEM is left as it is\n");
        jit_refused = 1;
        return;
    }
    print("supervisor: the emulator's 68k compiler mended (FMOVEM with an index)\n");
}
