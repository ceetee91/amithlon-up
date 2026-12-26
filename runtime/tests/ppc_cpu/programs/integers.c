/* Integer arithmetic of every kind, over pseudo-random values. */
#include "lib.h"

static u32 rotl(u32 v, int n) { n &= 31; return n ? v << n | v >> (32 - n) : v; }

int main(void)
{
    u32 sum = 0;

    for (int round = 0; round < 2000; ++round) {
        u32 a = next(), b = next(), c = next() | 1;
        s32 sa = (s32)a, sb = (s32)b, sc = (s32)(c == 0xffffffffu ? 3 : c);
        u64 wide = (u64)a << 32 | b, other = (u64)c << 17 ^ a;
        u32 r[24];

        r[0] = a + b;
        r[1] = a - b;
        r[2] = a * b;
        r[3] = a / c;
        r[4] = a % c;
        r[5] = (u32)(sa / sc);
        r[6] = (u32)(sa % sc);
        r[7] = a << (b & 31);
        r[8] = a >> (b & 31);
        r[9] = (u32)(sa >> (b & 31));
        r[10] = rotl(a, (int)b);
        r[11] = (u32)__builtin_clz(a | 1);
        r[12] = __builtin_bswap32(a);
        r[13] = (sa < sb) + 2 * (a < b) + 4 * (sa == sb) + 8 * ((s32)(signed char)a > (s32)(short)b);
        r[14] = (u32)((wide + other) >> 7);
        r[15] = (u32)((wide * other) >> 32);
        r[16] = (u32)(wide - other);
        r[17] = (u32)(((s64)wide >> 40));
        r[18] = (u32)((u64)a * b >> 32);
        r[19] = (u32)((s64)sa * sb >> 32);
        r[20] = (a & 0xff00ff00u) | (b & 0x00ff00ffu);
        r[21] = ~(a ^ b) | (c & ~a);
        r[22] = (u32)(sa < 0 ? -sa : sa);
        r[23] = a > b ? a - b : b - a;
        for (int i = 0; i < 24; ++i)
            sum = rotl(sum, 5) ^ r[i];
        if (round % 100 == 0) {
            for (int i = 0; i < 24; ++i) {
                hex(r[i]);
                put(i == 23 ? '\n' : ' ');
            }
        }
    }
    puts_("sum ");
    hex(sum);
    put('\n');
    flush();
    return 0;
}
