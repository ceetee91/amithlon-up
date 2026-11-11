/* SPDX-License-Identifier: GPL-2.0-only */
/* The memory the emulator builds the Amiga from, and where it comes from.
 *
 * The emulator maps fixed ranges of "physical memory" from /dev/mem, each
 * at the address equal to its physical address, and whatever further
 * ranges the kernel reports (AMITHLON_GET_RANGE). There are two ways of
 * giving it that memory; amithlon_compat picks one when it loads and says
 * which in the kernel log.
 *
 * Reserved: the kernel command line keeps Linux out of the ranges below
 * (memmap=...$..., see boot.py), and the emulator gets exactly those
 * physical pages. This only works on a machine whose memory map is known
 * beforehand, which is the virtual machine of boot.py.
 *
 * Allocated: nothing is reserved. The module takes memory from Linux when
 * it loads. The pool, which becomes Amiga fast memory, is one block of
 * physically contiguous pages and is given to the emulator at its real
 * physical address, wherever below the PCI window that turned out to be,
 * so that an Amiga pointer into it is still a physical address (which is
 * what an Amiga driver hands a PCI card for DMA). The first 16 MiB of the
 * Amiga's address space (chip memory, the configuration page, the low
 * bank, slow memory, the ROM area) are a second block that lies anywhere:
 * the PC's firmware and the kernel itself live at those physical
 * addresses. This is the way for real hardware; section 3.3 of
 * docs/ARCHITECTURE.md.
 *
 * In both cases the emulator's mmap calls on /dev/mem are redirected by the
 * supervisor to /dev/amithlon_ram (userspace/supervisor/memory.h), whose
 * file offsets are Amiga addresses.
 */
#ifndef AMITHLON_MEMORY_MAP_H
#define AMITHLON_MEMORY_MAP_H

#include <linux/ioctl.h>
#include <linux/types.h>

/* The low bank of Amiga memory. */
#define AMITHLON_LOW_BANK_START 0x00100000U
#define AMITHLON_LOW_BANK_END   0x00bf0000U

/* Amiga "slow" memory and the ROM area. */
#define AMITHLON_SLOW_START 0x00c00000U
#define AMITHLON_SLOW_END   0x00d80000U
#define AMITHLON_ROM_START  0x00f00000U
#define AMITHLON_ROM_END    0x01000000U

/* Everything below this is at a fixed Amiga address. */
#define AMITHLON_FIXED_END  0x01000000U

/* The pool: Amiga fast memory, the emulator's scratch memory and its JIT
 * code cache. These are its limits when it is reserved at boot. When it is
 * allocated it has the size asked for (the module parameter pool_mb) and
 * lies somewhere between the two limits that follow. The upper one is
 * where the emulator's mapping for PCI cards begins. */
#define AMITHLON_POOL_START 0x10000000U
#define AMITHLON_POOL_END   0x14000000U
#define AMITHLON_POOL_LOWEST  0x02000000U
#define AMITHLON_POOL_HIGHEST 0x50000000U

/* What /dev/amithlon_ram tells the supervisor about the layout in use. */
struct amithlon_ram_layout {
    __u32 allocated;            /* 0: reserved at boot; 1: allocated by the module */
    __u32 pool_start, pool_end;
};
#define AMITHLON_RAM_GET_LAYOUT _IOR('i', 64, struct amithlon_ram_layout)

#endif
