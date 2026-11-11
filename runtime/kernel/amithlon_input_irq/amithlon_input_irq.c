// SPDX-License-Identifier: GPL-2.0-only
/* amithlon_input_irq: /dev/irq1 and /dev/irq12, the keyboard and mouse
 * interrupts for the emulator.
 *
 * In the original Amithlon kernel every hardware interrupt N had a device
 * /dev/irqN (include/amithlon_abi.h). A program that requests one gets a
 * signal each time the interrupt fires. The interrupt is then left disabled
 * until the program says AMITHLON_IRQ_ENABLE, which it does once it has
 * dealt with the device; that is what makes it safe to handle a level-
 * triggered interrupt from user space. The emulator uses this to drive the
 * PS/2 controller itself: this module never touches the controller (it
 * only looks at its status when an interrupt is requested, see
 * byte_waiting), and the kernel's own keyboard and mouse drivers must be
 * kept away from it (i8042.nokbd=1 i8042.noaux=1 on the kernel command
 * line).
 *
 * Only interrupts 1 and 12 are provided. The other /dev/irqN nodes exist
 * in the initramfs with no driver behind them.
 *
 * One thing is added to the original protocol: a keyboard interrupt is
 * held back until the emulator has had the chance to deal with the
 * previous one. amithlon_key_pace.h says why and when.
 */
#include <linux/capability.h>
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/hrtimer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/sched/signal.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include "amithlon_abi.h"
#include "amithlon_key_pace.h"

#define KEYBOARD_IRQ 1

/* One of the two interrupt lines. */
struct input_line {
	unsigned int irq;
	struct cdev cdev;
	struct mutex config;	/* serialises the ioctls of the line */
	spinlock_t lock;	/* the channel list, the counters, the channels' state */
	struct list_head channels;
	u32 disabled;		/* how many times the interrupt is disabled right now */
	u32 skipping;
	struct hrtimer pace;	/* runs while a channel's interrupt is held back */
};

/* One open /dev/irqN. After AMITHLON_IRQ_REQUEST it has an owner task. */
struct input_channel {
	struct input_line *line;
	struct list_head link;
	struct task_struct *owner;
	wait_queue_head_t wait;
	s32 signal;
	u32 flags;
	u32 selected;		/* interrupts since the last poll() */
	u32 skipping;
	u32 credits;		/* disables this channel caused that are not yet undone */
	bool retiring;
	struct key_pace pace;	/* keyboard only */
	bool held;		/* an interrupt is being held back */
};

static struct input_line lines[2];
static const unsigned int irq_numbers[2] = {1, 12};

/* Tells the owner about an interrupt. Called with line->lock held. */
static void notify_locked(struct input_channel *channel)
{
	channel->selected++;
	wake_up_interruptible(&channel->wait);
	if (channel->signal != -1 && pid_alive(channel->owner) &&
	    !(READ_ONCE(channel->owner->flags) & PF_EXITING))
		send_sig(channel->signal, channel->owner, 1);
}

/* May the owner have this interrupt now? Called with line->lock held. */
static bool keyboard_ready(const struct input_channel *channel)
{
	return channel->line->irq != KEYBOARD_IRQ || key_pace_ready(&channel->pace, channel->owner);
}

/* Delivers the interrupts that were held back, once their owners are ready. */
static enum hrtimer_restart pace_timer(struct hrtimer *timer)
{
	struct input_line *line = container_of(timer, struct input_line, pace);
	struct input_channel *channel;
	unsigned long flags;
	bool waiting = false;

	spin_lock_irqsave(&line->lock, flags);
	list_for_each_entry(channel, &line->channels, link) {
		if (!channel->held)
			continue;
		if (keyboard_ready(channel)) {
			channel->held = false;
			notify_locked(channel);
		} else {
			waiting = true;
		}
	}
	spin_unlock_irqrestore(&line->lock, flags);
	if (!waiting)
		return HRTIMER_NORESTART;
	hrtimer_forward_now(timer, ns_to_ktime(KEY_PACE_POLL_NS));
	return HRTIMER_RESTART;
}

