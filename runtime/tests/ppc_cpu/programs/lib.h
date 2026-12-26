/* SPDX-License-Identifier: MIT */
/* What the PPC test programs need, without a C library: write(2) and
 * printing, through Linux system calls (qemu-powerpc, or ppc_run). */
#ifndef PPC_TEST_LIB_H
#define PPC_TEST_LIB_H

typedef unsigned int u32;
typedef int s32;
typedef unsigned long long u64;
typedef long long s64;

static inline long sys_write(int fd, const void *buffer, unsigned long n)
{
    register long r0 __asm__("r0") = 4;
    register long r3 __asm__("r3") = fd;
    register long r4 __asm__("r4") = (long)buffer;
    register long r5 __asm__("r5") = (long)n;

    __asm__ volatile("sc" : "+r"(r3), "+r"(r0), "+r"(r4), "+r"(r5) : : "cr0", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "memory");
    return r3;
}

static char out[4096];
static unsigned out_n;

static void flush(void)
{
    if (out_n)
        sys_write(1, out, out_n);
    out_n = 0;
}

static void put(char c)
{
    out[out_n++] = c;
    if (out_n == sizeof(out))
        flush();
}

static void puts_(const char *s)
{
    while (*s)
        put(*s++);
}

static void hex(u32 v)
{
    for (int i = 28; i >= 0; i -= 4)
        put("0123456789abcdef"[(v >> i) & 15]);
}

static void hex64(u64 v)
{
    hex((u32)(v >> 32));
    hex((u32)v);
}

static void dec(s32 v)
{
    char b[12];
    int n = 0;
    u32 u = v < 0 ? (u32)-v : (u32)v;

    if (v < 0)
        put('-');
    do
        b[n++] = (char)('0' + u % 10), u /= 10;
    while (u);
    while (n)
        put(b[--n]);
}

static u32 rng = 0x12345678;

static u32 next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

void *memset(void *d, int c, unsigned long n)
{
    unsigned char *p = d;

    while (n--)
        *p++ = (unsigned char)c;
    return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
    unsigned char *p = d;
    const unsigned char *q = s;

    while (n--)
        *p++ = *q++;
    return d;
}

#endif
