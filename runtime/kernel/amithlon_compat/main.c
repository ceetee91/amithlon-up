// SPDX-License-Identifier: GPL-2.0-only
/* amithlon_compat: /dev/irq31, the control device of the interface the
 * Amithlon emulator expects from its kernel (include/amithlon_abi.h).
 *
 *   - It reports which physical memory ranges were left for the emulator.
 *   - It is the emulator's timer: the emulator names a value of the CPU's
 *     time-stamp counter, and when the counter reaches it the "interrupt"
 *     of this device is raised, which the emulator receives as signal 32.
 *   - It carries the request and enable/disable protocol that every
 *     /dev/irqN has, here for that one software interrupt.
 *   - It registers the fast page fault (fast_page_fault.c).
 *
 * The module also provides /dev/amithlon_ram (memory.c) and
 * /proc/amithlon_cpuinfo (cpuinfo.c).
 *
 * The original implementation is drivers/char/irq.c and
 * arch/i386/kernel/time.c of the published Amithlon kernel patch. Nothing
 * of it is used here; error codes follow it where the emulator could tell.
 *
 * The module cannot be unloaded: the session lasts until power-off, and
 * detaching the page fault hook safely would be code that never runs.
 */
#include <linux/capability.h>
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/hrtimer.h>
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/math64.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/sched/signal.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <asm/e820/api.h>
#include <asm/tsc.h>
#include "amithlon_abi.h"
#include "amithlon_pci_abi.h"
#include "memory_map.h"
#include "compat.h"

/* AMITHLON_GET_RANGE reports amithlon_ranges[], as first and last page
 * number (memory.c fills it in). The emulator maps each range at its
 * physical address and builds the Amiga's memory from them, so the order
 * and the limits are part of what the running system looks like to AmigaOS.
 */

static struct cdev control;
static const dev_t control_dev = MKDEV(AMITHLON_MAJOR, AMITHLON_CONTROL_MINOR);

/* One open /dev/irq31. After AMITHLON_IRQ_REQUEST it has an owner task,
 * which is told about every interrupt by signal and through poll(). */
struct event_channel {
	struct list_head link;
	struct task_struct *owner;
	wait_queue_head_t wait;
	s32 signal;
	u32 flags;
	u32 selected;		/* interrupts since the last poll() */
	u32 skipping;
};

static LIST_HEAD(channels);
static DEFINE_SPINLOCK(event_lock);	/* channels and the three below */
static u32 disabled_count, skipping_count;
static u64 deadline = U64_MAX;		/* a value of the emulator's counter; U64_MAX: none */
static DEFINE_MUTEX(timer_lock);
static struct hrtimer event_timer;

/* For diagnosis, readable in /sys/module/amithlon_compat/parameters: the
 * state of the emulator's timer and how many of its events were delivered
 * or fell on a disabled channel (dropped, as in the original driver). */
static u64 events_delivered, events_dropped;
module_param_named(timer_deadline, deadline, ullong, 0444);
module_param_named(events_disabled, disabled_count, uint, 0444);
module_param_named(events_skipping, skipping_count, uint, 0444);
module_param(events_delivered, ullong, 0444);
module_param(events_dropped, ullong, 0444);

bool amithlon_range_is_reserved(u64 start, u64 end)
{
	u64 address;

	if (region_intersects(start, end - start, IORESOURCE_SYSTEM_RAM,
			      IORES_DESC_NONE) != REGION_DISJOINT)
		return false;
	for (address = start; address < end; address += PAGE_SIZE)
		if (!e820__mapped_any(address, address + PAGE_SIZE, E820_TYPE_RESERVED))
			return false;
	return true;
}

/* Raises the interrupt of /dev/irq31. Called with event_lock held. */
static void deliver_events_locked(void)
{
	struct event_channel *channel;

	if (disabled_count) {
		events_dropped++;
		return;
	}
	events_delivered++;
	list_for_each_entry(channel, &channels, link) {
		if ((channel->flags & AMITHLON_IRQ_CONSENT) && skipping_count)
			continue;
		channel->selected++;
		wake_up_interruptible(&channel->wait);
		if (channel->signal != -1 && pid_alive(channel->owner) &&
		    !(READ_ONCE(channel->owner->flags) & PF_EXITING))
			send_sig(channel->signal, channel->owner, 1);
	}
}