static irqreturn_t input_interrupt(int irq, void *data)
{
	struct input_channel *channel = data;
	struct input_line *line = channel->line;
	unsigned long flags;

	spin_lock_irqsave(&line->lock, flags);
	/* With DEBUG_SHIRQ the kernel calls the handler once more from free_irq. */
	if (channel->retiring) {
		spin_unlock_irqrestore(&line->lock, flags);
		return IRQ_NONE;
	}
	/* The interrupt stays off until the owner says AMITHLON_IRQ_ENABLE. */
	disable_irq_nosync(irq);
	line->disabled++;
	channel->credits++;
	if ((channel->flags & AMITHLON_IRQ_CONSENT) && line->skipping) {
		/* not wanted */
	} else if (keyboard_ready(channel)) {
		notify_locked(channel);
	} else {
		channel->held = true;
		hrtimer_start(&line->pace, ns_to_ktime(KEY_PACE_POLL_NS), HRTIMER_MODE_REL);
	}
	spin_unlock_irqrestore(&line->lock, flags);
	return IRQ_HANDLED;
}

/* Gives the interrupt back. Called with the line's config mutex held. The
 * handler is removed before the channel is taken apart.
 */
static void detach_channel(struct input_channel *channel)
{
	struct input_line *line = channel->line;
	struct task_struct *owner;
	unsigned long flags;
	u32 credits;
	bool remaining;

	if (!channel->owner)
		return;
	spin_lock_irqsave(&line->lock, flags);
	channel->retiring = true;
	spin_unlock_irqrestore(&line->lock, flags);
	free_irq(line->irq, channel);
	spin_lock_irqsave(&line->lock, flags);
	list_del_init(&channel->link);
	line->skipping -= channel->skipping;
	credits = channel->credits;
	line->disabled -= credits;
	remaining = !list_empty(&line->channels);
	owner = channel->owner;
	channel->owner = NULL;
	channel->credits = channel->skipping = channel->selected = 0;
	channel->pace.taken = channel->held = false;
	if (!remaining)
		line->disabled = line->skipping = 0;
	spin_unlock_irqrestore(&line->lock, flags);
	/* Undo the disables this channel still held, unless it was the last
	 * user: free_irq has then shut the interrupt down already.
	 */
	if (remaining)
		while (credits--)
			enable_irq(line->irq);
	wake_up_interruptible(&channel->wait);
	put_task_struct(owner);
}

static int input_open(struct inode *inode, struct file *file)
{
	struct input_channel *channel;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	channel = kzalloc(sizeof(*channel), GFP_KERNEL);
	if (!channel)
		return -ENOMEM;
	channel->line = container_of(inode->i_cdev, struct input_line, cdev);
	INIT_LIST_HEAD(&channel->link);
	init_waitqueue_head(&channel->wait);
	file->private_data = channel;
	return nonseekable_open(inode, file);
}

static int input_release(struct inode *inode, struct file *file)
{
	struct input_channel *channel = file->private_data;

	mutex_lock(&channel->line->config);
	detach_channel(channel);
	mutex_unlock(&channel->line->config);
	kfree(channel);
	return 0;
}

/* Does the PS/2 controller hold a byte for this line? Bit 0 of its status
 * port says that a byte is waiting, bit 5 that it is the mouse's. Reading
 * the status changes nothing.
 *
 * When the Amiga is reset the emulator gives both interrupts back and
 * requests them again a moment later. A byte that arrives in between, and
 * the release of the keys that caused the reset usually does, raises the
 * interrupt while nobody has it. An interrupt controller of 2001 remembered
 * that; with an I/O APIC it is lost, and since the controller raises no
 * further interrupt until the byte has been read, keyboard and mouse were
 * dead after the reset. So a request that finds a byte waiting begins with
 * the interrupt for it.
 */
static bool byte_waiting(unsigned int irq)
{
	u8 status = inb(0x64);

	return (status & 0x01) && !!(status & 0x20) == (irq != KEYBOARD_IRQ);
}

/* AMITHLON_IRQ_REQUEST. Called with the line's config mutex held. The
 * checks are in the order of the original, so that the same mistake gets
 * the same error.
 */
