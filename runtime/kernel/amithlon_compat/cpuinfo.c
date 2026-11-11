// SPDX-License-Identifier: GPL-2.0-only
/* /proc/amithlon_cpuinfo: the /proc/cpuinfo the emulator should read.
 *
 * The emulator converts Amiga time into values of the time-stamp counter
 * with one number: the "cpu MHz" line of /proc/cpuinfo. It reads the whole
 * file and keeps the last such line it finds. On its own kernel there was
 * one processor, and the line gave the frequency of that processor's
 * counter, measured at boot.
 *
 * A modern kernel prints one block per CPU, and its "cpu MHz" is the
 * frequency the core is running at just now (from the APERF/MPERF
 * registers or from cpufreq) and only falls back to the boot-time
 * measurement. With frequency scaling or turbo that is not the rate of the
 * counter, and on a machine with two kinds of core the last block describes
 * one of the slow ones. The Amiga's clock would run fast or slow by that
 * ratio.
 *
 * (Measured: with twice the true figure in this file, 5996.52 MHz, the
 * emulator reported 1701.55 "BogoMIPS", which is the figure in Hz modulo
 * 2^32, and the Amiga's clock counted 109 s while 62 s passed.)
 *
 * This file has one processor and gives tsc_khz, the rate the kernel has
 * measured for the counter and the very number main.c converts deadlines
 * back with. The init stage that loads the module mounts it over
 * /proc/cpuinfo (userspace/core_init.c).
 *
 * The emulator turns the line into Hz and keeps the low 32 bits. If the
 * counter is faster than that can express, the emulator is shown a slower
 * one (tsc.c) and this file gives the slower one's rate. The emulator
 * reads the number as a decimal fraction, so it is given to the hertz.
 */
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <asm/tsc.h>
#include "compat.h"

static int cpuinfo_show(struct seq_file *file, void *unused)
{
	u64 frequency = amithlon_tsc_hz();

	seq_printf(file, "processor\t: 0\ncpu MHz\t\t: %llu.%06llu\n\n",
		   frequency / 1000000, frequency % 1000000);
	return 0;
}

int cpuinfo_init(void)
{
	return proc_create_single("amithlon_cpuinfo", 0444, NULL, cpuinfo_show) ? 0 : -ENOMEM;
}

void cpuinfo_exit(void)
{
	remove_proc_entry("amithlon_cpuinfo", NULL);
}
