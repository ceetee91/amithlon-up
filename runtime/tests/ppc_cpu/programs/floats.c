/* Floating point: double and single arithmetic, fused multiply-add,
 * conversions and comparisons, printed as bits. */
#include "lib.h"

static u64 bits(double d) { u64 b; memcpy(&b, &d, 8); return b; }
static u32 fbits(float f) { u32 b; memcpy(&b, &f, 4); return b; }

static double value(void)
{
    u32 kind = next() % 8;
    double d = (double)(s32)next() / (double)(next() | 1);

    switch (kind) {
    case 0: return d * 1e300;
    case 1: return d * 1e-310;
    case 2: return (double)(s32)next();
    case 3: return -d;
    default: return d;
    }
}

int main(void)
{
    u32 sum = 0;

    for (int round = 0; round < 3000; ++round) {
        double a = value(), b = value(), c = value();
        float fa = (float)a, fb = (float)(b * 1e-280), fc = (float)c;
        u64 r[16];

        r[0] = bits(a + b);
        r[1] = bits(a - b);
        r[2] = bits(a * b);
        r[3] = bits(b != 0 ? a / b : a);
        r[4] = bits(a * b + c);
        r[5] = bits(a * b - c);
        r[6] = bits(-(a * b + c));
        r[7] = fbits(fa * fb + fc);
        r[8] = fbits(fa / (fc != 0 ? fc : 1.0f));
        r[9] = fbits(fa + fb) ^ (u64)fbits(fa - fc) << 32;
        r[10] = (u32)(s32)(a > 2e9 || a < -2e9 ? 7.5 : a);
        r[11] = (u64)(u32)(s32)fb;
        r[12] = (a < b) + 2 * (a == b) + 4 * (fa > fc) + 8 * (a <= c);
        r[13] = bits((double)fa);
        r[14] = bits((double)(s32)next() * 0.25);
        r[15] = bits(a < 0 ? -a : a);
        for (int i = 0; i < 16; ++i)
            sum = (sum << 3 | sum >> 29) ^ (u32)r[i] ^ (u32)(r[i] >> 32);
        if (round % 150 == 0)
            for (int i = 0; i < 16; ++i) {
                hex64(r[i]);
                put(i % 4 == 3 ? '\n' : ' ');
            }
    }
    puts_("sum ");
    hex(sum);
    put('\n');
    flush();
    return 0;
}