static long request_channel(struct file *file, void __user *pointer)
{
	struct input_channel *channel = file->private_data, *other;
	struct input_line *line = channel->line;
	struct amithlon_irq_request request;
	unsigned long flags;
	long result = 0;

	if (copy_from_user(&request, pointer, sizeof(request)))
		return -EFAULT;
	spin_lock_irqsave(&line->lock, flags);
	if (channel->owner && channel->owner != current) {
		result = -EACCES;
		goto unlock;
	}
	if ((file->f_flags & O_ACCMODE) != O_RDWR) {
		result = -EACCES;
		goto unlock;
	}
	if ((request.signal != -1 && (request.signal < 1 || request.signal > _NSIG)) ||
	    ((u32)request.flags & ~AMITHLON_IRQ_FLAGS)) {
		result = -EINVAL;
		goto unlock;
	}
	list_for_each_entry(other, &line->channels, link) {
		if (other->owner == current || !(other->flags & AMITHLON_IRQ_SHARED) ||
		    !(request.flags & AMITHLON_IRQ_SHARED)) {
			result = -EBUSY;
			goto unlock;
		}
	}
	if ((request.flags & AMITHLON_IRQ_SKIPPING) && line->skipping == U32_MAX) {
		result = -EOVERFLOW;
		goto unlock;
	}
	get_task_struct(current);
	channel->owner = current;
	channel->retiring = false;
	channel->signal = request.signal;
	channel->flags = (u32)request.flags;
	channel->selected = channel->credits = 0;
	channel->skipping = !!(request.flags & AMITHLON_IRQ_SKIPPING);
	line->skipping += channel->skipping;
	list_add_tail(&channel->link, &line->channels);
	spin_unlock_irqrestore(&line->lock, flags);
	result = request_irq(line->irq, input_interrupt,
		(request.flags & AMITHLON_IRQ_SHARED) ? IRQF_SHARED : 0,
		"amithlon_input_irq", channel);
	if (!result) {
		if (byte_waiting(line->irq)) {
			pr_info("amithlon_input_irq: a byte was waiting when interrupt %u was requested\n",
				line->irq);
			local_irq_save(flags);
			(void)input_interrupt((int)line->irq, channel);
			local_irq_restore(flags);
		}
		return 0;
	}
	spin_lock_irqsave(&line->lock, flags);
	list_del_init(&channel->link);
	line->skipping -= channel->skipping;
	channel->owner = NULL;
	channel->skipping = 0;
	put_task_struct(current);
unlock:
	spin_unlock_irqrestore(&line->lock, flags);
	return result;
}

static long input_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct input_channel *channel = file->private_data, *other;
	struct input_line *line = channel->line;
	unsigned long flags;
	long result = 0;
	bool enable = false;

	mutex_lock(&line->config);
	if (cmd == AMITHLON_IRQ_REQUEST) {
		result = request_channel(file, (void __user *)arg);
		goto out;
	}
	spin_lock_irqsave(&line->lock, flags);
	if (cmd == AMITHLON_IRQ_STAT) {	/* statistics: not provided */
		result = -EOPNOTSUPP;
		goto unlock;
	}
	if (cmd == AMITHLON_IRQ_SIMULATE) {
		if ((file->f_flags & O_ACCMODE) != O_RDWR)
			result = -EACCES;
		else if (!line->disabled)
			list_for_each_entry(other, &line->channels, link)
				if (!(other->flags & AMITHLON_IRQ_CONSENT) || !line->skipping)
					notify_locked(other);
		goto unlock;
	}
	if (cmd < AMITHLON_IRQ_FREE || cmd > AMITHLON_IRQ_CONSENT_OFF) {
		result = -ENOSYS;
		goto unlock;
	}
	if (!channel->owner) {
		result = -EPERM;
		goto unlock;
	}
	if (channel->owner != current) {
		result = -EACCES;
		goto unlock;
	}
	switch (cmd) {
	case AMITHLON_IRQ_FREE:
		spin_unlock_irqrestore(&line->lock, flags);
		detach_channel(channel);
		goto out;
	case AMITHLON_IRQ_ENABLE:
		/* The emulator says this when it starts to deal with an
		 * interrupt: it is about to read the keyboard's byte. */
		key_pace_taken(&channel->pace, current);
		if (line->disabled) {
			/* As in the original, this undoes one disable of the
			 * line, whichever channel caused it.
			 */
			list_for_each_entry(other, &line->channels, link)
				if (other->credits) {
					other->credits--;
					line->disabled--;
					enable = true;
					break;
				}
		}
		break;
	case AMITHLON_IRQ_DISABLE:
		if (line->disabled == U32_MAX || channel->credits == U32_MAX)
			result = -EOVERFLOW;
		else {
			disable_irq_nosync(line->irq);
			line->disabled++;
			channel->credits++;
		}
		break;
	case AMITHLON_IRQ_SKIP_ON:
		if (line->skipping == U32_MAX || channel->skipping == U32_MAX)
			result = -EOVERFLOW;
		else {
			line->skipping++;
			channel->skipping++;
		}
		break;
	case AMITHLON_IRQ_SKIP_OFF:
		if (!channel->skipping)
			result = -EPERM;
		else {
			line->skipping--;
			channel->skipping--;
		}
		break;
	case AMITHLON_IRQ_CONSENT_ON:
		channel->flags |= AMITHLON_IRQ_CONSENT;
		break;
	case AMITHLON_IRQ_CONSENT_OFF:
		channel->flags &= ~AMITHLON_IRQ_CONSENT;
		break;
	}
