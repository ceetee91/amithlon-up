// SPDX-License-Identifier: GPL-2.0-only
/* /dev/irqN for the interrupt lines of PCI cards.
 *
 * The protocol is the one every /dev/irqN of the original kernel had
 * (include/amithlon_abi.h): a task asks for the line and is sent a signal
 * for each interrupt; the interrupt then stays off until the task says
 * AMITHLON_IRQ_ENABLE, which the emulator does when the Amiga's interrupt
 * handlers have run. amithlon_input_irq does the same for the keyboard and
 * the mouse, lines 1 and 12; this file serves lines 3 to 11 and 13 to 30,
 * and of those only the ones a PCI card is on.
 *
 * "Off" is where PCI lines differ. A PCI line is shared: in the virtual
 * machine every card is on line 10 or 11, together with the disks that
 * Linux drives. The original switched the whole line off at the interrupt
 * controller, and with it every other card on it, until the emulator came
 * back. Here the interrupt is switched off at the card instead, with the
 * "interrupt disable" bit of its command register, and the handler first
 * asks the card whether the interrupt is its own, so the Amiga is not woken
 * for the disks. A card older than PCI 2.3 has no such bit; a line with
 * such a card on it is handled the original way (also with the module
 * parameter line_mode=1).
 *
 * Only the cards that are the Amiga's (main.c) are looked at.
 */
#include <linux/capability.h>
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pci.h>
#include <linux/poll.h>
#include <linux/sched/signal.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include "pci.h"

#define FIRST_LINE 3
#define LINE_COUNT 31		/* 31 is the control device of amithlon_compat */

struct irq_line {
	unsigned int irq;
	struct mutex config;	/* asking for the line and giving it back */
	spinlock_t lock;	/* everything below, and the channels' state */
	struct list_head channels;
	bool attached;		/* our handler is on the line */
	bool at_card;		/* the interrupt is switched off at the cards, not at the controller */
	u32 disabled;		/* how many times it is switched off */
	u32 skipping;
	u64 delivered;		/* interrupts passed on since the handler was attached */
};

/* One open /dev/irqN. After AMITHLON_IRQ_REQUEST it has an owner task. */
struct irq_channel {
	struct irq_line *line;
	struct list_head link;
	struct task_struct *owner;
	wait_queue_head_t wait;
	s32 signal;
	u32 flags;
	u32 selected;		/* interrupts since the last poll() */
	u32 skipping;
};

static struct irq_line lines[LINE_COUNT];

/* --- the cards on a line --------------------------------------------------
 * All of these are called with the line's lock held and take the card list
 * lock, which also keeps configuration writes of the Amiga (command.c)
 * away from the bit while it is changed.
 */

/* Can the line be handled at its cards: is there at least one, and can
 * every one of them switch its interrupt off?
 */
static bool cards_can_mask(unsigned int irq)
{
	struct amiga_card *card;
	unsigned long flags;
	bool any = false, all = true;

	spin_lock_irqsave(&amithlon_pci_cards_lock, flags);
	list_for_each_entry(card, &amithlon_pci_cards, link) {
		if (card->pdev->irq != irq)
			continue;
		any = true;
		all = all && card->maskable;
	}
	spin_unlock_irqrestore(&amithlon_pci_cards_lock, flags);
	return any && all;
}

static void cards_set_interrupts(unsigned int irq, bool on)
{
	struct amiga_card *card;
	unsigned long flags;

	spin_lock_irqsave(&amithlon_pci_cards_lock, flags);
	list_for_each_entry(card, &amithlon_pci_cards, link)
		if (card->pdev->irq == irq && card->maskable)
			pci_intx(card->pdev, on);
	spin_unlock_irqrestore(&amithlon_pci_cards_lock, flags);
}

/* If one of the cards is asking for attention, switches the interrupts of
 * all of them off and returns true.
 */
static bool cards_take_interrupt(unsigned int irq)
{
	struct amiga_card *card;
	unsigned long flags;
	bool pending = false;

	spin_lock_irqsave(&amithlon_pci_cards_lock, flags);
	list_for_each_entry(card, &amithlon_pci_cards, link)
		if (card->pdev->irq == irq && card->maskable &&
		    pci_check_and_mask_intx(card->pdev))
			pending = true;
	if (pending)
		list_for_each_entry(card, &amithlon_pci_cards, link)
			if (card->pdev->irq == irq && card->maskable)
				pci_intx(card->pdev, 0);
	spin_unlock_irqrestore(&amithlon_pci_cards_lock, flags);
	return pending;
}

