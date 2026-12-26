/* Calls, recursion, jump tables, function pointers, sorting, strings. */
#include "lib.h"

static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static u32 step(u32 v, int which)
{
    switch (which) {
    case 0: return v * 3 + 1;
    case 1: return v >> 1;
    case 2: return v ^ 0xdeadbeefu;
    case 3: return v + 0x1234;
    case 4: return ~v;
    case 5: return v << 3 | v >> 29;
    case 6: return v - 77;
    case 7: return v * v;
    default: return v;
    }
}

static int less(u32 a, u32 b) { return a < b; }
static int greater(u32 a, u32 b) { return a > b; }

static void sort(u32 *v, int n, int (*before)(u32, u32))
{
    for (int i = 1; i < n; ++i) {
        u32 x = v[i];
        int j = i - 1;

        while (j >= 0 && before(x, v[j])) {
            v[j + 1] = v[j];
            --j;
        }
        v[j + 1] = x;
    }
}

struct big { u32 w[13]; char name[17]; };

static struct big make(u32 seed)
{
    struct big b;

    for (int i = 0; i < 13; ++i)
        b.w[i] = seed * (u32)(i + 1);
    for (int i = 0; i < 16; ++i)
        b.name[i] = (char)('a' + (seed + (u32)i) % 26);
    b.name[16] = 0;
    return b;
}

int main(void)
{
    u32 v = 1, table[64];
    struct big b;

    puts_("fib(24) ");
    dec(fib(24));
    put('\n');
    for (int i = 0; i < 10000; ++i)
        v = step(v, (int)(next() % 9));
    puts_("steps ");
    hex(v);
    put('\n');
    for (int i = 0; i < 64; ++i)
        table[i] = next();
    sort(table, 64, (next() & 1) ? less : greater);
    for (int i = 0; i < 64; i += 8)
        hex(table[i]), put(' ');
    put('\n');
    b = make(next());
    puts_(b.name);
    put(' ');
    hex(b.w[12]);
    put('\n');
    flush();
    return 7;
}
