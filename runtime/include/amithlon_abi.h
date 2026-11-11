/* SPDX-License-Identifier: GPL-2.0-only */
/* The interface between the emulator and its kernel, as the original
 * patched Linux 2.4 kernel offered it (drivers/char/irq.c in the published
 * patch): the character devices /dev/irq0 to /dev/irq31 with major number
 * 60, and their ioctls. The emulator is a 32-bit program, so every
 * structure here has the i386 layout; none of them may contain a long.
 * docs/AMITHLON_ABI.md describes all of it.
 */
#ifndef AMITHLON_ABI_H
#define AMITHLON_ABI_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define AMITHLON_MAJOR 60
/* /dev/irqN for hardware interrupt N, and /dev/irq31 for everything that is
 * not a hardware interrupt: memory ranges, the timer, the fast page fault. */
#define AMITHLON_CONTROL_MINOR 31
/* /dev/amithlon_ram is not part of the original interface; it exists for
 * the supervisor, see memory_map.h. */
#define AMITHLON_RAM_MINOR 32

/* Ask for signal "signal" on every interrupt; -1 for none (use poll). */
struct amithlon_irq_request {
    __s32 signal;
    __s32 flags;
};
#define AMITHLON_IRQ_SHARED 1U
#define AMITHLON_IRQ_SKIPPING 4U
#define AMITHLON_IRQ_CONSENT 8U
#define AMITHLON_IRQ_FLAGS (AMITHLON_IRQ_SHARED | AMITHLON_IRQ_SKIPPING | AMITHLON_IRQ_CONSENT)

#define AMITHLON_IRQ_REQUEST _IOW('i', 1, struct amithlon_irq_request)
#define AMITHLON_IRQ_FREE _IO('i', 2)
#define AMITHLON_IRQ_ENABLE _IO('i', 3)
#define AMITHLON_IRQ_DISABLE _IO('i', 4)
#define AMITHLON_IRQ_SKIP_ON _IO('i', 5)
#define AMITHLON_IRQ_SKIP_OFF _IO('i', 6)
#define AMITHLON_IRQ_CONSENT_ON _IO('i', 7)
#define AMITHLON_IRQ_CONSENT_OFF _IO('i', 8)
#define AMITHLON_IRQ_STAT _IO('i', 9)
#define AMITHLON_IRQ_SIMULATE _IO('i', 10)

/* Send the interrupt of /dev/irq31 when the CPU's time-stamp counter
 * reaches this value; all ones cancels. */
#define AMITHLON_SET_TIMER _IOW('i', 11, __u64)

/* The physical memory left for the emulator, as up to 16 ranges of page
 * numbers. The argument is an index going in and the answer coming out:
 * -1 asks for the number of ranges, 2n+1 for the first page of range n and
 * 2n for its last page. */
#define AMITHLON_RANGE_CAPACITY 16
#define AMITHLON_GET_RANGE _IOWR('i', 12, __s32)

/* The fast page fault: when the calling task faults on "address" while
 * "handler" is not zero, resume it at the 32-bit address stored 6 bytes
 * into the faulting instruction instead of sending SIGSEGV. The handler is
 * never called; it only switches the mechanism on. */
struct amithlon_fpf32 {
    __u32 task_token;   /* ignored: the calling task is the one meant */
    __u32 address;
    __u32 handler;
};
#define AMITHLON_SET_FPF _IOW('i', 13, struct amithlon_fpf32)
/* Where the last fast page fault happened. */
#define AMITHLON_GET_FPF_EIP _IOR('i', 13, __u32)

#endif
