/* SPDX-License-Identifier: MIT */
/* 68k side of Amithlon's native code interface: loading an i386 ELF object
 * and calling its functions. Written from the interface as the emulator
 * implements it (docs/AMIGA_RUNTIME_CONTRACT.md, "Native lookup gateway"):
 *
 * - Reading the longword at 0xdff1fc gives the emulator's symbol resolver
 *   as a callable native address.
 * - A native address is called through a pointer with its low bits set:
 *   |3 is a fastcall (runs at once, on the emulator's thread), &~2|1 a
 *   slowcall (may block and call back into 68k code).
 * - Arguments go in d0, d1, d2 (the x86 function is regparm(3)), the
 *   result comes back in d0.
 * - The resolver takes (name, object, 0). Object 0 means the emulator's own
 *   symbols (open_elf, close_elf, ...), looked up with a fastcall; in a
 *   loaded object it is looked up with a slowcall.
 * For bebbo's m68k-amigaos-gcc. */
#ifndef AMITHLON_ELF_H
#define AMITHLON_ELF_H

typedef unsigned int (*native_fn)(unsigned int d0 __asm("d0"), unsigned int d1 __asm("d1"),
                                  unsigned int d2 __asm("d2"));

#define AMITHLON_RESOLVER 0xdff1fc

static inline native_fn amithlon_fastcall(unsigned int address)
{
    return address ? (native_fn)(address | 3) : 0;
}

static inline native_fn amithlon_slowcall(unsigned int address)
{
    return address ? (native_fn)((address & ~2u) | 1) : 0;
}

static inline unsigned int amithlon_resolver(void)
{
    return *(volatile unsigned int *)AMITHLON_RESOLVER;
}

/* A symbol of a loaded object, or of the emulator itself (object 0). */
static inline unsigned int amithlon_find_symbol(void *object, const char *name)
{
    native_fn resolve = object ? amithlon_slowcall(amithlon_resolver()) : amithlon_fastcall(amithlon_resolver());

    return resolve((unsigned int)name, (unsigned int)object, 0);
}

static inline void *amithlon_open_elf(const char *path)
{
    native_fn open_elf = amithlon_slowcall(amithlon_slowcall(amithlon_resolver())((unsigned int)"open_elf", 0, 0));

    return open_elf ? (void *)open_elf((unsigned int)path, 0, 0) : 0;
}

static inline void amithlon_close_elf(void *object)
{
    native_fn close_elf = amithlon_slowcall(amithlon_slowcall(amithlon_resolver())((unsigned int)"close_elf", 0, 0));

    if (close_elf)
        close_elf((unsigned int)object, 0, 0);
}

#endif
