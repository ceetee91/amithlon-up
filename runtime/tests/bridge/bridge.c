/* SPDX-License-Identifier: GPL-2.0-only */
/* x86 side of the bridge test: an i386 relocatable object for the
 * emulator's open_elf (gcc -m32 -c, then ld -r). Functions called from 68k
 * code are regparm(3); write_log is the emulator's own, resolved when the
 * object is loaded. Only raw system calls: no C library here. */
#define ELFFUN __attribute__((regparm(3)))

extern void write_log(const char *format, ...);

unsigned int bridge_add(unsigned int a, unsigned int b, unsigned int c) ELFFUN;
unsigned int bridge_getpid(void) ELFFUN;

ELFFUN unsigned int bridge_add(unsigned int a, unsigned int b, unsigned int c)
{
    write_log("bridge: x86 add(%u, %u, %u)\n", a, b, c);
    return a + b + c;
}

ELFFUN unsigned int bridge_getpid(void)
{
    int pid;

    /* getpid, i386 number 20, through int 0x80 as the emulator itself does */
    __asm__ volatile("int $0x80" : "=a"(pid) : "a"(20) : "memory");
    write_log("bridge: x86 getpid() = %d\n", pid);
    return (unsigned int)pid;
}