unlock:
	spin_unlock_irqrestore(&line->lock, flags);
	if (enable)
		enable_irq(line->irq);
	/* DISABLE returns only when no handler is running any more; that
	 * wait cannot be done under the spinlock.
	 */
	if (!result && cmd == AMITHLON_IRQ_DISABLE)
		synchronize_irq(line->irq);
out:
	mutex_unlock(&line->config);
	return result;
}

static long input_compat_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	return input_ioctl(file, cmd, (unsigned long)compat_ptr(arg));
}

static __poll_t input_poll(struct file *file, poll_table *wait)
{
	struct input_channel *channel = file->private_data;
	unsigned long flags;
	__poll_t result;

	poll_wait(file, &channel->wait, wait);
	spin_lock_irqsave(&channel->line->lock, flags);
	if (!channel->owner)
		result = EPOLLERR | EPOLLNVAL;
	else {
		result = channel->selected ? EPOLLIN | EPOLLRDNORM : 0;
		channel->selected = 0;
	}
	spin_unlock_irqrestore(&channel->line->lock, flags);
	return result;
}

static const struct file_operations input_ops = {
	.owner = THIS_MODULE,
	.open = input_open,
	.release = input_release,
	.unlocked_ioctl = input_ioctl,
	.compat_ioctl = input_compat_ioctl,
	.poll = input_poll,
};

static void remove_line(unsigned int index)
{
	cdev_del(&lines[index].cdev);
	unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, lines[index].irq), 1);
}

static int __init input_init(void)
{
	unsigned int i;
	int result;

	for (i = 0; i < ARRAY_SIZE(lines); i++) {
		struct input_line *line = &lines[i];
		dev_t dev = MKDEV(AMITHLON_MAJOR, irq_numbers[i]);

		line->irq = irq_numbers[i];
		mutex_init(&line->config);
		spin_lock_init(&line->lock);
		INIT_LIST_HEAD(&line->channels);
		hrtimer_setup(&line->pace, pace_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
		result = register_chrdev_region(dev, 1, "amithlon_input_irq");
		if (result)
			goto unwind;
		cdev_init(&line->cdev, &input_ops);
		line->cdev.owner = THIS_MODULE;
		result = cdev_add(&line->cdev, dev, 1);
		if (result) {
			unregister_chrdev_region(dev, 1);
			goto unwind;
		}
	}
	pr_info("amithlon_input_irq: /dev/irq1 and /dev/irq12 ready\n");
	return 0;
unwind:
	while (i--)
		remove_line(i);
	return result;
}

static void __exit input_exit(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(lines); i++) {
		remove_line(i);
		hrtimer_cancel(&lines[i].pace);
	}
}
module_init(input_init);
module_exit(input_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Amithlon kernel interface: keyboard and mouse interrupts as /dev/irq1 and /dev/irq12");