/* --- the line -------------------------------------------------------------- */

/* Tells every owner about an interrupt. Called with line->lock held. */
static void notify_locked(struct irq_line *line)
{
	struct irq_channel *channel;

	list_for_each_entry(channel, &line->channels, link) {
		if ((channel->flags & AMITHLON_IRQ_CONSENT) && line->skipping)
			continue;
		channel->selected++;
		wake_up_interruptible(&channel->wait);
		if (channel->signal != -1 && pid_alive(channel->owner) &&
		    !(READ_ONCE(channel->owner->flags) & PF_EXITING))
			send_sig(channel->signal, channel->owner, 1);
	}
}

/* Chooses how the line is switched off. Only while it is on: the cards'
 * interrupts are on in both ways of working then, and so is the line at
 * the controller. Called with line->lock held.
 */
static void choose_mode_locked(struct irq_line *line)
{
	if (line->attached && !line->disabled) {
		line->at_card = cards_can_mask(line->irq);
		cards_set_interrupts(line->irq, true);
	}
}

/* One more "off"; the first one switches the line off. Called with
 * line->lock held.
 */
static void line_off_locked(struct irq_line *line)
{
	if (line->disabled++)
		return;
	if (line->at_card)
		cards_set_interrupts(line->irq, false);
	else
		disable_irq_nosync(line->irq);
}

/* One "off" less; the last one switches the line on again. Called with
 * line->lock held. Returns true if the caller has to call enable_irq() once
 * the lock is dropped.
 */
static bool line_on_locked(struct irq_line *line)
{
	bool at_controller;

	if (!line->disabled || --line->disabled)
		return false;
	/* A card that still wants attention raises the interrupt again as
	 * soon as it is switched on, and the handler runs once more.
	 */
	at_controller = !line->at_card;
	choose_mode_locked(line);
	return at_controller;
}

static irqreturn_t line_interrupt(int irq, void *data)
{
	struct irq_line *line = data;
	unsigned long flags;

	spin_lock_irqsave(&line->lock, flags);
	/* Switched off at the cards already: another card on the line. */
	if (!line->attached || line->disabled)
		goto not_ours;
	if (line->at_card) {
		if (!cards_take_interrupt(irq))
			goto not_ours;
	} else {
		disable_irq_nosync(irq);
	}
	line->disabled = 1;
	line->delivered++;
	notify_locked(line);
	spin_unlock_irqrestore(&line->lock, flags);
	return IRQ_HANDLED;
not_ours:
	spin_unlock_irqrestore(&line->lock, flags);
	return IRQ_NONE;
}

/* A card became the Amiga's or was given back (main.c). */
void irq_cards_changed(void)
{
	unsigned long flags;
	unsigned int i;

	for (i = FIRST_LINE; i < LINE_COUNT; i++) {
		spin_lock_irqsave(&lines[i].lock, flags);
		choose_mode_locked(&lines[i]);
		spin_unlock_irqrestore(&lines[i].lock, flags);
	}
}

/* Takes the channel off the line, and the handler with the last channel.
 * Called with the line's config mutex held.
 */
static void detach_channel(struct irq_channel *channel)
{
	struct irq_line *line = channel->line;
	struct task_struct *owner;
	unsigned long flags;
	bool last, enable = false;
	u64 delivered = 0;

	if (!channel->owner)
		return;
	spin_lock_irqsave(&line->lock, flags);
	list_del_init(&channel->link);
	line->skipping -= channel->skipping;
	owner = channel->owner;
	channel->owner = NULL;
	channel->skipping = channel->selected = 0;
	last = list_empty(&line->channels);
	if (last) {
		/* Nobody is left to answer: the cards' interrupts go off, and
		 * what was switched off at the controller comes back on for
		 * the other users of the line.
		 */
		enable = line->disabled && !line->at_card;
		line->attached = false;
		line->disabled = line->skipping = 0;
		delivered = line->delivered;
		cards_set_interrupts(line->irq, false);
	}
	spin_unlock_irqrestore(&line->lock, flags);
	if (enable)
		enable_irq(line->irq);
	if (last) {
		free_irq(line->irq, line);
		pr_info("amithlon_pci: interrupt %u given back by the Amiga after %llu interrupts\n",
			line->irq, delivered);
	}
	wake_up_interruptible(&channel->wait);
	put_task_struct(owner);
}