/* How long the emulator's counter takes for this many cycles. That counter
 * is the real one shifted right (tsc.c; by 0 unless the real one is too
 * fast for the emulator), so its cycles are first shifted back into real
 * ones. Cycles divided by kHz is milliseconds. Dividing first keeps a
 * deadline far in the future from overflowing; the result saturates at
 * KTIME_MAX.
 */
static u64 cycles_to_ns(u64 cycles)
{
	u32 remainder, frequency = READ_ONCE(tsc_khz);
	u64 milliseconds, fraction, base;

	if (!frequency || cycles > U64_MAX >> amithlon_tsc_shift)
		return KTIME_MAX;
	cycles <<= amithlon_tsc_shift;
	milliseconds = div_u64_rem(cycles, frequency, &remainder);
	if (milliseconds > div_u64(KTIME_MAX, NSEC_PER_MSEC))
		return KTIME_MAX;
	base = milliseconds * NSEC_PER_MSEC;
	fraction = div_u64((u64)remainder * NSEC_PER_MSEC, frequency);
	return fraction > KTIME_MAX - base ? KTIME_MAX : base + fraction;
}

static enum hrtimer_restart event_expired(struct hrtimer *timer)
{
	unsigned long irqflags;
	u64 now;

	spin_lock_irqsave(&event_lock, irqflags);
	if (deadline == U64_MAX) {
		spin_unlock_irqrestore(&event_lock, irqflags);
		return HRTIMER_NORESTART;
	}
	now = amithlon_tsc_read();
	if (now < deadline) {
		/* The kernel's clock ran ahead of the counter: wait for the rest. */
		hrtimer_set_expires(timer, ktime_add_safe(ktime_get(),
				 ns_to_ktime(cycles_to_ns(deadline - now))));
		spin_unlock_irqrestore(&event_lock, irqflags);
		return HRTIMER_RESTART;
	}
	deadline = U64_MAX;
	deliver_events_locked();
	spin_unlock_irqrestore(&event_lock, irqflags);
	return HRTIMER_NORESTART;
}

/* The deadline is a value of the time-stamp counter as the emulator read it
 * with RDTSC, on whichever CPU it was running. It is compared here with the
 * counter of the CPU this code runs on, so the two have to be the same
 * counter or counters that agree. One of three things makes that so:
 *
 *   - there is only one CPU, as on the kernel the emulator was written for;
 *   - the kernel has found the counters of all CPUs synchronised and has
 *     not withdrawn that since. check_tsc_unstable() is its verdict: it
 *     covers the checks at boot, the comparison made when each further CPU
 *     is started, and the clocksource watchdog, which keeps comparing the
 *     CPUs while the system runs;
 *   - the caller can run on one CPU only (the supervisor confines the
 *     emulator that way). The timer is started pinned, so its callback
 *     reads the counter of that same CPU.
 *
 * If the emulator is shown a scaled counter (tsc.c), its RDTSC is answered
 * in the kernel from the counter of the CPU it runs on, and all of this
 * holds unchanged. Only if the supervisor has to answer instead does the
 * value come from another CPU, and the third case no longer counts.
 */
static bool counters_comparable(void)
{
	return num_online_cpus() == 1 || !check_tsc_unstable() ||
	       (current->nr_cpus_allowed == 1 && !amithlon_tsc_read_elsewhere());
}

