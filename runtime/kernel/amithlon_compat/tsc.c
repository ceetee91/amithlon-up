// SPDX-License-Identifier: GPL-2.0-only
/* The emulator's time-stamp counter, when the real one is too fast for it.
 *
 * The emulator reads the counter itself, with RDTSC, and takes the counter's
 * rate from /proc/cpuinfo as a number of hertz that it can only hold in 32
 * bits (cpuinfo.c). A counter faster than 4,294,967,295 Hz cannot be told
 * to it: the Amiga's clock and timers run fast by the true rate divided by
 * what is left of it after the wrap-around.
 *
 * The rate of the real counter cannot be changed, so the emulator is shown
 * another one: the real counter shifted right by amithlon_tsc_shift bits,
 * which counts at the real rate divided by two to that power. Everything
 * that connects the emulator's idea of the counter with real time uses the
 * same shift:
 *
 *   the values it reads   RDTSC is made to fault in the emulator's tasks
 *                         (the supervisor asks for that with
 *                         prctl(PR_SET_TSC, PR_TSC_SIGSEGV), which sets
 *                         CR4.TSD while they run) and is answered here with
 *                         the shifted value;
 *   the rate it is told   cpuinfo.c reports the shifted rate;
 *   the deadlines it sets main.c reads them as values of the shifted
 *                         counter.
 *
 * Whatever the emulator passes on to AmigaOS (counter values and the rate
 * in the registers at 0xdff180) is then consistent by itself, as is any x86
 * code loaded into it: the fault does not depend on where the instruction
 * is.
 *
 * A module cannot register a handler for the general protection fault that
 * RDTSC raises. This one attaches, through ftrace, to
 * fixup_vdso_exception(), a function the fault handler calls for every
 * fault of user code before it sends a signal, and which makes the handler
 * return without one if it answers true:
 *
 *     bool fixup_vdso_exception(regs, trapnr, error_code, fault_address)
 *
 * For a general protection fault of a task that has its counter switched
 * off, the call is redirected to tsc_fixup() below. That depends on this
 * internal function, its arguments and its place in
 * exc_general_protection(); it was written for Linux 7.2 and must be
 * checked against any other version. If the function cannot be attached
 * to, the supervisor answers the faults instead, from the SIGSEGV stops it
 * sees anyway; that is much slower for each read (/proc/amithlon_tsc says
 * which of the two is in use).
 *
 * The shift is 0 and nothing is trapped unless the counter is faster than
 * the emulator can hold; then it is the smallest shift that brings the
 * rate below the limit. The parameter tsc_shift=N forces trapping with a
 * shift of N (0: trap, do not scale), which is how this is tested on a
 * machine with a slower counter. tsc_user=1 leaves the faults to the
 * supervisor even though the kernel could answer them.
 */
#include <linux/atomic.h>
#include <linux/ftrace.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>
#include <linux/thread_info.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>
#include <asm/cpufeature.h>
#include <asm/msr.h>
#include <asm/ptrace.h>
#include <asm/trapnr.h>
#include <asm/tsc.h>
#include "compat.h"

/* The highest rate, in kHz, that is below 2^32 Hz. */
#define EMULATOR_KHZ_LIMIT (U32_MAX / 1000)
#define MAX_SHIFT 8

static int tsc_shift = -1;
module_param(tsc_shift, int, 0444);
MODULE_PARM_DESC(tsc_shift, "show the emulator the time-stamp counter shifted right by this many bits (default: only as far as needed)");
static bool tsc_user;
module_param(tsc_user, bool, 0444);
MODULE_PARM_DESC(tsc_user, "leave the emulator's RDTSC faults to the supervisor");
static bool tsc_sites;
module_param(tsc_sites, bool, 0444);
MODULE_PARM_DESC(tsc_sites, "count the emulator's reads of the counter by the address of the instruction, and log the counts");

unsigned int amithlon_tsc_shift __read_mostly;
static bool trapping __read_mostly;	/* the emulator's RDTSC is to fault */
static bool attached;			/* and is answered here */
static atomic64_t reads;

/* For tsc_sites: where the reads come from, and how many there are. A
 * diagnostic: every ten seconds the kernel log gets the number of reads,
 * every minute also the table. The table is small because the emulator has
 * about fifty such instructions. */