/* AMITHLON_IRQ_REQUEST. The checks are in the order of the original. */
static long request_channel(struct file *file, void __user *pointer)
{
	struct irq_channel *channel = file->private_data, *other;
	struct irq_line *line = channel->line;
	struct amithlon_irq_request request;
	unsigned long flags;
	long result = 0;

	if (copy_from_user(&request, pointer, sizeof(request)))
		return -EFAULT;
	cards_claim_line(line->irq);
	mutex_lock(&line->config);
	spin_lock_irqsave(&line->lock, flags);
	if (channel->owner && channel->owner != current)
		result = -EACCES;
	else if ((file->f_flags & O_ACCMODE) != O_RDWR)
		result = -EACCES;
	else if ((request.signal != -1 && (request.signal < 1 || request.signal > _NSIG)) ||
		 ((u32)request.flags & ~AMITHLON_IRQ_FLAGS))
		result = -EINVAL;
	else
		list_for_each_entry(other, &line->channels, link)
			if (other->owner == current || !(other->flags & AMITHLON_IRQ_SHARED) ||
			    !(request.flags & AMITHLON_IRQ_SHARED))
				result = -EBUSY;
	spin_unlock_irqrestore(&line->lock, flags);
	if (result)
		goto out;
	if (!line->attached) {
		/* A PCI line is shared whatever the request says. */
		result = request_irq(line->irq, line_interrupt, IRQF_SHARED, "amithlon_pci", line);
		if (result)
			goto out;
	}
	spin_lock_irqsave(&line->lock, flags);
	get_task_struct(current);
	channel->owner = current;
	channel->signal = request.signal;
	channel->flags = (u32)request.flags;
	channel->selected = 0;
	channel->skipping = !!(request.flags & AMITHLON_IRQ_SKIPPING);
	line->skipping += channel->skipping;
	list_add_tail(&channel->link, &line->channels);
	if (!line->attached) {
		line->attached = true;
		line->disabled = 0;
		line->delivered = 0;
		choose_mode_locked(line);
		pr_info("amithlon_pci: interrupt %u goes to the Amiga, switched off %s\n", line->irq,
			line->at_card ? "at the card" : "at the interrupt controller");
	}
	spin_unlock_irqrestore(&line->lock, flags);
out:
	mutex_unlock(&line->config);
	return result;
}

static long line_command(struct file *file, unsigned int cmd, void __user *pointer)
{
	struct irq_channel *channel = file->private_data;
	struct irq_line *line = channel->line;
	unsigned long flags;
	long result = 0;
	bool enable = false, disabled = false;

	/* The original took the PCI commands on any /dev/irqN. */
	if (cmd == AMITHLON_PCI_OP)
		return pci_command(pointer);
	if (cmd == AMITHLON_IRQ_REQUEST)
		return request_channel(file, pointer);
	if (cmd == AMITHLON_IRQ_STAT)	/* statistics: not provided */
		return -EOPNOTSUPP;
	if (cmd == AMITHLON_IRQ_FREE) {
		mutex_lock(&line->config);
		if (!channel->owner)
			result = -EPERM;
		else if (channel->owner != current)
			result = -EACCES;
		else
			detach_channel(channel);
		mutex_unlock(&line->config);
		return result;
	}
	spin_lock_irqsave(&line->lock, flags);
	if (cmd == AMITHLON_IRQ_SIMULATE) {
		if ((file->f_flags & O_ACCMODE) != O_RDWR)
			result = -EACCES;
		else if (!line->disabled)
			notify_locked(line);
		goto unlock;
	}
	if (cmd < AMITHLON_IRQ_ENABLE || cmd > AMITHLON_IRQ_CONSENT_OFF) {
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
	case AMITHLON_IRQ_ENABLE:
		enable = line_on_locked(line);
		break;
	case AMITHLON_IRQ_DISABLE:
		if (line->disabled == U32_MAX) {
			result = -EOVERFLOW;
		} else {
			line_off_locked(line);
			disabled = true;
		}
		break;
	case AMITHLON_IRQ_SKIP_ON:
		if (line->skipping == U32_MAX || channel->skipping == U32_MAX) {
			result = -EOVERFLOW;
		} else {
			line->skipping++;
			channel->skipping++;
		}
		break;
	case AMITHLON_IRQ_SKIP_OFF:
		if (!channel->skipping) {
			result = -EPERM;
		} else {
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
	/* DISABLE returns only when no handler is running any more. */
	if (disabled)
		synchronize_irq(line->irq);
	return result;
}

static long line_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	return line_command(file, cmd, (void __user *)arg);
}

static long line_compat_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	return line_command(file, cmd, compat_ptr(arg));
}

