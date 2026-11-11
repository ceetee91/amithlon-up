/* SPDX-License-Identifier: GPL-2.0-only */
/* What the source files of amithlon_compat share. */
#ifndef AMITHLON_COMPAT_H
#define AMITHLON_COMPAT_H

#include <linux/types.h>

/* main.c: is every page of this physical range reserved at boot and unused
 * by Linux, so that it can be handed to the emulator? */
bool amithlon_range_is_reserved(u64 start, u64 end);

/* memory.c: where the Amiga's memory comes from, and /dev/amithlon_ram */
struct amithlon_memory_range {
	u32 first_page, last_page;
};
extern struct amithlon_memory_range amithlon_ranges[];
extern unsigned int amithlon_range_count;
int amithlon_memory_init(void);
void amithlon_memory_exit(void);

/* fast_page_fault.c */
int fast_page_fault_init(void);
long fast_page_fault_ioctl(unsigned int command, unsigned long argument);

/* cpuinfo.c: /proc/amithlon_cpuinfo */
int cpuinfo_init(void);
void cpuinfo_exit(void);

/* tsc.c: the time-stamp counter as the emulator is shown it, which is the
 * real one shifted right by amithlon_tsc_shift (0 unless the real one is
 * too fast for the emulator), and its rate in Hz. */
extern unsigned int amithlon_tsc_shift;
u64 amithlon_tsc_read(void);
u64 amithlon_tsc_hz(void);
/* Does the supervisor answer the emulator's RDTSC, from whichever CPU it
 * runs on itself? */
bool amithlon_tsc_read_elsewhere(void);
int amithlon_tsc_init(void);
void amithlon_tsc_exit(void);

#endif