#define SITES 128
static struct {
	u32 ip;
	u64 count;
} sites[SITES];
static u64 sites_elsewhere;
static DEFINE_SPINLOCK(sites_lock);
static struct delayed_work report_work;

static void count_site(u32 ip)
{
	unsigned int i, slot = (ip ^ (ip >> 7)) % SITES;
	unsigned long irqflags;

	spin_lock_irqsave(&sites_lock, irqflags);
	for (i = 0; i < SITES; i++, slot = (slot + 1) % SITES) {
		if (sites[slot].count && sites[slot].ip != ip)
			continue;
		sites[slot].ip = ip;
		sites[slot].count++;
		break;
	}
	if (i == SITES)
		sites_elsewhere++;
	spin_unlock_irqrestore(&sites_lock, irqflags);
}

/* Stands in for fixup_vdso_exception() at a general protection fault of a
 * task whose counter is switched off: same arguments, same meaning of the
 * result. It runs where that function would, with interrupts enabled, and
 * may fault on the user's memory.
 *
 * RDTSC is 0f 31. RDTSCP, 0f 01 f9, faults in the same way and also gives
 * the number the kernel keeps in TSC_AUX; the emulator has none, but code
 * loaded into it might.
 *
 * Any other fault gets "false" and with it the signal it would have got.
 * (The real function looks for an exception fixup in the vDSO, which only
 * SGX enclaves have.)
 */
static noinline notrace bool tsc_fixup(struct pt_regs *regs, int trapnr,
				       unsigned long error_code, unsigned long fault_address)
{
	const u8 __user *code = (const u8 __user *)regs->ip;
	unsigned int length = 2;
	u8 first, second, third;
	u32 aux = 0;
	u64 value;

	if (get_user(first, code) || first != 0x0f || get_user(second, code + 1))
		return false;
	if (second == 0x31) {
		value = rdtsc();
	} else if (second == 0x01 && boot_cpu_has(X86_FEATURE_RDTSCP) &&
		   !get_user(third, code + 2) && third == 0xf9) {
		u32 low, high;

		asm volatile("rdtscp" : "=a" (low), "=d" (high), "=c" (aux));
		value = (u64)high << 32 | low;
		regs->cx = aux;
		length = 3;
	} else {
		return false;
	}
	value >>= amithlon_tsc_shift;
	regs->ax = (u32)value;
	regs->dx = (u32)(value >> 32);
	regs->ip += length;
	atomic64_inc(&reads);
	if (tsc_sites)
		count_site((u32)(regs->ip - length));
	return true;
}

/* Runs at the entry of fixup_vdso_exception(). */
static void notrace vdso_fixup_entry(unsigned long ip, unsigned long parent_ip,
				     struct ftrace_ops *ops, struct ftrace_regs *fregs)
{
	struct pt_regs *regs;

	if (!fregs || !ftrace_regs_has_args(fregs))
		return;
	if ((int)ftrace_regs_get_argument(fregs, 1) != X86_TRAP_GP ||
	    !test_thread_flag(TIF_NOTSC))
		return;
	regs = (struct pt_regs *)ftrace_regs_get_argument(fregs, 0);
	if (!regs || !user_mode(regs))
		return;
	ftrace_regs_set_instruction_pointer(fregs, (unsigned long)tsc_fixup);
}

static struct ftrace_ops vdso_fixup_ops = {
	.func = vdso_fixup_entry,
	.flags = FTRACE_OPS_FL_SAVE_REGS | FTRACE_OPS_FL_RECURSION | FTRACE_OPS_FL_IPMODIFY,
};

/* The counter as the emulator sees it. */
u64 amithlon_tsc_read(void)
{
	return rdtsc_ordered() >> amithlon_tsc_shift;
}

/* Its rate, in Hz. */
u64 amithlon_tsc_hz(void)
{
	return ((u64)READ_ONCE(tsc_khz) * 1000) >> amithlon_tsc_shift;
}

bool amithlon_tsc_read_elsewhere(void)
{
	return trapping && !attached;
}

/* /proc/amithlon_tsc: what was decided, for the supervisor (the lines
 * "shift" and "trap") and for whoever wants to know how often the emulator
 * reads the counter. */
