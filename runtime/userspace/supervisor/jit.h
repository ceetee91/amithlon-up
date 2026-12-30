/* SPDX-License-Identifier: GPL-2.0-only */
/* Two mistakes in the emulator's 68k compiler, mended in its memory.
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

/* The second mistake: the carry is lost after ADDX, SUBX, BTST, BCHG, BCLR
 * and BSET. After these the compiler has to set the flag Z alone, and
 * does it with the x86's BSF (bsf_l_rr, 0xb80ff1d0), counting on it to
 * leave the other flags as they are. The x86's manuals call them undefined,
 * and QEMU's processor for one clears the carry. The 68k's C, and its X,
 * are taken from there, so "addx.b d7,d7" gives the right sum and then
 * BCS does not branch: a cruncher that reads its bits that way unpacks
 * garbage (CRUa, on the demo Lamintvro, which then died with error
 * 80000004; 2026-12-30).
 *
 * In place of the BSF d,s it writes, for a processor whose BSF does change
 * the flags, a sequence that changes Z alone:
 *
 *     mov s,d; pushf; and $~0x40,(sp); cmp $1,d; sbb d,d; and $0x40,d;
 *     or d,(sp); popf
 *
 * d is free for this: BSF writes to it as well. */
#define JIT_BSF 0xb80ff20fU

struct jit_mend {
    __u32 address;
    unsigned int size;
    const unsigned char *original, *mended;
    const char *done, *refused;
    int off;
};

/* Do CF, OF and SF outlive a BSF on this processor? */
static int bsf_keeps_flags(void)
{
    for (unsigned int value = 0; value < 9; value += 8) {
        unsigned char c, o, s, zero = 0;
        unsigned int source = value, result = 0;

        __asm__ volatile("cmpb $0x80, %b4\n\tbsfl %5, %3\n\tsetc %0\n\tseto %1\n\tsets %2"
                         : "=&q"(c), "=&q"(o), "=&q"(s), "+&r"(result)
                         : "q"(zero), "r"(source) : "cc");
        if (!c || !o || !s)
            return 0;
    }
    return 1;
}

static void jit_mend_apply(long pid, struct jit_mend *mend)
{
    unsigned char now[128];

    if (mend->off)
        return;
    if (tracee_read(pid, mend->address, now, mend->size))
        memset(now, 0, sizeof(now));
    if (same_bytes(now, mend->mended, mend->size))
        return;
    if (!same_bytes(now, mend->original, mend->size) ||
        tracee_write(pid, mend->address, mend->mended, mend->size)) {
        print(mend->refused);
        mend->off = 1;
        return;
    }
    print(mend->done);
}

static void jit_apply(long pid)
{
    /* movl regs.pc_oldp,%edx; movl regs.pc_p,%eax; subl %edx,%eax */
    static const unsigned char fmovem_original[13] = {
        0x8b, 0x15, 0xe0, 0x20, 0x24, 0xb8, 0xa1, 0xdc, 0x20, 0x24, 0xb8, 0x29, 0xd0};
    /* jmp 0xb811d0d0; the rest is not reached any more */
    static const unsigned char fmovem_mended[13] = {
        0xe9, 0x7e, 0xfd, 0xff, 0xff, 0xb8, 0xa1, 0xdc, 0x20, 0x24, 0xb8, 0x29, 0xd0};
    /* writes 0x0f, 0xbc and the ModRM byte (d in %esi, s in %ebx) to
     * *target, which it advances up to max_compile_start */
    static const unsigned char bsf_original[] = {
        0xa1, 0xc0, 0x22, 0x20, 0xb8, 0x83, 0xc4, 0x10, 0xc6, 0x00, 0x0f, 0xa1, 0xc0,
        0x22, 0x20, 0xb8, 0x8b, 0x15, 0x8c, 0x21, 0x20, 0xb8, 0x40, 0x39, 0xd0, 0xa3,
        0xc0, 0x22, 0x20, 0xb8, 0x76, 0x06, 0x89, 0x15, 0xc0, 0x22, 0x20, 0xb8, 0xa1,
        0xc0, 0x22, 0x20, 0xb8, 0xc6, 0x00, 0xbc, 0xa1, 0xc0, 0x22, 0x20, 0xb8, 0x8b,
        0x15, 0x8c, 0x21, 0x20, 0xb8, 0x40, 0x39, 0xd0, 0xa3, 0xc0, 0x22, 0x20, 0xb8,
        0x76, 0x06, 0x89, 0x15, 0xc0, 0x22, 0x20, 0xb8, 0x8b, 0x15, 0xc0, 0x22, 0x20,
        0xb8, 0x8d, 0x04, 0xf5, 0x00, 0x00, 0x00, 0x00, 0x00, 0xd8, 0x04, 0xc0, 0x88,
        0x02, 0xa1, 0xc0, 0x22, 0x20, 0xb8, 0x8b,
    };
    /* the 19 bytes of the sequence as movl $...,n(%eax), the registers
     * added to them, target advanced, jmp 0xb80ff286 */
    static const unsigned char bsf_mended[sizeof(bsf_original)] = {
        0xa1, 0xc0, 0x22, 0x20, 0xb8, 0x83, 0xc4, 0x10, 0xc7, 0x00, 0x89, 0xc0, 0x9c,
        0x83, 0xc7, 0x40, 0x04, 0x24, 0x24, 0xbf, 0x83, 0xc7, 0x40, 0x08, 0xf8, 0x01,
        0x19, 0xc0, 0xc7, 0x40, 0x0c, 0x83, 0xe0, 0x40, 0x09, 0x66, 0xc7, 0x40, 0x10,
        0x04, 0x24, 0xc6, 0x40, 0x12, 0x9d, 0x8d, 0x14, 0xde, 0x00, 0x50, 0x01, 0x89,
        0xf2, 0x00, 0x50, 0x08, 0x00, 0x50, 0x0d, 0x8d, 0x14, 0xf6, 0x00, 0x50, 0x0b,
        0x8d, 0x14, 0xf5, 0x00, 0x00, 0x00, 0x00, 0x00, 0x50, 0x10, 0x83, 0xc0, 0x13,
        0x3b, 0x05, 0x8c, 0x21, 0x20, 0xb8, 0x76, 0x05, 0xa1, 0x8c, 0x21, 0x20, 0xb8,
        0xa3, 0xc0, 0x22, 0x20, 0xb8, 0xeb, 0x15,
    };
    static struct jit_mend fmovem = {
        JIT_FMOVEM_ILLEGAL, sizeof(fmovem_original), fmovem_original, fmovem_mended,
        "supervisor: the emulator's 68k compiler mended (FMOVEM with an index)\n",
        "supervisor: this emulator's 68k compiler is not the known one; its FMOVEM is left as it is\n", 0};
    static struct jit_mend bsf = {
        JIT_BSF, sizeof(bsf_original), bsf_original, bsf_mended,
        "supervisor: the emulator's 68k compiler mended (the carry after ADDX, SUBX, BTST)\n",
        "supervisor: this emulator's 68k compiler is not the known one; its BSF is left as it is\n", 0};
    static int asked;

    if (!asked) {
        asked = 1;
        bsf.off = bsf_keeps_flags();
    }
    jit_mend_apply(pid, &fmovem);
    jit_mend_apply(pid, &bsf);
}
