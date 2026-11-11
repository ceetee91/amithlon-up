// SPDX-License-Identifier: GPL-2.0-only
/* The fast page fault.
 *
 * The emulator's JIT needs a cheap way to interrupt its own generated code.
 * Every compiled block contains one instruction that stores to a special
 * page, "movl $target, address". Normally the store does nothing. To break
 * in, the emulator makes the page inaccessible; the store then faults, and
 * instead of delivering SIGSEGV the kernel resumes the task at "target",
 * the 32-bit value found 6 bytes into the faulting instruction. The
 * emulator registers the address with AMITHLON_SET_FPF.
 *
 * The original was a patch to the i386 page fault handler. A module cannot
 * patch the fault handler, so this one attaches, through ftrace, to
 * __bad_area_nosemaphore(), the internal function the fault handler calls
 * when a user-mode access has no valid mapping or permission behind it.
 * For a fault that matches the registration, the saved user instruction
 * pointer is rewritten and the function is skipped, so no signal is sent.
 *
 * This depends on an internal function and its argument order:
 *     __bad_area_nosemaphore(regs, error_code, address, pkey, si_code)
 * It was written for Linux 7.2 and must be checked against any other
 * version.
 */
#include <linux/capability.h>
#include <linux/ftrace.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/rcupdate.h>
#include <linux/sched/task.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <asm/ptrace.h>
#include "amithlon_abi.h"
#include "compat.h"

/* The one registration there can be. */
struct fpf_watch {
	struct task_struct *task;
	u32 address;
	u32 handler;
};

static DEFINE_MUTEX(config_lock);
static struct fpf_watch __rcu *active;
static u32 last_fault_eip;

/* Stands in for __bad_area_nosemaphore() when a fault has been redirected:
 * same arguments, does nothing, returns to the fault handler. */
static noinline notrace void fault_handled(struct pt_regs *regs, unsigned long error_code,
					   unsigned long address, u32 pkey, int si_code)
{
}

/* Runs at the entry of __bad_area_nosemaphore(). */
static void notrace bad_area_entry(unsigned long ip, unsigned long parent_ip,
				   struct ftrace_ops *ops, struct ftrace_regs *fregs)
{
	struct fpf_watch *watch;
	struct pt_regs *regs;
	unsigned long address;
	u32 fault_eip, target;

	if (!fregs || !ftrace_regs_has_args(fregs))
		return;
	rcu_read_lock();
	watch = rcu_dereference(active);
	if (!watch || !watch->handler || current != watch->task)
		goto out;
	regs = (struct pt_regs *)ftrace_regs_get_argument(fregs, 0);
	address = ftrace_regs_get_argument(fregs, 2);
	/* Only a fault of 32-bit user code on the registered address. */
	if (!regs || !user_mode(regs) || address != watch->address || user_64bit_mode(regs))
		goto out;
	fault_eip = (u32)instruction_pointer(regs);
	/* As in the original, the address is remembered even if the
	 * instruction then cannot be read. */
	WRITE_ONCE(last_fault_eip, fault_eip);
	if (copy_from_user_nofault(&target, (const void __user *)(unsigned long)(u32)(fault_eip + 6),
				   sizeof(target)))
		goto out;	/* an ordinary SIGSEGV follows */
	regs->ip = target;
	ftrace_regs_set_instruction_pointer(fregs, (unsigned long)fault_handled);
out:
	rcu_read_unlock();
}

static struct ftrace_ops bad_area_ops = {
	.func = bad_area_entry,
	.flags = FTRACE_OPS_FL_SAVE_REGS | FTRACE_OPS_FL_RECURSION | FTRACE_OPS_FL_IPMODIFY,
};

/* Called with config_lock held. */
static void watch_replace(struct fpf_watch *watch)
{
	struct fpf_watch *old = rcu_dereference_protected(active, lockdep_is_held(&config_lock));

	rcu_assign_pointer(active, watch);
	synchronize_rcu();
	if (old) {
		put_task_struct(old->task);
		kfree(old);
	}
}

/* AMITHLON_SET_FPF and AMITHLON_GET_FPF_EIP on /dev/irq31. */
long fast_page_fault_ioctl(unsigned int command, unsigned long argument)
{
	void __user *pointer = (void __user *)argument;
	long result = 0;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	mutex_lock(&config_lock);
	if (command == AMITHLON_SET_FPF) {
		struct amithlon_fpf32 request;
		struct fpf_watch *watch;

		if (copy_from_user(&request, pointer, sizeof(request))) {
			/* As in the original: a request that cannot be read
			 * switches the mechanism off. */
			watch_replace(NULL);
			result = -EFAULT;
			goto out;
		}
		watch = kzalloc(sizeof(*watch), GFP_KERNEL);
		if (!watch) {
			result = -ENOMEM;
			goto out;
		}
		watch->task = get_task_struct(current);
		watch->address = request.address;
		watch->handler = request.handler;
		watch_replace(watch);
	} else {
		u32 value = READ_ONCE(last_fault_eip);

		if (copy_to_user(pointer, &value, sizeof(value)))
			result = -EFAULT;
	}
out:
	mutex_unlock(&config_lock);
	return result;
}

int fast_page_fault_init(void)
{
	char name[] = "__bad_area_nosemaphore";
	int rc;

	rc = ftrace_set_filter(&bad_area_ops, (unsigned char *)name, (int)strlen(name), 1);
	if (!rc)
		rc = register_ftrace_function(&bad_area_ops);
	if (rc) {
		ftrace_free_filter(&bad_area_ops);
		pr_err("amithlon_compat: cannot attach to %s: %d\n", name, rc);
	}
	return rc;
}