static __poll_t line_poll(struct file *file, poll_table *wait)
{
	struct irq_channel *channel = file->private_data;
	unsigned long flags;
	__poll_t result;

	poll_wait(file, &channel->wait, wait);
	spin_lock_irqsave(&channel->line->lock, flags);
	if (!channel->owner) {
		result = EPOLLERR | EPOLLNVAL;
	} else {
		result = channel->selected ? EPOLLIN | EPOLLRDNORM : 0;
		channel->selected = 0;
	}
	spin_unlock_irqrestore(&channel->line->lock, flags);
	return result;
}

/* Is a PCI card on this line? The emulator also tries the lines of the
 * serial and parallel ports at every start; those get the answer they got
 * before this module existed.
 */
static bool line_has_card(unsigned int irq)
{
	struct pci_dev *pdev = NULL;

	for_each_pci_dev(pdev)
		if (pdev->irq == irq && pdev->pin && !pci_domain_nr(pdev->bus)) {
			pci_dev_put(pdev);
			return true;
		}
	return false;
}

static int line_open(struct inode *inode, struct file *file)
{
	unsigned int irq = iminor(inode);
	struct irq_channel *channel;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	if (irq < FIRST_LINE || irq >= LINE_COUNT || !line_has_card(irq))
		return -ENXIO;
	channel = kzalloc(sizeof(*channel), GFP_KERNEL);
	if (!channel)
		return -ENOMEM;
	channel->line = &lines[irq];
	INIT_LIST_HEAD(&channel->link);
	init_waitqueue_head(&channel->wait);
	file->private_data = channel;
	return nonseekable_open(inode, file);
}

static int line_release(struct inode *inode, struct file *file)
{
	struct irq_channel *channel = file->private_data;

	mutex_lock(&channel->line->config);
	detach_channel(channel);
	mutex_unlock(&channel->line->config);
	kfree(channel);
	return 0;
}

static const struct file_operations line_ops = {
	.owner = THIS_MODULE,
	.open = line_open,
	.release = line_release,
	.unlocked_ioctl = line_ioctl,
	.compat_ioctl = line_compat_ioctl,
	.poll = line_poll,
};

/* amithlon_input_irq has minors 1 and 12; the two ranges go around 12. */
static const struct {
	unsigned int first, count;
} ranges[] = {
	{ FIRST_LINE, 12 - FIRST_LINE },
	{ 13, LINE_COUNT - 13 },
};
static struct cdev range_devices[ARRAY_SIZE(ranges)];

int irq_lines_init(void)
{
	unsigned int i;
	int rc;

	for (i = 0; i < LINE_COUNT; i++) {
		lines[i].irq = i;
		mutex_init(&lines[i].config);
		spin_lock_init(&lines[i].lock);
		INIT_LIST_HEAD(&lines[i].channels);
	}
	for (i = 0; i < ARRAY_SIZE(ranges); i++) {
		dev_t first = MKDEV(AMITHLON_MAJOR, ranges[i].first);

		rc = register_chrdev_region(first, ranges[i].count, "amithlon_pci");
		if (rc)
			goto unwind;
		cdev_init(&range_devices[i], &line_ops);
		range_devices[i].owner = THIS_MODULE;
		rc = cdev_add(&range_devices[i], first, ranges[i].count);
		if (rc) {
			unregister_chrdev_region(first, ranges[i].count);
			goto unwind;
		}
	}
	return 0;
unwind:
	while (i--) {
		cdev_del(&range_devices[i]);
		unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, ranges[i].first), ranges[i].count);
	}
	return rc;
}

void irq_lines_exit(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(ranges); i++) {
		cdev_del(&range_devices[i]);
		unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, ranges[i].first), ranges[i].count);
	}
}