/* AMITHLON_SET_TIMER. */
static long set_timer(void __user *pointer)
{
	u64 when, now, delay;
	unsigned long irqflags;

	if (copy_from_user(&when, pointer, sizeof(when)))
		return -EFAULT;
	if (!cpu_feature_enabled(X86_FEATURE_TSC) || !READ_ONCE(tsc_khz))
		return -EOPNOTSUPP;
	if (!counters_comparable()) {
		pr_err_once("amithlon_compat: timer refused: the time-stamp counters of this machine's CPUs do not agree (the kernel calls the tsc clocksource unstable) and task %d may run on %d of them; confine it to one CPU\n",
			    task_pid_nr(current), current->nr_cpus_allowed);
		return -EOPNOTSUPP;
	}
	mutex_lock(&timer_lock);
	/* The timer callback takes event_lock: cancel before taking it. */
	hrtimer_cancel(&event_timer);
	spin_lock_irqsave(&event_lock, irqflags);
	deadline = when;
	spin_unlock_irqrestore(&event_lock, irqflags);
	if (when != U64_MAX) {
		/* Pinned: the callback runs on the CPU whose counter is read
		 * here, which is also where the signal's receiver runs. */
		now = amithlon_tsc_read();
		delay = when > now ? cycles_to_ns(when - now) : 0;
		hrtimer_start(&event_timer, ktime_add_safe(ktime_get(), ns_to_ktime(delay)),
			      HRTIMER_MODE_ABS_PINNED_SOFT);
	}
	mutex_unlock(&timer_lock);
	return 0;
}

/* Takes the channel out of use. Called with event_lock held; the caller
 * drops the returned task reference after releasing the lock.
 */
static struct task_struct *detach_channel(struct event_channel *channel)
{
	struct task_struct *owner = channel->owner;

	if (owner) {
		list_del_init(&channel->link);
		skipping_count -= channel->skipping;
		channel->skipping = 0;
		channel->selected = 0;
		channel->owner = NULL;
		wake_up_interruptible(&channel->wait);
	}
	return owner;
}

/* AMITHLON_IRQ_REQUEST. */
static long request_channel(struct file *file, void __user *pointer)
{
	struct amithlon_irq_request request;
	struct event_channel *channel = file->private_data, *other;
	unsigned long irqflags;
	long rc = 0;
	u32 flags;

	if (copy_from_user(&request, pointer, sizeof(request)))
		return -EFAULT;
	flags = (u32)request.flags;
	spin_lock_irqsave(&event_lock, irqflags);
	if (channel->owner && channel->owner != current) {
		rc = -EACCES;
		goto out;
	}
	if ((file->f_flags & O_ACCMODE) != O_RDWR) {
		rc = -EACCES;
		goto out;
	}
	if ((request.signal != -1 && (request.signal < 1 || request.signal > _NSIG)) ||
	    (flags & ~AMITHLON_IRQ_FLAGS)) {
		rc = -EINVAL;
		goto out;
	}
	/* A second user is only possible if both agree to share. */
	list_for_each_entry(other, &channels, link) {
		if (other->owner == current || !(other->flags & AMITHLON_IRQ_SHARED) ||
		    !(flags & AMITHLON_IRQ_SHARED)) {
			rc = -EBUSY;
			goto out;
		}
	}
	if ((flags & AMITHLON_IRQ_SKIPPING) && skipping_count == U32_MAX) {
		rc = -EOVERFLOW;
		goto out;
	}
	get_task_struct(current);
	channel->owner = current;
	channel->signal = request.signal;
	channel->flags = flags;
	channel->skipping = !!(flags & AMITHLON_IRQ_SKIPPING);
	skipping_count += channel->skipping;
	list_add_tail(&channel->link, &channels);
out:
	spin_unlock_irqrestore(&event_lock, irqflags);
	return rc;
}

