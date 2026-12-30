/* SPDX-License-Identifier: GPL-2.0-only */
/* fmovem_test: FMOVEM of FP registers with an indexed address, run often
 * enough for the emulator's 68k compiler (userspace/supervisor/jit.h).
 * Before the mend it ends with error 8000000B. m68k-amigaos-gcc -m68881. */
#include <stdio.h>

static double save_load(double a, double b, long offset)
{
    char frame[64];
    double r;

    __asm__ volatile(
        "fmoved %1,%%fp2\n\tfmoved %2,%%fp5\n\t"
        "fmovemx %%fp2/%%fp5,%3@(4,%4:l)\n\t"
        "fmovecrx #0x0f,%%fp2\n\tfmovecrx #0x0f,%%fp5\n\t"
        "fmovemx %3@(4,%4:l),%%fp2/%%fp5\n\t"
        "faddx %%fp5,%%fp5\n\tfaddx %%fp5,%%fp2\n\tfmoved %%fp2,%0"
        : "=m"(r) : "m"(a), "m"(b), "a"(frame), "d"(offset) : "fp2", "fp5", "memory");
    return r;
}

int main(void)
{
    long bad = 0;

    for (long i = 0; i < 200000; ++i)
        if (save_load(i, i + 0.5, i & 28) != 3.0 * i + 1.0)
            ++bad;
    printf("fmovem_test: %ld of 200000 wrong: %s\n", bad, bad ? "FAIL" : "PASS");
    return bad ? 20 : 0;
}