static int tsc_show(struct seq_file *file, void *unused)
{
	unsigned long irqflags;
	unsigned int i;

	seq_printf(file, "counter_khz %u\nshift %u\nemulator_hz %llu\ntrap %s\nreads %llu\n",
		   READ_ONCE(tsc_khz), amithlon_tsc_shift, amithlon_tsc_hz(),
		   !trapping ? "off" : attached ? "kernel" : "supervisor",
		   (u64)atomic64_read(&reads));
	if (!tsc_sites)
		return 0;
	spin_lock_irqsave(&sites_lock, irqflags);
	for (i = 0; i < SITES; i++)
		if (sites[i].count)
			seq_printf(file, "site %08x %llu\n", sites[i].ip, sites[i].count);
	if (sites_elsewhere)
		seq_printf(file, "site elsewhere %llu\n", sites_elsewhere);
	spin_unlock_irqrestore(&sites_lock, irqflags);
	return 0;
}

static void report(struct work_struct *work)
{
	static u64 before;
	static unsigned int round;
	u64 now = (u64)atomic64_read(&reads);
	unsigned long irqflags;
	unsigned int i;

	pr_info("amithlon_compat: counter reads: %llu, %llu in the last 10 s\n", now, now - before);
	before = now;
	if (++round % 6 == 0) {
		spin_lock_irqsave(&sites_lock, irqflags);
		for (i = 0; i < SITES; i++)
			if (sites[i].count)
				pr_info("amithlon_compat: counter read at %08x: %llu\n",
					sites[i].ip, sites[i].count);
		if (sites_elsewhere)
			pr_info("amithlon_compat: counter read elsewhere: %llu\n", sites_elsewhere);
		spin_unlock_irqrestore(&sites_lock, irqflags);
	}
	schedule_delayed_work(&report_work, 10 * HZ);
}

int amithlon_tsc_init(void)
{
	char name[] = "fixup_vdso_exception";
	unsigned int frequency = READ_ONCE(tsc_khz);
	int rc;

	if (tsc_shift >= 0) {
		amithlon_tsc_shift = min(tsc_shift, MAX_SHIFT);
		trapping = true;
	} else {
		while ((frequency >> amithlon_tsc_shift) > EMULATOR_KHZ_LIMIT)
			amithlon_tsc_shift++;
		trapping = amithlon_tsc_shift > 0;
	}
	if (trapping && !tsc_user) {
		rc = ftrace_set_filter(&vdso_fixup_ops, (unsigned char *)name, (int)strlen(name), 1);
		if (!rc)
			rc = register_ftrace_function(&vdso_fixup_ops);
		if (rc) {
			ftrace_free_filter(&vdso_fixup_ops);
			pr_warn("amithlon_compat: cannot attach to %s (%d): the supervisor has to answer the emulator's RDTSC, which is slow\n",
				name, rc);
		} else {
			attached = true;
		}
	}
	if (attached && tsc_sites) {
		INIT_DELAYED_WORK(&report_work, report);
		schedule_delayed_work(&report_work, 10 * HZ);
	}
	if (!proc_create_single("amithlon_tsc", 0444, NULL, tsc_show)) {
		if (attached)
			unregister_ftrace_function(&vdso_fixup_ops);
		return -ENOMEM;
	}
	if ((frequency >> amithlon_tsc_shift) > EMULATOR_KHZ_LIMIT)
		pr_warn("amithlon_compat: the time-stamp counter runs at %u kHz and is shown to the emulator at %llu Hz, still more than the 4294967295 Hz it can hold: its clock will run fast\n",
			frequency, amithlon_tsc_hz());
	else if (trapping)
		pr_info("amithlon_compat: the time-stamp counter runs at %u kHz%s; the emulator is shown it shifted right by %u, %llu Hz, and its RDTSC is answered by the %s\n",
			frequency, frequency > EMULATOR_KHZ_LIMIT ? ", more than the emulator can hold" : "",
			amithlon_tsc_shift, amithlon_tsc_hz(), attached ? "kernel" : "supervisor");
	return 0;
}

void amithlon_tsc_exit(void)
{
	remove_proc_entry("amithlon_tsc", NULL);
	if (attached && tsc_sites)
		cancel_delayed_work_sync(&report_work);
	if (attached)
		unregister_ftrace_function(&vdso_fixup_ops);
}