/* The ioctls every /dev/irqN has. */
static long event_ioctl(struct file *file, unsigned int cmd, void __user *pointer)
{
	struct event_channel *channel = file->private_data;
	struct task_struct *owner = NULL;
	unsigned long irqflags;
	long rc = 0;

	if (cmd == AMITHLON_IRQ_REQUEST)
		return request_channel(file, pointer);
	if (cmd == AMITHLON_SET_TIMER)
		return set_timer(pointer);	/* any opener may, as in the original */
	if (cmd == AMITHLON_IRQ_SIMULATE) {
		if ((file->f_flags & O_ACCMODE) != O_RDWR)
			return -EACCES;
		spin_lock_irqsave(&event_lock, irqflags);
		deliver_events_locked();
		spin_unlock_irqrestore(&event_lock, irqflags);
		return 0;
	}
	if (cmd < AMITHLON_IRQ_FREE || cmd > AMITHLON_IRQ_CONSENT_OFF)
		return -ENOSYS;
	spin_lock_irqsave(&event_lock, irqflags);
	if (!channel->owner)
		rc = -EPERM;
	else if (channel->owner != current)
		rc = -EACCES;
	else switch (cmd) {
	case AMITHLON_IRQ_FREE:
		owner = detach_channel(channel);
		break;
	case AMITHLON_IRQ_ENABLE:
		if (disabled_count)
			disabled_count--;
		break;
	case AMITHLON_IRQ_DISABLE:
		if (disabled_count == U32_MAX)
			rc = -EOVERFLOW;
		else
			disabled_count++;
		break;
	case AMITHLON_IRQ_SKIP_ON:
		if (skipping_count == U32_MAX || channel->skipping == U32_MAX)
			rc = -EOVERFLOW;
		else {
			skipping_count++;
			channel->skipping++;
		}
		break;
	case AMITHLON_IRQ_SKIP_OFF:
		if (!channel->skipping)
			rc = -EPERM;
		else {
			channel->skipping--;
			skipping_count--;
		}
		break;
	case AMITHLON_IRQ_CONSENT_ON:
		channel->flags |= AMITHLON_IRQ_CONSENT;
		break;
	case AMITHLON_IRQ_CONSENT_OFF:
		channel->flags &= ~AMITHLON_IRQ_CONSENT;
		break;
	}
	spin_unlock_irqrestore(&event_lock, irqflags);
	if (owner)
		put_task_struct(owner);
	return rc;
}

static __poll_t control_poll(struct file *file, poll_table *wait)
{
	struct event_channel *channel = file->private_data;
	unsigned long irqflags;
	__poll_t result;

	poll_wait(file, &channel->wait, wait);
	spin_lock_irqsave(&event_lock, irqflags);
	if (!channel->owner)
		result = EPOLLERR | EPOLLNVAL;
	else {
		result = channel->selected ? EPOLLIN | EPOLLRDNORM : 0;
		channel->selected = 0;
	}
	spin_unlock_irqrestore(&event_lock, irqflags);
	return result;
}

static int control_open(struct inode *inode, struct file *file)
{
	struct event_channel *channel;
	int rc;

	/* What /dev/mem asks for, which the emulator needs anyway. */
	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	channel = kzalloc(sizeof(*channel), GFP_KERNEL);
	if (!channel)
		return -ENOMEM;
	INIT_LIST_HEAD(&channel->link);
	init_waitqueue_head(&channel->wait);
	rc = nonseekable_open(inode, file);
	if (rc) {
		kfree(channel);
		return rc;
	}
	file->private_data = channel;
	return 0;
}

static int control_release(struct inode *inode, struct file *file)
{
	struct event_channel *channel = file->private_data;
	struct task_struct *owner;
	unsigned long irqflags;

	spin_lock_irqsave(&event_lock, irqflags);
	owner = detach_channel(channel);
	spin_unlock_irqrestore(&event_lock, irqflags);
	if (owner)
		put_task_struct(owner);
	kfree(channel);
	return 0;
}

/* AMITHLON_GET_RANGE: see amithlon_abi.h for the odd encoding. */
static long get_range(void __user *pointer)
{
	__s32 index, value;
	bool first;

	if (copy_from_user(&index, pointer, sizeof(index)))
		return -EFAULT;
	if (index == -1) {
		value = (__s32)amithlon_range_count;
	} else {
		first = index & 1;
		index /= 2;
		if (index < 0 || index >= AMITHLON_RANGE_CAPACITY)
			return -EFAULT;
		if (index >= amithlon_range_count)
			value = 0;
		else
			value = (__s32)(first ? amithlon_ranges[index].first_page :
					amithlon_ranges[index].last_page);
	}
	return copy_to_user(pointer, &value, sizeof(value)) ? -EFAULT : 0;
}

