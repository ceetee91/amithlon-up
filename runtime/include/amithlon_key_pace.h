/* SPDX-License-Identifier: GPL-2.0-only */
/* When may the emulator be given its next keyboard byte? Kernel code only;
 * amithlon_input_irq and amithlon_ps2 both use it.
 *
 * The emulator has room for one key: a scan code it reads replaces the
 * previous one unless AmigaOS has fetched that in the meantime
 * (docs/INPUT.md, "Lost keystrokes"). Nothing outside the
 * emulator shows whether it has been fetched. What can be seen is whether
 * the emulator's thread, which runs the Amiga, had the chance: it has to
 * have run for KEY_PACE_RUN_NS since it took the previous byte. Running
 * time, not time passed: the thread may have been kept off the processor,
 * or the whole virtual machine off its host's. AmigaOS needs far less than
 * a millisecond of it.
 *
 * The running time of a task is brought up to date at every scheduler tick
 * and whenever the task stops running, so the value noted when the byte is
 * taken can be a tick (1 ms) old; two ticks' worth therefore means at
 * least one. With PARAVIRT_TIME_ACCOUNTING it leaves out the time the
 * hypervisor gave to others.
 *
 * That rule is for an Amiga that is busy. An Amiga with nothing to run
 * stops its processor until the next interrupt (the 68k STOP instruction),
 * and the emulator then sleeps in sigsuspend() until a signal comes: it
 * runs for a few percent of the time, and two milliseconds of running
 * would take most of a tenth of a second. But a thread found asleep there
 * says more than any running time: the Amiga has dealt with every interrupt
 * it had, the key's among them, and gone back to waiting. So that counts
 * as well. No other wait of that thread does (for a helper thread, say,
 * with the key still unfetched), which is why the system call it sleeps in
 * is looked at: of the emulator's own code only the STOP instruction calls
 * sigsuspend() once the Amiga runs (read in the disassembly; the other
 * caller is the timer calibration at its start). The emulator sleeps like
 * this unless "nosleep" is on the kernel command line.
 *
 * After KEY_PACE_LIMIT_MS the byte goes out regardless. A machine that is
 * so short of processor time that the emulator does not get its two
 * milliseconds in that time would otherwise fall behind the keyboard,
 * whose buffer is small (16 bytes for a PS/2 keyboard, also QEMU's), and
 * lose far more keys that way.
 */
#ifndef AMITHLON_KEY_PACE_H
#define AMITHLON_KEY_PACE_H

#include <linux/ktime.h>
#include <linux/ptrace.h>
#include <linux/sched.h>
#include <linux/sched/task_stack.h>

#define KEY_PACE_RUN_NS (2 * NSEC_PER_MSEC)
#define KEY_PACE_LIMIT_MS 30
/* How often to look again while a byte waits. */
#define KEY_PACE_POLL_NS NSEC_PER_MSEC

struct key_pace {
	bool taken;		/* a byte has been taken; the rest is from that moment */
	u64 runtime;		/* running time of the thread */
	ktime_t time;
};

/* The thread takes a keyboard byte now. */
static inline void key_pace_taken(struct key_pace *pace, const struct task_struct *thread)
{
	pace->taken = true;
	pace->runtime = thread->se.sum_exec_runtime;
	pace->time = ktime_get();
}

/* The i386 system calls behind sigsuspend(): the emulator's C library uses
 * the second where the kernel has it.
 */
#define KEY_PACE_I386_SIGSUSPEND 72
#define KEY_PACE_I386_RT_SIGSUSPEND 179

/* Is the thread asleep in sigsuspend()? Its saved registers are looked at
 * without stopping it: if it wakes in that moment the answer is about the
 * moment before, when it was asleep there, and that is all that is asked.
 */
static inline bool key_pace_idle(struct task_struct *thread)
{
	unsigned long call;

	if (READ_ONCE(thread->__state) != TASK_INTERRUPTIBLE || READ_ONCE(thread->on_cpu))
		return false;
	call = READ_ONCE(task_pt_regs(thread)->orig_ax);
	return call == KEY_PACE_I386_SIGSUSPEND || call == KEY_PACE_I386_RT_SIGSUSPEND;
}

static inline bool key_pace_ready(const struct key_pace *pace, struct task_struct *thread)
{
	return !pace->taken ||
	       thread->se.sum_exec_runtime - pace->runtime >= KEY_PACE_RUN_NS ||
	       key_pace_idle(thread) ||
	       ktime_ms_delta(ktime_get(), pace->time) >= KEY_PACE_LIMIT_MS;
}

#endif
