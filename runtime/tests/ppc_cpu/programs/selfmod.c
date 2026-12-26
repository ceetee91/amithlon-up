/* Code that changes itself, made visible with dcbst, sync, icbi, isync as
 * the architecture asks: a JIT must not run the old translation. Also
 * loops over loads and stores with update and halfword sign extension. */
#include "lib.h"

extern u32 code[64];     /* selfmod_code.S */

typedef u32 (*fn)(u32);

static void make_visible(void *p, int bytes)
{
    for (char *a = p; a < (char *)p + bytes; a += 32)
        __asm__ volatile("dcbst 0,%0\n\tsync\n\ticbi 0,%0" : : "r"(a) : "memory");
    __asm__ volatile("sync\n\tisync" : : : "memory");
}

int main(void)
{
    u32 total = 0;
    short halves[40];
    u32 words[40], *p = words, sum = 0;
    s32 signed_sum = 0;

    for (u32 k = 1; k <= 60; ++k) {
        code[0] = 0x38630000u | k;                  /* addi r3,r3,k */
        code[1] = k & 1 ? 0x5463083cu : 0x60000000u; /* rlwinm r3,r3,1,0,30 (r3 <<= 1), or nop */
        code[2] = 0x4e800020u;                      /* blr */
        make_visible(code, 12);
        total = ((fn)(void *)code)(total) ^ (total >> 3);
    }
    puts_("selfmod ");
    hex(total);
    put('\n');
    for (int i = 0; i < 40; ++i) {
        halves[i] = (short)(i * 3001 - 60000);
        words[i] = (u32)i * 0x01010101u;
    }
    for (int i = 0; i < 40; ++i)
        sum += *p++ * 3;
    for (int i = 0; i < 40; ++i)
        signed_sum += halves[i];
    puts_("loads ");
    hex(sum);
    put(' ');
    hex((u32)signed_sum);
    put('\n');
    flush();
    return 0;
}