/* The PCI commands arrive here too. They are the business of the module
 * amithlon_pci; without it they are not implemented, as any unknown command.
 */
static long (*pci_op)(void __user *argument);

static long control_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *pointer = (void __user *)arg;

	if (cmd == AMITHLON_SET_FPF || cmd == AMITHLON_GET_FPF_EIP)
		return fast_page_fault_ioctl(cmd, arg);
	if (cmd == AMITHLON_GET_RANGE)
		return get_range(pointer);
	if (cmd == AMITHLON_PCI_OP)
		return pci_op ? pci_op(pointer) : -ENOSYS;
	return event_ioctl(file, cmd, pointer);
}

static const struct file_operations control_ops = {
	.owner = THIS_MODULE,
	.open = control_open,
	.release = control_release,
	.poll = control_poll,
	.unlocked_ioctl = control_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static int __init amithlon_compat_init(void)
{
	unsigned int i;
	int rc;

	/* The numbers the 32-bit emulator was compiled with. */
	static_assert(AMITHLON_GET_RANGE == 0xc004690cU);
	static_assert(sizeof(struct amithlon_irq_request) == 8);
	static_assert(AMITHLON_IRQ_REQUEST == 0x40086901U);
	static_assert(AMITHLON_SET_TIMER == 0x4008690bU);
	static_assert(sizeof(struct amithlon_fpf32) == 12);
	static_assert(AMITHLON_SET_FPF == 0x400c690dU);
	static_assert(AMITHLON_GET_FPF_EIP == 0x8004690dU);
	static_assert(PAGE_SHIFT == 12);

	rc = amithlon_tsc_init();
	if (rc)
		return rc;
	rc = cpuinfo_init();
	if (rc)
		goto fail_tsc;
	/* Handing out memory that Linux uses would destroy the system:
	 * memory.c offers what the boot command line reserved, or what it
	 * has itself taken from Linux, and nothing else.
	 */
	rc = amithlon_memory_init();
	if (rc)
		goto fail_cpuinfo;
	pci_op = symbol_get(amithlon_pci_op);
	hrtimer_setup(&event_timer, event_expired, CLOCK_MONOTONIC, HRTIMER_MODE_ABS_SOFT);
	rc = register_chrdev_region(control_dev, 1, "amithlon_compat");
	if (rc)
		goto fail_low_bank;
	cdev_init(&control, &control_ops);
	control.owner = THIS_MODULE;
	rc = cdev_add(&control, control_dev, 1);
	if (rc)
		goto fail_region;
	rc = fast_page_fault_init();
	if (rc)
		goto fail_cdev;
	for (i = 0; i < amithlon_range_count; i++)
		pr_info("amithlon_compat: memory range %u: pages %x..%x\n", i,
			amithlon_ranges[i].first_page, amithlon_ranges[i].last_page);
	pr_info("amithlon_compat: /dev/irq31 and /dev/amithlon_ram ready, fast page fault attached\n");
	pr_info("amithlon_compat: timer: %u CPUs, time-stamp counter at %u kHz, %s\n",
		num_online_cpus(), tsc_khz,
		check_tsc_unstable() ? "NOT synchronised between CPUs" : "synchronised between CPUs");
	return 0;

fail_cdev:
	cdev_del(&control);
fail_region:
	unregister_chrdev_region(control_dev, 1);
fail_low_bank:
	amithlon_memory_exit();
fail_cpuinfo:
	cpuinfo_exit();
fail_tsc:
	amithlon_tsc_exit();
	return rc;
}

module_init(amithlon_compat_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Amithlon kernel interface: /dev/irq31 (memory ranges, timer, fast page fault) and /dev/amithlon_ram");
